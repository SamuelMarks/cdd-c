/**
 * @file gnu_standardizer_expr_internal.h
 * @brief Internal declarations shared across GNU expression standardization
 * units.
 */

#ifndef CDD_TRANSFORMERS_GNU_STANDARDIZER_EXPR_INTERNAL_H
#define CDD_TRANSFORMERS_GNU_STANDARDIZER_EXPR_INTERNAL_H

/* clang-format off */
#include "gnu_standardizer_internal.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Locates the enclosing statement node and its index inside the nearest
 * `CDD_CST_BLOCK`, setting `*out_block` to NULL if not inside a block.
 *
 * @param[in] node Starting CST node inside a statement.
 * @param[out] out_block Parent `CDD_CST_BLOCK` node or NULL.
 * @param[out] out_stmt_idx Child index of the statement inside `out_block`.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t gnu_expr_find_enclosing_block_stmt(
    cdd_cst_node_t *node, cdd_cst_node_t **out_block, size_t *out_stmt_idx);

/**
 * @brief Maps well-known standard C / POSIX pointer-returning function names to
 * `"void *"` or `"char *"` when system headers are not parsed.
 *
 * @param[in] tok Function identifier token.
 * @param[out] out_ret_ty Receives `"void *"`, `"char *"`, or NULL if unknown.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t gnu_expr_known_ptr_return_fn(const cdd_token_t *tok,
                                                      const char **out_ret_ty);

/**
 * @brief Extracts a leading pointer cast `(T *)` from `toks[0..cnt)` into
 * `out_ty` if present.
 *
 * @param[in] toks Token slice.
 * @param[in] cnt Token count.
 * @param[out] out_ty Destination type buffer.
 * @param[in] cap Capacity of `out_ty`.
 * @param[out] out_found Set to 1 if a leading pointer cast was extracted.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t
gnu_expr_extract_leading_ptr_cast(const cdd_token_t *toks, size_t cnt,
                                  char *out_ty, size_t cap, int *out_found);

/**
 * @brief Lowers GNU `void *` / function-pointer byte-stride arithmetic and
 * `__int128` unary, binary, shift, comparison, and compound-assignment
 * operators across `tree`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] ctx_p Active GNU standardizer context.
 * @return CDD_C_SUCCESS on success or error code.
 */
NO_DISCARD cdd_c_error_t gnu_expr_lower_vptr_and_i128(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *ctx_p);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_TRANSFORMERS_GNU_STANDARDIZER_EXPR_INTERNAL_H */
