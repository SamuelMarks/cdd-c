/**
 * @file cli_cst_options.c
 * @brief CLI flag, configuration, include-directory, Autoconf define/subst,
 * and option cleanup helpers for CST transformation commands.
 */
/* clang-format off */
#include "routes/parse/cli_cst_internal.h"
/* clang-format on */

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

/* Frees heap allocations inside `cli_cst_options_t`. */
cdd_c_error_t cdd_cli_cst_options_free(struct cli_cst_options_t *opts) {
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

/* Appends a heap-duplicated string slice `s[0..len)` onto `*io_buf`. */
cdd_c_error_t cdd_cli_append_str_item(char ***io_buf, size_t *io_cnt,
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

  rc = cdd_cli_append_str_item(&opts->ac_undefs_buf, &opts->ac_undefs_count,
                               spec, klen);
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

/* Extracts filename stem and header-vs-TU flag from `filepath`. */
cdd_c_error_t cdd_cli_extract_tu_stem_and_hdr(const char *filepath,
                                              char **out_stem,
                                              int *out_is_hdr) {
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

/* Materializes `--extract-ac-init`, `--tarball-version`, and `--subst-file`. */
cdd_c_error_t cdd_cli_finalize_gnulib_options(struct cli_cst_options_t *opts) {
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

/* Prepends `<out_dir>` ahead of `<root_dir>` in `opts->config.include_dirs`. */
cdd_c_error_t
cdd_cli_prepare_shadow_include_dirs(struct cli_cst_options_t *opts) {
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

  {
    int emitted_root = 0;
    opts->owned_shadow_paths[opts->owned_shadow_count++] = norm_out;
    opts->owned_shadow_paths[opts->owned_shadow_count++] = norm_root;

    for (i = 0; i < opts->inc_dirs_count; i++) {
      char *norm_inc = NULL;
      rc = fs_path_normalize(opts->inc_dirs_buf[i], &norm_inc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (strcmp(norm_inc, norm_root) == 0) {
        C_CDD_FREE(norm_inc);
        if (!emitted_root) {
          opts->shadow_inc_dirs[opts->shadow_inc_count++] = norm_out;
          emitted_root = 1;
        }
      } else if (strcmp(norm_root, ".") != 0 &&
                 strncmp(norm_inc, norm_root, rlen) == 0 &&
                 norm_inc[rlen] == '/') {
        char *shadow_sub = NULL;
        rc = fs_path_join(norm_out, norm_inc + rlen + 1, &shadow_sub);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(norm_inc);
          return rc;
        }
        C_CDD_FREE(norm_inc);
        opts->owned_shadow_paths[opts->owned_shadow_count++] = shadow_sub;
        opts->shadow_inc_dirs[opts->shadow_inc_count++] = shadow_sub;
      } else {
        C_CDD_FREE(norm_inc);
      }
      opts->shadow_inc_dirs[opts->shadow_inc_count++] = opts->inc_dirs_buf[i];
    }

    if (!emitted_root) {
      opts->shadow_inc_dirs[opts->shadow_inc_count++] = norm_out;
      opts->shadow_inc_dirs[opts->shadow_inc_count++] = norm_root;
    }
  }

  opts->config.include_dirs = opts->shadow_inc_dirs;
  opts->config.num_include_dirs = opts->shadow_inc_count;
  return CDD_C_SUCCESS;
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

/* Parses a single common CLI flag into `cli_cst_options_t`. */
cdd_c_error_t cdd_cli_parse_common_cst_flag(int argc, char **argv, int *idx,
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
        rc = cdd_cli_append_str_item(
            &opts->prepend_inc_buf, &opts->prepend_inc_count, val, strlen(val));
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
        rc = cdd_cli_append_str_item(&opts->append_inc_buf,
                                     &opts->append_inc_count, val, strlen(val));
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
        rc = cdd_cli_append_str_item(
            &opts->null_guards_buf, &opts->null_guards_count, val, strlen(val));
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
