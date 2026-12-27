/**
 * @file msvc_port_float_math.c
 * @brief Narrowing scalar conversion casts (`C4244`/`C4267`) and
 * signed/unsigned comparison casts (`C4018`/`C4389`).
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/msvc_port_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `msvc_port_float_math.c`. */
#define C_LOW_FILE_SALT 0x39000
#endif

/*
 * @brief Eliminates `C4018` / `C4389` / `-Wsign-compare` signed/unsigned
 * comparison mismatches by casting negative sentinels (`ml == -1` ->
 * `ml == (size_t)-1`) and inserting ISO C usual-arithmetic-conversion casts on
 * mixed signed/unsigned comparisons (`7.6.6`).
 */
NO_DISCARD cdd_c_error_t msvc_fix_signed_unsigned_comparisons(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env,
    const struct msvc_tu_macro_info_t *minfo) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  struct msvc_pp_bd_t pp;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(&pp, 0, sizeof(pp));

  for (i = 1; i + 1 < total; i++) {
    size_t op_s = 0;
    size_t op_e = 0;
    size_t lhs_s;
    size_t rhs_e;
    int pd;
    int is_pp = 0;
    struct msvc_scalar_type_t l_ty;
    struct msvc_scalar_type_t r_ty;
    int l_nn = 0;
    int l_neg = 0;
    int r_nn = 0;
    int r_neg = 0;

    if (toks[i].length == 0)
      continue;
    rc = msvc_pp_brace_step(&pp, &toks[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pp.bd <= 0)
      continue;
    rc = c_low_is_pp_tok(&toks[i], &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp)
      continue;

    if (toks[i].kind == CDD_TOKEN_EQ || toks[i].kind == CDD_TOKEN_NEQ) {
      op_s = i;
      op_e = i + 1;
    } else if (toks[i].kind == CDD_TOKEN_LT || toks[i].kind == CDD_TOKEN_GT) {
      if ((toks[i + 1].kind == toks[i].kind &&
           toks[i + 1].leading_trivia == NULL) ||
          (toks[i - 1].kind == toks[i].kind &&
           toks[i].leading_trivia == NULL)) {
        continue;
      }
      op_s = i;
      op_e = (toks[i + 1].kind == CDD_TOKEN_ASSIGN) ? (i + 2) : (i + 1);
    } else {
      continue;
    }

    lhs_s = op_s;
    pd = 0;
    for (;;) {
      size_t p = lhs_s - 1;
      int delta;
      if (toks[p].length == 0) {
        lhs_s--;
        continue;
      }
      delta = C_LOW_TOK_NEST_DELTA(toks[p].kind);
      if (delta < 0) {
        pd++;
      } else if (delta > 0) {
        if (pd == 0)
          break;
        pd--;
      } else if (pd == 0) {
        int bnd = 0;
        rc = msvc_is_expr_prec_bound(toks, total, p, 1, &bnd);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (bnd)
          break;
      }
      lhs_s--;
    }

    rhs_e = op_e;
    pd = 0;
    while (rhs_e < total) {
      int delta;
      if (toks[rhs_e].length == 0) {
        rhs_e++;
        continue;
      }
      delta = C_LOW_TOK_NEST_DELTA(toks[rhs_e].kind);
      if (delta > 0) {
        pd++;
      } else if (delta < 0) {
        if (pd == 0)
          break;
        pd--;
      } else if (pd == 0) {
        int bnd = 0;
        rc = msvc_is_expr_prec_bound(toks, total, rhs_e, 1, &bnd);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (bnd)
          break;
      }
      rhs_e++;
    }

    if (lhs_s >= op_s || rhs_e <= op_e)
      continue;

    rc = msvc_eval_span_scalar_type_ex(toks, fn_ranges, num_fns, sem_env, minfo,
                                       lhs_s, op_s, &l_ty, &l_nn, &l_neg);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = msvc_eval_span_scalar_type_ex(toks, fn_ranges, num_fns, sem_env, minfo,
                                       op_e, rhs_e, &r_ty, &r_nn, &r_neg);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (l_ty.kind != 1 || r_ty.kind != 1)
      continue;

    if (l_ty.is_unsigned && (l_ty.rank >= 40 || l_ty.is_wint) && r_neg) {
      char cpfx[112];
      CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)", l_ty.surface);
      rc = msvc_wrap_nz_span(tree, op_e, rhs_e, cpfx, "");
      if (rc != CDD_C_SUCCESS)
        return rc;
      i = rhs_e - 1;
      continue;
    }
    if (r_ty.is_unsigned && (r_ty.rank >= 40 || r_ty.is_wint) && l_neg) {
      char cpfx[112];
      CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)", r_ty.surface);
      rc = msvc_wrap_nz_span(tree, lhs_s, op_s, cpfx, "");
      if (rc != CDD_C_SUCCESS)
        return rc;
      i = rhs_e - 1;
      continue;
    }

    if (l_ty.rank < 40) {
      l_ty.rank = 40;
      l_ty.is_unsigned = 0;
    }
    if (r_ty.rank < 40) {
      r_ty.rank = 40;
      r_ty.is_unsigned = 0;
    }
    if (l_ty.is_unsigned != r_ty.is_unsigned) {
      const struct msvc_scalar_type_t *u_ty = l_ty.is_unsigned ? &l_ty : &r_ty;
      const struct msvc_scalar_type_t *s_ty = l_ty.is_unsigned ? &r_ty : &l_ty;
      int s_nn = l_ty.is_unsigned ? r_nn : l_nn;
      size_t u_s = l_ty.is_unsigned ? lhs_s : op_e;
      size_t u_e = l_ty.is_unsigned ? op_s : rhs_e;
      size_t s_s = l_ty.is_unsigned ? op_e : lhs_s;
      size_t s_e = l_ty.is_unsigned ? rhs_e : op_s;
      if (s_nn != 1) {
        if (u_ty->rank == 40 && s_ty->rank == 45) {
          rc = msvc_wrap_nz_span(tree, u_s, u_e, "(unsigned long)(", ")");
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = msvc_wrap_nz_span(tree, s_s, s_e, "(unsigned long)(", ")");
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rhs_e - 1;
        } else if (u_ty->rank >= s_ty->rank) {
          char cpfx[116];
          CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)(", u_ty->surface);
          rc = msvc_wrap_nz_span(tree, s_s, s_e, cpfx, ")");
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rhs_e - 1;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Determines whether converting source expression `src_ty` to target
 * scalar type `dst_ty` requires an explicit `(TargetType)(expr)` cast under
 * MSVC `/W4 /WX` & `/RTCc` (`C4244`, `C4267`, `C4245`, `7.6.5`).
 *
 * @param[in] dst_ty Target scalar type classification.
 * @param[in] src_ty Source expression scalar type classification.
 * @param[in] src_nn Non-zero (`1` literal, `2` runtime boolean/bounded) if
 * source has a non-negative integer/char/boolean range.
 * @param[in] src_neg 1 if source is a negative integer literal (`-1`, `-2`).
 * @param[out] out_need Set to 1 if explicit `(TargetType)` cast is required.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_needs_narrowing_cast(const struct msvc_scalar_type_t *dst_ty,
                          const struct msvc_scalar_type_t *src_ty, int src_nn,
                          int src_neg, int *out_need) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_need = 0;
  if ((dst_ty->kind != 1 && dst_ty->kind != 2) ||
      (src_ty->kind != 1 && src_ty->kind != 2) || dst_ty->rank <= 5) {
    return CDD_C_SUCCESS;
  }
  if (dst_ty->kind == 1 && dst_ty->is_unsigned && src_neg) {
    *out_need = 1;
    return CDD_C_SUCCESS;
  }
  if (src_ty->kind == 2 && dst_ty->kind == 1) {
    *out_need = 1;
    return CDD_C_SUCCESS;
  }
  if (src_ty->kind == 2 && src_ty->rank > dst_ty->rank) {
    *out_need = 1;
    return CDD_C_SUCCESS;
  }
  if (src_ty->kind == 1 && dst_ty->kind == 1 && !src_nn &&
      ((src_ty->rank >= 60 && dst_ty->rank <= 45) ||
       (dst_ty->rank <= 20 && src_ty->rank > dst_ty->rank))) {
    *out_need = 1;
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_needs_narrowing_cast`. */
#define msvc_needs_narrowing_cast(dst, src, nn, neg, out_need)                 \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      msvc_needs_narrowing_cast((dst), (src), (nn), (neg), (out_need)))
#endif

/**
 * @brief Inserts `(TargetType)(init)` narrowing casts on scalar variable
 * initializers in `decls[0..ndecls)`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] cur_sc Active lexical scope.
 * @param[in] bty Base type specifier string.
 * @param[in] decls Extracted variable declarators.
 * @param[in] ndecls Number of declarators in `decls`.
 * @param[in] minfo Optional collected `#define` macro metadata (or NULL).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_cast_decl_initializers(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env,
    const cdd_cst_scope_t *cur_sc, const char *bty,
    const struct msvc_local_var_decl_t *decls, size_t ndecls,
    const struct msvc_tu_macro_info_t *minfo) {
  struct msvc_scalar_type_t dst_ty;
  size_t di;
  cdd_c_error_t rc;

  rc = msvc_classify_type_str(cur_sc, bty, &dst_ty);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (di = 0; di < ndecls; di++) {
    if (decls[di].eq_tok > 0 && decls[di].ptr_stars == 0 &&
        !decls[di].is_arr_or_fn) {
      const cdd_token_t *toks = tree->base_tokens->tokens;
      size_t is_s = 0;
      size_t is_e = decls[di].init_end_tok;
      rc = c_low_next_nz(toks, decls[di].eq_tok + 1, is_e, &is_s);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_s < is_e && toks[is_s].kind != CDD_TOKEN_LBRACE) {
        struct msvc_scalar_type_t src_ty;
        int snn = 0;
        int sneg = 0;
        int need_c = 0;
        rc = msvc_eval_span_scalar_type_ex(toks, fn_ranges, num_fns, sem_env,
                                           minfo, is_s, is_e, &src_ty, &snn,
                                           &sneg);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = msvc_needs_narrowing_cast(&dst_ty, &src_ty, snn, sneg, &need_c);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (need_c) {
          char cpfx[116];
          CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)(", dst_ty.surface);
          rc = msvc_wrap_nz_span(tree, is_s, is_e, cpfx, ")");
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up the formal parameter type string for argument index
 * `arg_idx` of direct call target `fn_nm` via `sem_env` (accounting for LLP64
 * parameter widening) or standard C / MSVC `<io.h>` signatures.
 *
 * @param[in] toks Base token array.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] fn_nm Called function identifier.
 * @param[in] arg_idx Zero-based argument index.
 * @param[out] out_pty Destination buffer for parameter type string (`""` if
 * untyped/variadic).
 * @param[in] pty_cap Capacity of `out_pty`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_lookup_call_param_type(
    const cdd_token_t *toks, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env, const char *fn_nm,
    size_t arg_idx, char *out_pty, size_t pty_cap) {
  static const struct {
    const char *fn;
    size_t idx;
    const char *pty;
  } k_crt_params[] = {{"_read", 0, "int"},      {"_read", 2, "unsigned int"},
                      {"_write", 0, "int"},     {"_write", 2, "unsigned int"},
                      {"posix_read", 0, "int"}, {"posix_write", 0, "int"},
                      {"isatty", 0, "int"},     {"close", 0, "int"},
                      {"dup", 0, "int"},        {"dup2", 0, "int"},
                      {"dup2", 1, "int"},       {"exit", 0, "int"},
                      {"_exit", 0, "int"},      {"putchar", 0, "int"},
                      {"isalpha", 0, "int"},    {"isdigit", 0, "int"},
                      {"isspace", 0, "int"},    {"isalnum", 0, "int"},
                      {"isupper", 0, "int"},    {"islower", 0, "int"},
                      {"isxdigit", 0, "int"},   {"isprint", 0, "int"},
                      {"iscntrl", 0, "int"},    {"toupper", 0, "int"},
                      {"tolower", 0, "int"},    {"fputc", 0, "int"},
                      {"putc", 0, "int"},       {"ungetc", 0, "int"},
                      {"strchr", 1, "int"},     {"strrchr", 1, "int"},
                      {"memchr", 1, "int"},     {"memset", 1, "int"}};
  const cdd_cst_symbol_t *sym;
  size_t ci;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  out_pty[0] = '\0';
  for (sym = sem_env->global_scope->symbols; sym != NULL; sym = sym->next) {
    if (sym->kind == CDD_CST_SYMBOL_FUNCTION && strcmp(sym->name, fn_nm) == 0 &&
        sym->fields != NULL) {
      const cdd_cst_field_info_t *fld = sym->fields;
      size_t fi = 0;
      while (fld != NULL && fi < arg_idx) {
        fld = fld->next;
        fi++;
      }
      if (fld != NULL) {
        CDD_SNPRINTF(out_pty, pty_cap, "%s", fld->type_str);
        for (ci = 0; ci < num_fns; ci++) {
          if (strcmp(fn_ranges[ci].name, fn_nm) == 0) {
            struct msvc_fn_param_decl_t pds[32];
            size_t npds = 0;
            rc = msvc_extract_fn_param_decls(toks, sem_env, &fn_ranges[ci], pds,
                                             32, &npds);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (arg_idx < npds) {
              int wk = 0;
              rc = msvc_classify_decl_int_width(
                  toks, fn_ranges[ci].start_tok, pds[arg_idx].name_tok + 1,
                  &toks[pds[arg_idx].name_tok], 0, &wk);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (wk == 4) {
                CDD_SNPRINTF(out_pty, pty_cap, "uintptr_t");
              } else if (wk == 5) {
                CDD_SNPRINTF(out_pty, pty_cap, "intptr_t");
              }
            }
            break;
          }
        }
      }
      return CDD_C_SUCCESS;
    }
  }
  for (ci = 0; ci < sizeof(k_crt_params) / sizeof(k_crt_params[0]); ci++) {
    if (k_crt_params[ci].idx == arg_idx &&
        strcmp(k_crt_params[ci].fn, fn_nm) == 0) {
      CDD_SNPRINTF(out_pty, pty_cap, "%s", k_crt_params[ci].pty);
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Inserts explicit `(TargetType)(expr)` casts on narrowing scalar
 * initializers, `return` statements, simple assignments, compound assignments,
 * and typed call arguments (`C4244`, `C4267`, `C4245` & `/RTCc`, `7.6.5`).
 */
NO_DISCARD cdd_c_error_t msvc_cast_narrowing_conversions(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env,
    const struct msvc_tu_macro_info_t *minfo) {
  static const char *const k_non_call_ids[] = {
      "if",       "while",   "for",     "switch",     "return",  "sizeof",
      "_Alignof", "alignof", "defined", "__declspec", "__assume"};
  static const char *const k_agg_kws[] = {"struct", "union", "enum"};
  size_t fi;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (fi = 0; fi < num_fns; fi++) {
    const struct msvc_fn_range_t *fn = &fn_ranges[fi];
    cdd_token_t *toks = tree->base_tokens->tokens;
    struct msvc_scalar_type_t ret_ty;
    int agg_bd = -1;
    int cur_bd = 0;
    int pd = 0;
    int qmark_d = 0;
    size_t st_s = fn->body_lb_tok + 1;
    size_t i;

    memset(&ret_ty, 0, sizeof(ret_ty));
    if (fn->name[0] != '\0') {
      const cdd_cst_symbol_t *fsym;
      for (fsym = sem_env->global_scope->symbols; fsym != NULL;
           fsym = fsym->next) {
        if (fsym->kind == CDD_CST_SYMBOL_FUNCTION &&
            strcmp(fsym->name, fn->name) == 0) {
          rc = msvc_classify_type_str(sem_env->global_scope, fsym->type_str,
                                      &ret_ty);
          if (rc != CDD_C_SUCCESS)
            return rc;
          break;
        }
      }
    }

    for (i = fn->body_lb_tok + 1; i < fn->end_tok; i++) {
      const cdd_token_t *t;
      int is_pp = 0;
      int is_for_kw = 0;
      int is_do_kw = 0;
      toks = tree->base_tokens->tokens;
      t = &toks[i];
      if (t->length == 0)
        continue;

      rc = c_low_is_pp_tok(t, &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pp) {
        if (pd == 0) {
          st_s = i + 1;
          qmark_d = 0;
        }
        continue;
      }

      if (pd == 0 && agg_bd < 0) {
        rc = c_low_tok_eq(t, "for", &is_for_kw);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (is_for_kw) {
        size_t flp = 0;
        size_t frp = fn->end_tok;
        size_t semi1 = 0;
        size_t semi2 = 0;
        rc = msvc_find_for_header_semis(toks, i, fn->end_tok, &flp, &frp,
                                        &semi1, &semi2);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (semi1 > flp + 1) {
          cdd_cst_scope_t *fsc = sem_env->global_scope;
          struct msvc_local_var_decl_t fdecls[16];
          size_t nfdecls = 0;
          int fis_decl = 0;
          int fis_ext = 0;
          char fbty[128];
          rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[flp + 1],
                                         &fsc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = msvc_parse_stmt_var_decls(toks, sem_env, fsc, flp + 1, semi1,
                                         &fis_decl, &fis_ext, fbty,
                                         sizeof(fbty), fdecls, 16, &nfdecls);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (nfdecls > 0) {
            rc = msvc_cast_decl_initializers(tree, fn_ranges, num_fns, sem_env,
                                             fsc, fbty, fdecls, nfdecls, minfo);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = frp;
            st_s = frp + 1;
            qmark_d = 0;
            continue;
          }
        }
      }

      if (t->kind == CDD_TOKEN_LBRACE && pd == 0) {
        int is_enum = 0;
        int is_agg = 0;
        rc = c_low_lbrace_is_agg(toks, i, 1, &is_enum, &is_agg);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_agg && agg_bd < 0)
          agg_bd = cur_bd;
        cur_bd++;
        st_s = i + 1;
        qmark_d = 0;
        continue;
      }
      if (t->kind == CDD_TOKEN_RBRACE && pd == 0) {
        cur_bd -= (cur_bd > 0);
        if (agg_bd >= 0 && cur_bd <= agg_bd)
          agg_bd = -1;
        st_s = i + 1;
        qmark_d = 0;
        continue;
      }
      if (C_LOW_TOK_NEST_DELTA(t->kind) > 0) {
        pd++;
        continue;
      }
      if (C_LOW_TOK_NEST_DELTA(t->kind) < 0) {
        if (pd > 0) {
          pd--;
          if (pd == 0) {
            int is_hdr = 0;
            rc = msvc_is_paren_ctrl_hdr(toks, st_s, i, &is_hdr);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_hdr) {
              st_s = i + 1;
              qmark_d = 0;
            }
          }
        }
        continue;
      }
      if (pd == 0) {
        if (agg_bd < 0 && t->length == 1 && t->start[0] == '?') {
          qmark_d++;
          continue;
        }
        if (agg_bd < 0 && t->kind == CDD_TOKEN_COLON) {
          if (qmark_d > 0) {
            qmark_d--;
          } else {
            st_s = i + 1;
          }
          continue;
        }
        rc = c_low_tok_eq(t, "do", &is_do_kw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (t->kind == CDD_TOKEN_KEYWORD_ELSE || is_do_kw) {
          st_s = i + 1;
          qmark_d = 0;
          continue;
        }
      }
      if (t->kind != CDD_TOKEN_SEMICOLON || pd != 0)
        continue;

      if (agg_bd < 0 && i > st_s) {
        size_t s0 = 0;
        cdd_cst_scope_t *cur_sc = sem_env->global_scope;
        struct msvc_local_var_decl_t decls[16];
        size_t ndecls = 0;
        int is_decl = 0;
        int is_ext = 0;
        int is_ret = 0;
        char bty[128];

        rc = c_low_next_nz(toks, st_s, i + 1, &s0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[s0],
                                       &cur_sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_tok_eq(&toks[s0], "return", &is_ret);
        if (rc != CDD_C_SUCCESS)
          return rc;

        if (is_ret) {
          size_t rs = 0;
          rc = c_low_next_nz(toks, s0 + 1, i, &rs);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (rs < i && (ret_ty.kind == 1 || ret_ty.kind == 2)) {
            struct msvc_scalar_type_t src_ty;
            int snn = 0;
            int sneg = 0;
            int need_c = 0;
            rc = msvc_eval_span_scalar_type_ex(toks, fn_ranges, num_fns,
                                               sem_env, minfo, rs, i, &src_ty,
                                               &snn, &sneg);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc =
                msvc_needs_narrowing_cast(&ret_ty, &src_ty, snn, sneg, &need_c);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (need_c) {
              char cpfx[116];
              CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)(", ret_ty.surface);
              rc = msvc_wrap_nz_span(tree, rs, i, cpfx, ")");
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
          st_s = i + 1;
          qmark_d = 0;
          continue;
        }

        rc = msvc_parse_stmt_var_decls(toks, sem_env, cur_sc, s0, i, &is_decl,
                                       &is_ext, bty, sizeof(bty), decls, 16,
                                       &ndecls);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_decl) {
          if (!is_ext && ndecls > 0) {
            rc = msvc_cast_decl_initializers(tree, fn_ranges, num_fns, sem_env,
                                             cur_sc, bty, decls, ndecls, minfo);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          st_s = i + 1;
          qmark_d = 0;
          continue;
        }

        /* Simple & compound assignments inside executable statement `[s0..i)`
         */
        {
          size_t ak;
          for (ak = s0 + 1; ak + 1 <= i; ak++) {
            size_t op_tok = ak;
            char comp_ch = '\0';
            size_t lhs_s;
            size_t rhs_e;
            int apd;
            struct msvc_scalar_type_t dst_ty;
            struct msvc_scalar_type_t src_ty;
            int dnn = 0;
            int dneg = 0;
            int snn = 0;
            int sneg = 0;
            int need_c = 0;

            toks = tree->base_tokens->tokens;
            if (toks[ak].length == 0 || toks[ak].kind != CDD_TOKEN_ASSIGN)
              continue;
            if (toks[ak - 1].offset + 1 == toks[ak].offset) {
              const cdd_token_t *pt = &toks[ak - 1];
              size_t p2 = ak - 1u - (ak > 1u);
              char pch = (char)pt->start[0];
              if (pt->kind == CDD_TOKEN_LT || pt->kind == CDD_TOKEN_GT) {
                continue;
              }
              if (strchr("+-*/%&|^", pch) != NULL &&
                  !((pt->kind == CDD_TOKEN_PLUS ||
                     pt->kind == CDD_TOKEN_MINUS) &&
                    toks[p2].kind == pt->kind &&
                    toks[p2].offset + 1 == pt->offset)) {
                comp_ch = pch;
                op_tok = ak - 1;
              }
            }

            lhs_s = op_tok;
            apd = 0;
            while (lhs_s > s0) {
              size_t p_nx = 0;
              size_t p;
              int delta;
              rc = c_low_prev_nz(toks, lhs_s, &p_nx);
              if (rc != CDD_C_SUCCESS)
                return rc;
              p = p_nx - 1;
              if (toks[p].kind == CDD_TOKEN_SEMICOLON ||
                  toks[p].kind == CDD_TOKEN_LBRACE ||
                  toks[p].kind == CDD_TOKEN_RBRACE) {
                break;
              }
              delta = C_LOW_TOK_NEST_DELTA(toks[p].kind);
              if (delta < 0) {
                apd++;
              } else if (delta > 0) {
                if (apd == 0)
                  break;
                apd--;
              } else if (apd == 0) {
                char lch =
                    (toks[p].length == 1) ? (char)toks[p].start[0] : '\0';
                if (toks[p].kind == CDD_TOKEN_COMMA ||
                    toks[p].kind == CDD_TOKEN_COLON ||
                    toks[p].kind == CDD_TOKEN_ASSIGN || lch == '?') {
                  break;
                }
              }
              lhs_s = p;
            }

            rhs_e = ak + 1;
            apd = 0;
            while (rhs_e < i) {
              int delta;
              if (toks[rhs_e].length == 0) {
                rhs_e++;
                continue;
              }
              if (((int)(toks[rhs_e].kind == CDD_TOKEN_SEMICOLON) |
                   (int)(toks[rhs_e].kind == CDD_TOKEN_LBRACE) |
                   (int)(toks[rhs_e].kind == CDD_TOKEN_RBRACE)) != 0) {
                break;
              }
              delta = C_LOW_TOK_NEST_DELTA(toks[rhs_e].kind);
              if (delta > 0) {
                apd++;
              } else if (delta < 0) {
                if (apd == 0)
                  break;
                apd--;
              } else if (apd == 0 && toks[rhs_e].kind == CDD_TOKEN_COMMA) {
                break;
              }
              rhs_e++;
            }

            if (lhs_s >= op_tok || rhs_e <= ak + 1)
              continue;

            rc = msvc_eval_span_scalar_type_ex(toks, fn_ranges, num_fns,
                                               sem_env, minfo, lhs_s, op_tok,
                                               &dst_ty, &dnn, &dneg);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = msvc_eval_span_scalar_type_ex(toks, fn_ranges, num_fns,
                                               sem_env, minfo, ak + 1, rhs_e,
                                               &src_ty, &snn, &sneg);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (dst_ty.kind == 1 && dst_ty.rank == 45 &&
                (strcmp(src_ty.surface, "intptr_t") == 0 ||
                 strcmp(src_ty.surface, "uintptr_t") == 0)) {
              int lhs_slot = 0;
              size_t lk;
              for (lk = lhs_s; lk < op_tok; lk++) {
                if (toks[lk].kind == CDD_TOKEN_DOT ||
                    toks[lk].kind == CDD_TOKEN_ARROW ||
                    toks[lk].kind == CDD_TOKEN_LBRACKET) {
                  lhs_slot = 1;
                  break;
                }
              }
              if (lhs_slot)
                continue;
            }
            rc =
                msvc_needs_narrowing_cast(&dst_ty, &src_ty, snn, sneg, &need_c);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!need_c)
              continue;

            if (comp_ch == '\0') {
              char cpfx[116];
              CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)(", dst_ty.surface);
              rc = msvc_wrap_nz_span(tree, ak + 1, rhs_e, cpfx, ")");
              if (rc != CDD_C_SUCCESS)
                return rc;
              ak = rhs_e - 1;
            } else {
              int lhs_has_se = 0;
              size_t lk;
              for (lk = lhs_s; lk < op_tok; lk++) {
                if (toks[lk].kind == CDD_TOKEN_LPAREN) {
                  lhs_has_se = 1;
                } else if (lk + 1 < op_tok &&
                           (toks[lk].kind == CDD_TOKEN_PLUS ||
                            toks[lk].kind == CDD_TOKEN_MINUS) &&
                           toks[lk + 1].kind == toks[lk].kind &&
                           toks[lk].offset + 1 == toks[lk + 1].offset) {
                  lhs_has_se = 1;
                }
              }
              if (!lhs_has_se) {
                char *lhs_dup = NULL;
                struct c_low_strbuf_t csb;
                const char *pooled = NULL;
                char op_sfx[3];
                rc = c_low_slice_text_dup(toks, lhs_s, op_tok, &lhs_dup);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                op_sfx[0] = comp_ch;
                op_sfx[1] = (toks[ak].trailing_trivia == NULL) ? ' ' : '\0';
                op_sfx[2] = '\0';
                memset(&csb, 0, sizeof(csb));
                rc = c_low_sb_append_n(&csb, 6, "= (", dst_ty.surface, ")((",
                                       lhs_dup, ") ", op_sfx);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(lhs_dup);
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
                C_CDD_FREE(lhs_dup);
                rc = cdd_pool_string_safe(tree, csb.data, &pooled);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
                rc = c_low_sb_free(&csb);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = msvc_replace_token_span(tree, op_tok, ak, pooled);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = msvc_wrap_nz_span(tree, ak + 1, rhs_e, "(", "))");
                if (rc != CDD_C_SUCCESS)
                  return rc;
                ak = rhs_e - 1;
              } else {
                char cpfx[116];
                CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)(", dst_ty.surface);
                rc = msvc_wrap_nz_span(tree, ak + 1, rhs_e, cpfx, ")");
                if (rc != CDD_C_SUCCESS)
                  return rc;
                ak = rhs_e - 1;
              }
            }
          }
        }
      }
      st_s = i + 1;
      qmark_d = 0;
    }

    /* Typed function call arguments inside `(fn->body_lb_tok .. fn->end_tok)`
     */
    for (i = fn->body_lb_tok + 1; i + 2 < fn->end_tok; i++) {
      int is_skip_id = 0;
      size_t pk = 0;
      size_t lp = 0;
      size_t rp;
      char fn_nm[96];
      size_t cur_as;
      size_t ak;
      int apd;
      size_t arg_idx = 0;

      toks = tree->base_tokens->tokens;
      if (toks[i].length == 0 || toks[i].kind != CDD_TOKEN_IDENTIFIER ||
          toks[i].length >= sizeof(fn_nm)) {
        continue;
      }
      rc = msvc_tok_in_words(&toks[i], k_non_call_ids,
                             sizeof(k_non_call_ids) / sizeof(k_non_call_ids[0]),
                             &is_skip_id);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_skip_id)
        continue;

      rc = c_low_prev_nz(toks, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      {
        int prev_agg = 0;
        if (toks[pk - 1].kind == CDD_TOKEN_DOT ||
            toks[pk - 1].kind == CDD_TOKEN_ARROW) {
          continue;
        }
        rc = msvc_tok_in_words(&toks[pk - 1], k_agg_kws, 3, &prev_agg);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (prev_agg)
          continue;
      }

      rc = c_low_next_nz(toks, i + 1, fn->end_tok, &lp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (lp >= fn->end_tok || toks[lp].kind != CDD_TOKEN_LPAREN)
        continue;
      rp = lp;
      rc = c_low_find_matching_delim(toks, lp, fn->end_tok, &rp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rp >= fn->end_tok || rp == lp + 1)
        continue;

      memcpy(fn_nm, toks[i].start, toks[i].length);
      fn_nm[toks[i].length] = '\0';

      cur_as = lp + 1;
      apd = 0;
      {
        size_t arg_s_arr[33];
        size_t arg_e_arr[33];
        size_t n_args = 0;
        for (ak = lp + 1; ak <= rp; ak++) {
          if (ak < rp) {
            int delta;
            if (toks[ak].length == 0)
              continue;
            delta = C_LOW_TOK_NEST_DELTA(toks[ak].kind);
            if (delta > 0) {
              apd++;
              continue;
            }
            if (delta < 0) {
              apd -= (apd > 0);
              continue;
            }
          }
          if (ak == rp || (apd == 0 && toks[ak].kind == CDD_TOKEN_COMMA)) {
            rc = c_low_next_nz(toks, cur_as, ak, &arg_s_arr[n_args]);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_prev_nz(toks, ak, &arg_e_arr[n_args]);
            if (rc != CDD_C_SUCCESS)
              return rc;
            n_args += (n_args < 32u);
            cur_as = ak + 1;
          }
        }
        for (arg_idx = 0; arg_idx < n_args; arg_idx++) {
          size_t as = arg_s_arr[arg_idx];
          size_t ae = arg_e_arr[arg_idx];
          char pty[128];
          if (as >= ae)
            continue;
          rc = msvc_lookup_call_param_type(toks, fn_ranges, num_fns, sem_env,
                                           fn_nm, arg_idx, pty, sizeof(pty));
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (pty[0] == '\0' && n_args == 2) {
            size_t mi;
            for (mi = 0; mi < minfo->num_pstore; mi++) {
              if (minfo->pstore_val_idx[mi] == arg_idx &&
                  strcmp(minfo->pstore_names[mi], fn_nm) == 0) {
                size_t p_idx = minfo->pstore_ptr_idx[mi];
                struct msvc_scalar_type_t ptr_ty;
                int pnn = 0;
                int pneg = 0;
                rc = msvc_eval_span_scalar_type_ex(
                    toks, fn_ranges, num_fns, sem_env, minfo, arg_s_arr[p_idx],
                    arg_e_arr[p_idx], &ptr_ty, &pnn, &pneg);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (ptr_ty.kind == 3) {
                  const char *st1 = strchr(ptr_ty.surface, '*');
                  const char *st2 = strrchr(ptr_ty.surface, '*');
                  if (st1 != NULL && st1 == st2 &&
                      strchr(ptr_ty.surface, '[') == NULL) {
                    size_t pl = (size_t)(st1 - ptr_ty.surface);
                    while (ptr_ty.surface[pl - 1] == ' ')
                      pl--;
                    memcpy(pty, ptr_ty.surface, pl);
                    pty[pl] = '\0';
                  }
                }
                break;
              }
            }
          }
          if (pty[0] != '\0') {
            struct msvc_scalar_type_t dst_ty;
            struct msvc_scalar_type_t src_ty;
            int snn = 0;
            int sneg = 0;
            int need_c = 0;
            rc = msvc_classify_type_str(sem_env->global_scope, pty, &dst_ty);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = msvc_eval_span_scalar_type_ex(toks, fn_ranges, num_fns,
                                               sem_env, minfo, as, ae, &src_ty,
                                               &snn, &sneg);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc =
                msvc_needs_narrowing_cast(&dst_ty, &src_ty, snn, sneg, &need_c);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (need_c) {
              char cpfx[116];
              CDD_SNPRINTF(cpfx, sizeof(cpfx), "(%s)(", dst_ty.surface);
              rc = msvc_wrap_nz_span(tree, as, ae, cpfx, ")");
              if (rc != CDD_C_SUCCESS)
                return rc;
              toks = tree->base_tokens->tokens;
            }
          }
        }
      }
    }
  }

  /* File-scope scalar variable initializers (`int g = sizeof(T);`) */
  {
    struct msvc_pp_bd_t pp;
    int pd = 0;
    size_t st_s = 0;
    size_t i;
    size_t total = tree->base_tokens->size;
    memset(&pp, 0, sizeof(pp));
    for (i = 0; i < total; i++) {
      const cdd_token_t *toks = tree->base_tokens->tokens;
      const cdd_token_t *t = &toks[i];
      int prev_bd = pp.bd;
      int is_pp = 0;
      if (t->length == 0)
        continue;
      rc = msvc_pp_brace_step(&pp, t);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (prev_bd != 0 || pp.bd != 0) {
        st_s = i + 1;
        pd = 0;
        continue;
      }
      rc = c_low_is_pp_tok(t, &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pp) {
        if (pd == 0)
          st_s = i + 1;
        continue;
      }
      if (C_LOW_TOK_NEST_DELTA(t->kind) > 0) {
        pd++;
        continue;
      }
      if (C_LOW_TOK_NEST_DELTA(t->kind) < 0) {
        pd -= (pd > 0);
        continue;
      }
      if (t->kind == CDD_TOKEN_SEMICOLON && pd == 0) {
        if (i > st_s) {
          struct msvc_local_var_decl_t decls[16];
          size_t ndecls = 0;
          int is_decl = 0;
          int is_ext = 0;
          char bty[128];
          rc = msvc_parse_stmt_var_decls(toks, sem_env, sem_env->global_scope,
                                         st_s, i, &is_decl, &is_ext, bty,
                                         sizeof(bty), decls, 16, &ndecls);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_decl && !is_ext && ndecls > 0) {
            rc = msvc_cast_decl_initializers(tree, fn_ranges, num_fns, sem_env,
                                             sem_env->global_scope, bty, decls,
                                             ndecls, minfo);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        st_s = i + 1;
      }
    }
  }
  return CDD_C_SUCCESS;
}
