/**
 * @file cli_cst_internal.h
 * @brief Internal shared option structures and helpers for CLI CST
 * transformation and multi-pass pipeline handlers.
 */
#ifndef ROUTES_PARSE_CLI_CST_INTERNAL_H
#define ROUTES_PARSE_CLI_CST_INTERNAL_H

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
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
#include "routes/parse/cli_cst.h"
#include "transformers/gnu_standardizer/gnu_standardizer_internal.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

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

/**
 * @brief Frees heap allocations inside `cli_cst_options_t`.
 *
 * @param[in,out] opts Options structure to clean up.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t
cdd_cli_cst_options_free(struct cli_cst_options_t *opts);

/**
 * @brief Appends a heap-duplicated string slice `s[0..len)` onto `*io_buf`.
 *
 * @param[in,out] io_buf Dynamic `char *` array.
 * @param[in,out] io_cnt Current count in `*io_buf`.
 * @param[in] s Character slice.
 * @param[in] len Byte length of `s`.
 * @return CDD_C_SUCCESS on success, or error code on empty/OOM.
 */
NO_DISCARD cdd_c_error_t cdd_cli_append_str_item(char ***io_buf, size_t *io_cnt,
                                                 const char *s, size_t len);

/**
 * @brief Extracts filename stem and header-vs-TU flag from `filepath`.
 *
 * @param[in] filepath Input file path (not `"-"`).
 * @param[out] out_stem Receives heap-allocated filename stem without extension.
 * @param[out] out_is_hdr Receives 1 if `.h`/`.H`/`.hh`/`.hpp`/`.hxx`, else 0.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
NO_DISCARD cdd_c_error_t cdd_cli_extract_tu_stem_and_hdr(const char *filepath,
                                                         char **out_stem,
                                                         int *out_is_hdr);

/**
 * @brief Materializes `--extract-ac-init`, `--tarball-version`, and
 * `--subst-file` entries into `opts->config` once before transformation runs.
 *
 * @param[in,out] opts CLI options structure.
 * @return CDD_C_SUCCESS on success, or error code on IO/parse/OOM failure.
 */
NO_DISCARD cdd_c_error_t
cdd_cli_finalize_gnulib_options(struct cli_cst_options_t *opts);

/**
 * @brief Prepends `<out_dir>` and `<out_dir>/<rel_include_dir>` ahead of
 * `<root_dir>` and `<root_dir>/<rel_include_dir>` in
 * `opts->config.include_dirs` when `--out-dir` and `--root-dir` are active so
 * already-transformed headers shadow raw upstream headers.
 *
 * @param[in,out] opts Parsed CLI options.
 * @return CDD_C_SUCCESS on success, or error code on OOM/path error.
 */
NO_DISCARD cdd_c_error_t
cdd_cli_prepare_shadow_include_dirs(struct cli_cst_options_t *opts);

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
NO_DISCARD cdd_c_error_t cdd_cli_parse_common_cst_flag(
    int argc, char **argv, int *idx, struct cli_cst_options_t *opts,
    int *out_consumed);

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
NO_DISCARD cdd_c_error_t cdd_cli_path_is_under_root(const char *norm_root,
                                                    const char *norm_cand,
                                                    int *out_inside,
                                                    const char **out_rel_tail);

/**
 * @brief Detects C++-only `.h` adapter headers and non-standalone
 * textual-fragment files during `--out-dir` staging.
 *
 * @param[in] filepath Input file path.
 * @param[in] src_text Raw input source text.
 * @param[in] is_cxx_ext 1 if `filepath` already has a `.cc`/`.hpp` extension.
 * @param[in] in_out_dir 1 if `--out-dir` mode is active.
 * @param[out] out_is_fragment Set to 1 if non-standalone textual fragment.
 * @param[out] out_is_cxx_hdr Set to 1 if C++-only `.h` header.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_cli_detect_special_source(
    const char *filepath, char *src_text, int is_cxx_ext, int in_out_dir,
    int *out_is_fragment, int *out_is_cxx_hdr);

/**
 * @brief Checks whether `filepath` has a C++ source or header extension.
 *
 * @param[in] filepath Input file path string.
 * @param[out] out_is_cxx Receives 1 if `.cc`, `.cpp`, `.cxx`, `.hh`, `.hpp`, or
 * `.hxx`, else 0.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_cli_is_cxx_filepath(const char *filepath,
                                                 int *out_is_cxx);

/**
 * @brief Parses, transforms (via single pass or multi-pass pipeline), and
 * emits or audits a single C input (file or stdin).
 *
 * @param[in] filepath Path to C file, or `"-"` when reading from `stdin`.
 * @param[in] transform_fn Optional single-pass callback (NULL uses pipeline).
 * @param[in,out] opts CLI options and transformation configuration.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
NO_DISCARD cdd_c_error_t
cdd_cli_process_file_ex(const char *filepath, cdd_pass_fn_t transform_fn,
                        struct cli_cst_options_t *opts);

/**
 * @brief Emits a Ninja / Makefile `.d` dependency file listing the primary
 * transformed output target, input source file(s), and every transitive local
 * header discovered via `--transform-local-includes`.
 *
 * @param[in] first_input Primary input file path.
 * @param[in] opts CLI options containing `depfile` and `visited_hdrs`.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
NO_DISCARD cdd_c_error_t cdd_cli_emit_depfile(
    const char *first_input, const struct cli_cst_options_t *opts);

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
NO_DISCARD cdd_c_error_t cdd_cli_invoke_file_transform(
    cdd_cst_tree_t *tree, int is_cxx, const char *file_stem, int cur_is_hdr,
    cdd_pass_fn_t transform_fn, struct cli_cst_options_t *opts);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* ROUTES_PARSE_CLI_CST_INTERNAL_H */
