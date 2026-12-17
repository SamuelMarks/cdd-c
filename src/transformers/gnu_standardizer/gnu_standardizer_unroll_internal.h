/**
 * @file gnu_standardizer_unroll_internal.h
 * @brief Internal declarations shared across GNU statement-expression, cleanup,
 * VLA, and computed-goto standardization units.
 */

#ifndef CDD_TRANSFORMERS_GNU_STANDARDIZER_UNROLL_INTERNAL_H
#define CDD_TRANSFORMERS_GNU_STANDARDIZER_UNROLL_INTERNAL_H

/* clang-format off */
#include "gnu_standardizer_internal.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/** @brief Recorded local scalar variable inside a statement expression. */
struct unroll_local_var_t {
  char name[64];  /**< Original variable identifier */
  char fresh[64]; /**< Alpha-renamed hoisted variable identifier */
  char type[160]; /**< Hoisted C type string */
};

/**
 * @brief Checks whether `tok` is a preprocessor directive token (`#...`).
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_pp Receives 1 if preprocessor directive token, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_is_preproc_tok(const cdd_token_t *tok,
                                                   int *out_is_pp);

/**
 * @brief Checks whether `prev_tok` immediately preceding `(` makes `({` a
 * function or macro call argument rather than a GNU statement expression (`3`).
 *
 * @param[in] prev_tok Non-empty token immediately preceding `(`.
 * @param[out] out_is_call_arg Receives 1 if `({` is a call/macro brace
 * argument, 0 if statement expression.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t
gnu_unroll_is_call_brace_arg(const cdd_token_t *prev_tok, int *out_is_call_arg);

/**
 * @brief Appends `suffix` onto `tok` in `tree` while preserving `tok->kind`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] suffix Null-terminated suffix string.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_append_tok(cdd_cst_tree_t *tree,
                                               cdd_token_t *tok,
                                               const char *suffix);

/**
 * @brief Collects all non-empty leaf tokens inside `inner_block` (excluding its
 * outermost `{` and `}` tokens) into a newly allocated array.
 *
 * @param[in] inner_block Statement-expression `CDD_CST_BLOCK` node.
 * @param[out] out_toks Receives heap-allocated token copy array (or NULL if 0).
 * @param[out] out_cnt Receives number of tokens in `*out_toks`.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_collect_inner_tokens(
    const cdd_cst_node_t *inner_block, cdd_token_t **out_toks, size_t *out_cnt);

/**
 * @brief Parses a single-declarator scalar local variable declaration
 * `Type [*quals] name [= init]` from `toks[0..cnt)` if valid.
 *
 * @param[in] gctx GNU standardizer context.
 * @param[in] scope_node Enclosing CST node for typedef lookup.
 * @param[in] toks Statement token slice (excluding trailing `;`).
 * @param[in] cnt Token count in `toks`.
 * @param[out] out_is_decl Set to 1 if `toks` is a declaration (even if
 * non-scalar).
 * @param[out] out_is_scalar Set to 1 if `toks` is a pure scalar single
 * declarator.
 * @param[out] out_var Populated variable name and type when `out_is_scalar ==
 * 1`.
 * @param[out] out_has_init Set to 1 if `= init` is present.
 * @param[out] out_init_s Receives start index of `init` inside `toks`.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_parse_scalar_decl(
    struct gnu_standardizer_ctx_t *gctx, cdd_cst_node_t *scope_node,
    const cdd_token_t *toks, size_t cnt, int *out_is_decl, int *out_is_scalar,
    struct unroll_local_var_t *out_var, int *out_has_init, size_t *out_init_s);

/**
 * @brief Formats `toks[0..cnt)` into `out_buf`, alpha-renaming any identifier
 * matching `vars[0..num_vars)` (when not a `.` or `->` member access).
 *
 * @param[in] toks Source token slice.
 * @param[in] cnt Token count.
 * @param[in] vars Recorded local variables with `fresh` names.
 * @param[in] num_vars Number of active variables in `vars`.
 * @param[out] out_buf Destination string buffer.
 * @param[in] cap Buffer capacity.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_format_renamed_tokens(
    const cdd_token_t *toks, size_t cnt, const struct unroll_local_var_t *vars,
    size_t num_vars, char *out_buf, size_t cap);

/**
 * @brief Checks if `tokens[start..end)` inside a statement expression starts
 * with a control statement or declaration rather than a value expression, and
 * infers the exact result type (`4f`).
 *
 * @param[in] gctx Optional GNU standardizer context.
 * @param[in] scope_node CST block node of the statement expression.
 * @param[in] tokens Token array (`val_toks` or `base_tokens`).
 * @param[in] start Inclusive start token index of final statement.
 * @param[in] end Exclusive end token index (before `;`).
 * @param[in] vars Optional recorded inner local variables.
 * @param[in] num_vars Number of entries in `vars`.
 * @param[in] base_toks Full TU base token array for enclosing context fallback.
 * @param[in] lp_idx Index of `(` of `({ ... })` in `base_toks`.
 * @param[out] out_is_void Receives 1 if void/non-value statement, 0 otherwise.
 * @param[out] out_type Buffer receiving evaluated value type when non-void.
 * @param[in] type_cap Capacity of `out_type`.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_classify_final_stmt(
    struct gnu_standardizer_ctx_t *gctx, cdd_cst_node_t *scope_node,
    const cdd_token_t *tokens, size_t start, size_t end,
    const struct unroll_local_var_t *vars, size_t num_vars,
    const cdd_token_t *base_toks, size_t lp_idx, int *out_is_void,
    char *out_type, size_t type_cap);

/**
 * @brief Finds the last non-empty lexical token inside a CST child entry.
 *
 * @param[in] ch CST child entry.
 * @param[out] out_tok Receives pointer to last non-empty token, or NULL if
 * none.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_last_nonempty_tok(
    const cdd_cst_child_t *ch, const cdd_token_t **out_tok);

/**
 * @brief Wraps a detached `inner_block` between an optional header snippet and
 * trailing whitespace/newline token, splicing the resulting children into
 * `*enc_container` at `enc_stmt_idx`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] wrap_kind CST node kind for the temporary wrapper.
 * @param[in] hdr_snip Optional C prefix snippet (may be NULL).
 * @param[in,out] inner_block Detached inner `CDD_CST_BLOCK` node (consumed).
 * @param[in] is_newline 1 to emit trailing newline, 0 to emit trailing space.
 * @param[in,out] enc_container Enclosing block or translation unit pointer.
 * @param[in] enc_stmt_idx Child index at which to splice.
 * @return CDD_C_SUCCESS on success, or error code on OOM/fault injection.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_splice_wrapped_block(
    cdd_cst_tree_t *tree, enum cdd_cst_node_kind_t wrap_kind,
    const char *hdr_snip, cdd_cst_node_t *inner_block, int is_newline,
    cdd_cst_node_t **enc_container, size_t enc_stmt_idx);

/**
 * @brief Scans forward from `*io_sk` to the terminating `;` of an unbraced
 * sub-statement while tracking balanced parentheses, brackets, and braces.
 *
 * @param[in] tokens Base token array.
 * @param[in] total Total base token count.
 * @param[in,out] io_sk Start token index; updated to index after `;` if found.
 * @param[out] out_semi Receives terminating `;` token pointer, or NULL if none.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_scan_substmt_end(cdd_token_t *tokens,
                                                     size_t total,
                                                     size_t *io_sk,
                                                     cdd_token_t **out_semi);

/**
 * @brief Appends a null statement `;` after any bare label `label:` immediately
 * preceding a preprocessor directive (`alloc:\n#endif\n\tINTOFF;`) so the label
 * remains valid inside its conditional branch while lowered blocks stay
 * strictly after `#endif`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] tokens Base token array.
 * @param[in] lp_idx Index of `(` of `({ ... })`.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_guard_label_before_preproc(
    cdd_cst_tree_t *tree, cdd_token_t *tokens, size_t lp_idx);

/**
 * @brief Locates the opening `{` token index of the enclosing
 * compound-statement block (or outermost function block when `force_fn_top` is
 * non-zero) for hoisting uninitialized `T __cdd_stmt_expr_N;` declarations.
 *
 * @param[in] tokens Base token array.
 * @param[in] lp_idx Index of `(` of `({ ... })`.
 * @param[in] force_fn_top 1 to hoist to the outermost function `{`.
 * @param[out] out_lb_idx Receives `{` token index, or `(size_t)-1` if none.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_find_hoist_lbrace(const cdd_token_t *tokens,
                                                      size_t lp_idx,
                                                      int force_fn_top,
                                                      size_t *out_lb_idx);

/**
 * @brief Checks whether `({ ... })` at `lp_idx .. rparen_idx` is the sole
 * expression of a void-context expression statement (`({ ... });`).
 *
 * @param[in] tokens Base token array.
 * @param[in] lp_idx Index of `(` of `({ ... })`.
 * @param[in] rparen_idx Index of `)` of `({ ... })`.
 * @param[out] out_outer_lp Outermost grouping `(` index to elide.
 * @param[out] out_outer_rp Outermost grouping `)` index to elide.
 * @param[out] out_semi_idx Statement-terminating `;` index to elide.
 * @param[out] out_is_void_ctx Set to 1 if void-context expression statement.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_is_void_stmt_context(
    const cdd_token_t *tokens, size_t lp_idx, size_t rparen_idx,
    size_t *out_outer_lp, size_t *out_outer_rp, size_t *out_semi_idx,
    int *out_is_void_ctx);

/**
 * @brief Classifies whether a final value expression `toks[s..e)` inside a
 * void-context statement expression already has a top-level side effect (`=`,
 * `++`, `--`, or call) vs. is a pure constant or variable expression.
 *
 * @param[in] toks Inner statement-expression token array.
 * @param[in] s Inclusive start index of final expression.
 * @param[in] e Exclusive end index of final expression.
 * @param[out] out_has_top_sfx Set to 1 if safe as standalone C statement.
 * @param[out] out_has_ident Set to 1 if expression references any identifier.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t
gnu_unroll_classify_void_final_expr(const cdd_token_t *toks, size_t s, size_t e,
                                    int *out_has_top_sfx, int *out_has_ident);

/**
 * @brief Hoists a GNU statement expression `({ s_1; ... s_k; })` starting at
 * `tokens[lp_idx]` (`(`) and `tokens[lp_idx + 1]` (`{`) before its enclosing
 * statement in CST.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] gctx GNU standardizer context.
 * @param[in] lp_idx Token index of `(` in `tree->base_tokens`.
 * @param[in] lbrace_idx Token index of `{` in `tree->base_tokens`.
 * @param[in] current_depth Current function/block brace nesting depth.
 * @param[out] out_rbrace_idx Receives token index of matching `}` if lowered.
 * @param[out] out_rparen_skip Receives `rparen_idx` when inner tokens were
 * detached inline (0 when `inner_block` remains in CST for inner traversal).
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_hoist_stmt_expr(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *gctx, size_t lp_idx,
    size_t lbrace_idx, int current_depth, size_t *out_rbrace_idx,
    size_t *out_rparen_skip);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_TRANSFORMERS_GNU_STANDARDIZER_UNROLL_INTERNAL_H */
