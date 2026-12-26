/**
 * @file c_lowering_compound_lit.c
 * @brief File-scope and block-scope C99 compound literal hoisting pass.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_legacy_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_compound_lit.c`. */
#define C_LOW_FILE_SALT 0x24000
#endif

/**
 * @brief Formats or recursively converts a struct field's initializer value
 * `toks[vs..ve)` into C89 positional form when `fp` is a nested struct/union.
 *
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab Optional TU macro table.
 * @param[in] fp Target struct/union field metadata.
 * @param[in] toks Token array.
 * @param[in] vs Value start index.
 * @param[in] ve Value exclusive end index.
 * @param[out] out_val Receives heap-allocated C89 initializer fragment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_build_sub_field_init(
    const struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    const cdd_cst_field_info_t *fp, const cdd_token_t *toks, size_t vs,
    size_t ve, char **out_val) {
  int is_grp = 0;
  cdd_c_error_t rc;
  *out_val = NULL;
  rc = c_low_is_single_brace_group(toks, vs, ve, &is_grp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_grp && fp->array_len == 0) {
    cdd_cst_symbol_t *sub_sym = NULL;
    int sub_u = 0;
    int has_f = 0;
    rc = c_low_lookup_agg_sym(ctx, fp->type_str, &sub_sym, &sub_u);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_sym_has_fields(sub_sym, &has_f);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (has_f) {
      rc = c_low_build_positional_struct_init(ctx, mac_tab, sub_sym, sub_u,
                                              toks, vs + 1, ve - 1, out_val);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  if (*out_val == NULL) {
    return c_low_slice_text_dup(toks, vs, ve, out_val);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses expanded macro text `exp_s` and applies its positional items or
 * whole-brace initializer to `c_low_build_positional_struct_init`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab Optional TU macro table.
 * @param[in] agg_sym Target struct/union symbol.
 * @param[in] is_uni 1 if `agg_sym` is a `union`.
 * @param[in] s Outer initializer start index.
 * @param[in] e_excl Outer initializer exclusive end index.
 * @param[in] vs Macro call item start index.
 * @param[in] ve Macro call item exclusive end index.
 * @param[in] exp_s Expanded macro body text.
 * @param[in] nf Total positional slots in `fvals`.
 * @param[in,out] fvals Slot value array.
 * @param[in,out] io_cur_pos_f Current positional field slot cursor.
 * @param[out] out_pos Whole-initializer output pointer when delegated.
 * @param[out] out_delegated Set to 1 if `exp_s` was a whole-struct `{ ... }`
 * delegated directly into `*out_pos`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_apply_expanded_pos_macro(
    const struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    const cdd_cst_symbol_t *agg_sym, int is_uni, size_t s, size_t e_excl,
    size_t vs, size_t ve, const char *exp_s, size_t nf, char **fvals,
    size_t *io_cur_pos_f, char **out_pos, int *out_delegated) {
  cdd_cst_tree_t *tmp_t = NULL;
  const cdd_token_t *mt;
  size_t mn;
  int is_m_grp = 0;
  size_t ms, me;
  cdd_c_error_t rc;

  *out_delegated = 0;
  rc = cdd_cst_parse(az_span_create_from_str(exp_s), &tmp_t);
  if (rc != CDD_C_SUCCESS)
    return rc;
  mt = tmp_t->base_tokens->tokens;
  mn = tmp_t->base_tokens->size;
  rc = c_low_is_single_brace_group(mt, 0, mn, &is_m_grp);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
  }
  ms = is_m_grp ? 1 : 0;
  me = is_m_grp ? (mn - 1) : mn;
  if (is_m_grp && s == vs && ve == e_excl) {
    *out_delegated = 1;
    rc = c_low_build_positional_struct_init(ctx, mac_tab, agg_sym, is_uni, mt,
                                            ms, me, out_pos);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
    }
    return cdd_cst_tree_free(tmp_t);
  }
  while (ms < me) {
    size_t mie = 0;
    rc = c_low_scan_init_item_end(mt, ms, me, 0, &mie);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
    }
    if (*io_cur_pos_f < nf) {
      char *mval = NULL;
      rc = c_low_slice_text_dup(mt, ms, mie, &mval);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
      }
      C_CDD_FREE(fvals[*io_cur_pos_f]);
      fvals[(*io_cur_pos_f)++] = mval;
    }
    ms = (mie < me) ? (mie + 1) : mie;
  }
  return cdd_cst_tree_free(tmp_t);
}

/**
 * @brief Parses accumulated chained designators (`nested_src`, e.g.
 * `".range.min = 2, .range.max = 9"`) and builds a C89 positional sub-struct
 * initializer string.
 *
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab Optional TU macro table.
 * @param[in] sub_sym Nested struct/union tag symbol.
 * @param[in] sub_u 1 if `sub_sym` is a `union`.
 * @param[in] nested_src Accumulated designator items text.
 * @param[out] out_sub_pos Receives heap-allocated positional `{ ... }` string.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_parse_nested_pos_init(
    const struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    const cdd_cst_symbol_t *sub_sym, int sub_u, const char *nested_src,
    char **out_sub_pos) {
  cdd_cst_tree_t *ntree = NULL;
  cdd_c_error_t rc;
  *out_sub_pos = NULL;
  rc = cdd_cst_parse(az_span_create_from_str(nested_src), &ntree);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_build_positional_struct_init(
      ctx, mac_tab, sub_sym, sub_u, ntree->base_tokens->tokens, 0,
      ntree->base_tokens->size, out_sub_pos);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(ntree));
  }
  return cdd_cst_tree_free(ntree);
}

/* See c_lowering_legacy_internal.h for `c_low_build_positional_struct_init`
 * documentation. */
NO_DISCARD cdd_c_error_t c_low_build_positional_struct_init(
    const struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    const cdd_cst_symbol_t *agg_sym, int is_uni, const cdd_token_t *toks,
    size_t s, size_t e_excl, char **out_pos) {
  const cdd_cst_field_info_t **f_arr = NULL;
  char **fvals = NULL;
  int *fcovered = NULL;
  struct c_low_strbuf_t *fnested = NULL;
  size_t nf = 0, fi, cur_pos_f = 0;
  const cdd_cst_field_info_t *fp;
  size_t ek = s;
  int last_macro_slot = -1;
  size_t last_macro_nargs = 0;
  struct c_low_strbuf_t out_sb;
  cdd_c_error_t rc;

  *out_pos = NULL;
  memset(&out_sb, 0, sizeof(out_sb));

  for (fp = agg_sym->fields; fp; fp = fp->next) {
    nf++;
    if (is_uni)
      break;
  }

  rc = gnu_malloc(nf * sizeof(*f_arr), (void **)&f_arr);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = gnu_malloc(nf * sizeof(*fvals), (void **)&fvals);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  memset(fvals, 0, nf * sizeof(*fvals));
  rc = gnu_malloc(nf * sizeof(*fcovered), (void **)&fcovered);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  memset(fcovered, 0, nf * sizeof(*fcovered));
  rc = gnu_malloc(nf * sizeof(*fnested), (void **)&fnested);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  memset(fnested, 0, nf * sizeof(*fnested));
  fi = 0;
  for (fp = agg_sym->fields; fp && fi < nf; fp = fp->next)
    f_arr[fi++] = fp;

  while (ek < e_excl) {
    size_t ee = 0;
    size_t vs = 0, ve = 0;
    int is_sep = 0;
    int is_call_it = 0;
    int dot_id = 0;

    rc = c_low_is_init_sep_or_pp(&toks[ek], &is_sep);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (is_sep) {
      ek++;
      continue;
    }
    rc = c_low_scan_init_item_end(toks, ek, e_excl, 1, &ee);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_next_nz(toks, ek, ee, &vs);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_prev_nz(toks, ee, &ve);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    /* Expand multi-field / brace TU macro (`MAKE_ARG(...)` /
       `BC_LEX_KW_ENTRY(...)`) if defined in `mac_tab` */
    rc = c_low_is_whole_call_item(toks, vs, ve, &is_call_it);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (is_call_it) {
      size_t ak = vs + 2, nargs_est = 0;
      while (ak < ve - 1) {
        size_t a_end = 0;
        size_t a_nz = 0;
        rc = c_low_scan_init_item_end(toks, ak, ve - 1, 0, &a_end);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = c_low_next_nz(toks, ak, a_end, &a_nz);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (a_nz < a_end)
          nargs_est++;
        ak = (a_end < ve - 1) ? (a_end + 1) : a_end;
      }
      if (mac_tab) {
        const struct c_low_tu_macro_t *mac = NULL;
        rc = c_low_find_macro(mac_tab, (const char *)toks[vs].start,
                              toks[vs].length, &mac);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (mac && mac->is_func &&
            (mac->body[0] == '{' || strchr(mac->body, ',') != NULL)) {
          char *exp_s = NULL;
          rc = c_low_expand_func_macro_call(mac, toks, vs + 1, ve - 1, &exp_s);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (exp_s != NULL) {
            int delegated_whole = 0;
            rc = c_low_apply_expanded_pos_macro(
                ctx, mac_tab, agg_sym, is_uni, s, e_excl, vs, ve, exp_s, nf,
                fvals, &cur_pos_f, out_pos, &delegated_whole);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(exp_s);
              goto cleanup;
            }
            C_CDD_FREE(exp_s);
            if (delegated_whole) {
              goto cleanup;
            }
            last_macro_slot = -1;
            rc = c_low_step_past_comma(toks, ee, e_excl, &ek);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            continue;
          }
        }
      }
      /* Unknown uppercase function-like macro call in positional slot: record
         arity in case it expands to multiple fields before `.subargs = 0` */
      {
        size_t ui;
        int all_up = 1;
        for (ui = 0; ui < toks[vs].length; ui++) {
          if (islower((unsigned char)toks[vs].start[ui])) {
            all_up = 0;
            break;
          }
        }
        if (all_up && nargs_est > 1) {
          last_macro_slot = (int)cur_pos_f;
          last_macro_nargs = nargs_est;
        }
      }
    }

    if (vs + 2 < ve && toks[vs].kind == CDD_TOKEN_DOT) {
      rc = c_low_is_ident_tok(&toks[vs + 1], &dot_id);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (dot_id) {
      const cdd_token_t *fn_t = &toks[vs + 1];
      size_t eq_k = 0;
      int matched_fi = -1;
      rc = c_low_find_top_assign(toks, vs + 2, ve, &eq_k);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      for (fi = 0; fi < nf; fi++) {
        int eq_f = 0;
        rc = c_low_tok_eq(fn_t, f_arr[fi]->name, &eq_f);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (eq_f) {
          matched_fi = (int)fi;
          break;
        }
      }
      if (is_uni && matched_fi < 0) {
        /* Designated non-first union member cannot be expressed as C89
           positional `{ ... }` */
        goto cleanup;
      }
      if (matched_fi >= 0 && eq_k < ve) {
        size_t ufi = (size_t)matched_fi;
        if (last_macro_slot >= 0 &&
            (size_t)last_macro_slot + last_macro_nargs == ufi) {
          size_t ci;
          for (ci = (size_t)last_macro_slot + 1; ci < ufi; ci++)
            fcovered[ci] = 1;
        }
        last_macro_slot = -1;
        if (eq_k > vs + 2 && toks[vs + 2].kind == CDD_TOKEN_DOT) {
          /* Chained nested designator `.u.range.min = 1` */
          char *sub_txt = NULL;
          rc = c_low_slice_text_dup(toks, vs + 2, ve, &sub_txt);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (fnested[ufi].len > 0) {
            rc = c_low_sb_append(&fnested[ufi], ", ");
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(sub_txt);
              goto cleanup;
            }
          }
          rc = c_low_sb_append(&fnested[ufi], sub_txt);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(sub_txt);
            goto cleanup;
          }
          C_CDD_FREE(sub_txt);
        } else {
          size_t rvs = 0;
          size_t rve = 0;
          char *vdup = NULL;
          rc = c_low_next_nz(toks, eq_k + 1, ve, &rvs);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = c_low_prev_nz(toks, ve, &rve);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = c_low_build_sub_field_init(ctx, mac_tab, f_arr[ufi], toks, rvs,
                                          rve, &vdup);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          C_CDD_FREE(fvals[ufi]);
          fvals[ufi] = vdup;
          fnested[ufi].len = 0;
        }
        cur_pos_f = ufi + 1;
      }
    } else if (cur_pos_f < nf) {
      char *vdup = NULL;
      rc = c_low_build_sub_field_init(ctx, mac_tab, f_arr[cur_pos_f], toks, vs,
                                      ve, &vdup);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      C_CDD_FREE(fvals[cur_pos_f]);
      fvals[cur_pos_f] = vdup;
      cur_pos_f++;
    }
    rc = c_low_step_past_comma(toks, ee, e_excl, &ek);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  /* Materialize any accumulated chained nested designators (`.u.range.min`) */
  for (fi = 0; fi < nf; fi++) {
    if (fnested[fi].len > 0) {
      cdd_cst_symbol_t *sub_sym = NULL;
      int sub_u = 0;
      int has_f = 0;
      rc = c_low_lookup_agg_sym(ctx, f_arr[fi]->type_str, &sub_sym, &sub_u);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = c_low_sym_has_fields(sub_sym, &has_f);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (has_f) {
        char *sub_pos = NULL;
        rc = c_low_parse_nested_pos_init(ctx, mac_tab, sub_sym, sub_u,
                                         fnested[fi].data, &sub_pos);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (!sub_pos)
          goto cleanup;
        C_CDD_FREE(fvals[fi]);
        fvals[fi] = sub_pos;
      }
    }
  }

  rc = c_low_sb_append(&out_sb, "{ ");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  {
    int any_emitted = 0;
    for (fi = 0; fi < nf; fi++) {
      const char *fv;
      if (fcovered[fi])
        continue;
      if (any_emitted) {
        rc = c_low_sb_append(&out_sb, ", ");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      fv = (fvals[fi] && fvals[fi][0] != '\0') ? fvals[fi] : "0";
      if (!fvals[fi] && (f_arr[fi]->array_len > 0 ||
                         strncmp(f_arr[fi]->type_str, "struct ", 7) == 0 ||
                         strncmp(f_arr[fi]->type_str, "union ", 6) == 0)) {
        fv = "{ 0 }";
      }
      rc = c_low_sb_append(&out_sb, fv);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      any_emitted = 1;
    }
  }
  rc = c_low_sb_append(&out_sb, " }");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = c_low_sb_array_free(fnested, nf);
  fnested = NULL;
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  *out_pos = out_sb.data;
  out_sb.data = NULL;
  out_sb.len = 0;
  out_sb.cap = 0;

cleanup:
  if (fvals) {
    for (fi = 0; fi < nf; fi++)
      C_CDD_FREE(fvals[fi]);
    C_CDD_FREE(fvals);
  }
  C_CDD_FREE(fcovered);
  C_CDD_FREE(f_arr);
  rc = cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_array_free(fnested, nf),
                                         c_low_sb_free(&out_sb)));
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_pos);
    *out_pos = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if identifier `tok` is a C control/operator keyword that can
 * never be a macro-wrapped compound literal (`if`, `while`, `for`, `switch`,
 * `sizeof`, `typeof`, `_Alignof`, `__attribute__`, `__declspec`).
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_non_cl Set to 1 if reserved control/operator keyword.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
c_low_is_non_cl_prefix_ident(const cdd_token_t *tok, int *out_is_non_cl) {
  static const char *const k_non_cl[] = {
      "if",         "while",       "for",      "switch",      "return",
      "sizeof",     "typeof",      "__typeof", "__typeof__",  "_Alignof",
      "__alignof",  "__alignof__", "_Alignas", "__attribute", "__attribute__",
      "__declspec", "_Atomic",     "defined"};
  size_t k;
  *out_is_non_cl = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (k = 0; k < sizeof(k_non_cl) / sizeof(k_non_cl[0]); k++) {
    size_t kl = strlen(k_non_cl[k]);
    if (tok->length == kl && memcmp(tok->start, k_non_cl[k], kl) == 0) {
      *out_is_non_cl = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_non_cl_prefix_ident`. */
#define c_low_is_non_cl_prefix_ident(tok, out_is_non_cl)                       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_non_cl_prefix_ident((tok), (out_is_non_cl)))
#endif

/**
 * @brief Extracts a heap-allocated initializer string (`"{ 0 }"` when empty)
 * for compound literal brace span `toks[lb..rb]`.
 *
 * @param[in] toks Base token array.
 * @param[in] lb Opening `{` token index.
 * @param[in] rb Closing `}` token index.
 * @param[out] out_init Receives heap-allocated initializer string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t c_low_cl_init_text_dup(const cdd_token_t *toks,
                                                       size_t lb, size_t rb,
                                                       char **out_init) {
  if (lb + 1 >= rb) {
    return c_low_strndup_heap("{ 0 }", 5, out_init);
  }
  return c_low_slice_text_dup(toks, lb, rb + 1, out_init);
}

/**
 * @brief Emits a hoisted `static` file-scope temporary declaration and replaces
 * file-scope compound literal `toks[cl_start..rb]` with `cl_name`.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] mac_tab TU macro table.
 * @param[in] cl_start Start token index of the compound literal.
 * @param[in] lb Opening `{` token index.
 * @param[in] rb Closing `}` token index.
 * @param[in] ty_raw Raw type text inside `(Type)`.
 * @param[in] has_arr 1 if `ty_raw` has an array `[` suffix at `br_idx`.
 * @param[in] br_idx Offset of `[` in `ty_raw` when `has_arr != 0`.
 * @param[in] init_s Default `{ ... }` initializer text.
 * @param[in] cl_name Synthetic temporary variable name (`__cdd_cl_N`).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_emit_file_scope_cl(
    struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    size_t cl_start, size_t lb, size_t rb, const char *ty_raw, int has_arr,
    size_t br_idx, const char *init_s, const char *cl_name) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t stmt_s = cl_start;
  cdd_cst_symbol_t *fs_sym = NULL;
  int fs_u = 0;
  char *pos_fs = NULL;
  struct c_low_strbuf_t decl_sb;
  cdd_c_error_t rc;

  memset(&decl_sb, 0, sizeof(decl_sb));
  while (stmt_s > 0 &&
         tree->base_tokens->tokens[stmt_s - 1].kind != CDD_TOKEN_SEMICOLON &&
         tree->base_tokens->tokens[stmt_s - 1].kind != CDD_TOKEN_RBRACE) {
    int prev_pp = 0;
    rc = c_low_is_pp_tok(&tree->base_tokens->tokens[stmt_s - 1], &prev_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (prev_pp)
      break;
    stmt_s--;
  }
  if (!has_arr) {
    int has_f = 0;
    rc = c_low_lookup_agg_sym(ctx, ty_raw, &fs_sym, &fs_u);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_sym_has_fields(fs_sym, &has_f);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (has_f) {
      rc = c_low_build_positional_struct_init(ctx, mac_tab, fs_sym, fs_u,
                                              tree->base_tokens->tokens, lb + 1,
                                              rb, &pos_fs);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  rc = c_low_sb_append(&decl_sb, "static ");
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(pos_fs);
    return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
  }
  rc = c_low_sb_append_len(&decl_sb, ty_raw, has_arr ? br_idx : strlen(ty_raw));
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(pos_fs);
    return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
  }
  rc = c_low_sb_append_n(&decl_sb, 6, " ", cl_name,
                         has_arr ? (ty_raw + br_idx) : "", " = ",
                         pos_fs ? pos_fs : init_s, ";\n");
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(pos_fs);
    return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
  }
  C_CDD_FREE(pos_fs);
  rc =
      c_low_prepend_tok(tree, &tree->base_tokens->tokens[stmt_s], decl_sb.data);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
  }
  rc = c_low_sb_free(&decl_sb);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return c_low_replace_span(tree, cl_start, rb, cl_name);
}

/**
 * @brief Hoists a block-scope temporary declaration, emits statement-prefix C89
 * assignments, and replaces compound literal `toks[cl_start..rb]` with
 * `cl_name`.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] mac_tab TU macro table.
 * @param[in] blk_lb Enclosing `{` block token index.
 * @param[in] cl_start Start token index of the compound literal.
 * @param[in] lb Opening `{` token index of the compound literal.
 * @param[in] rb Closing `}` token index of the compound literal.
 * @param[in] ty_raw Raw type text inside `(Type)`.
 * @param[in] has_arr 1 if `ty_raw` has an array `[` suffix at `br_idx`.
 * @param[in] br_idx Offset of `[` in `ty_raw` when `has_arr != 0`.
 * @param[in] cid Monotonic compound literal ID.
 * @param[in] cl_name Synthetic temporary variable name (`__cdd_cl_N`).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_emit_block_scope_cl(
    struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    size_t blk_lb, size_t cl_start, size_t lb, size_t rb, const char *ty_raw,
    int has_arr, size_t br_idx, int cid, const char *cl_name) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t stmt_s = cl_start;
  int pd2 = 0;
  int stopped_at_pp = 0;
  int in_unbraced_branch = 0;
  size_t branch_hdr_end = 0;
  struct c_low_strbuf_t top_sb;
  struct c_low_strbuf_t decl_sb;
  cdd_c_error_t rc;

  memset(&top_sb, 0, sizeof(top_sb));
  memset(&decl_sb, 0, sizeof(decl_sb));
  while (stmt_s > blk_lb + 1) {
    const cdd_token_t *prev_t = &tree->base_tokens->tokens[stmt_s - 1];
    enum cdd_token_kind_t sk = prev_t->kind;
    if (sk == CDD_TOKEN_RPAREN || sk == CDD_TOKEN_RBRACKET)
      pd2++;
    else if (sk == CDD_TOKEN_LPAREN || sk == CDD_TOKEN_LBRACKET) {
      if (pd2 > 0)
        pd2--;
    } else if (pd2 == 0) {
      int prev_pp = 0;
      rc = c_low_is_pp_tok(prev_t, &prev_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (prev_pp) {
        stopped_at_pp = 1;
        break;
      }
      if (sk == CDD_TOKEN_SEMICOLON || sk == CDD_TOKEN_RBRACE) {
        break;
      }
      if (sk == CDD_TOKEN_COLON) {
        /* Stop at label / `case:` / `default:` colon (not ternary `? :`) */
        size_t qk;
        int has_q = 0;
        for (qk = blk_lb + 1; qk + 1 < stmt_s; qk++) {
          if (tree->base_tokens->tokens[qk].kind == CDD_TOKEN_SEMICOLON)
            has_q = 0;
          else if (tree->base_tokens->tokens[qk].length == 1 &&
                   tree->base_tokens->tokens[qk].start[0] == '?')
            has_q = 1;
        }
        if (!has_q)
          break;
      }
    }
    stmt_s--;
  }

  /* Detect unbraced `if (...) <stmt>`, `else <stmt>`, `else if (...) <stmt>`,
     `for (...) <stmt>`, `while (...) <stmt>`, `do <stmt>` so setup wraps
     `<stmt>` in `{ ... }` and never orphans `else`! */
  {
    size_t cs = stmt_s;
    for (;;) {
      const cdd_token_t *ct;
      int is_hdr_kw = 0;
      int eq_do = 0;
      rc = c_low_next_nz(tree->base_tokens->tokens, cs, cl_start, &cs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (cs >= cl_start)
        break;
      ct = &tree->base_tokens->tokens[cs];
      if (ct->kind == CDD_TOKEN_KEYWORD_ELSE) {
        in_unbraced_branch = 1;
        branch_hdr_end = cs;
        cs++;
        continue;
      }
      if (ct->kind == CDD_TOKEN_KEYWORD_IF) {
        is_hdr_kw = 1;
      } else {
        rc = c_low_tok_eq(ct, "while", &is_hdr_kw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_hdr_kw) {
          rc = c_low_tok_eq(ct, "for", &is_hdr_kw);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!is_hdr_kw) {
          rc = c_low_tok_eq(ct, "switch", &is_hdr_kw);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      if (is_hdr_kw) {
        size_t lp_h = 0;
        size_t rp_h = 0;
        rc = c_low_next_nz(tree->base_tokens->tokens, cs + 1, cl_start, &lp_h);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_find_matching_delim(tree->base_tokens->tokens, lp_h,
                                       tree->base_tokens->size, &rp_h);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (cl_start > rp_h) {
          in_unbraced_branch = 1;
          branch_hdr_end = rp_h;
          cs = rp_h + 1;
          continue;
        }
        break;
      }
      rc = c_low_tok_eq(ct, "do", &eq_do);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (eq_do) {
        in_unbraced_branch = 1;
        branch_hdr_end = cs;
        cs++;
        continue;
      }
      break;
    }
  }

  if (has_arr) {
    char elem_ty_buf[160];
    const char *arr_tail = ty_raw + br_idx;
    size_t pfx_len = br_idx;
    char *last_star;
    size_t elen;
    CDD_SNPRINTF(elem_ty_buf, sizeof(elem_ty_buf), "%.*s", (int)pfx_len,
                 ty_raw);
    elen = strlen(elem_ty_buf);
    while (elem_ty_buf[elen - 1] == ' ')
      elem_ty_buf[--elen] = '\0';
    last_star = strrchr(elem_ty_buf, '*');
    if (last_star != NULL) {
      /* Preserve pointee `const` (`const char *[]`); strip only post-`*`
         top-level pointer `const` (`const char *const[]`) */
      last_star[1] = '\0';
    } else {
      if (strncmp(elem_ty_buf, "const ", 6) == 0) {
        memmove(elem_ty_buf, elem_ty_buf + 6, strlen(elem_ty_buf + 6) + 1);
      }
      elen = strlen(elem_ty_buf);
      if (elen >= 6 && strcmp(elem_ty_buf + elen - 6, " const") == 0) {
        elem_ty_buf[elen - 6] = '\0';
      }
    }
    rc = c_low_sb_append_n(&top_sb, 4, " ", elem_ty_buf, " ", cl_name);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
    }
    if (strcmp(arr_tail, "[]") == 0 || strcmp(arr_tail, "[ ]") == 0) {
      int cnt = 0;
      int max_el = -1;
      size_t ck = lb + 1;
      while (ck < rb) {
        size_t ce = 0;
        size_t cnz = 0;
        rc =
            c_low_scan_init_item_end(tree->base_tokens->tokens, ck, rb, 0, &ce);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
        }
        rc = c_low_next_nz(tree->base_tokens->tokens, ck, ce, &cnz);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
        }
        if (cnz < ce) {
          if (tree->base_tokens->tokens[cnz].kind == CDD_TOKEN_LBRACKET) {
            size_t rbk = 0;
            size_t d3 = 0;
            int is_rng_c = 0;
            long lv = 0;
            int lok = 0;
            rc = c_low_find_matching_delim(tree->base_tokens->tokens, cnz, ce,
                                           &rbk);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
            }
            rc = c_low_find_range_ellipsis(tree->base_tokens->tokens, cnz + 1,
                                           rbk, &d3, &is_rng_c);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
            }
            rc = c_low_eval_const_int_expr(
                ctx, mac_tab, NULL, tree->base_tokens->tokens,
                is_rng_c ? (d3 + 3) : (cnz + 1), rbk, 0, &lv, &lok);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
            }
            if (lok && lv >= 0)
              cnt = (int)lv;
          }
          if (cnt > max_el)
            max_el = cnt;
          cnt++;
        }
        ck = (ce < rb) ? (ce + 1) : ce;
      }
      cnt = (max_el >= 0) ? (max_el + 1) : 1;
      rc = c_low_sb_append(&top_sb, "[");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
      }
      rc = c_low_sb_append_int(&top_sb, cnt);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
      }
      rc = c_low_sb_append(&top_sb, "];");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
      }
    } else {
      rc = c_low_sb_append_n(&top_sb, 2, arr_tail, ";");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
      }
    }
    rc = c_low_insert_after_lbrace(tree, &tree->base_tokens->tokens[blk_lb],
                                   top_sb.data);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
    }
    rc = c_low_sb_free(&top_sb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_emit_agg_leaf_assigns(&decl_sb, ctx, mac_tab, NULL, 0,
                                     elem_ty_buf, cl_name,
                                     tree->base_tokens->tokens, lb + 1, rb, 0);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
    }
  } else {
    char ty_buf[160];
    const char *ty_unqual;
    size_t tulen;
    cdd_cst_symbol_t *cl_sym = NULL;
    int cl_is_u = 0;
    int has_dot_cl = 0;
    int has_agg_shape = 0;
    int n_top_items = 0;
    size_t dk;
    CDD_SNPRINTF(ty_buf, sizeof(ty_buf), "%s", ty_raw);
    ty_unqual = ty_buf;
    if (strncmp(ty_unqual, "const ", 6) == 0)
      ty_unqual += 6;
    tulen = strlen(ty_unqual);
    if (tulen >= 6 && strcmp(ty_unqual + tulen - 6, " const") == 0 &&
        strchr(ty_unqual, '*') == NULL) {
      ty_buf[(size_t)(ty_unqual - ty_buf) + tulen - 6] = '\0';
    }
    {
      int bd_s = 0, pd_s = 0, at_st = 1;
      for (dk = lb + 1; dk < rb; dk++) {
        const cdd_token_t *dtk = &tree->base_tokens->tokens[dk];
        if (bd_s == 0 && pd_s == 0) {
          if (dtk->kind == CDD_TOKEN_COMMA) {
            at_st = 1;
            continue;
          }
          if (at_st) {
            n_top_items++;
            if (dtk->kind == CDD_TOKEN_DOT)
              has_dot_cl = 1;
            if (dtk->kind == CDD_TOKEN_LBRACKET ||
                dtk->kind == CDD_TOKEN_LBRACE)
              has_agg_shape = 1;
            at_st = 0;
          }
        }
        if (dtk->kind == CDD_TOKEN_LBRACE)
          bd_s++;
        else if (dtk->kind == CDD_TOKEN_RBRACE)
          bd_s--;
        else
          pd_s += C_LOW_TOK_NEST_DELTA(dtk->kind);
      }
      if (n_top_items >= 2)
        has_agg_shape = 1;
    }
    rc = c_low_sb_append_n(&top_sb, 5, " ", ty_unqual, " ", cl_name, ";");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
    }
    rc = c_low_insert_after_lbrace(tree, &tree->base_tokens->tokens[blk_lb],
                                   top_sb.data);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
    }
    rc = c_low_sb_free(&top_sb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_lookup_agg_sym(ctx, ty_unqual, &cl_sym, &cl_is_u);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (cl_sym == NULL && !has_dot_cl && !has_agg_shape &&
        strncmp(ty_unqual, "struct ", 7) != 0 &&
        strncmp(ty_unqual, "union ", 6) != 0) {
      /* Scalar compound literal `(int){ expr }` or `(int){}` */
      char *inner_b = NULL;
      const char *ev;
      rc =
          c_low_slice_text_dup(tree->base_tokens->tokens, lb + 1, rb, &inner_b);
      if (rc != CDD_C_SUCCESS)
        return rc;
      ev = (inner_b[0] != '\0') ? inner_b : "0";
      rc = c_low_sb_append_n(&decl_sb, 5, " ", cl_name, " = (", ev, ");");
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(inner_b);
        return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
      }
      C_CDD_FREE(inner_b);
    } else if (cl_sym == NULL && !has_dot_cl && has_agg_shape) {
      /* Unparsed external struct typedef with multi-item positional `{ ... }`
       */
      char ci_name[48];
      char *raw_init = NULL;
      CDD_SNPRINTF(ci_name, sizeof(ci_name), "__cdd_ci_%d", cid);
      rc = c_low_cl_init_text_dup(tree->base_tokens->tokens, lb, rb, &raw_init);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc =
          c_low_sb_append_n(&decl_sb, 11, " { ", ty_unqual, " ", ci_name, " = ",
                            raw_init, "; ", cl_name, " = ", ci_name, "; }");
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(raw_init);
        return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
      }
      C_CDD_FREE(raw_init);
    } else {
      char ci_name[48];
      int is_zb_cl = 0;
      CDD_SNPRINTF(ci_name, sizeof(ci_name), "__cdd_ci_%d", cid);
      rc = c_low_is_zero_brace_init(tree->base_tokens->tokens, lb, rb + 1,
                                    &is_zb_cl);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_sb_append_n(&decl_sb, 5, " { ", ty_unqual, " ", ci_name,
                             " = { 0 };");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
      }
      if (!is_zb_cl) {
        rc = c_low_emit_agg_leaf_assigns(
            &decl_sb, ctx, mac_tab, cl_sym, cl_is_u, NULL, ci_name,
            tree->base_tokens->tokens, lb + 1, rb, 1);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
        }
      }
      rc = c_low_sb_append_n(&decl_sb, 5, " ", cl_name, " = ", ci_name, "; }");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
      }
    }
  }

  if (decl_sb.len > 0) {
    if (in_unbraced_branch) {
      cdd_token_t *hdr_tok = &tree->base_tokens->tokens[branch_hdr_end];
      int already_wrapped =
          (memchr(hdr_tok->start, '{', hdr_tok->length) != NULL) ? 1 : 0;
      if (already_wrapped) {
        rc = c_low_append_tok(tree, hdr_tok, decl_sb.data);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
        }
      } else {
        size_t body_e = rb + 1;
        size_t close_nz = 0;
        size_t close_k;
        struct c_low_strbuf_t open_sb;
        memset(&open_sb, 0, sizeof(open_sb));
        rc = c_low_find_stmt_end(tree->base_tokens->tokens, branch_hdr_end + 1,
                                 tree->base_tokens->size, &body_e);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
        }
        rc = c_low_sb_append_n(&open_sb, 2, " {", decl_sb.data);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&open_sb),
                                                   c_low_sb_free(&decl_sb)));
        }
        rc = c_low_append_tok(tree, hdr_tok, open_sb.data);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&open_sb),
                                                   c_low_sb_free(&decl_sb)));
        }
        rc = c_low_sb_free(&open_sb);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
        }
        rc = c_low_prev_nz(tree->base_tokens->tokens, body_e, &close_nz);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
        }
        close_k = close_nz - 1;
        rc = c_low_replace_span(tree, cl_start, rb, cl_name);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
        }
        rc = c_low_append_tok(tree, &tree->base_tokens->tokens[close_k], " }");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
        }
        return c_low_sb_free(&decl_sb);
      }
    } else if (stopped_at_pp) {
      struct c_low_strbuf_t pp_sb;
      memset(&pp_sb, 0, sizeof(pp_sb));
      rc = c_low_sb_append_n(&pp_sb, 2, "\n", decl_sb.data);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            rc, cdd_c_keep_err(c_low_sb_free(&pp_sb), c_low_sb_free(&decl_sb)));
      }
      rc = c_low_append_tok(tree, &tree->base_tokens->tokens[stmt_s - 1],
                            pp_sb.data);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            rc, cdd_c_keep_err(c_low_sb_free(&pp_sb), c_low_sb_free(&decl_sb)));
      }
      rc = c_low_sb_free(&pp_sb);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
      }
    } else {
      rc = c_low_append_tok(tree, &tree->base_tokens->tokens[stmt_s - 1],
                            decl_sb.data);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
      }
    }
  }
  rc = c_low_sb_free(&decl_sb);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return c_low_replace_span(tree, cl_start, rb, cl_name);
}

/* See c_lowering_legacy_internal.h for `c_lower_compound_literals`
 * documentation. */
NO_DISCARD cdd_c_error_t c_lower_compound_literals(struct c_lowering_ctx_t *ctx,
                                                   int *out_mutated) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  int brace_d = 0;
  int init_bd = 0;
  size_t blk_lb_stack[64];
  int is_blk_stack[64];
  cdd_c_error_t rc;
  *out_mutated = 0;

  rc = c_low_collect_tu_macros_ctx(ctx, tree->base_tokens->tokens,
                                   tree->base_tokens->size,
                                   &ctx->tu_macro_store);
  if (rc != CDD_C_SUCCESS)
    return rc;
  ctx->active_tu_macros = &ctx->tu_macro_store;

  rc = c_low_lower_cl_macros(ctx, &ctx->tu_macro_store, out_mutated);
  if (rc != CDD_C_SUCCESS || *out_mutated)
    goto cleanup;

  for (i = 0; i + 3 < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    size_t cl_start = i;

    if (t->length == 0)
      continue;
    ctx->active_tok_idx = i;
    if (t->kind == CDD_TOKEN_LBRACE) {
      int is_blk = 1;
      if (init_bd > 0) {
        init_bd++;
        is_blk = 0;
      } else {
        size_t pk = i;
        size_t sk;
        while (pk > 0) {
          pk--;
          if (tree->base_tokens->tokens[pk].length > 0) {
            enum cdd_token_kind_t pkind = tree->base_tokens->tokens[pk].kind;
            if (pkind == CDD_TOKEN_ASSIGN || pkind == CDD_TOKEN_COMMA) {
              init_bd = 1;
              is_blk = 0;
            }
            break;
          }
        }
        /* Synthetic `{ Type __cdd_ci_N = { 0 }; ... }` sub-blocks must not
           trap hoisted `__cdd_cl_M` lifetimes of nested compound literals */
        for (sk = i + 1; is_blk && sk < tree->base_tokens->size && sk < i + 6;
             sk++) {
          const cdd_token_t *stk = &tree->base_tokens->tokens[sk];
          if (stk->kind == CDD_TOKEN_SEMICOLON || stk->kind == CDD_TOKEN_LBRACE)
            break;
          if (stk->length > 9 && memcmp(stk->start, "__cdd_ci_", 9) == 0) {
            is_blk = 0;
            break;
          }
        }
      }
      if (brace_d < 64) {
        blk_lb_stack[brace_d] = i;
        is_blk_stack[brace_d] = is_blk;
      }
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (init_bd > 0)
        init_bd--;
      if (brace_d > 0)
        brace_d--;
      continue;
    }
    if (t->kind != CDD_TOKEN_LPAREN)
      continue;

    /* Find previous non-empty token before `(` */
    {
      size_t prev_k = i;
      int has_prev = 0;
      while (prev_k > 0) {
        prev_k--;
        if (tree->base_tokens->tokens[prev_k].length > 0) {
          int prev_is_pp = 0;
          rc = c_low_is_pp_tok(&tree->base_tokens->tokens[prev_k], &prev_is_pp);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (!prev_is_pp) {
            has_prev = 1;
            break;
          }
        }
      }
      if (has_prev) {
        const cdd_token_t *pt = &tree->base_tokens->tokens[prev_k];
        int pt_is_id = 0;
        if (pt->kind == CDD_TOKEN_KEYWORD_IF)
          continue;
        /* Reject `BZ_API(fn)(void) { ... }` or `attr(x)(...) { ... }` at file
           scope: `(` preceded by `)` at `brace_d == 0` without `=` is a
           function declarator, never a compound literal! */
        if (brace_d == 0 && pt->kind == CDD_TOKEN_RPAREN) {
          size_t sc = prev_k;
          int seen_eq = 0;
          while (sc > 0 &&
                 tree->base_tokens->tokens[sc - 1].kind !=
                     CDD_TOKEN_SEMICOLON &&
                 tree->base_tokens->tokens[sc - 1].kind != CDD_TOKEN_RBRACE) {
            if (tree->base_tokens->tokens[sc - 1].kind == CDD_TOKEN_ASSIGN) {
              seen_eq = 1;
              break;
            }
            sc--;
          }
          if (!seen_eq)
            continue;
        }
        rc = c_low_is_ident_tok(pt, &pt_is_id);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (pt_is_id) {
          int eq_sz = 0;
          rc = c_low_tok_eq(pt, "sizeof", &eq_sz);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (!eq_sz) {
            int eq_cs = 0;
            rc = c_low_tok_eq(pt, "case", &eq_cs);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (eq_cs) {
              continue;
            } else {
              int non_cl = 0;
              const struct c_low_tu_macro_t *pm = NULL;
              int in_expr = (brace_d > 0);
              rc = c_low_is_non_cl_prefix_ident(pt, &non_cl);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (non_cl)
                continue;
              rc = c_low_find_macro(&ctx->tu_macro_store,
                                    (const char *)pt->start, pt->length, &pm);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (!in_expr) {
                size_t sc = prev_k;
                while (sc > 0 &&
                       tree->base_tokens->tokens[sc - 1].kind !=
                           CDD_TOKEN_SEMICOLON &&
                       tree->base_tokens->tokens[sc - 1].kind !=
                           CDD_TOKEN_RBRACE) {
                  if (tree->base_tokens->tokens[sc - 1].kind ==
                      CDD_TOKEN_ASSIGN) {
                    in_expr = 1;
                    break;
                  }
                  sc--;
                }
              }
              if ((pm && pm->is_func && pm->num_params == 1 &&
                   pm->body[0] == '(') ||
                  in_expr) {
                cl_start = prev_k;
              } else {
                continue;
              }
            }
          }
        }
      }
    }

    {
      size_t rp = 0;
      rc = c_low_find_matching_delim(tree->base_tokens->tokens, i,
                                     tree->base_tokens->size, &rp);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (rp > i + 1 && rp + 2 < tree->base_tokens->size &&
          tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_LBRACE) {
        char eval_ty[128];
        int is_tn = 0;
        const cdd_cst_scope_t *cl_sc = ctx->sem_env->global_scope;
        rc = c_low_scope_at_tok(ctx, cl_sc, i, &cl_sc);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_cst_eval_tokens_type(ctx->sem_env, cl_sc,
                                      &tree->base_tokens->tokens[i + 1],
                                      rp - (i + 1), CDD_CST_TYPE_MODE_EXACT,
                                      eval_ty, sizeof(eval_ty), &is_tn);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        /* `(void){ ... }` is NEVER a valid C compound literal */
        if (is_tn && strcmp(eval_ty, "void") == 0)
          is_tn = 0;
        if (!is_tn) {
          rc = c_low_is_syntactic_cl_typedef(cl_sc, tree->base_tokens->tokens,
                                             tree->base_tokens->size, i + 1, rp,
                                             &is_tn);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }

        if (is_tn) {
          size_t lb = rp + 1;
          size_t rb = lb + 1;
          int bd = 1;
          int has_top_semi = 0;
          while (rb < tree->base_tokens->size) {
            if (tree->base_tokens->tokens[rb].kind == CDD_TOKEN_LBRACE)
              bd++;
            else if (tree->base_tokens->tokens[rb].kind == CDD_TOKEN_RBRACE) {
              bd--;
              if (bd == 0)
                break;
            } else if (bd == 1 && tree->base_tokens->tokens[rb].kind ==
                                      CDD_TOKEN_SEMICOLON) {
              has_top_semi = 1;
            }
            rb++;
          }
          /* Function bodies `{ return ...; }` contain `;` at `bd == 1`, whereas
             initializer lists `{ ... }` never contain `;` at `bd == 1` */
          if (has_top_semi)
            continue;

          {
            int cid;
            char *ty_raw = NULL;
            char *init_s = NULL;
            char cl_name[48];
            size_t br_idx = 0;
            int has_arr = 0;
            char *lbr;

            rc = c_low_slice_text_dup(tree->base_tokens->tokens, i + 1, rp,
                                      &ty_raw);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            lbr = strchr(ty_raw, '[');
            if (lbr) {
              has_arr = 1;
              br_idx = (size_t)(lbr - ty_raw);
            }

            /* Unwrap file-scope / `static` by-value non-array, non-pointer
               `= (Type){ ... };` directly to `= { ... };` so C89 static
               constant initializers never reference a non-constant variable */
            if (!has_arr && strchr(ty_raw, '*') == NULL && cl_start == i) {
              int blk_chk = (brace_d <= 64 ? brace_d : 64) - 1;
              size_t wrap_l = cl_start;
              size_t wrap_r = rb;
              size_t p_eq = 0;
              size_t n_af = 0;
              while (blk_chk >= 0 && !is_blk_stack[blk_chk])
                blk_chk--;
              while (wrap_l > 0 &&
                     tree->base_tokens->tokens[wrap_l - 1].kind ==
                         CDD_TOKEN_LPAREN &&
                     tree->base_tokens->tokens[wrap_r + 1].kind ==
                         CDD_TOKEN_RPAREN) {
                wrap_l--;
                wrap_r++;
              }
              rc = c_low_prev_nz(tree->base_tokens->tokens, wrap_l, &p_eq);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(ty_raw);
                goto cleanup;
              }
              rc = c_low_next_nz(tree->base_tokens->tokens, wrap_r + 1,
                                 tree->base_tokens->size, &n_af);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(ty_raw);
                goto cleanup;
              }
              if (p_eq > 0 &&
                  tree->base_tokens->tokens[p_eq - 1].kind ==
                      CDD_TOKEN_ASSIGN &&
                  (tree->base_tokens->tokens[n_af].kind ==
                       CDD_TOKEN_SEMICOLON ||
                   tree->base_tokens->tokens[n_af].kind == CDD_TOKEN_COMMA)) {
                int is_st_init = (blk_chk < 0);
                if (!is_st_init) {
                  size_t sk = p_eq - 1;
                  while (sk > blk_lb_stack[blk_chk] &&
                         tree->base_tokens->tokens[sk - 1].kind !=
                             CDD_TOKEN_SEMICOLON) {
                    sk--;
                    if (tree->base_tokens->tokens[sk].length == 6 &&
                        memcmp(tree->base_tokens->tokens[sk].start, "static",
                               6) == 0) {
                      is_st_init = 1;
                      break;
                    }
                  }
                }
                if (is_st_init) {
                  C_CDD_FREE(ty_raw);
                  rc = c_low_replace_span(tree, wrap_l, rp, "");
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  if (wrap_r > rb) {
                    rc = c_low_replace_span(tree, rb + 1, wrap_r, "");
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                  }
                  *out_mutated = 1;
                  i = wrap_r;
                  continue;
                }
              }
            }

            cid = ++ctx->cl_idx;
            rc = c_low_cl_init_text_dup(tree->base_tokens->tokens, lb, rb,
                                        &init_s);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(ty_raw);
              goto cleanup;
            }
            CDD_SNPRINTF(cl_name, sizeof(cl_name), "__cdd_cl_%d", cid);

            {
              int blk_d = (brace_d <= 64 ? brace_d : 64) - 1;
              while (blk_d >= 0 && !is_blk_stack[blk_d])
                blk_d--;
              if (blk_d < 0) {
                rc = c_low_emit_file_scope_cl(ctx, &ctx->tu_macro_store,
                                              cl_start, lb, rb, ty_raw, has_arr,
                                              br_idx, init_s, cl_name);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(ty_raw);
                  C_CDD_FREE(init_s);
                  goto cleanup;
                }
              } else {
                rc = c_low_emit_block_scope_cl(
                    ctx, &ctx->tu_macro_store, blk_lb_stack[blk_d], cl_start,
                    lb, rb, ty_raw, has_arr, br_idx, cid, cl_name);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(ty_raw);
                  C_CDD_FREE(init_s);
                  goto cleanup;
                }
              }
            }
            C_CDD_FREE(ty_raw);
            C_CDD_FREE(init_s);
            *out_mutated = 1;
            i = rb;
          }
        }
      }
    }
  }

cleanup:;
  ctx->active_tu_macros = NULL;
  ctx->active_tok_idx = 0;
  return cdd_c_keep_err(rc, c_low_macro_tab_free(&ctx->tu_macro_store));
}
