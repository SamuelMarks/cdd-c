/**
 * @file multicall_internal.h
 * @brief Internal declarations for multicall applet external-symbol discovery,
 * CST-aware identifier prefixing, and `main` signature normalization.
 */
#ifndef CDD_TRANSFORMERS_MSVC_PORT_MULTICALL_INTERNAL_H
#define CDD_TRANSFORMERS_MSVC_PORT_MULTICALL_INTERNAL_H

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include "cdd_cst_transform.h"
#include "transformers/c_lowering/c_lowering_internal.h"
#include <string.h>
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/** @brief Keyword flag: `__attribute__`, `__attribute`, or `__declspec`. */
#define MC_KW_ATTR (1u << 0)
/** @brief Keyword flag: `extern`. */
#define MC_KW_EXTERN (1u << 1)
/** @brief Keyword flag: `static` or BSD `STATIC`. */
#define MC_KW_STATIC (1u << 2)
/** @brief Keyword flag: `typedef`. */
#define MC_KW_TYPEDEF (1u << 3)
/** @brief Keyword flag: `void`. */
#define MC_KW_VOID (1u << 4)
/** @brief Keyword flag: `const`, `__const`, or `__const__`. */
#define MC_KW_CONST (1u << 5)
/** @brief Keyword flag: `inline`, `__inline`, or `__inline__`. */
#define MC_KW_INLINE (1u << 6)
/** @brief Keyword flag: `struct`, `union`, or `enum`. */
#define MC_KW_AGG (1u << 7)
/** @brief Keyword flag: C control-flow or `sizeof` keyword. */
#define MC_KW_CTRL (1u << 8)
/** @brief Keyword flag: built-in C declaration specifier. */
#define MC_KW_DECL_SPEC (1u << 9)
/** @brief Keyword flag: FreeBSD `__unused`. */
#define MC_KW_UNUSED (1u << 10)
/** @brief Token flag: ternary `?` operator. */
#define MC_KW_QUESTION (1u << 11)
/** @brief Identifier flag: `main`. */
#define MC_KW_MAIN (1u << 12)

/** @brief Branch-minimal predicate: non-zero if `tk` is wiped or a `#...`
 * directive. */
#define MC_IS_SKIP_TOK(tk) (((tk)->length == 0u) | ((tk)->start[0] == '#'))

/** @brief Branch-minimal `#define` body whitespace/continuation predicate. */
#define MC_IS_DEF_WS(c)                                                        \
  (((c) == ' ') | ((c) == '\t') | ((c) == '\r') | ((c) == '\n') | ((c) == '\\'))

/** @brief Branch-minimal C statement boundary token kind predicate. */
#define MC_IS_STMT_BOUNDARY(k)                                                 \
  (((k) == CDD_TOKEN_SEMICOLON) | ((k) == CDD_TOKEN_LBRACE) |                  \
   ((k) == CDD_TOKEN_RBRACE) | ((k) == CDD_TOKEN_COLON))

/**
 * @brief Lexical local variable / parameter shadow entry inside a function.
 */
struct mc_shadow_var_t {
  const char *name; /**< Local identifier slice shadowing a file-scope symbol */
  size_t len;       /**< Byte length of `name` */
  int brace_lvl;    /**< Function brace level (`0` = param, `>= 1` = local) */
};

/**
 * @brief Classifies a token into a bitmask of `MC_KW_*` flags.
 *
 * @param[in] tk Token to inspect.
 * @param[out] out_flags Receives `MC_KW_*` bitmask (`0` if unmatched).
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t multicall_tok_kw_flags(const cdd_token_t *tk,
                                                unsigned int *out_flags);

/**
 * @brief Appends `sym[0..len)` to `*io_syms` if not excluded and not already
 * present.
 *
 * @param[in] sym Candidate symbol slice.
 * @param[in] len Byte length of `sym`.
 * @param[in] config Active transformation configuration.
 * @param[in,out] io_syms Dynamic string array.
 * @param[in,out] io_num_syms Current symbol count.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
NO_DISCARD cdd_c_error_t multicall_add_symbol_unique(
    const char *sym, size_t len, const cdd_transform_config_t *config,
    char ***io_syms, size_t *io_num_syms);

/**
 * @brief Skips `__attribute__((...))` / `__declspec(...)` when `kwf` has
 * `MC_KW_ATTR` and the following code token is `(`.
 *
 * @param[in] toks Base token array.
 * @param[in] k Index of attribute keyword token.
 * @param[in] limit Exclusive upper bound.
 * @param[in] kwf Pre-computed `MC_KW_*` flags for `toks[k]`.
 * @param[out] out_close Index of matching closing `)` when `*out_skipped == 1`.
 * @param[out] out_skipped Set to 1 if an attribute parenthesized argument list
 * was skipped, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t multicall_try_skip_attr(const cdd_token_t *toks,
                                                 size_t k, size_t limit,
                                                 unsigned int kwf,
                                                 size_t *out_close,
                                                 int *out_skipped);

/**
 * @brief Enters an `extern "C"` or `extern "C" {` linkage header at file scope.
 *
 * @param[in] toks Base token array.
 * @param[in] s0 Index of leading token of file-scope item.
 * @param[in] total Total tokens in `toks`.
 * @param[out] out_next_cur Receives cursor after `extern "C"` / `{` when
 * `*out_skipped == 1`.
 * @param[out] out_skipped Set to 1 if `extern "..."` was consumed, else 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t multicall_try_skip_extern_c(const cdd_token_t *toks,
                                                     size_t s0, size_t total,
                                                     size_t *out_next_cur,
                                                     int *out_skipped);

/**
 * @brief Scans past a `{ ... }` block starting at `toks[lb_idx] == '{'`.
 *
 * @param[in] toks Base token array.
 * @param[in] lb_idx Index of opening `{` token.
 * @param[in] total Total tokens in `toks`.
 * @param[out] out_after Index immediately after matching `}`, or `total` if
 * unclosed.
 * @param[out] out_closed Set to 1 if matching `}` was found, 0 if unclosed.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t multicall_find_matching_rbrace(const cdd_token_t *toks,
                                                        size_t lb_idx,
                                                        size_t total,
                                                        size_t *out_after,
                                                        int *out_closed);

/**
 * @brief Internal worker collecting external (and optionally file-scope
 * `static`) symbols from `tree`.
 *
 * @param[in] tree Parsed CST tree.
 * @param[in] config Active transformation configuration.
 * @param[in] is_header 1 if `tree` is an applet-local `.h` header.
 * @param[in] include_statics 1 to also collect file-scope `static` symbols.
 * @param[in,out] io_syms Deduplicated heap symbol array.
 * @param[in,out] io_num_syms Count of entries in `*io_syms`.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t multicall_collect_symbols_ex(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    int is_header, int include_statics, char ***io_syms, size_t *io_num_syms);

/**
 * @brief Checks if `id[0..len)` appears in `syms[0..num_syms)`.
 *
 * @param[in] id Candidate identifier bytes.
 * @param[in] len Byte length of `id`.
 * @param[in] syms Symbol string table.
 * @param[in] num_syms Number of entries in `syms`.
 * @param[out] out_found Set to 1 if `id` is in `syms`, else 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t multicall_in_sym_table(const char *id, size_t len,
                                                const char *const *syms,
                                                size_t num_syms,
                                                int *out_found);

/**
 * @brief Rewrites applet symbols inside a `#define` replacement body while
 * skipping the macro name, macro formal parameter names, `#param`, `##`,
 * `.ident` / `->ident`, comments, and string/character literals.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] tok `#define` preprocessor token.
 * @param[in] prefix Symbol prefix string.
 * @param[in] syms Symbol string table.
 * @param[in] num_syms Number of entries in `syms`.
 * @param[out] io_mutated Set to 1 if `tok` was modified.
 * @return CDD_C_SUCCESS or error code on OOM/fault injection.
 */
NO_DISCARD cdd_c_error_t multicall_rewrite_define_tok(
    cdd_cst_tree_t *tree, cdd_token_t *tok, const char *prefix,
    const char *const *syms, size_t num_syms, int *io_mutated);

/**
 * @brief Collects formal parameter identifiers from a function header parameter
 * list `toks[lp_idx + 1 .. rp_idx)` into `shadows`.
 *
 * @param[in] toks Base token array.
 * @param[in] lp_idx Opening `(` index of function parameter list.
 * @param[in] rp_idx Closing `)` index of function parameter list.
 * @param[out] shadows Local shadow stack array (capacity 64).
 * @param[in,out] io_nshadows Active count in `shadows`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t multicall_record_fn_param_shadows(
    const cdd_token_t *toks, size_t lp_idx, size_t rp_idx,
    struct mc_shadow_var_t *shadows, size_t *io_nshadows);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_TRANSFORMERS_MSVC_PORT_MULTICALL_INTERNAL_H */
