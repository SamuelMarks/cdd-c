/**
 * @file gnu_standardizer_types_internal.h
 * @brief Internal declarations shared across GNU type, macro, attribute,
 * noreturn, and typeof standardization units.
 */

#ifndef CDD_TRANSFORMERS_GNU_STANDARDIZER_TYPES_INTERNAL_H
#define CDD_TRANSFORMERS_GNU_STANDARDIZER_TYPES_INTERNAL_H

/* clang-format off */
#include "gnu_standardizer_internal.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Summary of the declaration enclosing an attribute token.
 */
struct gnu_decl_attr_info_t {
  size_t full_decl_idx; /**< Earliest declaration token across `#if` lines */
  size_t real_decl_idx; /**< First real declaration token index */
  size_t struct_kw_idx; /**< Index of `struct`/`union` token or `(size_t)-1` */
  size_t fn_name_idx;   /**< Index of function identifier when `is_fn_decl` */
  size_t fn_lparen_idx; /**< Index of function param `(` when `is_fn_decl` */
  size_t fn_rparen_idx; /**< Index of function param `)` when `is_fn_decl` */
  size_t end_idx;       /**< Index of terminating `;` or function `{` */
  int is_typedef;       /**< 1 if declaration contains `typedef` */
  int is_fn_decl;       /**< 1 if declaration is a function proto/definition */
  int is_void_fn;       /**< 1 if `is_fn_decl` with non-pointer `void` ret */
  int has_ptr_ret;      /**< 1 if `is_fn_decl` with pointer `*` return type */
  int has_fn_body;      /**< 1 if `is_fn_decl` ending at `{` definition body */
  int is_tag_only_agg;  /**< 1 if `struct`/`union` definition without var */
};

/**
 * @brief Tracked `noreturn` function entry for TU-wide control-flow hygiene.
 */
struct gnu_nr_fn_t {
  char name[96];       /**< Function identifier */
  int is_void_ret;     /**< 1 if declared with void return type */
  int has_active_attr; /**< 1 if target compiler sees active noreturn */
};

/**
 * @brief Dynamically grown table of tracked `noreturn` functions.
 */
struct gnu_nr_table_t {
  struct gnu_nr_fn_t *items; /**< Heap array of tracked noreturn functions */
  size_t count;              /**< Active entry count */
  size_t cap;                /**< Allocated capacity */
};

/**
 * @brief Evaluates an alignment argument token slice (integer literal,
 * `sizeof(...)`, or `#define` macro constant/arithmetic expression) into a
 * positive byte alignment value when statically known.
 *
 * @param[in] tree Optional CST tree for `#define` resolution.
 * @param[in] cfg Optional transform configuration for `-I` `#define` lookup.
 * @param[in] tokens Contiguous token slice inside `aligned(...)`.
 * @param[in] count Number of tokens in `tokens`.
 * @param[in] is_msvc Non-zero when targeting 64-bit LLP64 MSVC.
 * @param[out] out_align Receives evaluated alignment (>0) or 0 if unresolved.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_eval_align_tokens(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *cfg,
    const cdd_token_t *tokens, size_t count, int is_msvc,
    unsigned long *out_align);

/**
 * @brief Checks whether any trivia node in `tr` contains a newline character.
 *
 * @param[in] tr Trivia linked list head.
 * @param[out] out_has_nl Receives 1 if a newline is present, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t gnu_trivia_has_newline(const cdd_trivia_t *tr,
                                                int *out_has_nl);

/**
 * @brief Checks whether `tok` is immediately preceded by a preprocessor
 * directive token with no intervening newline.
 *
 * @param[in] tree CST tree.
 * @param[in] tok Target token.
 * @param[out] out_needs_nl Receives 1 if a leading newline must be inserted
 * before `tok`, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t gnu_needs_newline_after_prev_preproc(
    const cdd_cst_tree_t *tree, const cdd_token_t *tok, int *out_needs_nl);

/**
 * @brief Checks whether `tk` is a preprocessor directive token (`#...`).
 *
 * @param[in] tk Token to inspect.
 * @param[out] out_is_pp Receives 1 if `tk` is a preprocessor directive token, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t gnu_is_preproc_tok(const cdd_token_t *tk,
                                            int *out_is_pp);

/**
 * @brief Inspects the declaration starting at or after `decl_idx` to classify
 * `typedef`, `struct`/`union`, function declarations, and `void` return types.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total number of base tokens.
 * @param[in] decl_idx Candidate start token index.
 * @param[out] out_info Populated declaration classification structure.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t
gnu_inspect_decl_context(const cdd_token_t *toks, size_t total, size_t decl_idx,
                         struct gnu_decl_attr_info_t *out_info);

/**
 * @brief Rewrites `unsigned` / `unsigned int` bitfield members to `unsigned
 * char` on MSVC when a packed `struct` consists solely of `unsigned` bitfields
 * whose total bit width is `<= 8` (`sizeof(S) == 1`).
 *
 * @param[in,out] tree CST tree.
 * @param[in] decl_idx Start token index of struct declaration.
 * @param[in] semi_idx End `;` token index of struct declaration.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_rewrite_msvc_packed_bitfields(cdd_cst_tree_t *tree,
                                                           size_t decl_idx,
                                                           size_t semi_idx);

/**
 * @brief Strips optional leading and trailing `__` from a GNU attribute name.
 *
 * @param[in] s Raw attribute identifier bytes.
 * @param[in] len Byte length.
 * @param[out] out Normalized name buffer.
 * @param[in] cap Buffer capacity.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t gnu_norm_attr_name(const uint8_t *s, size_t len,
                                            char *out, size_t cap);

/**
 * @brief Finds the first token of the declaration containing `attr_idx`
 * (stepping backward across balanced `{ ... }` struct bodies and `(...)`
 * parameter lists).
 *
 * @param[in] toks Base token array.
 * @param[in] attr_idx Index of `__attribute__` token.
 * @param[out] out_decl_idx Receives index of declaration start token.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t gnu_find_decl_start(const cdd_token_t *toks,
                                             size_t attr_idx,
                                             size_t *out_decl_idx);

/**
 * @brief Prepends `prefix` onto `tok`'s text in `tree`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] prefix Null-terminated prefix string.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_prepend_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
                                         const char *prefix);

/**
 * @brief Appends `suffix` onto `tok`'s text in `tree`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] suffix Null-terminated suffix string.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_append_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
                                        const char *suffix);

/**
 * @brief Injects SAL `_Printf_format_string_ ` before 1-based parameter
 * `fmt_idx` of the function declaration starting at `decl_idx`.
 *
 * @param[in,out] tree CST tree.
 * @param[in] decl_idx Start token index of function declaration.
 * @param[in] attr_end End token index of attribute.
 * @param[in] fmt_idx 1-based parameter index of format string.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_inject_printf_sal(cdd_cst_tree_t *tree,
                                               size_t decl_idx, size_t attr_end,
                                               int fmt_idx);

/**
 * @brief Appends MSVC `.CRT$XCU` initializer registration after a `constructor`
 * or `destructor` function declaration/definition.
 *
 * @param[in,out] tree CST tree.
 * @param[in] decl_idx Start token index of function.
 * @param[in] attr_end End token index of `__attribute__((...))`.
 * @param[in] is_dtor Non-zero for `destructor`, 0 for `constructor`.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_emit_msvc_crt_xcu(cdd_cst_tree_t *tree,
                                               size_t decl_idx, size_t attr_end,
                                               int is_dtor);

/**
 * @brief Splices backslash-newlines and strips comments from raw `#define` text
 * while preserving string and character literals.
 *
 * @param[in] raw Raw `#define` bytes.
 * @param[in] len Byte length of `raw`.
 * @param[out] out_clean Receives heap-allocated cleaned string.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_clean_define_text(const uint8_t *raw, size_t len,
                                               char **out_clean);

/**
 * @brief Expands function-like macro call sites for strict ISO C89 / OpenWatcom
 * without pointer subtraction, supporting multi-argument macros, `##` token
 * pasting, declarator protection, and CST re-synchronization.
 *
 * @param[in,out] tree CST tree.
 * @param[out] out_did_expand Set to 1 if any macro call site was expanded.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_expand_c89_macros(cdd_cst_tree_t *tree,
                                               int *out_did_expand);

/**
 * @brief Appends `s[0..slen)` to `buf[0..cap)` at `*io_w` with an optional
 * leading space (when `sep_sp != 0 && *io_w > 0`), truncating safely at
 * `cap - 1`.
 *
 * @param[in,out] buf Destination character buffer.
 * @param[in] cap Total byte capacity of `buf`.
 * @param[in,out] io_w Current write cursor in `buf`.
 * @param[in] sep_sp Non-zero to insert `' '` when `*io_w > 0`.
 * @param[in] s Source bytes to append.
 * @param[in] slen Number of bytes from `s` to append.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t gnu_buf_cat_len(char *buf, size_t cap, size_t *io_w,
                                         int sep_sp, const char *s,
                                         size_t slen);

/**
 * @brief Registers or updates a `noreturn` function in `tbl`.
 *
 * @param[in,out] tbl Dynamic noreturn symbol table.
 * @param[in] name Function identifier bytes.
 * @param[in] nlen Byte length of `name`.
 * @param[in] is_void_ret Non-zero if return type is `void`.
 * @param[in] has_active_attr Non-zero if active `noreturn` is emitted.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_nr_add(struct gnu_nr_table_t *tbl,
                                    const char *name, size_t nlen,
                                    int is_void_ret, int has_active_attr);

/**
 * @brief Collects `noreturn` prototypes from headers included by `tree` across
 * `tree->source_dir` and `cfg->include_dirs` (up to 2 hops).
 *
 * @param[in] tree CST tree.
 * @param[in] cfg Optional transform configuration.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] active_void Non-zero if void noreturn is active on target.
 * @param[in] active_nonvoid Non-zero if non-void noreturn is active on target.
 * @param[in,out] tbl Noreturn table to populate.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_collect_included_noreturns(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *cfg, int is_msvc,
    int active_void, int active_nonvoid, struct gnu_nr_table_t *tbl);

/**
 * @brief Normalizes standalone `_Noreturn` tokens (ensuring postfix `_Noreturn`
 * is always moved to leading declaration-specifier position and `C4646` is
 * avoided on non-`void` MSVC functions) and synthesizes guarded fallback
 * `__assume(0);` / `return (T)0;` after terminal calls to tracked `noreturn`
 * functions inside non-`void` callers.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_iso_c89 Non-zero when targeting strict C89 / OpenWatcom.
 * @param[in] is_iso_c99 Non-zero when targeting ISO C99.
 * @param[in] with_awm Non-zero when `--with-auto-win-msvc` is active.
 * @param[in,out] tbl Tracked `noreturn` function table.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_normalize_noreturn_and_callers(
    cdd_cst_tree_t *tree, int is_msvc, int is_iso_c89, int is_iso_c99,
    int with_awm, struct gnu_nr_table_t *tbl);

/**
 * @brief Lowers `__attribute__((weak))` and `__attribute__((weak, alias(...)))`
 * across PE/COFF MSVC (`/alternatename:` + `__cdd_weak_default_*` /
 * `__declspec(selectany)` sentinel), `iso-c99`/`iso-c11` (`#if
 * defined(__GNUC__)` guards), and `iso-c89` / `watcom`.
 *
 * @param[in,out] tree CST tree.
 * @param[in] dinfo Enclosing declaration classification.
 * @param[in] decl_idx Declaration start token index.
 * @param[in] attr_s Start token index of `__attribute__`.
 * @param[in] attr_e End `)` token index of `__attribute__((...))`.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / Watcom.
 * @param[in] has_weak Non-zero if `weak` was present.
 * @param[in] has_noinline Non-zero if `noinline` was also in the attribute
 * list.
 * @param[in] alias_target Optional `alias("...")` target symbol (`""` if none).
 * @param[in,out] io_emitted_weak_helper Set to 1 once `__cdd_weak_present` is
 * injected in `tree`.
 * @param[out] out_inline_repl Receives inline token replacement string.
 * @param[in] repl_cap Capacity of `out_inline_repl`.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_apply_weak_or_alias(
    cdd_cst_tree_t *tree, const struct gnu_decl_attr_info_t *dinfo,
    size_t decl_idx, size_t attr_s, size_t attr_e, int is_msvc, int is_iso_c89,
    int has_weak, int has_noinline, const char *alias_target,
    int *io_emitted_weak_helper, char *out_inline_repl, size_t repl_cap);

/**
 * @brief Lowers `__attribute__((ifunc("resolver_fn")))` (`valkey/src/util.c`
 * `string2ll`) into a lazy caching C89 dispatch wrapper calling `resolver_fn()`
 * on non-ELF targets (`is_msvc`, Watcom, Mach-O, C89) and `#if
 * defined(__ELF__)` guarded fallback on `iso-c99` / `iso-c11`.
 *
 * @param[in,out] tree CST tree.
 * @param[in] dinfo Enclosing function prototype classification.
 * @param[in] decl_idx Start token index of function prototype.
 * @param[in] attr_s Start token index of `__attribute__`.
 * @param[in] attr_e End `)` token index of `__attribute__((...))`.
 * @param[in] resolver_fn Unquoted resolver function identifier.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / Watcom.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_apply_ifunc_wrapper(
    cdd_cst_tree_t *tree, const struct gnu_decl_attr_info_t *dinfo,
    size_t decl_idx, size_t attr_s, size_t attr_e, const char *resolver_fn,
    int is_msvc, int is_iso_c89);

/**
 * @brief Lowers `__attribute__((vector_size(N)))` (`valkey/src/crccombine.h:6`
 * `typedef unsigned long long v2uq`) on MSVC / C89 to an `N`-byte aligned array
 * or union SIMD type instead of stripping to an 8-byte scalar.
 *
 * @param[in,out] tree CST tree.
 * @param[in] dinfo Enclosing declaration classification.
 * @param[in] decl_idx Start token index of declaration.
 * @param[in] attr_s Start token index of `__attribute__`.
 * @param[in] attr_e End `)` token index of `__attribute__((...))`.
 * @param[in] sz_expr Byte-size expression inside `vector_size(...)`.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / Watcom.
 * @param[in] is_iso_c11 Non-zero when targeting explicit
 * `--target-msvc=iso-c11`.
 * @param[out] out_handled Receives 1 if rewritten completely in-place.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_apply_vector_size(
    cdd_cst_tree_t *tree, const struct gnu_decl_attr_info_t *dinfo,
    size_t decl_idx, size_t attr_s, size_t attr_e, const char *sz_expr,
    int is_msvc, int is_iso_c89, int is_iso_c11, int *out_handled);

/**
 * @brief Lifts unnamed `struct { ... }` / `union { ... }` definitions inside
 * `sizeof(...)`, `_Alignof(...)`, or `__alignof__(...)` (both inside `#define`
 * directives like `dash/src/memalloc.h:76` `SHELL_ALIGN` and in C expressions)
 * to deduplicated file-scope `#ifndef __CDD_SIZEOF_TYPE_<HASH>` tag
 * declarations, eliminating MSVC `warning C4116`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / Watcom.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_lift_sizeof_anon_aggregates(cdd_cst_tree_t *tree,
                                                         int is_msvc,
                                                         int is_iso_c89);

/**
 * @brief Lowers C99/C11/GNU keywords (`__restrict__`, `restrict`, `inline`,
 * `__inline__`, `_Noreturn`, `__attribute__((...))`, `__extension__`) and
 * `#define uninitialized_var(x) x = x` inside `#define` macro replacement
 * bodies while preserving string literals, `#` stringification, and `##` paste,
 * and guards `#define inline ...` with `#undef inline`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] tok `CDD_TOKEN_PREPROC_DEFINE` token.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_legacy_msvc Non-zero when targeting legacy MSVC (`< 1928`).
 * @param[in] msvc_ver Configured `_MSC_VER`.
 * @param[in] is_watcom Non-zero when targeting OpenWatcom.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / OpenWatcom.
 * @param[in] is_iso_c99 Non-zero when targeting ISO C99.
 * @param[in] is_iso_c11 Non-zero when targeting ISO C11.
 * @param[out] out_self_init_mac Optional buffer receiving 1-arg self-init macro
 * name (e.g. `"uninitialized_var"`).
 * @param[in] self_init_cap Capacity of `out_self_init_mac`.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t gnu_lower_define_keywords(
    cdd_cst_tree_t *tree, cdd_token_t *tok, int is_msvc, int is_legacy_msvc,
    int msvc_ver, int is_watcom, int is_iso_c89, int is_iso_c99, int is_iso_c11,
    char *out_self_init_mac, size_t self_init_cap);

/**
 * @brief Resolves a `typeof(...)`, `__typeof__(...)`, or
 * `__typeof_unqual__(...)` specifier at `*io_i` in `tree->base_tokens`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] ctx_p Active GNU standardizer context.
 * @param[in,out] io_i Token cursor in `tree->base_tokens` (advanced past `)`).
 * @return CDD_C_SUCCESS on success or error code.
 */
NO_DISCARD cdd_c_error_t gnu_types_handle_typeof_tok(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *ctx_p, size_t *io_i);

/**
 * @brief Resolves a GNU `__auto_type` specifier at `i` in `tree->base_tokens`
 * by evaluating its initializer expression in lexical scope.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] ctx_p Active GNU standardizer context.
 * @param[in] i Token index of `__auto_type` in `tree->base_tokens`.
 * @return CDD_C_SUCCESS on success or error code.
 */
NO_DISCARD cdd_c_error_t gnu_types_handle_auto_type_tok(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *ctx_p, size_t i);

/**
 * @brief Lowers a GNU `__attribute__((...))` specifier starting at `*io_i` in
 * `tree->base_tokens` into target-appropriate `#pragma pack`, `__declspec`,
 * `_Alignas`, `_Noreturn`, SAL, `.CRT$XCU`, `weak`/`alias`, `ifunc`, or
 * `vector_size` constructs.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] ctx_p Active GNU standardizer context.
 * @param[in,out] nr_tbl TU-wide tracked `noreturn` symbol table.
 * @param[in,out] io_i Token cursor in `tree->base_tokens` (advanced past `))`).
 * @param[in] top_is_legacy_msvc Non-zero when targeting legacy MSVC (`< 1928`).
 * @param[in] top_msvc_ver Configured `_MSC_VER` (`0` for modern default).
 * @param[in] top_is_iso_c11 Non-zero when targeting ISO C11.
 * @param[in] top_with_awm Non-zero when `with_auto_win_msvc` is enabled.
 * @param[in,out] io_emitted_weak_helper Set to 1 once weak helper is injected.
 * @return CDD_C_SUCCESS on success or error code.
 */
NO_DISCARD cdd_c_error_t gnu_types_handle_attribute_tok(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *ctx_p,
    struct gnu_nr_table_t *nr_tbl, size_t *io_i, int top_is_legacy_msvc,
    int top_msvc_ver, int top_is_iso_c11, int top_with_awm,
    int *io_emitted_weak_helper);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* CDD_TRANSFORMERS_GNU_STANDARDIZER_TYPES_INTERNAL_H */
