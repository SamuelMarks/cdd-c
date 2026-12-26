/**
 * @file c_lowering_modern_internal.h
 * @brief Internal cross-TU declarations for Phase 3.1 modern C99/C11/C23 CST
 * lowering passes.
 */
#ifndef CDD_TRANSFORMERS_C_LOWERING_MODERN_INTERNAL_H
#define CDD_TRANSFORMERS_C_LOWERING_MODERN_INTERNAL_H

/* clang-format off */
#include "c_lowering_internal.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Appends a string fragment into `buf`.
 *
 * @param[in,out] buf Destination buffer.
 * @param[in,out] io_len Current string length in `buf`.
 * @param[in] str Fragment to append.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t c_low_buf_cat(char *buf, size_t *io_len,
                                                    const char *str);

/**
 * @brief Checks whether token `t`'s bounded slice contains `needle`.
 *
 * @param[in] t Token to inspect.
 * @param[in] needle Substring to match.
 * @param[out] out_has Receives 1 if found within `t->length`, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t c_low_tok_contains(const cdd_token_t *t,
                                                         const char *needle,
                                                         int *out_has);

/**
 * @brief Strips whitespace and newline trivia nodes while preserving comments.
 *
 * @param[in,out] head_ptr Address of trivia list head pointer.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_low_strip_ws_trivia(cdd_trivia_t **head_ptr);

/**
 * @brief Locates a token's owning CST node if still attached to `root`.
 *
 * @param[in] root Root CST node.
 * @param[out] tok Target token pointer.
 * @param[out] out_idx Child index in `*out_parent`.
 * @param[out] out_parent Owning parent node, or NULL if detached.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_low_opt_find_node(cdd_cst_node_t *root, cdd_token_t *tok, size_t *out_idx,
                    cdd_cst_node_t **out_parent);

/**
 * @brief Recursively sanitizes invalid UTF-8 bytes in comment trivia attached
 * to all tokens under `node`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] node Current CST node.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_low_sanitize_node_utf8(cdd_cst_tree_t *tree, cdd_cst_node_t *node);

/**
 * @brief Checks whether `s[p..len)` begins a C block or line comment.
 *
 * @param[in] s Character buffer.
 * @param[in] p Candidate start offset.
 * @param[in] len Buffer length.
 * @param[out] out_is_cmt Receives 1 if `s[p..p+1]` opens a C comment, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t c_low_starts_comment(const char *s,
                                                           size_t p, size_t len,
                                                           int *out_is_cmt);

/**
 * @brief Sanitizes invalid UTF-8 bytes inside trailing line or block
 * comments embedded inside a `#...` preprocessor directive token.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] tok Preprocessor directive token.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_low_sanitize_pp_comment_utf8(cdd_cst_tree_t *tree, cdd_token_t *tok);

/**
 * @brief Performs early CST hygiene:
 * - Sanitizes invalid non-UTF-8 bytes in comments (MSVC C4828)
 * - Evaluates `__has_include` on OpenWatcom / C89 (OpenWatcom E1195)
 * - Evaluates `#if 0`/`#if 1` or hoists `#if ... #endif` out of macro argument
 *   lists (MSVC C5101)
 * - Restores `_cdd_anon_N` tags on targets supporting native anonymous
 *   structs/unions (`iso-c99`, `modern`, `legacy`, `watcom`)
 * - Normalizes C23 empty `{}` / `(T){ char _pad; }` compound literals and
 *   initializers to `{ 0 }`
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_lower_hygiene_and_preproc(struct c_lowering_ctx_t *ctx);

/**
 * @brief Checks if `tok` is a standard C primitive/stdint type keyword or
 * qualifier (never a runtime VLA variable name).
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_ty Set to 1 if `tok` is a builtin type/qualifier keyword.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_low_is_builtin_type_or_qual(const cdd_token_t *tok, int *out_is_ty);

/**
 * @brief Checks if `toks[s..e_excl)` contains a runtime variable reference
 * (making an array bound a C99 VLA rather than an integer constant expression).
 *
 * @param[in] ctx Lowering context.
 * @param[in] toks Token array.
 * @param[in] s Start index.
 * @param[in] e_excl End index (exclusive).
 * @param[out] out_is_vla Set to 1 if runtime VLA bound.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_low_is_vla_bound(struct c_lowering_ctx_t *ctx, const cdd_token_t *toks,
                   size_t s, size_t e_excl, int *out_is_vla);

/**
 * @brief Lowers C23 `_Countof(arr)` and `<stdcountof.h>` `countof(arr)`
 * expressions (innermost-first) to `((size_t)(sizeof(arr) / sizeof((arr)[0])))`
 * while preserving user-defined `countof` functions, variables, or macros.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_lower_countof(struct c_lowering_ctx_t *ctx);

/**
 * @brief Lowers C23 additions (`[[...]]`, `nullptr`, `constexpr`, `1'000`,
 * `<stdckdint.h>`, `<stdcountof.h>`, `_Countof`/`countof`, 1-argument
 * `static_assert`), `max_align_t`, and `restrict` / `_Thread_local` keywords.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_lower_keywords_and_c23(struct c_lowering_ctx_t *ctx);

/**
 * @brief Lowers C99 array parameter qualifiers (`f(T a[static 16])`,
 * `f(T a[restrict 16])`, `f(T a[const N])`) and VLA parameters (`f(int n, T
 * a[n])`, `f(T a[*])`) to pointer parameters (`T *a` / `T * __restrict a`).
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_lower_array_params(struct c_lowering_ctx_t *ctx);

/**
 * @brief Lowers local C99 Variable Length Arrays (arbitrary size expressions,
 * multi-dimensional VLAs, scoped `sizeof(vla)`, and `alloca`/`malloc`/`hybrid`
 * modes with scope/return/break/continue cleanup).
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_lower_vlas(struct c_lowering_ctx_t *ctx);

/**
 * @brief Lowers C11 `_Atomic(T)` / `_Atomic T` declarations, `<stdatomic.h>`
 * `atomic_*_explicit` / `atomic_exchange*` / `atomic_compare_exchange_*`
 * intrinsics, and direct load, store, `++`, `--`, `+=`, `-=`, `|=`, `&=`, `^=`
 * operations with proper lexical scoping.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_lower_atomics(struct c_lowering_ctx_t *ctx);

/**
 * @brief Checks if `tok` is `static`, `extern`, an uppercase storage-class
 * macro (`STATIC`, `PRIVATE`, `LOCAL`, `EXTERN`, `INTERNAL`, `HIDDEN`), or a
 * TU / `-I` header `#define` expanding to `static`/`extern`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] tok Token to inspect.
 * @param[out] out_is_st Set to 1 if storage-class specifier/macro.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t c_low_is_storage_spec_tok(
    struct c_lowering_ctx_t *ctx, const cdd_token_t *tok, int *out_is_st);

/**
 * @brief Folds a string-literal boolean constant expression in
 * `tree->base_tokens->tokens[expr_s..semi_idx)` in place to `"1"` or `"0"`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] expr_s Inclusive start token index after `=`.
 * @param[in] semi_idx Token index of terminating `;`.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t c_low_try_fold_str_logic_span(
    cdd_cst_tree_t *tree, size_t expr_s, size_t semi_idx);

/**
 * @brief Lowers scalar `const` integer constant expressions into array bounds,
 * `case` labels, and file-scope static initializers; normalizes C99 external
 * `inline` definitions to `static __inline` without duplicating storage-class
 * macros; elides C11 duplicate identical `typedef` declarations; and lowers
 * MSVC C2124 floating-point `/ 0.0` literal divisions.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_lower_const_fold_typedefs_and_inline(struct c_lowering_ctx_t *ctx);

/**
 * @brief Runs `_Bool` / `bool` rvalue conversion normalization passes (up to 4
 * fixed-point iterations for nested calls/casts) and detects bare C23
 * `bool` / `true` / `false` usage on C89 profiles requiring the `<stdbool.h>`
 * fallback shim.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_lower_bool_conversions(struct c_lowering_ctx_t *ctx);

/**
 * @brief Classifies a numeric literal slice `s[0..len)` for IEEE-754 division
 * lowering (detecting float vs integer literals, `float`/`double`/`long double`
 * precision suffixes, and zero value).
 *
 * @param[in] s Pointer to numeric token bytes (`len > 0`).
 * @param[in] len Length of `s` in bytes.
 * @param[out] out_is_float Set to 1 if floating-point literal, 0 if integer.
 * @param[out] out_prec Precision rank: 0 `double`, 1 `float`, 2 `long double`.
 * @param[out] out_is_zero Set to 1 if literal evaluates to numeric zero.
 * @param[out] out_ok Set to 1 if `len < 64` and literal was parsed cleanly.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_low_parse_num_lit_ieee(const char *s, size_t len, int *out_is_float,
                         int *out_prec, int *out_is_zero, int *out_ok);

/**
 * @brief Lowers IEEE-754 compile-time and runtime floating-point divisions by
 * zero (`+1.0/0.0`, `-1.0/0.0`, `0.0/0.0`, `1.0/-0.0`, `#define INFINITY ...`,
 * file-scope/struct initializers, and zero-initialized float variable divisions
 * `R_Zero = 0.0; 1.0 / R_Zero;`) without `C2124`, `C4056`, `C4756`, `C4723`, or
 * `#pragma warning`.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_lower_ieee754_div0(struct c_lowering_ctx_t *ctx);

/**
 * @brief Lowers trailing struct flexible array member declarations (`T f[];`
 * and GNU `T f[0];`) to `T f[1];` on strict C89 profiles (`C4200`), and lowers
 * GNU `T f[0];` to standard C99/C11 `T f[];` on `MSVC_MODERN`.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t
c_lower_fam_member_decls(struct c_lowering_ctx_t *ctx);

#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_buf_cat`. */
#define c_low_buf_cat(buf, io_len, str)                                        \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_buf_cat((buf), (io_len), (str)))
/** @brief Callsite-tracking wrapper for `c_low_tok_contains`. */
#define c_low_tok_contains(t, needle, out_has)                                 \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_tok_contains((t), (needle), (out_has)))
/** @brief Callsite-tracking wrapper for `c_low_starts_comment`. */
#define c_low_starts_comment(s, p, len, out_is_cmt)                            \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_starts_comment((s), (p), (len), (out_is_cmt)))
/** @brief Callsite-tracking wrapper for `c_low_is_builtin_type_or_qual`. */
#define c_low_is_builtin_type_or_qual(tok, out_is_ty)                          \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_builtin_type_or_qual((tok), (out_is_ty)))
/** @brief Callsite-tracking wrapper for `c_low_is_storage_spec_tok`. */
#define c_low_is_storage_spec_tok(ctx, tok, out_is_st)                         \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_storage_spec_tok((ctx), (tok), (out_is_st)))
/** @brief Callsite-tracking wrapper for `c_low_strip_ws_trivia`. */
#define c_low_strip_ws_trivia(head_ptr)                                        \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__, c_low_strip_ws_trivia((head_ptr)))
/** @brief Callsite-tracking wrapper for `c_low_opt_find_node`. */
#define c_low_opt_find_node(root, tok, out_idx, out_parent)                    \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_opt_find_node((root), (tok), (out_idx), (out_parent)))
/** @brief Callsite-tracking wrapper for `c_low_parse_num_lit_ieee`. */
#define c_low_parse_num_lit_ieee(s, len, out_fl, out_pr, out_zr, out_ok)       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_parse_num_lit_ieee((s), (len), (out_fl), (out_pr),       \
                                         (out_zr), (out_ok)))
/** @brief Callsite-tracking wrapper for `c_low_is_vla_bound`. */
#define c_low_is_vla_bound(ctx, toks, s, e_excl, out_is_vla)                   \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_is_vla_bound((ctx), (toks), (s), (e_excl), (out_is_vla)))
#endif

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_TRANSFORMERS_C_LOWERING_MODERN_INTERNAL_H */
