/**
 * @file gnu_standardizer_internal.h
 * @brief Internal declarations and prototypes for GNU standardizer transformer
 * passes.
 */

#ifndef CDD_TRANSFORMERS_GNU_STANDARDIZER_INTERNAL_H
#define CDD_TRANSFORMERS_GNU_STANDARDIZER_INTERNAL_H

/* clang-format off */
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt_msvc.h"
#include "c_cdd/safe_crt.h"
#include "c_cdd/format_specifiers.h"
#include "c_str_span.h"
#include "cdd_cst_transform.h"
#include "classes/parse/cdd_cst_builder.h"
#include "classes/parse/cdd_cst_factory.h"
#include "classes/parse/cdd_cst_mutate.h"

#ifdef _MSC_VER
#ifndef strdup
/** @brief MSVC POSIX strdup alias. */
#define strdup _strdup
#endif
#endif
#include "classes/parse/cdd_cst_cfg.h"
#include "classes/parse/cdd_cst_parser.h"
#include "classes/parse/cdd_cst_query.h"
#include "classes/parse/cdd_cst_scope.h"
#include "classes/parse/cdd_cst_semantic.h"
#include "classes/parse/cdd_cst_type_eval.h"
#include "classes/parse/numeric.h"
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
/** @brief MAX_LOCAL_LABELS */
#define MAX_LOCAL_LABELS 4
/** @brief MAX_VLAS */
#define MAX_VLAS 4
/** @brief MAX_CLEANUPS */
#define MAX_CLEANUPS 4
#else
/** @brief MAX_LOCAL_LABELS */
#define MAX_LOCAL_LABELS 256
/** @brief MAX_VLAS */
#define MAX_VLAS 256
/** @brief MAX_CLEANUPS */
#define MAX_CLEANUPS 256
#endif

#ifdef _MSC_VER
/** @brief ULL_HEX_FMT */
#define ULL_HEX_FMT "%I64x"
#else
/** @brief ULL_HEX_FMT */
#define ULL_HEX_FMT "%llx"
#endif

#ifdef CDD_BUILD_TESTS
/** @brief Fault-injection countdown for `gnu_alloc_node`. */
extern C_CDD_EXPORT volatile int g_gnu_alloc_fail;
/** @brief Fault-injection countdown for `replace_token_with_text`. */
extern C_CDD_EXPORT volatile int g_gnu_replace_fail;
/** @brief Fault-injection countdown for CST builder operations. */
extern C_CDD_EXPORT volatile int g_gnu_bld_fail;
/** @brief Fault-injection countdown for `gnu_malloc`. */
extern C_CDD_EXPORT volatile int g_gnu_malloc_fail;
/** @brief Fault-injection countdown for `gnu_find_node`. */
extern C_CDD_EXPORT volatile int g_gnu_find_fail;
#endif

/**
 * @brief Allocates a CST node of the specified kind.
 * @param[in] kind CST node kind.
 * @param[out] out_node Pointer to receive allocated CST node.
 * @return CDD_C_SUCCESS on success or CDD_C_ERROR_MEMORY on failure.
 */
C_CDD_EXPORT cdd_c_error_t gnu_alloc_node(enum cdd_cst_node_kind_t kind,
                                          cdd_cst_node_t **out_node);

/**
 * @brief Finds the parent CST node and child index containing a given token.
 * @param[in] root Root CST node to search.
 * @param[in] tok Target token to locate.
 * @param[out] out_idx Child index within the found parent node.
 * @param[out] out_node Found parent CST node.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t gnu_find_node(cdd_cst_node_t *root, cdd_token_t *tok,
                                         size_t *out_idx,
                                         cdd_cst_node_t **out_node);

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
 * @brief Parses a binary 128-bit literal (`0b...`) into high and low 64-bit
 * words.
 *
 * @param[in] str Binary literal string.
 * @param[in] len Length of literal string.
 * @param[out] out_high Pointer receiving the high 64 bits.
 * @param[out] out_low Pointer receiving the low 64 bits.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL
 * pointers.
 */
C_CDD_EXPORT cdd_c_error_t cdd_parse_bin_128_literal(const char *str,
                                                     size_t len,
                                                     uint64_t *out_high,
                                                     uint64_t *out_low);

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
 * @brief CST node visitor for validating and lowering inline assembly
 * statements.
 *
 * @param[in] node CST node to inspect.
 * @param[in,out] user_data User data context pointer.
 * @return CDD_C_SUCCESS on success, or error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_asm_visitor(cdd_cst_node_t *node,
                                           void *user_data);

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

/**
 * @brief Per-transformation context for the GNU standardizer pass.
 */
struct gnu_standardizer_ctx_t {
  cdd_cst_scope_env_t *sem_env;         /**< Semantic scope & symbol table */
  const cdd_transform_config_t *config; /**< Active transformation config */
  cdd_cst_tree_t *tree; /**< Active CST tree being transformed */
  int typeof_arr_idx;   /**< Counter for generated typeof array typedefs */
  int stmt_expr_idx;    /**< Counter for hoisted statement-expr temporaries */
  int cond_idx;         /**< Counter for hoisted Elvis ?: temporaries */
  int i128_idx;         /**< Counter for hoisted 128-bit op temporaries */
  int used_int128;      /**< 1 if __int128 or >64-bit literal lowered */
  uint64_t builtin_shim_mask; /**< 64-bit mask of exact builtin shim helpers */
};

/**
 * @brief Evaluates an expression or type slice using `gctx->sem_env` and
 * `cdd_cst_type_eval`.
 * @param[in] gctx Optional GNU standardizer context.
 * @param[in] context_node CST node providing lexical scope context.
 * @param[in] tokens Contiguous token slice to evaluate.
 * @param[in] num_tokens Number of tokens in slice.
 * @param[in] mode Evaluation mode (`cdd_cst_type_eval_mode_t`).
 * @param[out] out_buf Buffer receiving canonical C type string.
 * @param[in] out_cap Capacity of `out_buf`.
 * @param[out] out_is_type_expr Optional flag receiving 1 if `tokens` is a type.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_eval_expr_type_scoped(
    struct gnu_standardizer_ctx_t *gctx, cdd_cst_node_t *context_node,
    const cdd_token_t *tokens, size_t num_tokens, int mode, char *out_buf,
    size_t out_cap, int *out_is_type_expr);

/**
 * @brief Checks if `config` targets an MSVC compiler profile.
 * @param[in] config Optional transform configuration.
 * @param[out] out_is_msvc Receives 1 if targeting MSVC, 0 otherwise.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t
gnu_is_msvc_target(const cdd_transform_config_t *config, int *out_is_msvc);

/**
 * @brief Checks if `config` targets strict non-MSVC ISO C89.
 * @param[in] config Optional transform configuration.
 * @param[out] out_is_iso_c89 Receives 1 if strict ISO C89, 0 otherwise.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t gnu_is_strict_iso_c89(
    const cdd_transform_config_t *config, int *out_is_iso_c89);

/**
 * @brief Structurally flattens anonymous `struct` / `union` members into named
 * `__cdd_anon_N` fields and rewrites member accesses on legacy C89 / MSVC C89
 * profiles without emitting warning-suppression pragmas.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] config Optional transformation configuration.
 * @param[in,out] io_sem_env Pointer to caller's semantic scope environment
 * (`*io_sem_env` may be NULL; refreshed in-place if non-NULL).
 * @return CDD_C_SUCCESS on success, or error code.
 */
C_CDD_EXPORT cdd_c_error_t c_lower_anon_aggregates_standalone(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    cdd_cst_scope_env_t **io_sem_env);

/**
 * @brief Locates the owning CST node for `tok` when still attached to `root`,
 * setting `*out_node` to NULL when detached while percolating fault injection.
 *
 * @param[in] root Root CST node.
 * @param[in] tok Target token.
 * @param[out] out_idx Child index in `*out_node`.
 * @param[out] out_node Owning CST node or NULL.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t gnu_opt_find_node(cdd_cst_node_t *root,
                                             cdd_token_t *tok, size_t *out_idx,
                                             cdd_cst_node_t **out_node);

/**
 * @brief Resolves the innermost lexical scope enclosing `node` if present,
 * preserving `*io_scope` when unmapped while percolating fault injection.
 *
 * @param[in] env Semantic scope environment.
 * @param[in] node Context CST node.
 * @param[in,out] io_scope Default/fallback scope updated if a narrower scope is
 * found.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t
gnu_opt_scope_for_node(const cdd_cst_scope_env_t *env,
                       const cdd_cst_node_t *node, cdd_cst_scope_t **io_scope);

/**
 * @brief Looks up an optional symbol in `scope` outward, setting `*out_sym` to
 * NULL when absent while percolating fault injection.
 *
 * @param[in] scope Starting lexical scope.
 * @param[in] name Identifier name.
 * @param[in] kind Symbol namespace/kind.
 * @param[out] out_sym Resolved symbol or NULL.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t gnu_opt_scope_lookup(const cdd_cst_scope_t *scope,
                                                const char *name,
                                                enum cdd_cst_symbol_kind_t kind,
                                                cdd_cst_symbol_t **out_sym);

/**
 * @brief Evaluates an optional expression/type token slice, setting `*out_ok`
 * to 1 on successful type resolution or 0 when unresolved.
 *
 * @param[in] gctx Optional GNU standardizer context.
 * @param[in] context_node Context CST node.
 * @param[in] tokens Token slice start.
 * @param[in] num_tokens Number of tokens in slice.
 * @param[in] mode Evaluation mode.
 * @param[out] out_buf Destination C type buffer.
 * @param[in] out_cap Buffer capacity.
 * @param[out] out_is_type_expr Optional type-expression flag.
 * @param[out] out_ok Receives 1 on success, 0 when unresolved.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t gnu_opt_eval_type_scoped(
    struct gnu_standardizer_ctx_t *gctx, cdd_cst_node_t *context_node,
    const cdd_token_t *tokens, size_t num_tokens, int mode, char *out_buf,
    size_t out_cap, int *out_is_type_expr, int *out_ok);

/**
 * @brief Pools `snippet`, parses its lexical tokens via `cdd_cst_bld_snippet`,
 * and splices the resulting children into `*target_parent` at `insert_idx`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] target_parent Address of parent CST node pointer.
 * @param[in] insert_idx Child index at which to splice.
 * @param[in] delete_cnt Number of existing children to replace.
 * @param[in] snippet Null-terminated C source snippet.
 * @return CDD_C_SUCCESS on success, or error code on OOM/fault injection.
 */
C_CDD_EXPORT cdd_c_error_t gnu_splice_snippet_at(cdd_cst_tree_t *tree,
                                                 cdd_cst_node_t **target_parent,
                                                 size_t insert_idx,
                                                 size_t delete_cnt,
                                                 const char *snippet);

/**
 * @brief Concatenates a contiguous array of CST tokens into `out_buf` without
 * subtracting `.start` pointers across tokens and without splitting multi-char
 * C operators (`||`, `&&`, `<<`, `>>`, `<=`, `>=`, `++`, `--`, `+=`, `##`).
 *
 * @param[in] toks Token slice start pointer.
 * @param[in] count Number of tokens in `toks`.
 * @param[out] out_buf Destination character buffer.
 * @param[in] cap Capacity of `out_buf` in bytes.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t gnu_tokens_to_str(const cdd_token_t *toks,
                                             size_t count, char *out_buf,
                                             size_t cap);

/**
 * @brief Checks whether `tok` is a C type specifier, qualifier, or
 * storage-class keyword.
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_type_kw Receives 1 if `tok` is a C type/storage/qualifier
 * keyword, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t gnu_is_type_kw_tok(const cdd_token_t *tok,
                                              int *out_is_type_kw);

/**
 * @brief Standardizes GNU function attributes and nested functions in a CST
 * tree with semantic/CFG context.
 * @param[in,out] tree Target CST tree.
 * @param[in,out] gctx GNU standardizer context.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t gnu_standardize_fn_ctx(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *gctx);

/**
 * @brief Standardizes GNU function attributes and nested functions in a CST
 * tree.
 * @param[in,out] tree Target CST tree.
 * @return CDD_C_SUCCESS on success or error code.
 */
extern C_CDD_EXPORT cdd_c_error_t gnu_standardize_fn(cdd_cst_tree_t *tree);

/**
 * @brief Standardizes GNU type extensions (__int128, typeof, __auto_type) in a
 * CST tree with semantic context.
 * @param[in,out] tree Target CST tree.
 * @param[in,out] gctx GNU standardizer context.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t gnu_standardize_types_ctx(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *gctx);

/**
 * @brief Standardizes GNU type extensions (__int128, typeof, __auto_type) in a
 * CST tree.
 * @param[in,out] tree Target CST tree.
 * @return CDD_C_SUCCESS on success or error code.
 */
extern C_CDD_EXPORT cdd_c_error_t gnu_standardize_types(cdd_cst_tree_t *tree);

/**
 * @brief Standardizes GNU expression extensions in a CST tree with semantic
 * context.
 * @param[in,out] tree Target CST tree.
 * @param[in,out] gctx GNU standardizer context.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t gnu_standardize_expr_ctx(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *gctx);

/**
 * @brief Standardizes GNU expression extensions (statement expressions, ?:
 * elision) in a CST tree.
 * @param[in,out] tree Target CST tree.
 * @return CDD_C_SUCCESS on success or error code.
 */
extern C_CDD_EXPORT cdd_c_error_t gnu_standardize_expr(cdd_cst_tree_t *tree);

/**
 * @brief Standardizes cleanup attributes, statement expressions, and VLAs with
 * semantic context.
 * @param[in,out] tree Target CST tree.
 * @param[in,out] gctx GNU standardizer context.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t gnu_standardize_unroll_ctx(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *gctx);

/**
 * @brief Unrolls loops annotated with \#pragma GCC unroll in a CST tree.
 * @param[in,out] tree Target CST tree.
 * @param[in] config Transformer configuration.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t gnu_standardize_unroll(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config);

/**
 * @brief Expands GNU case and array-initializer ranges (`case A ... B:`,
 * `[A ... B] = V`) including char literals, hex/octal/binary constants, and
 * scoped enum constants.
 * @param[in,out] tree Target CST tree.
 * @param[in,out] gctx Optional GNU standardizer context.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t gnu_standardize_ranges_ctx(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *gctx);

/**
 * @brief Expands GNU case range statements (case A ... B:) in a CST tree.
 * @param[in,out] tree Target CST tree.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t gnu_standardize_ranges(cdd_cst_tree_t *tree);

/**
 * @brief Lowers GNU `__builtin_*` intrinsics in a CST tree with semantic
 * context and injects portable C89/MSVC inline helper definitions on demand.
 * @param[in,out] tree Target CST tree.
 * @param[in,out] gctx Optional GNU standardizer context.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t gnu_standardize_builtins_ctx(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *gctx);

/**
 * @brief Lowers GNU `__builtin_*` intrinsics without external context.
 * @param[in,out] tree Target CST tree.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t gnu_standardize_builtins(cdd_cst_tree_t *tree);

/**
 * @brief Advances `*io_p` across horizontal spaces, tabs, and backslash-newline
 * line continuations inside a preprocessor `#define` string.
 *
 * @param[in] s Raw `#define` string bytes.
 * @param[in] len Byte length of `s`.
 * @param[in,out] io_p Cursor position to advance.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t gnu_skip_def_ws(const char *s, size_t len,
                                           size_t *io_p);

/** @brief Exact per-variant bitmask flags for portable builtin/intrinsic shims.
 */
#define GNU_SHIM_CLZ (((uint64_t)1u) << 0)
/** @brief Bitmask flag for `__cdd_builtin_clzl`. */
#define GNU_SHIM_CLZL (((uint64_t)1u) << 1)
/** @brief Bitmask flag for `__cdd_builtin_clzll`. */
#define GNU_SHIM_CLZLL (((uint64_t)1u) << 2)
/** @brief Bitmask flag for `__cdd_builtin_ctz`. */
#define GNU_SHIM_CTZ (((uint64_t)1u) << 3)
/** @brief Bitmask flag for `__cdd_builtin_ctzl`. */
#define GNU_SHIM_CTZL (((uint64_t)1u) << 4)
/** @brief Bitmask flag for `__cdd_builtin_ctzll`. */
#define GNU_SHIM_CTZLL (((uint64_t)1u) << 5)
/** @brief Bitmask flag for `__cdd_builtin_ffs`. */
#define GNU_SHIM_FFS (((uint64_t)1u) << 6)
/** @brief Bitmask flag for `__cdd_builtin_ffsl`. */
#define GNU_SHIM_FFSL (((uint64_t)1u) << 7)
/** @brief Bitmask flag for `__cdd_builtin_ffsll`. */
#define GNU_SHIM_FFSLL (((uint64_t)1u) << 8)
/** @brief Bitmask flag for `__cdd_builtin_popcount`. */
#define GNU_SHIM_POPCOUNT (((uint64_t)1u) << 9)
/** @brief Bitmask flag for `__cdd_builtin_popcountl`. */
#define GNU_SHIM_POPCOUNTL (((uint64_t)1u) << 10)
/** @brief Bitmask flag for `__cdd_builtin_popcountll`. */
#define GNU_SHIM_POPCOUNTLL (((uint64_t)1u) << 11)
/** @brief Bitmask flag for `__cdd_builtin_parity`. */
#define GNU_SHIM_PARITY (((uint64_t)1u) << 12)
/** @brief Bitmask flag for `__cdd_builtin_parityl`. */
#define GNU_SHIM_PARITYL (((uint64_t)1u) << 13)
/** @brief Bitmask flag for `__cdd_builtin_parityll`. */
#define GNU_SHIM_PARITYLL (((uint64_t)1u) << 14)
/** @brief Bitmask flag for `__cdd_builtin_bswap16`. */
#define GNU_SHIM_BSWAP16 (((uint64_t)1u) << 15)
/** @brief Bitmask flag for `__cdd_builtin_bswap32`. */
#define GNU_SHIM_BSWAP32 (((uint64_t)1u) << 16)
/** @brief Bitmask flag for `__cdd_builtin_bswap64`. */
#define GNU_SHIM_BSWAP64 (((uint64_t)1u) << 17)
/** @brief Bitmask flag for `__cdd_builtin_sadd_overflow`. */
#define GNU_SHIM_SADD_OVF (((uint64_t)1u) << 18)
/** @brief Bitmask flag for `__cdd_builtin_saddl_overflow`. */
#define GNU_SHIM_SADDL_OVF (((uint64_t)1u) << 19)
/** @brief Bitmask flag for `__cdd_builtin_saddll_overflow`. */
#define GNU_SHIM_SADDLL_OVF (((uint64_t)1u) << 20)
/** @brief Bitmask flag for `__cdd_builtin_uadd_overflow`. */
#define GNU_SHIM_UADD_OVF (((uint64_t)1u) << 21)
/** @brief Bitmask flag for `__cdd_builtin_uaddl_overflow`. */
#define GNU_SHIM_UADDL_OVF (((uint64_t)1u) << 22)
/** @brief Bitmask flag for `__cdd_builtin_uaddll_overflow`. */
#define GNU_SHIM_UADDLL_OVF (((uint64_t)1u) << 23)
/** @brief Bitmask flag for `__cdd_builtin_ssub_overflow`. */
#define GNU_SHIM_SSUB_OVF (((uint64_t)1u) << 24)
/** @brief Bitmask flag for `__cdd_builtin_ssubl_overflow`. */
#define GNU_SHIM_SSUBL_OVF (((uint64_t)1u) << 25)
/** @brief Bitmask flag for `__cdd_builtin_ssubll_overflow`. */
#define GNU_SHIM_SSUBLL_OVF (((uint64_t)1u) << 26)
/** @brief Bitmask flag for `__cdd_builtin_usub_overflow`. */
#define GNU_SHIM_USUB_OVF (((uint64_t)1u) << 27)
/** @brief Bitmask flag for `__cdd_builtin_usubl_overflow`. */
#define GNU_SHIM_USUBL_OVF (((uint64_t)1u) << 28)
/** @brief Bitmask flag for `__cdd_builtin_usubll_overflow`. */
#define GNU_SHIM_USUBLL_OVF (((uint64_t)1u) << 29)
/** @brief Bitmask flag for `__cdd_builtin_smul_overflow`. */
#define GNU_SHIM_SMUL_OVF (((uint64_t)1u) << 30)
/** @brief Bitmask flag for `__cdd_builtin_smull_overflow`. */
#define GNU_SHIM_SMULL_OVF (((uint64_t)1u) << 31)
/** @brief Bitmask flag for `__cdd_builtin_smulll_overflow`. */
#define GNU_SHIM_SMULLL_OVF (((uint64_t)1u) << 32)
/** @brief Bitmask flag for `__cdd_builtin_umul_overflow`. */
#define GNU_SHIM_UMUL_OVF (((uint64_t)1u) << 33)
/** @brief Bitmask flag for `__cdd_builtin_umull_overflow`. */
#define GNU_SHIM_UMULL_OVF (((uint64_t)1u) << 34)
/** @brief Bitmask flag for `__cdd_builtin_umulll_overflow`. */
#define GNU_SHIM_UMULLL_OVF (((uint64_t)1u) << 35)
/** @brief Bitmask flag for `_ReadWriteBarrier` shim. */
#define GNU_SHIM_ASM_BARRIER (((uint64_t)1u) << 36)
/** @brief Bitmask flag for `_mm_pause` shim. */
#define GNU_SHIM_ASM_PAUSE (((uint64_t)1u) << 37)
/** @brief Bitmask flag for `__rdtsc` shim. */
#define GNU_SHIM_ASM_RDTSC (((uint64_t)1u) << 38)
/** @brief Bitmask flag for `__cpuid` shim. */
#define GNU_SHIM_ASM_CPUID (((uint64_t)1u) << 39)
/** @brief Bitmask flag for `__debugbreak` shim. */
#define GNU_SHIM_TRAP_MSVC (((uint64_t)1u) << 40)
/** @brief Group bitmask of all bit-manipulation `l`-width shims. */
#define GNU_SHIM_BITOPS_L_MASK                                                 \
  (GNU_SHIM_CLZL | GNU_SHIM_CTZL | GNU_SHIM_FFSL | GNU_SHIM_POPCOUNTL |        \
   GNU_SHIM_PARITYL)

/**
 * @brief Parses balanced call arguments starting at `lparen_idx`.
 *
 * @param[in] toks Base token array.
 * @param[in] n Total token count.
 * @param[in] lparen_idx Index of opening `(`.
 * @param[out] out_rparen Receives index of matching `)`.
 * @param[out] out_commas Array of up to 8 top-level comma token indices.
 * @param[out] out_num_commas Number of commas recorded.
 * @param[out] out_found Receives 1 if matching `)` was found.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t gnu_parse_call_args(const cdd_token_t *toks, size_t n,
                                  size_t lparen_idx, size_t *out_rparen,
                                  size_t out_commas[8], size_t *out_num_commas,
                                  int *out_found);

/**
 * @brief Extracts the token text covered by `toks[s..e_excl)`.
 *
 * @param[in] toks Token array.
 * @param[in] s Start token index (inclusive).
 * @param[in] e_excl End token index (exclusive).
 * @param[out] buf Output buffer.
 * @param[in] cap Output buffer capacity.
 * @return CDD_C_SUCCESS.
 */
cdd_c_error_t gnu_slice_text(const cdd_token_t *toks, size_t s, size_t e_excl,
                             char *buf, size_t cap);

/**
 * @brief Replaces token span `toks[start_idx..end_idx]` inclusive with a single
 * pooled replacement string on `toks[start_idx]` and wipes the rest.
 *
 * @param[in,out] tree CST tree.
 * @param[in] start_idx First token index.
 * @param[in] end_idx Last token index (inclusive).
 * @param[in] repl Null-terminated replacement string.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t gnu_replace_token_range(cdd_cst_tree_t *tree, size_t start_idx,
                                      size_t end_idx, const char *repl);

/**
 * @brief Lowers GCC inline assembly (`__asm__`, `__asm`, `asm`) idioms in a CST
 * tree (`memory` barrier, `pause`, `cpuid`, `rdtsc`, `bswap`) and guards
 * unrecognized blocks for MSVC/ISO C89.
 * @param[in,out] tree Target CST tree.
 * @param[in,out] gctx Optional GNU standardizer context.
 * @return CDD_C_SUCCESS on success or error code.
 */
C_CDD_EXPORT cdd_c_error_t gnu_standardize_asm_ctx(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *gctx);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_TRANSFORMERS_GNU_STANDARDIZER_INTERNAL_H */
