/**
 * @file cdd_cst_transform.h
 * @brief Concrete Syntax Tree (CST) source-to-source transformation passes.
 */
#ifndef CDD_CST_TRANSFORM_H
#define CDD_CST_TRANSFORM_H

/* clang-format off */
#include "classes/parse/cdd_cst_node.h"
#include "cdd_c_error.h"
#include <stddef.h>
#if defined(_MSC_VER) && _MSC_VER < 1600
#include "msvc/stdint.h"
#else
#include <stdint.h>
#endif
#include "c_cdd_export.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Target compiler and dialect profile for CST lowering passes.
 */
typedef enum cdd_target_msvc_profile_t {
  CDD_TARGET_PROFILE_DEFAULT = 0, /**< Unspecified / default profile */
  CDD_TARGET_PROFILE_MSVC_LEGACY, /**< Legacy MSVC (2005-2017 / strict C89) */
  CDD_TARGET_PROFILE_MSVC_MODERN, /**< Modern MSVC (2019-2026 /std:c11, c17) */
  CDD_TARGET_PROFILE_WATCOM,      /**< OpenWatcom v2 (wcl386 / wcl DOS) */
  CDD_TARGET_PROFILE_ISO_C89,     /**< Pedantic ISO C89 / C90 */
  CDD_TARGET_PROFILE_ISO_C99,     /**< ISO C99 */
  CDD_TARGET_PROFILE_ISO_C11      /**< ISO C11 */
} cdd_target_msvc_profile_t;

/**
 * @brief Lowering mode for C99 Variable Length Arrays (VLAs).
 */
typedef enum cdd_vla_lowering_mode_t {
  CDD_VLA_MODE_ALLOCA = 0, /**< Stack allocation via alloca / _alloca */
  CDD_VLA_MODE_MALLOC,     /**< Heap allocation via malloc / free */
  CDD_VLA_MODE_HYBRID      /**< Threshold-based _alloca / malloc hybrid */
} cdd_vla_lowering_mode_t;

/**
 * @brief Emission mode for Safe CRT (`*_s`) transformations.
 */
typedef enum cdd_safe_crt_mode_t {
  CDD_SAFE_CRT_OFF = 0,  /**< Safe CRT lowering disabled */
  CDD_SAFE_CRT_GUARDED,  /**< Emit `#if defined(_MSC_VER)` guarded Safe CRT */
  CDD_SAFE_CRT_MSVC_ONLY /**< Emit unguarded MSVC `*_s` calls directly */
} cdd_safe_crt_mode_t;

/**
 * @brief Bitmask flags selecting CST transformation passes in a multi-pass
 * pipeline.
 */
typedef enum cdd_transform_pass_flags_t {
  CDD_PASS_NONE = 0,                  /**< No passes selected */
  CDD_PASS_EXTERN_C = 1 << 0,         /**< Wrap headers in extern "C" guards */
  CDD_PASS_MACROS = 1 << 1,           /**< Expand variadic/function macros */
  CDD_PASS_GNU = 1 << 2,              /**< Lower GNU C extensions to Std C */
  CDD_PASS_C_LOWERING = 1 << 3,       /**< Lower C99/C11/C23 for target */
  CDD_PASS_MSVC_PORT = 1 << 4,        /**< Port POSIX/GNU symbols to MSVC */
  CDD_PASS_SAFE_CRT = 1 << 5,         /**< Rewrite CRT calls to Safe CRT */
  CDD_PASS_ERROR_PERCOLATOR = 1 << 6, /**< Percolate error codes & hoist */
  CDD_PASS_GNULIB = 1 << 7,  /**< Instantiate Autoconf/Gnulib/Glibc templates */
  CDD_PASS_TESTABLE = 1 << 8 /**< Re-entrant static reset, guards & hooks */
} cdd_transform_pass_flags_t;

/** @brief Bitmask flag in `with_auto_win_msvc` enabling auto-win-msvc mode. */
#define CDD_AWM_FLAG_ACTIVE (1 << 0)
/** @brief Bitmask flag in `with_auto_win_msvc` enabling LLP64 cast widening. */
#define CDD_AWM_FLAG_LLP64_SAFE (1 << 1)
/** @brief Bitmask flag in `with_auto_win_msvc` enabling BSD struct lowering. */
#define CDD_AWM_FLAG_BSD_COMPAT (1 << 2)

/**
 * @brief Key-value pair for Autoconf `#define` and Gnulib `@VAR@`
 * substitutions.
 */
typedef struct cdd_key_val_t {
  const char *key;   /**< Macro name or `@VAR@` placeholder identifier */
  const char *value; /**< Replacement value string */
} cdd_key_val_t;

/**
 * @brief Lifecycle tracking specification (`<init_fn>:<free_fn>:<ident>`)
 * for `CDD_PASS_TESTABLE` (`--track-lifecycle`).
 */
typedef struct cdd_lifecycle_spec_t {
  const char *init_fn;   /**< Initializer function/macro identifier */
  const char *free_fn;   /**< Teardown/free function/macro identifier */
  const char *arg_ident; /**< Tracked target object identifier */
} cdd_lifecycle_spec_t;

/**
 * @brief Configuration for transformations.
 */
typedef struct cdd_transform_config_t {
  int use_tabs;     /**< 1 if tabs should be used for indentation */
  int indent_width; /**< Number of spaces (or tabs) per indentation level */
  int fallback_vla_to_malloc; /**< If 1, rewrite VLAs to use malloc/free instead
                                 of alloca */
  int target_c89;             /**< If 1, strictly target C89 semantics. */
  int target_c99;             /**< If 1, target C99 semantics. */
  cdd_target_msvc_profile_t target_profile; /**< Target compiler/dialect */
  int msvc_ver;           /**< Target _MSC_VER (e.g. 1400..1950), 0 default */
  int with_auto_win_msvc; /**< Bitmask of `CDD_AWM_FLAG_*` portability flags */
  cdd_vla_lowering_mode_t vla_mode;  /**< VLA lowering strategy */
  cdd_safe_crt_mode_t safe_crt_mode; /**< Safe CRT emission mode */
  const char *rename_main;           /**< Optional symbol to rename `main` to */
  const char *const *include_dirs;   /**< Optional `-I` header search dirs */
  size_t num_include_dirs;           /**< Number of entries in `include_dirs` */
  const char *dll_export_macro;      /**< Optional PE/COFF DLL data macro */
  const char *dll_exports_guard;     /**< Optional DLL build guard macro */
  const char *dll_static_guard;      /**< Optional static-lib guard macro */
  const char *const *dll_data_symbols; /**< Optional DLL global data symbols */
  size_t num_dll_data_symbols;  /**< Number of entries in `dll_data_symbols` */
  int normalize_main_signature; /**< 1 to normalize `main` to `(argc, argv)` */
  const char *multicall_prefix; /**< Optional multicall applet symbol prefix */
  const char *const *multicall_symbols; /**< Optional cross-TU applet symbols */
  size_t num_multicall_symbols; /**< Number of entries in `multicall_symbols` */
  int multicall_rename_statics; /**< 1 to also prefix file-scope `static`s */
  const cdd_key_val_t *autoconf_defines; /**< `#undef KEY` -> `#define KEY V` */
  size_t num_autoconf_defines; /**< Number of entries in `autoconf_defines` */
  const char *const *autoconf_undefs; /**< `#undef KEY` -> commented undef */
  size_t num_autoconf_undefs; /**< Number of entries in `autoconf_undefs` */
  int is_autoconf_config_h;   /**< 1 to comment remaining `#undef`s in config */
  const char *config_guard;   /**< Optional outer `#ifndef <GUARD>` macro */
  const char *const *prepend_includes; /**< Optional headers at top of file */
  size_t num_prepend_includes; /**< Number of entries in `prepend_includes` */
  const char *const *append_includes; /**< Optional headers at bottom of file */
  size_t num_append_includes;     /**< Number of entries in `append_includes` */
  const cdd_key_val_t *at_substs; /**< `@VAR@` template substitution table */
  size_t num_at_substs;           /**< Number of entries in `at_substs` */
  const char *unmatched_at_gnulib_default; /**< Fallback for unmatched `@*@` */
  int gnulib_default_zero;        /**< 1 to default unresolved Gnulib `@*@` */
  const char *gnulib_snippet_dir; /**< Directory with `c++defs.h` etc. */
  int glibc_to_gnulib; /**< 1 to lower Glibc `.h`/skeletons to `.gl.h` */
  const char *tu_stem; /**< Optional active TU stem (e.g. `"execute"`) */
  int is_header_tu;    /**< 1 when transforming a `.h` header file, else 0 */
  const char *emit_reset_fn; /**< Explicit reset fn name (`--emit-reset-fn`) */
  int emit_tu_reset; /**< 1 to emit per-TU reset fn (`--emit-tu-reset`) */
  const char *emit_tu_reset_prefix; /**< Prefix for `<prefix>_<tu_stem>` */
  const cdd_key_val_t *reset_helper_calls; /**< `(tu_stem, helper_fn)` pairs */
  size_t num_reset_helper_calls;           /**< Count of `reset_helper_calls` */
  const char *const *null_guard_fns; /**< Functions guarded on NULL ptr args */
  size_t num_null_guard_fns;         /**< Count of `null_guard_fns` */
  const cdd_lifecycle_spec_t *lifecycle_specs; /**< `--track-lifecycle` specs */
  size_t num_lifecycle_specs;      /**< Count of `lifecycle_specs` */
  const cdd_key_val_t *hook_calls; /**< `(orig_fn, hook_fn)` call hooks */
  size_t num_hook_calls;           /**< Count of `hook_calls` */
} cdd_transform_config_t;

/**
 * @brief Adds extern "C" wrapping to the parsed syntax tree.
 *
 * @param[in,out] tree The CST tree.
 * @param[in] config Optional configuration for trivia generation.
 * @return 0 on success, or an error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_transform_extern_c(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config);

/**
 * @brief Checks if a CST subtree contains C declarations.
 * @param[in] node Node to check.
 * @param[out] out_has_decl Pointer to int storing 1 if declarations found, 0
 * otherwise.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_tree_has_decl(cdd_cst_node_t *node,
                                             int *out_has_decl);

/**
 * @brief Checks if a CST node represents an ifdef __cplusplus guard.
 * @param[in] dir Node to check.
 * @param[out] out_is_cpp Pointer to int storing 1 if guard found, 0 otherwise.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_check_node_is_cpp_guard(cdd_cst_node_t *dir,
                                                       int *out_is_cpp);

/**
 * @brief Ports POSIX/GNU specific syntax to MSVC equivalents.
 *
 * @param[in,out] tree The CST tree.
 * @param[in] config Optional configuration for trivia generation.
 * @return 0 on success, or an error code.
 */
C_CDD_EXPORT cdd_c_error_t
cdd_transform_msvc(cdd_cst_tree_t *tree, const cdd_transform_config_t *config);

/**
 * @brief Standardizes GNU-specific extensions (like __attribute__) into
 * standard C.
 *
 * @param[in,out] tree The CST tree.
 * @param[in] config Optional configuration for trivia generation.
 * @return 0 on success, or an error code.
 */
C_CDD_EXPORT cdd_c_error_t
cdd_transform_gnu(cdd_cst_tree_t *tree, const cdd_transform_config_t *config);

/**
 * @brief Safely pools a string duplicate into the CST tree's string pool.
 *
 * @param[in,out] tree Target CST tree structure.
 * @param[in] str Source string to duplicate and pool.
 * @param[out] out_pooled Output pointer receiving the pooled string.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT or
 * CDD_C_ERROR_MEMORY on error.
 */
C_CDD_EXPORT cdd_c_error_t cdd_pool_string_safe(cdd_cst_tree_t *tree,
                                                const char *str,
                                                const char **out_pooled);

/**
 * @brief Safely pools a string of given length into the CST tree's string pool.
 *
 * @param[in,out] tree Target CST tree structure.
 * @param[in] str Source string buffer.
 * @param[in] len Length of source string to copy.
 * @param[out] out_pooled Output pointer receiving the pooled string.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT or
 * CDD_C_ERROR_MEMORY on error.
 */
C_CDD_EXPORT cdd_c_error_t cdd_pool_string_safe_len(cdd_cst_tree_t *tree,
                                                    const char *str, size_t len,
                                                    const char **out_pooled);

/**
 * @brief Appends an integer as string to the buffer.
 *
 * @param[in,out] p Pointer to destination buffer.
 * @param[in] v Integer value to append.
 * @param[out] out_p Pointer receiving the updated buffer end pointer.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL
 * pointers.
 */
C_CDD_EXPORT cdd_c_error_t cdd_append_int(char *p, int v, char **out_p);

/**
 * @brief Allocates memory for GNU standardizer transformations.
 *
 * @param[in] sz Number of bytes to allocate.
 * @param[out] out_ptr Output pointer receiving the allocated memory block.
 * @return CDD_C_SUCCESS on success or CDD_C_ERROR_MEMORY on failure.
 */
C_CDD_EXPORT cdd_c_error_t gnu_malloc(size_t sz, void **out_ptr);

/**
 * @brief Replaces a token child in the CST with a new token holding text.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Existing token in CST to replace.
 * @param[in] kind Token kind for replacement token.
 * @param[in] text Replacement text.
 * @param[in] len Length of replacement text.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t replace_token_with_text(cdd_cst_tree_t *tree,
                                                   cdd_token_t *tok,
                                                   enum cdd_token_kind_t kind,
                                                   const char *text,
                                                   size_t len);

/**
 * @brief Parses a decimal 128-bit literal into high and low 64-bit words.
 *
 * @param[in] str Decimal literal string.
 * @param[in] len Length of literal string.
 * @param[out] out_high Pointer receiving the high 64 bits.
 * @param[out] out_low Pointer receiving the low 64 bits.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL
 * pointers.
 */
C_CDD_EXPORT cdd_c_error_t cdd_parse_128_literal(const char *str, size_t len,
                                                 uint64_t *out_high,
                                                 uint64_t *out_low);

/**
 * @brief Parses a hexadecimal 128-bit literal into high and low 64-bit words.
 *
 * @param[in] str Hexadecimal literal string.
 * @param[in] len Length of literal string.
 * @param[out] out_high Pointer receiving the high 64 bits.
 * @param[out] out_low Pointer receiving the low 64 bits.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL
 * pointers.
 */
C_CDD_EXPORT cdd_c_error_t cdd_parse_hex_128_literal(const char *str,
                                                     size_t len,
                                                     uint64_t *out_high,
                                                     uint64_t *out_low);

/**
 * @brief Infers the C type from a sequence of tokens.
 *
 * @param[in] tokens Token array.
 * @param[in] num_tokens Number of tokens in array.
 * @param[out] out_type Pointer receiving inferred type string.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL
 * out_type.
 */
C_CDD_EXPORT cdd_c_error_t cdd_infer_type(const cdd_token_t *tokens,
                                          size_t num_tokens,
                                          const char **out_type);

/** @brief Context for magic identifiers transformation */
struct magic_ctx {
  cdd_cst_tree_t *tree;     /**< The CST tree */
  const uint8_t *func_name; /**< Current function name */
  size_t func_len;          /**< Length of function name */
};

/** @brief Context for trampoline detection */
struct tramp_ctx {
  const uint8_t *name;       /**< Identifier name */
  size_t length;             /**< Length of name */
  int is_tramp;              /**< Set to 1 if trampoline detected */
  cdd_cst_node_t *func_node; /**< Function node */
};

/**
 * @brief CST node visitor for standardizing magic macro identifiers.
 *
 * @param[in,out] node CST node to inspect and transform.
 * @param[in,out] user_data Pointer to magic context.
 * @return CDD_C_SUCCESS on success, or error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_magic_visitor(cdd_cst_node_t *node,
                                             void *user_data);

/**
 * @brief CST node visitor to detect trampoline function calls.
 *
 * @param[in] node CST node to inspect.
 * @param[in,out] user_data Pointer to trampoline context.
 * @return CDD_C_SUCCESS on success, or error code on trampoline detection or
 * error.
 */
C_CDD_EXPORT cdd_c_error_t cdd_tramp_visitor(cdd_cst_node_t *node,
                                             void *user_data);

/**
 * @brief CST node visitor for validating inline assembly statements.
 *
 * @param[in] node CST node to inspect.
 * @param[in,out] user_data User data context pointer.
 * @return CDD_C_SUCCESS on success, or error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_asm_visitor(cdd_cst_node_t *node,
                                           void *user_data);

/**
 * @brief Checks if a token in a CST node represents a function call site.
 *
 * @param[in] node The CST node.
 * @param[in] ident_idx Index of the identifier token in node->children.
 * @param[out] out_is_call Pointer to int storing 1 if call, 0 otherwise.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_check_is_call(const cdd_cst_node_t *node,
                                             size_t ident_idx,
                                             int *out_is_call);

/**
 * @brief Checks if a token in a CST node represents a function definition.
 *
 * @param[in] node The CST node.
 * @param[in] ident_idx Index of the identifier token in node->children.
 * @param[out] out_is_def Pointer to int storing 1 if definition, 0 otherwise.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_check_is_function_def(const cdd_cst_node_t *node,
                                                     size_t ident_idx,
                                                     int *out_is_def);

/**
 * @brief Rewrites call sites in a CST node for functions whose signatures have
 * been modified.
 *
 * @param[in,out] tree The CST tree.
 * @param[in,out] node The current node to inspect and rewrite.
 * @param[in] modified_funcs Array of tokens representing modified function
 * names.
 * @param[in] num_modified Number of modified functions.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_rewrite_call_sites(cdd_cst_tree_t *tree,
                                                  cdd_cst_node_t *node,
                                                  cdd_token_t **modified_funcs,
                                                  size_t num_modified);

/**
 * @brief Percolates errors by rewriting function signatures and returning int.
 *
 * @param[in,out] tree The CST tree.
 * @param[in] config Optional configuration for trivia generation.
 * @return 0 on success, or an error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_transform_percolate_errors(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config);

/**
 * @brief Migrates standard C functions to MSVC Safe CRT functions.
 *
 * @param[in,out] tree The CST tree.
 * @param[in] config Optional configuration for trivia generation.
 * @return 0 on success, or an error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_transform_safe_crt(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config);

/**
 * @brief Expands function-like macros (and handles stringification/token
 * pasting) inside the AST.
 *
 * @param[in,out] tree The CST tree.
 * @param[in] config Optional configuration for trivia generation.
 * @return 0 on success, or an error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_transform_macros(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config);

/**
 * @brief Lowers C99/C11/C23 language features according to target profile.
 *
 * @param[in,out] tree The CST tree to lower.
 * @param[in] config Optional configuration specifying dialect/MSVC profile.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_transform_c_lowering(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config);

/**
 * @brief Instantiates Autoconf `config_h.in`, Gnulib `.in.h`, and Glibc `.gl.h`
 * templates at the CST level (`CDD_PASS_GNULIB`).
 *
 * @param[in,out] tree The CST tree to transform.
 * @param[in] config Optional configuration specifying template substitutions.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t cdd_transform_gnulib(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config);

/**
 * @brief Extracts `PACKAGE*` and `VERSION` macro definitions from an Autoconf
 * `configure.ac` buffer (`AC_INIT`) and optional `.tarball-version` override.
 *
 * @param[in] ac_text Null-terminated `configure.ac` source text (or NULL).
 * @param[in] tarball_ver Optional trimmed `.tarball-version` string (or NULL).
 * @param[out] out_defs Output heap array of heap-duplicated key/value strings.
 * @param[out] out_num_defs Output number of entries written to `*out_defs`.
 * @return CDD_C_SUCCESS on success, or error code on invalid input/OOM.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
cdd_gnulib_extract_ac_init_text(const char *ac_text, const char *tarball_ver,
                                cdd_key_val_t **out_defs, size_t *out_num_defs);

/**
 * @brief Frees a heap-allocated `cdd_key_val_t` array whose `key` and `value`
 * strings are also heap-allocated.
 *
 * @param[in,out] defs Array of key/value pairs to release (or NULL).
 * @param[in] num_defs Number of entries in `defs`.
 * @return CDD_C_SUCCESS.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
cdd_gnulib_key_vals_free(cdd_key_val_t *defs, size_t num_defs);

/**
 * @brief Collects external-linkage applet symbols (and applet-local header
 * `extern` declarations) from `tree` into a deduplicated string vector.
 *
 * @param[in] tree Parsed CST tree of an applet `.c` or `.h` file.
 * @param[in] config Active transformation configuration.
 * @param[in] is_header 1 if `tree` comes from an applet-local `.h` header.
 * @param[in,out] io_syms Heap array of heap-duplicated symbol strings.
 * @param[in,out] io_num_syms Current symbol count in `*io_syms`.
 * @return CDD_C_SUCCESS on success, or error code on OOM/invalid argument.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t cdd_multicall_collect_symbols(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    int is_header, char ***io_syms, size_t *io_num_syms);

/**
 * @brief Frees a heap-allocated symbol string vector created by
 * `cdd_multicall_collect_symbols`.
 *
 * @param[in,out] syms Array of heap-allocated symbol strings (or NULL).
 * @param[in] num_syms Number of entries in `syms`.
 * @return CDD_C_SUCCESS.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
cdd_multicall_symbols_free(char **syms, size_t num_syms);

/**
 * @brief Applies multicall applet symbol prefixing (`--multicall-prefix`) and
 * `main` signature normalization (`--rename-main` /
 * `--normalize-main-signature`) to `tree`.
 *
 * @param[in,out] tree Target CST tree to rewrite.
 * @param[in] config Active transformation configuration.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
cdd_multicall_apply(cdd_cst_tree_t *tree, const cdd_transform_config_t *config);

/**
 * @brief Synthesizes re-entrant file-scope and hoisted function-local `static`
 * state reset functions, NULL-pointer parameter guards, allocator lifecycle
 * guards, and CST call-site fault-injection hooks (`CDD_PASS_TESTABLE`).
 *
 * @param[in,out] tree Target CST tree to transform.
 * @param[in] config Active transformation configuration.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t cdd_transform_testable(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config);

/**
 * @brief Lowers `vfork()` and `fork()` wrapper call sites (such as `forkshell`)
 * under `--with-auto-win-msvc` to CFG-safe caller-frame
 * `setjmp(*(jmp_buf *)awm_vfork_jb())` subshell frames with global and arena
 * state snapshots.
 *
 * @param[in,out] tree Target CST tree to transform.
 * @param[in] config Active transformation configuration.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t cdd_vfork_lowering_apply(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config);

/**
 * @brief Runs a deterministic multi-pass CST transformation pipeline in memory.
 *
 * Parses/mutates `tree` in-place across all passes enabled in `pass_mask`
 * (`CDD_PASS_*`) without re-parsing between passes.
 *
 * @param[in,out] tree The CST tree to transform.
 * @param[in] pass_mask Bitmask of `cdd_transform_pass_flags_t` passes to run.
 * @param[in] config Optional configuration for lowering passes.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
cdd_transform_pipeline(cdd_cst_tree_t *tree, unsigned int pass_mask,
                       const cdd_transform_config_t *config);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_CST_TRANSFORM_H */
