/**
 * @file c_lowering_cl_macros.c
 * @brief Compound-literal `#define` macro to C89 `static __inline` helper
 * lowering and leaf assignments.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_legacy_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_cl_macros.c`. */
#define C_LOW_FILE_SALT 0x25000
#endif

/**
 * @brief Inspects `agg_sym->decl_node` tokens to determine whether direct
 * member `field_name` has a top-level `const` qualifier (`T *const f` or
 * `const T f`) requiring a non-const pointer cast when assigned field-by-field.
 *
 * @param[in] ctx Lowering context.
 * @param[in] agg_sym Owning struct/union tag symbol.
 * @param[in] field_name Direct member name.
 * @param[in] fp Optional `cdd_cst_field_info_t` metadata for `field_name`.
 * @param[out] out_is_ptr_const Set to 1 for top-level `const` pointers
 * (`const void *const dfa`).
 * @param[out] out_is_val_const Set to 1 for top-level `const` non-pointer
 * scalars (`const int x`).
 * @param[out] unqual_ty Receives unqualified scalar type when
 * `*out_is_val_const == 1`.
 * @param[in] unqual_cap Capacity of `unqual_ty`.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t c_low_check_field_top_const(
    const struct c_lowering_ctx_t *ctx, const cdd_cst_symbol_t *agg_sym,
    const char *field_name, const cdd_cst_field_info_t *fp,
    int *out_is_ptr_const, int *out_is_val_const, char *unqual_ty,
    size_t unqual_cap) {
  size_t f_idx = 0, l_idx = 0;
  int found = 0;
  const cdd_token_t *toks;
  size_t lb, k;
  int bd = 0;
  cdd_c_error_t rc;

  *out_is_ptr_const = 0;
  *out_is_val_const = 0;
  unqual_ty[0] = '\0';
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif

  rc = c_low_node_tok_bounds(ctx->tree, agg_sym->decl_node, &f_idx, &l_idx,
                             &found);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!found) {
    if (fp != NULL) {
      *out_is_ptr_const = fp->is_ptr_const;
      if (fp->is_val_const) {
        const char *ts = fp->type_str + 6;
        CDD_SNPRINTF(unqual_ty, unqual_cap, "%s", ts);
        *out_is_val_const = 1;
      }
    }
    return CDD_C_SUCCESS;
  }
  toks = ctx->tree->base_tokens->tokens;

  /* Find opening `{` of THIS aggregate (matching tag if named) */
  lb = f_idx;
  if (strncmp(agg_sym->name, "__cdd_anon_tag_", 15) != 0) {
    for (k = f_idx; k < l_idx; k++) {
      int eq_ag = 0;
      rc = c_low_tok_eq(&toks[k], agg_sym->name, &eq_ag);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (eq_ag && toks[k + 1].kind == CDD_TOKEN_LBRACE) {
        lb = k + 1;
        break;
      }
    }
  }
  while (toks[lb].kind != CDD_TOKEN_LBRACE)
    lb++;

  bd = 1;
  for (k = lb + 1; k <= l_idx && bd > 0; k++) {
    int eq_fn = 0;
    if (toks[k].kind == CDD_TOKEN_LBRACE) {
      bd++;
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_RBRACE) {
      bd--;
      continue;
    }
    if (bd != 1)
      continue;
    rc = c_low_tok_eq(&toks[k], field_name, &eq_fn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (eq_fn && (toks[k + 1].kind == CDD_TOKEN_SEMICOLON ||
                  toks[k + 1].kind == CDD_TOKEN_COMMA ||
                  toks[k + 1].kind == CDD_TOKEN_COLON)) {
      size_t decl_s = k;
      size_t seg_s = k;
      size_t last_star = 0;
      int has_star = 0;
      size_t m;
      while (decl_s > lb + 1 && toks[decl_s - 1].kind != CDD_TOKEN_SEMICOLON &&
             toks[decl_s - 1].kind != CDD_TOKEN_RBRACE) {
        decl_s--;
      }
      while (seg_s > decl_s && toks[seg_s - 1].kind != CDD_TOKEN_COMMA)
        seg_s--;
      for (m = seg_s; m < k; m++) {
        if (toks[m].kind == CDD_TOKEN_STAR) {
          has_star = 1;
          last_star = m;
        }
      }
      if (has_star) {
        for (m = last_star + 1; m < k; m++) {
          int eq_c = 0;
          rc = c_low_tok_eq(&toks[m], "const", &eq_c);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (eq_c) {
            *out_is_ptr_const = 1;
            return CDD_C_SUCCESS;
          }
        }
      } else {
        int base_const = 0;
        for (m = decl_s; m < k; m++) {
          int eq_c = 0;
          if (toks[m].kind == CDD_TOKEN_COMMA)
            break;
          rc = c_low_tok_eq(&toks[m], "const", &eq_c);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (eq_c) {
            base_const = 1;
            break;
          }
        }
        if (base_const && !fp->is_bitfield) {
          const char *ts = fp->type_str;
          if (strncmp(ts, "const ", 6) == 0)
            ts += 6;
          CDD_SNPRINTF(unqual_ty, unqual_cap, "%s", ts);
          *out_is_val_const = 1;
        }
      }
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_check_field_top_const`. */
#define c_low_check_field_top_const(ctx, sym, fnm, fp, pc, vc, ut, uc)         \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_check_field_top_const((ctx), (sym), (fnm), (fp), (pc),   \
                                            (vc), (ut), (uc)))
#endif

/**
 * @brief Appends a C89 leaf field assignment `<lhs> = <rhs>;` onto `sb`, using
 * a non-const pointer cast (`*(void **)&<lhs> = (void *)<rhs>;` or
 * `*(T *)&<lhs> = <rhs>;`) when the target struct member is top-level `const`.
 *
 * @param[in,out] sb Destination dynamic buffer.
 * @param[in] ctx Lowering context.
 * @param[in] agg_sym Optional owning struct/union symbol of the leaf field.
 * @param[in] fld_name Optional leaf field name.
 * @param[in] fp Optional field info for `fld_name`.
 * @param[in] lhs Full lvalue expression string (e.g. `"mctx.dfa"`).
 * @param[in] rhs Value expression string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t c_low_emit_const_safe_assign(
    struct c_low_strbuf_t *sb, const struct c_lowering_ctx_t *ctx,
    const cdd_cst_symbol_t *agg_sym, const char *fld_name,
    const cdd_cst_field_info_t *fp, const char *lhs, const char *rhs) {
  int is_ptr_const = 0;
  int is_val_const = 0;
  char unqual_ty[128];
  cdd_c_error_t rc;

  if (agg_sym != NULL) {
    rc = c_low_check_field_top_const(ctx, agg_sym, fld_name, fp, &is_ptr_const,
                                     &is_val_const, unqual_ty,
                                     sizeof(unqual_ty));
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (is_ptr_const) {
    int simple_rhs = 1;
    const char *p;
    for (p = rhs; *p != '\0'; p++) {
      if (!C_LOW_IS_ID_CHAR(*p)) {
        simple_rhs = 0;
        break;
      }
    }
    return c_low_sb_append_n(sb, 5, " *(void **)&", lhs,
                             simple_rhs ? " = (void *)" : " = (void *)(", rhs,
                             simple_rhs ? ";" : ");");
  }
  if (is_val_const) {
    return c_low_sb_append_n(sb, 7, " *(", unqual_ty, " *)&", lhs, " = ", rhs,
                             ";");
  }
  return c_low_sb_append_n(sb, 5, " ", lhs, " = ", rhs, ";");
}

/**
 * @brief Strips one array dimension suffix (`[N]` or `*` array decay marker)
 * from `type_str` into `out_elem_ty`.
 *
 * @param[in] type_str Aggregate field or array element type string.
 * @param[out] out_elem_ty Destination buffer for element type.
 * @param[in] cap Capacity of `out_elem_ty`.
 * @param[out] out_is_arr Set to 1 if `type_str` had an array `[` dimension.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t c_low_strip_one_arr_dim(const char *type_str,
                                                        char *out_elem_ty,
                                                        size_t cap,
                                                        int *out_is_arr) {
  const char *lbr;
  *out_is_arr = 0;
  out_elem_ty[0] = '\0';
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  lbr = strchr(type_str, '[');
  if (lbr) {
    size_t pfx = (size_t)(lbr - type_str);
    const char *rbr = strchr(lbr, ']');
    *out_is_arr = 1;
    CDD_SNPRINTF(out_elem_ty, cap, "%.*s%s", (int)pfx, type_str, rbr + 1);
  } else {
    CDD_SNPRINTF(out_elem_ty, cap, "%s", type_str);
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_strip_one_arr_dim`. */
#define c_low_strip_one_arr_dim(type_str, out_elem_ty, cap, out_is_arr)        \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_strip_one_arr_dim((type_str), (out_elem_ty), (cap), (out_is_arr)))
#endif

/**
 * @brief Checks whether `toks[vs..ve)` is a single `{ ... }` brace group and
 * (when `base_is_zeroed != 0`) whether it is an elidable `{ 0 }` zero group.
 *
 * @param[in] toks Base token array.
 * @param[in] vs Inclusive item start index.
 * @param[in] ve Exclusive item end index.
 * @param[in] base_is_zeroed Non-zero if enclosing aggregate was zeroed.
 * @param[out] out_grp Receives 1 if `toks[vs..ve)` is a single `{ ... }` group.
 * @param[out] out_zb Receives 1 if elidable zero group (`base_is_zeroed != 0`).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_check_grp_and_zero(const cdd_token_t *toks, size_t vs, size_t ve,
                         int base_is_zeroed, int *out_grp, int *out_zb) {
  cdd_c_error_t rc;
  *out_grp = 0;
  *out_zb = 0;
  rc = c_low_is_single_brace_group(toks, vs, ve, out_grp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (*out_grp && base_is_zeroed) {
    return c_low_is_zero_brace_init(toks, vs, ve, out_zb);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Recursively emits leaf assignments for an array element `{ ... }`
 * brace interior `toks[inner_s..inner_e)`.
 *
 * @param[in,out] sb Destination dynamic string buffer.
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab TU macro table.
 * @param[in] arr_elem_ty Array element type string (or NULL for fallback).
 * @param[in] elem_lhs Element lvalue string (`arr[i]`).
 * @param[in] toks Token array containing `{ ... }` interior.
 * @param[in] inner_s Start token index inside `{`.
 * @param[in] inner_e Exclusive end token index (`}` index).
 * @param[in] base_is_zeroed 1 if base aggregate was zero-initialized.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_emit_elem_brace_group(
    struct c_low_strbuf_t *sb, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const char *arr_elem_ty,
    const char *elem_lhs, const cdd_token_t *toks, size_t inner_s,
    size_t inner_e, int base_is_zeroed) {
  cdd_cst_symbol_t *el_sym = NULL;
  int el_u = 0;
  char sub_arr_ty[160];
  int el_is_arr = 0;
  const char *ty = arr_elem_ty ? arr_elem_ty : "int";
  cdd_c_error_t rc;
  rc = c_low_strip_one_arr_dim(ty, sub_arr_ty, sizeof(sub_arr_ty), &el_is_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!el_is_arr) {
    rc = c_low_lookup_agg_sym(ctx, ty, &el_sym, &el_u);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return c_low_emit_agg_leaf_assigns(sb, ctx, mac_tab, el_sym, el_u,
                                     el_is_arr ? sub_arr_ty : NULL, elem_lhs,
                                     toks, inner_s, inner_e, base_is_zeroed);
}

/**
 * @brief Recursively emits leaf assignments for a struct/union field `{ ... }`
 * brace group `toks[grp_s..grp_e)`.
 *
 * @param[in,out] sb Destination dynamic string buffer.
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab TU macro table.
 * @param[in] fp Optional field metadata for the target member.
 * @param[in] fld_lhs Member lvalue string (`obj.field`).
 * @param[in] toks Token array containing `{ ... }`.
 * @param[in] grp_s Index of opening `{`.
 * @param[in] grp_e Exclusive end index after closing `}`.
 * @param[in] base_is_zeroed 1 if base aggregate was zero-initialized.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_emit_field_brace_group(
    struct c_low_strbuf_t *sb, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const cdd_cst_field_info_t *fp,
    const char *fld_lhs, const cdd_token_t *toks, size_t grp_s, size_t grp_e,
    int base_is_zeroed) {
  cdd_cst_symbol_t *sub_sym = NULL;
  int sub_u = 0;
  char el_ty[160];
  int f_is_arr = 0;
  cdd_c_error_t rc;
  el_ty[0] = '\0';
  if (fp != NULL) {
    rc = c_low_strip_one_arr_dim(fp->type_str, el_ty, sizeof(el_ty), &f_is_arr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (fp->array_len > 0)
      f_is_arr = 1;
    if (!f_is_arr) {
      rc = c_low_lookup_agg_sym(ctx, fp->type_str, &sub_sym, &sub_u);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  if (f_is_arr || (sub_sym == NULL && toks[grp_s + 1].kind != CDD_TOKEN_DOT)) {
    return c_low_emit_agg_leaf_assigns(
        sb, ctx, mac_tab, NULL, 0, el_ty[0] != '\0' ? el_ty : "int", fld_lhs,
        toks, grp_s + 1, grp_e - 1, base_is_zeroed);
  }
  return c_low_emit_agg_leaf_assigns(sb, ctx, mac_tab, sub_sym, sub_u, NULL,
                                     fld_lhs, toks, grp_s + 1, grp_e - 1,
                                     base_is_zeroed);
}

/**
 * @brief Parses expanded macro text `exp_s` and emits C89 leaf assignments for
 * macro-wrapped array elements (`BC_LEX_KW_ENTRY`) or multi-field struct
 * initializers (`MAKE_ARG` / `DES_M`).
 *
 * @param[in,out] sb Destination dynamic string buffer.
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab TU macro table.
 * @param[in] agg_sym Optional target struct/union tag symbol.
 * @param[in] is_uni 1 if `agg_sym` is a `union`.
 * @param[in] arr_elem_ty Array element type string (NULL when lowering struct).
 * @param[in] lhs_prefix Base lvalue prefix.
 * @param[in] base_is_zeroed 1 if base aggregate was zero-initialized.
 * @param[in] exp_s Expanded macro body text.
 * @param[in,out] io_cur_idx Current array element cursor.
 * @param[in,out] io_cur_f Current struct field cursor.
 * @param[out] out_handled Set to 1 if `exp_s` was lowered as an aggregate item.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_try_emit_macro_leaf_assigns(
    struct c_low_strbuf_t *sb, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const cdd_cst_symbol_t *agg_sym,
    int is_uni, const char *arr_elem_ty, const char *lhs_prefix,
    int base_is_zeroed, const char *exp_s, int *io_cur_idx,
    const cdd_cst_field_info_t **io_cur_f, int *out_handled) {
  cdd_cst_tree_t *tmp_t = NULL;
  const cdd_token_t *mt;
  size_t mn;
  int is_m_grp = 0;
  cdd_c_error_t rc;

  *out_handled = 0;
  rc = cdd_cst_parse(az_span_create_from_str(exp_s), &tmp_t);
  if (rc != CDD_C_SUCCESS)
    return rc;
  mt = tmp_t->base_tokens->tokens;
  mn = tmp_t->base_tokens->size;
  rc = c_low_is_single_brace_group(mt, 0, mn, &is_m_grp);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
  }
  if (arr_elem_ty != NULL && is_m_grp) {
    /* Macro-wrapped struct element inside an array */
    struct c_low_strbuf_t el_lhs;
    int elem_i = (*io_cur_idx)++;
    memset(&el_lhs, 0, sizeof(el_lhs));
    rc = c_low_sb_append_n(&el_lhs, 2, lhs_prefix, "[");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&el_lhs), cdd_cst_tree_free(tmp_t)));
    }
    rc = c_low_sb_append_int(&el_lhs, elem_i);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&el_lhs), cdd_cst_tree_free(tmp_t)));
    }
    rc = c_low_sb_append(&el_lhs, "]");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&el_lhs), cdd_cst_tree_free(tmp_t)));
    }
    rc = c_low_emit_elem_brace_group(sb, ctx, mac_tab, arr_elem_ty, el_lhs.data,
                                     mt, 1, mn - 1, base_is_zeroed);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&el_lhs), cdd_cst_tree_free(tmp_t)));
    }
    rc = c_low_sb_free(&el_lhs);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
    }
    *out_handled = 1;
  } else if (arr_elem_ty == NULL) {
    /* Multi-field positional macro `MAKE_ARG(...)` or `{ ... }` inside a struct
       initializer */
    size_t ms = is_m_grp ? 1 : 0;
    size_t me = is_m_grp ? (mn - 1) : mn;
    while (ms < me) {
      size_t mie = 0;
      rc = c_low_scan_init_item_end(mt, ms, me, 0, &mie);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
      }
      if (mt[ms].kind == CDD_TOKEN_DOT) {
        rc = c_low_emit_agg_leaf_assigns(sb, ctx, mac_tab, agg_sym, is_uni,
                                         NULL, lhs_prefix, mt, ms, mie,
                                         base_is_zeroed);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
        }
      } else if (*io_cur_f != NULL) {
        char *mval = NULL;
        struct c_low_strbuf_t flhs;
        memset(&flhs, 0, sizeof(flhs));
        rc = c_low_slice_text_dup(mt, ms, mie, &mval);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
        }
        rc = c_low_sb_append_n(&flhs, 3, lhs_prefix, ".", (*io_cur_f)->name);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(mval);
          return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&flhs),
                                                   cdd_cst_tree_free(tmp_t)));
        }
        rc = c_low_emit_const_safe_assign(sb, ctx, agg_sym, (*io_cur_f)->name,
                                          *io_cur_f, flhs.data, mval);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(mval);
          return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&flhs),
                                                   cdd_cst_tree_free(tmp_t)));
        }
        C_CDD_FREE(mval);
        rc = c_low_sb_free(&flhs);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
        }
        *io_cur_f = is_uni ? NULL : (*io_cur_f)->next;
      }
      ms = (mie < me) ? (mie + 1) : mie;
    }
    *out_handled = 1;
  }
  return cdd_cst_tree_free(tmp_t);
}

/* See c_lowering_legacy_internal.h for `c_low_emit_agg_leaf_assigns`
 * documentation. */
NO_DISCARD cdd_c_error_t c_low_emit_agg_leaf_assigns(
    struct c_low_strbuf_t *sb, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const cdd_cst_symbol_t *agg_sym,
    int is_uni, const char *arr_elem_ty, const char *lhs_prefix,
    const cdd_token_t *toks, size_t s, size_t e_excl, int base_is_zeroed) {
  const cdd_cst_field_info_t *fields = agg_sym ? agg_sym->fields : NULL;
  const cdd_cst_field_info_t *cur_f = fields;
  const cdd_cst_field_info_t *branch_f = fields;
  int cur_idx = 0;
  int branch_idx = 0;
  size_t ek = s;
  cdd_c_error_t rc;

  while (ek < e_excl) {
    size_t ee = 0;
    int ek_pp = 0;
    enum cdd_token_kind_t ek_kind = toks[ek].kind;

    if (toks[ek].length == 0 || ek_kind == CDD_TOKEN_COMMA) {
      ek++;
      continue;
    }
    rc = c_low_is_pp_tok(&toks[ek], &ek_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ek_pp) {
      if (ek_kind == CDD_TOKEN_PREPROC_IFDEF ||
          ek_kind == CDD_TOKEN_PREPROC_IFNDEF) {
        branch_f = cur_f;
        branch_idx = cur_idx;
      } else if (ek_kind == CDD_TOKEN_PREPROC_ELSE ||
                 ek_kind == CDD_TOKEN_PREPROC_ELIF) {
        cur_f = branch_f;
        cur_idx = branch_idx;
      }
      rc = c_low_sb_append(sb, "\n");
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_sb_append_len(sb, (const char *)toks[ek].start,
                               toks[ek].length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_sb_append(sb, "\n");
      if (rc != CDD_C_SUCCESS)
        return rc;
      ek++;
      continue;
    }

    rc = c_low_scan_init_item_end(toks, ek, e_excl, 1, &ee);
    if (rc != CDD_C_SUCCESS)
      return rc;

    {
      size_t vs = 0;
      size_t ve = 0;
      int is_call_it = 0;

      rc = c_low_next_nz(toks, ek, ee, &vs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_prev_nz(toks, ee, &ve);
      if (rc != CDD_C_SUCCESS)
        return rc;

      /* Check if item `toks[vs..ve)` is a function-like TU macro call
         (`BC_LEX_KW_ENTRY(...)` or `MAKE_ARG(...)`) whose body expands to `{`
         or multiple positional comma items */
      rc = c_low_is_whole_call_item(toks, vs, ve, &is_call_it);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_call_it) {
        const struct c_low_tu_macro_t *mac = NULL;
        rc = c_low_find_macro(mac_tab, (const char *)toks[vs].start,
                              toks[vs].length, &mac);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (mac && mac->is_func &&
            (mac->body[0] == '{' || strchr(mac->body, ',') != NULL)) {
          char *exp_s = NULL;
          rc = c_low_expand_func_macro_call(mac, toks, vs + 1, ve - 1, &exp_s);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (exp_s != NULL) {
            int handled_mac = 0;
            rc = c_low_try_emit_macro_leaf_assigns(
                sb, ctx, mac_tab, agg_sym, is_uni, arr_elem_ty, lhs_prefix,
                base_is_zeroed, exp_s, &cur_idx, &cur_f, &handled_mac);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(exp_s);
              return rc;
            }
            C_CDD_FREE(exp_s);
            if (handled_mac) {
              rc = c_low_step_past_comma(toks, ee, e_excl, &ek);
              if (rc != CDD_C_SUCCESS)
                return rc;
              continue;
            }
          }
        }
      }

      /* 1. Struct designator `.field... = val` */
      if (toks[vs].kind == CDD_TOKEN_DOT) {
        size_t eq_k = 0;
        rc = c_low_find_top_assign(toks, vs + 1, ve, &eq_k);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (eq_k < ve) {
          struct c_low_strbuf_t sub_lhs;
          const cdd_cst_symbol_t *step_owner = agg_sym;
          const cdd_cst_field_info_t *step_fp = NULL;
          char last_fn[96];
          size_t pk = vs;
          int first_dot = 1;
          size_t rvs = 0, rve = 0;

          memset(&sub_lhs, 0, sizeof(sub_lhs));
          last_fn[0] = '\0';
          rc = c_low_sb_append(&sub_lhs, lhs_prefix);
          if (rc != CDD_C_SUCCESS)
            return rc;

          rc = c_low_next_nz(toks, vs, eq_k, &pk);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
          }
          while (pk < eq_k) {
            int next_is_id = 0;
            if (toks[pk].kind == CDD_TOKEN_DOT) {
              rc = c_low_is_ident_tok(&toks[pk + 1], &next_is_id);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
            }
            if (next_is_id) {
              const cdd_token_t *ftok = &toks[pk + 1];
              const cdd_cst_field_info_t *fp_it;
              rc = c_low_slice_text(toks, pk + 1, pk + 2, last_fn,
                                    sizeof(last_fn));
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              rc = c_low_sb_append(&sub_lhs, ".");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              rc = c_low_sb_append_len(&sub_lhs, (const char *)ftok->start,
                                       ftok->length);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              if (step_fp != NULL) {
                cdd_cst_symbol_t *nsym = NULL;
                int nu = 0;
                rc = c_low_lookup_agg_sym(ctx, step_fp->type_str, &nsym, &nu);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                }
                step_owner = nsym;
              }
              step_fp = NULL;
              if (step_owner) {
                for (fp_it = step_owner->fields; fp_it; fp_it = fp_it->next) {
                  int eq_fp = 0;
                  rc = c_low_tok_eq(ftok, fp_it->name, &eq_fp);
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                  }
                  if (eq_fp) {
                    step_fp = fp_it;
                    if (first_dot) {
                      cur_f = is_uni ? NULL : fp_it->next;
                    }
                    break;
                  }
                }
              }
              first_dot = 0;
              pk += 2;
            } else {
              char *raw_p = NULL;
              size_t md_p = 0;
              size_t pe;
              rc = c_low_find_matching_delim(toks, pk, eq_k, &md_p);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              pe = md_p + 1;
              step_owner = NULL;
              last_fn[0] = '\0';
              rc = c_low_slice_text_dup(toks, pk, pe, &raw_p);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              rc = c_low_sb_append(&sub_lhs, raw_p);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(raw_p);
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              C_CDD_FREE(raw_p);
              pk = pe;
            }
            rc = c_low_next_nz(toks, pk, eq_k, &pk);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
          }

          rc = c_low_next_nz(toks, eq_k + 1, ve, &rvs);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
          }
          rc = c_low_prev_nz(toks, ve, &rve);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
          }
          {
            int is_grp = 0, is_zb = 0;
            rc = c_low_check_grp_and_zero(toks, rvs, rve, base_is_zeroed,
                                          &is_grp, &is_zb);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
            if (is_grp) {
              if (!is_zb) {
                rc = c_low_emit_field_brace_group(sb, ctx, mac_tab, step_fp,
                                                  sub_lhs.data, toks, rvs, rve,
                                                  base_is_zeroed);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                }
              }
            } else if (rvs < rve) {
              char *val_s = NULL;
              rc = c_low_slice_text_dup(toks, rvs, rve, &val_s);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              rc = c_low_emit_const_safe_assign(
                  sb, ctx, step_owner, last_fn[0] != '\0' ? last_fn : NULL,
                  step_fp, sub_lhs.data, val_s);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(val_s);
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              C_CDD_FREE(val_s);
            }
          }
          rc = c_low_sb_free(&sub_lhs);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else if (toks[vs].kind == CDD_TOKEN_LBRACKET) {
        /* 2. Array index `[idx] = val` or range `[lo ... hi] = val` */
        size_t rbk = 0;
        rc = c_low_find_matching_delim(toks, vs, ve, &rbk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rbk + 1 < ve) {
          size_t eq_k = rbk + 1;
          while (eq_k < ve && toks[eq_k].kind != CDD_TOKEN_ASSIGN)
            eq_k++;
          if (eq_k < ve) {
            size_t dot3 = 0;
            int is_rng = 0;
            long lo_v = 0, hi_v = 0;
            int lo_ok = 0, hi_ok = 0;
            size_t rvs = 0, rve = 0;
            int is_grp = 0, is_zb = 0;
            char *tail_p = NULL;
            rc = c_low_find_range_ellipsis(toks, vs + 1, rbk, &dot3, &is_rng);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_rng) {
              rc = c_low_eval_const_int_expr(ctx, mac_tab, NULL, toks, vs + 1,
                                             dot3, 0, &lo_v, &lo_ok);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = c_low_eval_const_int_expr(ctx, mac_tab, NULL, toks, dot3 + 3,
                                             rbk, 0, &hi_v, &hi_ok);
              if (rc != CDD_C_SUCCESS)
                return rc;
            } else {
              rc = c_low_eval_const_int_expr(ctx, mac_tab, NULL, toks, vs + 1,
                                             rbk, 0, &lo_v, &lo_ok);
              if (rc != CDD_C_SUCCESS)
                return rc;
              hi_v = lo_v;
              hi_ok = lo_ok;
            }
            if (rbk + 1 < eq_k) {
              rc = c_low_slice_text_dup(toks, rbk + 1, eq_k, &tail_p);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            rc = c_low_next_nz(toks, eq_k + 1, ve, &rvs);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(tail_p);
              return rc;
            }
            rc = c_low_prev_nz(toks, ve, &rve);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(tail_p);
              return rc;
            }
            rc = c_low_check_grp_and_zero(toks, rvs, rve, base_is_zeroed,
                                          &is_grp, &is_zb);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(tail_p);
              return rc;
            }
            if (is_rng && lo_ok && hi_ok && lo_v >= 0 && lo_v <= hi_v) {
              long ri;
              cur_idx = (int)hi_v + 1;
              for (ri = lo_v; ri <= hi_v; ri++) {
                struct c_low_strbuf_t sub_lhs;
                memset(&sub_lhs, 0, sizeof(sub_lhs));
                rc = c_low_sb_append_n(&sub_lhs, 2, lhs_prefix, "[");
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(tail_p);
                  return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                }
                rc = c_low_sb_append_int(&sub_lhs, (int)ri);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(tail_p);
                  return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                }
                rc = c_low_sb_append_n(&sub_lhs, 2, "]",
                                       tail_p != NULL ? tail_p : "");
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(tail_p);
                  return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                }
                if (is_grp) {
                  if (!is_zb) {
                    rc = c_low_emit_elem_brace_group(
                        sb, ctx, mac_tab, arr_elem_ty, sub_lhs.data, toks,
                        rvs + 1, rve - 1, base_is_zeroed);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(tail_p);
                      return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                    }
                  }
                } else {
                  char *val_s = NULL;
                  rc = c_low_slice_text_dup(toks, rvs, rve, &val_s);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(tail_p);
                    return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                  }
                  rc = c_low_emit_const_safe_assign(sb, ctx, NULL, NULL, NULL,
                                                    sub_lhs.data, val_s);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(val_s);
                    C_CDD_FREE(tail_p);
                    return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                  }
                  C_CDD_FREE(val_s);
                }
                rc = c_low_sb_free(&sub_lhs);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(tail_p);
                  return rc;
                }
              }
            } else {
              char *idx_s = NULL;
              struct c_low_strbuf_t sub_lhs;
              memset(&sub_lhs, 0, sizeof(sub_lhs));
              rc = c_low_slice_text_dup(toks, vs + 1, rbk, &idx_s);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(tail_p);
                return rc;
              }
              cur_idx = (lo_ok ? (int)lo_v : atoi(idx_s)) + 1;
              rc = c_low_sb_append_n(&sub_lhs, 5, lhs_prefix, "[", idx_s, "]",
                                     tail_p != NULL ? tail_p : "");
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(idx_s);
                C_CDD_FREE(tail_p);
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              C_CDD_FREE(idx_s);
              if (is_grp) {
                if (!is_zb) {
                  rc = c_low_emit_elem_brace_group(
                      sb, ctx, mac_tab, arr_elem_ty, sub_lhs.data, toks,
                      rvs + 1, rve - 1, base_is_zeroed);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(tail_p);
                    return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                  }
                }
              } else if (rvs < rve) {
                char *val_s = NULL;
                rc = c_low_slice_text_dup(toks, rvs, rve, &val_s);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(tail_p);
                  return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                }
                rc = c_low_emit_const_safe_assign(sb, ctx, NULL, NULL, NULL,
                                                  sub_lhs.data, val_s);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(val_s);
                  C_CDD_FREE(tail_p);
                  return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                }
                C_CDD_FREE(val_s);
              }
              rc = c_low_sb_free(&sub_lhs);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(tail_p);
                return rc;
              }
            }
            C_CDD_FREE(tail_p);
          }
        }
      } else if (arr_elem_ty != NULL) {
        /* 3. Positional array element */
        int elem_i = cur_idx++;
        struct c_low_strbuf_t sub_lhs;
        int is_grp = 0, is_zb = 0;
        memset(&sub_lhs, 0, sizeof(sub_lhs));
        rc = c_low_sb_append_n(&sub_lhs, 2, lhs_prefix, "[");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
        }
        rc = c_low_sb_append_int(&sub_lhs, elem_i);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
        }
        rc = c_low_sb_append(&sub_lhs, "]");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
        }
        rc = c_low_check_grp_and_zero(toks, vs, ve, base_is_zeroed, &is_grp,
                                      &is_zb);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
        }
        if (is_grp) {
          if (!is_zb) {
            rc = c_low_emit_elem_brace_group(sb, ctx, mac_tab, arr_elem_ty,
                                             sub_lhs.data, toks, vs + 1, ve - 1,
                                             base_is_zeroed);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
          }
        } else {
          char *val_s = NULL;
          const char *sub_lbr = strchr(arr_elem_ty, '[');
          rc = c_low_slice_text_dup(toks, vs, ve, &val_s);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
          }
          if (sub_lbr != NULL) {
            char row_bty[128];
            CDD_SNPRINTF(row_bty, sizeof(row_bty), "%.*s",
                         (int)(sub_lbr - arr_elem_ty), arr_elem_ty);
            rc = c_low_sb_append_n(
                sb, 11, " { ", row_bty, " __cdd_row", sub_lbr, " = ", val_s,
                "; unsigned int __cdd_rk; for (__cdd_rk = 0; __cdd_rk < "
                "(unsigned int)sizeof(",
                sub_lhs.data, "); __cdd_rk++) ((unsigned char *)(void *)(",
                sub_lhs.data,
                "))[__cdd_rk] = ((const unsigned char *)(const void "
                "*)(__cdd_row))[__cdd_rk]; }");
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(val_s);
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
          } else {
            rc = c_low_emit_const_safe_assign(sb, ctx, NULL, NULL, NULL,
                                              sub_lhs.data, val_s);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(val_s);
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
          }
          C_CDD_FREE(val_s);
        }
        rc = c_low_sb_free(&sub_lhs);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (cur_f != NULL) {
        /* 4. Positional struct/union field */
        struct c_low_strbuf_t sub_lhs;
        int is_grp = 0, is_zb = 0;
        memset(&sub_lhs, 0, sizeof(sub_lhs));
        rc = c_low_sb_append_n(&sub_lhs, 3, lhs_prefix,
                               cur_f->name[0] == '\0' ? "" : ".", cur_f->name);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
        }
        rc = c_low_check_grp_and_zero(toks, vs, ve, base_is_zeroed, &is_grp,
                                      &is_zb);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
        }
        if (is_grp) {
          if (!is_zb) {
            rc = c_low_emit_field_brace_group(sb, ctx, mac_tab, cur_f,
                                              sub_lhs.data, toks, vs, ve,
                                              base_is_zeroed);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
          }
        } else {
          char *val_s = NULL;
          const cdd_cst_symbol_t *leaf_owner = agg_sym;
          const cdd_cst_field_info_t *leaf_f = cur_f;
          while (leaf_f->name[0] == '\0') {
            cdd_cst_symbol_t *anon_s = NULL;
            int anon_u = 0;
            rc = c_low_lookup_agg_sym(ctx, leaf_f->type_str, &anon_s, &anon_u);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
            leaf_owner = anon_s;
            leaf_f = anon_s->fields;
            if (leaf_f->name[0] != '\0') {
              rc = c_low_sb_append_n(&sub_lhs, 2, ".", leaf_f->name);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
            }
          }
          rc = c_low_slice_text_dup(toks, vs, ve, &val_s);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
          }
          rc = c_low_emit_const_safe_assign(sb, ctx, leaf_owner, leaf_f->name,
                                            leaf_f, sub_lhs.data, val_s);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(val_s);
            return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
          }
          C_CDD_FREE(val_s);
        }
        rc = c_low_sb_free(&sub_lhs);
        if (rc != CDD_C_SUCCESS)
          return rc;
        cur_f = is_uni ? NULL : cur_f->next;
      }
    }
    rc = c_low_step_past_comma(toks, ee, e_excl, &ek);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Validates whether `toks[ty_s..ty_e)` has the syntactic shape of a
 * typedef-based type-name (`[cvr]* IDENT ([*] | [cvr] | \[...\])*`, excluding
 * plain `void`) and returns the base identifier token in `*out_id_tok`.
 *
 * @param[in] toks Base token array.
 * @param[in] ty_s First token index inside `(`.
 * @param[in] ty_e Index of closing `)`.
 * @param[out] out_id_tok Base identifier token (or NULL if invalid shape).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_scan_unknown_typedef_tokens(const cdd_token_t *toks, size_t ty_s,
                                  size_t ty_e, const cdd_token_t **out_id_tok) {
  size_t k = ty_s;
  const cdd_token_t *id_tok = NULL;
  cdd_c_error_t rc;
  *out_id_tok = NULL;
  while (k < ty_e) {
    int is_cvr = 0;
    if (toks[k].length == 0) {
      k++;
      continue;
    }
    rc = c_low_is_cvr_qual_tok(&toks[k], &is_cvr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_cvr) {
      k++;
      continue;
    }
    break;
  }
  if (k >= ty_e || toks[k].kind != CDD_TOKEN_IDENTIFIER)
    return CDD_C_SUCCESS;
  id_tok = &toks[k++];
  if (id_tok->length == 4 && memcmp(id_tok->start, "void", 4) == 0 &&
      k == ty_e) {
    return CDD_C_SUCCESS;
  }
  while (k < ty_e) {
    int is_cvr = 0;
    if (toks[k].length == 0 || toks[k].kind == CDD_TOKEN_STAR) {
      k++;
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_LBRACKET) {
      size_t rbr = 0;
      rc = c_low_find_matching_delim(toks, k, ty_e, &rbr);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rbr >= ty_e)
        return CDD_C_SUCCESS;
      k = rbr + 1;
      continue;
    }
    rc = c_low_is_cvr_qual_tok(&toks[k], &is_cvr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_cvr) {
      k++;
      continue;
    }
    return CDD_C_SUCCESS;
  }
  *out_id_tok = id_tok;
  return CDD_C_SUCCESS;
}

/* See c_lowering_legacy_internal.h for `c_low_is_syntactic_cl_typedef`
 * documentation. */
NO_DISCARD cdd_c_error_t c_low_is_syntactic_cl_typedef(
    const cdd_cst_scope_t *cl_sc, const cdd_token_t *toks, size_t total,
    size_t ty_s, size_t ty_e, int *out_is_cl_ty) {
  const cdd_token_t *id_tok = NULL;
  cdd_c_error_t rc;
  *out_is_cl_ty = 0;
  rc = c_low_scan_unknown_typedef_tokens(toks, ty_s, ty_e, &id_tok);
  if (rc != CDD_C_SUCCESS || id_tok == NULL)
    return rc;

  {
    char nm[128];
    size_t ilen = id_tok->length;
    size_t imax = sizeof(nm) - 1u;
    size_t nl = (size_t)(ilen < imax) * ilen + (size_t)(ilen >= imax) * imax;
    cdd_cst_symbol_t *sym = NULL;
    memcpy(nm, id_tok->start, nl);
    nm[nl] = '\0';
    rc = c_low_opt_scope_lookup(cl_sc, nm, CDD_CST_SYMBOL_VARIABLE, &sym);
    if (rc != CDD_C_SUCCESS || sym != NULL)
      return rc;
    rc = c_low_opt_scope_lookup(cl_sc, nm, CDD_CST_SYMBOL_ENUM_CONSTANT, &sym);
    if (rc != CDD_C_SUCCESS || sym != NULL)
      return rc;
    rc = c_low_opt_scope_lookup(cl_sc, nm, CDD_CST_SYMBOL_FUNCTION, &sym);
    if (rc != CDD_C_SUCCESS || sym != NULL)
      return rc;
  }

  /* Verify token after matching `}` is a valid expression continuation or `;`
   */
  {
    size_t rb_c = 0;
    size_t nx_c = 0;
    rc = c_low_find_matching_rbrace(toks, ty_e + 1, total, &rb_c);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rb_c < total) {
      rc = c_low_next_nz(toks, rb_c + 1, total, &nx_c);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (nx_c < total) {
        enum cdd_token_kind_t nk = toks[nx_c].kind;
        if (nk == CDD_TOKEN_SEMICOLON || nk == CDD_TOKEN_COMMA ||
            nk == CDD_TOKEN_RPAREN || nk == CDD_TOKEN_RBRACKET ||
            nk == CDD_TOKEN_LBRACKET || nk == CDD_TOKEN_RBRACE ||
            nk == CDD_TOKEN_DOT || nk == CDD_TOKEN_ARROW ||
            nk == CDD_TOKEN_COLON || nk == CDD_TOKEN_ASSIGN ||
            (nk == CDD_TOKEN_OTHER && toks[nx_c].start[0] == '?')) {
          *out_is_cl_ty = 1;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether macro `mac`'s stripped replacement body is a C99
 * compound literal `(Type){ ... }` or `((Type){ ... })`, returning its parsed
 * CST and the indices of `(`, `)`, `{`, `}` inside that CST.
 *
 * @param[in] ctx Lowering context.
 * @param[in] mac Macro definition entry.
 * @param[out] out_is_cl Set to 1 if `mac->body` is a compound literal.
 * @param[out] out_mtree Parsed CST of `mac->body` (caller frees when
 * `*out_is_cl == 1`).
 * @param[out] out_lp Index of `(` of `(Type)` in `out_mtree`.
 * @param[out] out_rp Index of `)` of `(Type)` in `out_mtree`.
 * @param[out] out_lb Index of `{` in `out_mtree`.
 * @param[out] out_rb Index of `}` in `out_mtree`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_inspect_macro_cl_body(
    const struct c_lowering_ctx_t *ctx, const struct c_low_tu_macro_t *mac,
    int *out_is_cl, cdd_cst_tree_t **out_mtree, size_t *out_lp, size_t *out_rp,
    size_t *out_lb, size_t *out_rb) {
  cdd_cst_tree_t *mt = NULL;
  const cdd_token_t *mtoks;
  size_t mn, lo = 0, hi, rp = 0, rb = 0;
  int is_tn = 0;
  char eval_ty[128];
  cdd_c_error_t rc;
  *out_is_cl = 0;
  *out_mtree = NULL;
  if (mac->is_variadic || mac->body[0] != '(' || strchr(mac->body, '#') != NULL)
    return CDD_C_SUCCESS;
  rc = cdd_cst_parse(az_span_create_from_str(mac->body), &mt);
  if (rc != CDD_C_SUCCESS)
    return rc;
  mtoks = mt->base_tokens->tokens;
  mn = mt->base_tokens->size;
  hi = mn;
  while (lo + 3 < hi && mtoks[lo].kind == CDD_TOKEN_LPAREN &&
         mtoks[hi - 1].kind == CDD_TOKEN_RPAREN) {
    size_t mrp = 0;
    rc = c_low_find_matching_delim(mtoks, lo, hi, &mrp);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
    }
    if (mrp != hi - 1)
      break;
    lo++;
    hi--;
  }
  rc = c_low_find_matching_delim(mtoks, lo, hi, &rp);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
  }
  if (rp <= lo + 1 || rp + 2 >= hi || mtoks[rp + 1].kind != CDD_TOKEN_LBRACE)
    return cdd_cst_tree_free(mt);
  rc = c_low_find_matching_rbrace(mtoks, rp + 1, hi, &rb);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
  }
  if (rb != hi - 1)
    return cdd_cst_tree_free(mt);
  {
    size_t sk;
    for (sk = rp + 2; sk < rb; sk++) {
      if (mtoks[sk].kind == CDD_TOKEN_SEMICOLON)
        return cdd_cst_tree_free(mt);
    }
  }
  rc = cdd_cst_eval_tokens_type(
      ctx->sem_env, ctx->sem_env->global_scope, &mtoks[lo + 1], rp - (lo + 1),
      CDD_CST_TYPE_MODE_EXACT, eval_ty, sizeof(eval_ty), &is_tn);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
  }
  if (is_tn && strcmp(eval_ty, "void") == 0)
    is_tn = 0;
  if (!is_tn) {
    const cdd_token_t *uid_tok = NULL;
    rc = c_low_scan_unknown_typedef_tokens(mtoks, lo + 1, rp, &uid_tok);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
    }
    is_tn = (uid_tok != NULL) ? 1 : 0;
  }
  if (!is_tn)
    return cdd_cst_tree_free(mt);
  *out_is_cl = 1;
  *out_lp = lo;
  *out_rp = rp;
  *out_lb = rp + 1;
  *out_rb = rb;
  *out_mtree = mt;
  return CDD_C_SUCCESS;
}

/**
 * @brief Expands call/use sites of compound-literal `#define` macro `mac` in
 * `tree->base_tokens` (either all sites when `only_lval_or_static == 0`, or
 * only `&MACRO` and file-scope/`static` initializers otherwise).
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] mac Compound-literal macro entry.
 * @param[in] only_lval_or_static Non-zero to restrict expansion to `&` and
 * static/file-scope contexts.
 * @param[in,out] io_mutated Set to 1 if any call site was expanded.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_expand_cl_macro_sites(
    cdd_cst_tree_t *tree, const struct c_low_tu_macro_t *mac,
    int only_lval_or_static, int *io_mutated) {
  size_t ti;
  int bd_t = 0;
  int saw_st = 0;
  cdd_c_error_t rc;
  for (ti = 0; ti < tree->base_tokens->size; ti++) {
    const cdd_token_t *ttk = &tree->base_tokens->tokens[ti];
    int eq_mn = 0;
    int need_exp = 1;
    if (ttk->length == 0)
      continue;
    if (ttk->kind == CDD_TOKEN_LBRACE) {
      bd_t++;
      continue;
    }
    if (ttk->kind == CDD_TOKEN_RBRACE) {
      bd_t--;
      continue;
    }
    if (ttk->kind == CDD_TOKEN_SEMICOLON) {
      saw_st = 0;
      continue;
    }
    if (ttk->length == 6 && memcmp(ttk->start, "static", 6) == 0) {
      saw_st = 1;
      continue;
    }
    rc = c_low_tok_eq(ttk, mac->name, &eq_mn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!eq_mn)
      continue;
    if (only_lval_or_static && bd_t > 0 && !saw_st) {
      size_t p_nz = 0;
      rc = c_low_prev_nz(tree->base_tokens->tokens, ti, &p_nz);
      if (rc != CDD_C_SUCCESS)
        return rc;
      need_exp = (tree->base_tokens->tokens[p_nz - 1].start[0] == '&');
    }
    if (need_exp) {
      if (!mac->is_func) {
        rc = c_low_replace_span(tree, ti, ti, mac->body);
        if (rc != CDD_C_SUCCESS)
          return rc;
        *io_mutated = 1;
      } else if (tree->base_tokens->tokens[ti + 1].kind == CDD_TOKEN_LPAREN) {
        size_t crp = 0;
        char *exp_s = NULL;
        rc = c_low_find_matching_delim(tree->base_tokens->tokens, ti + 1,
                                       tree->base_tokens->size, &crp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_expand_func_macro_call(mac, tree->base_tokens->tokens,
                                          ti + 1, crp, &exp_s);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (exp_s != NULL) {
          rc = c_low_replace_span(tree, ti, crp, exp_s);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(exp_s);
            return rc;
          }
          C_CDD_FREE(exp_s);
          *io_mutated = 1;
          ti = crp;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether aggregate or typedef symbol `sym` is completely
 * declared prior to token index `limit_tok` (including declarations inside an
 * outer `#ifndef`/`#ifdef` `CDD_CST_PREPROC_CONDITIONAL` header guard).
 *
 * @param[in] tree Target CST tree.
 * @param[in] sym Aggregate tag or typedef symbol to inspect.
 * @param[in] has_td_sym Non-zero when an associated typedef symbol is also
 * checked (allowing anonymous `typedef struct { ... } name;` tags).
 * @param[in] limit_tok Token index of the `#define` macro in `tree`.
 * @param[out] out_ready Set to 1 if `sym` is complete before `limit_tok`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_is_sym_ready_before_tok(
    const cdd_cst_tree_t *tree, const cdd_cst_symbol_t *sym, int has_td_sym,
    size_t limit_tok, int *out_ready) {
  const cdd_token_t *toks = tree->base_tokens->tokens;
  size_t k;
  cdd_c_error_t rc;
  if (!sym->decl_node || sym->decl_node->kind != CDD_CST_PREPROC_CONDITIONAL) {
    size_t f_b = 0, l_b = 0;
    int fnd = 0;
    rc = c_low_node_tok_bounds(tree, sym->decl_node, &f_b, &l_b, &fnd);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_ready = (l_b <= limit_tok);
    return CDD_C_SUCCESS;
  }
  if (has_td_sym && strncmp(sym->name, "__cdd_anon_tag_", 15) == 0) {
    *out_ready = 1;
    return CDD_C_SUCCESS;
  }
  *out_ready = 0;
  for (k = 0; k + 1 < limit_tok; k++) {
    int eq_nm = 0;
    rc = c_low_tok_eq(&toks[k], sym->name, &eq_nm);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!eq_nm)
      continue;
    if (sym->kind == CDD_CST_SYMBOL_TYPEDEF) {
      if (toks[k + 1].kind == CDD_TOKEN_SEMICOLON) {
        *out_ready = 1;
        return CDD_C_SUCCESS;
      }
    } else if (toks[k + 1].kind == CDD_TOKEN_LBRACE) {
      size_t rb_k = 0;
      rc = c_low_find_matching_rbrace(toks, k + 1, tree->base_tokens->size,
                                      &rb_k);
      if (rc != CDD_C_SUCCESS)
        return rc;
      *out_ready = (rb_k < limit_tok);
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_check_field_top_const`. */
#define c_low_check_field_top_const(ctx, sym, fnm, fp, pc, vc, ut, uc)         \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_check_field_top_const((ctx), (sym), (fnm), (fp), (pc),   \
                                            (vc), (ut), (uc)))
#endif

/**
 * @brief Rewrites one `#define` compound-literal macro entry `mac` into a C89
 * `static __inline Type __cdd_cl_fn_<MACRO>(...)` helper or expands its
 * call/use sites in place.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] mac_tab Active TU macro table.
 * @param[in] mac Macro definition entry.
 * @param[in,out] io_mutated Set to 1 if any token or `#define` was rewritten.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_lower_one_cl_macro(
    struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    const struct c_low_tu_macro_t *mac, int *io_mutated) {
  cdd_cst_tree_t *tree = ctx->tree;
  cdd_cst_tree_t *mt = NULL;
  size_t mlp = 0, mrp = 0, mlb = 0, mrb = 0;
  int is_cl = 0;
  int rewrote_def = 0;
  char *ty_raw = NULL;
  cdd_c_error_t rc;

  /* Skip `#define` already lowered to `__cdd_cl_fn_` */
  if (strstr(mac->body, "__cdd_cl_fn_") != NULL)
    return CDD_C_SUCCESS;
  rc = c_low_inspect_macro_cl_body(ctx, mac, &is_cl, &mt, &mlp, &mrp, &mlb,
                                   &mrb);
  if (rc != CDD_C_SUCCESS || !is_cl)
    return rc;

  rc = c_low_slice_text_dup(mt->base_tokens->tokens, mlp + 1, mrp, &ty_raw);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
  }

  /* Try to synthesize `static __inline Type __cdd_cl_fn_<NAME>(...)` on
     in-TU non-array compound-literal `#define`s whose type is already
     declared above `def_tok_idx` */
  if (mac->def_tok_idx != (size_t)-1 && strchr(ty_raw, '[') == NULL) {
    const char *ty_u =
        (strncmp(ty_raw, "const ", 6) == 0) ? (ty_raw + 6) : ty_raw;
    cdd_cst_symbol_t *cl_sym = NULL;
    cdd_cst_symbol_t *td_sym = NULL;
    int cl_u = 0;
    int type_ready = 0;
    int is_bt_ty = 0;
    rc = c_low_lookup_agg_sym(ctx, ty_u, &cl_sym, &cl_u);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(ty_raw);
      return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
    }
    rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, ty_u,
                                CDD_CST_SYMBOL_TYPEDEF, &td_sym);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(ty_raw);
      return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
    }
    rc = c_low_tok_is_type_starter(ctx, &mt->base_tokens->tokens[mlp + 1],
                                   &is_bt_ty);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(ty_raw);
      return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
    }
    if (cl_sym != NULL || td_sym != NULL || is_bt_ty) {
      type_ready = 1;
      if (cl_sym) {
        int cl_rdy = 0;
        rc = c_low_is_sym_ready_before_tok(tree, cl_sym, td_sym != NULL,
                                           mac->def_tok_idx, &cl_rdy);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(ty_raw);
          return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
        }
        if (!cl_rdy)
          type_ready = 0;
      }
      if (td_sym) {
        int td_rdy = 0;
        rc = c_low_is_sym_ready_before_tok(tree, td_sym, 1, mac->def_tok_idx,
                                           &td_rdy);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(ty_raw);
          return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
        }
        if (!td_rdy)
          type_ready = 0;
      }
    }

    if (type_ready && mac->num_params <= 16) {
      const char *param_tys[16];
      int params_ok = 1;
      size_t pi;
      for (pi = 0; pi < mac->num_params; pi++)
        param_tys[pi] = NULL;
      if (mac->num_params > 0) {
        if (!cl_sym || !cl_sym->fields) {
          params_ok = 0;
        } else {
          const cdd_token_t *mtk = mt->base_tokens->tokens;
          const cdd_cst_field_info_t *cur_fp = cl_sym->fields;
          size_t ek = mlb + 1;
          while (ek < mrb) {
            size_t ee = 0, vs = 0, ve = 0;
            const cdd_cst_field_info_t *use_fp = NULL;
            rc = c_low_scan_init_item_end(mtk, ek, mrb, 0, &ee);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(ty_raw);
              return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
            }
            rc = c_low_next_nz(mtk, ek, ee, &vs);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(ty_raw);
              return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
            }
            rc = c_low_prev_nz(mtk, ee, &ve);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(ty_raw);
              return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
            }
            if (mtk[vs].kind == CDD_TOKEN_DOT) {
              const cdd_cst_field_info_t *it;
              for (it = cl_sym->fields; it; it = it->next) {
                int eq_f = 0;
                rc = c_low_tok_eq(&mtk[vs + 1], it->name, &eq_f);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(ty_raw);
                  return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
                }
                if (eq_f) {
                  use_fp = it;
                  cur_fp = cl_u ? NULL : it->next;
                  break;
                }
              }
              vs += 3;
            } else {
              use_fp = cur_fp;
              if (cur_fp)
                cur_fp = cl_u ? NULL : cur_fp->next;
            }
            while (vs < ve && mtk[vs].kind == CDD_TOKEN_LPAREN &&
                   mtk[ve - 1].kind == CDD_TOKEN_RPAREN) {
              vs++;
              ve--;
            }
            if (use_fp && vs + 1 == ve &&
                mtk[vs].kind == CDD_TOKEN_IDENTIFIER) {
              for (pi = 0; pi < mac->num_params; pi++) {
                int eq_p = 0;
                rc = c_low_tok_eq(&mtk[vs], mac->params[pi], &eq_p);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(ty_raw);
                  return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
                }
                if (eq_p)
                  param_tys[pi] = use_fp->type_str;
              }
            }
            rc = c_low_step_past_comma(mtk, ee, mrb, &ek);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(ty_raw);
              return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
            }
          }
          for (pi = 0; pi < mac->num_params; pi++) {
            if (param_tys[pi] == NULL || strchr(param_tys[pi], '[') != NULL)
              params_ok = 0;
          }
        }
      }
      if (params_ok) {
        struct c_low_strbuf_t fn_sb;
        const char *p_fn = NULL;
        cdd_token_t *dtok;
        const char *inl_hdr =
            (ctx->is_msvc ||
             ctx->config->target_profile == CDD_TARGET_PROFILE_WATCOM)
                ? "static __inline "
                : "#if defined(__GNUC__) || defined(__clang__)\n"
                  "static __inline__\n"
                  "#elif defined(_MSC_VER) || defined(__WATCOMC__)\n"
                  "static __inline\n"
                  "#else\n"
                  "static\n"
                  "#endif\n";
        memset(&fn_sb, 0, sizeof(fn_sb));
        rc = c_low_sb_append_n(&fn_sb, 5, inl_hdr, ty_u, " __cdd_cl_fn_",
                               mac->name, "(");
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;
        if (mac->num_params == 0) {
          rc = c_low_sb_append(&fn_sb, "void");
          if (rc != CDD_C_SUCCESS)
            goto fn_fail;
        } else {
          for (pi = 0; pi < mac->num_params; pi++) {
            rc = c_low_sb_append_n(&fn_sb, 4, pi > 0 ? ", " : "", param_tys[pi],
                                   " ", mac->params[pi]);
            if (rc != CDD_C_SUCCESS)
              goto fn_fail;
          }
        }
        rc = c_low_sb_append(&fn_sb, ") { ");
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;
        if (cl_sym != NULL) {
          int is_zb_m = 0;
          rc = c_low_is_zero_brace_init(mt->base_tokens->tokens, mlb, mrb + 1,
                                        &is_zb_m);
          if (rc != CDD_C_SUCCESS)
            goto fn_fail;
          rc = c_low_sb_append_n(&fn_sb, 2, ty_u, " __cdd_r = { 0 };");
          if (rc != CDD_C_SUCCESS)
            goto fn_fail;
          if (!is_zb_m) {
            rc = c_low_emit_agg_leaf_assigns(
                &fn_sb, ctx, mac_tab, cl_sym, cl_u, NULL, "__cdd_r",
                mt->base_tokens->tokens, mlb + 1, mrb, 1);
            if (rc != CDD_C_SUCCESS)
              goto fn_fail;
          }
        } else {
          char *sc_v = NULL;
          rc = c_low_slice_text_dup(mt->base_tokens->tokens, mlb + 1, mrb,
                                    &sc_v);
          if (rc != CDD_C_SUCCESS)
            goto fn_fail;
          rc = c_low_sb_append_n(&fn_sb, 4, ty_u, " __cdd_r = (",
                                 sc_v[0] != '\0' ? sc_v : "0", ");");
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(sc_v);
            goto fn_fail;
          }
          C_CDD_FREE(sc_v);
        }
        rc = c_low_sb_append_n(&fn_sb, 3, " return __cdd_r; }\n#define ",
                               mac->name, mac->is_func ? "(" : " ");
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;
        if (mac->is_func) {
          for (pi = 0; pi < mac->num_params; pi++) {
            rc = c_low_sb_append_n(&fn_sb, 2, pi > 0 ? ", " : "",
                                   mac->params[pi]);
            if (rc != CDD_C_SUCCESS)
              goto fn_fail;
          }
          rc = c_low_sb_append(&fn_sb, ") ");
          if (rc != CDD_C_SUCCESS)
            goto fn_fail;
        }
        rc = c_low_sb_append_n(&fn_sb, 3, "(__cdd_cl_fn_", mac->name, "(");
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;
        for (pi = 0; pi < mac->num_params; pi++) {
          rc = c_low_sb_append_n(&fn_sb, 3, pi > 0 ? ", (" : "(",
                                 mac->params[pi], ")");
          if (rc != CDD_C_SUCCESS)
            goto fn_fail;
        }
        rc = c_low_sb_append(&fn_sb, "))");
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;

        rc = c_low_expand_cl_macro_sites(tree, mac, 1, io_mutated);
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;

        dtok = &tree->base_tokens->tokens[mac->def_tok_idx];
        rc = cdd_pool_string_safe(tree, fn_sb.data, &p_fn);
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;
        rc = replace_token_with_text(tree, dtok, dtok->kind, p_fn, fn_sb.len);
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;
        rewrote_def = 1;
        *io_mutated = 1;
      fn_fail:;
        rc = CDD_C_FIRST_ERR(rc, c_low_sb_free(&fn_sb));
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(ty_raw);
          return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
        }
      }
    }
  }

  if (!rewrote_def) {
    rc = c_low_expand_cl_macro_sites(tree, mac, 0, io_mutated);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(ty_raw);
      return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
    }
  }
  C_CDD_FREE(ty_raw);
  return cdd_cst_tree_free(mt);
}

/* See c_lowering_legacy_internal.h for `c_low_lower_cl_macros` documentation.
 */
NO_DISCARD cdd_c_error_t c_low_lower_cl_macros(
    struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    int *io_mutated) {
  size_t mi;
  for (mi = 0; mi < mac_tab->count; mi++) {
    cdd_c_error_t rc =
        c_low_lower_one_cl_macro(ctx, mac_tab, &mac_tab->items[mi], io_mutated);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}
