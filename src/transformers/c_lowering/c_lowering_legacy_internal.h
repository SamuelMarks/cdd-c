/**
 * @file c_lowering_legacy_internal.h
 * @brief Internal declarations shared across legacy MSVC and ISO C89 lowering.
 */
#ifndef CDD_TRANSFORMERS_C_LOWERING_LEGACY_INTERNAL_H
#define CDD_TRANSFORMERS_C_LOWERING_LEGACY_INTERNAL_H

/* clang-format off */
#include "c_lowering_internal.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Pairs a continuation `{` token in an `#elif`/`#else` split header with
 * its preceding `{` token in the same conditional group.
 */
struct c_low_alt_pair_t {
  size_t lb_else; /**< Continuation `{` token index in `#elif`/`#else` */
  size_t lb_if;   /**< Preceding `{` token index in `#if*`/`#elif` */
};

#if defined(__DOS__) || defined(__WATCOMC__)
/** @brief Maximum tracked per-block preprocessor conditional nesting depth on
 * DOS. */
#define CDD_PP_STACK_CAP 4
/** @brief Maximum `#if`/`#elif`/`#else` branches tracked per conditional on
 * DOS. */
#define CDD_PP_BRANCH_CAP 4
/** @brief Maximum trimmed directive header length on DOS targets. */
#define CDD_PP_DIR_CAP 64
#else
/** @brief Maximum tracked per-block preprocessor conditional nesting depth. */
#define CDD_PP_STACK_CAP 16
/** @brief Maximum `#if`/`#elif`/`#else` branches tracked per conditional. */
#define CDD_PP_BRANCH_CAP 8
/** @brief Maximum trimmed directive header length. */
#define CDD_PP_DIR_CAP 256
#endif

/**
 * @brief Tracks one active `#if`/`#ifdef`/`#ifndef`/`#elif`/`#else` conditional
 * group inside a scanned compound block.
 */
struct c_low_pp_frame_t {
  unsigned int group_id; /**< Unique monotonic conditional group identifier */
  size_t open_tok_idx;   /**< CST token index of opening `#if*` directive */
  int branch_idx;        /**< Zero-based branch index (`#if*`=0, `#elif`..) */
  char branch_dirs[CDD_PP_BRANCH_CAP]
                  [CDD_PP_DIR_CAP]; /**< Trimmed directive headers */
};

/**
 * @brief Tracks currently open preprocessor guards emitted into a hoisted
 * declaration buffer for adjacent guard coalescing.
 */
struct c_low_pp_emit_t {
  struct c_low_pp_frame_t stack[CDD_PP_STACK_CAP]; /**< Open guard frames */
  int depth;                                       /**< Number of open frames */
};

/**
 * @brief Checks whether `sym` is a non-NULL struct/union symbol with at least
 * one known field.
 * @param[in] sym Candidate struct/union symbol (may be NULL).
 * @param[out] out_has Receives 1 if `sym != NULL && sym->fields != NULL`, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t c_low_sym_has_fields(const cdd_cst_symbol_t *sym,
                                              int *out_has);
/**
 * @brief Advances `ee` past a trailing `,` token if `ee < limit` and
 * `toks[ee]` is `CDD_TOKEN_COMMA`.
 * @param[in] toks Base token array.
 * @param[in] ee Exclusive item end index.
 * @param[in] limit Exclusive upper bound.
 * @param[out] out_next Receives `ee + 1` if `toks[ee]` is a comma before
 * `limit`, else `ee`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t c_low_step_past_comma(const cdd_token_t *toks,
                                               size_t ee, size_t limit,
                                               size_t *out_next);
/**
 * @brief Checks whether `tok` is an empty wiped token, a `,` separator, or a
 * `#...` preprocessor directive inside an initializer list.
 * @param[in] tok Token to inspect.
 * @param[out] out_is_sep Receives 1 if separator, wiped token, or directive; 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t c_low_is_init_sep_or_pp(const cdd_token_t *tok,
                                                 int *out_is_sep);
/**
 * @brief Checks whether `toks[vs..ve)` is a single `IDENT(...)` call expression
 * spanning the entire item.
 * @param[in] toks Base token array.
 * @param[in] vs Inclusive item start index.
 * @param[in] ve Exclusive item end index.
 * @param[out] out_is_call Receives 1 if `toks[vs..ve)` is a single `IDENT(...)`
 * call, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t c_low_is_whole_call_item(const cdd_token_t *toks,
                                                  size_t vs, size_t ve,
                                                  int *out_is_call);
/**
 * @brief Scans forward from `start` up to `ve` to find a top-level `=`
 * assignment token outside nested `(...)`, `[...]`, or `{...}`.
 * @param[in] toks Base token array.
 * @param[in] start Starting token index.
 * @param[in] ve Exclusive upper bound.
 * @param[out] out_eq Receives index of top-level `=`, or `ve` if none.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t c_low_find_top_assign(const cdd_token_t *toks,
                                               size_t start, size_t ve,
                                               size_t *out_eq);
/**
 * @brief Checks whether `tok` is `struct`, `union`, or `enum`.
 * @param[in] tok Token to inspect.
 * @param[out] out_is_tag Receives 1 if `struct`, `union`, or `enum`, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t c_low_is_tag_kw(const cdd_token_t *tok,
                                         int *out_is_tag);
/**
 * @brief Duplicates `len` bytes from `src` into a NUL-terminated heap string.
 * @param[in] src Source character pointer.
 * @param[in] len Number of bytes to copy.
 * @param[out] out_dup Receives heap-allocated NUL-terminated copy.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
NO_DISCARD cdd_c_error_t c_low_strndup_heap(const char *src, size_t len,
                                            char **out_dup);
/**
 * @brief Releases heap buffers owned by an array of `count` `c_low_strbuf_t`
 * elements and frees `arr`.
 * @param[in,out] arr Pointer to dynamic string buffer array (may be NULL).
 * @param[in] count Number of elements in `arr`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t c_low_sb_array_free(struct c_low_strbuf_t *arr,
                                             size_t count);
/**
 * @brief Looks up a macro by token name `(name, nlen)` in `tab`.
 * @param[in] tab Macro table.
 * @param[in] name Identifier characters.
 * @param[in] nlen Identifier length.
 * @param[out] out_mac Receives matching `c_low_tu_macro_t *` or NULL.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t
c_low_find_macro(const struct c_low_macro_tab_t *tab, const char *name,
                 size_t nlen, const struct c_low_tu_macro_t **out_mac);
/**
 * @brief Expands a function-like macro invocation `toks[call_s..rp_idx]`
 * against `mac` into a newly allocated C string `*out_expanded`.
 * @param[in] mac Function-like macro definition.
 * @param[in] toks Token array containing invocation `NAME(a1, a2, ...)`.
 * @param[in] lp_idx Index of opening `(` token (`call_s + 1`).
 * @param[in] rp_idx Index of matching `)` token.
 * @param[out] out_expanded Receives heap-allocated expanded text, or NULL if
 * argument arity does not match.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
NO_DISCARD cdd_c_error_t c_low_expand_func_macro_call(
    const struct c_low_tu_macro_t *mac, const cdd_token_t *toks, size_t lp_idx,
    size_t rp_idx, char **out_expanded);
/**
 * @brief Computes inclusive `[first_idx, last_idx]` token bounds in `tree` for
 * CST subtree `node`.
 * @param[in] tree Owning CST tree.
 * @param[in] node CST node to inspect.
 * @param[in,out] io_first Minimum token index seen.
 * @param[in,out] io_last Maximum token index seen.
 * @param[in,out] io_found Set to 1 if at least one token was found.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t c_low_node_tok_bounds(const cdd_cst_tree_t *tree,
                                               const cdd_cst_node_t *node,
                                               size_t *io_first,
                                               size_t *io_last, int *io_found);
/**
 * @brief Checks if `tok` is `struct`, `union`, or `enum`.
 * @param[in] tok Token to inspect.
 * @param[out] out_is_agg Set to 1 if aggregate/enum tag keyword.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t c_low_tok_is_agg_kw(const cdd_token_t *tok,
                                             int *out_is_agg);
/**
 * @brief Checks if token `tok` is any C/GNU `const` qualifier spelling
 * (`const`, `__const`, or `__const__`).
 * @param[in] tok Token to inspect.
 * @param[out] out_is_c Set to 1 if `tok` is a `const` qualifier token.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t c_low_is_const_qual_tok(const cdd_token_t *tok,
                                                 int *out_is_c);
/**
 * @brief Checks if `tok` begins a C type specifier (primitive keyword,
 * qualifier, `struct`/`union`/`enum`, active lexical `typedef` in
 * `ctx->sem_env`, or `#define` type alias in `c_low_macro_tab_t`).
 * @param[in] ctx Lowering context.
 * @param[in] tok Token to inspect.
 * @param[out] out_is_type Set to 1 if `tok` is a declaration type starter.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t
c_low_tok_is_type_starter(const struct c_lowering_ctx_t *ctx,
                          const cdd_token_t *tok, int *out_is_type);
/**
 * @brief Disambiguates unambiguous syntactic declaration heads at statement or
 * `for`-init start when `IDENT1` comes from an unparsed external header:
 * `IDENT1 [+ cvr] IDENT2 (= | [ | , | ;)` or
 * `IDENT1 [+ cvr] * [+ stars/cvr] IDENT2 (= | , | ; | [)` when `IDENT1` is not
 * a control-flow keyword, non-type macro, or in-scope variable/enum/function.
 * @param[in] ctx Lowering context.
 * @param[in] toks Base token array.
 * @param[in] pos Index of candidate leading type identifier `IDENT1`.
 * @param[in] limit Exclusive upper bound (must include terminating `;`).
 * @param[out] out_is_decl Set to 1 if `toks[pos..limit)` is a declaration head.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_low_is_syntactic_decl_head(
    const struct c_lowering_ctx_t *ctx, const cdd_token_t *toks, size_t pos,
    size_t limit, int *out_is_decl);
/**
 * @brief Checks if `toks[s..e_excl)` contains only C89 constant expressions
 * (literals, `sizeof`, `_Alignof`, enum constants, function addresses, global
 * object addresses/arrays, and constant `#define` macros, skipping `#if 0`
 * dead regions).
 * @param[in] ctx Lowering context.
 * @param[in] toks Token array.
 * @param[in] s Start index.
 * @param[in] e_excl End index (exclusive).
 * @param[out] out_is_const Set to 1 if valid C89 constant initializer.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t c_low_is_const_init_expr(
    const struct c_lowering_ctx_t *ctx, const cdd_token_t *toks, size_t s,
    size_t e_excl, int *out_is_const);
/**
 * @brief Locates a 3-dot GNU range designator ellipsis (`...`, lexed as three
 * consecutive `CDD_TOKEN_DOT` tokens) inside `toks[lo..hi)`.
 * @param[in] toks Base token array.
 * @param[in] lo Inclusive start index (after `[`).
 * @param[in] hi Exclusive end index (`]` index).
 * @param[out] out_dot3 Index of the first `.` of `...` (or `hi` if absent).
 * @param[out] out_is_rng Set to 1 if `...` was found, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t c_low_find_range_ellipsis(const cdd_token_t *toks,
                                                   size_t lo, size_t hi,
                                                   size_t *out_dot3,
                                                   int *out_is_rng);
/**
 * @brief Lowers C11 anonymous `struct` / `union` members to named
 * `__cdd_anon_N` fields and rewrites `s.member`, `p->member`, `arr[j].member`,
 * and `.member` accesses when targeting pure ISO C89 or legacy MSVC C89
 * (`CDD_TARGET_PROFILE_ISO_C89`, `CDD_TARGET_PROFILE_MSVC_LEGACY`, or
 * `target_c89`). Leaves `iso-c99`, `iso-c11`, `modern`, and `watcom`
 * untouched as they support anonymous aggregates natively.
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_lower_anon_aggregates(struct c_lowering_ctx_t *ctx);
/**
 * @brief Checks whether `toks[s..e_excl)` is a pure brace-enclosed zero
 * initializer (`{}`, `{ 0 }`, `{ { 0 } }`) whose assignment can be elided after
 * zero-initialization of the enclosing object.
 * @param[in] toks Token array.
 * @param[in] s Inclusive start index (`toks[s]` must be `{`).
 * @param[in] e_excl Exclusive end index (`toks[e_excl - 1]` must be `}`).
 * @param[out] out_is_zero Set to 1 if pure zero brace initializer, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t c_low_is_zero_brace_init(const cdd_token_t *toks,
                                                  size_t s, size_t e_excl,
                                                  int *out_is_zero);
/**
 * @brief Checks if `toks[vs..ve)` is a single balanced `{ ... }` brace list
 * (and NOT a compound expression like `{ 1 } + dyn`).
 * @param[in] toks Token array.
 * @param[in] vs Start index (trimmed of empty tokens).
 * @param[in] ve Exclusive end index (trimmed of empty tokens).
 * @param[out] out_is_grp Set to 1 if `toks[vs]` is `{` and its matching `}` is
 * `ve - 1`.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t c_low_is_single_brace_group(const cdd_token_t *toks,
                                                     size_t vs, size_t ve,
                                                     int *out_is_grp);
/**
 * @brief Recursively lowers an aggregate (`struct`, `union`, or array) brace
 * initializer interior `toks[s..e_excl)` into valid C89 leaf scalar assignments
 * (`<lhs>.<field> = <val>;` / `<lhs>[i].<field> = <val>;`).
 * @param[in,out] sb Destination dynamic string buffer.
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab TU `#define` macro table for expanding initializer macros.
 * @param[in] agg_sym Target struct/union tag symbol (NULL if array or unknown
 * struct).
 * @param[in] is_uni 1 if `agg_sym` is a `union`.
 * @param[in] arr_elem_ty Element type string when lowering an array (`NULL`
 * when lowering a struct/union).
 * @param[in] lhs_prefix Base lvalue prefix (e.g. `"filters"` or
 * `"__cdd_ci_1"`).
 * @param[in] toks Token array.
 * @param[in] s Start token index inside `{`.
 * @param[in] e_excl Exclusive end token index (`}` index).
 * @param[in] base_is_zeroed 1 if the base object was already initialized with
 * `= { 0 }` (allowing `{ 0 }` sub-arrays to be elided).
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_low_emit_agg_leaf_assigns(
    struct c_low_strbuf_t *sb, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const cdd_cst_symbol_t *agg_sym,
    int is_uni, const char *arr_elem_ty, const char *lhs_prefix,
    const cdd_token_t *toks, size_t s, size_t e_excl, int base_is_zeroed);
/**
 * @brief Recursively constructs a heap-allocated C89 positional `{ v0, v1 }`
 * initializer string for `agg_sym` from brace interior `toks[s..e_excl)`.
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab TU `#define` macro table.
 * @param[in] agg_sym Struct or union tag symbol (`agg_sym->fields != NULL`).
 * @param[in] is_uni 1 if `agg_sym` is a `union` (only valid in C89 positional
 * form when initializing the first union member).
 * @param[in] toks Token array.
 * @param[in] s Start token index inside `{`.
 * @param[in] e_excl Exclusive end token index (`}` index).
 * @param[out] out_pos Receives heap-allocated `{ ... }` string, or NULL if
 * union designator targets a non-first union member.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_low_build_positional_struct_init(
    const struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    const cdd_cst_symbol_t *agg_sym, int is_uni, const cdd_token_t *toks,
    size_t s, size_t e_excl, char **out_pos);
/**
 * @brief Checks whether `(toks[ty_s..ty_e)){ ... }` is a syntactic compound
 * literal using an external/unparsed typedef identifier (such as
 * `(ZSTD_outBuffer){ ... }`), verifying that the identifier is not a known
 * variable, enum constant, or function in the enclosing lexical scope.
 * @param[in] cl_sc Enclosing lexical scope at `ty_s`.
 * @param[in] toks Base token array.
 * @param[in] total Total token count.
 * @param[in] ty_s First token index inside `(`.
 * @param[in] ty_e Index of closing `)`.
 * @param[out] out_is_cl_ty Set to 1 if syntactic typedef compound literal.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_low_is_syntactic_cl_typedef(
    const cdd_cst_scope_t *cl_sc, const cdd_token_t *toks, size_t total,
    size_t ty_s, size_t ty_e, int *out_is_cl_ty);
/**
 * @brief Rewrites in-TU `#define` macros expanding to C99 struct/scalar
 * compound literals (such as `#define LZMA_NEXT_CODER_INIT`) into C89
 * `static __inline Type __cdd_cl_fn_<MACRO>(...)` helpers and expands lvalue,
 * file-scope, array, or untyped compound-literal macro call sites in place.
 * @param[in,out] ctx Lowering context.
 * @param[in] mac_tab Active TU macro table.
 * @param[in,out] io_mutated Set to 1 if any token or `#define` was rewritten.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t
c_low_lower_cl_macros(struct c_lowering_ctx_t *ctx,
                      const struct c_low_macro_tab_t *mac_tab, int *io_mutated);
/**
 * @brief Lowers C99 compound literals `(Type){ init... }` (and macro-wrapped
 * `LITERAL(Type){ init... }`) by hoisting a synthetic temporary variable
 * (`static` at file scope, local at block scope) and replacing the compound
 * literal expression with `__cdd_cl_N`.
 * @param[in,out] ctx Lowering context.
 * @param[out] out_mutated Optional flag set to 1 when any compound literal was
 * lowered.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_lower_compound_literals(struct c_lowering_ctx_t *ctx,
                                                   int *out_mutated);
/**
 * @brief Lowers C99 designated initializers (`{ .y = 2, .x = 1 }`,
 * `{ [2] = 5 }`) and non-constant local aggregate initializers into C89
 * positional initializers and/or post-declaration leaf assignments without
 * fixed element or buffer caps.
 * @param[in,out] ctx Lowering context.
 * @param[out] out_mutated Flag set to 1 when any local aggregate was decomposed
 * into post-declaration statements.
 * @param[out] out_split_comma Flag set to 1 when a multi-declarator `,` was
 * split into separate statements requiring re-parse for subsequent declarators.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_lower_designated_inits(struct c_lowering_ctx_t *ctx,
                                                  int *out_mutated,
                                                  int *out_split_comma);
/**
 * @brief Formats `toks[s..e_excl)` into a heap-allocated declaration snippet
 * while substituting active block-local `#define` macros (`local_defs`),
 * stripping top-level `const` qualifiers when requested, and replacing an
 * unsized `[]` array dimension with `[inferred_arr_len]`.
 * @param[in] toks Token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[in] local_defs Optional block-local `#define` table for mid-block
 * macro substitution.
 * @param[in] strip_all_const If 1, omit all `const` tokens in `[s..e_excl)`.
 * @param[in] strip_const_from If `< strip_const_to`, omit `const` tokens in
 * `[strip_const_from..strip_const_to)`.
 * @param[in] strip_const_to Upper bound for selective `const` stripping.
 * @param[in] unsized_lbr Token index of `[` in an unsized `[]` declarator (or
 * `(size_t)-1` if none).
 * @param[in] inferred_arr_len Inferred positive element count for `[]`.
 * @param[out] out_str Receives heap-allocated formatted string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
NO_DISCARD cdd_c_error_t c_low_format_hoisted_decl_slice(
    const cdd_token_t *toks, size_t s, size_t e_excl,
    const struct c_low_macro_tab_t *local_defs, int strip_all_const,
    size_t strip_const_from, size_t strip_const_to, size_t unsized_lbr,
    int inferred_arr_len, char **out_str);
/**
 * @brief Resolves the root opening `{` token index of a split-brace
 * `#if`/`#elif`/`#else` header group.
 * @param[in] alt_pairs Recorded split-brace continuation pairs.
 * @param[in] num_pairs Number of entries in `alt_pairs` (clamped to 16).
 * @param[in] lb_idx Candidate `{` token index.
 * @param[out] out_root Receives root `{` token index of the group.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t
c_low_alt_root_lb(const struct c_low_alt_pair_t *alt_pairs, size_t num_pairs,
                  size_t lb_idx, size_t *out_root);
/**
 * @brief Inserts hoisted declaration string `ins` after the root `{` and every
 * continuation `{` in a split `#if`/`#elif`/`#else` header group.
 * @param[in,out] tree CST tree.
 * @param[in] alt_pairs Recorded split-brace continuation pairs.
 * @param[in] num_pairs Number of entries in `alt_pairs`.
 * @param[in] lb_idx Any `{` token index belonging to the target block group.
 * @param[in] ins Text to insert immediately after each `{` in the group.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_low_insert_hoisted_group(
    cdd_cst_tree_t *tree, const struct c_low_alt_pair_t *alt_pairs,
    size_t num_pairs, size_t lb_idx, const char *ins);
/**
 * @brief Advances a structured preprocessor conditional stack and optional
 * block-local macro table across directive token `tok`.
 * @param[in] tok Preprocessor directive token.
 * @param[in] tok_idx Index of `tok` in `base_tokens`.
 * @param[in,out] stack Conditional frame stack (`CDD_PP_STACK_CAP` entries).
 * @param[in,out] io_depth Current conditional nesting depth (clamped `>= 0`).
 * @param[in,out] io_next_gid Monotonic conditional group ID counter.
 * @param[in,out] local_defs Optional block-local `#define`/`#undef` table.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_low_step_pp_stack(
    const cdd_token_t *tok, size_t tok_idx, struct c_low_pp_frame_t *stack,
    int *io_depth, unsigned int *io_next_gid,
    struct c_low_macro_tab_t *local_defs);
/**
 * @brief Replays any preprocessor directives inside `toks[from_idx..to_excl)`
 * against `stack` and `local_defs` when statement scanning jumps across a
 * compound block or multi-line statement.
 * @param[in] toks Base token array.
 * @param[in] from_idx Inclusive start token index.
 * @param[in] to_excl Exclusive end token index.
 * @param[in,out] stack Conditional frame stack.
 * @param[in,out] io_depth Current conditional nesting depth.
 * @param[in,out] io_next_gid Monotonic conditional group ID counter.
 * @param[in,out] local_defs Optional block-local `#define`/`#undef` table.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_low_replay_pp_range(
    const cdd_token_t *toks, size_t from_idx, size_t to_excl,
    struct c_low_pp_frame_t *stack, int *io_depth, unsigned int *io_next_gid,
    struct c_low_macro_tab_t *local_defs);
/**
 * @brief Appends `decl_text` to `sb`, coalescing and transitioning active
 * `#if`/`#ifdef`/`#ifndef`/`#elif`/`#else` guard frames in `em`.
 * @param[in,out] sb Target hoisted declaration string buffer.
 * @param[in,out] em Currently open guard emitter state for `sb`.
 * @param[in] active Active conditional frame stack.
 * @param[in] active_depth Active conditional nesting depth.
 * @param[in] decl_text Formatted declaration text to emit.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
NO_DISCARD cdd_c_error_t
c_low_emit_pp_decl(struct c_low_strbuf_t *sb, struct c_low_pp_emit_t *em,
                   const struct c_low_pp_frame_t *active, int active_depth,
                   const char *decl_text);
/**
 * @brief Closes all remaining open `#if*` guard frames in `em` on `sb`.
 * @param[in,out] sb Target hoisted declaration string buffer.
 * @param[in,out] em Guard emitter state to flush to depth 0.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
NO_DISCARD cdd_c_error_t c_low_flush_pp_emit(struct c_low_strbuf_t *sb,
                                             struct c_low_pp_emit_t *em);
/**
 * @brief Parses a 1D character or wide-character array initializer
 * `toks[s..e_excl)` (supporting plain `"..."`, wide/UTF prefixes
 * `L`/`u`/`U`/`u8`, adjacent concatenated string literals, parenthesized
 * `("...")`, and `{ "..." }`), computing exact unescaped element length + 1
 * (for NUL) and unwrapped C89 literal text.
 * @param[in] toks Base token array.
 * @param[in] s Inclusive initializer start token index (after `=`).
 * @param[in] e_excl Exclusive initializer end token index.
 * @param[in] bty_nonconst Stripped element base type string.
 * @param[out] out_unesc_len Receives total unescaped element count including
 * trailing NUL terminator.
 * @param[out] out_clean_lit Receives heap-allocated unwrapped string literal
 * sequence (or NULL when `*out_is_str_init == 0`).
 * @param[out] out_wrapped Set to 1 if outer `(...)` or `{ ... }` were present.
 * @param[out] out_is_str_init Set to 1 if `toks[s..e_excl)` is a string literal
 * array initializer.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_low_parse_str_array_init(
    const cdd_token_t *toks, size_t s, size_t e_excl, const char *bty_nonconst,
    size_t *out_unesc_len, char **out_clean_lit, int *out_wrapped,
    int *out_is_str_init);
/**
 * @brief Hoists C99 `for (T i = 0; ...)` loop declarations and mid-block mixed
 * declarations & code to the top of their enclosing `{ ... }` block.
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t
c_lower_mixed_decls_and_for(struct c_lowering_ctx_t *ctx);

#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_step_past_comma`. */
#define c_low_step_past_comma(toks, ee, limit, out_next)                       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_step_past_comma((toks), (ee), (limit), (out_next)))
/** @brief Callsite-tracking wrapper for `c_low_is_init_sep_or_pp`. */
#define c_low_is_init_sep_or_pp(tok, out_is_sep)                               \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_init_sep_or_pp((tok), (out_is_sep)))
/** @brief Callsite-tracking wrapper for `c_low_is_tag_kw`. */
#define c_low_is_tag_kw(tok, out_is_tag)                                       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_tag_kw((tok), (out_is_tag)))
/** @brief Callsite-tracking wrapper for `c_low_find_macro`. */
#define c_low_find_macro(tab, name, nlen, out_mac)                             \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_find_macro((tab), (name), (nlen), (out_mac)))
/** @brief Callsite-tracking wrapper for `c_low_tok_is_agg_kw`. */
#define c_low_tok_is_agg_kw(tok, out_is_agg)                                   \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_tok_is_agg_kw((tok), (out_is_agg)))
/** @brief Callsite-tracking wrapper for `c_low_is_const_qual_tok`. */
#define c_low_is_const_qual_tok(tok, out_is_c)                                 \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_const_qual_tok((tok), (out_is_c)))
/** @brief Callsite-tracking wrapper for `c_low_tok_is_type_starter`. */
#define c_low_tok_is_type_starter(ctx, tok, out_is_type)                       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_tok_is_type_starter((ctx), (tok), (out_is_type)))
/** @brief Callsite-tracking wrapper for `c_low_is_syntactic_decl_head`. */
#define c_low_is_syntactic_decl_head(ctx, toks, pos, limit, out_is_decl)       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_syntactic_decl_head((ctx), (toks), (pos), (limit),    \
                                             (out_is_decl)))
/** @brief Callsite-tracking wrapper for `c_low_sym_has_fields`. */
#define c_low_sym_has_fields(sym, out_has)                                     \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_sym_has_fields((sym), (out_has)))
/** @brief Callsite-tracking wrapper for `c_low_is_whole_call_item`. */
#define c_low_is_whole_call_item(toks, vs, ve, out_is_call)                    \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_whole_call_item((toks), (vs), (ve), (out_is_call)))
/** @brief Callsite-tracking wrapper for `c_low_find_top_assign`. */
#define c_low_find_top_assign(toks, start, ve, out_eq)                         \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_find_top_assign((toks), (start), (ve), (out_eq)))
/** @brief Callsite-tracking wrapper for `c_low_node_tok_bounds`. */
#define c_low_node_tok_bounds(tree, node, io_first, io_last, io_found)         \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_node_tok_bounds((tree), (node), (io_first), (io_last),   \
                                      (io_found)))
/** @brief Callsite-tracking wrapper for `c_low_is_const_init_expr`. */
#define c_low_is_const_init_expr(ctx, toks, s, e_excl, out_is_const)           \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_is_const_init_expr((ctx), (toks), (s), (e_excl), (out_is_const)))
/** @brief Callsite-tracking wrapper for `c_low_find_range_ellipsis`. */
#define c_low_find_range_ellipsis(toks, lo, hi, out_dot3, out_is_rng)          \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_find_range_ellipsis((toks), (lo), (hi), (out_dot3), (out_is_rng)))
/** @brief Callsite-tracking wrapper for `c_low_alt_root_lb`. */
#define c_low_alt_root_lb(alt_pairs, num_pairs, lb_idx, out_root)              \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_alt_root_lb((alt_pairs), (num_pairs), (lb_idx), (out_root)))
/** @brief Callsite-tracking wrapper for `c_low_step_pp_stack`. */
#define c_low_step_pp_stack(tok, tok_idx, stack, io_d, io_gid, local_defs)     \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_step_pp_stack((tok), (tok_idx), (stack), (io_d),         \
                                    (io_gid), (local_defs)))
/** @brief Callsite-tracking wrapper for `c_low_replay_pp_range`. */
#define c_low_replay_pp_range(toks, from_idx, to_excl, stack, io_d, io_gid,    \
                              local_defs)                                      \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_replay_pp_range((toks), (from_idx), (to_excl), (stack),  \
                                      (io_d), (io_gid), (local_defs)))
/** @brief Callsite-tracking wrapper for `c_low_flush_pp_emit`. */
#define c_low_flush_pp_emit(sb, em)                                            \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__, c_low_flush_pp_emit((sb), (em)))
/** @brief Callsite-tracking wrapper for `c_low_is_zero_brace_init`. */
#define c_low_is_zero_brace_init(toks, s, e_excl, out_is_zero)                 \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_is_zero_brace_init((toks), (s), (e_excl), (out_is_zero)))
/** @brief Callsite-tracking wrapper for `c_low_is_single_brace_group`. */
#define c_low_is_single_brace_group(toks, vs, ve, out_is_grp)                  \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_single_brace_group((toks), (vs), (ve), (out_is_grp)))
#endif

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_TRANSFORMERS_C_LOWERING_LEGACY_INTERNAL_H */
