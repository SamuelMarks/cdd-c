/**
 * @file c_lowering_internal.h
 * @brief Internal declarations for C99/C11/C23 to MSVC/C89 CST lowering passes.
 */
#ifndef CDD_TRANSFORMERS_C_LOWERING_INTERNAL_H
#define CDD_TRANSFORMERS_C_LOWERING_INTERNAL_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include "cdd_cst_transform.h"
#include "classes/parse/cdd_cst_builder.h"
#include "classes/parse/cdd_cst_factory.h"
#include "classes/parse/cdd_cst_mutate.h"
#include "classes/parse/cdd_cst_parser.h"
#include "classes/parse/cdd_cst_query.h"
#include "classes/parse/cdd_cst_scope.h"
#include "classes/parse/cdd_cst_semantic.h"
#include "classes/parse/cdd_cst_type_eval.h"
#include "transformers/gnu_standardizer/gnu_standardizer_internal.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/**
 * @brief Checks whether token kind `k` is a C++ / C23 keyword that is a valid
 * identifier in C89/C99/C11 (`new`, `template`, `class`, `delete`, etc.).
 *
 * @param[in] k Token kind to inspect.
 * @return 1 if `k` is an identifier-compatible C++/C23 keyword, 0 otherwise.
 */
#define C_LOW_IS_CPP_IDENT_KW(k)                                               \
  ((((k) >= CDD_TOKEN_KEYWORD_CLASS) & ((k) <= CDD_TOKEN_KEYWORD_NOEXCEPT)) |  \
   ((k) == CDD_TOKEN_KEYWORD_CONSTEXPR))

/**
 * @brief Checks whether `c` is a valid C identifier start character (`A-Z`,
 * `a-z`, or `_`).
 *
 * @param[in] c Character to test.
 * @return 1 if identifier start character, 0 otherwise.
 */
#define C_LOW_IS_ID_START(c)                                                   \
  (((((unsigned char)(c) >= 'a') & ((unsigned char)(c) <= 'z')) |              \
    (((unsigned char)(c) >= 'A') & ((unsigned char)(c) <= 'Z')) |              \
    ((unsigned char)(c) == '_')))

/**
 * @brief Checks whether `c` is a valid C identifier continuation character
 * (`A-Z`, `a-z`, `0-9`, or `_`).
 *
 * @param[in] c Character to test.
 * @return 1 if identifier character, 0 otherwise.
 */
#define C_LOW_IS_ID_CHAR(c)                                                    \
  (C_LOW_IS_ID_START(c) |                                                      \
   (((unsigned char)(c) >= '0') & ((unsigned char)(c) <= '9')))

/**
 * @brief Computes `+1` for opening `(`, `{`, `[`, `-1` for closing `)`, `}`,
 * `]`, and `0` for all other token kinds.
 *
 * @param[in] k Token kind to classify.
 * @return Nesting depth delta (`+1`, `-1`, or `0`).
 */
#define C_LOW_TOK_NEST_DELTA(k)                                                \
  ((((k) == CDD_TOKEN_LPAREN) | ((k) == CDD_TOKEN_LBRACE) |                    \
    ((k) == CDD_TOKEN_LBRACKET)) -                                             \
   (((k) == CDD_TOKEN_RPAREN) | ((k) == CDD_TOKEN_RBRACE) |                    \
    ((k) == CDD_TOKEN_RBRACKET)))

/**
 * @brief Checks whether token `tok` represents a C identifier (excluding
 * wiped tokens and synthetic bracket/expression replacement spans).
 *
 * @param[in] tok Pointer to token to inspect.
 * @param[out] out_is_id Receives 1 if `tok` is a valid C identifier token, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_is_ident_tok(const cdd_token_t *tok,
                                              int *out_is_id);

/**
 * @brief Checks whether token `tok` is a preprocessor directive token.
 *
 * @param[in] tok Pointer to token to inspect.
 * @param[out] out_is_pp Receives 1 if `tok` is a `#...` directive token, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_is_pp_tok(const cdd_token_t *tok,
                                           int *out_is_pp);

/**
 * @brief Checks whether token `tok` is a C CVR qualifier (`const`, `volatile`,
 * `restrict`, `__restrict`, `__restrict__`).
 *
 * @param[in] tok Pointer to token to inspect.
 * @param[out] out_is_cvr Receives 1 if `tok` is a CVR qualifier token, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_is_cvr_qual_tok(const cdd_token_t *tok,
                                                 int *out_is_cvr);

/**
 * @brief Steps `idx` backward across any wiped (`length == 0`) tokens so that
 * if `*out_idx > 0`, `toks[*out_idx - 1]` is non-empty.
 *
 * @param[in] toks Base token array.
 * @param[in] idx Starting cursor index.
 * @param[out] out_idx Receives adjusted cursor index (`0` if all preceding
 * tokens are empty).
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_prev_nz(const cdd_token_t *toks, size_t idx,
                                         size_t *out_idx);

/**
 * @brief Advances `idx` forward across any wiped (`length == 0`) tokens up to
 * `limit`.
 *
 * @param[in] toks Base token array.
 * @param[in] idx Starting cursor index.
 * @param[in] limit Exclusive upper bound.
 * @param[out] out_idx Receives first index `>= idx` with `length > 0`, or
 * `limit`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_next_nz(const cdd_token_t *toks, size_t idx,
                                         size_t limit, size_t *out_idx);

/**
 * @brief Scans forward from `start` up to `limit` to find the end of a
 * comma-separated initializer/argument item at nesting depth 0.
 *
 * @param[in] toks Base token array.
 * @param[in] start Inclusive start token index of the item.
 * @param[in] limit Exclusive upper bound token index.
 * @param[in] stop_at_pp Non-zero to also stop at top-level `#...` directives.
 * @param[out] out_end Receives exclusive end token index of the item.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_scan_init_item_end(const cdd_token_t *toks,
                                                    size_t start, size_t limit,
                                                    int stop_at_pp,
                                                    size_t *out_end);

/**
 * @brief Checks whether token `tok`'s text exactly equals NUL-terminated `str`.
 *
 * @param[in] tok Token to compare.
 * @param[in] str Expected NUL-terminated string.
 * @param[out] out_eq Receives 1 if `tok` matches `str` in length and content, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_tok_eq(const cdd_token_t *tok, const char *str,
                                        int *out_eq);

/**
 * @brief Checks whether token `tok`'s text begins with NUL-terminated `prefix`.
 *
 * @param[in] tok Token to inspect.
 * @param[in] prefix Expected prefix string.
 * @param[out] out_sw Receives 1 if `tok` starts with `prefix`, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_tok_starts_with(const cdd_token_t *tok,
                                                 const char *prefix,
                                                 int *out_sw);

/**
 * @brief Advances `p` past horizontal whitespace (`' '` and `'\t'`) in
 * `s[0..len)`.
 *
 * @param[in] s Character buffer.
 * @param[in] p Starting offset.
 * @param[in] len Buffer length.
 * @param[out] out_p Receives first offset `>= p` that is either `len` or not
 * `' '`/`'\t'`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_skip_hspace(const char *s, size_t p,
                                             size_t len, size_t *out_p);

/**
 * @brief Checks whether `word` occurs at `s + pos` within `s[0..len)` bounded
 * by non-identifier characters on both sides.
 *
 * @param[in] s Character buffer.
 * @param[in] len Buffer length.
 * @param[in] pos Candidate start offset.
 * @param[in] word NUL-terminated identifier/keyword to match.
 * @param[out] out_has Receives 1 if `word` matches at `pos` on word boundaries,
 * 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_has_word_at(const char *s, size_t len,
                                             size_t pos, const char *word,
                                             int *out_has);

/**
 * @brief Advances past a single- or double-quoted literal starting at `s[p]`
 * within `s[0..len)`, respecting backslash escapes.
 *
 * @param[in] s Character buffer (`s[p]` must be `'"'` or `'\''`).
 * @param[in] p Index of opening quote character.
 * @param[in] len Buffer length.
 * @param[out] out_p Receives offset immediately after closing quote, or `len`
 * if unterminated.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_scan_quoted(const char *s, size_t p,
                                             size_t len, size_t *out_p);

/**
 * @brief Advances `idx` forward across any wiped (`length == 0`) or
 * preprocessor (`#...`) tokens up to `limit`.
 *
 * @param[in] toks Base token array.
 * @param[in] idx Starting token index.
 * @param[in] limit Exclusive upper bound.
 * @param[out] out_idx Receives first non-empty non-preprocessor token index
 * `>= idx`, or `limit`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_next_code_tok(const cdd_token_t *toks,
                                               size_t idx, size_t limit,
                                               size_t *out_idx);

/**
 * @brief Given `toks[open_idx]` is `(` or `[`, finds the matching closing `)`
 * or `]` up to `limit`.
 *
 * @param[in] toks Base token array.
 * @param[in] open_idx Index of opening `(` or `[` token.
 * @param[in] limit Exclusive upper bound.
 * @param[out] out_close Receives index of matching closing delimiter, or
 * `limit` if unclosed.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_find_matching_delim(const cdd_token_t *toks,
                                                     size_t open_idx,
                                                     size_t limit,
                                                     size_t *out_close);

/**
 * @brief Checks if `toks[lb_idx]` opens a `struct`, `union`, or (when
 * `allow_enum != 0`) `enum` aggregate definition body.
 *
 * @param[in] toks Base token array.
 * @param[in] lb_idx Index of `{` token.
 * @param[in] allow_enum Non-zero to also treat `enum [Tag] {` as aggregate.
 * @param[out] out_is_enum Optional flag set to 1 if `enum` body.
 * @param[out] out_is_agg Receives 1 if aggregate/enum definition `{`, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_lbrace_is_agg(const cdd_token_t *toks,
                                               size_t lb_idx, int allow_enum,
                                               int *out_is_enum,
                                               int *out_is_agg);

/**
 * @brief Dynamic heap-backed string buffer for large CST snippet construction.
 */
struct c_low_strbuf_t {
  char *data;        /**< Heap-allocated NUL-terminated character buffer */
  size_t len;        /**< Current string length in bytes (excluding NUL) */
  size_t cap;        /**< Allocated capacity in bytes */
  cdd_c_error_t err; /**< Sticky allocation error from prior append calls */
};

/**
 * @brief Shared per-TU state for C99/C11/C23 -> MSVC/C89 CST lowering passes.
 */
struct c_lowering_ctx_t {
  cdd_cst_tree_t *tree;                 /**< Target CST tree */
  cdd_cst_scope_env_t *sem_env;         /**< Semantic scope & symbol table */
  const cdd_transform_config_t *config; /**< Active transformation config */
  int is_msvc;          /**< 1 on MSVC legacy or modern profiles */
  int is_legacy_c89;    /**< 1 on MSVC legacy, Watcom, ISO C89, or target_c89 */
  int is_iso_c89;       /**< 1 on strict non-MSVC ISO C89 / Watcom */
  int cl_idx;           /**< Counter for hoisted compound-literal temporaries */
  int sa_idx;           /**< Counter for lowered `_Static_assert` typedefs */
  int for_idx;          /**< Counter for collision-renamed `for`-init vars */
  int vla_idx;          /**< Counter for hybrid VLA helper variables */
  int at_tmp_idx;       /**< Counter for hoisted atomic expression temps */
  int anon_fld_idx;     /**< Counter for strict C89 `__anon_N` fields */
  int used_complex;     /**< Bitmask: 1 float complex, 2 double/ldouble */
  int used_ckd;         /**< 1 if C23 `<stdckdint.h>` `ckd_*` helpers used */
  int used_atomic;      /**< 1 if C11 `_Atomic` declarations/ops are lowered */
  int used_atomic_hdr;  /**< 1 if `#include <stdatomic.h>` was lowered */
  int used_atomic_cas;  /**< 1 if `atomic_compare_exchange_*` shim is used */
  int used_alloca_shim; /**< 1 if `<alloca.h>` + `<stdlib.h>` shim is needed */
  int used_fdiv_zero;   /**< 1 if float literal `/ 0.0` shim is emitted */
  char atomic_vars[64][96];  /**< Legacy `_Atomic` variable name cache */
  size_t num_atomic_vars;    /**< Number of entries in `atomic_vars` */
  char complex_vars[64][96]; /**< Lowered `_Complex` variable identifiers */
  int complex_is_float[64];  /**< 1 if corresponding complex var is float */
  size_t num_complex_vars;   /**< Number of entries in `complex_vars` */
};

/**
 * @brief Appends `slen` bytes from `str` onto dynamic string buffer `sb`.
 *
 * @param[in,out] sb Target dynamic string buffer.
 * @param[in] str Source character bytes.
 * @param[in] slen Number of bytes to append.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
C_CDD_EXPORT cdd_c_error_t c_low_sb_append_len(struct c_low_strbuf_t *sb,
                                               const char *str, size_t slen);

/**
 * @brief Appends a NUL-terminated string `str` onto dynamic string buffer `sb`.
 *
 * @param[in,out] sb Target dynamic string buffer.
 * @param[in] str Null-terminated string to append.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
C_CDD_EXPORT cdd_c_error_t c_low_sb_append(struct c_low_strbuf_t *sb,
                                           const char *str);

/**
 * @brief Appends `count` NUL-terminated strings onto dynamic string buffer
 * `sb`.
 *
 * @param[in,out] sb Target dynamic string buffer.
 * @param[in] count Number of string arguments following `count`.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
C_CDD_EXPORT cdd_c_error_t c_low_sb_append_n(struct c_low_strbuf_t *sb,
                                             size_t count, ...);

/**
 * @brief Appends decimal representation of `val` onto dynamic buffer `sb`.
 *
 * @param[in,out] sb Target dynamic string buffer.
 * @param[in] val Integer value to format and append.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
C_CDD_EXPORT cdd_c_error_t c_low_sb_append_int(struct c_low_strbuf_t *sb,
                                               int val);

/**
 * @brief Releases heap memory owned by dynamic string buffer `sb`.
 *
 * @param[in,out] sb Dynamic string buffer to free.
 * @return CDD_C_SUCCESS.
 */
C_CDD_EXPORT cdd_c_error_t c_low_sb_free(struct c_low_strbuf_t *sb);

/**
 * @brief Prepends a raw C snippet node at index 0 of `tree->root`.
 *
 * @param[in,out] tree CST tree.
 * @param[in] snippet Null-terminated C snippet string.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT cdd_c_error_t c_low_prepend_root(cdd_cst_tree_t *tree,
                                              const char *snippet);

/**
 * @brief Looks up an optional symbol in `scope` outward, setting `*out_sym` to
 * NULL when not found while percolating fault-injection errors.
 *
 * @param[in] scope Starting lexical scope (may be NULL).
 * @param[in] name Symbol identifier name.
 * @param[in] kind Symbol namespace/kind to match.
 * @param[out] out_sym Resolved symbol pointer or NULL.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_opt_scope_lookup(
    const cdd_cst_scope_t *scope, const char *name,
    enum cdd_cst_symbol_kind_t kind, cdd_cst_symbol_t **out_sym);

/**
 * @brief Extracts space-separated token text from `toks[s..e_excl)` into fixed
 * buffer `buf`.
 *
 * @param[in] toks Token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[out] buf Destination buffer.
 * @param[in] cap Buffer capacity.
 * @return CDD_C_SUCCESS.
 */
C_CDD_EXPORT cdd_c_error_t c_low_slice_text(const cdd_token_t *toks, size_t s,
                                            size_t e_excl, char *buf,
                                            size_t cap);

/**
 * @brief Extracts exact heap-allocated token text from `toks[s..e_excl)`
 * without fixed-size truncation and without splitting multi-char operators.
 *
 * @param[in] toks Token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[out] out_str Receives heap-allocated NUL-terminated string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
C_CDD_EXPORT cdd_c_error_t c_low_slice_text_dup(const cdd_token_t *toks,
                                                size_t s, size_t e_excl,
                                                char **out_str);

/**
 * @brief Finds the index of the `}` matching `toks[lb_idx]`, accounting for
 * `#if` / `#else` / `#endif` split-header blocks.
 *
 * @param[in] toks Token array.
 * @param[in] lb_idx Index of opening `{` token.
 * @param[in] limit Upper bound index (exclusive).
 * @param[out] out_idx Receives index of matching `}`, or `limit` if unclosed.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_find_matching_rbrace(const cdd_token_t *toks,
                                                      size_t lb_idx,
                                                      size_t limit,
                                                      size_t *out_idx);

/**
 * @brief Computes the exclusive end token index of the complete C statement
 * starting at `stmt_s` (including `if (...) ... else ...`, loops, and blocks).
 *
 * @param[in] toks Token array.
 * @param[in] stmt_s Start token index of the statement.
 * @param[in] limit Upper bound index (exclusive).
 * @param[out] out_end Receives exclusive end token index of the statement.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
C_CDD_EXPORT cdd_c_error_t c_low_find_stmt_end(const cdd_token_t *toks,
                                               size_t stmt_s, size_t limit,
                                               size_t *out_end);

/**
 * @brief Replaces token span `toks[s..e_incl]` with `repl` on `toks[s]` and
 * wipes `toks[s+1..e_incl]`.
 *
 * @param[in,out] tree CST tree.
 * @param[in] s First token index.
 * @param[in] e_incl Last token index (inclusive).
 * @param[in] repl Null-terminated replacement string.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT cdd_c_error_t c_low_replace_span(cdd_cst_tree_t *tree, size_t s,
                                              size_t e_incl, const char *repl);

/**
 * @brief Prepends `prefix` onto `tok` in `tree`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] prefix Null-terminated prefix string.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT cdd_c_error_t c_low_prepend_tok(cdd_cst_tree_t *tree,
                                             cdd_token_t *tok,
                                             const char *prefix);

/**
 * @brief Appends `suffix` onto `tok` in `tree`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] suffix Null-terminated suffix string.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT cdd_c_error_t c_low_append_tok(cdd_cst_tree_t *tree,
                                            cdd_token_t *tok,
                                            const char *suffix);

/**
 * @brief Inserts `ins` immediately after the opening `{` character of `tok`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Opening `{` token (`tok->length >= 1`).
 * @param[in] ins Null-terminated declaration text to insert after `{`.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT cdd_c_error_t c_low_insert_after_lbrace(cdd_cst_tree_t *tree,
                                                     cdd_token_t *tok,
                                                     const char *ins);

/**
 * @brief Executes Phase 3.1 C99/C11/C23 lowering passes required on both Legacy
 * and Modern MSVC (hygiene, `__has_include`, C23 keywords/attributes/digits/
 * stdckdint, array param qualifiers, VLAs with hybrid/malloc/alloca +
 * sizeof(vla), `_Complex`, and `_Atomic`).
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT cdd_c_error_t c_lower_modern_passes(struct c_lowering_ctx_t *ctx);

/**
 * @brief Executes Phase 3.2 Legacy MSVC / C89 lowering passes (anonymous
 * aggregates in strict C89, compound literals, designated initializers, mixed
 * declarations & `for`-init hoisting, legacy keywords, `ULL`->`UI64`, `//`->
 * block comments, and `%zu`/`%lld` printf/scanf format specifiers).
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT cdd_c_error_t c_lower_legacy_passes(struct c_lowering_ctx_t *ctx);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_TRANSFORMERS_C_LOWERING_INTERNAL_H */
