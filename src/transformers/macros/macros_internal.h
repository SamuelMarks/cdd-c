/**
 * @file macros_internal.h
 * @brief Internal shared declarations for the selective macro AST expansion and
 * preprocessor portability pass (`CDD_PASS_MACROS`).
 */
#ifndef CDD_TRANSFORMERS_MACROS_INTERNAL_H
#define CDD_TRANSFORMERS_MACROS_INTERNAL_H

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include "c_cdd_export.h"
#include "c_str_span.h"
#include "cdd_cst_transform.h"
#include "classes/parse/cdd_cst_builder.h"
#include "classes/parse/cdd_cst_factory.h"
#include "classes/parse/cdd_cst_mutate.h"
#include "classes/parse/cdd_cst_parser.h"
#include "classes/parse/cdd_cst_query.h"
#include "functions/parse/fs.h"
#include "transformers/gnu_standardizer/gnu_standardizer_internal.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

#if defined(_M_I86)
/** @brief Maximum indexed extension macros per translation unit (16-bit DOS).
 */
#define CDD_MAX_EXT_MACROS 12
/** @brief Maximum parameters in an indexed function-like macro (16-bit DOS). */
#define CDD_MAX_MACRO_PARAMS 8
/** @brief Maximum visited `#include` headers while indexing `#define`s (16-bit
 * DOS). */
#define CDD_MAX_MACRO_HEADERS 8
/** @brief Maximum tracked preprocessor `#define` symbols (16-bit DOS). */
#define CDD_MAX_PP_SYMS 24
/** @brief Maximum serialized byte capacity per macro call argument (16-bit
 * DOS). */
#define CDD_MACRO_ARG_CAP 256
#else
/** @brief Maximum indexed extension macros per translation unit. */
#define CDD_MAX_EXT_MACROS 2048
/** @brief Maximum parameters in an indexed function-like macro. */
#define CDD_MAX_MACRO_PARAMS 16
/** @brief Maximum visited `#include` headers while indexing `#define`s. */
#define CDD_MAX_MACRO_HEADERS 256
/** @brief Maximum tracked preprocessor `#define` symbols. */
#define CDD_MAX_PP_SYMS 8192
/** @brief Maximum serialized byte capacity per macro call argument. */
#define CDD_MACRO_ARG_CAP 512
#endif

/** @brief Maximum `#if` / `#ifdef` conditional nesting depth during scan. */
#define CDD_MAX_PP_DEPTH 16

/** @brief Pure-ASCII decimal digit predicate without locale/non-ASCII branches.
 */
#define MACRO_IS_DIGIT(c) ((unsigned)((unsigned char)(c) - (unsigned)'0') < 10u)

/** @brief Pure-ASCII identifier start predicate (`A-Z`, `a-z`, `_`). */
#define MACRO_IS_ALPHA(c)                                                      \
  (((unsigned)(((unsigned char)(c) | 32u) - (unsigned)'a') < 26u) || (c) == '_')

/** @brief Pure-ASCII identifier continuation predicate (`A-Z`, `a-z`, `0-9`,
 * `_`). */
#define MACRO_IS_ALNUM(c) (MACRO_IS_ALPHA(c) || MACRO_IS_DIGIT(c))

/**
 * @brief Tracked `#define` symbol name and integer constant value for `#if`
 * evaluation.
 */
struct cdd_pp_sym_t {
  char name[96];           /**< Macro symbol identifier */
  long val;                /**< Integer value for `#if` expressions */
  int is_defined;          /**< 1 if active `#define`, 0 if inactive arch */
  int is_arch_conditional; /**< 1 if defined under arch/OS/compiler `#if` */
};

/**
 * @brief Single `#if` / `#ifdef` / `#ifndef` conditional stack frame.
 */
struct cdd_pp_frame_t {
  int parent_active; /**< 1 if enclosing branch was active */
  int cur_active;    /**< 1 if current branch is active */
  int matched_any;   /**< 1 if any branch at this level evaluated true */
  int is_arch_cond;  /**< 1 if conditioned on target arch/OS/compiler */
};

/**
 * @brief Preprocessor branch-activity state across `#if` / `#else` / `#endif`.
 */
struct cdd_pp_state_t {
  struct cdd_pp_frame_t stack[CDD_MAX_PP_DEPTH]; /**< Conditional frames */
  size_t depth;                                  /**< Active nesting depth */
  int active;                                    /**< 1 if current line live */
};

/**
 * @brief Indexed `#define` entry for selective non-portable macro expansion.
 */
struct cdd_ext_macro_def_t {
  char name[96];           /**< Macro identifier */
  int is_func;             /**< 1 if function-like `M(...)` */
  int is_variadic;         /**< 1 if variadic `...` */
  int is_cast_prefix;      /**< 1 if body is `(Param)` cast */
  int has_gnu_ext;         /**< 1 if direct/transitive ext */
  int direct_has_gnu_ext;  /**< 1 if body directly contains GNU extension */
  int is_arch_conditional; /**< 1 if arch/OS/compiler-conditional provenance */
  size_t def_tok_idx;      /**< First active TU token index */
  size_t undef_tok_idx;    /**< Exclusive `#undef` token (`0` if active) */
  size_t num_params;       /**< Named parameter count */
  char params[CDD_MAX_MACRO_PARAMS][48]; /**< Parameter names */
  char body[1024];                       /**< Spliced expansion body */
};

/**
 * @brief Table of indexed extension-bearing `#define` macros and visited files.
 */
struct cdd_ext_macro_table_t {
  struct cdd_ext_macro_def_t defs[CDD_MAX_EXT_MACROS]; /**< Macro entries */
  size_t count;                                        /**< Active entries */
  char **visited_slots; /**< Open-addressed canonical-path hash set */
  size_t visited_cap;   /**< Allocated slot capacity (power of two) */
  size_t num_visited;   /**< Visited canonical header count */
  struct cdd_pp_sym_t syms[CDD_MAX_PP_SYMS]; /**< Defined symbols */
  size_t num_syms;                           /**< Symbol count */
};

/**
 * @brief Splices backslash-newline sequences and collapses comments in a raw
 * `#define` directive into `out_buf`.
 *
 * @param[in] raw Raw directive bytes.
 * @param[in] len Byte length of `raw`.
 * @param[out] out_buf Destination null-terminated buffer.
 * @param[in] cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t cdd_macro_splice_directive(const uint8_t *raw,
                                                    size_t len, char *out_buf,
                                                    size_t cap);

/**
 * @brief Finds identifier slice `id[0..len)` in a string table and writes its
 * index (`0..count-1`) or `-1` if absent.
 *
 * @param[in] id Identifier bytes.
 * @param[in] len Byte length of `id`.
 * @param[in] list Table of null-terminated C strings.
 * @param[in] count Number of entries in `list`.
 * @param[out] out_idx Receives matched entry index or `-1`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t cdd_macro_find_in_list(const char *id, size_t len,
                                                const char *const *list,
                                                size_t count, int *out_idx);

/**
 * @brief Checks whether identifier slice `id[0..len)` matches any entry in a
 * null-terminated string table.
 *
 * @param[in] id Identifier bytes.
 * @param[in] len Byte length of `id`.
 * @param[in] list Table of null-terminated C strings.
 * @param[in] count Number of entries in `list`.
 * @param[out] out_found Receives 1 if matched, else 0.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_macro_id_in_list(const char *id, size_t len,
                                              const char *const *list,
                                              size_t count, int *out_found);

/**
 * @brief Advances `*io_p` past horizontal ASCII whitespace (`' '` and `'\t'`).
 *
 * @param[in,out] io_p String cursor.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_macro_skip_ws(const char **io_p);

/**
 * @brief Advances `*io_idx` past a `"..."` or `'...'` literal in `s`.
 *
 * @param[in] s Null-terminated C source/macro body string.
 * @param[in,out] io_idx Cursor pointing at the opening `"` or `'`.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_macro_advance_quoted(const char *s,
                                                  size_t *io_idx);

/**
 * @brief Advances `*io_idx` past a `"..."` or `'...'` literal if `s[*io_idx]`
 * is a quote character.
 *
 * @param[in] s Null-terminated C source/macro body string.
 * @param[in,out] io_idx Cursor into `s`.
 * @param[out] out_skipped Receives 1 if a quoted literal was skipped, else 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t cdd_macro_try_skip_quoted(const char *s,
                                                   size_t *io_idx,
                                                   int *out_skipped);

/**
 * @brief Advances `*io_idx` across non-identifier punctuation/digits or a
 * single quoted literal toward the next identifier start or end-of-string.
 *
 * @param[in] s Null-terminated C source/macro body string.
 * @param[in,out] io_idx Cursor into `s`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t cdd_macro_next_ident_start(const char *s,
                                                    size_t *io_idx);

/**
 * @brief Records or updates a `#define` symbol name, integer value, active
 * definition state, and architecture-conditional provenance in `tbl->syms`.
 *
 * @param[in,out] tbl Macro table owning `syms`.
 * @param[in] name Null-terminated macro identifier.
 * @param[in] body Null-terminated macro body string.
 * @param[in] is_defined Non-zero if directive is in an active `#if` branch.
 * @param[in] in_arch_cond Non-zero if directive is inside an arch `#if` frame.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t
cdd_macro_record_pp_sym(struct cdd_ext_macro_table_t *tbl, const char *name,
                        const char *body, int is_defined, int in_arch_cond);

/**
 * @brief Updates `#if`/`#ifdef`/`#ifndef`/`#elif`/`#else`/`#endif`/`#undef`
 * branch state on a spliced directive line.
 *
 * @param[in] line Null-terminated spliced preprocessor line.
 * @param[in,out] tbl Macro table.
 * @param[in] config Active transformation configuration.
 * @param[in,out] pp Conditional stack state.
 * @param[in] cur_tok_idx Current TU token index (`0` inside included headers).
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_macro_pp_update_directive(
    const char *line, struct cdd_ext_macro_table_t *tbl,
    const cdd_transform_config_t *config, struct cdd_pp_state_t *pp,
    size_t cur_tok_idx);

/**
 * @brief Checks whether `s` begins with `__VA_ARGS__` not followed by an
 * identifier character.
 *
 * @param[in] s Candidate slice immediately after `##` + optional spaces.
 * @param[out] out_ok Receives 1 if `s` starts with standalone `__VA_ARGS__`.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_macro_is_va_args_tail(const char *s, int *out_ok);

/**
 * @brief Parses a single `#define` directive line, optionally rewriting GNU
 * named variadic parameters (`args...` -> `...` / `__VA_ARGS__`) in-place when
 * `tok != NULL`, and indexing active extension-bearing macros into `tbl`.
 *
 * @param[in,out] tree Optional owning CST tree (when scanning TU tokens).
 * @param[in,out] tok Optional CST `#define` token to normalize in-place.
 * @param[in] raw Raw `#define` text.
 * @param[in] raw_len Length of `raw`.
 * @param[in] index_active Non-zero if directive lies in an active `#if` branch.
 * @param[in] in_arch_cond Non-zero if directive lies in an arch `#if` frame.
 * @param[in] def_tok_idx Minimum TU token index at which this `#define` is in
 * scope (`0` for pre-included headers).
 * @param[in,out] tbl Extension macro table to populate.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t cdd_macro_parse_and_index_define(
    cdd_cst_tree_t *tree, cdd_token_t *tok, const uint8_t *raw, size_t raw_len,
    int index_active, int in_arch_cond, size_t def_tok_idx,
    struct cdd_ext_macro_table_t *tbl);

/**
 * @brief Lowers `#include_next <hdr>` or `#include_next "hdr"` into portable
 * MSVC / OpenWatcom `#include` directives.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] tok Preprocessor include token (`CDD_TOKEN_PREPROC_INCLUDE`).
 * @param[in] config Active transformation configuration.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t
cdd_macro_lower_include_next(cdd_cst_tree_t *tree, cdd_token_t *tok,
                             const cdd_transform_config_t *config);

/**
 * @brief Expands all call/object sites of indexed extension macros in
 * `tree->base_tokens`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] tbl Indexed extension macro table.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t cdd_macro_expand_indexed_sites(
    cdd_cst_tree_t *tree, const struct cdd_ext_macro_table_t *tbl);

/**
 * @brief Substitutes parameters (`#param`, `##`, `__VA_ARGS__`, and ordinary
 * identifiers) into `def->body` to form an expanded C snippet.
 *
 * @param[in] def Indexed macro definition.
 * @param[in] args Array of argument strings.
 * @param[in] num_args Number of provided arguments.
 * @param[out] out_buf Destination buffer for expanded C source.
 * @param[in] cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success.
 */
NO_DISCARD cdd_c_error_t cdd_macro_substitute_body(
    const struct cdd_ext_macro_def_t *def,
    char args[CDD_MAX_MACRO_PARAMS + 1][CDD_MACRO_ARG_CAP], size_t num_args,
    char *out_buf, size_t cap);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_TRANSFORMERS_MACROS_INTERNAL_H */
