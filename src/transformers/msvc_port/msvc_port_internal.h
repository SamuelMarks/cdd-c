/**
 * @file msvc_port_internal.h
 * @brief Internal shared data structures and cross-TU pass declarations for
 * the MSVC / OpenWatcom / LLP64 CST porting transformer (`msvc_port`).
 */
#ifndef CDD_TRANSFORMERS_MSVC_PORT_INTERNAL_H
#define CDD_TRANSFORMERS_MSVC_PORT_INTERNAL_H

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
#include "classes/parse/cdd_cst_scope.h"
#include "classes/parse/cdd_cst_semantic.h"
#include "transformers/c_lowering/c_lowering_internal.h"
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

/** @brief Inclusive token range and linkage metadata of a top-level C. */
struct msvc_fn_range_t {
  size_t start_tok;   /**< Inclusive start token index of function header */
  size_t body_lb_tok; /**< Token index of opening `{` of function body */
  size_t end_tok;     /**< Inclusive end token index of closing brace */
  int is_static;      /**< 1 if TU-local `static` function definition */
  char name[64];      /**< Function identifier (empty if >= 64 chars) */
};
/** @brief Pointer-tainted local, parameter, or file-scope `long` variable. */
struct msvc_tainted_var_t {
  char name[64];    /**< Variable or parameter identifier */
  size_t fn_id;     /**< 1-based enclosing function ID, or 0 for file scope */
  size_t blk_start; /**< Inclusive start token index of declaring scope */
  size_t blk_end;   /**< Inclusive end token index of declaring scope */
  int is_ptr_slot;  /**< 1 for `long *` pointer-slot cursor, 0 for `long` */
};
/** @brief Simultaneously widened `[unsigned] long *` parameter of a. */
struct msvc_static_ptr_param_t {
  char fn_name[64]; /**< TU-local `static` function identifier */
  size_t param_idx; /**< 0-based parameter index widened to `[u]intptr_t *` */
  int is_unsigned;  /**< 1 for `uintptr_t *`, 0 for `intptr_t *` */
};
/** @brief Preprocessor-conditional-aware brace depth state (`#if`/`#else`. */
struct msvc_pp_bd_t {
  int bd;        /**< Active `{ ... }` nesting depth */
  int stack[32]; /**< Saved `bd` at `#if` / `#ifdef` / `#ifndef` entry */
  size_t sp;     /**< Active preprocessor conditional nesting depth */
};
/** @brief Resolved declaring lexical scope and `long` type metadata of a C. */
struct msvc_var_scope_t {
  int found_scope;      /**< 1 if resolved to valid scope, 0 if unindexed */
  int has_decl;         /**< 1 if an explicit declaration was located in TU */
  size_t fn_id;         /**< 1-based function ID, or 0 for file scope */
  size_t blk_start;     /**< Inclusive start token of declaring scope */
  size_t blk_end;       /**< Inclusive end token of declaring scope */
  int is_single_long;   /**< 1 if declared single `long` (not `long long`) */
  int is_unsigned_long; /**< 1 if declared `unsigned long` */
  int is_ptr_slot;      /**< 1 if declared `[unsigned] long *var` */
  int is_param;         /**< 1 if function parameter declaration */
};
/** @brief Pointer-tainted `struct` or `union` member entry. */
struct msvc_tainted_fld_t {
  char name[48];   /**< Struct or union member identifier */
  int is_ptr_slot; /**< 1 for `long *` member, 0 for scalar `long` member */
};
/** @brief Toybox `GLOBALS(...)` member metadata entry. */
struct msvc_tt_field_t {
  char name[48];     /**< Field identifier inside `GLOBALS(...)` */
  int is_ptr;        /**< 1 if pointer or array field */
  int is_size_t;     /**< 1 if declared `size_t` */
  int is_iptr_or_sz; /**< 1 if 64-bit pointer/size integer on LLP64 */
};
/** @brief Extracted formal parameter declarator metadata for a C function. */
struct msvc_fn_param_decl_t {
  size_t name_tok;   /**< Token index of the parameter identifier */
  int is_reg;        /**< 1 if declared with `register` storage class */
  int is_decayed_fn; /**< 1 if function-type param `int fn(int)` without `(*)`
                      */
  int is_restrict;   /**< 1 if declared with `restrict` / `__restrict` */
};
/** @brief Collected `#define` macro metadata across TU and `-I` headers. */
struct msvc_tu_macro_info_t {
  char zero_macros[33][64];        /**< Object-like `#define M 0` identifiers */
  size_t num_zero_macros;          /**< Active `zero_macros` count */
  char alias0_names[33][64];       /**< 0-arg `#define M() ident` macro names */
  char alias0_targets[33][64];     /**< Target variable identifiers of `M()` */
  size_t num_alias0;               /**< Active `alias0_names` count */
  char obj_alias_names[33][64];    /**< Object-like `#define M ident([i])` */
  char obj_alias_targets[33][64];  /**< Target variable/array identifiers */
  unsigned char obj_alias_sub[33]; /**< 1 if `#define M ident[i]` subscript */
  size_t num_obj_alias;            /**< Active `obj_alias_names` count */
  char pstore_names[17][64];       /**< 2-arg `#define M(c, p) (*p++ = (c))` */
  size_t pstore_val_idx[17];       /**< 0 or 1: value argument index */
  size_t pstore_ptr_idx[17];       /**< 0 or 1: destination pointer arg index */
  size_t num_pstore;               /**< Active `pstore_names` count */
  int with_awm;                    /**< Non-zero when `CDD_AWM_FLAG_ACTIVE` */
};
/** @brief Descriptor for a single variable declarator parsed from a C. */
struct msvc_local_var_decl_t {
  size_t id_tok;       /**< Token index of declared variable identifier */
  size_t eq_tok;       /**< Token index of `=` if initialized, else 0 */
  size_t init_end_tok; /**< Exclusive end token index of initializer expr */
  int ptr_stars;       /**< Number of leading `*` pointer indirections */
  int is_arr_or_fn;    /**< 1 if array `[...]` or function/fn-ptr declarator */
};
/** @brief Classified C scalar/pointer type rank & signedness descriptor. */
struct msvc_scalar_type_t {
  int kind;        /**< 0=unknown/agg/void, 1=int, 2=float, 3=ptr */
  int rank;        /**< 5=bool,10=8b,20=16b,40=32b,45=long,60=64b,100..120=fp */
  int is_unsigned; /**< 1 if unsigned integer scalar, else 0 */
  int is_wint;     /**< 1 if surface typedef is `wint_t` */
  char surface[96]; /**< Clean unqualified surface C type string for casts */
};
/**
 * @brief Shared per-TU state across `msvc_port_extended_passes` sub-passes.
 */
struct msvc_ext_ctx_t {
  int with_awm;         /**< Non-zero when `CDD_AWM_FLAG_ACTIVE` is set */
  int do_llp64;         /**< Non-zero when LLP64 widening is active */
  int do_bsd;           /**< Non-zero when BSD struct lowering is active */
  int do_sdk_hygiene;   /**< Non-zero when Windows SDK hygiene is active */
  int needs_stdint;     /**< Set to 1 if `<stdint.h>` preamble is needed */
  int needs_iptr_abs;   /**< Set to 1 if `__awm_iptr_abs` is needed */
  int needs_bsd_tm;     /**< Set to 1 if `__awm_bsd_tm_*` shims needed */
  int needs_tv_timep;   /**< Set to 1 if `__awm_tv_timep` shim needed */
  int needs_fmt64;      /**< Set to 1 if `__AWM_PRI*64` macros needed */
  int has_compat_macro; /**< Set to 1 if TU defines Winsock/stdio macros */
  struct msvc_tt_field_t *tt_fields;       /**< Toybox `GLOBALS` field table */
  size_t num_tt_fields;                    /**< Active `tt_fields` count */
  size_t cap_tt_fields;                    /**< Allocated `tt_fields` cap */
  char (*arr_or_ptr_fields)[48];           /**< Struct array/pointer members */
  size_t num_arr_ptr_fields;               /**< Active member count */
  size_t cap_arr_ptr_fields;               /**< Allocated member capacity */
  struct msvc_fn_range_t *fn_ranges;       /**< Indexed top-level fn spans */
  size_t num_fns;                          /**< Active `fn_ranges` count */
  size_t cap_fns;                          /**< Allocated `fn_ranges` cap */
  struct msvc_tainted_var_t *tainted_vars; /**< Pointer-tainted `long` vars */
  size_t num_tainted_vars;                 /**< Active `tainted_vars` count */
  size_t cap_tainted_vars;                 /**< Allocated `tainted_vars` cap */
  struct msvc_tainted_fld_t *tainted_flds; /**< Pointer-tainted struct fields */
  size_t num_tainted_flds;                 /**< Active `tainted_flds` count */
  size_t cap_tainted_flds;                 /**< Allocated `tainted_flds` cap */
  struct msvc_static_ptr_param_t *static_ptr_params; /**< Widened ptr params */
  size_t num_static_ptr_params;                      /**< Active param count */
  size_t cap_static_ptr_params;                      /**< Allocated param cap */
  cdd_cst_scope_env_t *sem_env;                      /**< CST semantic env */
};
/** @brief Matches `s[0..len)` against the 20 POSIX identifiers mapped to.
 * @param[in] s Identifier character slice.
 * @param[in] len Slice length in bytes.
 * @param[out] out_idx Receives index `0..19` on match, or `-1` otherwise.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_match_raw_posix_sym(const char *s, size_t len,
                                                  int *out_idx);
/** @brief Replaces POSIX identifiers with MSVC counterparts.
 * @param[in,out] tree The CST tree.
 * @param[in,out] node The current node to process.
 * @param[in] config Optional transformation configuration.
 * @param[in] has_local_getmode Non-zero if TU defines a `static`.
 * @param[in] has_var_hexdump Non-zero if TU defines a variable `hexdump`.
 * @param[in] has_var_s_addr Non-zero if TU defines a non-member `s_addr`.
 * @param[in] tu_macro_posix_mask Bitmask of POSIX names `#define`d in TU.
 * @param[in,out] prev_token Pointer to previous token seen in traversal.
 * @param[in,out] prev_prev_token Pointer to token before previous token.
 * @param[out] needs_basetsd Set to 1 if BaseTsd.h (SSIZE_T) is needed.
 * @param[out] needs_expect Set to 1 if __builtin_expect macro polyfill.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t replace_msvc_identifiers(
    cdd_cst_tree_t *tree, cdd_cst_node_t *node,
    const cdd_transform_config_t *config, int has_local_getmode,
    int has_var_hexdump, int has_var_s_addr, uint32_t tu_macro_posix_mask,
    cdd_token_t **prev_token, cdd_token_t **prev_prev_token, int *needs_basetsd,
    int *needs_expect);
/** @brief Checks if `tok` is a valid C identifier token (including C++.
 * @param[in] tok Token to inspect.
 * @param[out] out_is_id Set to 1 if C identifier token.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_is_c_ident_tok(const cdd_token_t *tok,
                                             int *out_is_id);
/** @brief Advances preprocessor-balanced brace depth state `st` across.
 * @param[in,out] st Preprocessor-aware brace depth tracker.
 * @param[in] tk Current token.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_pp_brace_step(struct msvc_pp_bd_t *st,
                                            const cdd_token_t *tk);
/** @brief Parses the full ISO C `long` type-specifier span containing.
 * @param[in] toks Base token array.
 * @param[in] total Total number of tokens in `toks`.
 * @param[in] idx Index of a `"long"` token (`idx < total`).
 * @param[out] out_spec_s Inclusive start index of replaceable `long`.
 * @param[out] out_spec_e Inclusive end index of replaceable `long`.
 * @param[out] out_is_unsigned Set to 1 if `unsigned` is part of the.
 * @param[out] out_is_ll Set to 1 if 64-bit `long long` (`>= 2` `long`.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_parse_long_type_span(
    const cdd_token_t *toks, size_t total, size_t idx, size_t *out_spec_s,
    size_t *out_spec_e, int *out_is_unsigned, int *out_is_ll);
/** @brief Resolves the 1-based function ID enclosing `tok_idx`, or 0 at.
 * @param[in] fn_ranges Recorded top-level function ranges.
 * @param[in] num_fns Number of recorded function ranges.
 * @param[in] tok_idx Target base token index.
 * @param[out] out_fn_id Receives 1-based function ID, or 0 if file-scope.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t
msvc_get_fn_id_at(const struct msvc_fn_range_t *fn_ranges, size_t num_fns,
                  size_t tok_idx, size_t *out_fn_id);
/** @brief Checks if `tok` exactly matches any literal string in.
 * @param[in] tok Token to inspect.
 * @param[in] words Array of C strings to compare against.
 * @param[in] cnt Number of entries in `words`.
 * @param[out] out_match Set to 1 if matched, else 0.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_tok_in_words(const cdd_token_t *tok,
                                           const char *const *words, size_t cnt,
                                           int *out_match);
/** @brief Ensures a dynamically grown heap vector has capacity for at.
 * @param[in,out] io_buf Pointer to the heap buffer pointer (may point to.
 * @param[in] count Current active element count.
 * @param[in,out] io_cap Current allocated element capacity.
 * @param[in] elem_sz Size of each element in bytes.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_vec_ensure_cap(void **io_buf, size_t count,
                                             size_t *io_cap, size_t elem_sz);
/** @brief Records a pointer-tainted variable in `*io_vars` (deduplicated.
 * @param[in,out] io_vars Dynamically grown tainted variable table pointer.
 * @param[in,out] io_count Active entry count.
 * @param[in,out] io_cap Allocated entry capacity.
 * @param[in] vt Identifier token of tainted variable.
 * @param[in] fn_id 1-based enclosing function ID (or 0 for file scope).
 * @param[in] blk_start Inclusive start token index of declaring scope.
 * @param[in] blk_end Inclusive end token index of declaring scope.
 * @param[in] is_ptr_slot 1 if `long *` pointer-slot variable, 0 if `long`.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t
msvc_add_tainted_var(struct msvc_tainted_var_t **io_vars, size_t *io_count,
                     size_t *io_cap, const cdd_token_t *vt, size_t fn_id,
                     size_t blk_start, size_t blk_end, int is_ptr_slot);
/** @brief Records a pointer-tainted `struct` or `union` member in.
 * @param[in,out] io_flds Dynamically grown tainted struct field table.
 * @param[in,out] io_count Active entry count.
 * @param[in,out] io_cap Allocated entry capacity.
 * @param[in] ft Member identifier token.
 * @param[in] is_ptr_slot 1 if `long *` member, 0 if scalar `long` member.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t
msvc_add_tainted_fld(struct msvc_tainted_fld_t **io_flds, size_t *io_count,
                     size_t *io_cap, const cdd_token_t *ft, int is_ptr_slot);
/** @brief Protects `restrict` inside token-pasting macro calls.
 * @param[in,out] tree Owning CST tree.
 * @param[in] config Active transformation configuration.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_port_handle_restrict(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config);
/** @brief Checks if `tok` is a standard C basic type or qualifier keyword.
 * @param[in] tok Token to inspect.
 * @param[out] out_is_kw Set to 1 if C type/qualifier keyword (`int`.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_is_c_type_kw(const cdd_token_t *tok,
                                           int *out_is_kw);
/** @brief Concatenates token texts in `toks[s..e_excl)` into `buf`.
 * @param[in] toks Base token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[out] buf Destination buffer.
 * @param[in] cap Buffer capacity.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_slice_tokens(const cdd_token_t *toks, size_t s,
                                           size_t e_excl, char *buf,
                                           size_t cap);
/** @brief Replaces `tree->base_tokens->tokens[s..e_incl]` with `repl` on.
 * @param[in,out] tree Owning CST tree.
 * @param[in] s First token index.
 * @param[in] e_incl Last token index (inclusive).
 * @param[in] repl Replacement C snippet text.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_replace_token_span(cdd_cst_tree_t *tree, size_t s,
                                                 size_t e_incl,
                                                 const char *repl);
/** @brief Locates the innermost lexical scope in `sc` whose CST subtree.
 * @param[in] sc Candidate scope root.
 * @param[in] tok Target base-token pointer.
 * @param[in,out] best_scope Updated to the deepest enclosing scope.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_find_scope_for_token(
    cdd_cst_scope_t *sc, const cdd_token_t *tok, cdd_cst_scope_t **best_scope);
/** @brief Scans the unary/postfix operand of a C cast starting at.
 * @param[in] toks Base token array.
 * @param[in] total Number of tokens in `toks`.
 * @param[in] start_idx First token after cast `)`.
 * @param[out] out_end Exclusive end index of the cast operand.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_scan_cast_operand_end(const cdd_token_t *toks,
                                                    size_t total,
                                                    size_t start_idx,
                                                    size_t *out_end);
/** @brief Checks if `toks[rp_idx]` (`)`) closes an explicit pointer cast.
 * @param[in] toks Base token array.
 * @param[in] rp_idx Index of candidate cast closing `)`.
 * @param[out] out_is_pcast Set to 1 if `toks[..rp_idx]` is `(<Type> *)`.
 * @param[out] out_lp_idx Receives matching `(` index when.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_is_ptr_cast_rparen(const cdd_token_t *toks,
                                                 size_t rp_idx,
                                                 int *out_is_pcast,
                                                 size_t *out_lp_idx);
/** @brief Checks if `tok` is a C control/jump keyword that cannot begin a.
 * @param[in] tok Token to inspect.
 * @param[out] out_ctrl Set to 1 if control/jump keyword.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_is_non_decl_stmt_kw(const cdd_token_t *tok,
                                                  int *out_ctrl);
/** @brief Checks if `tok` is a C storage-class, aggregate, or stdint.
 * @param[in] tok Token to inspect.
 * @param[out] out_is_ds Set to 1 if declaration-specifier keyword.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_is_decl_starter_kw(const cdd_token_t *tok,
                                                 int *out_is_ds);
/** @brief Resolves the innermost declaring lexical scope.
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] tok_idx Token index of `vt` reference or declaration.
 * @param[in] vt Identifier token of variable.
 * @param[out] out_sc Resolved scope and `long` declaration metadata.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_resolve_var_scope(
    const cdd_token_t *toks, size_t total,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns, size_t tok_idx,
    const cdd_token_t *vt, struct msvc_var_scope_t *out_sc);
/** @brief Determines whether `&` at `amp_idx`.
 * @param[in] toks Base token array.
 * @param[in] amp_idx Index of `&` token.
 * @param[in] sem_env Semantic scope environment (may be NULL).
 * @param[out] out_is_unary Set to 1 if unary `&`, 0 if binary `&`.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_is_unary_amp(const cdd_token_t *toks,
                                           size_t amp_idx,
                                           cdd_cst_scope_env_t *sem_env,
                                           int *out_is_unary);
/** @brief Determines whether `[unsigned] long` variable `vt` in `v_sc` can.
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] vt Variable identifier token.
 * @param[in] v_sc Resolved declaring scope of `vt`.
 * @param[in] want_ptr_slot 1 for `long *` pointer-slot variable, 0 for.
 * @param[in,out] io_vars Dynamically grown tainted variable table.
 * @param[in,out] io_num_vars Active tainted variable count.
 * @param[in,out] io_cap_vars Allocated tainted variable capacity.
 * @param[in,out] io_sp_list Dynamically grown static pointer-parameter.
 * @param[in,out] io_num_sp Active static pointer-parameter count.
 * @param[in,out] io_cap_sp Allocated static pointer-parameter capacity.
 * @param[out] out_can_widen Set to 1 if `vt` may be widened, 0 if.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_can_widen_var_with_static(
    const cdd_token_t *toks, size_t total,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns,
    cdd_cst_scope_env_t *sem_env, const cdd_token_t *vt,
    const struct msvc_var_scope_t *v_sc, int want_ptr_slot,
    struct msvc_tainted_var_t **io_vars, size_t *io_num_vars,
    size_t *io_cap_vars, struct msvc_static_ptr_param_t **io_sp_list,
    size_t *io_num_sp, size_t *io_cap_sp, int *out_can_widen);
/** @brief Case-insensitive ASCII substring check on a bounded buffer.
 * @param[in] hay Buffer to scan.
 * @param[in] hay_len Length of @p hay.
 * @param[in] needle Null-terminated ASCII needle.
 * @param[out] out_found Written as 1 if @p needle occurs in @p hay, else.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_str_icontains(const char *hay, size_t hay_len,
                                            const char *needle, int *out_found);
/** @brief Unwraps balanced outer grouping parentheses `((expr)) -> expr`.
 * @param[in] toks Base token array.
 * @param[in,out] io_s Inclusive start token index.
 * @param[in,out] io_e Exclusive end token index.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_unwrap_outer_parens(const cdd_token_t *toks,
                                                  size_t *io_s, size_t *io_e);
/** @brief Fallback pointer operand detector for `C4311` `(long)<ptr>`.
 * @param[in] toks Base token array.
 * @param[in] n_toks Total number of tokens.
 * @param[in] fn_ranges Function spans in the TU.
 * @param[in] num_fns Number of function spans.
 * @param[in] op_s Start index of cast operand.
 * @param[in] op_e End index (exclusive) of cast operand.
 * @param[out] out_is_ptr Written as 1 if operand is a pointer, else 0.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_is_opaque_or_xhdr_ptr_operand(
    const cdd_token_t *toks, size_t n_toks,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns, size_t op_s,
    size_t op_e, int *out_is_ptr);
/** @brief Classifies the declared integer width of an in-scope variable.
 * @param[in] toks Base token array.
 * @param[in] search_s Start token index to scan from.
 * @param[in] search_e End token index (exclusive) to scan up to.
 * @param[in] ident Variable or function identifier to locate.
 * @param[in] is_fn_ret Non-zero when matching `<ret_type> ident(`.
 * @param[out] out_kind Classified width kind (`0..7`).
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_classify_decl_int_width(
    const cdd_token_t *toks, size_t search_s, size_t search_e,
    const cdd_token_t *ident, int is_fn_ret, int *out_kind);
/** @brief Resolves a variable's integer width classification (`0..7`) at.
 * @param[in] toks Base token array.
 * @param[in] fn_ranges Function spans in the TU.
 * @param[in] num_fns Number of function spans.
 * @param[in] tok_idx Usage site token index.
 * @param[in] ident Identifier token.
 * @param[out] out_kind Classified width kind (`0..7`).
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_lookup_var_int_width(
    const cdd_token_t *toks, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, size_t tok_idx, const cdd_token_t *ident, int *out_kind);
/** @brief Widens `C4319` 32-bit `& ~(<mask>)` zero-extending bitwise-NOT.
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Function spans in the TU.
 * @param[in] num_fns Number of function spans.
 * @param[in] sem_env Semantic scope environment.
 * @param[in,out] io_needs_stdint Set to 1 if `<stdint.h>` types are.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_widen_c4319_c4312_c4334(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, cdd_cst_scope_env_t *sem_env, int *io_needs_stdint);
/** @brief Hoists side-effecting expressions inside `assert(<expr>);` under.
 * @param[in,out] tree Owning CST tree.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_hoist_assert_side_effects(cdd_cst_tree_t *tree);
/** @brief Checks whether `tok->start[0..tok->length)` contains.
 * @param[in] tok Token to inspect.
 * @param[in] sub NUL-terminated substring to search for.
 * @param[out] out_has Set to 1 if `sub` occurs in `tok`, else 0.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_tok_contains_str(const cdd_token_t *tok,
                                               const char *sub, int *out_has);
/** @brief Renames TU-local (`static`) functions and variables colliding.
 * @param[in,out] tree Owning CST tree.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t
msvc_rename_tu_local_safe_crt_syms(cdd_cst_tree_t *tree);
/** @brief Sanitizes `#define` redefinitions (`C4005`) across CRT.
 * @param[in,out] tree Owning CST tree.
 * @param[out] out_has_compat_macro Set to 1 if TU defines Winsock/stdio.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t
msvc_sanitize_preproc_defines(cdd_cst_tree_t *tree, int *out_has_compat_macro);
/** @brief Under `--with-auto-win-msvc`, rewrites non-call (value /.
 * @param[in,out] tree Owning CST tree.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code. */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t msvc_rewrite_posix_stat_fn_ptrs(
    cdd_cst_tree_t *tree, cdd_cst_scope_env_t *sem_env);
/** @brief Appends `word[0..wlen)` onto `buf` separated by a single space.
 * @param[in,out] buf Destination character buffer.
 * @param[in] cap Total capacity of `buf`.
 * @param[in,out] io_pos Current NUL-terminated length in `buf`.
 * @param[in] word Source character bytes.
 * @param[in] wlen Number of bytes in `word`.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_append_word_buf(char *buf, size_t cap,
                                              size_t *io_pos,
                                              const uint8_t *word, size_t wlen);
/** @brief Looks up a symbol of exact `expected_kind` in `scope` (filtering.
 * @param[in] scope Lexical scope chain to search.
 * @param[in] name Null-terminated identifier name.
 * @param[in] expected_kind Required `cdd_cst_symbol_kind_t`.
 * @param[out] out_sym Receives matching symbol pointer, or `NULL` if none.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_lookup_exact_sym(
    const cdd_cst_scope_t *scope, const char *name,
    enum cdd_cst_symbol_kind_t expected_kind, cdd_cst_symbol_t **out_sym);
/** @brief Locates the `(`..`)` span and top-level `;` separators of a.
 * @param[in] toks Base token array.
 * @param[in] for_tok Token index of `for`.
 * @param[in] limit Exclusive upper bound token index.
 * @param[out] out_lp Receives index of opening `(` (or 0 if invalid).
 * @param[out] out_rp Receives index of matching `)` (or `limit`).
 * @param[out] out_semi1 Receives index of first top-level `;` (or 0).
 * @param[out] out_semi2 Receives index of second top-level `;` (or 0).
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_find_for_header_semis(
    const cdd_token_t *toks, size_t for_tok, size_t limit, size_t *out_lp,
    size_t *out_rp, size_t *out_semi1, size_t *out_semi2);
/** @brief Checks if `toks[hk]` is a control-header keyword (`if`, `while`.
 * @param[in] toks Base token array.
 * @param[in] st_s Candidate statement start index.
 * @param[in] rp_idx Closing `)` index.
 * @param[out] out_is_hdr Set to 1 if `st_s` begins a parenthesized header.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_is_paren_ctrl_hdr(const cdd_token_t *toks,
                                                size_t st_s, size_t rp_idx,
                                                int *out_is_hdr);
/** @brief Non-destructively prepends `prefix` onto the first non-empty.
 * @param[in,out] tree Owning CST tree.
 * @param[in] s Inclusive start token index.
 * @param[in] e_excl Exclusive end token index.
 * @param[in] prefix Null-terminated prefix string.
 * @param[in] suffix Null-terminated suffix string.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_wrap_nz_span(cdd_cst_tree_t *tree, size_t s,
                                           size_t e_excl, const char *prefix,
                                           const char *suffix);
/** @brief Extracts named formal parameters from function definition `fn`.
 * @param[in] toks Base token array.
 * @param[in] sem_env Active semantic scope environment.
 * @param[in] fn Function range descriptor.
 * @param[out] out_params Output buffer receiving named parameter.
 * @param[in] max_params Capacity of `out_params`.
 * @param[out] out_num Number of named parameters extracted.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_extract_fn_param_decls(
    const cdd_token_t *toks, const cdd_cst_scope_env_t *sem_env,
    const struct msvc_fn_range_t *fn, struct msvc_fn_param_decl_t *out_params,
    size_t max_params, size_t *out_num);
/** @brief Parses candidate C statement `toks[st_s..st_semi]`.
 * @param[in] toks Base token array.
 * @param[in] sem_env Active semantic scope environment.
 * @param[in] cur_sc Enclosing lexical scope for typedef vs variable.
 * @param[in] st_s Inclusive start token index of statement.
 * @param[in] st_semi Index of terminating `;` token.
 * @param[out] out_is_decl Set to 1 if `toks[st_s..st_semi]` is a.
 * @param[out] out_is_ext_or_td Set to 1 if `typedef` or `extern`.
 * @param[out] out_base_ty Receives clean base type specifier string.
 * @param[in] base_ty_cap Capacity of `out_base_ty`.
 * @param[out] out_decls Output array of extracted variable declarators.
 * @param[in] max_decls Capacity of `out_decls`.
 * @param[out] out_num_decls Number of variable declarators written.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_parse_stmt_var_decls(
    const cdd_token_t *toks, const cdd_cst_scope_env_t *sem_env,
    const cdd_cst_scope_t *cur_sc, size_t st_s, size_t st_semi,
    int *out_is_decl, int *out_is_ext_or_td, char *out_base_ty,
    size_t base_ty_cap, struct msvc_local_var_decl_t *out_decls,
    size_t max_decls, size_t *out_num_decls);
/** @brief Alpha-renames inner local variables and parameters shadowing.
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in,out] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_alpha_rename_shadowed_vars(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, cdd_cst_scope_env_t *sem_env);
/** @brief Classifies a raw type string into scalar/pointer rank & signedness.
 * @param[in] scope Active lexical scope.
 * @param[in] raw_ty Raw type string from `sem_env` or `cdd_cst_eval_*`.
 * @param[out] out_info Populated scalar/pointer type classification.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t
msvc_classify_type_str(const cdd_cst_scope_t *scope, const char *raw_ty,
                       struct msvc_scalar_type_t *out_info);
/** @brief Macro-aware scalar/pointer classification of expression span.
 * @param[in] toks Base token array.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Active semantic scope environment.
 * @param[in] minfo Optional collected `#define` macro metadata (or NULL).
 * @param[in] es Inclusive start token index of expression.
 * @param[in] ee Exclusive end token index of expression.
 * @param[out] out_info Populated scalar/pointer type classification.
 * @param[out] out_is_const_nonneg Set to 1 if non-negative literal, 2 if
 * runtime `{0, 1}` boolean or bounded non-negative ternary, else 0.
 * @param[out] out_is_neg_lit Set to 1 if negative integer literal (`-1`).
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_eval_span_scalar_type_ex(
    const cdd_token_t *toks, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env,
    const struct msvc_tu_macro_info_t *minfo, size_t es, size_t ee,
    struct msvc_scalar_type_t *out_info, int *out_is_const_nonneg,
    int *out_is_neg_lit);
/** @brief Evaluates the scalar/pointer classification of expression span.
 * @param[in] toks Base token array.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Active semantic scope environment.
 * @param[in] es Inclusive start token index of expression.
 * @param[in] ee Exclusive end token index of expression.
 * @param[out] out_info Populated scalar/pointer type classification.
 * @param[out] out_is_const_nonneg Set to 1 if non-negative literal, 2 if
 * runtime `{0, 1}` boolean or bounded non-negative ternary, else 0.
 * @param[out] out_is_neg_lit Set to 1 if negative integer literal (`-1`).
 * @return CDD_C_SUCCESS or error code. */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t msvc_eval_span_scalar_type(
    const cdd_token_t *toks, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env, size_t es, size_t ee,
    struct msvc_scalar_type_t *out_info, int *out_is_const_nonneg,
    int *out_is_neg_lit);
/** @brief Checks if `toks[idx]` terminates a bitwise (`&`, `|`, `^`) or.
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] idx Token index to inspect.
 * @param[in] stop_rel Non-zero to also stop at `==`, `!=`, `<`, `>`.
 * @param[out] out_bnd Set to 1 if boundary token.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_is_expr_prec_bound(const cdd_token_t *toks,
                                                 size_t total, size_t idx,
                                                 int stop_rel, int *out_bnd);
/** @brief Rewrites unary `-u` on unsigned integer expressions.
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_rewrite_unsigned_unary_neg(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env);
/** @brief Collects `#define` macro metadata across `tree` and 1-hop headers.
 * @param[in] tree Owning CST tree.
 * @param[in] config Optional transformation configuration.
 * @param[out] out_info Populated `#define` macro table.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_collect_tu_macro_defs(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    struct msvc_tu_macro_info_t *out_info);
/** @brief Eliminates `C4018` / `C4389` / `-Wsign-compare` signed/unsigned.
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] minfo Optional collected `#define` macro metadata (or NULL).
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_fix_signed_unsigned_comparisons(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env,
    const struct msvc_tu_macro_info_t *minfo);
/** @brief Inserts explicit `(TargetType)(expr)` casts on narrowing scalar.
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] minfo Optional collected `#define` macro metadata (or NULL).
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_cast_narrowing_conversions(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env,
    const struct msvc_tu_macro_info_t *minfo);
/** @brief Silences unreferenced named formal parameters (`C4100`).
 * @param[in,out] tree Owning CST tree.
 * @param[in] config Optional transformation configuration, or NULL.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] minfo Optional collected `#define` macro metadata (or NULL).
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_silence_unused_params(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns,
    const cdd_cst_scope_env_t *sem_env,
    const struct msvc_tu_macro_info_t *minfo);
/** @brief Executes Section 7.6 `/W4 /WX` & `-w4 -wx -we` warning-clean.
 * @param[in,out] tree Owning CST tree.
 * @param[in] config Active transformation configuration.
 * @param[in] do_llp64 Non-zero if `--llp64-safe` or.
 * @param[in,out] sem_env Semantic scope environment.
 * @param[in] fn_ranges Dynamic array of indexed function spans.
 * @param[in] num_fns Number of indexed functions.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_run_w4_clean_passes(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config, int do_llp64,
    cdd_cst_scope_env_t *sem_env, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns);
/** @brief Injects an idempotent PE/COFF.
 * @param[in,out] tree Owning CST tree.
 * @param[in] config Active transformation configuration.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_annotate_dll_extern_data(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config);
/** @brief Pre-scans Toybox `GLOBALS(...)`, `#define` LLP64 pointer casts.
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] ctx Shared extended-pass state.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_ext_prescan_llp64_globals_and_structs(
    cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx);
/** @brief Applies Windows SDK macro/typedef collision `#undef` and.
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] ctx Shared extended-pass state.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_ext_apply_win_sdk_collisions(
    cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx);
/** @brief Lowers `std* = fdopen(...)`, LLP64 `(long)`/`(unsigned long)`.
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] ctx Shared extended-pass state.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_ext_rewrite_casts_bsd_and_timep(
    cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx);
/** @brief Collects `(void *)` / `labs` / ternary pointer taint, propagates.
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] ctx Shared extended-pass state.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_ext_collect_void_ptr_and_field_taint(
    cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx);
/** @brief Rewrites LLP64 `printf`/`sscanf` `%ld`/`%lu`/`%lx` and.
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] ctx Shared extended-pass state.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_ext_rewrite_llp64_formats(
    cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx);
/** @brief Widens forward `static` `[unsigned] long *` prototypes and.
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] ctx Shared extended-pass state.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_ext_promote_tainted_decls(
    cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx);
/** @brief Lowers self-initializers, stack `struct` zero-init, `_Atomic`.
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] ctx Shared extended-pass state.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t msvc_ext_apply_array_and_struct_hygiene(
    cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx);
/** @brief Prepends `stdint.h`, `__AWM_FMT64`, and BSD/timep shims onto token 0.
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] ctx Shared extended-pass state.
 * @return CDD_C_SUCCESS or error code. */
NO_DISCARD cdd_c_error_t
msvc_ext_inject_awm_preamble(cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_match_raw_posix_sym`. */
#define msvc_match_raw_posix_sym(s, len, out_idx)                              \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_match_raw_posix_sym((s), (len), (out_idx)))
/** @brief Callsite-tracking wrapper for `msvc_is_c_ident_tok`. */
#define msvc_is_c_ident_tok(tok, out_is_id)                                    \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_is_c_ident_tok((tok), (out_is_id)))
/** @brief Callsite-tracking wrapper for `msvc_pp_brace_step`. */
#define msvc_pp_brace_step(st, tk)                                             \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__, msvc_pp_brace_step((st), (tk)))
/** @brief Callsite-tracking wrapper for `msvc_get_fn_id_at`. */
#define msvc_get_fn_id_at(fn_ranges, num_fns, tok_idx, out_fn_id)              \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      msvc_get_fn_id_at((fn_ranges), (num_fns), (tok_idx), (out_fn_id)))
/** @brief Callsite-tracking wrapper for `msvc_tok_in_words`. */
#define msvc_tok_in_words(tok, words, cnt, out_match)                          \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_tok_in_words((tok), (words), (cnt), (out_match)))
/** @brief Callsite-tracking wrapper for `msvc_parse_long_type_span`. */
#define msvc_parse_long_type_span(toks, tot, idx, s, e, uns, ll)               \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      msvc_parse_long_type_span((toks), (tot), (idx), (s), (e), (uns), (ll)))
/** @brief Callsite-tracking wrapper for `msvc_vec_ensure_cap`. */
#define msvc_vec_ensure_cap(io_buf, count, io_cap, elem_sz)                    \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_vec_ensure_cap((io_buf), (count), (io_cap), (elem_sz)))
/** @brief Callsite-tracking wrapper for `msvc_is_c_type_kw`. */
#define msvc_is_c_type_kw(tok, out_is_kw)                                      \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_is_c_type_kw((tok), (out_is_kw)))
/** @brief Callsite-tracking wrapper for `msvc_slice_tokens`. */
#define msvc_slice_tokens(toks, s, e_excl, buf, cap)                           \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_slice_tokens((toks), (s), (e_excl), (buf), (cap)))
/** @brief Callsite-tracking wrapper for `msvc_find_scope_for_token`. */
#define msvc_find_scope_for_token(sc, tok, best_scope)                         \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_find_scope_for_token((sc), (tok), (best_scope)))
/** @brief Callsite-tracking wrapper for `msvc_is_non_decl_stmt_kw`. */
#define msvc_is_non_decl_stmt_kw(tok, out_ctrl)                                \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_is_non_decl_stmt_kw((tok), (out_ctrl)))
/** @brief Callsite-tracking wrapper for `msvc_is_decl_starter_kw`. */
#define msvc_is_decl_starter_kw(tok, out_is_ds)                                \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_is_decl_starter_kw((tok), (out_is_ds)))
/** @brief Callsite-tracking wrapper for `msvc_is_unary_amp`. */
#define msvc_is_unary_amp(toks, amp_idx, sem_env, out_is_unary)                \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      msvc_is_unary_amp((toks), (amp_idx), (sem_env), (out_is_unary)))
/** @brief Callsite-tracking wrapper for `msvc_str_icontains`. */
#define msvc_str_icontains(hay, hay_len, needle, out_found)                    \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_str_icontains((hay), (hay_len), (needle), (out_found)))
/** @brief Callsite-tracking wrapper for `msvc_unwrap_outer_parens`. */
#define msvc_unwrap_outer_parens(toks, io_s, io_e)                             \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_unwrap_outer_parens((toks), (io_s), (io_e)))
/** @brief Callsite-tracking wrapper for `msvc_tok_contains_str`. */
#define msvc_tok_contains_str(tok, sub, out_has)                               \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_tok_contains_str((tok), (sub), (out_has)))
/** @brief Callsite-tracking wrapper for `msvc_append_word_buf`. */
#define msvc_append_word_buf(buf, cap, io_pos, word, wlen)                     \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_append_word_buf((buf), (cap), (io_pos), (word), (wlen)))
/** @brief Callsite-tracking wrapper for `msvc_lookup_exact_sym`. */
#define msvc_lookup_exact_sym(scope, name, expected_kind, out_sym)             \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      msvc_lookup_exact_sym((scope), (name), (expected_kind), (out_sym)))
/** @brief Callsite-tracking wrapper for `msvc_find_for_header_semis`. */
#define msvc_find_for_header_semis(toks, ft, lim, lp, rp, s1, s2)              \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      msvc_find_for_header_semis((toks), (ft), (lim), (lp), (rp), (s1), (s2)))
/** @brief Callsite-tracking wrapper for `msvc_extract_fn_param_decls`. */
#define msvc_extract_fn_param_decls(toks, sem, fn, out_p, max_p, out_n)        \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_extract_fn_param_decls((toks), (sem), (fn), (out_p),      \
                                            (max_p), (out_n)))
/** @brief Callsite-tracking wrapper for `msvc_classify_type_str`. */
#define msvc_classify_type_str(scope, raw_ty, out_info)                        \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_classify_type_str((scope), (raw_ty), (out_info)))
/** @brief Callsite-tracking wrapper for `msvc_eval_span_scalar_type_ex`. */
#define msvc_eval_span_scalar_type_ex(toks, fn_r, nf, sem, minfo, es, ee, oi,  \
                                      ocn, onl)                                \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_eval_span_scalar_type_ex((toks), (fn_r), (nf), (sem),     \
                                              (minfo), (es), (ee), (oi),       \
                                              (ocn), (onl)))
/** @brief Callsite-tracking wrapper for `msvc_eval_span_scalar_type`. */
#define msvc_eval_span_scalar_type(toks, fn_r, nf, sem, es, ee, oi, ocn, onl)  \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_eval_span_scalar_type((toks), (fn_r), (nf), (sem), (es),  \
                                           (ee), (oi), (ocn), (onl)))
/** @brief Callsite-tracking wrapper for `msvc_scan_cast_operand_end`. */
#define msvc_scan_cast_operand_end(toks, total, start_idx, out_end)            \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      msvc_scan_cast_operand_end((toks), (total), (start_idx), (out_end)))
/** @brief Callsite-tracking wrapper for `msvc_is_ptr_cast_rparen`. */
#define msvc_is_ptr_cast_rparen(toks, rp_idx, out_is_pcast, out_lp_idx)        \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      msvc_is_ptr_cast_rparen((toks), (rp_idx), (out_is_pcast), (out_lp_idx)))
/** @brief Callsite-tracking wrapper for `msvc_classify_decl_int_width`. */
#define msvc_classify_decl_int_width(toks, ss, se, ident, fn_ret, out_kind)    \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_classify_decl_int_width((toks), (ss), (se), (ident),      \
                                             (fn_ret), (out_kind)))
/** @brief Callsite-tracking wrapper for `msvc_lookup_var_int_width`. */
#define msvc_lookup_var_int_width(toks, fn_r, nf, tok_idx, ident, out_kind)    \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_lookup_var_int_width((toks), (fn_r), (nf), (tok_idx),     \
                                          (ident), (out_kind)))
#endif
#ifdef __cplusplus
}
#endif /* __cplusplus */
#endif /* CDD_TRANSFORMERS_MSVC_PORT_INTERNAL_H */
