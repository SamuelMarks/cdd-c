/**
 * @file c_lowering_desig_init.c
 * @brief C99 designated initializer and nested brace-group canonicalization
 * pass.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_legacy_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_desig_init.c`. */
#define C_LOW_FILE_SALT 0x23000
#endif

/* See c_lowering_legacy_internal.h for `c_low_is_zero_brace_init`
 * documentation. */
NO_DISCARD cdd_c_error_t(c_low_is_zero_brace_init)(const cdd_token_t *toks,
                                                   size_t s, size_t e_excl,
                                                   int *out_is_zero) {
  size_t k = 0;
  cdd_c_error_t rc;
  *out_is_zero = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_next_nz(toks, s + 1, e_excl - 1, &k);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (k + 1 < e_excl) {
    if (toks[k].kind != CDD_TOKEN_LBRACE && toks[k].kind != CDD_TOKEN_RBRACE &&
        toks[k].kind != CDD_TOKEN_COMMA &&
        !(toks[k].kind == CDD_TOKEN_NUMBER && toks[k].length == 1 &&
          toks[k].start[0] == '0')) {
      return CDD_C_SUCCESS;
    }
    rc = c_low_next_nz(toks, k + 1, e_excl - 1, &k);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  *out_is_zero = 1;
  return CDD_C_SUCCESS;
}

/* See c_lowering_legacy_internal.h for `c_low_is_single_brace_group`
 * documentation. */
NO_DISCARD cdd_c_error_t(c_low_is_single_brace_group)(const cdd_token_t *toks,
                                                      size_t vs, size_t ve,
                                                      int *out_is_grp) {
  size_t k;
  int bd = 0;
  *out_is_grp = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (vs + 2 > ve || toks[vs].kind != CDD_TOKEN_LBRACE ||
      toks[ve - 1].kind != CDD_TOKEN_RBRACE)
    return CDD_C_SUCCESS;
  for (k = vs;; k++) {
    if (toks[k].kind == CDD_TOKEN_LBRACE)
      bd++;
    else if (toks[k].kind == CDD_TOKEN_RBRACE) {
      bd--;
      if (bd == 0) {
        *out_is_grp = (k + 1 == ve) ? 1 : 0;
        break;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if brace group `toks[lb..rb]` has BOTH positional and
 * `.field =` designated elements at its OWN top brace level (`bd == 1`).
 *
 * @param[in] toks Token array.
 * @param[in] lb Opening `{` index.
 * @param[in] rb Matching `}` index.
 * @param[out] out_has_pos Set to 1 if a positional element exists at `bd == 1`.
 * @param[out] out_has_dot Set to 1 if a `.field` designator exists at
 * `bd == 1`.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
c_low_inspect_brace_level(const cdd_token_t *toks, size_t lb, size_t rb,
                          int *out_has_pos, int *out_has_dot);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_inspect_brace_level`. */
#define c_low_inspect_brace_level(toks, lb, rb, out_has_pos, out_has_dot)      \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_inspect_brace_level((toks), (lb), (rb), (out_has_pos),   \
                                          (out_has_dot)))
#endif

/* Checks if brace group `toks[lb..rb]` has both positional and designated
   elements at `bd == 1`. */
static NO_DISCARD
cdd_c_error_t(c_low_inspect_brace_level)(const cdd_token_t *toks, size_t lb,
                                         size_t rb, int *out_has_pos,
                                         int *out_has_dot) {
  size_t k = 0;
  int bd = 1, pd = 0;
  int at_start = 1;
  cdd_c_error_t rc;
  *out_has_pos = 0;
  *out_has_dot = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_next_code_tok(toks, lb + 1, rb, &k);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (k < rb) {
    const cdd_token_t *tk = &toks[k];
    if (bd == 1 && pd == 0) {
      if (tk->kind == CDD_TOKEN_COMMA) {
        at_start = 1;
      } else if (at_start) {
        int next_id = 0;
        if (tk->kind == CDD_TOKEN_DOT) {
          rc = c_low_is_ident_tok(&toks[k + 1], &next_id);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (next_id && (toks[k + 2].kind == CDD_TOKEN_ASSIGN ||
                        toks[k + 2].kind == CDD_TOKEN_DOT ||
                        toks[k + 2].kind == CDD_TOKEN_LBRACKET)) {
          *out_has_dot = 1;
        } else if (tk->kind != CDD_TOKEN_LBRACKET) {
          *out_has_pos = 1;
        }
        at_start = 0;
      }
    }
    if (tk->kind == CDD_TOKEN_LBRACE)
      bd++;
    else if (tk->kind == CDD_TOKEN_RBRACE)
      bd--;
    else
      pd += C_LOW_TOK_NEST_DELTA(tk->kind);
    rc = c_low_next_code_tok(toks, k + 1, rb, &k);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Formats the element or struct type string `ty_s` for an initializer
 * declaration from base specifiers `toks[ds..spec_e)`, pointer `*` tokens in
 * `toks[scan_from..id_idx)`, and any 2nd+ array dimensions up to `eq_idx`.
 *
 * @param[in] toks Base token array.
 * @param[in] ds Declaration start index.
 * @param[in] spec_e End of declaration specifiers.
 * @param[in] scan_from Start of current declarator.
 * @param[in] id_idx Declared variable identifier index.
 * @param[in] eq_idx Assignment `=` token index.
 * @param[in] is_array_decl 1 if declarator has `[...]` dimensions.
 * @param[out] ty_s Destination type string buffer.
 * @param[in] ty_cap Capacity of `ty_s`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_build_decl_elem_type(const cdd_token_t *toks, size_t ds, size_t spec_e,
                           size_t scan_from, size_t id_idx, size_t eq_idx,
                           int is_array_decl, char *ty_s, size_t ty_cap) {
  struct c_low_strbuf_t tysb;
  char *bs = NULL;
  size_t k;
  cdd_c_error_t rc;

  memset(&tysb, 0, sizeof(tysb));
  rc = c_low_slice_text_dup(toks, ds, spec_e, &bs);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_sb_append(&tysb, bs);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(bs);
    return cdd_c_keep_err(rc, c_low_sb_free(&tysb));
  }
  C_CDD_FREE(bs);
  for (k = scan_from; k < id_idx; k++) {
    if (toks[k].kind == CDD_TOKEN_STAR) {
      rc = c_low_sb_append(&tysb, " *");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&tysb));
      }
    }
  }
  if (is_array_decl) {
    /* Append any 2nd+ array dimensions (`int m[][2]` -> `int[2]`) */
    size_t md = 0;
    size_t fk;
    rc = c_low_find_matching_delim(toks, id_idx + 1, eq_idx, &md);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&tysb));
    }
    fk = md + 1;
    if (fk < eq_idx) {
      char *rem_d = NULL;
      rc = c_low_slice_text_dup(toks, fk, eq_idx, &rem_d);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&tysb));
      }
      rc = c_low_sb_append(&tysb, rem_d);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(rem_d);
        return cdd_c_keep_err(rc, c_low_sb_free(&tysb));
      }
      C_CDD_FREE(rem_d);
    }
  }
  CDD_SNPRINTF(ty_s, ty_cap, "%s", tysb.data);
  return c_low_sb_free(&tysb);
}

/**
 * @brief Rewrites a `#define NAME(...) { .field = ... }` directive token in
 * place into C89 positional struct form `{ v0, v1, ... }` when `mac_body` is a
 * single designated struct brace group.
 *
 * @param[in,out] tree CST tree.
 * @param[in] ctx Lowering context.
 * @param[in] el_sym Struct/union tag symbol for the macro body.
 * @param[in] el_u 1 if `el_sym` is a `union`.
 * @param[in] mac_body Trimmed replacement body of the `#define`.
 * @param[in,out] dtok `#define` directive token in `tree->base_tokens`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_rewrite_desig_macro_def(
    cdd_cst_tree_t *tree, const struct c_lowering_ctx_t *ctx,
    const cdd_cst_symbol_t *el_sym, int el_u, const char *mac_body,
    cdd_token_t *dtok) {
  cdd_cst_tree_t *dtree = NULL;
  int is_d_grp = 0;
  char *dpos = NULL;
  cdd_c_error_t rc;

  rc = cdd_cst_parse(az_span_create_from_str(mac_body), &dtree);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_is_single_brace_group(dtree->base_tokens->tokens, 0,
                                   dtree->base_tokens->size, &is_d_grp);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(dtree));
  }
  if (!is_d_grp)
    return cdd_cst_tree_free(dtree);

  rc = c_low_build_positional_struct_init(ctx, NULL, el_sym, el_u,
                                          dtree->base_tokens->tokens, 1,
                                          dtree->base_tokens->size - 1, &dpos);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(dtree));
  }
  if (dpos != NULL) {
    const char *ds_raw = (const char *)dtok->start;
    const char *ob = memchr(ds_raw, '{', dtok->length);
    size_t hlen = (size_t)(ob - ds_raw);
    struct c_low_strbuf_t nd_sb;
    const char *p_dstr = NULL;
    memset(&nd_sb, 0, sizeof(nd_sb));
    rc = c_low_sb_append_len(&nd_sb, ds_raw, hlen);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(dpos);
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&nd_sb), cdd_cst_tree_free(dtree)));
    }
    rc = c_low_sb_append(&nd_sb, dpos);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(dpos);
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&nd_sb), cdd_cst_tree_free(dtree)));
    }
    C_CDD_FREE(dpos);
    rc = cdd_pool_string_safe(tree, nd_sb.data, &p_dstr);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&nd_sb), cdd_cst_tree_free(dtree)));
    }
    rc = replace_token_with_text(tree, dtok, dtok->kind, p_dstr, nd_sb.len);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&nd_sb), cdd_cst_tree_free(dtree)));
    }
    rc = c_low_sb_free(&nd_sb);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cst_tree_free(dtree));
    }
  }
  return cdd_cst_tree_free(dtree);
}

/**
 * @brief Formats and splices a C89 positional `{ v0, v1, ... }` array
 * initializer over `toks[lb..rb]` for file-scope or `static` `[idx] = val`
 * arrays.
 *
 * @param[in,out] tree CST tree.
 * @param[in] lb Opening `{` token index.
 * @param[in] rb Closing `}` token index.
 * @param[in] vals Sparse element value strings (`0 .. max_idx`).
 * @param[in] max_idx Highest populated element index.
 * @param[in] has_el_sym Non-zero if elements are struct/union aggregates.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_emit_static_pos_array(cdd_cst_tree_t *tree, size_t lb, size_t rb,
                            char *const *vals, int max_idx, int has_el_sym) {
  struct c_low_strbuf_t pos_sb;
  int ai;
  cdd_c_error_t rc;

  memset(&pos_sb, 0, sizeof(pos_sb));
  rc = c_low_sb_append(&pos_sb, "{ ");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&pos_sb));
  }
  for (ai = 0; ai <= max_idx; ai++) {
    const char *ev = (vals[ai] && vals[ai][0] != '\0')
                         ? vals[ai]
                         : (has_el_sym ? "{ 0 }" : "0");
    rc = c_low_sb_append_n(&pos_sb, 2, ev, ai < max_idx ? ", " : " }");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&pos_sb));
    }
  }
  rc = c_low_replace_span(tree, lb, rb, "");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&pos_sb));
  }
  rc = c_low_prepend_tok(tree, &tree->base_tokens->tokens[lb], pos_sb.data);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&pos_sb));
  }
  return c_low_sb_free(&pos_sb);
}

/**
 * @brief Splices post-declaration leaf assignments `post_sb` either onto
 * `toks[semi_idx]` (single declarator) or across a trailing `,` at `rb + 1`
 * (`"; <post_sb> <orig_specs> "`) so subsequent declarators in the same
 * statement observe the initialized aggregate in C99 left-to-right order.
 *
 * @param[in,out] tree CST tree.
 * @param[in] rb Closing `}` token index of the aggregate initializer.
 * @param[in] semi_idx Terminating `;` token index of the declaration.
 * @param[in] orig_specs Original `[ds..spec_e)` declaration specifiers (or NULL
 * when `toks[rb + 1]` is `;`).
 * @param[in] post_sb Synthesized leaf assignment statements.
 * @param[in,out] out_split_comma Set to 1 if a trailing `,` was split.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_emit_post_or_split_comma(
    cdd_cst_tree_t *tree, size_t rb, size_t semi_idx, const char *orig_specs,
    const struct c_low_strbuf_t *post_sb, int *out_split_comma) {
  cdd_c_error_t rc;
  if (tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_COMMA) {
    struct c_low_strbuf_t sp_sb;
    const char *pooled = NULL;
    memset(&sp_sb, 0, sizeof(sp_sb));
    rc = c_low_sb_append_n(
        &sp_sb, 4, ";", post_sb->len > 0 ? post_sb->data : "", " ", orig_specs);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    rc = c_low_sb_append(&sp_sb, " ");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    rc = cdd_pool_string_safe(tree, sp_sb.data, &pooled);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    rc = replace_token_with_text(tree, &tree->base_tokens->tokens[rb + 1],
                                 CDD_TOKEN_SEMICOLON, pooled, sp_sb.len);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    *out_split_comma = 1;
    return c_low_sb_free(&sp_sb);
  }
  if (post_sb->len > 0) {
    return c_low_append_tok(tree, &tree->base_tokens->tokens[semi_idx],
                            post_sb->data);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers a block-scope local array initializer `toks[lb..rb]` to
 * `= { 0 }` (inferring `[max_idx + 1]` for unsized `[]`) plus post-declaration
 * C89 leaf assignments after `semi_idx` (or splitting at `,` at `rb + 1`).
 *
 * @param[in,out] tree CST tree.
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab TU macro table.
 * @param[in] elem_ty Array element type string.
 * @param[in] var_nm Target array variable identifier.
 * @param[in] id_idx Variable identifier token index.
 * @param[in] eq_idx Assignment `=` token index.
 * @param[in] lb Opening `{` token index.
 * @param[in] rb Closing `}` token index.
 * @param[in] semi_idx Terminating `;` token index of the declaration.
 * @param[in] max_idx Highest element index observed.
 * @param[in] orig_specs Original `[ds..spec_e)` specifiers when splitting `,`.
 * @param[in,out] out_split_comma Set to 1 if a trailing `,` was split.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_apply_local_array_assigns(
    cdd_cst_tree_t *tree, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const char *elem_ty,
    const char *var_nm, size_t id_idx, size_t eq_idx, size_t lb, size_t rb,
    size_t semi_idx, int max_idx, const char *orig_specs,
    int *out_split_comma) {
  struct c_low_strbuf_t post_sb;
  cdd_c_error_t rc;

  memset(&post_sb, 0, sizeof(post_sb));
  rc = c_low_emit_agg_leaf_assigns(&post_sb, ctx, mac_tab, NULL, 0, elem_ty,
                                   var_nm, tree->base_tokens->tokens, lb + 1,
                                   rb, 1);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
  }
  if (id_idx + 2 < eq_idx &&
      tree->base_tokens->tokens[id_idx + 1].kind == CDD_TOKEN_LBRACKET &&
      tree->base_tokens->tokens[id_idx + 2].kind == CDD_TOKEN_RBRACKET) {
    char dim_s[32];
    CDD_SNPRINTF(dim_s, sizeof(dim_s), "[%d]", max_idx + 1);
    rc = c_low_replace_span(tree, id_idx + 1, id_idx + 2, dim_s);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
    }
  }
  rc = c_low_replace_span(tree, lb, rb, "{ 0 }");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
  }
  rc = c_low_emit_post_or_split_comma(tree, rb, semi_idx, orig_specs, &post_sb,
                                      out_split_comma);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
  }
  return c_low_sb_free(&post_sb);
}

/**
 * @brief Lowers a block-scope local struct/union initializer `toks[lb..rb]` to
 * `= { 0 }` plus post-declaration C89 leaf assignments after `semi_idx` (or
 * splitting at `,` at `rb + 1`).
 *
 * @param[in,out] tree CST tree.
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab TU macro table.
 * @param[in] agg_sym Optional struct/union tag symbol.
 * @param[in] is_uni 1 if `agg_sym` is a `union`.
 * @param[in] var_nm Target variable identifier.
 * @param[in] lb Opening `{` token index.
 * @param[in] rb Closing `}` token index.
 * @param[in] semi_idx Terminating `;` token index of the declaration.
 * @param[in] orig_specs Original `[ds..spec_e)` specifiers when splitting `,`.
 * @param[in,out] out_split_comma Set to 1 if a trailing `,` was split.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_apply_local_struct_assigns(
    cdd_cst_tree_t *tree, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const cdd_cst_symbol_t *agg_sym,
    int is_uni, const char *var_nm, size_t lb, size_t rb, size_t semi_idx,
    const char *orig_specs, int *out_split_comma) {
  struct c_low_strbuf_t post_sb;
  cdd_c_error_t rc;

  memset(&post_sb, 0, sizeof(post_sb));
  rc = c_low_emit_agg_leaf_assigns(&post_sb, ctx, mac_tab, agg_sym, is_uni,
                                   NULL, var_nm, tree->base_tokens->tokens,
                                   lb + 1, rb, 1);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
  }
  rc = c_low_replace_span(tree, lb, rb, "{ 0 }");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
  }
  rc = c_low_emit_post_or_split_comma(tree, rb, semi_idx, orig_specs, &post_sb,
                                      out_split_comma);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
  }
  return c_low_sb_free(&post_sb);
}

/**
 * @brief Strips top-level `const` qualifiers (west-const, east-const, and
 * post-`*` array-of-const-pointers) on a decomposed local aggregate declarator,
 * splitting a preceding `,` when `cur_decl_s > ds` so earlier declarators keep
 * their qualifiers intact.
 *
 * @param[in,out] tree CST tree.
 * @param[in] ds Declaration specifier start token index.
 * @param[in] spec_e Declaration specifier end token index.
 * @param[in] cur_decl_s Current declarator start token index (`> ds` after
 * `,`).
 * @param[in] id_idx Declarator identifier token index.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_strip_top_const_on_agg_decl(
    cdd_cst_tree_t *tree, size_t ds, size_t spec_e, size_t cur_decl_s,
    size_t id_idx) {
  size_t scan_from = (cur_decl_s > ds) ? cur_decl_s : spec_e;
  size_t k;
  int has_star = 0;
  size_t last_star = 0;
  size_t strip_s;
  cdd_c_error_t rc;

  for (k = scan_from; k < id_idx; k++) {
    if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_STAR) {
      has_star = 1;
      last_star = k;
    }
  }
  if (cur_decl_s > ds) {
    size_t p_nz = 0;
    struct c_low_strbuf_t sp_sb;
    const char *pooled = NULL;
    rc = c_low_prev_nz(tree->base_tokens->tokens, cur_decl_s, &p_nz);
    if (rc != CDD_C_SUCCESS)
      return rc;
    memset(&sp_sb, 0, sizeof(sp_sb));
    rc = c_low_sb_append(&sp_sb, ";");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    for (k = ds; k < spec_e; k++) {
      const cdd_token_t *kt = &tree->base_tokens->tokens[k];
      int is_c = 0;
      if (kt->length == 0)
        continue;
      if (!has_star) {
        rc = c_low_is_const_qual_tok(kt, &is_c);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
        }
        if (is_c)
          continue;
      }
      rc = c_low_sb_append(&sp_sb, " ");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
      }
      rc = c_low_sb_append_len(&sp_sb, (const char *)kt->start, kt->length);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
      }
    }
    rc = c_low_sb_append(&sp_sb, " ");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    rc = cdd_pool_string_safe(tree, sp_sb.data, &pooled);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    rc = replace_token_with_text(tree, &tree->base_tokens->tokens[p_nz - 1],
                                 CDD_TOKEN_SEMICOLON, pooled, sp_sb.len);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    rc = c_low_sb_free(&sp_sb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    strip_s = has_star ? (last_star + 1) : cur_decl_s;
  } else {
    strip_s = has_star ? (last_star + 1) : ds;
  }
  for (k = strip_s; k < id_idx; k++) {
    cdd_token_t *kt = &tree->base_tokens->tokens[k];
    int is_c = 0;
    rc = c_low_is_const_qual_tok(kt, &is_c);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_c) {
      rc = replace_token_with_text(tree, kt, kt->kind, "", 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/* See c_lowering_legacy_internal.h for `c_lower_designated_inits`
 * documentation. */
NO_DISCARD cdd_c_error_t c_lower_designated_inits(struct c_lowering_ctx_t *ctx,
                                                  int *out_mutated,
                                                  int *out_split_comma) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  int brace_d = 0;
  int only_mixed = !ctx->is_legacy_c89;
  cdd_c_error_t rc;

  *out_mutated = 0;
  *out_split_comma = 0;

  rc = c_low_collect_tu_macros_ctx(ctx, tree->base_tokens->tokens,
                                   tree->base_tokens->size,
                                   &ctx->tu_macro_store);
  if (rc != CDD_C_SUCCESS)
    return rc;
  ctx->active_tu_macros = &ctx->tu_macro_store;

  for (i = 0; i + 3 < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;
    ctx->active_tok_idx = i;
    if (t->kind == CDD_TOKEN_LBRACE) {
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      continue;
    }

    /* Match `= { ... }` declaration initializer */
    if (t->kind == CDD_TOKEN_ASSIGN &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LBRACE) {
      size_t lb = i + 1;
      size_t rb = lb + 1;
      int bd = 1;
      int pd = 0;
      int brd = 0;
      int has_dot_desig = 0;
      int has_arr_desig = 0;
      int has_macro_desig = 0;
      int has_top_pp = 0;
      int all_const = 1;
      int elem_start_stack[32];
      size_t semi_idx;

      elem_start_stack[1] = 1;
      for (; rb < tree->base_tokens->size; rb++) {
        cdd_token_t *rk = &tree->base_tokens->tokens[rb];
        int rk_pp = 0;
        if (rk->length == 0)
          continue;
        rc = c_low_is_pp_tok(rk, &rk_pp);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (rk_pp) {
          if (bd == 1)
            has_top_pp = 1;
          continue;
        }
        if (rk->kind == CDD_TOKEN_LBRACE) {
          elem_start_stack[bd & 31] = 0;
          bd++;
          elem_start_stack[bd & 31] = 1;
        } else if (rk->kind == CDD_TOKEN_RBRACE) {
          bd--;
          if (bd == 0)
            break;
        } else if (rk->kind == CDD_TOKEN_LPAREN) {
          if (pd == 0 && brd == 0)
            elem_start_stack[bd & 31] = 0;
          pd++;
        } else if (rk->kind == CDD_TOKEN_RPAREN) {
          pd--;
        } else if (rk->kind == CDD_TOKEN_LBRACKET) {
          if (bd == 1 && pd == 0 && brd == 0 && elem_start_stack[1]) {
            has_arr_desig = 1;
            elem_start_stack[1] = 0;
          }
          brd++;
        } else if (rk->kind == CDD_TOKEN_RBRACKET) {
          brd--;
        } else if (pd == 0 && brd == 0) {
          if (rk->kind == CDD_TOKEN_COMMA) {
            elem_start_stack[bd & 31] = 1;
          } else if (elem_start_stack[bd & 31]) {
            /* ONLY recognize `.field =` / `.field.sub =` / `.field[i] =` when
               `.` occurs at element start (`pd == 0 && brd == 0`), NEVER inside
               `createBoolConfig("x", server.always_show_logo)`! */
            int dot_des = 0;
            if (rk->kind == CDD_TOKEN_DOT && rb + 2 < tree->base_tokens->size) {
              int rb1_id = 0;
              rc = c_low_is_ident_tok(&tree->base_tokens->tokens[rb + 1],
                                      &rb1_id);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (rb1_id &&
                  (tree->base_tokens->tokens[rb + 2].kind == CDD_TOKEN_ASSIGN ||
                   tree->base_tokens->tokens[rb + 2].kind == CDD_TOKEN_DOT ||
                   tree->base_tokens->tokens[rb + 2].kind ==
                       CDD_TOKEN_LBRACKET)) {
                dot_des = 1;
              }
            }
            if (dot_des) {
              has_dot_desig = 1;
            } else if (!only_mixed) {
              int rk_id = 0;
              rc = c_low_is_ident_tok(rk, &rk_id);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (rk_id &&
                  tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_LPAREN) {
                const struct c_low_tu_macro_t *em = NULL;
                rc = c_low_find_macro(&ctx->tu_macro_store,
                                      (const char *)rk->start, rk->length, &em);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                if (em && em->is_func && em->body[0] == '{' &&
                    strstr(em->body, ".") != NULL &&
                    strstr(em->body, "=") != NULL) {
                  has_macro_desig = 1;
                }
              }
            }
            elem_start_stack[bd & 31] = 0;
          }
        }
      }

      if (rb + 1 >= tree->base_tokens->size)
        continue;
      if (tree->base_tokens->tokens[rb + 1].kind != CDD_TOKEN_SEMICOLON &&
          tree->base_tokens->tokens[rb + 1].kind != CDD_TOKEN_COMMA) {
        continue;
      }
      semi_idx = rb + 1;
      if (tree->base_tokens->tokens[semi_idx].kind == CDD_TOKEN_COMMA) {
        int spd = 0;
        while (semi_idx < tree->base_tokens->size) {
          int dlt =
              C_LOW_TOK_NEST_DELTA(tree->base_tokens->tokens[semi_idx].kind);
          if (dlt != 0)
            spd += dlt;
          else if (spd == 0 && tree->base_tokens->tokens[semi_idx].kind ==
                                   CDD_TOKEN_SEMICOLON)
            break;
          semi_idx++;
        }
        if (semi_idx >= tree->base_tokens->size)
          continue;
      }

      /* Locate declaration start, current declarator start (after `,`),
         variable name, array status, and element/struct type string */
      {
        size_t ds = i;
        size_t cur_decl_s = i;
        size_t spec_e;
        size_t id_idx = 0;
        int found_id = 0;
        int is_static_decl = 0;
        int is_array_decl = 0;
        int bpd = 0;
        char var_nm[128];
        char ty_s[160];

        while (ds > 0) {
          const cdd_token_t *dt = &tree->base_tokens->tokens[ds - 1];
          enum cdd_token_kind_t dk = dt->kind;
          if (dk == CDD_TOKEN_RPAREN || dk == CDD_TOKEN_RBRACKET)
            bpd++;
          else if (dk == CDD_TOKEN_RBRACE) {
            if (bpd > 0 || cur_decl_s < i) {
              bpd++;
            } else {
              size_t mlb = ds - 1;
              int mbd = 1;
              int mlb_agg = 0;
              while (mbd > 0) {
                mlb--;
                if (tree->base_tokens->tokens[mlb].kind == CDD_TOKEN_RBRACE)
                  mbd++;
                else if (tree->base_tokens->tokens[mlb].kind ==
                         CDD_TOKEN_LBRACE)
                  mbd--;
              }
              rc = c_low_lbrace_is_agg(tree->base_tokens->tokens, mlb, 1, NULL,
                                       &mlb_agg);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (!mlb_agg)
                break;
              bpd++;
            }
          } else if (dk == CDD_TOKEN_LPAREN || dk == CDD_TOKEN_LBRACE ||
                     dk == CDD_TOKEN_LBRACKET) {
            if (bpd == 0 && dk == CDD_TOKEN_LBRACE)
              break;
            if (bpd > 0)
              bpd--;
          } else if (bpd == 0) {
            int dt_pp = 0;
            if (dk == CDD_TOKEN_SEMICOLON)
              break;
            rc = c_low_is_pp_tok(dt, &dt_pp);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (dt_pp)
              break;
            if (dk == CDD_TOKEN_COMMA && cur_decl_s == i)
              cur_decl_s = ds;
          }
          ds--;
        }
        if (cur_decl_s == i)
          cur_decl_s = ds;

        /* Advance `spec_e` across declaration specifiers `[ds .. spec_e)` */
        spec_e = ds;
        for (;;) {
          const cdd_token_t *kt = &tree->base_tokens->tokens[spec_e];
          int stm = 0;
          if (kt->length == 0) {
            spec_e++;
            continue;
          }
          if (kt->length == 6 && memcmp(kt->start, "static", 6) == 0) {
            is_static_decl = 1;
            spec_e++;
            continue;
          }
          if (spec_e > ds) {
            int prev_tag = 0;
            rc = c_low_is_tag_kw(&tree->base_tokens->tokens[spec_e - 1],
                                 &prev_tag);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (prev_tag) {
              spec_e++;
              continue;
            }
          }
          rc = c_low_tok_is_type_starter(ctx, kt, &stm);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (!stm)
            break;
          if (tree->base_tokens->tokens[spec_e + 1].kind == CDD_TOKEN_ASSIGN ||
              tree->base_tokens->tokens[spec_e + 1].kind ==
                  CDD_TOKEN_LBRACKET) {
            break;
          }
          spec_e++;
        }

        {
          size_t k;
          size_t scan_from = (cur_decl_s > ds) ? cur_decl_s : spec_e;
          for (k = ds; k < spec_e; k++) {
            int eq_st = 0;
            rc = c_low_tok_eq(&tree->base_tokens->tokens[k], "static", &eq_st);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (eq_st)
              is_static_decl = 1;
          }
          for (k = scan_from; k < i; k++) {
            cdd_token_t *kt = &tree->base_tokens->tokens[k];
            int kt_id = 0;
            if (kt->kind == CDD_TOKEN_LBRACKET) {
              is_array_decl = 1;
              break;
            }
            rc = c_low_is_ident_tok(kt, &kt_id);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (kt_id) {
              int kt_cvr = 0;
              rc = c_low_is_cvr_qual_tok(kt, &kt_cvr);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (!kt_cvr) {
                id_idx = k;
                found_id = 1;
              }
            }
          }
        }
        if (!found_id ||
            tree->base_tokens->tokens[id_idx].length >= sizeof(var_nm) - 1) {
          i = rb + 1;
          continue;
        }
        memcpy(var_nm, tree->base_tokens->tokens[id_idx].start,
               tree->base_tokens->tokens[id_idx].length);
        var_nm[tree->base_tokens->tokens[id_idx].length] = '\0';

        rc = c_low_build_decl_elem_type(tree->base_tokens->tokens, ds, spec_e,
                                        (cur_decl_s > ds) ? cur_decl_s : spec_e,
                                        id_idx, i, is_array_decl, ty_s,
                                        sizeof(ty_s));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        /* Modern MSVC (`only_mixed == 1`): NEVER run Case A array-to-assignment
           lowering! Only lower struct `{ ... }` blocks that have BOTH
           positional and `.field =` designated items at the SAME struct brace
           level! */
        if (only_mixed) {
          if (is_array_decl) {
            cdd_cst_symbol_t *el_sym = NULL;
            int el_u = 0;
            int el_has_f = 0;
            rc = c_low_lookup_agg_sym(ctx, ty_s, &el_sym, &el_u);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = c_low_sym_has_fields(el_sym, &el_has_f);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (el_has_f && !el_u) {
              size_t ek = lb + 1;
              while (ek < rb) {
                size_t ee = 0;
                int is_sep = 0;
                int is_ek_grp = 0;
                rc = c_low_is_init_sep_or_pp(&tree->base_tokens->tokens[ek],
                                             &is_sep);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                if (is_sep) {
                  ek++;
                  continue;
                }
                rc = c_low_scan_init_item_end(tree->base_tokens->tokens, ek, rb,
                                              1, &ee);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = c_low_is_single_brace_group(tree->base_tokens->tokens, ek,
                                                 ee, &is_ek_grp);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                if (is_ek_grp) {
                  int sub_pos = 0, sub_dot = 0;
                  rc = c_low_inspect_brace_level(tree->base_tokens->tokens, ek,
                                                 ee - 1, &sub_pos, &sub_dot);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  if (sub_pos && sub_dot) {
                    char *pos_el = NULL;
                    rc = c_low_build_positional_struct_init(
                        ctx, &ctx->tu_macro_store, el_sym, el_u,
                        tree->base_tokens->tokens, ek + 1, ee - 1, &pos_el);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                    if (pos_el) {
                      rc = c_low_replace_span(tree, ek, ee - 1, pos_el);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(pos_el);
                        goto cleanup;
                      }
                      C_CDD_FREE(pos_el);
                    }
                  }
                }
                rc = c_low_step_past_comma(tree->base_tokens->tokens, ee, rb,
                                           &ek);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
              }
            }
            i = rb + 1;
            continue;
          } else {
            int top_pos = 0, top_dot = 0;
            rc = c_low_inspect_brace_level(tree->base_tokens->tokens, lb, rb,
                                           &top_pos, &top_dot);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (!(top_pos && top_dot)) {
              i = rb + 1;
              continue;
            }
          }
        }

        rc = c_low_is_const_init_expr(ctx, tree->base_tokens->tokens, lb + 1,
                                      rb, &all_const);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        /* Leave plain valid C89 positional initializers (all file-scope, all
           `static` declarations, and all constant local aggregates without
           designators) 100% UNTOUCHED! */
        if (!has_dot_desig && !has_arr_desig && !has_macro_desig &&
            (brace_d == 0 || is_static_decl || all_const)) {
          i = rb + 1;
          continue;
        }

        /* Case A: Array designated or non-constant local array initializer */
        if (has_arr_desig || is_array_decl) {
          if (brace_d == 0 || is_static_decl ||
              (has_top_pp && all_const && !has_arr_desig)) {
            cdd_cst_symbol_t *el_sym = NULL;
            int el_u = 0;
            int el_has_f = 0;
            rc = c_low_lookup_agg_sym(ctx, ty_s, &el_sym, &el_u);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = c_low_sym_has_fields(el_sym, &el_has_f);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;

            if (!has_arr_desig) {
              /* File/static array of designated struct elements (or macro
                 elements like `BC_LEX_KW_ENTRY(...)`): lower each designated
                 struct element IN PLACE so `#if`/`#ifdef`/`#endif`, comments,
                 and large tables (`commands.def`) are preserved verbatim! */
              if (el_has_f) {
                size_t ek = lb + 1;
                while (ek < rb) {
                  size_t ee = 0;
                  size_t vs = 0, ve = 0;
                  int is_sep = 0;
                  int is_vs_grp = 0;
                  rc = c_low_is_init_sep_or_pp(&tree->base_tokens->tokens[ek],
                                               &is_sep);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  if (is_sep) {
                    ek++;
                    continue;
                  }
                  rc = c_low_scan_init_item_end(tree->base_tokens->tokens, ek,
                                                rb, 1, &ee);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  rc = c_low_next_nz(tree->base_tokens->tokens, ek, ee, &vs);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  rc = c_low_prev_nz(tree->base_tokens->tokens, ee, &ve);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  rc = c_low_is_single_brace_group(tree->base_tokens->tokens,
                                                   vs, ve, &is_vs_grp);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  if (is_vs_grp) {
                    char *pos_el = NULL;
                    rc = c_low_build_positional_struct_init(
                        ctx, &ctx->tu_macro_store, el_sym, el_u,
                        tree->base_tokens->tokens, vs + 1, ve - 1, &pos_el);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                    if (pos_el) {
                      rc = c_low_replace_span(tree, vs, ve - 1, pos_el);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(pos_el);
                        goto cleanup;
                      }
                      C_CDD_FREE(pos_el);
                    }
                  } else {
                    int is_call_it = 0;
                    rc = c_low_is_whole_call_item(tree->base_tokens->tokens, vs,
                                                  ve, &is_call_it);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                    if (is_call_it) {
                      const struct c_low_tu_macro_t *em = NULL;
                      rc = c_low_find_macro(
                          &ctx->tu_macro_store,
                          (const char *)tree->base_tokens->tokens[vs].start,
                          tree->base_tokens->tokens[vs].length, &em);
                      if (rc != CDD_C_SUCCESS)
                        goto cleanup;
                      if (em && em->is_func && em->body[0] == '{' &&
                          strstr(em->body, ".") != NULL) {
                        char *pos_el = NULL;
                        rc = c_low_build_positional_struct_init(
                            ctx, &ctx->tu_macro_store, el_sym, el_u,
                            tree->base_tokens->tokens, vs, ve, &pos_el);
                        if (rc != CDD_C_SUCCESS)
                          goto cleanup;
                        if (pos_el) {
                          rc = c_low_replace_span(tree, vs, ve - 1, pos_el);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(pos_el);
                            goto cleanup;
                          }
                          C_CDD_FREE(pos_el);
                        }
                        if (em->def_tok_idx != (size_t)-1) {
                          cdd_token_t *dtok =
                              &tree->base_tokens->tokens[em->def_tok_idx];
                          if (memchr(dtok->start, '.', dtok->length) != NULL &&
                              strchr(em->body, '#') == NULL) {
                            rc = c_low_rewrite_desig_macro_def(
                                tree, ctx, el_sym, el_u, em->body, dtok);
                            if (rc != CDD_C_SUCCESS)
                              goto cleanup;
                          }
                        }
                      }
                    }
                  }
                  rc = c_low_step_past_comma(tree->base_tokens->tokens, ee, rb,
                                             &ek);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                }
              }
            } else {
              /* File/static `[idx] = val` array designators -> dynamic heap
                 positional array `{ v0, v1, ... }` (no fixed element cap!) */
              char **vals = NULL;
              size_t vcap = 0;
              int max_idx = -1;
              long cur_idx = 0;
              int valid_pos = 1;
              size_t ek = lb + 1;

              while (ek < rb) {
                size_t ee = 0;
                size_t val_s;
                int is_sep = 0;
                long lo_idx = cur_idx;
                long hi_idx = cur_idx;
                rc = c_low_is_init_sep_or_pp(&tree->base_tokens->tokens[ek],
                                             &is_sep);
                if (rc != CDD_C_SUCCESS)
                  goto val_arr_cleanup;
                if (is_sep) {
                  ek++;
                  continue;
                }
                rc = c_low_scan_init_item_end(tree->base_tokens->tokens, ek, rb,
                                              1, &ee);
                if (rc != CDD_C_SUCCESS)
                  goto val_arr_cleanup;
                val_s = ek;
                if (tree->base_tokens->tokens[ek].kind == CDD_TOKEN_LBRACKET) {
                  size_t rbk = 0;
                  size_t nx_eq = 0;
                  rc = c_low_find_matching_delim(tree->base_tokens->tokens, ek,
                                                 ee, &rbk);
                  if (rc != CDD_C_SUCCESS)
                    goto val_arr_cleanup;
                  rc = c_low_next_nz(tree->base_tokens->tokens, rbk + 1, ee,
                                     &nx_eq);
                  if (rc != CDD_C_SUCCESS)
                    goto val_arr_cleanup;
                  if (nx_eq < ee && tree->base_tokens->tokens[nx_eq].kind ==
                                        CDD_TOKEN_ASSIGN) {
                    const cdd_cst_scope_t *dsc = ctx->sem_env->global_scope;
                    size_t d3 = ek + 1;
                    int is_rng = 0;
                    int lo_ok = 0, hi_ok = 0;
                    rc = c_low_scope_at_tok(ctx, dsc, ek, &dsc);
                    if (rc != CDD_C_SUCCESS)
                      goto val_arr_cleanup;
                    rc = c_low_find_range_ellipsis(tree->base_tokens->tokens,
                                                   ek + 1, rbk, &d3, &is_rng);
                    if (rc != CDD_C_SUCCESS)
                      goto val_arr_cleanup;
                    if (is_rng) {
                      rc = c_low_eval_const_int_expr(
                          ctx, &ctx->tu_macro_store, dsc,
                          tree->base_tokens->tokens, ek + 1, d3, 0, &lo_idx,
                          &lo_ok);
                      if (rc != CDD_C_SUCCESS)
                        goto val_arr_cleanup;
                      rc = c_low_eval_const_int_expr(
                          ctx, &ctx->tu_macro_store, dsc,
                          tree->base_tokens->tokens, d3 + 3, rbk, 0, &hi_idx,
                          &hi_ok);
                      if (rc != CDD_C_SUCCESS)
                        goto val_arr_cleanup;
                    } else {
                      rc = c_low_eval_const_int_expr(
                          ctx, &ctx->tu_macro_store, dsc,
                          tree->base_tokens->tokens, ek + 1, rbk, 0, &lo_idx,
                          &lo_ok);
                      if (rc != CDD_C_SUCCESS)
                        goto val_arr_cleanup;
                      hi_idx = lo_idx;
                      hi_ok = lo_ok;
                    }
                    if (lo_ok && hi_ok && lo_idx >= 0 && lo_idx <= hi_idx) {
                      val_s = nx_eq + 1;
                    } else {
                      valid_pos = 0;
                    }
                  } else {
                    valid_pos = 0;
                  }
                }
                if (valid_pos && hi_idx <= 65536L) {
                  char *vdup = NULL;
                  long fill_i;
                  if ((size_t)hi_idx >= vcap) {
                    size_t ncap = vcap == 0 ? 32 : vcap * 2;
                    char **narr = NULL;
                    while (ncap <= (size_t)hi_idx)
                      ncap *= 2;
                    rc = gnu_malloc(ncap * sizeof(char *), (void **)&narr);
                    if (rc != CDD_C_SUCCESS)
                      goto val_arr_cleanup;
                    memset(narr, 0, ncap * sizeof(char *));
                    if (vcap > 0)
                      memcpy(narr, vals, vcap * sizeof(char *));
                    C_CDD_FREE(vals);
                    vals = narr;
                    vcap = ncap;
                  }
                  if (el_has_f) {
                    int is_val_grp = 0;
                    rc = c_low_is_single_brace_group(tree->base_tokens->tokens,
                                                     val_s, ee, &is_val_grp);
                    if (rc != CDD_C_SUCCESS)
                      goto val_arr_cleanup;
                    if (is_val_grp) {
                      rc = c_low_build_positional_struct_init(
                          ctx, &ctx->tu_macro_store, el_sym, el_u,
                          tree->base_tokens->tokens, val_s + 1, ee - 1, &vdup);
                      if (rc != CDD_C_SUCCESS)
                        goto val_arr_cleanup;
                    }
                  }
                  if (!vdup) {
                    rc = c_low_slice_text_dup(tree->base_tokens->tokens, val_s,
                                              ee, &vdup);
                    if (rc != CDD_C_SUCCESS)
                      goto val_arr_cleanup;
                  }
                  for (fill_i = lo_idx; fill_i <= hi_idx; fill_i++) {
                    char *ecopy = vdup;
                    if (fill_i < hi_idx) {
                      rc = c_low_strndup_heap(vdup, strlen(vdup), &ecopy);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(vdup);
                        goto val_arr_cleanup;
                      }
                    }
                    C_CDD_FREE(vals[fill_i]);
                    vals[fill_i] = ecopy;
                  }
                  if ((int)hi_idx > max_idx)
                    max_idx = (int)hi_idx;
                  cur_idx = hi_idx + 1;
                } else {
                  valid_pos = 0;
                }
                rc = c_low_step_past_comma(tree->base_tokens->tokens, ee, rb,
                                           &ek);
                if (rc != CDD_C_SUCCESS)
                  goto val_arr_cleanup;
              }
              if (valid_pos) {
                rc = c_low_emit_static_pos_array(tree, lb, rb, vals, max_idx,
                                                 el_sym != NULL);
                if (rc != CDD_C_SUCCESS)
                  goto val_arr_cleanup;
              }
            val_arr_cleanup: {
              size_t vi;
              for (vi = 0; vi < vcap; vi++)
                C_CDD_FREE(vals[vi]);
              C_CDD_FREE(vals);
            }
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
          } else {
            /* Block-scope local array with designators or non-constant items:
               emit `= { 0 };` + C89 leaf assignments `arr[i].field = val;`! */
            int cur_idx = 0, max_idx = -1, branch_idx = 0;
            size_t ek = lb + 1;

            /* Count `max_idx` for unsized `arr[]` bound inference */
            while (ek < rb) {
              size_t ee = 0;
              int ek_pp = 0;
              if (tree->base_tokens->tokens[ek].length == 0 ||
                  tree->base_tokens->tokens[ek].kind == CDD_TOKEN_COMMA) {
                ek++;
                continue;
              }
              rc = c_low_is_pp_tok(&tree->base_tokens->tokens[ek], &ek_pp);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (ek_pp) {
                enum cdd_token_kind_t pk = tree->base_tokens->tokens[ek].kind;
                if (pk == CDD_TOKEN_PREPROC_IFDEF ||
                    pk == CDD_TOKEN_PREPROC_IFNDEF)
                  branch_idx = cur_idx;
                else if (pk == CDD_TOKEN_PREPROC_ELSE ||
                         pk == CDD_TOKEN_PREPROC_ELIF)
                  cur_idx = branch_idx;
                ek++;
                continue;
              }
              rc = c_low_scan_init_item_end(tree->base_tokens->tokens, ek, rb,
                                            1, &ee);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (tree->base_tokens->tokens[ek].kind == CDD_TOKEN_LBRACKET) {
                size_t rbk = 0;
                const cdd_cst_scope_t *dsc = ctx->sem_env->global_scope;
                size_t d3 = 0;
                int is_rng_l = 0;
                long hi_v = 0;
                int hi_ok = 0;
                rc = c_low_find_matching_delim(tree->base_tokens->tokens, ek,
                                               ee, &rbk);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = c_low_scope_at_tok(ctx, dsc, ek, &dsc);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = c_low_find_range_ellipsis(tree->base_tokens->tokens,
                                               ek + 1, rbk, &d3, &is_rng_l);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = c_low_eval_const_int_expr(
                    ctx, &ctx->tu_macro_store, dsc, tree->base_tokens->tokens,
                    is_rng_l ? (d3 + 3) : (ek + 1), rbk, 0, &hi_v, &hi_ok);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                if (hi_ok && hi_v >= 0)
                  cur_idx = (int)hi_v;
              }
              if (cur_idx > max_idx)
                max_idx = cur_idx;
              cur_idx++;
              rc =
                  c_low_step_past_comma(tree->base_tokens->tokens, ee, rb, &ek);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }

            {
              char *orig_sp = NULL;
              if (tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_COMMA) {
                rc = c_low_slice_text_dup(tree->base_tokens->tokens, ds, spec_e,
                                          &orig_sp);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
              }
              rc = c_low_strip_top_const_on_agg_decl(tree, ds, spec_e,
                                                     cur_decl_s, id_idx);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(orig_sp);
                goto cleanup;
              }
              rc = c_low_apply_local_array_assigns(
                  tree, ctx, &ctx->tu_macro_store, is_array_decl ? ty_s : "int",
                  var_nm, id_idx, i, lb, rb, semi_idx, max_idx, orig_sp,
                  out_split_comma);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(orig_sp);
                goto cleanup;
              }
              C_CDD_FREE(orig_sp);
            }
            *out_mutated = 1;
          }
          i = rb + 1;
          continue;
        }

        /* Case B: Struct / Union designated or non-constant local initializer
         */
        {
          cdd_cst_symbol_t *agg_sym = NULL;
          int is_uni = 0;
          int agg_has_f = 0;
          rc = c_low_lookup_agg_sym(ctx, ty_s, &agg_sym, &is_uni);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = c_low_sym_has_fields(agg_sym, &agg_has_f);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;

          if (!only_mixed && brace_d > 0 && !is_static_decl &&
              (!all_const || is_uni || !agg_has_f || has_top_pp)) {
            char *orig_sp = NULL;
            if (tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_COMMA) {
              rc = c_low_slice_text_dup(tree->base_tokens->tokens, ds, spec_e,
                                        &orig_sp);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
            rc = c_low_strip_top_const_on_agg_decl(tree, ds, spec_e, cur_decl_s,
                                                   id_idx);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(orig_sp);
              goto cleanup;
            }
            rc = c_low_apply_local_struct_assigns(
                tree, ctx, &ctx->tu_macro_store, agg_sym, is_uni, var_nm, lb,
                rb, semi_idx, orig_sp, out_split_comma);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(orig_sp);
              goto cleanup;
            }
            C_CDD_FREE(orig_sp);
            *out_mutated = 1;
          } else if (agg_has_f) {
            char *pos_init = NULL;
            rc = c_low_build_positional_struct_init(
                ctx, &ctx->tu_macro_store, agg_sym, is_uni,
                tree->base_tokens->tokens, lb + 1, rb, &pos_init);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (pos_init) {
              rc = c_low_replace_span(tree, lb, rb, pos_init);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(pos_init);
                goto cleanup;
              }
              C_CDD_FREE(pos_init);
            }
          }
        }
      }
      i = rb + 1;
    }
  }

cleanup:;
  ctx->active_tu_macros = NULL;
  ctx->active_tok_idx = 0;
  return cdd_c_keep_err(rc, c_low_macro_tab_free(&ctx->tu_macro_store));
}
