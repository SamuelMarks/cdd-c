/**
 * @file testable_internal.h
 * @brief Internal shared declarations for the re-entrant testable-build CST
 * pass (`CDD_PASS_TESTABLE`).
 */
#ifndef CDD_TRANSFORMERS_TESTABLE_INTERNAL_H
#define CDD_TRANSFORMERS_TESTABLE_INTERNAL_H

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

/** @brief Specifier flag: `typedef`. */
#define TST_KW_TYPEDEF (1u << 0)
/** @brief Specifier flag: `extern`. */
#define TST_KW_EXTERN (1u << 1)
/** @brief Specifier flag: `static` or `STATIC`. */
#define TST_KW_STATIC (1u << 2)
/** @brief Specifier flag: `const`, `__const`, or `__const__`. */
#define TST_KW_CONST (1u << 3)
/** @brief Specifier flag: `struct` or `union`. */
#define TST_KW_STRUCT_UNION (1u << 4)
/** @brief Specifier flag: `enum`. */
#define TST_KW_ENUM (1u << 5)
/** @brief Specifier flag: `void`. */
#define TST_KW_VOID (1u << 6)
/** @brief Specifier flag: built-in arithmetic type keyword. */
#define TST_KW_ARITH (1u << 7)
/** @brief Specifier flag: qualifier/storage/inline modifier. */
#define TST_KW_MOD (1u << 8)
/** @brief Specifier flag: `__attribute__`, `__attribute`, or `__declspec`. */
#define TST_KW_ATTR (1u << 9)
/** @brief Keyword flag: C control-flow keyword. */
#define TST_KW_CTRL (1u << 10)

/** @brief Branch-minimal predicate: non-zero if token `tk` is empty or `#...`.
 */
#define TST_IS_SKIP_TOK(tk) (((tk)->length == 0u) | ((tk)->start[0] == '#'))

/** @brief Branch-minimal ASCII whitespace predicate. */
#define TST_IS_WS(c)                                                           \
  (((c) == ' ') | ((c) == '\t') | ((c) == '\r') | ((c) == '\n'))

/** @brief Exact token-to-string equality predicate via `cdd_tst_tok_cmp`. */
#define TST_TOK_EQ(tk, s) ((int)(cdd_tst_tok_cmp((tk), (s)) == 0))

/**
 * @brief Keyword classification table entry for `CDD_PASS_TESTABLE`.
 */
struct tst_kw_entry_t {
  const char *name;   /**< Exact C token spelling */
  size_t len;         /**< Byte length of `name` */
  unsigned int flags; /**< Bitmask of `TST_KW_*` flags */
};

/**
 * @brief Active preprocessor conditional frame for `#if` / `#elif` / `#else`.
 */
struct tst_pp_frame_t {
  char *cur_cond;   /**< Current branch boolean `#if` expression or NULL */
  char *prior_arms; /**< Disjunction of preceding `#if`/`#elif` conditions */
  int is_inc_guard; /**< 1 if file-level `#ifndef G` include guard */
  char *guard_sym;  /**< Candidate `#ifndef` identifier awaiting `#define` */
};

/**
 * @brief Dynamic stack of preprocessor conditional frames.
 */
struct tst_pp_stack_t {
  struct tst_pp_frame_t *items; /**< Heap array of conditional frames */
  size_t count;                 /**< Current nesting depth */
  size_t cap;                   /**< Allocated frame capacity */
};

/**
 * @brief Captured lifecycle teardown call expression for a tracked object.
 */
struct tst_live_drain_t {
  char *arg_ident; /**< Tracked variable name (e.g. `"obs"`) */
  char *free_call; /**< Canonical teardown call (e.g. `"obstack_free(...)"`) */
};

/**
 * @brief Single synthesized statement entry for a TU reset function.
 */
struct tst_reset_stmt_t {
  char *pp_guard; /**< Enclosing `#if` condition string or NULL */
  char *stmt;     /**< C89 reset statement ending with `;` */
};

/**
 * @brief Lexicographically compares a character slice `s[0..len)` against
 * NUL-terminated `lit`.
 *
 * @param[in] s Character slice start.
 * @param[in] len Byte length of `s`.
 * @param[in] lit NUL-terminated target string.
 * @return 0 if equal, negative if `s < lit`, positive if `s > lit`.
 */
int cdd_tst_slice_cmp(const char *s, size_t len, const char *lit);

/**
 * @brief Lexicographically compares token `tk` against NUL-terminated `lit`.
 *
 * @param[in] tk Token to inspect.
 * @param[in] lit NUL-terminated target string.
 * @return 0 if equal, negative if `tk < lit`, positive if `tk > lit`.
 */
int cdd_tst_tok_cmp(const cdd_token_t *tk, const char *lit);

/**
 * @brief Lexicographically compares two tokens `a` and `b`.
 *
 * @param[in] a First token.
 * @param[in] b Second token.
 * @return 0 if equal, negative if `a < b`, positive if `a > b`.
 */
int cdd_tst_tok_tok_cmp(const cdd_token_t *a, const cdd_token_t *b);

/**
 * @brief Duplicates `src[0..len)` into a NUL-terminated heap string.
 *
 * @param[in] src Source bytes.
 * @param[in] len Byte length to copy.
 * @param[out] out_str Receives newly allocated heap string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
NO_DISCARD cdd_c_error_t cdd_tst_strndup(const char *src, size_t len,
                                         char **out_str);

/**
 * @brief Classifies token `tk` into `TST_KW_*` flags.
 *
 * @param[in] tk Token to inspect.
 * @param[out] out_flags Receives matching `TST_KW_*` bitmask (0 if none).
 * @return CDD_C_SUCCESS or fault-injection error.
 */
NO_DISCARD cdd_c_error_t cdd_tst_tok_kw_flags(const cdd_token_t *tk,
                                              unsigned int *out_flags);

/**
 * @brief Checks whether token `tk` is a valid C identifier (not a C control
 * keyword or declaration keyword).
 *
 * @param[in] tk Token to inspect.
 * @param[out] out_ok Receives 1 if `tk` is a user identifier, 0 otherwise.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
NO_DISCARD cdd_c_error_t cdd_tst_is_user_ident(const cdd_token_t *tk,
                                               int *out_ok);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `cdd_tst_is_user_ident`. */
#define cdd_tst_is_user_ident(tk, out_ok)                                      \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                cdd_tst_is_user_ident((tk), (out_ok)))
#endif

/**
 * @brief Releases all heap memory owned by preprocessor stack `st`.
 *
 * @param[in,out] st Preprocessor stack to free.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_tst_pp_stack_free(struct tst_pp_stack_t *st);

/**
 * @brief Updates preprocessor conditional stack `st` on directive token `tk`.
 *
 * @param[in,out] st Active preprocessor conditional stack.
 * @param[in] tk Preprocessor token (`tk->start[0] == '#'`).
 * @param[in] saw_code_tok 1 if any non-preprocessor C token preceded `tk`.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_tst_pp_stack_step(struct tst_pp_stack_t *st,
                                               const cdd_token_t *tk,
                                               int saw_code_tok);

/**
 * @brief Combines active non-include-guard `#if` conditions in
 * `st[base..count)` into a single conjunction string (or NULL if
 * unconditional).
 *
 * @param[in] st Active preprocessor stack.
 * @param[in] base Starting stack index (0 for file-wide, >0 for block-local).
 * @param[out] out_guard Receives heap-allocated guard expression or NULL.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_tst_pp_build_guard(const struct tst_pp_stack_t *st,
                                                size_t base, char **out_guard);

/**
 * @brief Scans declaration specifiers starting at `start` up to `limit`,
 * recording `TST_KW_*` flags, untagged `struct`/`union` keyword index, and the
 * index `out_specs_end` where the first declarator begins.
 *
 * @param[in] toks Base token array.
 * @param[in] start Inclusive start index of the declaration.
 * @param[in] limit Exclusive upper bound (typically `;` index).
 * @param[out] out_flags Bitmask of `TST_KW_*` flags seen in specifiers.
 * @param[out] out_has_td_noun 1 if a typedef-name identifier acted as type
 * noun.
 * @param[out] out_untagged_agg_idx Index of `struct`/`union` before `{` when
 * untagged, else `(size_t)-1`.
 * @param[out] out_specs_end Index where the first declarator starts.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
NO_DISCARD cdd_c_error_t cdd_tst_scan_decl_specs(const cdd_token_t *toks,
                                                 size_t start, size_t limit,
                                                 unsigned int *out_flags,
                                                 int *out_has_td_noun,
                                                 size_t *out_untagged_agg_idx,
                                                 size_t *out_specs_end);

/**
 * @brief Analyzes a single declarator slice `toks[d_start..d_end)` (prior to
 * any `=` initializer) to extract the declared identifier, whether it is a
 * function declaration, whether it is an array, pointer count, and whether the
 * declared object itself is `const`-qualified.
 *
 * @param[in] toks Base token array.
 * @param[in] d_start Inclusive start index of declarator.
 * @param[in] d_end Exclusive end index of declarator (before `=` or `,` or
 * `;`).
 * @param[in] specs_has_const Non-zero if `const` appeared in declaration
 * specifiers.
 * @param[out] out_var_idx Receives token index of declared identifier, or
 * `(size_t)-1`.
 * @param[out] out_is_fn Receives 1 if declarator is a function prototype.
 * @param[out] out_is_arr Receives 1 if declared object is an array.
 * @param[out] out_ptr_cnt Receives effective pointer indirection count on
 * object.
 * @param[out] out_top_const Receives 1 if declared object is top-level `const`.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
NO_DISCARD cdd_c_error_t cdd_tst_analyze_declarator(
    const cdd_token_t *toks, size_t d_start, size_t d_end, int specs_has_const,
    size_t *out_var_idx, int *out_is_fn, int *out_is_arr, size_t *out_ptr_cnt,
    int *out_top_const);

/**
 * @brief Checks if `toks[init_s..init_e)` is a brace-enclosed single zero
 * initializer `{ 0 }`, `{ 0, }`, or `{}` (which resets cleanly via `memset`).
 *
 * @param[in] toks Base token array.
 * @param[in] init_s Inclusive start index of initializer.
 * @param[in] init_e Exclusive end index of initializer.
 * @param[out] out_is_zero Receives 1 if zero brace initializer, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_tst_is_zero_brace_init(const cdd_token_t *toks,
                                                    size_t init_s,
                                                    size_t init_e,
                                                    int *out_is_zero);

/**
 * @brief Checks whether any token in `toks[0..ntoks)` already declares or
 * defines identifier `sym_name` at file scope (`brace_depth == 0`).
 *
 * @param[in] toks Base token array.
 * @param[in] ntoks Total token count.
 * @param[in] sym_name Identifier to search for.
 * @param[out] out_has Receives 1 if `sym_name` appears at `brace_depth == 0`.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
NO_DISCARD cdd_c_error_t cdd_tst_has_top_level_ident(const cdd_token_t *toks,
                                                     size_t ntoks,
                                                     const char *sym_name,
                                                     int *out_has);

/**
 * @brief Scans a single top-level declaration or function definition starting
 * at `item_s` (`brace_depth == 0`), distinguishing aggregate `{ ... }` blocks
 * and `= { ... }` initializers from function bodies.
 *
 * @param[in] toks Base token array.
 * @param[in] ntoks Total token count.
 * @param[in] item_s Start token index of top-level item.
 * @param[out] out_is_fn_def Receives 1 if item is a function definition.
 * @param[out] out_fn_name_idx Receives function name token index (if fn def).
 * @param[out] out_param_lp Receives parameter list `(` index (if fn def).
 * @param[out] out_param_rp Receives parameter list `)` index (if fn def).
 * @param[out] out_body_lb Receives function body `{` index (if fn def).
 * @param[out] out_end_incl Receives inclusive end token (`;` or `}`) of item.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
NO_DISCARD cdd_c_error_t cdd_tst_scan_top_item(
    const cdd_token_t *toks, size_t ntoks, size_t item_s, int *out_is_fn_def,
    size_t *out_fn_name_idx, size_t *out_param_lp, size_t *out_param_rp,
    size_t *out_body_lb, size_t *out_end_incl);

/**
 * @brief Hoists single-declarator mutable function-local `static` variables
 * (`static struct re_registers regs;`, `static int counter = 1;`) to file scope
 * directly above their enclosing function definition so the TU reset function
 * can deterministically restore them between in-process runs.
 *
 * @param[in,out] tree Target CST tree.
 * @return CDD_C_SUCCESS or error code on OOM/reparse failure.
 */
NO_DISCARD cdd_c_error_t cdd_testable_hoist_local_statics(cdd_cst_tree_t *tree);

/**
 * @brief Discovers all mutable file-scope (and hoisted function-local `static`)
 * state in `tree` and appends an external C89 reset function at the bottom of
 * the translation unit.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] config Transformation configuration.
 * @param[in] drains Captured `--track-lifecycle` teardown calls.
 * @param[in] num_drains Number of entries in `drains`.
 * @return CDD_C_SUCCESS or error code on OOM/reparse failure.
 */
NO_DISCARD cdd_c_error_t cdd_testable_emit_reset_function(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    const struct tst_live_drain_t *drains, size_t num_drains);

#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `cdd_tst_strndup`. */
#define cdd_tst_strndup(src, len, out_str)                                     \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                cdd_tst_strndup((src), (len), (out_str)))
/** @brief Callsite-tracking wrapper for `cdd_tst_tok_kw_flags`. */
#define cdd_tst_tok_kw_flags(tk, out_flags)                                    \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                cdd_tst_tok_kw_flags((tk), (out_flags)))
/** @brief Callsite-tracking wrapper for `cdd_tst_pp_stack_step`. */
#define cdd_tst_pp_stack_step(st, tk, saw_code_tok)                            \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                cdd_tst_pp_stack_step((st), (tk), (saw_code_tok)))
/** @brief Callsite-tracking wrapper for `cdd_tst_pp_build_guard`. */
#define cdd_tst_pp_build_guard(st, base, out_guard)                            \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                cdd_tst_pp_build_guard((st), (base), (out_guard)))
/** @brief Callsite-tracking wrapper for `cdd_tst_scan_decl_specs`. */
#define cdd_tst_scan_decl_specs(toks, start, limit, fl, td, untag, sp_end)     \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                cdd_tst_scan_decl_specs((toks), (start), (limit), (fl), (td),  \
                                        (untag), (sp_end)))
/** @brief Callsite-tracking wrapper for `cdd_tst_analyze_declarator`. */
#define cdd_tst_analyze_declarator(toks, ds, de, sc, vi, fn, ar, pc, tc)       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                cdd_tst_analyze_declarator((toks), (ds), (de), (sc), (vi),     \
                                           (fn), (ar), (pc), (tc)))
/** @brief Callsite-tracking wrapper for `cdd_tst_has_top_level_ident`. */
#define cdd_tst_has_top_level_ident(toks, ntoks, sym_name, out_has)            \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      cdd_tst_has_top_level_ident((toks), (ntoks), (sym_name), (out_has)))
/** @brief Callsite-tracking wrapper for `cdd_tst_scan_top_item`. */
#define cdd_tst_scan_top_item(toks, ntoks, item_s, fn, fni, lp, rp, lb, end)   \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                cdd_tst_scan_top_item((toks), (ntoks), (item_s), (fn), (fni),  \
                                      (lp), (rp), (lb), (end)))
#endif

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_TRANSFORMERS_TESTABLE_INTERNAL_H */
