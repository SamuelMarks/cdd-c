/**
 * @file msvc_port_llp64_taint.c
 * @brief LLP64 pointer-to-`long` / `unsigned long` lexical taint tracking,
 * `static` pointer-parameter co-widening, 1-hop arithmetic propagation, and
 * `struct` field promotion.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/msvc_port_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `msvc_port_llp64_taint.c`. */
#define C_LOW_FILE_SALT 0x33000
#endif

/*
 * @brief Records a pointer-tainted variable in `*io_vars` (deduplicated by
 * `(name, fn_id, blk_start, blk_end, is_ptr_slot)`).
 */
NO_DISCARD cdd_c_error_t
msvc_add_tainted_var(struct msvc_tainted_var_t **io_vars, size_t *io_count,
                     size_t *io_cap, const cdd_token_t *vt, size_t fn_id,
                     size_t blk_start, size_t blk_end, int is_ptr_slot) {
  size_t k;
  cdd_c_error_t rc;
  struct msvc_tainted_var_t *tainted_vars = *io_vars;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (k = 0; k < *io_count; k++) {
    if (tainted_vars[k].fn_id == fn_id &&
        tainted_vars[k].blk_start == blk_start &&
        tainted_vars[k].is_ptr_slot == is_ptr_slot &&
        strlen(tainted_vars[k].name) == vt->length &&
        memcmp(tainted_vars[k].name, vt->start, vt->length) == 0) {
      return CDD_C_SUCCESS;
    }
  }
  rc = msvc_vec_ensure_cap((void **)io_vars, *io_count, io_cap,
                           sizeof(**io_vars));
  if (rc != CDD_C_SUCCESS)
    return rc;
  tainted_vars = *io_vars;
  memcpy(tainted_vars[*io_count].name, vt->start, vt->length);
  tainted_vars[*io_count].name[vt->length] = '\0';
  tainted_vars[*io_count].fn_id = fn_id;
  tainted_vars[*io_count].blk_start = blk_start;
  tainted_vars[*io_count].blk_end = blk_end;
  tainted_vars[*io_count].is_ptr_slot = is_ptr_slot;
  (*io_count)++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Records a simultaneously widened `[unsigned] long *` parameter on a
 * TU-local `static` function so forward `static` prototypes are also widened.
 *
 * @param[in,out] io_list Dynamically grown static parameter table pointer.
 * @param[in,out] io_count Active entry count.
 * @param[in,out] io_cap Allocated entry capacity.
 * @param[in] fn_name Null-terminated TU-local `static` function name.
 * @param[in] param_idx 0-based parameter index.
 * @param[in] is_unsigned 1 for `uintptr_t *`, 0 for `intptr_t *`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_add_static_ptr_param(
    struct msvc_static_ptr_param_t **io_list, size_t *io_count, size_t *io_cap,
    const char *fn_name, size_t param_idx, int is_unsigned) {
  size_t k;
  cdd_c_error_t rc;
  struct msvc_static_ptr_param_t *arr = *io_list;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (k = 0; k < *io_count; k++) {
    if (arr[k].param_idx == param_idx && strcmp(arr[k].fn_name, fn_name) == 0)
      return CDD_C_SUCCESS;
  }
  rc = msvc_vec_ensure_cap((void **)io_list, *io_count, io_cap,
                           sizeof(**io_list));
  if (rc != CDD_C_SUCCESS)
    return rc;
  arr = *io_list;
  CDD_SNPRINTF(arr[*io_count].fn_name, sizeof(arr[*io_count].fn_name), "%s",
               fn_name);
  arr[*io_count].param_idx = param_idx;
  arr[*io_count].is_unsigned = is_unsigned;
  (*io_count)++;
  return CDD_C_SUCCESS;
}

/*
 * @brief Records a pointer-tainted `struct` or `union` member in `*io_flds`.
 */
NO_DISCARD cdd_c_error_t
msvc_add_tainted_fld(struct msvc_tainted_fld_t **io_flds, size_t *io_count,
                     size_t *io_cap, const cdd_token_t *ft, int is_ptr_slot) {
  size_t k;
  cdd_c_error_t rc;
  struct msvc_tainted_fld_t *tainted_flds = *io_flds;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (ft->length >= 48)
    return CDD_C_SUCCESS;
  for (k = 0; k < *io_count; k++) {
    if (tainted_flds[k].is_ptr_slot == is_ptr_slot &&
        strlen(tainted_flds[k].name) == ft->length &&
        memcmp(tainted_flds[k].name, ft->start, ft->length) == 0) {
      return CDD_C_SUCCESS;
    }
  }
  rc = msvc_vec_ensure_cap((void **)io_flds, *io_count, io_cap,
                           sizeof(**io_flds));
  if (rc != CDD_C_SUCCESS)
    return rc;
  tainted_flds = *io_flds;
  memcpy(tainted_flds[*io_count].name, ft->start, ft->length);
  tainted_flds[*io_count].name[ft->length] = '\0';
  tainted_flds[*io_count].is_ptr_slot = is_ptr_slot;
  (*io_count)++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Inspects a single declaration statement `toks[st_s..st_semi]` (at its
 * own brace/paren depth 0) for a variable declarator matching `vt` at or before
 * `max_decl_tok`.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] st_s Inclusive start index of statement.
 * @param[in] st_semi Inclusive end index (`;` token) of statement.
 * @param[in] max_decl_tok Maximum allowed declarator token index.
 * @param[in] vt Target variable identifier token.
 * @param[in,out] io_sc Populated on declaration match (`has_decl = 1`).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_check_stmt_declares_var(
    const cdd_token_t *toks, size_t total, size_t st_s, size_t st_semi,
    size_t max_decl_tok, const cdd_token_t *vt,
    struct msvc_var_scope_t *io_sc) {
  size_t k = st_s;
  int is_ctrl = 0;
  int is_ds = 0;
  int looks_decl = 0;
  int stmt_single_long = 0;
  int stmt_unsigned = 0;
  int sub_bd = 0;
  int sub_pd = 0;
  int in_head = 1;
  int in_init = 0;
  int stars = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (k < st_semi && toks[k].length == 0)
    k++;
  if (k >= st_semi)
    return CDD_C_SUCCESS;
  rc = msvc_is_non_decl_stmt_kw(&toks[k], &is_ctrl);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_ctrl)
    return CDD_C_SUCCESS;
  rc = msvc_is_decl_starter_kw(&toks[k], &is_ds);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_ds) {
    looks_decl = 1;
  } else if (toks[k].kind == CDD_TOKEN_IDENTIFIER) {
    size_t p = k + 1;
    while (
        p < st_semi &&
        (toks[p].length == 0 || toks[p].kind == CDD_TOKEN_STAR ||
         (toks[p].length == 5 && memcmp(toks[p].start, "const", 5) == 0) ||
         (toks[p].length == 8 && memcmp(toks[p].start, "volatile", 8) == 0))) {
      p++;
    }
    if (p < st_semi && toks[p].kind == CDD_TOKEN_IDENTIFIER &&
        (toks[p + 1].kind == CDD_TOKEN_SEMICOLON ||
         toks[p + 1].kind == CDD_TOKEN_ASSIGN ||
         toks[p + 1].kind == CDD_TOKEN_COMMA ||
         toks[p + 1].kind == CDD_TOKEN_LBRACKET)) {
      looks_decl = 1;
    }
  }
  if (!looks_decl)
    return CDD_C_SUCCESS;

  for (; k <= st_semi; k++) {
    enum cdd_token_kind_t kk = toks[k].kind;
    if (toks[k].length == 0)
      continue;
    if (kk == CDD_TOKEN_LBRACE) {
      sub_bd++;
      continue;
    }
    if (kk == CDD_TOKEN_RBRACE) {
      sub_bd--;
      in_head = 0;
      continue;
    }
    if (sub_bd > 0)
      continue;
    if (kk == CDD_TOKEN_LPAREN || kk == CDD_TOKEN_LBRACKET) {
      sub_pd++;
      continue;
    }
    if (kk == CDD_TOKEN_RPAREN || kk == CDD_TOKEN_RBRACKET) {
      sub_pd--;
      continue;
    }
    if (sub_pd > 0)
      continue;

    if (kk == CDD_TOKEN_COMMA || kk == CDD_TOKEN_SEMICOLON) {
      in_head = 0;
      in_init = 0;
      stars = 0;
      continue;
    }
    if (kk == CDD_TOKEN_ASSIGN) {
      in_head = 0;
      in_init = 1;
      continue;
    }
    if (in_init)
      continue;
    if (kk == CDD_TOKEN_STAR) {
      in_head = 0;
      stars++;
      continue;
    }
    if (in_head && toks[k].length == 4 &&
        memcmp(toks[k].start, "long", 4) == 0) {
      size_t sp_s = 0;
      size_t sp_e = 0;
      int is_u = 0;
      int is_ll = 0;
      rc = msvc_parse_long_type_span(toks, total, k, &sp_s, &sp_e, &is_u,
                                     &is_ll);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_ll) {
        stmt_single_long = 1;
        stmt_unsigned = is_u;
      }
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_IDENTIFIER && k <= max_decl_tok &&
        toks[k].length == vt->length &&
        memcmp(toks[k].start, vt->start, vt->length) == 0 &&
        (toks[k + 1].kind == CDD_TOKEN_SEMICOLON ||
         toks[k + 1].kind == CDD_TOKEN_ASSIGN ||
         toks[k + 1].kind == CDD_TOKEN_COMMA ||
         toks[k + 1].kind == CDD_TOKEN_LBRACKET)) {
      io_sc->has_decl = 1;
      io_sc->is_param = 0;
      if (stmt_single_long && toks[k + 1].kind != CDD_TOKEN_LBRACKET &&
          stars <= 1) {
        io_sc->is_single_long = 1;
        io_sc->is_unsigned_long = stmt_unsigned;
        io_sc->is_ptr_slot = (stars == 1) ? 1 : 0;
      }
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans a single lexical scope `[sc_s, sc_e]` at its direct brace depth
 * for a parameter or variable declaration of `vt` (at or before
 * `max_decl_tok`).
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] sc_s Inclusive start token index of scope.
 * @param[in] sc_e Inclusive end token index of scope.
 * @param[in] max_decl_tok Maximum allowed declarator token index.
 * @param[in] sc_kind Scope kind: 0 = `{ ... }` block or file scope, 1 =
 * function root (`[fn->start_tok, fn->end_tok]`), 2 = `for (...)` header.
 * @param[in] body_lb_tok Function body `{` index when `sc_kind == 1`.
 * @param[in] vt Target variable identifier token.
 * @param[in,out] io_sc Populated with `has_decl = 1` on match.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_scan_scope_decl_of_var(
    const cdd_token_t *toks, size_t total, size_t sc_s, size_t sc_e,
    size_t max_decl_tok, int sc_kind, size_t body_lb_tok, const cdd_token_t *vt,
    struct msvc_var_scope_t *io_sc) {
  size_t scan_s;
  size_t scan_e;
  size_t st_s;
  size_t k;
  struct msvc_pp_bd_t sub_pp;
  int pd = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (sc_kind == 1) {
    /* 1. Function parameter list `(param0, param1, ...)` */
    static const char *const k_ue_tags[] = {"union", "enum"};
    static const char *const k_cv_quals[] = {"const", "volatile"};
    size_t p_lp = sc_s;
    int ppd = 1;
    size_t ps;
    while (toks[p_lp].kind != CDD_TOKEN_LPAREN)
      p_lp++;
    ps = p_lp + 1;
    for (k = p_lp + 1; ppd > 0; k++) {
      if (toks[k].kind == CDD_TOKEN_LPAREN) {
        ppd++;
      } else if (toks[k].kind == CDD_TOKEN_RPAREN) {
        ppd--;
      }
      if ((ppd == 1 && toks[k].kind == CDD_TOKEN_COMMA) || ppd == 0) {
        size_t pk;
        for (pk = ps; pk < k; pk++) {
          if (toks[pk].kind == CDD_TOKEN_IDENTIFIER &&
              toks[pk].length == vt->length &&
              memcmp(toks[pk].start, vt->start, vt->length) == 0 && pk > ps &&
              (pk + 1 == k || toks[pk + 1].kind == CDD_TOKEN_LBRACKET)) {
            int is_tag = (toks[pk - 1].kind == CDD_TOKEN_KEYWORD_STRUCT);
            if (!is_tag) {
              rc = msvc_tok_in_words(&toks[pk - 1], k_ue_tags, 2, &is_tag);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (!is_tag) {
              size_t lk;
              io_sc->has_decl = 1;
              io_sc->is_param = 1;
              for (lk = ps; lk < pk; lk++) {
                if (toks[lk].length == 4 &&
                    memcmp(toks[lk].start, "long", 4) == 0) {
                  size_t sp_s = 0;
                  size_t sp_e = 0;
                  int is_u = 0;
                  int is_ll = 0;
                  rc = msvc_parse_long_type_span(toks, total, lk, &sp_s, &sp_e,
                                                 &is_u, &is_ll);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (!is_ll && pk + 1 == k) {
                    size_t sk;
                    int stars = 0;
                    int bad_tok = 0;
                    for (sk = sp_e + 1; sk < pk; sk++) {
                      int is_cv = 0;
                      rc = msvc_tok_in_words(&toks[sk], k_cv_quals, 2, &is_cv);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      if (is_cv)
                        continue;
                      if (toks[sk].kind == CDD_TOKEN_STAR)
                        stars++;
                      else
                        bad_tok = 1;
                    }
                    if (!bad_tok && stars <= 1) {
                      io_sc->is_single_long = 1;
                      io_sc->is_unsigned_long = is_u;
                      io_sc->is_ptr_slot = (stars == 1) ? 1 : 0;
                    }
                  }
                  break;
                }
              }
              return CDD_C_SUCCESS;
            }
          }
        }
        ps = k + 1;
      }
    }
    scan_s = body_lb_tok + 1;
    scan_e = sc_e - 1;
  } else if (sc_kind == 2) {
    /* 2. `for ( <init_decl> ; ... )` header init clause */
    int fpd = 0;
    size_t init_s = sc_s + 2;
    for (k = sc_s + 2;; k++) {
      if (toks[k].kind == CDD_TOKEN_LPAREN)
        fpd++;
      else if (toks[k].kind == CDD_TOKEN_RPAREN) {
        if (fpd == 0)
          break;
        fpd--;
      } else if (fpd == 0 && toks[k].kind == CDD_TOKEN_SEMICOLON) {
        return msvc_check_stmt_declares_var(toks, total, init_s, k,
                                            max_decl_tok, vt, io_sc);
      }
    }
    return CDD_C_SUCCESS;
  } else {
    scan_s = (toks[sc_s].kind == CDD_TOKEN_LBRACE) ? (sc_s + 1) : sc_s;
    scan_e = (toks[sc_e].kind == CDD_TOKEN_RBRACE) ? (sc_e - 1) : sc_e;
  }

  memset(&sub_pp, 0, sizeof(sub_pp));
  st_s = scan_s;
  for (k = scan_s; k <= scan_e; k++) {
    enum cdd_token_kind_t kk = toks[k].kind;
    int prev_bd = sub_pp.bd;
    int is_agg_def = 0;
    if (kk == CDD_TOKEN_LBRACE && prev_bd == 0 && pd == 0) {
      /* Check if `{` belongs to `struct`/`union`/`enum` specifier inside a
         variable declaration (`struct S { int x; } var;`) vs a block/fn body */
      size_t bk;
      for (bk = st_s; bk < k; bk++) {
        if (toks[bk].kind == CDD_TOKEN_KEYWORD_STRUCT ||
            (toks[bk].length == 5 && memcmp(toks[bk].start, "union", 5) == 0) ||
            (toks[bk].length == 4 && memcmp(toks[bk].start, "enum", 4) == 0) ||
            toks[bk].kind == CDD_TOKEN_ASSIGN) {
          is_agg_def = 1;
          break;
        }
      }
    }
    rc = msvc_pp_brace_step(&sub_pp, &toks[k]);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (prev_bd == 0 && sub_pp.bd == 1 && !is_agg_def) {
      /* Entered nested compound block or function body: reset statement start
         when it closes */
      st_s = total;
      continue;
    }
    if (prev_bd > 0 && sub_pp.bd == 0) {
      if (st_s == total)
        st_s = k + 1;
      continue;
    }
    if (sub_pp.bd > 0)
      continue;
    if (kk >= CDD_TOKEN_PREPROC_INCLUDE && kk <= CDD_TOKEN_PREPROC_PRAGMA) {
      if (st_s == k)
        st_s = k + 1;
      continue;
    }
    if (kk == CDD_TOKEN_LPAREN || kk == CDD_TOKEN_LBRACKET) {
      pd++;
      continue;
    }
    if (kk == CDD_TOKEN_RPAREN || kk == CDD_TOKEN_RBRACKET) {
      if (pd > 0)
        pd--;
      continue;
    }
    if (pd > 0)
      continue;
    if (kk == CDD_TOKEN_COLON && k == st_s + 1 &&
        toks[st_s].kind == CDD_TOKEN_IDENTIFIER) {
      /* Statement label `lbl:` */
      st_s = k + 1;
      continue;
    }
    if (kk == CDD_TOKEN_SEMICOLON) {
      if (st_s <= max_decl_tok) {
        rc = msvc_check_stmt_declares_var(toks, total, st_s, k, max_decl_tok,
                                          vt, io_sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (io_sc->has_decl)
          return CDD_C_SUCCESS;
      }
      st_s = k + 1;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Resolves the innermost declaring lexical scope `(fn_id, blk_start,
 * blk_end)` of variable `vt` referenced or declared at `tok_idx`. Never treats
 * `brace_depth > 0` as a file-scope global variable when `fn_id == 0`.
 */
NO_DISCARD cdd_c_error_t msvc_resolve_var_scope(
    const cdd_token_t *toks, size_t total,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns, size_t tok_idx,
    const cdd_token_t *vt, struct msvc_var_scope_t *out_sc) {
  size_t fn_id = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(out_sc, 0, sizeof(*out_sc));
  if (vt->length >= 64)
    return CDD_C_SUCCESS;

  rc = msvc_get_fn_id_at(fn_ranges, num_fns, tok_idx, &fn_id);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (fn_id == 0) {
    struct msvc_pp_bd_t pp;
    size_t k;
    memset(&pp, 0, sizeof(pp));
    for (k = 0; k < tok_idx; k++) {
      rc = msvc_pp_brace_step(&pp, &toks[k]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (pp.bd != 0) {
      /* Inside an unindexed brace block (`brace_depth > 0`): NEVER treat as
         file-scope global! */
      out_sc->found_scope = 0;
      return CDD_C_SUCCESS;
    }
    out_sc->found_scope = 1;
    out_sc->fn_id = 0;
    out_sc->blk_start = 0;
    out_sc->blk_end = total - 1;
    return msvc_scan_scope_decl_of_var(toks, total, 0, total - 1, total, 0, 0,
                                       vt, out_sc);
  }

  {
    const struct msvc_fn_range_t *fn = &fn_ranges[fn_id - 1];
    size_t enc_s[32];
    size_t enc_e[32];
    int enc_kind[32];
    size_t num_enc = 1;
    size_t k;
    size_t ei;

    enc_s[0] = fn->start_tok;
    enc_e[0] = fn->end_tok;
    enc_kind[0] = 1;

    for (k = fn->body_lb_tok + 1; k < fn->end_tok; k++) {
      if ((toks[k].length == 3 && memcmp(toks[k].start, "for", 3) == 0) &&
          toks[k + 1].kind == CDD_TOKEN_LPAREN) {
        size_t rp = k + 2;
        int fpd = 1;
        while (rp < fn->end_tok && fpd > 0) {
          if (toks[rp].kind == CDD_TOKEN_LPAREN)
            fpd++;
          else if (toks[rp].kind == CDD_TOKEN_RPAREN)
            fpd--;
          rp++;
        }
        if (fpd == 0) {
          size_t fe = rp;
          if (toks[rp].kind == CDD_TOKEN_LBRACE) {
            struct msvc_pp_bd_t fpp;
            memset(&fpp, 0, sizeof(fpp));
            fpp.bd = 1;
            fe = rp + 1;
            while (1) {
              rc = msvc_pp_brace_step(&fpp, &toks[fe]);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (fpp.bd == 0)
                break;
              fe++;
            }
          } else {
            int spd = 0;
            while (fe < fn->end_tok) {
              if (toks[fe].kind == CDD_TOKEN_LPAREN)
                spd++;
              else if (toks[fe].kind == CDD_TOKEN_RPAREN && spd > 0)
                spd--;
              else if (spd == 0 && toks[fe].kind == CDD_TOKEN_SEMICOLON)
                break;
              fe++;
            }
          }
          if (k <= tok_idx && tok_idx <= fe && num_enc < 32) {
            enc_s[num_enc] = k;
            enc_e[num_enc] = fe;
            enc_kind[num_enc] = 2;
            num_enc++;
          }
        }
      } else if (toks[k].kind == CDD_TOKEN_LBRACE) {
        struct msvc_pp_bd_t bpp;
        size_t rb = k + 1;
        memset(&bpp, 0, sizeof(bpp));
        bpp.bd = 1;
        while (rb < fn->end_tok) {
          rc = msvc_pp_brace_step(&bpp, &toks[rb]);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (bpp.bd == 0)
            break;
          rb++;
        }
        if (k <= tok_idx && tok_idx <= rb && num_enc < 32) {
          enc_s[num_enc] = k;
          enc_e[num_enc] = rb;
          enc_kind[num_enc] = 0;
          num_enc++;
        }
      }
    }

    for (ei = num_enc; ei > 0; ei--) {
      size_t idx_e = ei - 1;
      rc = msvc_scan_scope_decl_of_var(toks, total, enc_s[idx_e], enc_e[idx_e],
                                       tok_idx, enc_kind[idx_e],
                                       fn->body_lb_tok, vt, out_sc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (out_sc->has_decl) {
        out_sc->found_scope = 1;
        out_sc->fn_id = fn_id;
        out_sc->blk_start = enc_s[idx_e];
        out_sc->blk_end = enc_e[idx_e];
        return CDD_C_SUCCESS;
      }
    }

    /* Not declared in any enclosing block/param of `fn_id`: check file scope */
    out_sc->found_scope = 1;
    out_sc->fn_id = 0;
    out_sc->blk_start = 0;
    out_sc->blk_end = total - 1;
    return msvc_scan_scope_decl_of_var(toks, total, 0, total - 1, total, 0, 0,
                                       vt, out_sc);
  }
}

/**
 * @brief Checks if `[expr_s, expr_e]` is the entire `out_arg_idx`-th argument
 * of a direct function call `callee_ident(...)`, returning `out_callee_tok`.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] expr_s Inclusive start index of argument expression (`&var`).
 * @param[in] expr_e Inclusive end index of argument expression.
 * @param[out] out_is_call_arg Set to 1 if entire direct call argument.
 * @param[out] out_callee_tok Receives callee identifier token pointer.
 * @param[out] out_arg_idx Receives 0-based argument index.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_find_direct_call_arg_ctx(
    const cdd_token_t *toks, size_t total, size_t expr_s, size_t expr_e,
    int *out_is_call_arg, const cdd_token_t **out_callee_tok,
    size_t *out_arg_idx) {
  size_t prev_i = expr_s;
  size_t next_i = expr_e + 1;
  size_t scan;
  int pd = 0;
  size_t commas = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_call_arg = 0;
  *out_callee_tok = NULL;
  *out_arg_idx = 0;
  if (prev_i == 0 || next_i >= total)
    return CDD_C_SUCCESS;
  if (!(toks[prev_i - 1].kind == CDD_TOKEN_LPAREN ||
        toks[prev_i - 1].kind == CDD_TOKEN_COMMA) ||
      !(toks[next_i].kind == CDD_TOKEN_COMMA ||
        toks[next_i].kind == CDD_TOKEN_RPAREN)) {
    return CDD_C_SUCCESS;
  }
  scan = prev_i - 1;
  while (1) {
    enum cdd_token_kind_t sk = toks[scan].kind;
    if (sk == CDD_TOKEN_RPAREN || sk == CDD_TOKEN_RBRACKET) {
      pd++;
    } else if (sk == CDD_TOKEN_LBRACKET) {
      if (pd == 0)
        return CDD_C_SUCCESS;
      pd--;
    } else if (sk == CDD_TOKEN_LPAREN) {
      if (pd == 0) {
        if (scan > 0 && toks[scan - 1].kind == CDD_TOKEN_IDENTIFIER &&
            (scan < 2 || (toks[scan - 2].kind != CDD_TOKEN_DOT &&
                          toks[scan - 2].kind != CDD_TOKEN_ARROW))) {
          *out_is_call_arg = 1;
          *out_callee_tok = &toks[scan - 1];
          *out_arg_idx = commas;
        }
        return CDD_C_SUCCESS;
      }
      pd--;
    } else if (pd == 0 && sk == CDD_TOKEN_COMMA) {
      commas++;
    } else if (pd == 0 && (sk == CDD_TOKEN_SEMICOLON ||
                           sk == CDD_TOKEN_LBRACE || sk == CDD_TOKEN_RBRACE)) {
      return CDD_C_SUCCESS;
    }
    if (scan == 0)
      break;
    scan--;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Leaf scan checking all unary `&<vt>` uses within `v_sc`: returns
 * `*out_safe = 1` if no disqualifying `&<vt>` exists (ignoring calls to
 * `allow_fn_name` at `allow_param_idx`), or sets `*out_cand_static_fn_id` if
 * the only `&<vt>` uses are direct arguments to a single TU-local `static`
 * function.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] vt Target variable identifier token.
 * @param[in] v_sc Resolved variable scope of `vt`.
 * @param[in] allow_fn_name Optional TU-local static callee name to permit.
 * @param[in] allow_param_idx Parameter index permitted on `allow_fn_name`.
 * @param[out] out_safe Set to 1 if all `&<vt>` uses are safe.
 * @param[out] out_cand_static_fn_id 1-based static callee ID if candidate.
 * @param[out] out_cand_param_idx 0-based parameter index on static callee.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_check_var_addr_uses_leaf(
    const cdd_token_t *toks, size_t total,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns,
    cdd_cst_scope_env_t *sem_env, const cdd_token_t *vt,
    const struct msvc_var_scope_t *v_sc, const char *allow_fn_name,
    size_t allow_param_idx, int *out_safe, size_t *out_cand_static_fn_id,
    size_t *out_cand_param_idx) {
  size_t ak;
  size_t cand_fn = 0;
  size_t cand_pidx = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_safe = 0;
  *out_cand_static_fn_id = 0;
  *out_cand_param_idx = 0;

  for (ak = v_sc->blk_start; ak <= v_sc->blk_end; ak++) {
    size_t open_i = ak;
    size_t close_i = ak;
    size_t amp_i;
    int is_unary = 0;
    struct msvc_var_scope_t use_sc;
    int is_call_arg = 0;
    const cdd_token_t *callee_t = NULL;
    size_t arg_idx = 0;

    if (toks[ak].kind != CDD_TOKEN_IDENTIFIER ||
        toks[ak].length != vt->length ||
        memcmp(toks[ak].start, vt->start, vt->length) != 0) {
      continue;
    }
    if (ak > 0 && (toks[ak - 1].kind == CDD_TOKEN_DOT ||
                   toks[ak - 1].kind == CDD_TOKEN_ARROW)) {
      continue;
    }
    while (open_i > 0 && close_i + 1 < total &&
           toks[open_i - 1].kind == CDD_TOKEN_LPAREN &&
           toks[close_i + 1].kind == CDD_TOKEN_RPAREN) {
      open_i--;
      close_i++;
    }
    amp_i = open_i;
    if (amp_i == 0 || toks[amp_i - 1].length != 1 ||
        toks[amp_i - 1].start[0] != '&') {
      continue;
    }
    amp_i--;
    rc = msvc_is_unary_amp(toks, amp_i, sem_env, &is_unary);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_unary)
      continue;

    rc = msvc_resolve_var_scope(toks, total, fn_ranges, num_fns, ak, vt,
                                &use_sc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (use_sc.fn_id != v_sc->fn_id || use_sc.blk_start != v_sc->blk_start) {
      continue;
    }

    /* Explicit `(intptr_t *)&var` or `(uintptr_t *)&var` is already 64-bit */
    if (amp_i >= 4 && toks[amp_i - 1].kind == CDD_TOKEN_RPAREN &&
        toks[amp_i - 2].kind == CDD_TOKEN_STAR &&
        toks[amp_i - 4].kind == CDD_TOKEN_LPAREN &&
        ((toks[amp_i - 3].length == 8 &&
          memcmp(toks[amp_i - 3].start, "intptr_t", 8) == 0) ||
         (toks[amp_i - 3].length == 9 &&
          memcmp(toks[amp_i - 3].start, "uintptr_t", 9) == 0))) {
      continue;
    }

    rc = msvc_find_direct_call_arg_ctx(toks, total, amp_i, close_i,
                                       &is_call_arg, &callee_t, &arg_idx);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_call_arg) {
      size_t fi;
      if (allow_fn_name != NULL && arg_idx == allow_param_idx &&
          strlen(allow_fn_name) == callee_t->length &&
          memcmp(callee_t->start, allow_fn_name, callee_t->length) == 0) {
        continue;
      }
      if (allow_fn_name == NULL) {
        size_t matched_static = 0;
        for (fi = 0; fi < num_fns; fi++) {
          if (fn_ranges[fi].is_static &&
              strlen(fn_ranges[fi].name) == callee_t->length &&
              memcmp(fn_ranges[fi].name, callee_t->start, callee_t->length) ==
                  0) {
            matched_static = fi + 1;
            break;
          }
        }
        if (matched_static > 0 && (cand_fn == 0 || (cand_fn == matched_static &&
                                                    cand_pidx == arg_idx))) {
          cand_fn = matched_static;
          cand_pidx = arg_idx;
          continue;
        }
      }
    }
    return CDD_C_SUCCESS;
  }

  if (cand_fn > 0) {
    *out_cand_static_fn_id = cand_fn;
    *out_cand_param_idx = cand_pidx;
    return CDD_C_SUCCESS;
  }
  *out_safe = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Validates and simultaneously widens a TU-local `static` function's
 * `[unsigned] long *` parameter at `param_idx` together with all caller `&var`
 * arguments across the TU.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] static_fn_id 1-based function ID of TU-local `static` function.
 * @param[in] param_idx 0-based parameter index on `static_fn_id`.
 * @param[in,out] io_vars Dynamically grown tainted variable table.
 * @param[in,out] io_num_vars Active tainted variable count.
 * @param[in,out] io_cap_vars Allocated tainted variable capacity.
 * @param[in,out] io_sp_list Dynamically grown static pointer-parameter table.
 * @param[in,out] io_num_sp Active static pointer-parameter count.
 * @param[in,out] io_cap_sp Allocated static pointer-parameter capacity.
 * @param[out] out_ok Set to 1 if simultaneous widening succeeded.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_try_widen_static_ptr_param(
    const cdd_token_t *toks, size_t total,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns,
    cdd_cst_scope_env_t *sem_env, size_t static_fn_id, size_t param_idx,
    struct msvc_tainted_var_t **io_vars, size_t *io_num_vars,
    size_t *io_cap_vars, struct msvc_static_ptr_param_t **io_sp_list,
    size_t *io_num_sp, size_t *io_cap_sp, int *out_ok) {
  const struct msvc_fn_range_t *cfn = &fn_ranges[static_fn_id - 1];
  const cdd_token_t *param_vt = NULL;
  int param_is_unsigned = 0;
  size_t p_lp;
  size_t k;
  const cdd_token_t *caller_vts[16];
  struct msvc_var_scope_t caller_scs[16];
  size_t num_callers = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_ok = 0;

  /* 1. Locate `param_idx` on `cfn` and verify `[unsigned] long *<param_vt>` */
  p_lp = cfn->start_tok;
  while (toks[p_lp].kind != CDD_TOKEN_LPAREN)
    p_lp++;
  {
    int ppd = 1;
    size_t ps = p_lp + 1;
    size_t cur_p = 0;
    for (k = p_lp + 1; ppd > 0; k++) {
      if (toks[k].kind == CDD_TOKEN_LPAREN)
        ppd++;
      else if (toks[k].kind == CDD_TOKEN_RPAREN)
        ppd--;
      if ((ppd == 1 && toks[k].kind == CDD_TOKEN_COMMA) || ppd == 0) {
        if (cur_p == param_idx) {
          size_t lk;
          if (k >= ps + 3 && toks[k - 1].kind == CDD_TOKEN_IDENTIFIER &&
              toks[k - 2].kind == CDD_TOKEN_STAR) {
            for (lk = ps; lk + 2 <= k; lk++) {
              if (toks[lk].length == 4 &&
                  memcmp(toks[lk].start, "long", 4) == 0) {
                size_t sp_s = 0;
                size_t sp_e = 0;
                int is_u = 0;
                int is_ll = 0;
                rc = msvc_parse_long_type_span(toks, total, lk, &sp_s, &sp_e,
                                               &is_u, &is_ll);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (!is_ll && sp_e + 1 == k - 2) {
                  param_vt = &toks[k - 1];
                  param_is_unsigned = is_u;
                }
                break;
              }
            }
          }
          break;
        }
        cur_p++;
        ps = k + 1;
      }
    }
  }
  if (param_vt == NULL)
    return CDD_C_SUCCESS;

  /* 2. Ensure `param_vt` inside `cfn` is not passed to another function call or
        assigned as a `long *` pointer value (only dereferenced/tested) */
  for (k = cfn->body_lb_tok + 1; k < cfn->end_tok; k++) {
    if (toks[k].kind == CDD_TOKEN_IDENTIFIER &&
        toks[k].length == param_vt->length &&
        memcmp(toks[k].start, param_vt->start, param_vt->length) == 0 &&
        !(toks[k - 1].kind == CDD_TOKEN_DOT ||
          toks[k - 1].kind == CDD_TOKEN_ARROW)) {
      int is_ca = 0;
      const cdd_token_t *ct = NULL;
      size_t ai = 0;
      rc = msvc_find_direct_call_arg_ctx(toks, total, k, k, &is_ca, &ct, &ai);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_ca || toks[k - 1].kind == CDD_TOKEN_ASSIGN)
        return CDD_C_SUCCESS;
    }
  }

  /* 3. Inspect all call sites of `cfn->name(...)` across the TU */
  for (k = 0; k + 2 < total; k++) {
    size_t fn_at_k = 0;
    size_t ak;
    int apd;
    size_t cur_a;
    size_t as_k;
    if (toks[k].kind != CDD_TOKEN_IDENTIFIER ||
        toks[k].length != strlen(cfn->name) ||
        memcmp(toks[k].start, cfn->name, toks[k].length) != 0 ||
        toks[k + 1].kind != CDD_TOKEN_LPAREN) {
      continue;
    }
    if (k > 0 && (toks[k - 1].kind == CDD_TOKEN_DOT ||
                  toks[k - 1].kind == CDD_TOKEN_ARROW)) {
      continue;
    }
    rc = msvc_get_fn_id_at(fn_ranges, num_fns, k, &fn_at_k);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (fn_at_k == 0 || k < fn_ranges[fn_at_k - 1].body_lb_tok)
      continue; /* declaration, prototype, or function definition header */

    apd = 1;
    cur_a = 0;
    as_k = k + 2;
    for (ak = k + 2; ak < total && apd > 0; ak++) {
      if (toks[ak].kind == CDD_TOKEN_LPAREN)
        apd++;
      else if (toks[ak].kind == CDD_TOKEN_RPAREN)
        apd--;
      if ((apd == 1 && toks[ak].kind == CDD_TOKEN_COMMA) || apd == 0) {
        if (cur_a == param_idx) {
          size_t a_s = as_k;
          size_t a_e = ak;
          if (a_e == a_s + 1 &&
              ((toks[a_s].length == 1 && toks[a_s].start[0] == '0') ||
               (toks[a_s].length == 4 &&
                memcmp(toks[a_s].start, "NULL", 4) == 0))) {
            /* NULL / 0 pointer literal is compatible */
          } else if (a_e >= a_s + 2 && toks[a_s].length == 1 &&
                     toks[a_s].start[0] == '&') {
            size_t vs_i = a_s + 1;
            size_t ve_i = a_e - 1;
            struct msvc_var_scope_t c_sc;
            int c_safe = 0;
            size_t d_fn = 0;
            size_t d_pi = 0;
            while (vs_i < ve_i && toks[vs_i].kind == CDD_TOKEN_LPAREN &&
                   toks[ve_i].kind == CDD_TOKEN_RPAREN) {
              vs_i++;
              ve_i--;
            }
            if (vs_i != ve_i || toks[vs_i].kind != CDD_TOKEN_IDENTIFIER ||
                num_callers >= 16) {
              return CDD_C_SUCCESS;
            }
            rc = msvc_resolve_var_scope(toks, total, fn_ranges, num_fns, vs_i,
                                        &toks[vs_i], &c_sc);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!c_sc.found_scope || !c_sc.is_single_long || c_sc.is_ptr_slot ||
                c_sc.is_unsigned_long != param_is_unsigned) {
              return CDD_C_SUCCESS;
            }
            rc = msvc_check_var_addr_uses_leaf(
                toks, total, fn_ranges, num_fns, sem_env, &toks[vs_i], &c_sc,
                cfn->name, param_idx, &c_safe, &d_fn, &d_pi);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!c_safe)
              return CDD_C_SUCCESS;
            caller_vts[num_callers] = &toks[vs_i];
            caller_scs[num_callers] = c_sc;
            num_callers++;
          } else {
            return CDD_C_SUCCESS;
          }
          break;
        }
        cur_a++;
        as_k = ak + 1;
      }
    }
  }

  /* 4. Commit parameter, static prototype entry, and all caller `&var`s */
  rc = msvc_add_tainted_var(io_vars, io_num_vars, io_cap_vars, param_vt,
                            static_fn_id, cfn->start_tok, cfn->end_tok, 1);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = msvc_add_static_ptr_param(io_sp_list, io_num_sp, io_cap_sp, cfn->name,
                                 param_idx, param_is_unsigned);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (k = 0; k < num_callers; k++) {
    rc = msvc_add_tainted_var(io_vars, io_num_vars, io_cap_vars, caller_vts[k],
                              caller_scs[k].fn_id, caller_scs[k].blk_start,
                              caller_scs[k].blk_end, 0);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  *out_ok = 1;
  return CDD_C_SUCCESS;
}

/*
 * @brief Determines whether `[unsigned] long` variable `vt` in `v_sc` can be
 * safely widened to `[u]intptr_t` without causing `C4133` pointer mismatches,
 * simultaneously widening TU-local `static` `[unsigned] long *` callees when
 * valid.
 */
NO_DISCARD cdd_c_error_t msvc_can_widen_var_with_static(
    const cdd_token_t *toks, size_t total,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns,
    cdd_cst_scope_env_t *sem_env, const cdd_token_t *vt,
    const struct msvc_var_scope_t *v_sc, int want_ptr_slot,
    struct msvc_tainted_var_t **io_vars, size_t *io_num_vars,
    size_t *io_cap_vars, struct msvc_static_ptr_param_t **io_sp_list,
    size_t *io_num_sp, size_t *io_cap_sp, int *out_can_widen) {
  int safe = 0;
  size_t cand_fn = 0;
  size_t cand_pidx = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_can_widen = 0;
  if (!v_sc->found_scope || !v_sc->is_single_long ||
      v_sc->is_ptr_slot != want_ptr_slot) {
    return CDD_C_SUCCESS;
  }
  if (want_ptr_slot) {
    if (v_sc->is_param) {
      const struct msvc_fn_range_t *pfn = &fn_ranges[v_sc->fn_id - 1];
      size_t p_lp = pfn->start_tok;
      int ppd = 1;
      size_t ps;
      size_t cur_p = 0;
      size_t found_p = 0;
      size_t k;
      if (!pfn->is_static)
        return CDD_C_SUCCESS;
      while (toks[p_lp].kind != CDD_TOKEN_LPAREN)
        p_lp++;
      ps = p_lp + 1;
      for (k = p_lp + 1; ppd > 0; k++) {
        if (toks[k].kind == CDD_TOKEN_LPAREN)
          ppd++;
        else if (toks[k].kind == CDD_TOKEN_RPAREN)
          ppd--;
        if ((ppd == 1 && toks[k].kind == CDD_TOKEN_COMMA) || ppd == 0) {
          size_t pk;
          for (pk = ps; pk < k; pk++) {
            if (toks[pk].kind == CDD_TOKEN_IDENTIFIER &&
                toks[pk].length == vt->length &&
                memcmp(toks[pk].start, vt->start, vt->length) == 0) {
              found_p = cur_p;
              ppd = 0;
              break;
            }
          }
          cur_p++;
          ps = k + 1;
        }
      }
      return msvc_try_widen_static_ptr_param(
          toks, total, fn_ranges, num_fns, sem_env, v_sc->fn_id, found_p,
          io_vars, io_num_vars, io_cap_vars, io_sp_list, io_num_sp, io_cap_sp,
          out_can_widen);
    }
    {
      size_t k;
      for (k = v_sc->blk_start; k + 2 <= v_sc->blk_end; k++) {
        size_t other_idx = 0;
        int has_other = 0;
        if (toks[k + 1].kind != CDD_TOKEN_ASSIGN)
          continue;
        if (toks[k].kind == CDD_TOKEN_IDENTIFIER &&
            toks[k].length == vt->length &&
            memcmp(toks[k].start, vt->start, vt->length) == 0 &&
            toks[k - 1].kind != CDD_TOKEN_DOT &&
            toks[k - 1].kind != CDD_TOKEN_ARROW &&
            toks[k + 2].kind == CDD_TOKEN_IDENTIFIER) {
          other_idx = k + 2;
          has_other = 1;
        } else if (toks[k + 2].kind == CDD_TOKEN_IDENTIFIER &&
                   toks[k + 2].length == vt->length &&
                   memcmp(toks[k + 2].start, vt->start, vt->length) == 0 &&
                   toks[k].kind == CDD_TOKEN_IDENTIFIER) {
          other_idx = k;
          has_other = 1;
        }
        if (has_other) {
          struct msvc_var_scope_t other_sc;
          rc = msvc_resolve_var_scope(toks, total, fn_ranges, num_fns,
                                      other_idx, &toks[other_idx], &other_sc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (other_sc.is_single_long && other_sc.is_ptr_slot) {
            return CDD_C_SUCCESS;
          }
        }
      }
    }
    *out_can_widen = 1;
    return CDD_C_SUCCESS;
  }

  rc = msvc_check_var_addr_uses_leaf(toks, total, fn_ranges, num_fns, sem_env,
                                     vt, v_sc, NULL, 0, &safe, &cand_fn,
                                     &cand_pidx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (safe) {
    *out_can_widen = 1;
    return CDD_C_SUCCESS;
  }
  if (cand_fn > 0) {
    return msvc_try_widen_static_ptr_param(toks, total, fn_ranges, num_fns,
                                           sem_env, cand_fn, cand_pidx, io_vars,
                                           io_num_vars, io_cap_vars, io_sp_list,
                                           io_num_sp, io_cap_sp, out_can_widen);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Propagates 1-hop pointer-width arithmetic taint across `[unsigned]
 * long` assignments/initializers (`unsigned long next = ((uintptr_t)eip + sz) &
 * ...; unsigned long end = next + 64;`), ensuring chained address variables
 * widen to `uintptr_t`/`intptr_t` before `printf` and declaration passes.
 *
 * @param[in] toks Base token array.
 * @param[in] n_toks Total token count.
 * @param[in] fn_ranges Function spans in the TU.
 * @param[in] num_fns Number of function spans.
 * @param[in] sem_env Semantic scope environment.
 * @param[in,out] io_tainted_vars Dynamic tainted-variable array.
 * @param[in,out] io_num_tainted_vars Count of tainted variables.
 * @param[in,out] io_cap_tainted_vars Capacity of tainted variables.
 * @param[in,out] io_static_params Dynamic static-pointer-parameter array.
 * @param[in,out] io_num_static_params Count of widened static params.
 * @param[in,out] io_cap_static_params Capacity of widened static params.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_propagate_1hop_llp64_taint(
    const cdd_token_t *toks, size_t n_toks,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns,
    cdd_cst_scope_env_t *sem_env, struct msvc_tainted_var_t **io_tainted_vars,
    size_t *io_num_tainted_vars, size_t *io_cap_tainted_vars,
    struct msvc_static_ptr_param_t **io_static_params,
    size_t *io_num_static_params, size_t *io_cap_static_params) {
  int pass;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (pass = 0; pass < 2; pass++) {
    size_t before_cnt = *io_num_tainted_vars;
    size_t k;
    for (k = 1; k + 2 < n_toks; k++) {
      if (toks[k].kind == CDD_TOKEN_ASSIGN &&
          toks[k - 1].kind == CDD_TOKEN_IDENTIFIER &&
          !(k >= 2 && (toks[k - 2].kind == CDD_TOKEN_DOT ||
                       toks[k - 2].kind == CDD_TOKEN_ARROW ||
                       toks[k - 2].kind == CDD_TOKEN_STAR))) {
        const cdd_token_t *lhs_t = &toks[k - 1];
        struct msvc_var_scope_t lhs_sc;
        size_t rk = k + 1;
        int rpd = 0;
        int rhs_has_iptr = 0;
        int rhs_is_bool_or_narrow = 0;

        /* Skip if `=` is actually `+=`, `&=`, etc. (still ok to inspect, or
           `==` which is CDD_TOKEN_EQ anyway). If narrowed `(long)(intptr_t)`,
           skip propagation. */
        if (k + 4 < n_toks && toks[k + 1].kind == CDD_TOKEN_LPAREN &&
            ((toks[k + 2].length == 4 &&
              memcmp(toks[k + 2].start, "long", 4) == 0) ||
             (toks[k + 2].length == 8 &&
              memcmp(toks[k + 2].start, "unsigned", 8) == 0 &&
              toks[k + 3].length == 4 &&
              memcmp(toks[k + 3].start, "long", 4) == 0) ||
             toks[k + 2].kind == CDD_TOKEN_KEYWORD_INT)) {
          rhs_is_bool_or_narrow = 1;
        }

        while (rk < n_toks && !rhs_is_bool_or_narrow) {
          const cdd_token_t *rt = &toks[rk];
          if (rt->kind == CDD_TOKEN_LPAREN || rt->kind == CDD_TOKEN_LBRACKET) {
            /* Skip function call argument lists `fn(...)` and `sizeof(...)` */
            if (rk > k + 1 && toks[rk - 1].kind == CDD_TOKEN_IDENTIFIER) {
              int cpd = 1;
              rk++;
              while (rk < n_toks && cpd > 0) {
                if (toks[rk].kind == CDD_TOKEN_LPAREN ||
                    toks[rk].kind == CDD_TOKEN_LBRACKET)
                  cpd++;
                else if (toks[rk].kind == CDD_TOKEN_RPAREN ||
                         toks[rk].kind == CDD_TOKEN_RBRACKET)
                  cpd--;
                rk++;
              }
              continue;
            }
            rpd++;
          } else if (rt->kind == CDD_TOKEN_RPAREN ||
                     rt->kind == CDD_TOKEN_RBRACKET) {
            if (rpd == 0)
              break;
            rpd--;
          } else if (rpd == 0 && (rt->kind == CDD_TOKEN_SEMICOLON ||
                                  rt->kind == CDD_TOKEN_COMMA)) {
            break;
          } else if (rpd == 0 &&
                     (rt->kind == CDD_TOKEN_EQ || rt->kind == CDD_TOKEN_NEQ ||
                      ((rt->kind == CDD_TOKEN_LT || rt->kind == CDD_TOKEN_GT) &&
                       !(rk + 1 < n_toks && toks[rk + 1].kind == rt->kind &&
                         toks[rk + 1].leading_trivia == NULL) &&
                       toks[rk - 1].kind != rt->kind))) {
            rhs_is_bool_or_narrow = 1;
            break;
          }
          if ((rt->length == 8 && memcmp(rt->start, "intptr_t", 8) == 0) ||
              (rt->length == 9 && memcmp(rt->start, "uintptr_t", 9) == 0)) {
            rhs_has_iptr = 1;
          } else if (rt->kind == CDD_TOKEN_IDENTIFIER && *io_num_tainted_vars) {
            struct msvc_var_scope_t r_sc;
            size_t tv;
            rc = msvc_resolve_var_scope(toks, n_toks, fn_ranges, num_fns, rk,
                                        rt, &r_sc);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (r_sc.found_scope) {
              for (tv = 0; tv < *io_num_tainted_vars; tv++) {
                if ((*io_tainted_vars)[tv].is_ptr_slot == 0 &&
                    (*io_tainted_vars)[tv].fn_id == r_sc.fn_id &&
                    (*io_tainted_vars)[tv].blk_start == r_sc.blk_start &&
                    strlen((*io_tainted_vars)[tv].name) == rt->length &&
                    memcmp((*io_tainted_vars)[tv].name, rt->start,
                           rt->length) == 0) {
                  rhs_has_iptr = 1;
                  break;
                }
              }
            }
          }
          rk++;
        }

        if (rhs_has_iptr && !rhs_is_bool_or_narrow) {
          rc = msvc_resolve_var_scope(toks, n_toks, fn_ranges, num_fns, k - 1,
                                      lhs_t, &lhs_sc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (lhs_sc.found_scope && lhs_sc.is_single_long &&
              !lhs_sc.is_ptr_slot) {
            int can_w = 0;
            rc = msvc_can_widen_var_with_static(
                toks, n_toks, fn_ranges, num_fns, sem_env, lhs_t, &lhs_sc, 0,
                io_tainted_vars, io_num_tainted_vars, io_cap_tainted_vars,
                io_static_params, io_num_static_params, io_cap_static_params,
                &can_w);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (can_w) {
              rc = msvc_add_tainted_var(
                  io_tainted_vars, io_num_tainted_vars, io_cap_tainted_vars,
                  lhs_t, lhs_sc.fn_id, lhs_sc.blk_start, lhs_sc.blk_end, 0);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
    }
    if (*io_num_tainted_vars == before_cnt)
      break;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Collects `(void *)` / `labs` / ternary pointer taint, propagates 1-hop
 * arithmetic taint, and widens tainted `struct`/`union` `long` fields.
 */
NO_DISCARD cdd_c_error_t msvc_ext_collect_void_ptr_and_field_taint(
    cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    /* `labs(<expr_with_intptr>)` -> `__awm_iptr_abs((intptr_t)(<expr>))` */
    if (t->kind == CDD_TOKEN_IDENTIFIER && t->length == 4 &&
        memcmp(t->start, "labs", 4) == 0 && i + 2 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      size_t rp = i + 2;
      int pd = 1;
      int has_iptr = 0;
      while (rp < tree->base_tokens->size) {
        const cdd_token_t *at = &tree->base_tokens->tokens[rp];
        if (at->kind == CDD_TOKEN_LPAREN)
          pd++;
        else if (at->kind == CDD_TOKEN_RPAREN) {
          pd--;
          if (pd == 0)
            break;
        } else if ((at->length == 8 && memcmp(at->start, "intptr_t", 8) == 0) ||
                   (at->length == 9 &&
                    memcmp(at->start, "uintptr_t", 9) == 0)) {
          has_iptr = 1;
        }
        rp++;
      }
      if (has_iptr && rp < tree->base_tokens->size) {
        ctx->needs_stdint = 1;
        ctx->needs_iptr_abs = 1;
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                     "__awm_iptr_abs", 14);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }

    /* `(void *)<ident>` / `(void *)*<ident>` / `(void *)*<obj>->fld` */
    if (t->kind == CDD_TOKEN_LPAREN && i + 4 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].length == 4 &&
        memcmp(tree->base_tokens->tokens[i + 1].start, "void", 4) == 0 &&
        tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_STAR &&
        tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_RPAREN) {
      size_t vs = i + 4;
      size_t ve = vs + 1;
      int v_deref = 0;
      if (tree->base_tokens->tokens[vs].kind == CDD_TOKEN_STAR &&
          vs + 1 < tree->base_tokens->size) {
        v_deref = 1;
        vs++;
      }
      rc = msvc_scan_cast_operand_end(tree->base_tokens->tokens,
                                      tree->base_tokens->size, vs, &ve);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (ve == vs + 1 &&
          tree->base_tokens->tokens[vs].kind == CDD_TOKEN_IDENTIFIER) {
        struct msvc_var_scope_t v_sc;
        rc = msvc_resolve_var_scope(
            tree->base_tokens->tokens, tree->base_tokens->size, ctx->fn_ranges,
            ctx->num_fns, vs, &tree->base_tokens->tokens[vs], &v_sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (v_sc.found_scope && v_sc.is_single_long &&
            v_sc.is_ptr_slot == v_deref) {
          int can_w_v = 0;
          rc = msvc_can_widen_var_with_static(
              tree->base_tokens->tokens, tree->base_tokens->size,
              ctx->fn_ranges, ctx->num_fns, ctx->sem_env,
              &tree->base_tokens->tokens[vs], &v_sc, v_deref,
              &ctx->tainted_vars, &ctx->num_tainted_vars,
              &ctx->cap_tainted_vars, &ctx->static_ptr_params,
              &ctx->num_static_ptr_params, &ctx->cap_static_ptr_params,
              &can_w_v);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (can_w_v) {
            rc = msvc_add_tainted_var(
                &ctx->tainted_vars, &ctx->num_tainted_vars,
                &ctx->cap_tainted_vars, &tree->base_tokens->tokens[vs],
                v_sc.fn_id, v_sc.blk_start, v_sc.blk_end, v_deref);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            ctx->needs_stdint = 1;
            rc = msvc_replace_token_span(tree, i, i + 3,
                                         v_sc.is_unsigned_long
                                             ? "(void *)(uintptr_t)"
                                             : "(void *)(intptr_t)");
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      } else if (ve >= vs + 3 &&
                 (tree->base_tokens->tokens[ve - 2].kind == CDD_TOKEN_ARROW ||
                  tree->base_tokens->tokens[ve - 2].kind == CDD_TOKEN_DOT) &&
                 tree->base_tokens->tokens[ve - 1].kind ==
                     CDD_TOKEN_IDENTIFIER) {
        rc = msvc_add_tainted_fld(&ctx->tainted_flds, &ctx->num_tainted_flds,
                                  &ctx->cap_tainted_flds,
                                  &tree->base_tokens->tokens[ve - 1], v_deref);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }

    /* Ternary `? (uintptr_t)... : <ident>` taints `<ident>` (`ls.c` `zprint`)
     */
    if (t->length == 1 && t->start[0] == '?' &&
        i + 4 < tree->base_tokens->size) {
      size_t ck = i + 1;
      int saw_iptr = 0;
      int cpd = 0;
      while (ck < tree->base_tokens->size) {
        const cdd_token_t *ct = &tree->base_tokens->tokens[ck];
        if (ct->kind == CDD_TOKEN_LPAREN)
          cpd++;
        else if (ct->kind == CDD_TOKEN_RPAREN) {
          if (cpd == 0)
            break;
          cpd--;
        } else if (cpd == 0 && ct->kind == CDD_TOKEN_COLON) {
          break;
        }
        if ((ct->length == 8 && memcmp(ct->start, "intptr_t", 8) == 0) ||
            (ct->length == 9 && memcmp(ct->start, "uintptr_t", 9) == 0)) {
          saw_iptr = 1;
        }
        ck++;
      }
      if (saw_iptr && ck + 1 < tree->base_tokens->size &&
          tree->base_tokens->tokens[ck].kind == CDD_TOKEN_COLON &&
          tree->base_tokens->tokens[ck + 1].kind == CDD_TOKEN_IDENTIFIER) {
        struct msvc_var_scope_t t_sc;
        int can_w_t = 0;
        rc = msvc_resolve_var_scope(
            tree->base_tokens->tokens, tree->base_tokens->size, ctx->fn_ranges,
            ctx->num_fns, ck + 1, &tree->base_tokens->tokens[ck + 1], &t_sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = msvc_can_widen_var_with_static(
            tree->base_tokens->tokens, tree->base_tokens->size, ctx->fn_ranges,
            ctx->num_fns, ctx->sem_env, &tree->base_tokens->tokens[ck + 1],
            &t_sc, 0, &ctx->tainted_vars, &ctx->num_tainted_vars,
            &ctx->cap_tainted_vars, &ctx->static_ptr_params,
            &ctx->num_static_ptr_params, &ctx->cap_static_ptr_params, &can_w_t);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (can_w_t) {
          rc = msvc_add_tainted_var(
              &ctx->tainted_vars, &ctx->num_tainted_vars,
              &ctx->cap_tainted_vars, &tree->base_tokens->tokens[ck + 1],
              t_sc.fn_id, t_sc.blk_start, t_sc.blk_end, 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }

  /* Propagate 1-hop pointer-width arithmetic taint (`next` -> `end`) */
  rc = msvc_propagate_1hop_llp64_taint(
      tree->base_tokens->tokens, tree->base_tokens->size, ctx->fn_ranges,
      ctx->num_fns, ctx->sem_env, &ctx->tainted_vars, &ctx->num_tainted_vars,
      &ctx->cap_tainted_vars, &ctx->static_ptr_params,
      &ctx->num_static_ptr_params, &ctx->cap_static_ptr_params);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* Promote pointer-tainted `struct`/`union` `long *` and `long` fields
     (including sibling `union { long l; ... }` slots inside a pointer-slot
     struct such as `toybox` `lib/args.c` `struct opts`). */
  if (ctx->num_tainted_flds > 0) {
    size_t si = 0;
    while (si < tree->base_tokens->size) {
      const cdd_token_t *stk = &tree->base_tokens->tokens[si];
      if ((stk->kind == CDD_TOKEN_KEYWORD_STRUCT ||
           (stk->length == 5 && memcmp(stk->start, "union", 5) == 0)) &&
          si + 2 < tree->base_tokens->size &&
          (tree->base_tokens->tokens[si + 1].kind == CDD_TOKEN_LBRACE ||
           tree->base_tokens->tokens[si + 2].kind == CDD_TOKEN_LBRACE)) {
        size_t lb_idx =
            (tree->base_tokens->tokens[si + 1].kind == CDD_TOKEN_LBRACE)
                ? (si + 1)
                : (si + 2);
        size_t rb_idx = lb_idx + 1;
        int sbd = 1;
        int struct_has_ptr_slot = 0;
        size_t fk;
        while (rb_idx < tree->base_tokens->size) {
          if (tree->base_tokens->tokens[rb_idx].kind == CDD_TOKEN_LBRACE)
            sbd++;
          else if (tree->base_tokens->tokens[rb_idx].kind == CDD_TOKEN_RBRACE) {
            sbd--;
            if (sbd == 0)
              break;
          }
          rb_idx++;
        }
        for (fk = lb_idx + 1; fk + 2 < rb_idx; fk++) {
          if (tree->base_tokens->tokens[fk].length == 4 &&
              memcmp(tree->base_tokens->tokens[fk].start, "long", 4) == 0) {
            size_t fs_s = 0;
            size_t fs_e = 0;
            int fs_u = 0;
            int fs_ll = 0;
            rc = msvc_parse_long_type_span(tree->base_tokens->tokens,
                                           tree->base_tokens->size, fk, &fs_s,
                                           &fs_e, &fs_u, &fs_ll);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!fs_ll && fs_e + 2 < rb_idx &&
                tree->base_tokens->tokens[fs_e + 1].kind == CDD_TOKEN_STAR &&
                tree->base_tokens->tokens[fs_e + 2].kind ==
                    CDD_TOKEN_IDENTIFIER) {
              const cdd_token_t *fnm = &tree->base_tokens->tokens[fs_e + 2];
              size_t tfi;
              for (tfi = 0; tfi < ctx->num_tainted_flds; tfi++) {
                if (ctx->tainted_flds[tfi].is_ptr_slot &&
                    strlen(ctx->tainted_flds[tfi].name) == fnm->length &&
                    memcmp(ctx->tainted_flds[tfi].name, fnm->start,
                           fnm->length) == 0) {
                  struct_has_ptr_slot = 1;
                  break;
                }
              }
            }
          }
        }
        sbd = 1;
        for (fk = lb_idx + 1; fk + 1 < rb_idx; fk++) {
          cdd_token_t *ftk = &tree->base_tokens->tokens[fk];
          if (ftk->kind == CDD_TOKEN_LBRACE) {
            sbd++;
          } else if (ftk->kind == CDD_TOKEN_RBRACE) {
            sbd--;
          } else if (ftk->length == 4 && memcmp(ftk->start, "long", 4) == 0) {
            size_t fs_s = 0;
            size_t fs_e = 0;
            int fs_u = 0;
            int fs_ll = 0;
            rc = msvc_parse_long_type_span(tree->base_tokens->tokens,
                                           tree->base_tokens->size, fk, &fs_s,
                                           &fs_e, &fs_u, &fs_ll);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!fs_ll && fs_e + 1 < rb_idx) {
              const cdd_token_t *aft = &tree->base_tokens->tokens[fs_e + 1];
              int want_ptr =
                  (aft->kind == CDD_TOKEN_STAR && fs_e + 2 < rb_idx &&
                   tree->base_tokens->tokens[fs_e + 2].kind ==
                       CDD_TOKEN_IDENTIFIER);
              int want_val = (aft->kind == CDD_TOKEN_IDENTIFIER);
              const cdd_token_t *fnm =
                  want_ptr ? &tree->base_tokens->tokens[fs_e + 2] : aft;
              int do_widen = 0;
              if (want_ptr || want_val) {
                size_t tfi;
                for (tfi = 0; tfi < ctx->num_tainted_flds; tfi++) {
                  if (ctx->tainted_flds[tfi].is_ptr_slot ==
                          (want_ptr ? 1 : 0) &&
                      strlen(ctx->tainted_flds[tfi].name) == fnm->length &&
                      memcmp(ctx->tainted_flds[tfi].name, fnm->start,
                             fnm->length) == 0) {
                    do_widen = 1;
                    break;
                  }
                }
                if (!do_widen && want_val && struct_has_ptr_slot && sbd >= 2) {
                  do_widen = 1;
                  rc = msvc_add_tainted_fld(&ctx->tainted_flds,
                                            &ctx->num_tainted_flds,
                                            &ctx->cap_tainted_flds, fnm, 0);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
              }
              if (do_widen) {
                ctx->needs_stdint = 1;
                rc = msvc_replace_token_span(tree, fs_s, fs_e,
                                             fs_u ? "uintptr_t" : "intptr_t");
                if (rc != CDD_C_SUCCESS)
                  return rc;
                fk = fs_e;
              }
            }
          }
        }
        si = rb_idx + 1;
        continue;
      }
      si++;
    }
  }

  return CDD_C_SUCCESS;
}
