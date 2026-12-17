/**
 * @file cdd_cst_semantic_internal.h
 * @brief Internal shared declarations for CST semantic symbol and aggregate
 * analysis.
 */
#ifndef CDD_CLASSES_PARSE_CDD_CST_SEMANTIC_INTERNAL_H
#define CDD_CLASSES_PARSE_CDD_CST_SEMANTIC_INTERNAL_H

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_cdd_export.h"
#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include "c_str_span.h"
#include "cdd_cst_parser.h"
#include "cdd_cst_semantic.h"
#include "functions/parse/fs.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

#ifdef CDD_BUILD_TESTS
/** @brief Deterministic fault-injection counter for CST semantic helpers. */
extern C_CDD_EXPORT int g_cdd_sem_fail_step;
#endif

/** @brief Maximum header include recursion depth during pre-scanning. */
#define CDD_SEMANTIC_MAX_INCLUDE_DEPTH 8

/**
 * @brief State tracked while populating semantic symbols and scanning headers.
 */
struct cdd_semantic_scan_ctx_t {
  const char *const *include_dirs; /**< Header search directories */
  size_t num_include_dirs;         /**< Number of search directories */
  const char *cur_dir;  /**< Directory of currently scanned file/header */
  char **visited_slots; /**< Open-addressed canonical-path hash set */
  size_t visited_cap;   /**< Allocated slot capacity (power of two) */
  size_t num_visited;   /**< Number of visited canonical header paths */
  int depth;            /**< Current header recursion depth */
  int is_external;      /**< 1 when scanning an external header tree */
  int anon_tag_seq;     /**< Sequence counter for unnamed struct/union tags */
  char last_brace_btype[128]; /**< Base type carried across `, x = { ... }` */
};

/**
 * @brief Checks whether `tok` matches an indexed object-like qualifier or
 * attribute macro in `env`.
 *
 * @param[in] env Active scope environment.
 * @param[in] tok Identifier token to test.
 * @param[in] allow_empty Non-zero to also match empty object-like `#define`s.
 * @param[out] out_is_qm Receives 1 if `tok` is a qualifier macro, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t
cdd_sem_check_qual_macro(const cdd_cst_scope_env_t *env, const cdd_token_t *tok,
                         int allow_empty, int *out_is_qm);

/**
 * @brief Non-fatal scope symbol lookup helper that sets `*out_sym = NULL` when
 * absent.
 *
 * @param[in] env Scope environment.
 * @param[in] name Symbol identifier.
 * @param[in] kind Symbol namespace/kind.
 * @param[out] out_sym Receives found symbol pointer, or NULL if absent.
 * @return CDD_C_SUCCESS on lookup completion, or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t cdd_sem_try_lookup_symbol(
    cdd_cst_scope_env_t *env, const char *name, enum cdd_cst_symbol_kind_t kind,
    cdd_cst_symbol_t **out_sym);

/**
 * @brief Adds a symbol with an associated canonical C type string.
 *
 * @param[in,out] env Scope environment.
 * @param[in] name Non-empty symbol identifier.
 * @param[in] kind Symbol namespace/kind.
 * @param[in] type_str Non-empty canonical C type string.
 * @param[in] decl_node Optional CST declaration node.
 * @param[out] out_sym Optional pointer receiving the created symbol.
 * @return CDD_C_SUCCESS on success, or error code.
 */
NO_DISCARD cdd_c_error_t cdd_sem_register_typed_symbol(
    cdd_cst_scope_env_t *env, const char *name, enum cdd_cst_symbol_kind_t kind,
    const char *type_str, cdd_cst_node_t *decl_node,
    cdd_cst_symbol_t **out_sym);

/**
 * @brief Parses declarators following a base type string (e.g. `int *a, b[4];`)
 * and registers either struct/union fields or scope variables/typedefs.
 *
 * @param[in,out] env Active scope environment.
 * @param[in] base_type Non-empty base declaration-specifier type string.
 * @param[in] is_typedef Non-zero if `typedef` storage class was present.
 * @param[in,out] tag_owner Optional struct/union tag symbol when parsing
 * members.
 * @param[in] toks Declarator token array (up to `;`).
 * @param[in] n Number of tokens in `toks`.
 * @param[in] decl_node Optional CST declaration node.
 * @return CDD_C_SUCCESS on success, or error code.
 */
NO_DISCARD cdd_c_error_t cdd_sem_parse_declarator_list(
    cdd_cst_scope_env_t *env, const char *base_type, int is_typedef,
    cdd_cst_symbol_t *tag_owner, const cdd_token_t *const *toks, size_t n,
    cdd_cst_node_t *decl_node);

/**
 * @brief Checks if `tok` matches any string in `table[0..count)`.
 *
 * @param[in] tok Token to inspect.
 * @param[in] table Array of null-terminated strings.
 * @param[in] count Number of entries in `table`.
 * @param[out] out_match Receives 1 if matched, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t cdd_sem_tok_in_table(const cdd_token_t *tok,
                                              const char *const *table,
                                              size_t count, int *out_match);

/**
 * @brief Checks whether a token starts a C control-flow statement rather than a
 * declaration or function definition.
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_ctrl Receives 1 if control keyword, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t cdd_sem_is_control_kw(const cdd_token_t *tok,
                                               int *out_is_ctrl);

/**
 * @brief Appends a space-separated token spelling into a fixed buffer.
 *
 * @param[in,out] buf Destination string buffer.
 * @param[in] cap Buffer byte capacity.
 * @param[in,out] io_len Current string length in `buf`.
 * @param[in] str Token text pointer.
 * @param[in] len Length of `str`.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t cdd_sem_buf_append_tok(char *buf, size_t cap,
                                                size_t *io_len, const char *str,
                                                size_t len);

/**
 * @brief Skips `__attribute__((...))`, `__declspec(...)`, `_Pragma(...)`,
 * `_Alignas(...)`, or `__aligned(...)` at index `*io_idx`.
 *
 * @param[in] toks Array of token pointers.
 * @param[in] n Number of tokens.
 * @param[in,out] io_idx Current index; advanced past attribute if matched.
 * @param[out] out_skipped Receives 1 if an attribute was skipped, else 0.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t cdd_sem_skip_attr(const cdd_token_t *const *toks,
                                           size_t n, size_t *io_idx,
                                           int *out_skipped);

/**
 * @brief Collects direct token children of a CST node into a small stack array.
 *
 * @param[in] node CST node whose direct token children to collect.
 * @param[out] out_toks Destination array of token pointers.
 * @param[in] cap Maximum capacity of `out_toks`.
 * @param[out] out_count Number of tokens collected.
 * @param[out] out_block First direct `CDD_CST_BLOCK` child if any.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t cdd_sem_collect_direct_tokens(
    cdd_cst_node_t *node, const cdd_token_t **out_toks, size_t cap,
    size_t *out_count, cdd_cst_node_t **out_block);

/**
 * @brief Extracts base type specifiers from `toks[0..n)` and returns the index
 * where the declarator begins.
 *
 * @param[in] env Scope environment for typedef disambiguation.
 * @param[in] toks Array of statement tokens.
 * @param[in] n Number of tokens.
 * @param[out] out_is_typedef Receives 1 if `typedef` was present.
 * @param[out] out_base_type Buffer receiving canonical base type string.
 * @param[in] base_cap Capacity of `out_base_type`.
 * @param[out] out_decl_start Index of first declarator token.
 * @return CDD_C_SUCCESS on success, or error code.
 */
NO_DISCARD cdd_c_error_t cdd_sem_extract_decl_specs(
    cdd_cst_scope_env_t *env, const cdd_token_t *const *toks, size_t n,
    int *out_is_typedef, char *out_base_type, size_t base_cap,
    size_t *out_decl_start);

/**
 * @brief Classifies pre-`{` tokens of a candidate aggregate declaration.
 *
 * @param[in] pre_toks Tokens preceding the `{ ... }` block.
 * @param[in] n_pre Number of tokens in `pre_toks`.
 * @param[out] out_is_typedef Receives 1 if `typedef` was present, else 0.
 * @param[out] out_agg_kind Receives -1 if function `(`, 0 if none, 1 struct,
 * 2 union, 3 enum.
 * @param[out] out_tag Buffer receiving explicit tag identifier (empty if anon).
 * @param[in] tag_cap Capacity of `out_tag`.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t cdd_sem_classify_agg_header(
    const cdd_token_t *const *pre_toks, size_t n_pre, int *out_is_typedef,
    int *out_agg_kind, char *out_tag, size_t tag_cap);

/**
 * @brief Registers an aggregate tag, its member fields or enumerators, and any
 * trailing declarators/typedefs.
 *
 * @param[in,out] env Active scope environment.
 * @param[in] is_typedef Non-zero if `typedef` storage class was present.
 * @param[in] agg_kind 1 for struct, 2 for union, 3 for enum.
 * @param[in] raw_tag Explicit tag name, or empty string for unnamed aggregate.
 * @param[in] body_block CST block node `{ ... }` of the aggregate.
 * @param[in] post_toks Trailing declarator tokens following `}`.
 * @param[in] n_post Number of tokens in `post_toks`.
 * @param[in] rec_decl Optional CST declaration node.
 * @param[in,out] field_owner Optional parent struct/union symbol for nested
 * member aggregates.
 * @param[in,out] ctx Semantic scan state.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t cdd_sem_register_aggregate_body(
    cdd_cst_scope_env_t *env, int is_typedef, int agg_kind, const char *raw_tag,
    cdd_cst_node_t *body_block, const cdd_token_t *const *post_toks,
    size_t n_post, cdd_cst_node_t *rec_decl, cdd_cst_symbol_t *field_owner,
    struct cdd_semantic_scan_ctx_t *ctx);

/**
 * @brief Analyzes a `struct`/`union`/`enum` aggregate declaration (optionally
 * split across `node` and `trailing_node` by the CST parser).
 *
 * @param[in,out] env Active scope environment.
 * @param[in] node CST node holding the aggregate specifier and `{ ... }` block.
 * @param[in] trailing_node Optional sibling CST node holding post-`}` tokens.
 * @param[in,out] field_owner Optional parent struct/union symbol for nested
 * aggregates.
 * @param[in,out] ctx Semantic scan state.
 * @param[out] out_consumed_next Receives 1 if `trailing_node` was consumed, -1
 * if function header.
 * @return CDD_C_SUCCESS on success, or error code.
 */
NO_DISCARD cdd_c_error_t cdd_sem_analyze_aggregate_into(
    cdd_cst_scope_env_t *env, cdd_cst_node_t *node,
    cdd_cst_node_t *trailing_node, cdd_cst_symbol_t *field_owner,
    struct cdd_semantic_scan_ctx_t *ctx, int *out_consumed_next);

/**
 * @brief Records formal parameter canonical C types onto `fn_sym->fields` for
 * both named and unnamed function prototype/definition parameter lists.
 *
 * @param[in,out] env Active scope environment.
 * @param[in,out] fn_sym Function symbol receiving parameter entries.
 * @param[in] param_toks Tokens inside outer `( ... )` of function signature.
 * @param[in] n Number of tokens in `param_toks`.
 * @return CDD_C_SUCCESS on success, or error code.
 */
NO_DISCARD cdd_c_error_t cdd_sem_record_fn_param_types(
    cdd_cst_scope_env_t *env, cdd_cst_symbol_t *fn_sym,
    const cdd_token_t *const *param_toks, size_t n);

/**
 * @brief Attempts to recognize a function definition signature in
 * `ftoks[0..fn)` and register its `CDD_CST_SYMBOL_FUNCTION` symbol.
 *
 * @param[in,out] env Active scope environment.
 * @param[in] ftoks Pre-body signature tokens.
 * @param[in] fn Number of tokens in `ftoks`.
 * @param[in] decl_node Optional CST declaration node.
 * @param[out] out_is_fn Receives 1 if a real function header was registered.
 * @param[out] out_lparen Receives index of `(` opening parameter list.
 * @param[out] out_rparen Receives index of matching `)`.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t cdd_sem_try_register_fn_tokens(
    cdd_cst_scope_env_t *env, const cdd_token_t *const *ftoks, size_t fn,
    cdd_cst_node_t *decl_node, int *out_is_fn, size_t *out_lparen,
    size_t *out_rparen);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_CLASSES_PARSE_CDD_CST_SEMANTIC_INTERNAL_H */
