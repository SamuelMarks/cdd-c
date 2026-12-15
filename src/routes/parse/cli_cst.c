/**
 * @file cli_cst.c
 * @brief Implementation of CLI CST transformation and multi-pass pipeline
 * handlers.
 */
/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "routes/parse/cli_cst.h"
#include "c_cddConfig.h"
#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include "c_str_span.h"
#include "cdd_cst_transform.h"
#include "classes/emit/cdd_cst_emit.h"
#include "classes/parse/cdd_cst_parser.h"
#include "classes/parse/cdd_lexer.h"
#include "functions/parse/fs.h"
#include "functions/parse/str.h"
#include "transformers/gnu_standardizer/gnu_standardizer_internal.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/**
 * @brief Parsed command-line options for CST CLI invocations.
 */
struct cli_cst_options_t {
  cdd_transform_config_t config; /**< CST transformation configuration */
  unsigned int pass_mask;        /**< Enabled pipeline pass bitmask */
  int is_audit;                  /**< 1 for --audit mode */
  int is_fix;                    /**< 1 for --fix mode */
  int is_dry_run;                /**< 1 for --dry-run mode */
  int from_stdin;                /**< 1 to read C source from stdin */
  int to_stdout;                 /**< 1 to emit C source to stdout */
  int is_flat;                   /**< 1 to flatten --out-dir output paths */
  const char *out_file;          /**< Explicit -o / --output file path */
  const char *out_dir;           /**< Explicit --out-dir directory path */
  const char *root_dir;          /**< Optional --root-dir prefix to strip */
  const char *depfile;           /**< Optional --depfile Ninja/Make .d path */
  const char **inc_dirs_buf;     /**< Heap array of -I include directories */
  size_t inc_dirs_count;         /**< Number of entries in inc_dirs_buf */
  const char **shadow_inc_dirs;  /**< Shadowed `<out_dir>` + `-I` list */
  size_t shadow_inc_count;       /**< Number of entries in shadow_inc_dirs */
  char **owned_shadow_paths;     /**< Heap strings owned by shadow_inc_dirs */
  size_t owned_shadow_count;     /**< Number of owned shadow path strings */
  int transform_local_includes;  /**< 1 to transform `#include "..."` headers */
  int rewrite_escaped_includes;  /**< 1 to stage/rewrite escaped `..` hdrs */
  int active_inc_delim_depth; /**< >0 when `#include` is inside `(`/ `[`/`{` */
  char *current_primary_norm; /**< Canonical path of active primary input */
  char **visited_hdrs;        /**< Heap array of transformed header paths */
  size_t visited_hdrs_count;  /**< Number of entries in visited_hdrs */
  const char *active_preproc_ctx; /**< Parent TU prefix for `.c` templates */
  const char *active_preproc_dir; /**< Directory of parent TU prefix */
  char **dll_syms_buf;        /**< Heap array of `--dll-data-symbol(s)` names */
  size_t dll_syms_count;      /**< Number of entries in `dll_syms_buf` */
  cdd_key_val_t *ac_defs_buf; /**< Heap array of `-D` / `--define` pairs */
  size_t ac_defs_count;       /**< Number of entries in `ac_defs_buf` */
  cdd_key_val_t *merged_ac_buf;  /**< Merged `AC_INIT` + `-D` define pairs */
  size_t merged_ac_count;        /**< Number of entries in `merged_ac_buf` */
  char **ac_undefs_buf;          /**< Heap array of `-U` / `--undef` names */
  size_t ac_undefs_count;        /**< Number of entries in `ac_undefs_buf` */
  char **prepend_inc_buf;        /**< Heap array of `--prepend-include` hdrs */
  size_t prepend_inc_count;      /**< Number of entries in `prepend_inc_buf` */
  char **append_inc_buf;         /**< Heap array of `--append-include` hdrs */
  size_t append_inc_count;       /**< Number of entries in `append_inc_buf` */
  cdd_key_val_t *raw_substs_buf; /**< CLI-ordered `--subst` / `--subst-file` */
  size_t raw_substs_count;       /**< Number of entries in `raw_substs_buf` */
  cdd_key_val_t *at_substs_buf;  /**< Expanded `@VAR@` substitution pairs */
  size_t at_substs_count;        /**< Number of entries in `at_substs_buf` */
  const char *extract_ac_init_path; /**< Optional `--extract-ac-init` path */
  const char *tarball_version_path; /**< Optional `--tarball-version` path */
  char **mc_syms_buf;               /**< Cross-TU `--multicall-prefix` syms */
  size_t mc_syms_count;             /**< Number of entries in `mc_syms_buf` */
  cdd_key_val_t *reset_helpers_buf; /**< `--reset-helper-call` pairs */
  size_t reset_helpers_count;       /**< Count of `reset_helpers_buf` */
  char **null_guards_buf;           /**< `--null-guard-fn` symbol names */
  size_t null_guards_count;         /**< Count of `null_guards_buf` */
  cdd_lifecycle_spec_t *lifecycle_buf; /**< `--track-lifecycle` specs */
  size_t lifecycle_count;              /**< Count of `lifecycle_buf` */
  cdd_key_val_t *hook_calls_buf;       /**< `--hook-calls` pairs */
  size_t hook_calls_count;             /**< Count of `hook_calls_buf` */
};

/** @brief Function signature for a single CST transformation pass. */
typedef cdd_c_error_t (*cdd_pass_fn_t)(cdd_cst_tree_t *,
                                       const cdd_transform_config_t *);

/*
 * @brief Runs a deterministic multi-pass CST transformation pipeline in memory.
 *
 * @param[in,out] tree The CST tree to transform.
 * @param[in] pass_mask Bitmask of `cdd_transform_pass_flags_t` passes to run.
 * @param[in] config Optional configuration for lowering passes.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t cdd_transform_pipeline(cdd_cst_tree_t *tree,
                                     unsigned int pass_mask,
                                     const cdd_transform_config_t *config) {
  static const struct {
    unsigned int flag;
    cdd_pass_fn_t fn;
  } passes[9] = {{CDD_PASS_GNULIB, cdd_transform_gnulib},
                 {CDD_PASS_MACROS, cdd_transform_macros},
                 {CDD_PASS_GNU, cdd_transform_gnu},
                 {CDD_PASS_C_LOWERING, cdd_transform_c_lowering},
                 {CDD_PASS_MSVC_PORT, cdd_transform_msvc},
                 {CDD_PASS_SAFE_CRT, cdd_transform_safe_crt},
                 {CDD_PASS_TESTABLE, cdd_transform_testable},
                 {CDD_PASS_ERROR_PERCOLATOR, cdd_transform_percolate_errors},
                 {CDD_PASS_EXTERN_C, cdd_transform_extern_c}};
  cdd_transform_config_t eff_cfg;
  int ran_any = 0;
  int did_awm_macro_round = 0;
  size_t pi;
  cdd_c_error_t rc;

  if (!tree || !tree->root) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  memset(&eff_cfg, 0, sizeof(eff_cfg));
  if (config) {
    eff_cfg = *config;
  }

  if (eff_cfg.vla_mode == CDD_VLA_MODE_MALLOC) {
    eff_cfg.fallback_vla_to_malloc = 1;
  } else if (eff_cfg.fallback_vla_to_malloc) {
    eff_cfg.vla_mode = CDD_VLA_MODE_MALLOC;
  }

  if (eff_cfg.target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
      eff_cfg.target_profile == CDD_TARGET_PROFILE_WATCOM ||
      eff_cfg.target_profile == CDD_TARGET_PROFILE_ISO_C89) {
    eff_cfg.target_c89 = 1;
  } else if (eff_cfg.target_profile == CDD_TARGET_PROFILE_ISO_C99) {
    eff_cfg.target_c99 = 1;
  }

  for (pi = 0; pi < 9; pi++) {
    if (pass_mask & passes[pi].flag) {
      if (ran_any) {
        rc = cdd_cst_reparse_in_place(tree);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      ran_any = 1;
      rc = passes[pi].fn(tree, &eff_cfg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (passes[pi].flag == CDD_PASS_GNU && !did_awm_macro_round &&
          eff_cfg.with_auto_win_msvc != 0 &&
          (pass_mask & CDD_PASS_MACROS) != 0) {
        did_awm_macro_round = 1;
        pi = 0;
      }
    }
  }

  if ((pass_mask & CDD_PASS_MSVC_PORT) == 0 &&
      ((eff_cfg.rename_main && eff_cfg.rename_main[0] != '\0') ||
       (eff_cfg.multicall_prefix && eff_cfg.multicall_prefix[0] != '\0'))) {
    if (ran_any) {
      rc = cdd_cst_reparse_in_place(tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    rc = cdd_multicall_apply(tree, &eff_cfg);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a comma-separated list of pass names into a bitmask.
 *
 * @param[in] csv Comma-separated pass list string.
 * @param[out] out_mask Output bitmask receiving `CDD_PASS_*` flags.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT.
 */
static cdd_c_error_t parse_pass_list(const char *csv, unsigned int *out_mask) {
  const char *p = csv;
  unsigned int mask = 0;

  while (*p) {
    char tok[32];
    const char *comma = strchr(p, ',');
    size_t len = comma ? (size_t)(comma - p) : strlen(p);

    if (len == 0 || len >= sizeof(tok)) {
      fprintf(stderr, "Unknown transform pass in '%s'\n", csv);
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    memcpy(tok, p, len);
    tok[len] = '\0';

    if (strcmp(tok, "gnu") == 0 || strcmp(tok, "gnu_standardizer") == 0) {
      mask |= CDD_PASS_GNU;
    } else if (strcmp(tok, "c_lowering") == 0) {
      mask |= CDD_PASS_C_LOWERING;
    } else if (strcmp(tok, "msvc_port") == 0 || strcmp(tok, "msvc") == 0) {
      mask |= CDD_PASS_MSVC_PORT;
    } else if (strcmp(tok, "safe_crt") == 0) {
      mask |= CDD_PASS_SAFE_CRT;
    } else if (strcmp(tok, "macros") == 0) {
      mask |= CDD_PASS_MACROS;
    } else if (strcmp(tok, "extern_c") == 0) {
      mask |= CDD_PASS_EXTERN_C;
    } else if (strcmp(tok, "gnulib") == 0 ||
               strcmp(tok, "gnulib_template") == 0) {
      mask |= CDD_PASS_GNULIB;
    } else if (strcmp(tok, "testable") == 0) {
      mask |= CDD_PASS_TESTABLE;
    } else if (strcmp(tok, "error_percolator") == 0 ||
               strcmp(tok, "percolate_errors") == 0) {
      mask |= CDD_PASS_ERROR_PERCOLATOR;
    } else if (strcmp(tok, "all") == 0) {
      mask |=
          (CDD_PASS_GNULIB | CDD_PASS_MACROS | CDD_PASS_GNU |
           CDD_PASS_C_LOWERING | CDD_PASS_MSVC_PORT | CDD_PASS_SAFE_CRT |
           CDD_PASS_TESTABLE | CDD_PASS_ERROR_PERCOLATOR | CDD_PASS_EXTERN_C);
    } else if (strcmp(tok, "none") == 0) {
      /* Explicit no-op pass token */
    } else {
      fprintf(stderr, "Unknown transform pass in '%s'\n", csv);
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }

    if (!comma) {
      break;
    }
    p = comma + 1;
  }

  *out_mask = mask;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses `--target-msvc=<profile>` into `cdd_transform_config_t`.
 *
 * @param[in] val Profile string (`legacy`, `modern`, `watcom`, `iso-c89`,
 * `iso-c99`, `iso-c11`).
 * @param[in,out] cfg Configuration structure to populate.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT.
 */
static cdd_c_error_t parse_target_profile(const char *val,
                                          cdd_transform_config_t *cfg) {
  if (strcmp(val, "legacy") == 0) {
    cfg->target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg->target_c89 = 1;
    if (cfg->msvc_ver == 0)
      cfg->msvc_ver = 1400;
  } else if (strcmp(val, "modern") == 0) {
    cfg->target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    if (cfg->msvc_ver == 0)
      cfg->msvc_ver = 1928;
  } else if (strcmp(val, "watcom") == 0) {
    cfg->target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg->target_c89 = 1;
  } else if (strcmp(val, "iso-c89") == 0) {
    cfg->target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg->target_c89 = 1;
  } else if (strcmp(val, "iso-c99") == 0) {
    cfg->target_profile = CDD_TARGET_PROFILE_ISO_C99;
    cfg->target_c99 = 1;
  } else if (strcmp(val, "iso-c11") == 0) {
    cfg->target_profile = CDD_TARGET_PROFILE_ISO_C11;
  } else {
    fprintf(stderr, "Unknown --target-msvc profile: %s\n", val);
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses `--vla-mode=<alloca|malloc|hybrid>` into config.
 *
 * @param[in] val VLA mode string.
 * @param[in,out] cfg Configuration structure to update.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT.
 */
static cdd_c_error_t parse_vla_mode(const char *val,
                                    cdd_transform_config_t *cfg) {
  if (strcmp(val, "alloca") == 0) {
    cfg->vla_mode = CDD_VLA_MODE_ALLOCA;
    cfg->fallback_vla_to_malloc = 0;
  } else if (strcmp(val, "malloc") == 0) {
    cfg->vla_mode = CDD_VLA_MODE_MALLOC;
    cfg->fallback_vla_to_malloc = 1;
  } else if (strcmp(val, "hybrid") == 0) {
    cfg->vla_mode = CDD_VLA_MODE_HYBRID;
    cfg->fallback_vla_to_malloc = 0;
  } else {
    fprintf(stderr, "Unknown --vla-mode: %s\n", val);
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses `--safe-crt=<off|guarded|msvc-only>` into options.
 *
 * @param[in] val Safe CRT mode string.
 * @param[in,out] opts Options structure to update.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT.
 */
static cdd_c_error_t parse_safe_crt_mode(const char *val,
                                         struct cli_cst_options_t *opts) {
  if (strcmp(val, "off") == 0) {
    opts->config.safe_crt_mode = CDD_SAFE_CRT_OFF;
    opts->pass_mask &= ~(unsigned int)CDD_PASS_SAFE_CRT;
  } else if (strcmp(val, "guarded") == 0) {
    opts->config.safe_crt_mode = CDD_SAFE_CRT_GUARDED;
    opts->pass_mask |= CDD_PASS_SAFE_CRT;
  } else if (strcmp(val, "msvc-only") == 0) {
    opts->config.safe_crt_mode = CDD_SAFE_CRT_MSVC_ONLY;
    opts->pass_mask |= CDD_PASS_SAFE_CRT;
  } else {
    fprintf(stderr, "Unknown --safe-crt mode: %s\n", val);
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends an include search directory to `opts->inc_dirs_buf`.
 *
 * @param[in,out] opts Options structure owning `inc_dirs_buf`.
 * @param[in] dir Directory path string.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static cdd_c_error_t append_include_dir(struct cli_cst_options_t *opts,
                                        const char *dir) {
  const char **new_buf;
  size_t next_count = opts->inc_dirs_count + 1;

  new_buf = (const char **)C_CDD_REALLOC((void *)opts->inc_dirs_buf,
                                         next_count * sizeof(const char *));
  if (!new_buf) {
    return CDD_C_ERROR_MEMORY;
  }
  new_buf[opts->inc_dirs_count] = dir;
  opts->inc_dirs_buf = new_buf;
  opts->inc_dirs_count = next_count;
  opts->config.include_dirs = opts->inc_dirs_buf;
  opts->config.num_include_dirs = opts->inc_dirs_count;
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a global data symbol slice `sym[0..len)` to
 * `opts->dll_syms_buf`.
 *
 * @param[in,out] opts Options structure owning `dll_syms_buf`.
 * @param[in] sym Symbol character slice.
 * @param[in] len Length of `sym` in bytes.
 * @return CDD_C_SUCCESS on success, or error code on invalid/OOM.
 */
static NO_DISCARD cdd_c_error_t append_dll_data_symbol(
    struct cli_cst_options_t *opts, const char *sym, size_t len) {
  char **new_buf;
  char *dup_s;
  size_t next_count = opts->dll_syms_count + 1;

  if (len == 0) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  dup_s = (char *)C_CDD_MALLOC(len + 1);
  if (!dup_s) {
    return CDD_C_ERROR_MEMORY;
  }
  memcpy(dup_s, sym, len);
  dup_s[len] = '\0';

  new_buf = (char **)C_CDD_REALLOC((void *)opts->dll_syms_buf,
                                   next_count * sizeof(char *));
  if (!new_buf) {
    C_CDD_FREE(dup_s);
    return CDD_C_ERROR_MEMORY;
  }
  new_buf[opts->dll_syms_count] = dup_s;
  opts->dll_syms_buf = new_buf;
  opts->dll_syms_count = next_count;
  opts->config.dll_data_symbols = (const char *const *)opts->dll_syms_buf;
  opts->config.num_dll_data_symbols = opts->dll_syms_count;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses comma-separated `--dll-data-symbols <s1,s2,...>` into
 * `opts->dll_syms_buf`.
 *
 * @param[in,out] opts Options structure owning `dll_syms_buf`.
 * @param[in] csv Comma-separated symbol list string.
 * @return CDD_C_SUCCESS on success, or error code on empty entry/OOM.
 */
static NO_DISCARD cdd_c_error_t
parse_dll_data_symbols_csv(struct cli_cst_options_t *opts, const char *csv) {
  const char *p = csv;
  cdd_c_error_t rc;

  for (;;) {
    const char *comma = strchr(p, ',');
    size_t len = comma ? (size_t)(comma - p) : strlen(p);
    rc = append_dll_data_symbol(opts, p, len);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (!comma) {
      break;
    }
    p = comma + 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Frees heap allocations inside `cli_cst_options_t`.
 *
 * @param[in,out] opts Options structure to clean up.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cli_cst_options_free(struct cli_cst_options_t *opts) {
  if (opts->dll_syms_buf) {
    size_t di;
    for (di = 0; di < opts->dll_syms_count; di++) {
      C_CDD_FREE(opts->dll_syms_buf[di]);
    }
    C_CDD_FREE((void *)opts->dll_syms_buf);
    opts->dll_syms_buf = NULL;
    opts->dll_syms_count = 0;
  }
  if (opts->inc_dirs_buf) {
    C_CDD_FREE((void *)opts->inc_dirs_buf);
    opts->inc_dirs_buf = NULL;
    opts->inc_dirs_count = 0;
  }
  if (opts->owned_shadow_paths) {
    size_t si;
    for (si = 0; si < opts->owned_shadow_count; si++) {
      C_CDD_FREE(opts->owned_shadow_paths[si]);
    }
    C_CDD_FREE((void *)opts->owned_shadow_paths);
    opts->owned_shadow_paths = NULL;
    opts->owned_shadow_count = 0;
  }
  if (opts->shadow_inc_dirs) {
    C_CDD_FREE((void *)opts->shadow_inc_dirs);
    opts->shadow_inc_dirs = NULL;
    opts->shadow_inc_count = 0;
  }
  if (opts->visited_hdrs) {
    size_t vi;
    for (vi = 0; vi < opts->visited_hdrs_count; vi++) {
      C_CDD_FREE(opts->visited_hdrs[vi]);
    }
    C_CDD_FREE((void *)opts->visited_hdrs);
    opts->visited_hdrs = NULL;
    opts->visited_hdrs_count = 0;
  }
  if (opts->current_primary_norm) {
    C_CDD_FREE(opts->current_primary_norm);
    opts->current_primary_norm = NULL;
  }
  {
    cdd_c_error_t rc_f = CDD_C_SUCCESS;
    if (opts->ac_defs_buf) {
      rc_f = CDD_C_FIRST_ERR(rc_f, cdd_gnulib_key_vals_free(
                                       opts->ac_defs_buf, opts->ac_defs_count));
      opts->ac_defs_buf = NULL;
      opts->ac_defs_count = 0;
    }
    if (opts->merged_ac_buf) {
      rc_f = CDD_C_FIRST_ERR(
          rc_f,
          cdd_gnulib_key_vals_free(opts->merged_ac_buf, opts->merged_ac_count));
      opts->merged_ac_buf = NULL;
      opts->merged_ac_count = 0;
    }
    if (opts->ac_undefs_buf) {
      size_t ui;
      for (ui = 0; ui < opts->ac_undefs_count; ui++) {
        C_CDD_FREE(opts->ac_undefs_buf[ui]);
      }
      C_CDD_FREE(opts->ac_undefs_buf);
      opts->ac_undefs_buf = NULL;
      opts->ac_undefs_count = 0;
    }
    if (opts->prepend_inc_buf) {
      size_t pi;
      for (pi = 0; pi < opts->prepend_inc_count; pi++) {
        C_CDD_FREE(opts->prepend_inc_buf[pi]);
      }
      C_CDD_FREE(opts->prepend_inc_buf);
      opts->prepend_inc_buf = NULL;
      opts->prepend_inc_count = 0;
    }
    if (opts->append_inc_buf) {
      size_t ai;
      for (ai = 0; ai < opts->append_inc_count; ai++) {
        C_CDD_FREE(opts->append_inc_buf[ai]);
      }
      C_CDD_FREE(opts->append_inc_buf);
      opts->append_inc_buf = NULL;
      opts->append_inc_count = 0;
    }
    if (opts->raw_substs_buf) {
      rc_f = CDD_C_FIRST_ERR(rc_f,
                             cdd_gnulib_key_vals_free(opts->raw_substs_buf,
                                                      opts->raw_substs_count));
      opts->raw_substs_buf = NULL;
      opts->raw_substs_count = 0;
    }
    if (opts->at_substs_buf) {
      rc_f = CDD_C_FIRST_ERR(
          rc_f,
          cdd_gnulib_key_vals_free(opts->at_substs_buf, opts->at_substs_count));
      opts->at_substs_buf = NULL;
      opts->at_substs_count = 0;
    }
    if (opts->mc_syms_buf) {
      rc_f = CDD_C_FIRST_ERR(rc_f, cdd_multicall_symbols_free(
                                       opts->mc_syms_buf, opts->mc_syms_count));
      opts->mc_syms_buf = NULL;
      opts->mc_syms_count = 0;
    }
    if (opts->reset_helpers_buf) {
      rc_f = CDD_C_FIRST_ERR(
          rc_f, cdd_gnulib_key_vals_free(opts->reset_helpers_buf,
                                         opts->reset_helpers_count));
      opts->reset_helpers_buf = NULL;
      opts->reset_helpers_count = 0;
    }
    if (opts->null_guards_buf) {
      rc_f = CDD_C_FIRST_ERR(
          rc_f, cdd_multicall_symbols_free(opts->null_guards_buf,
                                           opts->null_guards_count));
      opts->null_guards_buf = NULL;
      opts->null_guards_count = 0;
    }
    if (opts->lifecycle_buf) {
      size_t li;
      for (li = 0; li < opts->lifecycle_count; li++) {
        C_CDD_FREE((void *)(uintptr_t)opts->lifecycle_buf[li].init_fn);
        C_CDD_FREE((void *)(uintptr_t)opts->lifecycle_buf[li].free_fn);
        C_CDD_FREE((void *)(uintptr_t)opts->lifecycle_buf[li].arg_ident);
      }
      C_CDD_FREE(opts->lifecycle_buf);
      opts->lifecycle_buf = NULL;
      opts->lifecycle_count = 0;
    }
    if (opts->hook_calls_buf) {
      rc_f = CDD_C_FIRST_ERR(rc_f,
                             cdd_gnulib_key_vals_free(opts->hook_calls_buf,
                                                      opts->hook_calls_count));
      opts->hook_calls_buf = NULL;
      opts->hook_calls_count = 0;
    }
    return rc_f;
  }
}

/**
 * @brief Appends a heap-duplicated `(key, value)` pair onto `*io_buf` (`key`
 * may be NULL to tag a `--subst-file` path entry).
 *
 * @param[in,out] io_buf Dynamic `cdd_key_val_t` array.
 * @param[in,out] io_cnt Current count in `*io_buf`.
 * @param[in] key_or_null Optional key slice (or NULL).
 * @param[in] klen Byte length of `key_or_null`.
 * @param[in] val Value slice.
 * @param[in] vlen Byte length of `val`.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static NO_DISCARD cdd_c_error_t cli_append_kv_pair(cdd_key_val_t **io_buf,
                                                   size_t *io_cnt,
                                                   const char *key_or_null,
                                                   size_t klen, const char *val,
                                                   size_t vlen) {
  char *kdup = NULL;
  char *vdup = NULL;
  cdd_key_val_t *nbuf;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (key_or_null) {
    kdup = (char *)C_CDD_MALLOC(klen + 1u);
    if (!kdup)
      return CDD_C_ERROR_MEMORY;
    memcpy(kdup, key_or_null, klen);
    kdup[klen] = '\0';
  }
  vdup = (char *)C_CDD_MALLOC(vlen + 1u);
  if (!vdup) {
    C_CDD_FREE(kdup);
    return CDD_C_ERROR_MEMORY;
  }
  if (vlen > 0u)
    memcpy(vdup, val, vlen);
  vdup[vlen] = '\0';

  nbuf = (cdd_key_val_t *)C_CDD_REALLOC(*io_buf,
                                        (*io_cnt + 1u) * sizeof(cdd_key_val_t));
  if (!nbuf) {
    C_CDD_FREE(kdup);
    C_CDD_FREE(vdup);
    return CDD_C_ERROR_MEMORY;
  }
  nbuf[*io_cnt].key = kdup;
  nbuf[*io_cnt].value = vdup;
  *io_buf = nbuf;
  *io_cnt += 1u;
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a heap-duplicated string slice `s[0..len)` onto `*io_buf`.
 *
 * @param[in,out] io_buf Dynamic `char *` array.
 * @param[in,out] io_cnt Current count in `*io_buf`.
 * @param[in] s Character slice.
 * @param[in] len Byte length of `s`.
 * @return CDD_C_SUCCESS on success, or error code on empty/OOM.
 */
static NO_DISCARD cdd_c_error_t cli_append_str_item(char ***io_buf,
                                                    size_t *io_cnt,
                                                    const char *s, size_t len) {
  char *dup_s;
  char **nbuf;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (len == 0u)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  dup_s = (char *)C_CDD_MALLOC(len + 1u);
  if (!dup_s)
    return CDD_C_ERROR_MEMORY;
  memcpy(dup_s, s, len);
  dup_s[len] = '\0';

  nbuf =
      (char **)C_CDD_REALLOC((void *)*io_buf, (*io_cnt + 1u) * sizeof(char *));
  if (!nbuf) {
    C_CDD_FREE(dup_s);
    return CDD_C_ERROR_MEMORY;
  }
  nbuf[*io_cnt] = dup_s;
  *io_buf = nbuf;
  *io_cnt += 1u;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses `-D<KEY>[=<VAL>]` or `--define=<KEY>[=<VAL>]` into `opts`.
 *
 * @param[in,out] opts CLI options structure.
 * @param[in] spec Raw `<KEY>` or `<KEY>=<VAL>` specification string.
 * @return CDD_C_SUCCESS on success, or error code on invalid key/OOM.
 */
static NO_DISCARD cdd_c_error_t
cli_parse_define_spec(struct cli_cst_options_t *opts, const char *spec) {
  const char *eq = strchr(spec, '=');
  size_t klen = eq ? (size_t)(eq - spec) : strlen(spec);
  const char *val = eq ? (eq + 1) : "1";
  size_t ui;
  cdd_c_error_t rc;

  if (klen == 0u) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  /* Remove any prior `-U<KEY>` entry so later `-D<KEY>` wins */
  ui = 0u;
  while (ui < opts->ac_undefs_count) {
    if (strlen(opts->ac_undefs_buf[ui]) == klen &&
        memcmp(opts->ac_undefs_buf[ui], spec, klen) == 0) {
      size_t m;
      C_CDD_FREE(opts->ac_undefs_buf[ui]);
      for (m = ui + 1u; m < opts->ac_undefs_count; m++) {
        opts->ac_undefs_buf[m - 1u] = opts->ac_undefs_buf[m];
      }
      opts->ac_undefs_count--;
      opts->config.autoconf_undefs = (const char *const *)opts->ac_undefs_buf;
      opts->config.num_autoconf_undefs = opts->ac_undefs_count;
      continue;
    }
    ui++;
  }

  rc = cli_append_kv_pair(&opts->ac_defs_buf, &opts->ac_defs_count, spec, klen,
                          val, strlen(val));
  if (rc != CDD_C_SUCCESS)
    return rc;
  opts->config.autoconf_defines = opts->ac_defs_buf;
  opts->config.num_autoconf_defines = opts->ac_defs_count;
  opts->pass_mask |= CDD_PASS_GNULIB;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses `-U<KEY>` or `--undef=<KEY>` into `opts`.
 *
 * @param[in,out] opts CLI options structure.
 * @param[in] spec Raw `<KEY>` identifier string.
 * @return CDD_C_SUCCESS on success, or error code on invalid key/OOM.
 */
static NO_DISCARD cdd_c_error_t
cli_parse_undef_spec(struct cli_cst_options_t *opts, const char *spec) {
  size_t klen = strlen(spec);
  size_t di;
  cdd_c_error_t rc;

  if (klen == 0u || strchr(spec, '=') != NULL) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  /* Remove any prior `-D<KEY>` entry so later `-U<KEY>` wins */
  di = 0u;
  while (di < opts->ac_defs_count) {
    if (strlen(opts->ac_defs_buf[di].key) == klen &&
        memcmp(opts->ac_defs_buf[di].key, spec, klen) == 0) {
      size_t m;
      C_CDD_FREE((void *)(uintptr_t)opts->ac_defs_buf[di].key);
      C_CDD_FREE((void *)(uintptr_t)opts->ac_defs_buf[di].value);
      for (m = di + 1u; m < opts->ac_defs_count; m++) {
        opts->ac_defs_buf[m - 1u] = opts->ac_defs_buf[m];
      }
      opts->ac_defs_count--;
      opts->config.autoconf_defines = opts->ac_defs_buf;
      opts->config.num_autoconf_defines = opts->ac_defs_count;
      continue;
    }
    di++;
  }

  rc = cli_append_str_item(&opts->ac_undefs_buf, &opts->ac_undefs_count, spec,
                           klen);
  if (rc != CDD_C_SUCCESS)
    return rc;
  opts->config.autoconf_undefs = (const char *const *)opts->ac_undefs_buf;
  opts->config.num_autoconf_undefs = opts->ac_undefs_count;
  opts->pass_mask |= CDD_PASS_GNULIB;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses `--subst=<VAR>=<VAL>` into `opts->raw_substs_buf`.
 *
 * @param[in,out] opts CLI options structure.
 * @param[in] spec `<VAR>=<VAL>` string (`<VAL>` may be empty).
 * @return CDD_C_SUCCESS on success, or error code on missing `=`/empty key/OOM.
 */
static NO_DISCARD cdd_c_error_t
cli_parse_subst_spec(struct cli_cst_options_t *opts, const char *spec) {
  const char *eq = strchr(spec, '=');
  size_t klen;
  cdd_c_error_t rc;

  if (!eq) {
    fprintf(stderr, "Invalid --subst (expected VAR=VAL): %s\n", spec);
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  klen = (size_t)(eq - spec);
  if (klen == 0u) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  rc = cli_append_kv_pair(&opts->raw_substs_buf, &opts->raw_substs_count, spec,
                          klen, eq + 1, strlen(eq + 1));
  if (rc != CDD_C_SUCCESS)
    return rc;
  opts->pass_mask |= CDD_PASS_GNULIB;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses `--reset-helper-call=<tu_stem>:<helper_fn>` into
 * `opts->reset_helpers_buf`.
 *
 * @param[in,out] opts CLI options structure.
 * @param[in] spec `<tu_stem>:<helper_fn>` string.
 * @return CDD_C_SUCCESS on success, or error code on invalid syntax/OOM.
 */
static NO_DISCARD cdd_c_error_t
cli_parse_reset_helper_spec(struct cli_cst_options_t *opts, const char *spec) {
  const char *colon = strchr(spec, ':');
  cdd_c_error_t rc;
  if (!colon || colon == spec || colon[1] == '\0' ||
      strchr(colon + 1, ':') != NULL) {
    fprintf(stderr, "Invalid --reset-helper-call (expected stem:fn): %s\n",
            spec);
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  rc = cli_append_kv_pair(&opts->reset_helpers_buf, &opts->reset_helpers_count,
                          spec, (size_t)(colon - spec), colon + 1,
                          strlen(colon + 1));
  if (rc != CDD_C_SUCCESS)
    return rc;
  opts->config.reset_helper_calls = opts->reset_helpers_buf;
  opts->config.num_reset_helper_calls = opts->reset_helpers_count;
  opts->pass_mask |= CDD_PASS_TESTABLE;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses `--track-lifecycle=<init_fn>:<free_fn>:<arg_ident>` into
 * `opts->lifecycle_buf`.
 *
 * @param[in,out] opts CLI options structure.
 * @param[in] spec `<init_fn>:<free_fn>:<arg_ident>` string.
 * @return CDD_C_SUCCESS on success, or error code on invalid syntax/OOM.
 */
static NO_DISCARD cdd_c_error_t
cli_parse_lifecycle_spec(struct cli_cst_options_t *opts, const char *spec) {
  const char *c1 = strchr(spec, ':');
  const char *c2 = (c1 != NULL) ? strchr(c1 + 1, ':') : NULL;
  size_t l1;
  size_t l2;
  size_t l3;
  char *s1 = NULL;
  char *s2 = NULL;
  char *s3 = NULL;
  cdd_lifecycle_spec_t *nbuf;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!c1 || !c2 || c1 == spec || c2 == c1 + 1 || c2[1] == '\0' ||
      strchr(c2 + 1, ':') != NULL) {
    fprintf(stderr,
            "Invalid --track-lifecycle (expected init:free:ident): %s\n", spec);
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  l1 = (size_t)(c1 - spec);
  l2 = (size_t)(c2 - (c1 + 1));
  l3 = strlen(c2 + 1);
  s1 = (char *)C_CDD_MALLOC(l1 + 1u);
  if (!s1) {
    return CDD_C_ERROR_MEMORY;
  }
  s2 = (char *)C_CDD_MALLOC(l2 + 1u);
  if (!s2) {
    C_CDD_FREE(s1);
    return CDD_C_ERROR_MEMORY;
  }
  s3 = (char *)C_CDD_MALLOC(l3 + 1u);
  if (!s3) {
    C_CDD_FREE(s1);
    C_CDD_FREE(s2);
    return CDD_C_ERROR_MEMORY;
  }
  memcpy(s1, spec, l1);
  s1[l1] = '\0';
  memcpy(s2, c1 + 1, l2);
  s2[l2] = '\0';
  memcpy(s3, c2 + 1, l3);
  s3[l3] = '\0';

  nbuf = (cdd_lifecycle_spec_t *)C_CDD_REALLOC(
      opts->lifecycle_buf,
      (opts->lifecycle_count + 1u) * sizeof(cdd_lifecycle_spec_t));
  if (!nbuf) {
    C_CDD_FREE(s1);
    C_CDD_FREE(s2);
    C_CDD_FREE(s3);
    return CDD_C_ERROR_MEMORY;
  }
  nbuf[opts->lifecycle_count].init_fn = s1;
  nbuf[opts->lifecycle_count].free_fn = s2;
  nbuf[opts->lifecycle_count].arg_ident = s3;
  opts->lifecycle_buf = nbuf;
  opts->lifecycle_count += 1u;
  opts->config.lifecycle_specs = opts->lifecycle_buf;
  opts->config.num_lifecycle_specs = opts->lifecycle_count;
  opts->pass_mask |= CDD_PASS_TESTABLE;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses `--hook-calls=<orig_fn>=<hook_fn>[,...]` into
 * `opts->hook_calls_buf`.
 *
 * @param[in,out] opts CLI options structure.
 * @param[in] spec Comma-separated `<orig_fn>=<hook_fn>` list.
 * @return CDD_C_SUCCESS on success, or error code on invalid syntax/OOM.
 */
static NO_DISCARD cdd_c_error_t
cli_parse_hook_calls_spec(struct cli_cst_options_t *opts, const char *spec) {
  const char *p = spec;
  cdd_c_error_t rc;

  for (;;) {
    const char *comma = strchr(p, ',');
    size_t item_len = comma ? (size_t)(comma - p) : strlen(p);
    const char *eq = (const char *)memchr(p, '=', item_len);
    size_t klen;
    size_t vlen;

    if (!eq || eq == p) {
      fprintf(stderr, "Invalid --hook-calls item in: %s\n", spec);
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    klen = (size_t)(eq - p);
    vlen = item_len - klen - 1u;
    if (vlen == 0u || memchr(eq + 1, '=', vlen) != NULL) {
      fprintf(stderr, "Invalid --hook-calls item in: %s\n", spec);
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    rc = cli_append_kv_pair(&opts->hook_calls_buf, &opts->hook_calls_count, p,
                            klen, eq + 1, vlen);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!comma)
      break;
    if (comma[1] == '\0') {
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    p = comma + 1;
  }

  opts->config.hook_calls = opts->hook_calls_buf;
  opts->config.num_hook_calls = opts->hook_calls_count;
  opts->pass_mask |= CDD_PASS_TESTABLE;
  return CDD_C_SUCCESS;
}

/**
 * @brief Extracts filename stem and header-vs-TU flag from `filepath`.
 *
 * @param[in] filepath Input file path (not `"-"`).
 * @param[out] out_stem Receives heap-allocated filename stem without extension.
 * @param[out] out_is_hdr Receives 1 if `.h`/`.H`/`.hh`/`.hpp`/`.hxx`, else 0.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t cli_extract_tu_stem_and_hdr(
    const char *filepath, char **out_stem, int *out_is_hdr) {
  const char *base = filepath;
  const char *p;
  const char *dot;
  size_t slen;
  char *buf;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (p = filepath; *p != '\0'; p++) {
    if ((*p == '/') | (*p == '\\')) {
      base = p + 1;
    }
  }
  dot = strrchr(base, '.');
  *out_is_hdr = 0;
  if (dot != NULL) {
    *out_is_hdr =
        ((int)(strcmp(dot, ".h") == 0) | (int)(strcmp(dot, ".H") == 0) |
         (int)(strcmp(dot, ".hh") == 0) | (int)(strcmp(dot, ".hpp") == 0) |
         (int)(strcmp(dot, ".hxx") == 0));
  }
  slen = (dot != NULL && dot > base) ? (size_t)(dot - base) : strlen(base);
  buf = (char *)C_CDD_MALLOC(slen + 1u);
  if (!buf) {
    return CDD_C_ERROR_MEMORY;
  }
  memcpy(buf, base, slen);
  buf[slen] = '\0';
  *out_stem = buf;
  return CDD_C_SUCCESS;
}

/**
 * @brief Materializes `--extract-ac-init`, `--tarball-version`, and
 * `--subst-file` entries into `opts->config` once before transformation runs.
 *
 * @param[in,out] opts CLI options structure.
 * @return CDD_C_SUCCESS on success, or error code on IO/parse/OOM failure.
 */
static NO_DISCARD cdd_c_error_t
cli_finalize_gnulib_options(struct cli_cst_options_t *opts) {
  size_t i;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (opts->extract_ac_init_path || opts->tarball_version_path) {
    char *ac_txt = NULL;
    char *tb_txt = NULL;
    size_t ac_sz = 0u;
    size_t tb_sz = 0u;
    cdd_key_val_t *extracted = NULL;
    size_t num_ext = 0u;

    if (opts->extract_ac_init_path) {
      rc = read_to_file(opts->extract_ac_init_path, "rb", &ac_txt, &ac_sz);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (opts->tarball_version_path) {
      rc = read_to_file(opts->tarball_version_path, "rb", &tb_txt, &tb_sz);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(ac_txt);
        return rc;
      }
    }
    rc = cdd_gnulib_extract_ac_init_text(ac_txt, tb_txt, &extracted, &num_ext);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(ac_txt);
      C_CDD_FREE(tb_txt);
      return rc;
    }
    C_CDD_FREE(ac_txt);
    C_CDD_FREE(tb_txt);

    for (i = 0u; i < num_ext; i++) {
      int is_undef = 0;
      size_t ui;
      for (ui = 0u; ui < opts->ac_undefs_count; ui++) {
        if (strcmp(opts->ac_undefs_buf[ui], extracted[i].key) == 0) {
          is_undef = 1;
          break;
        }
      }
      if (!is_undef) {
        rc = cli_append_kv_pair(&opts->merged_ac_buf, &opts->merged_ac_count,
                                extracted[i].key, strlen(extracted[i].key),
                                extracted[i].value, strlen(extracted[i].value));
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc,
                                cdd_gnulib_key_vals_free(extracted, num_ext));
        }
      }
    }
    rc_free =
        CDD_C_FIRST_ERR(rc_free, cdd_gnulib_key_vals_free(extracted, num_ext));

    for (i = 0u; i < opts->ac_defs_count; i++) {
      rc = cli_append_kv_pair(
          &opts->merged_ac_buf, &opts->merged_ac_count,
          opts->ac_defs_buf[i].key, strlen(opts->ac_defs_buf[i].key),
          opts->ac_defs_buf[i].value, strlen(opts->ac_defs_buf[i].value));
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
    }
    opts->config.autoconf_defines = opts->merged_ac_buf;
    opts->config.num_autoconf_defines = opts->merged_ac_count;
  }

  for (i = 0u; i < opts->raw_substs_count; i++) {
    if (opts->raw_substs_buf[i].key != NULL) {
      rc = cli_append_kv_pair(
          &opts->at_substs_buf, &opts->at_substs_count,
          opts->raw_substs_buf[i].key, strlen(opts->raw_substs_buf[i].key),
          opts->raw_substs_buf[i].value, strlen(opts->raw_substs_buf[i].value));
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
    } else {
      char *ftxt = NULL;
      size_t fsz = 0u;
      const char *p;
      rc = read_to_file(opts->raw_substs_buf[i].value, "rb", &ftxt, &fsz);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
      p = ftxt;
      while (*p != '\0') {
        const char *nl = strchr(p, '\n');
        size_t llen = nl ? (size_t)(nl - p) : strlen(p);
        size_t ls = 0u;
        size_t le = llen;
        while (le > 0u && (p[le - 1u] == '\r' || p[le - 1u] == ' ' ||
                           p[le - 1u] == '\t')) {
          le--;
        }
        while (ls < le && (p[ls] == ' ' || p[ls] == '\t'))
          ls++;
        if (ls < le && p[ls] != '#') {
          const char *eq = (const char *)memchr(p + ls, '=', le - ls);
          size_t klen;
          if (!eq) {
            C_CDD_FREE(ftxt);
            return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc_free);
          }
          klen = (size_t)(eq - (p + ls));
          while (klen > 0u &&
                 (p[ls + klen - 1u] == ' ' || p[ls + klen - 1u] == '\t')) {
            klen--;
          }
          if (klen == 0u) {
            C_CDD_FREE(ftxt);
            return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc_free);
          }
          {
            const char *vs = eq + 1;
            size_t vlen = (size_t)((p + le) - vs);
            while (vlen > 0u && (*vs == ' ' || *vs == '\t')) {
              vs++;
              vlen--;
            }
            rc =
                cli_append_kv_pair(&opts->at_substs_buf, &opts->at_substs_count,
                                   p + ls, klen, vs, vlen);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(ftxt);
              return cdd_c_keep_err(rc, rc_free);
            }
          }
        }
        if (!nl)
          break;
        p = nl + 1;
      }
      C_CDD_FREE(ftxt);
    }
  }
  opts->config.at_substs = opts->at_substs_buf;
  opts->config.num_at_substs = opts->at_substs_count;
  return rc_free;
}

/**
 * @brief Checks whether a canonicalized path `norm_cand` is strictly contained
 * inside canonicalized directory `norm_root`.
 *
 * @param[in] norm_root Canonicalized `--root-dir` path (`/` separators).
 * @param[in] norm_cand Canonicalized candidate file path (`/` separators).
 * @param[out] out_inside Set to 1 if `norm_cand` is inside `norm_root`, else 0.
 * @param[out] out_rel_tail Receives relative suffix of `norm_cand` under
 * `norm_root` when `*out_inside == 1`, else NULL.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
cli_path_is_under_root(const char *norm_root, const char *norm_cand,
                       int *out_inside, const char **out_rel_tail) {
  size_t rlen;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_inside = 0;
  *out_rel_tail = NULL;
  if (strcmp(norm_root, ".") == 0) {
    if (norm_cand[0] != '/' && strchr(norm_cand, ':') == NULL &&
        strncmp(norm_cand, "..", 2) != 0) {
      *out_inside = 1;
      *out_rel_tail = norm_cand;
    }
    return CDD_C_SUCCESS;
  }
  rlen = strlen(norm_root);
  if (strncmp(norm_cand, norm_root, rlen) == 0 && norm_cand[rlen] == '/') {
    *out_inside = 1;
    *out_rel_tail = norm_cand + rlen + 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Computes a deterministic staging output path inside
 * `<out_dir>/__cdd_escaped/...` for a relative include `norm_cand` that escaped
 * above `norm_root`.
 *
 * @param[in] norm_root Canonicalized `--root-dir` path.
 * @param[in] out_dir Destination `--out-dir` path.
 * @param[in] norm_cand Canonicalized escaped header path.
 * @param[out] out_staged Newly allocated staged destination file path.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t
cli_resolve_escaped_stage_path(const char *norm_root, const char *out_dir,
                               const char *norm_cand, char **out_staged) {
  size_t common_slash = 0;
  size_t i = 0;
  const char *tail;
  char *esc_base = NULL;
  cdd_c_error_t rc;

  while (norm_root[i] != '\0' && norm_root[i] == norm_cand[i]) {
    if (norm_cand[i] == '/')
      common_slash = i + 1;
    i++;
  }
  tail = norm_cand + common_slash;
  while (strncmp(tail, "../", 3) == 0)
    tail += 3;

  rc = fs_path_join(out_dir, "__cdd_escaped", &esc_base);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = fs_path_join(esc_base, tail, out_staged);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(esc_base);
    return rc;
  }
  C_CDD_FREE(esc_base);
  return CDD_C_SUCCESS;
}

/**
 * @brief Computes a normalized relative `#include` path (`/` separators) from
 * `dirname(from_dest_file)` to `to_dest_file`.
 *
 * @param[in] from_dest_file Destination file path containing the `#include`.
 * @param[in] to_dest_file Staged destination file path of the target header.
 * @param[out] out_rel Newly allocated relative path string.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t cli_compute_relative_include(
    const char *from_dest_file, const char *to_dest_file, char **out_rel) {
  char *from_dir_raw = NULL;
  char *norm_from = NULL;
  char *norm_to = NULL;
  size_t common_len = 0;
  size_t up_count = 0;
  const char *rem_from;
  const char *rem_to;
  char *buf = NULL;
  size_t cap;
  size_t w = 0;
  size_t u;
  cdd_c_error_t rc;

  rc = get_dirname(from_dest_file, &from_dir_raw);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = fs_path_normalize(from_dir_raw, &norm_from);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(from_dir_raw);
    return rc;
  }
  C_CDD_FREE(from_dir_raw);
  rc = fs_path_normalize(to_dest_file, &norm_to);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(norm_from);
    return rc;
  }

  if (strcmp(norm_from, ".") == 0) {
    C_CDD_FREE(norm_from);
    *out_rel = norm_to;
    return CDD_C_SUCCESS;
  }

  {
    size_t i = 0;
    while (norm_from[i] != '\0' && norm_from[i] == norm_to[i]) {
      if (norm_from[i] == '/')
        common_len = i;
      i++;
    }
    if (norm_from[i] == '\0' && norm_to[i] == '/')
      common_len = i;
  }

  rem_from = norm_from + common_len;
  if (*rem_from == '/')
    rem_from++;
  rem_to = norm_to + common_len;
  if (*rem_to == '/')
    rem_to++;

  if (*rem_from != '\0') {
    const char *s = rem_from;
    up_count = 1;
    while (*s != '\0') {
      if (*s == '/')
        up_count++;
      s++;
    }
  }

  cap = up_count * 3u + strlen(rem_to) + 2u;
  buf = (char *)C_CDD_MALLOC(cap);
  if (!buf) {
    C_CDD_FREE(norm_to);
    C_CDD_FREE(norm_from);
    return CDD_C_ERROR_MEMORY;
  }
  for (u = 0; u < up_count; u++) {
    memcpy(buf + w, "../", 3);
    w += 3;
  }
  {
    size_t tlen = strlen(rem_to);
    memcpy(buf + w, rem_to, tlen);
    w += tlen;
  }
  buf[w] = '\0';

  C_CDD_FREE(norm_to);
  C_CDD_FREE(norm_from);
  *out_rel = buf;
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves the destination path for `-o <file>` or `--out-dir <dir>`.
 *
 * @param[in] filepath Input file path (or `"-"` for stdin).
 * @param[in] opts Parsed CLI options.
 * @param[out] out_resolved Newly allocated output file path string.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static cdd_c_error_t
resolve_output_filepath(const char *filepath,
                        const struct cli_cst_options_t *opts,
                        char **out_resolved) {
  char *base = NULL;
  cdd_c_error_t rc;

  if (opts->out_file) {
    return c_cdd_strdup(opts->out_file, out_resolved);
  }

  if (!opts->is_flat && opts->root_dir) {
    char *norm_root = NULL;
    char *norm_fp = NULL;
    int is_inside = 0;
    const char *rel_tail = NULL;
    rc = fs_path_normalize(opts->root_dir, &norm_root);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = fs_path_normalize(filepath, &norm_fp);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(norm_root);
      return rc;
    }
    rc = cli_path_is_under_root(norm_root, norm_fp, &is_inside, &rel_tail);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(norm_fp);
      C_CDD_FREE(norm_root);
      return rc;
    }
    if (is_inside) {
      rc = fs_path_join(opts->out_dir, rel_tail, out_resolved);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(norm_fp);
        C_CDD_FREE(norm_root);
        return rc;
      }
      C_CDD_FREE(norm_fp);
      C_CDD_FREE(norm_root);
      return CDD_C_SUCCESS;
    }
    if (opts->rewrite_escaped_includes) {
      rc = cli_resolve_escaped_stage_path(norm_root, opts->out_dir, norm_fp,
                                          out_resolved);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(norm_fp);
        C_CDD_FREE(norm_root);
        return rc;
      }
      C_CDD_FREE(norm_fp);
      C_CDD_FREE(norm_root);
      return CDD_C_SUCCESS;
    }
    C_CDD_FREE(norm_fp);
    C_CDD_FREE(norm_root);
  }

  if (!opts->is_flat && filepath[0] != '/' && filepath[0] != '\\' &&
      strstr(filepath, "..") == NULL && strchr(filepath, ':') == NULL) {
    return fs_path_join(opts->out_dir, filepath, out_resolved);
  }

  rc = get_basename(filepath, &base);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  rc = fs_path_join(opts->out_dir, base, out_resolved);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(base);
    return rc;
  }
  C_CDD_FREE(base);
  return CDD_C_SUCCESS;
}

/**
 * @brief Writes transformed output atomically to an explicit out-of-tree file
 * path, creating parent directories if needed and preserving mtimes when
 * unchanged.
 *
 * @param[in] dest_path Target file path to write.
 * @param[in] content Null-terminated emitted C source.
 * @param[in] is_dry_run Non-zero to print dry-run notice without writing.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static cdd_c_error_t write_out_of_tree_file(const char *dest_path,
                                            const char *content,
                                            int is_dry_run) {
  cdd_c_error_t rc;

  if (is_dry_run) {
    fprintf(stdout, "Would write %s (dry run).\n", dest_path);
    return CDD_C_SUCCESS;
  }
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_IO;
#endif
  rc = fs_atomic_write_file(dest_path, content);
  if (rc != CDD_C_SUCCESS) {
    if (rc == CDD_C_ERROR_INVALID_ARGUMENT) {
      fprintf(stderr, "Error opening %s for writing\n", dest_path);
    }
    return rc;
  }
  return CDD_C_SUCCESS;
}

static cdd_c_error_t
process_file_ex(const char *filepath,
                cdd_c_error_t (*transform_fn)(cdd_cst_tree_t *,
                                              const cdd_transform_config_t *),
                struct cli_cst_options_t *opts);

/**
 * @brief Prepends `<out_dir>` and `<out_dir>/<rel_include_dir>` ahead of
 * `<root_dir>` and `<root_dir>/<rel_include_dir>` in
 * `opts->config.include_dirs` when `--out-dir` and `--root-dir` are active so
 * already-transformed headers shadow raw upstream headers.
 *
 * @param[in,out] opts Parsed CLI options.
 * @return CDD_C_SUCCESS on success, or error code on OOM/path error.
 */
static NO_DISCARD cdd_c_error_t
cli_prepare_shadow_include_dirs(struct cli_cst_options_t *opts) {
  char *norm_out = NULL;
  char *norm_root = NULL;
  size_t rlen;
  size_t max_dirs;
  size_t i;
  cdd_c_error_t rc;

  if (!opts->out_dir || !opts->root_dir)
    return CDD_C_SUCCESS;

  rc = fs_path_normalize(opts->out_dir, &norm_out);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = fs_path_normalize(opts->root_dir, &norm_root);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(norm_out);
    return rc;
  }
  rlen = strlen(norm_root);

  max_dirs = 2u + opts->inc_dirs_count * 2u;
  opts->shadow_inc_dirs =
      (const char **)C_CDD_MALLOC(max_dirs * sizeof(const char *));
  opts->owned_shadow_paths = (char **)C_CDD_MALLOC(max_dirs * sizeof(char *));
  if (!opts->shadow_inc_dirs || !opts->owned_shadow_paths) {
    C_CDD_FREE(norm_root);
    C_CDD_FREE(norm_out);
    return CDD_C_ERROR_MEMORY;
  }

  opts->owned_shadow_paths[opts->owned_shadow_count++] = norm_out;
  opts->shadow_inc_dirs[opts->shadow_inc_count++] = norm_out;

  for (i = 0; i < opts->inc_dirs_count; i++) {
    char *norm_inc = NULL;
    rc = fs_path_normalize(opts->inc_dirs_buf[i], &norm_inc);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(norm_root);
      return rc;
    }
    if (strcmp(norm_root, ".") != 0 &&
        strncmp(norm_inc, norm_root, rlen) == 0 && norm_inc[rlen] == '/') {
      char *shadow_sub = NULL;
      rc = fs_path_join(norm_out, norm_inc + rlen + 1, &shadow_sub);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(norm_inc);
        C_CDD_FREE(norm_root);
        return rc;
      }
      C_CDD_FREE(norm_inc);
      opts->owned_shadow_paths[opts->owned_shadow_count++] = shadow_sub;
      opts->shadow_inc_dirs[opts->shadow_inc_count++] = shadow_sub;
    } else {
      C_CDD_FREE(norm_inc);
    }
  }

  opts->owned_shadow_paths[opts->owned_shadow_count++] = norm_root;
  opts->shadow_inc_dirs[opts->shadow_inc_count++] = norm_root;
  for (i = 0; i < opts->inc_dirs_count; i++) {
    opts->shadow_inc_dirs[opts->shadow_inc_count++] = opts->inc_dirs_buf[i];
  }

  opts->config.include_dirs = opts->shadow_inc_dirs;
  opts->config.num_include_dirs = opts->shadow_inc_count;
  return CDD_C_SUCCESS;
}

/**
 * @brief Balances any unclosed `(`, `[`, or `{` delimiters at the end of a
 * parent translation-unit prefix `raw[0..len)` in-place inside `buf` (which has
 * capacity `len + 68`) so mid-function `#include "..."` templates parse
 * cleanly.
 *
 * @param[in,out] buf Mutable NUL-terminated prefix buffer (`len` bytes).
 * @param[in] len Initial prefix length.
 * @param[out] out_unclosed_depth Receives initial unclosed delimiter depth.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
cli_balance_preproc_ctx(char *buf, size_t len, int *out_unclosed_depth) {
  char stack[60];
  size_t depth = 0;
  size_t i = 0;
  size_t w = len;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  while (i < len) {
    char c = buf[i];
    if (c == '/' && buf[i + 1] == '*') {
      i += 2;
      while (!(buf[i] == '*' && buf[i + 1] == '/'))
        i++;
      i += 2;
      continue;
    }
    if (c == '/' && buf[i + 1] == '/') {
      while (buf[i] != '\n')
        i++;
      continue;
    }
    if (c == '"' || c == '\'') {
      char q = c;
      i++;
      while (buf[i] != q) {
        if (buf[i] == '\\')
          i++;
        i++;
      }
      i++;
      continue;
    }
    if (c == '#') {
      while (buf[i] != '\n') {
        if (buf[i] == '\\' && buf[i + 1] == '\n')
          i++;
        i++;
      }
      continue;
    }
    if (c == '(' || c == '[' || c == '{') {
      if (depth < sizeof(stack)) {
        stack[depth++] = (c == '(') ? ')' : ((c == '[') ? ']' : '}');
      }
    } else if (c == ')' || c == ']' || c == '}') {
      if (depth > 0 && stack[depth - 1] == c)
        depth--;
    }
    i++;
  }

  *out_unclosed_depth = (int)depth;
  if (depth > 0) {
    buf[w++] = '\n';
    while (depth > 0) {
      char cl = stack[--depth];
      if (cl == '}')
        buf[w++] = ';';
      buf[w++] = cl;
    }
    buf[w] = '\0';
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `filepath` ends with a textual-fragment suffix
 * (`.inc`, `.def`, `.tab`, or `.src.h`).
 *
 * @param[in] filepath File path to inspect.
 * @param[out] out_is_frag_ext Set to 1 if matching fragment suffix, else 0.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t cli_has_fragment_suffix(const char *filepath,
                                                        int *out_is_frag_ext) {
  size_t len = strlen(filepath);
  const char *ext = strrchr(filepath, '.');
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (len >= 6 && strcmp(filepath + len - 6, ".src.h") == 0) {
    *out_is_frag_ext = 1;
    return CDD_C_SUCCESS;
  }
  *out_is_frag_ext =
      (ext != NULL && (strcmp(ext, ".inc") == 0 || strcmp(ext, ".def") == 0 ||
                       strcmp(ext, ".tab") == 0));
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites `#include "<rel>"` directives in `emitted_in` whose target
 * escaped outside `opts->root_dir` so they point via relative path from
 * `dest_path` to their staged destination under `<out_dir>/__cdd_escaped/...`.
 *
 * @param[in] filepath Original input file path.
 * @param[in] dest_path Resolved destination file path for `filepath`.
 * @param[in] emitted_in Emitted C source buffer (transferred or freed).
 * @param[in] opts Active CLI options.
 * @param[out] out_final Receives rewritten buffer (or `emitted_in` unchanged).
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t cli_rewrite_escaped_includes_in_text(
    const char *filepath, const char *dest_path, char *emitted_in,
    const struct cli_cst_options_t *opts, char **out_final) {
  char *cur_dir = NULL;
  char *norm_root = NULL;
  char *buf = NULL;
  size_t cap;
  size_t w = 0;
  const char *p = emitted_in;
  cdd_c_error_t rc;

  *out_final = emitted_in;
  if (!opts->out_dir || !opts->root_dir)
    return CDD_C_SUCCESS;

  rc = fs_path_normalize(opts->root_dir, &norm_root);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = get_dirname(filepath, &cur_dir);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(norm_root);
    return rc;
  }

  cap = 64u;
  buf = (char *)C_CDD_MALLOC(cap);
  if (!buf) {
    C_CDD_FREE(cur_dir);
    C_CDD_FREE(norm_root);
    return CDD_C_ERROR_MEMORY;
  }

  while (*p != '\0') {
    const char *line_s = p;
    const char *scan = p;
    const char *q_open = NULL;
    const char *q_close = NULL;

    while (*scan == ' ' || *scan == '\t')
      scan++;
    if (*scan == '#') {
      scan++;
      while (*scan == ' ' || *scan == '\t')
        scan++;
      if (strncmp(scan, "include", 7) == 0 &&
          (scan[7] == ' ' || scan[7] == '\t' || scan[7] == '"')) {
        scan += 7;
        while (*scan == ' ' || *scan == '\t')
          scan++;
        if (*scan == '"') {
          q_open = scan;
          scan++;
          while (*scan != '\0' && *scan != '\n' && *scan != '"')
            scan++;
          if (*scan == '"' && scan > q_open + 1)
            q_close = scan;
        }
      }
    }

    if (q_close) {
      size_t rl = (size_t)(q_close - (q_open + 1));
      char *rel = (char *)C_CDD_MALLOC(rl + 1u);
      char *raw_cand = NULL;
      char *cand = NULL;
      int is_inside = 0;
      const char *tail = NULL;
      if (!rel) {
        C_CDD_FREE(buf);
        C_CDD_FREE(cur_dir);
        C_CDD_FREE(norm_root);
        return CDD_C_ERROR_MEMORY;
      }
      memcpy(rel, q_open + 1, rl);
      rel[rl] = '\0';
      rc = fs_path_join(cur_dir, rel, &raw_cand);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(rel);
        C_CDD_FREE(buf);
        C_CDD_FREE(cur_dir);
        C_CDD_FREE(norm_root);
        return rc;
      }
      C_CDD_FREE(rel);
      rc = fs_path_normalize(raw_cand, &cand);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(raw_cand);
        C_CDD_FREE(buf);
        C_CDD_FREE(cur_dir);
        C_CDD_FREE(norm_root);
        return rc;
      }
      C_CDD_FREE(raw_cand);
      rc = cli_path_is_under_root(norm_root, cand, &is_inside, &tail);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(cand);
        C_CDD_FREE(buf);
        C_CDD_FREE(cur_dir);
        C_CDD_FREE(norm_root);
        return rc;
      }
      if (!is_inside) {
        FILE *pf = NULL;
#if defined(_MSC_VER)
        if (fopen_s(&pf, cand, "rb") != 0)
          pf = NULL;
#else
        pf = fopen(cand, "rb");
#endif
        if (pf != NULL) {
          char *staged_dest = NULL;
          char *new_rel = NULL;
          size_t pfx_bytes = (size_t)((q_open + 1) - line_s);
          size_t nlen;
          fclose(pf);
          rc = cli_resolve_escaped_stage_path(norm_root, opts->out_dir, cand,
                                              &staged_dest);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(cand);
            C_CDD_FREE(buf);
            C_CDD_FREE(cur_dir);
            C_CDD_FREE(norm_root);
            return rc;
          }
          rc = cli_compute_relative_include(dest_path, staged_dest, &new_rel);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(staged_dest);
            C_CDD_FREE(cand);
            C_CDD_FREE(buf);
            C_CDD_FREE(cur_dir);
            C_CDD_FREE(norm_root);
            return rc;
          }
          C_CDD_FREE(staged_dest);
          nlen = strlen(new_rel);
          if (w + pfx_bytes + nlen + 64u > cap) {
            char *nb;
            cap = (w + pfx_bytes + nlen + 256u) * 2u;
            nb = (char *)C_CDD_REALLOC(buf, cap);
            if (!nb) {
              C_CDD_FREE(new_rel);
              C_CDD_FREE(cand);
              C_CDD_FREE(buf);
              C_CDD_FREE(cur_dir);
              C_CDD_FREE(norm_root);
              return CDD_C_ERROR_MEMORY;
            }
            buf = nb;
          }
          memcpy(buf + w, line_s, pfx_bytes);
          w += pfx_bytes;
          memcpy(buf + w, new_rel, nlen);
          w += nlen;
          C_CDD_FREE(new_rel);
          C_CDD_FREE(cand);
          p = q_close;
          continue;
        }
      }
      C_CDD_FREE(cand);
    }

    {
      const char *line_e = p;
      size_t chunk;
      while (*line_e != '\0' && *line_e != '\n')
        line_e++;
      if (*line_e == '\n')
        line_e++;
      chunk = (size_t)(line_e - line_s);
      if (w + chunk + 2u > cap) {
        char *nb;
        cap = (w + chunk + 256u) * 2u;
        nb = (char *)C_CDD_REALLOC(buf, cap);
        if (!nb) {
          C_CDD_FREE(buf);
          C_CDD_FREE(cur_dir);
          C_CDD_FREE(norm_root);
          return CDD_C_ERROR_MEMORY;
        }
        buf = nb;
      }
      memcpy(buf + w, line_s, chunk);
      w += chunk;
      p = line_e;
    }
  }

  buf[w] = '\0';
  C_CDD_FREE(cur_dir);
  C_CDD_FREE(norm_root);
  C_CDD_FREE(emitted_in);
  *out_final = buf;
  return CDD_C_SUCCESS;
}

/**
 * @brief Recursively discovers and transforms `#include "..."` local headers
 * residing under `opts->root_dir` into `opts->out_dir`.
 *
 * @param[in] filepath Current input file path.
 * @param[in] src_text Raw source text of `filepath`.
 * @param[in] transform_fn Optional single-pass callback (NULL uses pipeline).
 * @param[in,out] opts CLI options owning `visited_hdrs`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t transform_reachable_local_headers(
    const char *filepath, const char *src_text,
    cdd_c_error_t (*transform_fn)(cdd_cst_tree_t *,
                                  const cdd_transform_config_t *),
    struct cli_cst_options_t *opts) {
  const char *p = src_text;
  char *cur_dir = NULL;
  char *norm_root = NULL;
  size_t rlen;
  cdd_c_error_t rc;

  if (!opts->out_dir || !opts->root_dir)
    return CDD_C_SUCCESS;

  rlen = strlen(opts->root_dir);
  while (rlen > 0 && (opts->root_dir[rlen - 1] == '/' ||
                      opts->root_dir[rlen - 1] == '\\')) {
    rlen--;
  }
  if (rlen == 0)
    return CDD_C_SUCCESS;

  rc = fs_path_normalize(opts->root_dir, &norm_root);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rlen = strlen(norm_root);

  rc = get_dirname(filepath, &cur_dir);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(norm_root);
    return rc;
  }

  while (*p != '\0') {
    const char *line_start = p;
    while (*p == ' ' || *p == '\t')
      p++;
    if (*p == '#') {
      const char *q = p + 1;
      while (*q == ' ' || *q == '\t')
        q++;
      if (strncmp(q, "include", 7) == 0 &&
          (q[7] == ' ' || q[7] == '\t' || q[7] == '"')) {
        const char *hq = q + 7;
        while (*hq == ' ' || *hq == '\t')
          hq++;
        if (*hq == '"') {
          char rel[256];
          size_t rl = 0;
          size_t ci;
          hq++;
          while (*hq != '\0' && *hq != '\n' && *hq != '"' &&
                 rl + 1 < sizeof(rel)) {
            rel[rl++] = *hq++;
          }
          rel[rl] = '\0';
          /* Canonicalize candidate paths across `cur_dir`, `-I` dirs in CLI
             order, and `root_dir`, enforcing containment under `norm_root`. */
          if (rl > 0) {
            for (ci = 0; ci < 2 + opts->inc_dirs_count; ci++) {
              const char *base_d = (ci == 0) ? cur_dir
                                   : (ci <= opts->inc_dirs_count)
                                       ? opts->inc_dirs_buf[ci - 1]
                                       : opts->root_dir;
              char *raw_cand = NULL;
              char *cand = NULL;
              FILE *pf = NULL;
              rc = fs_path_join(base_d, rel, &raw_cand);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(norm_root);
                C_CDD_FREE(cur_dir);
                return rc;
              }
              rc = fs_path_normalize(raw_cand, &cand);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(raw_cand);
                C_CDD_FREE(norm_root);
                C_CDD_FREE(cur_dir);
                return rc;
              }
              C_CDD_FREE(raw_cand);
              {
                int is_inside = 0;
                const char *rel_tail = NULL;
                rc = cli_path_is_under_root(norm_root, cand, &is_inside,
                                            &rel_tail);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(cand);
                  C_CDD_FREE(norm_root);
                  C_CDD_FREE(cur_dir);
                  return rc;
                }
                if (is_inside || (ci == 0 && opts->rewrite_escaped_includes)) {
#if defined(_MSC_VER)
                  if (fopen_s(&pf, cand, "rb") != 0)
                    pf = NULL;
#else
                  pf = fopen(cand, "rb");
#endif
                  if (pf != NULL) {
                    size_t vi;
                    int seen = (strcmp(opts->current_primary_norm, cand) == 0);
                    fclose(pf);
                    for (vi = 0; !seen && vi < opts->visited_hdrs_count; vi++) {
                      if (strcmp(opts->visited_hdrs[vi], cand) == 0) {
                        seen = 1;
                      }
                    }
                    if (!seen) {
                      const char *ext = strrchr(cand, '.');
                      int is_frag_ext = 0;
                      int is_c_tmpl;
                      int unclosed_d = 0;
                      char *tmpl_ctx = NULL;
                      const char *saved_ctx = opts->active_preproc_ctx;
                      const char *saved_dir = opts->active_preproc_dir;
                      int saved_inc_d = opts->active_inc_delim_depth;
                      char **nb;
                      rc = cli_has_fragment_suffix(cand, &is_frag_ext);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(cand);
                        C_CDD_FREE(norm_root);
                        C_CDD_FREE(cur_dir);
                        return rc;
                      }
                      is_c_tmpl = is_frag_ext ||
                                  (ext != NULL && (strcmp(ext, ".c") == 0 ||
                                                   strcmp(ext, ".h") == 0));
                      nb = (char **)C_CDD_REALLOC(
                          (void *)opts->visited_hdrs,
                          (opts->visited_hdrs_count + 1) * sizeof(char *));
                      if (!nb) {
                        C_CDD_FREE(cand);
                        C_CDD_FREE(norm_root);
                        C_CDD_FREE(cur_dir);
                        return CDD_C_ERROR_MEMORY;
                      }
                      nb[opts->visited_hdrs_count] = cand;
                      opts->visited_hdrs = nb;
                      opts->visited_hdrs_count++;
                      if (is_c_tmpl) {
                        size_t pfx_len = (size_t)(line_start - src_text);
                        size_t anc_len = saved_ctx ? strlen(saved_ctx) : 0;
                        size_t tot_len =
                            (anc_len > 0 ? anc_len + 1 : 0) + pfx_len;
                        if (tot_len > 0) {
                          tmpl_ctx = (char *)C_CDD_MALLOC(tot_len + 128);
                          if (!tmpl_ctx) {
                            C_CDD_FREE(norm_root);
                            C_CDD_FREE(cur_dir);
                            return CDD_C_ERROR_MEMORY;
                          }
                          if (anc_len > 0) {
                            memcpy(tmpl_ctx, saved_ctx, anc_len);
                            tmpl_ctx[anc_len] = '\n';
                            memcpy(tmpl_ctx + anc_len + 1, src_text, pfx_len);
                          } else {
                            memcpy(tmpl_ctx, src_text, pfx_len);
                          }
                          tmpl_ctx[tot_len] = '\0';
                          rc = cli_balance_preproc_ctx(tmpl_ctx, tot_len,
                                                       &unclosed_d);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(tmpl_ctx);
                            C_CDD_FREE(norm_root);
                            C_CDD_FREE(cur_dir);
                            return rc;
                          }
                          opts->active_preproc_ctx = tmpl_ctx;
                          opts->active_preproc_dir = cur_dir;
                          opts->active_inc_delim_depth =
                              saved_inc_d + unclosed_d;
                        }
                      }
                      rc = process_file_ex(cand, transform_fn, opts);
                      if (rc != CDD_C_SUCCESS) {
                        opts->active_preproc_ctx = saved_ctx;
                        opts->active_preproc_dir = saved_dir;
                        opts->active_inc_delim_depth = saved_inc_d;
                        C_CDD_FREE(tmpl_ctx);
                        C_CDD_FREE(norm_root);
                        C_CDD_FREE(cur_dir);
                        return rc;
                      }
                      opts->active_preproc_ctx = saved_ctx;
                      opts->active_preproc_dir = saved_dir;
                      opts->active_inc_delim_depth = saved_inc_d;
                      C_CDD_FREE(tmpl_ctx);
                      break;
                    }
                    C_CDD_FREE(cand);
                    break;
                  }
                }
              }
              C_CDD_FREE(cand);
            }
          }
        }
      }
    }
    while (*p != '\0' && *p != '\n')
      p++;
    if (*p == '\n')
      p++;
  }

  C_CDD_FREE(norm_root);
  C_CDD_FREE(cur_dir);
  return CDD_C_SUCCESS;
}

/**
 * @brief Converts C99/C++ `// ...` line comments inside `src` into ISO C89
 * `/ * ... * /` block comments while preserving string literals, character
 * literals, and existing block comments verbatim.
 *
 * @param[in] src Null-terminated input source text.
 * @param[out] out_c89 Newly allocated C89-comment-clean string.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static NO_DISCARD cdd_c_error_t cli_sanitize_c89_comments(const char *src,
                                                          char **out_c89) {
  size_t len = strlen(src);
  size_t cap = len * 2u + 32u;
  char *buf = (char *)C_CDD_MALLOC(cap);
  size_t i = 0;
  size_t w = 0;

  if (!buf)
    return CDD_C_ERROR_MEMORY;

  while (i < len) {
    char c = src[i];
    if (c == '"' || c == '\'') {
      char q = c;
      buf[w++] = src[i++];
      while (i < len && src[i] != q) {
        if (src[i] == '\\' && i + 1 < len)
          buf[w++] = src[i++];
        buf[w++] = src[i++];
      }
      if (i < len)
        buf[w++] = src[i++];
      continue;
    }
    if (c == '/' && src[i + 1] == '*') {
      buf[w++] = src[i++];
      buf[w++] = src[i++];
      while (i < len && !(src[i] == '*' && src[i + 1] == '/'))
        buf[w++] = src[i++];
      if (i < len) {
        buf[w++] = src[i++];
        buf[w++] = src[i++];
      }
      continue;
    }
    if (c == '/' && src[i + 1] == '/') {
      i += 2;
      buf[w++] = '/';
      buf[w++] = '*';
      while (i < len && src[i] != '\n' && src[i] != '\r') {
        if (src[i] == '*' && src[i + 1] == '/') {
          buf[w++] = '*';
          buf[w++] = ' ';
          buf[w++] = '/';
          i += 2;
        } else {
          buf[w++] = src[i++];
        }
      }
      buf[w++] = ' ';
      buf[w++] = '*';
      buf[w++] = '/';
      continue;
    }
    buf[w++] = src[i++];
  }
  buf[w] = '\0';
  *out_c89 = buf;
  return CDD_C_SUCCESS;
}

/**
 * @brief Detects C++-only `.h` adapter headers (unconditional top-level
 * `class`, `namespace`, `template<...>`, Qt `signals:`/`slots:`, or
 * `#include <QObject>`/`<iostream>` outside `#ifdef __cplusplus`) and
 * non-standalone textual-fragment files (X-macro tables, comma-separated enum
 * or array initializer lists without standalone declarations) during
 * `--out-dir` staging.
 *
 * @param[in] filepath Input file path.
 * @param[in] src_text Raw input source text.
 * @param[in] is_cxx_ext 1 if `filepath` already has a `.cc`/`.hpp` extension.
 * @param[in] in_out_dir 1 if `--out-dir` mode is active.
 * @param[out] out_is_fragment Set to 1 if non-standalone textual fragment.
 * @param[out] out_is_cxx_hdr Set to 1 if C++-only `.h` header.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t cli_detect_special_source(
    const char *filepath, char *src_text, int is_cxx_ext, int in_out_dir,
    int *out_is_fragment, int *out_is_cxx_hdr) {
  cdd_token_list_t *tlist = NULL;
  const char *ext;
  int is_dot_h;
  int cxx_stack[32];
  int pp_depth = 0;
  int in_cxx_guard = 0;
  int bd = 0;
  int pd = 0;
  int at_stmt_start = 1;
  size_t tok_count = 0;
  size_t semi_count = 0;
  size_t func_body_count = 0;
  int starts_with_frag = 0;
  int top_comma_before_semi = 0;
  int saw_neg_delim = 0;
  int saw_pp_cond = 0;
  int is_cxx_hdr = 0;
  enum cdd_token_kind_t prev_kind = CDD_TOKEN_OTHER;
  size_t i;
  cdd_c_error_t rc;

  *out_is_fragment = 0;
  *out_is_cxx_hdr = 0;
  if (!in_out_dir || is_cxx_ext)
    return CDD_C_SUCCESS;

  ext = strrchr(filepath, '.');
  is_dot_h = (ext != NULL && strcmp(ext, ".h") == 0);

  rc = cdd_lexer_tokenize(az_span_create_from_str(src_text), &tlist);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i < tlist->size; i++) {
    const cdd_token_t *t = &tlist->tokens[i];
    enum cdd_token_kind_t tk = t->kind;

    if (tk == CDD_TOKEN_EOF)
      break;

    if (t->start[0] == '#') {
      int has_cpl = 0;
      int has_bang = 0;
      size_t k;
      for (k = 0; k + 11 <= t->length; k++) {
        if (t->start[k] == '!')
          has_bang = 1;
        if (memcmp(t->start + k, "__cplusplus", 11) == 0) {
          has_cpl = 1;
          break;
        }
      }
      if (tk == CDD_TOKEN_PREPROC_IFDEF || tk == CDD_TOKEN_PREPROC_IFNDEF) {
        int st = 0;
        saw_pp_cond = 1;
        if (has_cpl) {
          st = (tk == CDD_TOKEN_PREPROC_IFNDEF || has_bang) ? -1 : 1;
        }
        cxx_stack[pp_depth & 31] = st;
        pp_depth++;
      } else if ((tk == CDD_TOKEN_PREPROC_ELSE ||
                  tk == CDD_TOKEN_PREPROC_ELIF) &&
                 pp_depth > 0) {
        int prev_st = cxx_stack[(pp_depth - 1) & 31];
        cxx_stack[(pp_depth - 1) & 31] =
            has_cpl ? (has_bang ? -1 : 1) : -prev_st;
      } else if (tk == CDD_TOKEN_PREPROC_ENDIF && pp_depth > 0) {
        pp_depth--;
      }
      {
        int d;
        in_cxx_guard = 0;
        for (d = 0; d < pp_depth; d++) {
          if (cxx_stack[d & 31] == 1)
            in_cxx_guard = 1;
        }
      }
      if (tk == CDD_TOKEN_PREPROC_INCLUDE && !in_cxx_guard && is_dot_h) {
        static const char *const k_cxx_std[] = {"iostream", "vector", "string",
                                                "memory"};
        for (k = 0; k < t->length; k++) {
          if (t->start[k] == '<') {
            const uint8_t *hb = t->start + k + 1;
            size_t hl = 0;
            size_t hi;
            while (k + 1 + hl < t->length && hb[hl] != '>')
              hl++;
            if (hl >= 2 && hb[0] == 'Q' && hb[1] >= 'A' && hb[1] <= 'Z') {
              is_cxx_hdr = 1;
            }
            for (hi = 0; hi < sizeof(k_cxx_std) / sizeof(k_cxx_std[0]); hi++) {
              size_t sl = strlen(k_cxx_std[hi]);
              if (hl == sl && memcmp(hb, k_cxx_std[hi], sl) == 0)
                is_cxx_hdr = 1;
            }
            break;
          }
        }
      }
      continue;
    }

    tok_count++;
    if (tok_count == 1 && (tk == CDD_TOKEN_LBRACE || tk == CDD_TOKEN_COMMA ||
                           tk == CDD_TOKEN_STRING || tk == CDD_TOKEN_CHAR ||
                           tk == CDD_TOKEN_NUMBER)) {
      starts_with_frag = 1;
    }

    if (!in_cxx_guard && is_dot_h) {
      if (bd == 0 && pd == 0 && at_stmt_start &&
          (tk == CDD_TOKEN_KEYWORD_CLASS || tk == CDD_TOKEN_KEYWORD_NAMESPACE ||
           tk == CDD_TOKEN_KEYWORD_TEMPLATE)) {
        is_cxx_hdr = 1;
      } else if (bd > 0 && pd == 0 && tk == CDD_TOKEN_IDENTIFIER &&
                 ((t->length == 7 && memcmp(t->start, "signals", 7) == 0) ||
                  (t->length == 5 && memcmp(t->start, "slots", 5) == 0)) &&
                 tlist->tokens[i + 1].kind == CDD_TOKEN_COLON) {
        is_cxx_hdr = 1;
      }
    }

    if (tk == CDD_TOKEN_SEMICOLON) {
      semi_count++;
      at_stmt_start = 1;
    } else if (tk == CDD_TOKEN_COMMA && bd == 0 && pd == 0 && semi_count == 0) {
      top_comma_before_semi = 1;
    } else if (tk == CDD_TOKEN_LBRACE) {
      if (bd == 0 && pd == 0 && prev_kind == CDD_TOKEN_RPAREN)
        func_body_count++;
      bd++;
      at_stmt_start = 1;
    } else if (tk == CDD_TOKEN_RBRACE) {
      if (bd > 0)
        bd--;
      else if (!saw_pp_cond)
        saw_neg_delim = 1;
      at_stmt_start = 1;
    } else {
      if (tk == CDD_TOKEN_LPAREN || tk == CDD_TOKEN_LBRACKET)
        pd++;
      else if (tk == CDD_TOKEN_RPAREN || tk == CDD_TOKEN_RBRACKET) {
        if (pd > 0)
          pd--;
        else if (!saw_pp_cond)
          saw_neg_delim = 1;
      }
      at_stmt_start = 0;
    }
    prev_kind = tk;
  }

  if (is_cxx_hdr) {
    *out_is_cxx_hdr = 1;
  } else if (tok_count > 0 &&
             (starts_with_frag || top_comma_before_semi || saw_neg_delim ||
              (!saw_pp_cond && (bd != 0 || pd != 0)) ||
              (semi_count == 0 && func_body_count == 0))) {
    *out_is_fragment = 1;
  }
  return cdd_lexer_free_token_list(tlist);
}

/**
 * @brief Checks whether `filepath` has a C++ source or header extension.
 *
 * @param[in] filepath Input file path string.
 * @param[out] out_is_cxx Receives 1 if `.cc`, `.cpp`, `.cxx`, `.hh`, `.hpp`, or
 * `.hxx`, else 0.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t is_cxx_filepath(const char *filepath, int *out_is_cxx) {
  const char *ext;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  ext = strrchr(filepath, '.');
  if (!ext) {
    *out_is_cxx = 0;
    return CDD_C_SUCCESS;
  }
  *out_is_cxx = (strcmp(ext, ".cc") == 0 || strcmp(ext, ".cpp") == 0 ||
                 strcmp(ext, ".cxx") == 0 || strcmp(ext, ".hh") == 0 ||
                 strcmp(ext, ".hpp") == 0 || strcmp(ext, ".hxx") == 0);
  return CDD_C_SUCCESS;
}

/**
 * @brief Runs C++-safe CST lowering passes (`gnu_standardize_ranges` and
 * `cdd_transform_msvc`) on a C++ translation unit or header.
 *
 * @param[in,out] tree CST tree to transform.
 * @param[in] pass_mask Active `CDD_PASS_*` bitmask.
 * @param[in] config Transformation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static cdd_c_error_t
cdd_transform_cxx_pipeline(cdd_cst_tree_t *tree, unsigned int pass_mask,
                           const cdd_transform_config_t *config) {
  cdd_c_error_t rc;
  int ran_gnu = 0;

  if (pass_mask & CDD_PASS_GNU) {
    rc = gnu_standardize_ranges(tree);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    ran_gnu = 1;
  }
  if (pass_mask & CDD_PASS_MSVC_PORT) {
    if (ran_gnu) {
      rc = cdd_cst_reparse_in_place(tree);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
    }
    rc = cdd_transform_msvc(tree, config);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Dispatches a single CST tree through `transform_fn`, the C++ pipeline,
 * or the standard C multi-pass pipeline while binding and restoring `tu_stem`
 * and `is_header_tu`.
 *
 * @param[in,out] tree Parsed CST tree.
 * @param[in] is_cxx 1 if input file is a C++ source/header.
 * @param[in] file_stem Optional heap TU stem string (freed by caller).
 * @param[in] cur_is_hdr 1 if input file is a header file.
 * @param[in] transform_fn Optional single-pass callback (or NULL).
 * @param[in,out] opts CLI options and transformation configuration.
 * @return CDD_C_SUCCESS on success, or error code from transformation pass.
 */
static NO_DISCARD cdd_c_error_t cli_invoke_file_transform(
    cdd_cst_tree_t *tree, int is_cxx, const char *file_stem, int cur_is_hdr,
    cdd_c_error_t (*transform_fn)(cdd_cst_tree_t *,
                                  const cdd_transform_config_t *),
    struct cli_cst_options_t *opts) {
  const char *saved_stem = opts->config.tu_stem;
  int saved_is_hdr = opts->config.is_header_tu;
  cdd_c_error_t rc;

  if (file_stem) {
    opts->config.tu_stem = file_stem;
    opts->config.is_header_tu = cur_is_hdr;
  }
  if (transform_fn) {
    rc = transform_fn(tree, &opts->config);
    if (rc != CDD_C_SUCCESS) {
      opts->config.tu_stem = saved_stem;
      opts->config.is_header_tu = saved_is_hdr;
      return rc;
    }
  } else if (is_cxx) {
    rc = cdd_transform_cxx_pipeline(tree, opts->pass_mask, &opts->config);
    if (rc != CDD_C_SUCCESS) {
      opts->config.tu_stem = saved_stem;
      opts->config.is_header_tu = saved_is_hdr;
      return rc;
    }
  } else {
    rc = cdd_transform_pipeline(tree, opts->pass_mask, &opts->config);
    if (rc != CDD_C_SUCCESS) {
      opts->config.tu_stem = saved_stem;
      opts->config.is_header_tu = saved_is_hdr;
      return rc;
    }
  }
  opts->config.tu_stem = saved_stem;
  opts->config.is_header_tu = saved_is_hdr;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses, transforms (via single pass or multi-pass pipeline), and
 * emits or audits a single C input (file or stdin).
 *
 * @param[in] filepath Path to C file, or `"-"` when reading from `stdin`.
 * @param[in] transform_fn Optional single-pass callback (NULL uses pipeline).
 * @param[in,out] opts CLI options and transformation configuration.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t
process_file_ex(const char *filepath,
                cdd_c_error_t (*transform_fn)(cdd_cst_tree_t *,
                                              const cdd_transform_config_t *),
                struct cli_cst_options_t *opts) {
  char *str = NULL;
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  int read_stdin = (opts->from_stdin || strcmp(filepath, "-") == 0);

  if (read_stdin) {
    size_t stdin_sz = 0;
    rc = read_from_fh(stdin, &str, &stdin_sz);
    if (rc != CDD_C_SUCCESS) {
      fprintf(stderr, "Error reading from stdin\n");
      return rc;
    }
  } else {
    FILE *f;
    long fsize;
#if defined(_MSC_VER)
    if (fopen_s(&f, filepath, "rb") != 0)
      f = NULL;
#else
    f = fopen(filepath, "rb");
#endif
    if (!f) {
      fprintf(stderr, "Error opening %s\n", filepath);
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    fseek(f, 0, SEEK_END);
    fsize = ftell(f);
    fseek(f, 0, SEEK_SET);

    str = (char *)C_CDD_MALLOC((size_t)fsize + 1);
    if (!str) {
      fclose(f);
      C_CDD_LOG_DEBUG("ENOMEM: OOM\n");
      return CDD_C_ERROR_MEMORY;
    }
    {
      size_t bytes = fread(str, 1, (size_t)fsize, f);
      str[bytes] = '\0';
    }
    fclose(f);
  }

  {
    int is_cxx = 0;
    int is_fragment = 0;
    int is_cxx_hdr = 0;
    int want_c89_comments = opts->config.target_c89;

    if (!read_stdin) {
      rc = is_cxx_filepath(filepath, &is_cxx);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(str);
        return rc;
      }
      rc = cli_detect_special_source(filepath, str, is_cxx,
                                     opts->out_dir != NULL, &is_fragment,
                                     &is_cxx_hdr);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(str);
        return rc;
      }
    }

    if (is_cxx_hdr || is_fragment) {
      rc = (!is_cxx_hdr && want_c89_comments)
               ? cli_sanitize_c89_comments(str, &out)
               : c_cdd_strdup(str, &out);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(str);
        return rc;
      }
    } else {
      char *file_dir = NULL;
      char *file_stem = NULL;
      int cur_is_hdr = 0;

      rc = cdd_cst_parse(az_span_create_from_str(str), &tree);
      if (rc != CDD_C_SUCCESS) {
        fprintf(stderr, "Error parsing %s\n", filepath);
        C_CDD_FREE(str);
        return rc;
      }
      if (!read_stdin) {
        rc = get_dirname(filepath, &file_dir);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(str);
          return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
        }
        rc = cli_extract_tu_stem_and_hdr(filepath, &file_stem, &cur_is_hdr);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(file_dir);
          C_CDD_FREE(str);
          return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
        }
      }
      tree->source_dir = file_dir;
      tree->parent_preproc_ctx = opts->active_preproc_ctx;
      tree->parent_preproc_dir = opts->active_preproc_dir;

      rc = cli_invoke_file_transform(tree, is_cxx, file_stem, cur_is_hdr,
                                     transform_fn, opts);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(file_stem);
        fprintf(stderr, "Error transforming %s\n", filepath);
        C_CDD_FREE(file_dir);
        C_CDD_FREE(str);
        return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
      }
      C_CDD_FREE(file_stem);

      rc = cdd_cst_emit(tree, &out);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(file_dir);
        fprintf(stderr, "Error emitting %s\n", filepath);
        C_CDD_FREE(str);
        return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
      }
      C_CDD_FREE(file_dir);
      rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_tree_free(tree));
    }
  }

  if (opts->to_stdout || (read_stdin && !opts->out_file && !opts->out_dir)) {
    size_t out_len = strlen(out);
    size_t written = fwrite(out, 1, out_len, stdout);
#ifdef CDD_BUILD_TESTS
    if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
      written = out_len + 1;
#endif
    if (written != out_len) {
      C_CDD_FREE(str);
      C_CDD_FREE(out);
      return cdd_c_keep_err(CDD_C_ERROR_IO, rc_free);
    }
    rc = CDD_C_SUCCESS;
  } else if (opts->out_file || opts->out_dir) {
    char *dest_path = NULL;
    rc = resolve_output_filepath(filepath, opts, &dest_path);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(str);
      C_CDD_FREE(out);
      return cdd_c_keep_err(rc, rc_free);
    }
    if (!read_stdin && opts->rewrite_escaped_includes) {
      char *rewritten = NULL;
      rc = cli_rewrite_escaped_includes_in_text(filepath, dest_path, out, opts,
                                                &rewritten);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(dest_path);
        C_CDD_FREE(str);
        C_CDD_FREE(out);
        return cdd_c_keep_err(rc, rc_free);
      }
      out = rewritten;
    }
    rc = write_out_of_tree_file(dest_path, out, opts->is_dry_run);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(dest_path);
      C_CDD_FREE(str);
      C_CDD_FREE(out);
      return cdd_c_keep_err(rc, rc_free);
    }
    C_CDD_FREE(dest_path);
    if (!read_stdin && opts->transform_local_includes) {
      rc = transform_reachable_local_headers(filepath, str, transform_fn, opts);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(str);
        C_CDD_FREE(out);
        return cdd_c_keep_err(rc, rc_free);
      }
    }
    rc = CDD_C_SUCCESS;
  } else if (opts->is_audit) {
    if (strcmp(str, out) != 0) {
      fprintf(stdout, "%s needs formatting/fixes.\n", filepath);
      rc = CDD_C_ERROR_UNKNOWN;
    } else {
      rc = CDD_C_SUCCESS;
    }
  } else {
    if (strcmp(str, out) != 0) {
      if (opts->is_dry_run) {
        fprintf(stdout, "Would fix %s (dry run).\n", filepath);
        rc = CDD_C_SUCCESS;
      } else {
        FILE *out_f;
#if defined(_MSC_VER)
        if (fopen_s(&out_f, filepath, "wb") != 0)
          out_f = NULL;
#else
        out_f = fopen(filepath, "wb");
#endif
        if (!out_f) {
          fprintf(stderr, "Error opening %s for writing\n", filepath);
          C_CDD_FREE(str);
          C_CDD_FREE(out);
          return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc_free);
        }
        {
          size_t out_len = strlen(out);
          size_t written = fwrite(out, 1, out_len, out_f);
#ifdef CDD_BUILD_TESTS
          if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
            written = out_len + 1;
#endif
          fclose(out_f);
          if (written != out_len) {
            C_CDD_FREE(str);
            C_CDD_FREE(out);
            return cdd_c_keep_err(CDD_C_ERROR_IO, rc_free);
          }
        }
        fprintf(stdout, "Fixed %s\n", filepath);
        rc = CDD_C_SUCCESS;
      }
    } else {
      rc = CDD_C_SUCCESS;
    }
  }

  C_CDD_FREE(str);
  C_CDD_FREE(out);
  return cdd_c_keep_err(rc, rc_free);
}

/**
 * @brief Extracts the value for a recognized `--key=val` or `--key val` CLI
 * option.
 *
 * @param[in] argc Total argument count.
 * @param[in] argv Argument vector.
 * @param[in,out] idx Current argument index (incremented if next token used).
 * @param[in] plen Length of matched `--key` prefix.
 * @param[out] out_val Extracted value string.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT if missing
 * or empty value.
 */
static cdd_c_error_t extract_opt_value(int argc, char **argv, int *idx,
                                       size_t plen, const char **out_val) {
  const char *arg = argv[*idx];
  *out_val = NULL;

  if (arg[plen] == '\0') {
    if (*idx + 1 >= argc) {
      fprintf(stderr, "Missing value for %s\n", arg);
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    *idx += 1;
    *out_val = argv[*idx];
    return CDD_C_SUCCESS;
  }

  if (arg[plen + 1] == '\0') {
    fprintf(stderr, "Empty value for %.*s\n", (int)plen, arg);
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  *out_val = arg + plen + 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a single common CLI flag into `cli_cst_options_t`.
 *
 * @param[in] argc Argument count.
 * @param[in] argv Argument vector.
 * @param[in,out] idx Current index in `argv`.
 * @param[in,out] opts Options struct to populate.
 * @param[out] out_consumed Set to 1 if `argv[*idx]` was a recognized flag.
 * @return CDD_C_SUCCESS on success, or error code on invalid option value.
 */
static cdd_c_error_t parse_common_cst_flag(int argc, char **argv, int *idx,
                                           struct cli_cst_options_t *opts,
                                           int *out_consumed) {
  static const char *const k_kv_keys[] = {"--output",
                                          "--out-dir",
                                          "--root-dir",
                                          "--indent-width",
                                          "--passes",
                                          "--target-msvc",
                                          "--msvc-ver",
                                          "--vla-mode",
                                          "--safe-crt",
                                          "--rename-main",
                                          "--include-dir",
                                          "--depfile",
                                          "--dll-export-macro",
                                          "--dll-exports-guard",
                                          "--dll-static-guard",
                                          "--dll-data-symbol",
                                          "--dll-data-symbols",
                                          "--define",
                                          "--undef",
                                          "--config-guard",
                                          "--guard-name",
                                          "--prepend-include",
                                          "--prepend-header",
                                          "--append-include",
                                          "--include-header",
                                          "--extract-ac-init",
                                          "--tarball-version",
                                          "--subst",
                                          "--subst-file",
                                          "--gnulib-snippet-dir",
                                          "--multicall-prefix",
                                          "--emit-reset-fn",
                                          "--emit-tu-reset-prefix",
                                          "--reset-helper-call",
                                          "--null-guard-fn",
                                          "--track-lifecycle",
                                          "--hook-calls"};
  const char *arg = argv[*idx];
  const char *val = NULL;
  size_t k;
  cdd_c_error_t rc;

  *out_consumed = 1;

  if (strcmp(arg, "--audit") == 0) {
    opts->is_audit = 1;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--fix") == 0) {
    opts->is_fix = 1;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--dry-run") == 0) {
    opts->is_dry_run = 1;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--stdin") == 0) {
    opts->from_stdin = 1;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--stdout") == 0) {
    opts->to_stdout = 1;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--flat") == 0) {
    opts->is_flat = 1;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--use-tabs") == 0) {
    opts->config.use_tabs = 1;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--target-c89") == 0) {
    opts->config.target_c89 = 1;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--target-c99") == 0) {
    opts->config.target_c99 = 1;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--with-auto-win-msvc") == 0) {
    opts->config.with_auto_win_msvc |=
        (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE |
         CDD_AWM_FLAG_BSD_COMPAT);
    if (opts->pass_mask & CDD_PASS_GNU) {
      opts->pass_mask |= CDD_PASS_MACROS;
    }
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--llp64-safe") == 0) {
    opts->config.with_auto_win_msvc |= CDD_AWM_FLAG_LLP64_SAFE;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--bsd-compat") == 0) {
    opts->config.with_auto_win_msvc |= CDD_AWM_FLAG_BSD_COMPAT;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--transform-local-includes") == 0) {
    opts->transform_local_includes = 1;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--rewrite-escaped-relative-includes") == 0) {
    opts->rewrite_escaped_includes = 1;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--fallback-alloca") == 0 ||
      strcmp(arg, "--fallback-malloc") == 0) {
    opts->config.vla_mode = CDD_VLA_MODE_MALLOC;
    opts->config.fallback_vla_to_malloc = 1;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--autoconf-config-h") == 0) {
    opts->config.is_autoconf_config_h = 1;
    opts->pass_mask |= CDD_PASS_GNULIB;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--gnulib-default-zero") == 0) {
    opts->config.gnulib_default_zero = 1;
    opts->pass_mask |= CDD_PASS_GNULIB;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--glibc-to-gnulib") == 0) {
    opts->config.glibc_to_gnulib = 1;
    opts->pass_mask |= CDD_PASS_GNULIB;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--normalize-main-signature") == 0) {
    opts->config.normalize_main_signature = 1;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--multicall-rename-statics") == 0) {
    opts->config.multicall_rename_statics = 1;
    return CDD_C_SUCCESS;
  }
  if (strcmp(arg, "--emit-tu-reset") == 0) {
    opts->config.emit_tu_reset = 1;
    opts->pass_mask |= CDD_PASS_TESTABLE;
    return CDD_C_SUCCESS;
  }

  if (strcmp(arg, "-o") == 0) {
    if (*idx + 1 >= argc) {
      fprintf(stderr, "Missing value for -o\n");
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    *idx += 1;
    opts->out_file = argv[*idx];
    return CDD_C_SUCCESS;
  }

  if (arg[0] == '-' && arg[1] == 'I') {
    if (arg[2] != '\0') {
      return append_include_dir(opts, arg + 2);
    }
    if (*idx + 1 >= argc) {
      fprintf(stderr, "Missing value for -I\n");
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    *idx += 1;
    return append_include_dir(opts, argv[*idx]);
  }

  if (arg[0] == '-' && arg[1] == 'D') {
    if (arg[2] != '\0') {
      return cli_parse_define_spec(opts, arg + 2);
    }
    if (*idx + 1 >= argc) {
      fprintf(stderr, "Missing value for -D\n");
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    *idx += 1;
    return cli_parse_define_spec(opts, argv[*idx]);
  }

  if (arg[0] == '-' && arg[1] == 'U') {
    if (arg[2] != '\0') {
      return cli_parse_undef_spec(opts, arg + 2);
    }
    if (*idx + 1 >= argc) {
      fprintf(stderr, "Missing value for -U\n");
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    *idx += 1;
    return cli_parse_undef_spec(opts, argv[*idx]);
  }

  for (k = 0; k < sizeof(k_kv_keys) / sizeof(k_kv_keys[0]); k++) {
    size_t plen = strlen(k_kv_keys[k]);
    if (strncmp(arg, k_kv_keys[k], plen) == 0 &&
        (arg[plen] == '\0' || arg[plen] == '=')) {
      rc = extract_opt_value(argc, argv, idx, plen, &val);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      switch (k) {
      case 0:
        opts->out_file = val;
        return CDD_C_SUCCESS;
      case 1:
        opts->out_dir = val;
        return CDD_C_SUCCESS;
      case 2:
        opts->root_dir = val;
        return CDD_C_SUCCESS;
      case 3:
        opts->config.indent_width = atoi(val);
        return CDD_C_SUCCESS;
      case 4: {
        return parse_pass_list(val, &opts->pass_mask);
      }
      case 5: {
        return parse_target_profile(val, &opts->config);
      }
      case 6: {
        int ver = atoi(val);
        if (ver <= 0) {
          fprintf(stderr, "Invalid --msvc-ver value: %s\n", val);
          return CDD_C_ERROR_INVALID_ARGUMENT;
        }
        opts->config.msvc_ver = ver;
        return CDD_C_SUCCESS;
      }
      case 7: {
        return parse_vla_mode(val, &opts->config);
      }
      case 8: {
        return parse_safe_crt_mode(val, opts);
      }
      case 9:
        opts->config.rename_main = val;
        return CDD_C_SUCCESS;
      case 10: {
        return append_include_dir(opts, val);
      }
      case 11:
        opts->depfile = val;
        return CDD_C_SUCCESS;
      case 12:
        opts->config.dll_export_macro = val;
        return CDD_C_SUCCESS;
      case 13:
        opts->config.dll_exports_guard = val;
        return CDD_C_SUCCESS;
      case 14:
        opts->config.dll_static_guard = val;
        return CDD_C_SUCCESS;
      case 15: {
        return append_dll_data_symbol(opts, val, strlen(val));
      }
      case 16: {
        return parse_dll_data_symbols_csv(opts, val);
      }
      case 17: {
        return cli_parse_define_spec(opts, val);
      }
      case 18: {
        return cli_parse_undef_spec(opts, val);
      }
      case 19:
      case 20:
        opts->config.config_guard = val;
        opts->pass_mask |= CDD_PASS_GNULIB;
        return CDD_C_SUCCESS;
      case 21:
      case 22: {
        rc = cli_append_str_item(&opts->prepend_inc_buf,
                                 &opts->prepend_inc_count, val, strlen(val));
        if (rc != CDD_C_SUCCESS)
          return rc;
        opts->config.prepend_includes =
            (const char *const *)opts->prepend_inc_buf;
        opts->config.num_prepend_includes = opts->prepend_inc_count;
        opts->pass_mask |= CDD_PASS_GNULIB;
        return CDD_C_SUCCESS;
      }
      case 23:
      case 24: {
        rc = cli_append_str_item(&opts->append_inc_buf, &opts->append_inc_count,
                                 val, strlen(val));
        if (rc != CDD_C_SUCCESS)
          return rc;
        opts->config.append_includes =
            (const char *const *)opts->append_inc_buf;
        opts->config.num_append_includes = opts->append_inc_count;
        opts->pass_mask |= CDD_PASS_GNULIB;
        return CDD_C_SUCCESS;
      }
      case 25:
        opts->extract_ac_init_path = val;
        opts->pass_mask |= CDD_PASS_GNULIB;
        return CDD_C_SUCCESS;
      case 26:
        opts->tarball_version_path = val;
        opts->pass_mask |= CDD_PASS_GNULIB;
        return CDD_C_SUCCESS;
      case 27: {
        return cli_parse_subst_spec(opts, val);
      }
      case 28: {
        rc = cli_append_kv_pair(&opts->raw_substs_buf, &opts->raw_substs_count,
                                NULL, 0u, val, strlen(val));
        if (rc != CDD_C_SUCCESS)
          return rc;
        opts->pass_mask |= CDD_PASS_GNULIB;
        return CDD_C_SUCCESS;
      }
      case 29:
        opts->config.gnulib_snippet_dir = val;
        opts->pass_mask |= CDD_PASS_GNULIB;
        return CDD_C_SUCCESS;
      case 30:
        opts->config.multicall_prefix = val;
        return CDD_C_SUCCESS;
      case 31:
        opts->config.emit_reset_fn = val;
        opts->pass_mask |= CDD_PASS_TESTABLE;
        return CDD_C_SUCCESS;
      case 32:
        opts->config.emit_tu_reset_prefix = val;
        opts->config.emit_tu_reset = 1;
        opts->pass_mask |= CDD_PASS_TESTABLE;
        return CDD_C_SUCCESS;
      case 33: {
        return cli_parse_reset_helper_spec(opts, val);
      }
      case 34: {
        rc = cli_append_str_item(&opts->null_guards_buf,
                                 &opts->null_guards_count, val, strlen(val));
        if (rc != CDD_C_SUCCESS)
          return rc;
        opts->config.null_guard_fns =
            (const char *const *)opts->null_guards_buf;
        opts->config.num_null_guard_fns = opts->null_guards_count;
        opts->pass_mask |= CDD_PASS_TESTABLE;
        return CDD_C_SUCCESS;
      }
      case 35: {
        return cli_parse_lifecycle_spec(opts, val);
      }
      default: {
        return cli_parse_hook_calls_spec(opts, val);
      }
      }
    }
  }

  *out_consumed = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a Ninja/Makefile-escaped path (escaping spaces with `\ `) to
 * `buf` at `*io_w`.
 *
 * @param[out] buf Destination character buffer.
 * @param[in,out] io_w Current write offset in `buf`.
 * @param[in] path Path string to escape and append.
 * @return CDD_C_SUCCESS on success.
 */
static NO_DISCARD cdd_c_error_t depfile_append_escaped(char *buf, size_t *io_w,
                                                       const char *path) {
  size_t k;
  size_t w = *io_w;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (k = 0; path[k] != '\0'; k++) {
    if (path[k] == ' ')
      buf[w++] = '\\';
    buf[w++] = (path[k] == '\\') ? '/' : path[k];
  }
  *io_w = w;
  return CDD_C_SUCCESS;
}

/**
 * @brief Emits a Ninja / Makefile `.d` dependency file listing the primary
 * transformed output target, input source file(s), and every transitive local
 * header discovered via `--transform-local-includes`.
 *
 * @param[in] first_input Primary input file path.
 * @param[in] opts CLI options containing `depfile` and `visited_hdrs`.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static NO_DISCARD cdd_c_error_t emit_cli_depfile(
    const char *first_input, const struct cli_cst_options_t *opts) {
  char *target_path = NULL;
  const char *eff_target = first_input;
  char *dep_buf = NULL;
  size_t cap = 64u;
  size_t w = 0;
  size_t vi;
  cdd_c_error_t rc;

  if (opts->is_dry_run)
    return CDD_C_SUCCESS;

  if (opts->out_file || opts->out_dir) {
    rc = resolve_output_filepath(first_input, opts, &target_path);
    if (rc != CDD_C_SUCCESS)
      return rc;
    eff_target = target_path;
  }

  cap += strlen(eff_target) * 2u + strlen(first_input) * 2u;
  for (vi = 0; vi < opts->visited_hdrs_count; vi++) {
    cap += strlen(opts->visited_hdrs[vi]) * 2u + 4u;
  }

  dep_buf = (char *)C_CDD_MALLOC(cap);
  if (!dep_buf) {
    C_CDD_FREE(target_path);
    return CDD_C_ERROR_MEMORY;
  }

  rc = depfile_append_escaped(dep_buf, &w, eff_target);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(target_path);
    C_CDD_FREE(dep_buf);
    return rc;
  }
  C_CDD_FREE(target_path);
  dep_buf[w++] = ':';
  dep_buf[w++] = ' ';
  rc = depfile_append_escaped(dep_buf, &w, first_input);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(dep_buf);
    return rc;
  }
  for (vi = 0; vi < opts->visited_hdrs_count; vi++) {
    dep_buf[w++] = ' ';
    rc = depfile_append_escaped(dep_buf, &w, opts->visited_hdrs[vi]);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(dep_buf);
      return rc;
    }
  }
  dep_buf[w++] = '\n';
  dep_buf[w] = '\0';

  rc = write_out_of_tree_file(opts->depfile, dep_buf, 0);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(dep_buf);
    return rc;
  }
  C_CDD_FREE(dep_buf);
  return CDD_C_SUCCESS;
}

/**
 * @brief Pre-scans a single applet `.c` or `.h` file (and optionally its
 * reachable local `#include "..."` headers) to discover external-linkage
 * symbols for `--multicall-prefix`.
 *
 * @param[in] filepath Path to `.c` or `.h` file to inspect.
 * @param[in,out] opts CLI options owning `mc_syms_buf`.
 * @param[in,out] io_seen Canonical path vector of already-visited files.
 * @param[in,out] io_nseen Count of entries in `*io_seen`.
 * @return CDD_C_SUCCESS on success, or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t
cli_prescan_multicall_one(const char *filepath, struct cli_cst_options_t *opts,
                          char ***io_seen, size_t *io_nseen) {
  char *norm_fp = NULL;
  char *src = NULL;
  cdd_cst_tree_t *tree = NULL;
  size_t si;
  int is_cxx = 0;
  int is_frag = 0;
  int is_cxx_hdr = 0;
  int is_hdr = 0;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = fs_path_normalize(filepath, &norm_fp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (si = 0u; si < *io_nseen; si++) {
    if (strcmp((*io_seen)[si], norm_fp) == 0) {
      C_CDD_FREE(norm_fp);
      return CDD_C_SUCCESS;
    }
  }
  rc = cli_append_str_item(io_seen, io_nseen, norm_fp, strlen(norm_fp));
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(norm_fp);
    return rc;
  }
  C_CDD_FREE(norm_fp);

  {
    FILE *probe = NULL;
    size_t src_sz = 0u;
#if defined(_MSC_VER)
    if (fopen_s(&probe, filepath, "rb") != 0)
      probe = NULL;
#else
    probe = fopen(filepath, "rb");
#endif
    if (!probe) {
      return CDD_C_SUCCESS;
    }
    fclose(probe);
    rc = read_to_file(filepath, "rb", &src, &src_sz);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  rc = is_cxx_filepath(filepath, &is_cxx);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(src);
    return rc;
  }
  rc = cli_detect_special_source(filepath, src, is_cxx, opts->out_dir != NULL,
                                 &is_frag, &is_cxx_hdr);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(src);
    return rc;
  }
  if (is_cxx || is_frag || is_cxx_hdr) {
    C_CDD_FREE(src);
    return CDD_C_SUCCESS;
  }

  rc = cdd_cst_parse(az_span_create_from_str(src), &tree);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(src);
    return rc;
  }

  {
    const char *ext = strrchr(filepath, '.');
    if (ext && (strcmp(ext, ".h") == 0 || strcmp(ext, ".H") == 0)) {
      is_hdr = 1;
    }
  }

  rc = cdd_multicall_collect_symbols(tree, &opts->config, is_hdr,
                                     &opts->mc_syms_buf, &opts->mc_syms_count);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(src);
    return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
  }

  if (opts->transform_local_includes) {
    char *base_d = NULL;
    char *norm_root = NULL;
    size_t ti;

    rc = get_dirname(filepath, &base_d);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(src);
      return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
    }
    if (opts->root_dir) {
      rc = fs_path_normalize(opts->root_dir, &norm_root);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(base_d);
        C_CDD_FREE(src);
        return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
      }
    }

    for (ti = 0u; ti < tree->base_tokens->size; ti++) {
      const cdd_token_t *tk = &tree->base_tokens->tokens[ti];
      if (tk->kind == CDD_TOKEN_PREPROC_INCLUDE) {
        const char *q1 = (const char *)memchr(tk->start, '"', tk->length);
        if (q1) {
          size_t rem =
              tk->length - (size_t)((const uint8_t *)q1 - tk->start) - 1u;
          const char *q2 = (const char *)memchr(q1 + 1, '"', rem);
          if (q2 && q2 > q1 + 1) {
            char *rel = NULL;
            char *raw_cand = NULL;
            char *norm_cand = NULL;
            size_t rlen = (size_t)(q2 - (q1 + 1));
            rel = (char *)C_CDD_MALLOC(rlen + 1u);
            if (!rel) {
              C_CDD_FREE(norm_root);
              C_CDD_FREE(base_d);
              C_CDD_FREE(src);
              return cdd_c_keep_err(CDD_C_ERROR_MEMORY,
                                    cdd_cst_tree_free(tree));
            }
            memcpy(rel, q1 + 1, rlen);
            rel[rlen] = '\0';

            rc = fs_path_join(base_d, rel, &raw_cand);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(rel);
              C_CDD_FREE(norm_root);
              C_CDD_FREE(base_d);
              C_CDD_FREE(src);
              return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
            }
            C_CDD_FREE(rel);
            rc = fs_path_normalize(raw_cand, &norm_cand);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(raw_cand);
              C_CDD_FREE(norm_root);
              C_CDD_FREE(base_d);
              C_CDD_FREE(src);
              return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
            }
            C_CDD_FREE(raw_cand);

            {
              int ok_root = 1;
              if (norm_root) {
                const char *tail = NULL;
                rc = cli_path_is_under_root(norm_root, norm_cand, &ok_root,
                                            &tail);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(norm_cand);
                  C_CDD_FREE(norm_root);
                  C_CDD_FREE(base_d);
                  C_CDD_FREE(src);
                  return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
                }
              }
              if (ok_root) {
                FILE *hprobe = NULL;
#if defined(_MSC_VER)
                if (fopen_s(&hprobe, norm_cand, "rb") != 0)
                  hprobe = NULL;
#else
                hprobe = fopen(norm_cand, "rb");
#endif
                if (hprobe) {
                  fclose(hprobe);
                  rc = cli_prescan_multicall_one(norm_cand, opts, io_seen,
                                                 io_nseen);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(norm_cand);
                    C_CDD_FREE(norm_root);
                    C_CDD_FREE(base_d);
                    C_CDD_FREE(src);
                    return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
                  }
                }
              }
            }
            C_CDD_FREE(norm_cand);
          }
        }
      }
    }
    C_CDD_FREE(norm_root);
    C_CDD_FREE(base_d);
  }

  rc = cdd_cst_tree_free(tree);
  C_CDD_FREE(src);
  return rc;
}

/**
 * @brief Runs cross-TU external-symbol discovery across all CLI input files
 * when `--multicall-prefix` is active.
 *
 * @param[in] argc Argument count.
 * @param[in] argv Argument vector.
 * @param[in] start_idx Starting index in `argv`.
 * @param[in,out] opts CLI options structure.
 * @return CDD_C_SUCCESS on success, or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t cli_prescan_multicall_batch(
    int argc, char **argv, int start_idx, struct cli_cst_options_t *opts) {
  char **seen = NULL;
  size_t nseen = 0u;
  int i;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

  if (!opts->config.multicall_prefix) {
    return CDD_C_SUCCESS;
  }

  for (i = start_idx; i < argc; i++) {
    int consumed = 0;
    struct cli_cst_options_t skip_opts;
    memset(&skip_opts, 0, sizeof(skip_opts));
    rc = parse_common_cst_flag(argc, argv, &i, &skip_opts, &consumed);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(
                  rc_free,
                  cdd_c_keep_err(cli_cst_options_free(&skip_opts),
                                 cdd_multicall_symbols_free(seen, nseen))));
    }
    rc_free = CDD_C_FIRST_ERR(rc_free, cli_cst_options_free(&skip_opts));
    if (!consumed) {
      if (argv[i][0] == '-') {
        continue;
      }
      rc = cli_prescan_multicall_one(argv[i], opts, &seen, &nseen);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            rc,
            cdd_c_keep_err(rc_free, cdd_multicall_symbols_free(seen, nseen)));
      }
    }
  }
  rc_free = CDD_C_FIRST_ERR(rc_free, cdd_multicall_symbols_free(seen, nseen));
  opts->config.multicall_symbols = (const char *const *)opts->mc_syms_buf;
  opts->config.num_multicall_symbols = opts->mc_syms_count;
  return rc_free;
}

/**
 * @brief Scans `argv[start_idx..argc)` for flags and executes file/stdin
 * inputs.
 *
 * @param[in] argc Total argument count.
 * @param[in] argv Argument vector.
 * @param[in] start_idx Starting index in `argv`.
 * @param[in] tool_help_name Optional tool name for `--help` inside
 * `transformer <tool>`, or NULL.
 * @param[in] transform_fn Optional single-pass callback (NULL uses pipeline).
 * @param[in,out] opts Options structure.
 * @param[in] allow_zero_files_noop 1 if zero files with no `--stdin` returns
 * success (legacy `transformer <tool>` / `standardize-gnu`), 0 to error.
 * @param[in] fail_fast 1 to abort on first file error, 0 to continue.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static cdd_c_error_t run_cst_cli_args(
    int argc, char **argv, int start_idx, const char *tool_help_name,
    cdd_c_error_t (*transform_fn)(cdd_cst_tree_t *,
                                  const cdd_transform_config_t *),
    struct cli_cst_options_t *opts, int allow_zero_files_noop, int fail_fast) {
  int i;
  size_t num_files = 0;
  const char *first_input = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  int is_out_of_tree;

  for (i = start_idx; i < argc; i++) {
    int consumed = 0;
    if (tool_help_name &&
        (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0)) {
      fprintf(stdout,
              "Usage: cdd-c transformer %s [--audit | --fix] [--dry-run] "
              "[-o <out> | --out-dir <dir> | --stdin | --stdout] <files...>\n",
              tool_help_name);
      return cli_cst_options_free(opts);
    }
    rc = parse_common_cst_flag(argc, argv, &i, opts, &consumed);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cli_cst_options_free(opts));
    }
    if (!consumed) {
      if (argv[i][0] == '-' && argv[i][1] != '\0') {
        if (!fail_fast) {
          continue;
        }
        fprintf(stderr, "Unknown option: %s\n", argv[i]);
        return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                              cli_cst_options_free(opts));
      }
      num_files++;
    }
  }

  is_out_of_tree =
      (opts->out_file || opts->out_dir || opts->to_stdout || opts->from_stdin);

  if (opts->out_file && num_files > 1) {
    fprintf(stderr, "Cannot use -o with multiple input files; use --out-dir\n");
    return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                          cli_cst_options_free(opts));
  }

  if (opts->from_stdin && num_files == 0) {
    rc = cli_finalize_gnulib_options(opts);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cli_cst_options_free(opts));
    }
    rc = process_file_ex("-", transform_fn, opts);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cli_cst_options_free(opts));
    }
    return cli_cst_options_free(opts);
  }

  if (num_files == 0) {
    if (allow_zero_files_noop) {
      return cli_cst_options_free(opts);
    }
    fprintf(stderr, "No input files specified.\n");
    return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                          cli_cst_options_free(opts));
  }

  if (!is_out_of_tree && !opts->is_audit && !opts->is_fix) {
    fprintf(stderr, "Must specify --audit or --fix.\n");
    return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                          cli_cst_options_free(opts));
  }

  rc = cli_finalize_gnulib_options(opts);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cli_cst_options_free(opts));
  }

  rc = cli_prepare_shadow_include_dirs(opts);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cli_cst_options_free(opts));
  }

  rc = cli_prescan_multicall_batch(argc, argv, start_idx, opts);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cli_cst_options_free(opts));
  }

  for (i = start_idx; i < argc; i++) {
    int consumed = 0;
    struct cli_cst_options_t skip_opts;
    cdd_c_error_t skip_rc;
    memset(&skip_opts, 0, sizeof(skip_opts));
    skip_rc = parse_common_cst_flag(argc, argv, &i, &skip_opts, &consumed);
    if (skip_rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          skip_rc, cdd_c_keep_err(
                       rc_free, cdd_c_keep_err(cli_cst_options_free(&skip_opts),
                                               cli_cst_options_free(opts))));
    }
    rc_free = cdd_c_keep_err(rc_free, cli_cst_options_free(&skip_opts));
    if (!consumed) {
      if (!fail_fast && argv[i][0] == '-' && argv[i][1] != '\0') {
        continue;
      }
      {
        cdd_c_error_t norm_rc;
        cdd_c_error_t p_rc;
        if (!first_input)
          first_input = argv[i];
        if (opts->current_primary_norm) {
          C_CDD_FREE(opts->current_primary_norm);
          opts->current_primary_norm = NULL;
        }
        norm_rc = fs_path_normalize(argv[i], &opts->current_primary_norm);
        if (norm_rc != CDD_C_SUCCESS) {
          if (fail_fast) {
            return cdd_c_keep_err(
                norm_rc, cdd_c_keep_err(rc_free, cli_cst_options_free(opts)));
          }
          rc = CDD_C_ERROR_UNKNOWN;
          continue;
        }
        p_rc = process_file_ex(argv[i], transform_fn, opts);
        if (p_rc != CDD_C_SUCCESS) {
          if (fail_fast) {
            return cdd_c_keep_err(
                p_rc, cdd_c_keep_err(rc_free, cli_cst_options_free(opts)));
          }
          rc = CDD_C_ERROR_UNKNOWN;
        }
      }
    }
  }

  if (rc == CDD_C_SUCCESS && opts->depfile) {
    cdd_c_error_t dep_rc = emit_cli_depfile(first_input, opts);
    if (dep_rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          dep_rc, cdd_c_keep_err(rc_free, cli_cst_options_free(opts)));
    }
  }

  return cdd_c_keep_err(rc,
                        cdd_c_keep_err(rc_free, cli_cst_options_free(opts)));
}

/*
 * @brief Subcommand handler for cdd-c transformer.
 *
 * @param[in] argc Argument count.
 * @param[out] argv Argument values.
 * @return 0 on success.
 */
cdd_c_error_t cli_cst_transformer_main(int argc, char **argv) {
  const char *toolname = NULL;
  struct cli_cst_options_t opts;
  cdd_c_error_t (*transform_fn)(cdd_cst_tree_t *,
                                const cdd_transform_config_t *) = NULL;

  memset(&opts, 0, sizeof(opts));

  if (argc < 1) {
    fprintf(stderr, "Usage: cdd-c transformer <toolname> [--audit | --fix] "
                    "[--dry-run] <files...>\n");
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  toolname = argv[0];
  if (strcmp(toolname, "extern_c") == 0) {
    transform_fn = cdd_transform_extern_c;
  } else if (strcmp(toolname, "msvc_port") == 0) {
    transform_fn = cdd_transform_msvc;
  } else if (strcmp(toolname, "gnu_standardizer") == 0) {
    transform_fn = cdd_transform_gnu;
  } else if (strcmp(toolname, "error_percolator") == 0) {
    transform_fn = cdd_transform_percolate_errors;
  } else if (strcmp(toolname, "safe_crt") == 0) {
    transform_fn = cdd_transform_safe_crt;
  } else if (strcmp(toolname, "macros") == 0) {
    transform_fn = cdd_transform_macros;
  } else if (strcmp(toolname, "gnulib") == 0 ||
             strcmp(toolname, "gnulib_template") == 0) {
    transform_fn = cdd_transform_gnulib;
  } else if (strcmp(toolname, "testable") == 0) {
    transform_fn = cdd_transform_testable;
  } else if (strcmp(toolname, "--help") == 0 || strcmp(toolname, "-h") == 0) {
    fprintf(stdout, "Usage: cdd-c transformer <toolname> [--audit | --fix] "
                    "[--dry-run] <files...>\n");
    fprintf(stdout, "Tools:\n");
    fprintf(stdout, "  extern_c\n");
    fprintf(stdout, "  msvc_port\n");
    fprintf(stdout, "  gnu_standardizer\n");
    fprintf(stdout, "  error_percolator\n");
    fprintf(stdout, "  safe_crt\n");
    fprintf(stdout, "  macros\n");
    fprintf(stdout, "  gnulib\n");
    fprintf(stdout, "  testable\n");
    return CDD_C_SUCCESS;
  } else {
    fprintf(stderr, "Unknown tool: %s\n", toolname);
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  return run_cst_cli_args(argc, argv, 1, toolname, transform_fn, &opts, 1, 1);
}

/*
 * @brief Subcommand handler for standardize-gnu.
 *
 * @param[in] argc Argument count.
 * @param[out] argv Argument values.
 * @return 0 on success.
 */
cdd_c_error_t cli_standardize_gnu_main(int argc, char **argv) {
  struct cli_cst_options_t opts;
  memset(&opts, 0, sizeof(opts));

  if (argc < 1) {
    fprintf(stderr, "Usage: cdd-c standardize-gnu [OPTIONS] <files...>\n");
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  if (strcmp(argv[0], "--help") == 0 || strcmp(argv[0], "-h") == 0) {
    fprintf(stdout, "Usage: cdd-c standardize-gnu [OPTIONS] <files...>\n");
    fprintf(stdout, "Options:\n");
    fprintf(stdout, "  --target-c89       Strictly target C89 semantics\n");
    fprintf(stdout, "  --target-c99       Target C99 semantics\n");
    fprintf(stdout, "  --vla-mode=<mode>  alloca | malloc | hybrid\n");
    fprintf(stdout, "  --fallback-alloca  Alias for --vla-mode=malloc\n");
    fprintf(stdout, "  -o, --output <f>   Write output to file\n");
    fprintf(stdout, "  --out-dir <dir>    Write outputs into directory\n");
    fprintf(stdout, "  --stdin/--stdout   Stream C source via stdio\n");
    fprintf(stdout,
            "  --audit            Check if files need formatting/fixes\n");
    fprintf(stdout, "  --fix              Apply fixes in-place\n");
    fprintf(stdout, "  --dry-run          Show what would be fixed without "
                    "modifying files\n");
    return CDD_C_SUCCESS;
  }

  return run_cst_cli_args(argc, argv, 0, NULL, cdd_transform_gnu, &opts, 1, 0);
}

/*
 * @brief Subcommand handler for `cdd-c transform` multi-pass pipeline.
 *
 * @param[in] argc Argument count.
 * @param[in] argv Argument values.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t cli_cst_transform_pipeline_main(int argc, char **argv) {
  int i;
  struct cli_cst_options_t opts;

  memset(&opts, 0, sizeof(opts));
  opts.pass_mask = (CDD_PASS_GNU | CDD_PASS_C_LOWERING | CDD_PASS_MSVC_PORT);

  if (argc < 1) {
    fprintf(stderr,
            "Usage: cdd-c transform [--passes=gnu,c_lowering,msvc_port] "
            "[--target-msvc=<legacy|modern|watcom|iso-c89|iso-c99|iso-c11>] "
            "<in.c> -o <out.c>\n");
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  for (i = 0; i < argc; i++) {
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      fprintf(stdout, "Usage: cdd-c transform [OPTIONS] <in.c> [-o <out.c> | "
                      "--out-dir <dir> | --stdout]\n");
      fprintf(stdout, "Options:\n");
      fprintf(stdout, "  --passes=<list>             Comma-separated passes\n");
      fprintf(stdout,
              "  --target-msvc=<profile>     legacy|modern|watcom|iso-c89|"
              "iso-c99|iso-c11\n");
      fprintf(stdout,
              "  --msvc-ver=<1200..1999>     Explicit _MSC_VER target\n");
      fprintf(stdout,
              "  --with-auto-win-msvc        Target auto-win-msvc headers\n");
      fprintf(stdout,
              "  --llp64-safe                Widen LP64 long pointer casts\n");
      fprintf(stdout,
              "  --bsd-compat                Lower BSD sockaddr/dirent\n");
      fprintf(
          stdout,
          "  --transform-local-includes  Transform #include \"...\" hdrs\n");
      fprintf(
          stdout,
          "  --rewrite-escaped-relative-includes\n"
          "                              Stage & rewrite escaped .. hdrs\n");
      fprintf(stdout,
              "  --depfile <path.d>          Emit Ninja/Make header depfile\n");
      fprintf(stdout,
              "  --vla-mode=<mode>           alloca | malloc | hybrid\n");
      fprintf(stdout,
              "  --safe-crt=<mode>           off | guarded | msvc-only\n");
      fprintf(stdout,
              "  --rename-main=<sym>         Rename main entry symbol\n");
      fprintf(stdout,
              "  --normalize-main-signature  Normalize main to (argc, argv)\n");
      fprintf(stdout,
              "  --multicall-prefix=<pfx>    Prefix applet external symbols\n");
      fprintf(stdout,
              "  --multicall-rename-statics  Also prefix file-scope statics\n");
      fprintf(stdout,
              "  --emit-reset-fn=<fn>        Synthesize TU static reset fn\n");
      fprintf(stdout,
              "  --emit-tu-reset             Synthesize <pfx>_<stem> reset\n");
      fprintf(
          stdout,
          "  --emit-tu-reset-prefix=<p>  Prefix for per-TU static reset fn\n");
      fprintf(
          stdout,
          "  --reset-helper-call=<s:fn>  Invoke helper inside TU reset fn\n");
      fprintf(
          stdout,
          "  --null-guard-fn=<fn>        Guard cleanup fn on NULL ptr args\n");
      fprintf(
          stdout,
          "  --track-lifecycle=<i:f:id>  Guard init/free lifecycle of id\n");
      fprintf(
          stdout,
          "  --hook-calls=<f=hook,...>   Intercept direct calls at CST lvl\n");
      fprintf(
          stdout,
          "  --autoconf-config-h         Instantiate Autoconf config_h.in\n");
      fprintf(stdout,
              "  -D<KEY>[=<VAL>], --define   Define Autoconf/feature macro\n");
      fprintf(
          stdout,
          "  -U<KEY>, --undef=<KEY>      Undefine Autoconf/feature macro\n");
      fprintf(
          stdout,
          "  --config-guard=<MACRO>      Outer include guard (--guard-name)\n");
      fprintf(stdout, "  --prepend-include=<hdr>     Prepend #include "
                      "(--prepend-header)\n");
      fprintf(
          stdout,
          "  --append-include=<hdr>      Append #include (--include-header)\n");
      fprintf(
          stdout,
          "  --extract-ac-init=<path>    Extract PACKAGE* from configure.ac\n");
      fprintf(
          stdout,
          "  --tarball-version=<path>    Read VERSION from .tarball-version\n");
      fprintf(
          stdout,
          "  --subst=<VAR>=<VAL>         Substitute @VAR@ in .in.h template\n");
      fprintf(stdout,
              "  --subst-file=<path>         Load @VAR@=VAL lines from file\n");
      fprintf(
          stdout,
          "  --gnulib-default-zero       Default unresolved Gnulib @VAR@\n");
      fprintf(
          stdout,
          "  --gnulib-snippet-dir=<dir>  Splice c++defs/arg-nonnull/warn\n");
      fprintf(stdout,
              "  --glibc-to-gnulib           Lower Glibc headers to .gl.h\n");
      fprintf(stdout,
              "  --dll-export-macro <macro>  PE/COFF DLL data export macro\n");
      fprintf(stdout,
              "  --dll-exports-guard <def>   DLL build-time export guard\n");
      fprintf(stdout,
              "  --dll-static-guard <def>    Static library build guard\n");
      fprintf(stdout,
              "  --dll-data-symbol <ident>   Global data symbol to annotate\n");
      fprintf(stdout,
              "  --dll-data-symbols <csv>    Comma-separated DLL data syms\n");
      fprintf(stdout, "  -I, --include-dir <dir>     Header search path\n");
      fprintf(stdout, "  -o, --output <file>         Output C source path\n");
      fprintf(stdout,
              "  --out-dir <dir>             Output directory for sources\n");
      fprintf(
          stdout,
          "  --root-dir <dir>            Strip root prefix for --out-dir\n");
      fprintf(stdout, "  --flat                      Flatten subdirectories\n");
      fprintf(stdout,
              "  --stdin / --stdout          Stream C source via stdio\n");
      return CDD_C_SUCCESS;
    }
  }

  return run_cst_cli_args(argc, argv, 0, NULL, NULL, &opts, 0, 1);
}

/*
 * @brief Standalone CLI dispatcher for `cdd-c-transform`
 * (`CDD_C_TRANSFORMER_ONLY`).
 *
 * @param[in] argc Argument count (including `argv[0]` program name).
 * @param[in] argv Argument vector.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t cli_transform_dispatch_main(int argc, char **argv) {
  const char *cmd;

  if (argc < 2 || !argv) {
    fprintf(stderr,
            "Usage: cdd-c-transform <transform|transformer|standardize-gnu> "
            "[OPTIONS] <files...>\n");
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  cmd = argv[1];
  if (strcmp(cmd, "--help") == 0 || strcmp(cmd, "-h") == 0) {
    fprintf(stdout,
            "Usage: cdd-c-transform <transform|transformer|standardize-gnu> "
            "[OPTIONS] <files...>\n");
    fprintf(stdout, "Commands:\n");
    fprintf(stdout,
            "  transform         Multi-pass out-of-tree CST pipeline\n");
    fprintf(stdout, "  transformer       Single-pass CST transformer\n");
    fprintf(stdout, "  standardize-gnu   GNU C to ISO C standardizer\n");
    return CDD_C_SUCCESS;
  }

  if (strcmp(cmd, "--version") == 0 || strcmp(cmd, "-v") == 0) {
    fprintf(stdout, "cdd-c-transform version %s\n", C_CDD_VERSION);
    return CDD_C_SUCCESS;
  }

  if (strcmp(cmd, "transform") == 0) {
    return cli_cst_transform_pipeline_main(argc - 2, argv + 2);
  }
  if (strcmp(cmd, "transformer") == 0) {
    return cli_cst_transformer_main(argc - 2, argv + 2);
  }
  if (strcmp(cmd, "standardize-gnu") == 0) {
    return cli_standardize_gnu_main(argc - 2, argv + 2);
  }
  if (cmd[0] == '-') {
    return cli_cst_transform_pipeline_main(argc - 1, argv + 1);
  }

  fprintf(stderr, "Unknown command: %s\n", cmd);
  return CDD_C_ERROR_INVALID_ARGUMENT;
}
