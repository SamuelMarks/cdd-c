/**
 * @file vfork_lowering_internal.h
 * @brief Internal declarations for Win32 and DOS caller-frame `vfork()` and
 * `fork()` wrapper CST lowering (`--with-auto-win-msvc`).
 */
#ifndef CDD_TRANSFORMERS_MSVC_PORT_VFORK_LOWERING_INTERNAL_H
#define CDD_TRANSFORMERS_MSVC_PORT_VFORK_LOWERING_INTERNAL_H

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include "c_cdd_export.h"
#include "cdd_cst_transform.h"
#include "transformers/c_lowering/c_lowering_internal.h"
#include <stdio.h>
#include <string.h>
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/** @brief Platform preprocessor guard enabling simulated Win32/DOS subshells.
 */
#define VF_PLAT_IF                                                             \
  "#if (defined(_WIN32) || defined(_MSC_VER) || defined(__DOS__) || "          \
  "defined(__MSDOS__) || defined(__WATCOMC__)) && !defined(__CYGWIN__)\n"

/** @brief Branch-minimal predicate: non-zero if token `tk` is empty or `#...`.
 */
#define VF_IS_SKIP_TOK(tk) (((tk)->length == 0u) | ((tk)->start[0] == '#'))

/** @brief Exact token-to-string equality predicate via `vf_tok_cmp`. */
#define VF_TOK_EQ(tk, s) ((int)(vf_tok_cmp((tk), (s)) == 0))

/** @brief Specifier flag: `typedef`. */
#define VF_KW_TYPEDEF (1u << 0)
/** @brief Specifier flag: `extern`. */
#define VF_KW_EXTERN (1u << 1)
/** @brief Specifier flag: `static` or `STATIC`. */
#define VF_KW_STATIC (1u << 2)
/** @brief Specifier flag: `const`, `__const`, or `__const__`. */
#define VF_KW_CONST (1u << 3)
/** @brief Specifier flag: `struct` or `union`. */
#define VF_KW_STRUCT_UNION (1u << 4)
/** @brief Specifier flag: `enum`. */
#define VF_KW_ENUM (1u << 5)
/** @brief Specifier flag: `void`. */
#define VF_KW_VOID (1u << 6)
/** @brief Specifier flag: built-in arithmetic type keyword. */
#define VF_KW_ARITH (1u << 7)
/** @brief Specifier flag: qualifier/storage/inline modifier. */
#define VF_KW_MOD (1u << 8)
/** @brief Specifier flag: `__attribute__`, `__attribute`, or `__declspec`. */
#define VF_KW_ATTR (1u << 9)
/** @brief Keyword flag: C control-flow keyword. */
#define VF_KW_CTRL (1u << 10)

/**
 * @brief Discovered `fork()` wrapper function descriptor (e.g. `forkshell`).
 */
struct vf_fork_wrapper_t {
  char *name;        /**< Function identifier (e.g. `"forkshell"`) */
  size_t arity;      /**< Number of formal parameters */
  int defined_in_tu; /**< 1 if defined in the current CST tree, 0 if sibling */
  int called_in_tu;  /**< 1 if at least one call site was rewritten in TU */
};

/**
 * @brief Mutable shell/global state variable snapshotted across subshells.
 */
struct vf_state_var_t {
  char *name;       /**< Variable identifier (e.g. `"exitstatus"`) */
  char *decl_type;  /**< Clean C89 type prefix (e.g. `"int"`, `"struct X *"`) */
  char *arr_suffix; /**< Array dimensions (e.g. `"[2]"`) or `""` */
  int is_agg_or_arr; /**< 1 if struct/union/array requiring `memcpy`/`memset` */
};

/**
 * @brief Lexicographically compares token `tk` against NUL-terminated `s`.
 *
 * @param[in] tk Token to inspect.
 * @param[in] s NUL-terminated string to compare against.
 * @return 0 if equal, negative if `tk < s`, positive if `tk > s`.
 */
int vf_tok_cmp(const cdd_token_t *tk, const char *s);

/**
 * @brief Duplicates `src[0..len)` into a NUL-terminated heap string.
 *
 * @param[in] src Source character bytes.
 * @param[in] len Byte length to copy.
 * @param[out] out_str Receives newly allocated string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
NO_DISCARD cdd_c_error_t vf_strndup(const char *src, size_t len,
                                    char **out_str);

/**
 * @brief Frees a dynamic array of `struct vf_fork_wrapper_t`.
 *
 * @param[in,out] arr Wrapper array (or NULL).
 * @param[in] count Number of entries.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t vf_wrappers_free(struct vf_fork_wrapper_t *arr,
                                          size_t count);

/**
 * @brief Frees a dynamic array of `struct vf_state_var_t`.
 *
 * @param[in,out] arr State variable array (or NULL).
 * @param[in] count Number of entries.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t vf_state_vars_free(struct vf_state_var_t *arr,
                                            size_t count);

/**
 * @brief Scans a single top-level item starting at `item_s` (`brace_depth ==
 * 0`) to classify function definitions vs file-scope declarations.
 *
 * @param[in] toks Token array.
 * @param[in] ntoks Total token count.
 * @param[in] item_s Inclusive start index of top-level item.
 * @param[out] out_is_fn Receives 1 if function definition, 0 otherwise.
 * @param[out] out_fn_idx Receives function name token index (if fn def).
 * @param[out] out_lp Receives parameter list `(` index (if fn def).
 * @param[out] out_rp Receives parameter list `)` index (if fn def).
 * @param[out] out_lb Receives function body `{` index (if fn def).
 * @param[out] out_end Receives inclusive end token (`;` or `}`) of item.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
NO_DISCARD cdd_c_error_t vf_scan_top_item(const cdd_token_t *toks, size_t ntoks,
                                          size_t item_s, int *out_is_fn,
                                          size_t *out_fn_idx, size_t *out_lp,
                                          size_t *out_rp, size_t *out_lb,
                                          size_t *out_end);

/**
 * @brief Discovers `fork()` wrapper functions defined either in `tree` itself
 * or in sibling `<stem>.c` translation units paired with local `#include
 * "<stem>.h"` headers.
 *
 * @param[in] tree Active CST tree.
 * @param[in] config Transformation configuration.
 * @param[in,out] io_wrappers Dynamic array of discovered fork wrappers.
 * @param[in,out] io_count Number of entries in `*io_wrappers`.
 * @return CDD_C_SUCCESS or error code on OOM/parse failure.
 */
NO_DISCARD cdd_c_error_t vf_discover_all_wrappers(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    struct vf_fork_wrapper_t **io_wrappers, size_t *io_count);

/**
 * @brief Collects file-scope mutable variables (either `extern` scalar/pointer
 * globals from local headers when `mode_extern == 1`, or TU-local `static`
 * variables when `mode_extern == 0`, or TU-defined small arrays/scalars when
 * `mode_extern == 2`) from `toks[0..ntoks)`.
 *
 * @param[in] toks Token array to scan.
 * @param[in] ntoks Total token count.
 * @param[in] mode_extern 0 for file-scope `static` vars, 1 for `extern` header
 * scalar/pointer globals + cleanup prototypes, 2 for TU-defined non-`const`
 * fixed-bound arrays (`tpip[2]`).
 * @param[in,out] io_vars Dynamic state variable vector.
 * @param[in,out] io_count Number of entries in `*io_vars`.
 * @param[in,out] io_has_exitshell Optional flag set to 1 if `exitshell` seen.
 * @param[in,out] io_has_unwindredir Optional flag set to 1 if `unwindredir`
 * seen.
 * @param[in,out] io_has_flushall Optional flag set to 1 if `awm_user_flushall`
 * or `flushall` seen.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t vf_collect_vars_from_tokens(
    const cdd_token_t *toks, size_t ntoks, int mode_extern,
    struct vf_state_var_t **io_vars, size_t *io_count, int *io_has_exitshell,
    int *io_has_unwindredir, int *io_has_flushall);

/**
 * @brief Collects visible external shell state variables and cleanup hook
 * declarations across `tree` and its directly `#include`d local `"..."`
 * headers.
 *
 * @param[in] tree Active CST tree (defining a `fork()` wrapper).
 * @param[in] config Transformation configuration.
 * @param[in,out] io_vars Dynamic state variable vector.
 * @param[in,out] io_count Entry count in `*io_vars`.
 * @param[out] out_has_exitshell Receives 1 if `exitshell` prototype visible.
 * @param[out] out_has_unwindredir Receives 1 if `unwindredir` visible.
 * @param[out] out_has_flushall Receives 1 if `awm_user_flushall`/`flushall`
 * visible.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
NO_DISCARD cdd_c_error_t vf_collect_wrapper_tu_globals(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    struct vf_state_var_t **io_vars, size_t *io_count, int *out_has_exitshell,
    int *out_has_unwindredir, int *out_has_flushall);

#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `vf_strndup`. */
#define vf_strndup(src, len, out_str)                                          \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__, vf_strndup((src), (len), (out_str)))
/** @brief Callsite-tracking wrapper for `vf_scan_top_item`. */
#define vf_scan_top_item(toks, ntoks, item_s, out_fn, out_fni, out_lp, out_rp, \
                         out_lb, out_end)                                      \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                vf_scan_top_item((toks), (ntoks), (item_s), (out_fn),          \
                                 (out_fni), (out_lp), (out_rp), (out_lb),      \
                                 (out_end)))
#endif

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_TRANSFORMERS_MSVC_PORT_VFORK_LOWERING_INTERNAL_H */
