/**
 * @file c_lowering_modern.c
 * @brief Phase 3.1 C99/C11/C23 lowering coordinator, _Countof, _Complex, Watcom
 * string-offset, and runtime shim passes.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_modern_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_modern.c`. */
#define C_LOW_FILE_SALT 0x10000
#endif

/*
 * @brief Lowers C23 `_Countof(arr)` and `<stdcountof.h>` `countof(arr)`
 * expressions (innermost-first) to `((size_t)(sizeof(arr) / sizeof((arr)[0])))`
 * while preserving user-defined `countof` functions, variables, or macros.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_lower_countof(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  size_t i;
  int countof_def = 0;
  cdd_cst_symbol_t *sym = NULL;
  cdd_c_error_t rc;

  rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, "countof",
                              CDD_CST_SYMBOL_FUNCTION, &sym);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (sym != NULL)
    countof_def = 1;
  if (!countof_def) {
    rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, "countof",
                                CDD_CST_SYMBOL_VARIABLE, &sym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (sym != NULL)
      countof_def = 1;
  }
  for (i = 0; !countof_def && i < n; i++) {
    if (toks[i].kind == CDD_TOKEN_PREPROC_DEFINE) {
      const char *s = (const char *)toks[i].start;
      size_t len = toks[i].length, p = 0;
      int has_w = 0;
      rc = c_low_skip_hspace(s, 1, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_skip_hspace(s, p + 6, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_has_word_at(s, len, p, "countof", &has_w);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (has_w)
        countof_def = 1;
    }
  }

  for (i = n; i-- > 0;) {
    const cdd_token_t *t = &toks[i];
    int is_uc, is_lc;
    size_t pk = 0, lp = 0, rp = 0, arg_s = 0, k;
    int pd = 0, has_cma = 0;
    char *arg_txt = NULL;
    struct c_low_strbuf_t sb;

    if (t->kind != CDD_TOKEN_IDENTIFIER)
      continue;
    is_uc = (t->length == 8 && memcmp(t->start, "_Countof", 8) == 0);
    is_lc = (!is_uc && !countof_def && t->length == 7 &&
             memcmp(t->start, "countof", 7) == 0);
    if (!(is_uc | is_lc))
      continue;
    rc = c_low_prev_nz(toks, i, &pk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pk > 0 && ((int)(toks[pk - 1].kind == CDD_TOKEN_DOT) |
                   (int)(toks[pk - 1].kind == CDD_TOKEN_ARROW))) {
      continue;
    }
    rc = c_low_next_nz(toks, i + 1, n, &lp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (lp >= n || toks[lp].kind != CDD_TOKEN_LPAREN)
      continue;
    rc = c_low_find_matching_delim(toks, lp, n, &rp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rp >= n)
      continue;
    rc = c_low_next_nz(toks, lp + 1, rp, &arg_s);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (arg_s >= rp)
      continue;
    for (k = arg_s; k < rp; k++) {
      enum cdd_token_kind_t kk = toks[k].kind;
      pd += C_LOW_TOK_NEST_DELTA(kk);
      if (pd == 0 && kk == CDD_TOKEN_COMMA) {
        has_cma = 1;
        break;
      }
    }
    if (has_cma)
      continue;
    rc = c_low_slice_text_dup(toks, arg_s, rp, &arg_txt);
    if (rc != CDD_C_SUCCESS)
      return rc;
    memset(&sb, 0, sizeof(sb));
    rc = c_low_sb_append_n(&sb, 5, "((size_t)(sizeof(", arg_txt, ") / sizeof((",
                           arg_txt, ")[0])))");
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(arg_txt);
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    C_CDD_FREE(arg_txt);
    rc = c_low_replace_span(tree, i, rp, sb.data);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    rc = c_low_sb_free(&sb);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `name` is recorded as a lowered `_Complex` variable.
 *
 * @param[in] ctx Lowering context.
 * @param[in] s Identifier bytes.
 * @param[in] len Byte length.
 * @param[out] out_is_flt Receives 1 if `_Fcomplex`, 0 if `_Dcomplex`.
 * @param[out] out_found Receives 1 if matched.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_find_complex_var(const struct c_lowering_ctx_t *ctx,
                                            const uint8_t *s, size_t len,
                                            int *out_is_flt, int *out_found) {
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_flt = 0;
  *out_found = 0;
  for (k = 0; k < ctx->num_complex_vars; k++) {
    if (strlen(ctx->complex_vars[k]) == len &&
        memcmp(ctx->complex_vars[k], s, len) == 0) {
      *out_is_flt = ctx->complex_is_float[k];
      *out_found = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_find_complex_var`. */
#define c_low_find_complex_var(ctx, s, len, out_is_flt, out_found)             \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_find_complex_var((ctx), (s), (len), (out_is_flt), (out_found)))
#endif

/**
 * @brief Lowers C99 `_Complex` / `<complex.h>` types, imaginary literals, and
 * `+ - * / == !=` arithmetic expressions into `_Fcomplex`/`_Dcomplex` structs
 * and `awm_c*` helper calls.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_lower_complex(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  /* 1. Lower `<complex.h>`, `[float|double|long double] _Complex|complex`,
     imaginary literals (`2.0i`, `3.0fi`, `_Complex_I`), and `creal`/`cimag` */
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    if (t->kind == CDD_TOKEN_PREPROC_INCLUDE &&
        (!ctx->config || !ctx->config->with_auto_win_msvc)) {
      int has_cplx = 0;
      rc = c_low_tok_contains(t, "<complex.h>", &has_cplx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (has_cplx) {
        ctx->used_complex |= 3;
        rc = replace_token_with_text(tree, t, t->kind,
                                     "/* <complex.h> lowered */\n", 26);
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }
    }

    if (t->kind == CDD_TOKEN_NUMBER && t->length >= 2 &&
        (t->start[t->length - 1] == 'i' || t->start[t->length - 1] == 'I' ||
         t->start[t->length - 1] == 'j' || t->start[t->length - 1] == 'J') &&
        !(t->start[0] == '0' && (t->start[1] == 'x' || t->start[1] == 'X'))) {
      int is_f = (t->length >= 3 && (t->start[t->length - 2] == 'f' ||
                                     t->start[t->length - 2] == 'F'));
      size_t num_len = t->length - (is_f ? 2 : 1);
      char cbuf[128];
      const char *pc = NULL;
      ctx->used_complex |= is_f ? 1 : 2;
      if (is_f) {
        CDD_SNPRINTF(cbuf, sizeof(cbuf), "awm_cmakef(0.0f, %.*sf)",
                     (int)num_len, (const char *)t->start);
      } else {
        CDD_SNPRINTF(cbuf, sizeof(cbuf), "awm_cmake(0.0, (double)(%.*s))",
                     (int)num_len, (const char *)t->start);
      }
      rc = cdd_pool_string_safe(tree, cbuf, &pc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pc,
                                   strlen(pc));
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }

    if (t->kind == CDD_TOKEN_IDENTIFIER) {
      if (t->length == 10 && memcmp(t->start, "_Complex_I", 10) == 0) {
        ctx->used_complex |= 2;
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                     "awm_cmake(0.0, 1.0)", 19);
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }
      if ((t->length == 5 && memcmp(t->start, "creal", 5) == 0) ||
          (t->length == 5 && memcmp(t->start, "cimag", 5) == 0) ||
          (t->length == 6 && memcmp(t->start, "crealf", 6) == 0) ||
          (t->length == 6 && memcmp(t->start, "cimagf", 6) == 0) ||
          (t->length == 4 && memcmp(t->start, "conj", 4) == 0) ||
          (t->length == 5 && memcmp(t->start, "conjf", 5) == 0)) {
        if (ctx->used_complex != 0 && i + 1 < tree->base_tokens->size &&
            tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
          char fnm[32];
          const char *pf = NULL;
          CDD_SNPRINTF(fnm, sizeof(fnm), "awm_%.*s", (int)t->length,
                       (const char *)t->start);
          rc = cdd_pool_string_safe(tree, fnm, &pf);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pf,
                                       strlen(pf));
          if (rc != CDD_C_SUCCESS)
            return rc;
          continue;
        }
      }

      if ((t->length == 8 && memcmp(t->start, "_Complex", 8) == 0) ||
          (ctx->used_complex != 0 && t->length == 7 &&
           memcmp(t->start, "complex", 7) == 0)) {
        int is_f = 0;
        size_t s_idx = i;
        if (i > 0 &&
            tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_IDENTIFIER) {
          cdd_token_t *pt = &tree->base_tokens->tokens[i - 1];
          if (pt->length == 5 && memcmp(pt->start, "float", 5) == 0) {
            is_f = 1;
            s_idx = i - 1;
          } else if (pt->length == 6 && memcmp(pt->start, "double", 6) == 0) {
            s_idx = i - 1;
            if (i >= 2 && tree->base_tokens->tokens[i - 2].length == 4 &&
                memcmp(tree->base_tokens->tokens[i - 2].start, "long", 4) ==
                    0) {
              s_idx = i - 2;
            }
          }
        }
        ctx->used_complex |= is_f ? 1 : 2;
        rc = c_low_replace_span(tree, s_idx, i,
                                is_f ? "_Fcomplex" : "_Dcomplex");
        if (rc != CDD_C_SUCCESS)
          return rc;
        /* Record comma-separated complex declarator identifiers */
        {
          size_t k = i + 1;
          int pd = 0;
          while (k < tree->base_tokens->size) {
            cdd_token_t *dk = &tree->base_tokens->tokens[k];
            if (dk->kind == CDD_TOKEN_LPAREN || dk->kind == CDD_TOKEN_LBRACE)
              pd++;
            else if (dk->kind == CDD_TOKEN_RPAREN ||
                     dk->kind == CDD_TOKEN_RBRACE) {
              if (pd == 0)
                break;
              pd--;
            } else if (pd == 0 && dk->kind == CDD_TOKEN_SEMICOLON) {
              break;
            } else if (pd == 0 && dk->kind == CDD_TOKEN_IDENTIFIER &&
                       dk->length < 95 &&
                       !(k + 1 < tree->base_tokens->size &&
                         tree->base_tokens->tokens[k + 1].kind ==
                             CDD_TOKEN_LPAREN)) {
              /* Only record LHS declarator before `=` */
              size_t back_eq = k;
              int after_eq = 0;
              while (back_eq > i) {
                if (tree->base_tokens->tokens[back_eq].kind == CDD_TOKEN_COMMA)
                  break;
                if (tree->base_tokens->tokens[back_eq].kind ==
                    CDD_TOKEN_ASSIGN) {
                  after_eq = 1;
                  break;
                }
                back_eq--;
              }
              if (!after_eq && ctx->num_complex_vars < 64) {
                memcpy(ctx->complex_vars[ctx->num_complex_vars], dk->start,
                       dk->length);
                ctx->complex_vars[ctx->num_complex_vars][dk->length] = '\0';
                ctx->complex_is_float[ctx->num_complex_vars] = is_f;
                ctx->num_complex_vars++;
              }
            }
            k++;
          }
        }
      }
    }
  }

  /* 2. Rewrite `+`, `-`, `*`, `/`, `==`, `!=` on lowered complex expressions */
  if (ctx->used_complex != 0 && ctx->num_complex_vars > 0) {
    int changed = 1;
    while (changed) {
      changed = 0;
      for (i = 1; i + 1 < tree->base_tokens->size; i++) {
        cdd_token_t *tk = &tree->base_tokens->tokens[i];
        const char *op_fn = NULL;
        int neg_eq = 0;
        if (tk->length == 0)
          continue;
        if (tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_ASSIGN &&
            tree->base_tokens->tokens[i + 1].offset == tk->offset + 1) {
          continue;
        }
        if (tk->kind == CDD_TOKEN_PLUS)
          op_fn = "cadd";
        else if (tk->kind == CDD_TOKEN_MINUS)
          op_fn = "csub";
        else if (tk->kind == CDD_TOKEN_STAR)
          op_fn = "cmul";
        else if (tk->kind == CDD_TOKEN_SLASH)
          op_fn = "cdiv";
        else if (tk->kind == CDD_TOKEN_EQ)
          op_fn = "ceq";
        else if (tk->kind == CDD_TOKEN_NEQ) {
          op_fn = "ceq";
          neg_eq = 1;
        }
        if (!op_fn)
          continue;

        /* Ensure binary operator context */
        {
          size_t prev_nz = i;
          while (prev_nz > 0 &&
                 tree->base_tokens->tokens[prev_nz - 1].length == 0)
            prev_nz--;
          if (prev_nz == 0)
            continue;
          {
            enum cdd_token_kind_t pk =
                tree->base_tokens->tokens[prev_nz - 1].kind;
            if (pk != CDD_TOKEN_IDENTIFIER && pk != CDD_TOKEN_NUMBER &&
                pk != CDD_TOKEN_RPAREN)
              continue;
          }
        }

        /* Extract primary/call LHS `[ls..i)` and RHS `[i+1..re)` */
        {
          size_t ls = i;
          size_t re = i + 1;
          int pd = 0;
          int l_cplx = 0, r_cplx = 0;
          int l_flt = 0, r_flt = 0;
          size_t k;

          while (ls > 0) {
            cdd_token_t *lt = &tree->base_tokens->tokens[ls - 1];
            if (lt->length == 0) {
              ls--;
              continue;
            }
            if (lt->kind == CDD_TOKEN_RPAREN)
              pd++;
            else if (lt->kind == CDD_TOKEN_LPAREN) {
              if (pd == 0)
                break;
              pd--;
            } else if (pd == 0 &&
                       (lt->kind == CDD_TOKEN_SEMICOLON ||
                        lt->kind == CDD_TOKEN_COMMA ||
                        lt->kind == CDD_TOKEN_ASSIGN ||
                        lt->kind == CDD_TOKEN_LBRACE ||
                        lt->kind == CDD_TOKEN_RBRACE ||
                        lt->kind == CDD_TOKEN_KEYWORD_RETURN ||
                        lt->kind == CDD_TOKEN_COLON ||
                        (lt->kind == CDD_TOKEN_OTHER &&
                         (lt->start[0] == '?' || lt->start[0] == '&' ||
                          lt->start[0] == '|')) ||
                        lt->kind == CDD_TOKEN_EQ || lt->kind == CDD_TOKEN_NEQ ||
                        ((strcmp(op_fn, "cmul") == 0 ||
                          strcmp(op_fn, "cdiv") == 0) &&
                         (lt->kind == CDD_TOKEN_PLUS ||
                          lt->kind == CDD_TOKEN_MINUS)))) {
              break;
            }
            ls--;
          }
          while (tree->base_tokens->tokens[ls].length == 0)
            ls++;
          if (tree->base_tokens->tokens[ls].length == 2 &&
              memcmp(tree->base_tokens->tokens[ls].start, "if", 2) == 0) {
            ls++;
          }

          pd = 0;
          while (re < tree->base_tokens->size) {
            cdd_token_t *rt = &tree->base_tokens->tokens[re];
            if (rt->length == 0) {
              re++;
              continue;
            }
            if (rt->kind == CDD_TOKEN_LPAREN)
              pd++;
            else if (rt->kind == CDD_TOKEN_RPAREN) {
              if (pd == 0)
                break;
              pd--;
            } else if (pd == 0 &&
                       (rt->kind == CDD_TOKEN_SEMICOLON ||
                        rt->kind == CDD_TOKEN_COMMA ||
                        rt->kind == CDD_TOKEN_RBRACE ||
                        rt->kind == CDD_TOKEN_COLON ||
                        (rt->kind == CDD_TOKEN_OTHER &&
                         (rt->start[0] == '?' || rt->start[0] == '&' ||
                          rt->start[0] == '|')) ||
                        rt->kind == CDD_TOKEN_EQ || rt->kind == CDD_TOKEN_NEQ ||
                        (re > i + 1 && (rt->kind == CDD_TOKEN_PLUS ||
                                        rt->kind == CDD_TOKEN_MINUS ||
                                        rt->kind == CDD_TOKEN_STAR ||
                                        rt->kind == CDD_TOKEN_SLASH)))) {
              break;
            }
            re++;
          }

          for (k = ls; k < i; k++) {
            cdd_token_t *ct = &tree->base_tokens->tokens[k];
            if (ct->kind == CDD_TOKEN_IDENTIFIER) {
              int fnd = 0;
              rc = c_low_find_complex_var(ctx, ct->start, ct->length, &l_flt,
                                          &fnd);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (fnd)
                l_cplx = 1;
              else if (ct->length >= 9 &&
                       memcmp(ct->start, "awm_cmake", 9) == 0) {
                l_cplx = 1;
                l_flt = (ct->length >= 10 && ct->start[9] == 'f');
              } else if (ct->length >= 8 &&
                         (memcmp(ct->start, "awm_cadd", 8) == 0 ||
                          memcmp(ct->start, "awm_csub", 8) == 0 ||
                          memcmp(ct->start, "awm_cmul", 8) == 0 ||
                          memcmp(ct->start, "awm_cdiv", 8) == 0)) {
                l_cplx = 1;
                l_flt = (ct->length >= 9 && ct->start[8] == 'f');
              }
            }
          }
          for (k = i + 1; k < re; k++) {
            cdd_token_t *ct = &tree->base_tokens->tokens[k];
            if (ct->kind == CDD_TOKEN_IDENTIFIER) {
              int fnd = 0;
              rc = c_low_find_complex_var(ctx, ct->start, ct->length, &r_flt,
                                          &fnd);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (fnd)
                r_cplx = 1;
              else if (ct->length >= 9 &&
                       memcmp(ct->start, "awm_cmake", 9) == 0) {
                r_cplx = 1;
                r_flt = (ct->length >= 10 && ct->start[9] == 'f');
              } else if (ct->length >= 8 &&
                         (memcmp(ct->start, "awm_cadd", 8) == 0 ||
                          memcmp(ct->start, "awm_csub", 8) == 0 ||
                          memcmp(ct->start, "awm_cmul", 8) == 0 ||
                          memcmp(ct->start, "awm_cdiv", 8) == 0)) {
                r_cplx = 1;
                r_flt = (ct->length >= 9 && ct->start[8] == 'f');
              }
            }
          }

          if (re > i + 1 && (l_cplx || r_cplx)) {
            int use_f = (l_cplx && r_cplx) ? (l_flt && r_flt)
                                           : (l_cplx ? l_flt : r_flt);
            char lhs_s[192], rhs_s[192], lhs_w[256], rhs_w[256], repl[640];
            rc = c_low_slice_text(tree->base_tokens->tokens, ls, i, lhs_s,
                                  sizeof(lhs_s));
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_slice_text(tree->base_tokens->tokens, i + 1, re, rhs_s,
                                  sizeof(rhs_s));
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (l_cplx) {
              CDD_SNPRINTF(lhs_w, sizeof(lhs_w), "%s", lhs_s);
            } else {
              CDD_SNPRINTF(lhs_w, sizeof(lhs_w),
                           use_f ? "awm_cmakef((float)(%s), 0.0f)"
                                 : "awm_cmake((double)(%s), 0.0)",
                           lhs_s);
            }
            if (r_cplx) {
              CDD_SNPRINTF(rhs_w, sizeof(rhs_w), "%s", rhs_s);
            } else {
              CDD_SNPRINTF(rhs_w, sizeof(rhs_w),
                           use_f ? "awm_cmakef((float)(%s), 0.0f)"
                                 : "awm_cmake((double)(%s), 0.0)",
                           rhs_s);
            }
            CDD_SNPRINTF(repl, sizeof(repl), "%sawm_%s%s(%s, %s)%s",
                         neg_eq ? "(!" : "", op_fn, use_f ? "f" : "", lhs_w,
                         rhs_w, neg_eq ? ")" : "");
            rc = c_low_replace_span(tree, ls, re - 1, repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            changed = 1;
            break;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Injects portable C89/MSVC companion helper definitions at the top of
 * the TU when `_Complex`, `<stdckdint.h>`, or `_Atomic` lowering was active.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
c_lower_inject_runtime_shims(struct c_lowering_ctx_t *ctx) {
  char *hdr = NULL;
  size_t cap = 12288;
  size_t len = 0;
  cdd_c_error_t rc;

  if (!ctx->used_complex && !ctx->used_ckd && !ctx->used_atomic &&
      !ctx->used_fdiv_zero && !ctx->used_alloca_shim &&
      !ctx->used_stdbool_shim && !ctx->used_max_align_shim)
    return CDD_C_SUCCESS;

  rc = gnu_malloc(cap, (void **)&hdr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  hdr[0] = '\0';

  if (ctx->used_max_align_shim) {
    rc = c_low_buf_cat(
        hdr, &len,
        "#ifndef CDD_MAX_ALIGN_T_DEFINED\n"
        "#define CDD_MAX_ALIGN_T_DEFINED 1\n"
        "typedef union {\n"
        "  long __cdd_ma_l;\n"
        "  double __cdd_ma_d;\n"
        "  long double __cdd_ma_ld;\n"
        "  void *__cdd_ma_p;\n"
        "  void (*__cdd_ma_fp)(void);\n"
        "#if defined(_MSC_VER) || defined(__WATCOMC__)\n"
        "  __int64 __cdd_ma_i64;\n"
        "#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L\n"
        "  long long __cdd_ma_ll;\n"
        "#endif\n"
        "} cdd_max_align_t;\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_buf_cat(
        hdr, &len,
        "#if !defined(max_align_t) && !defined(__cplusplus) && "
        "(defined(_MSC_VER) || defined(__WATCOMC__) || "
        "!defined(__STDC_VERSION__) || __STDC_VERSION__ < 201112L)\n"
        "#define max_align_t cdd_max_align_t\n"
        "#endif\n"
        "#endif\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (ctx->used_stdbool_shim) {
    rc = c_low_buf_cat(hdr, &len,
                       "#ifndef __bool_true_false_are_defined\n"
                       "#ifndef bool\n"
                       "typedef unsigned char bool;\n"
                       "#endif\n"
                       "#ifndef true\n"
                       "#define true 1\n"
                       "#endif\n"
                       "#ifndef false\n"
                       "#define false 0\n"
                       "#endif\n"
                       "#define __bool_true_false_are_defined 1\n"
                       "#endif\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (ctx->used_alloca_shim) {
    rc = c_low_buf_cat(
        hdr, &len,
        "#ifndef CDD_ALLOCA_SHIM_H\n"
        "#define CDD_ALLOCA_SHIM_H\n"
        "#include <stdlib.h>\n"
        "#if defined(__APPLE__) || defined(__linux__) || defined(__GLIBC__)\n"
        "#include <alloca.h>\n"
        "#endif\n"
        "#endif\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (ctx->used_fdiv_zero) {
    rc = c_low_buf_cat(
        hdr, &len,
        "#ifndef AWM_FDIV_ZERO_SHIM_H\n"
        "#define AWM_FDIV_ZERO_SHIM_H\n"
        "#if defined(_MSC_VER) || defined(__WATCOMC__)\n"
        "static __inline double __awm_fzero_val(double __v) { volatile double "
        "__z = __v; return __z; }\n"
        "#elif defined(__GNUC__) || defined(__clang__)\n"
        "static __inline__ __attribute__((__unused__)) double "
        "__awm_fzero_val(double __v) { volatile double __z = __v; return __z; "
        "}\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_buf_cat(
        hdr, &len,
        "#else\n"
        "static double __awm_fzero_val(double __v) { volatile double __z = "
        "__v; return __z; }\n"
        "#endif\n"
        "#define __awm_div_fzero(__n) ((double)(__n) / __awm_fzero_val(0.0))\n"
        "#endif\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (ctx->used_ckd) {
    rc = c_low_buf_cat(
        hdr, &len,
        "#ifndef CDD_STDCKDINT_SHIM_H\n"
        "#define CDD_STDCKDINT_SHIM_H\n"
        "#if (defined(__GNUC__) && __GNUC__ >= 5) || defined(__clang__)\n"
        "#define __cdd_ckd_add(r, a, b) __builtin_add_overflow((a), (b), (r))\n"
        "#define __cdd_ckd_sub(r, a, b) __builtin_sub_overflow((a), (b), (r))\n"
        "#define __cdd_ckd_mul(r, a, b) __builtin_mul_overflow((a), (b), (r))\n"
        "#else\n"
        "#if defined(_MSC_VER) || defined(__WATCOMC__)\n"
        "#define __CDD_CKD_INL static __inline\n"
        "typedef unsigned __int64 __cdd_ckd_u;\n"
        "typedef __int64 __cdd_ckd_s;\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_buf_cat(
        hdr, &len,
        "#else\n"
        "#define __CDD_CKD_INL static\n"
        "typedef unsigned long __cdd_ckd_u;\n"
        "typedef long __cdd_ckd_s;\n"
        "#endif\n"
        "__CDD_CKD_INL int __cdd_ckd_one(void) { return 1; }\n"
        "__CDD_CKD_INL int __cdd_ckd_st(void *r, unsigned sz, int sg, "
        "__cdd_ckd_u m, int ng) {\n"
        "  __cdd_ckd_u b = ng ? (0 - m) : m;\n"
        "  __cdd_ckd_u um = (sz >= sizeof(__cdd_ckd_u)) ? (~(__cdd_ckd_u)0) : "
        "((((__cdd_ckd_u)1) << (sz * 8)) - 1);\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_buf_cat(
        hdr, &len,
        "  if (sz == 1) *(unsigned char *)r = (unsigned char)b;\n"
        "  else if (sz == 2) *(unsigned short *)r = (unsigned short)b;\n"
        "  else if (sz == 4) *(unsigned int *)r = (unsigned int)b;\n"
        "  else *(__cdd_ckd_u *)r = b;\n"
        "  return !sg ? (ng || m > um) : (m > (um >> 1) + (ng ? 1U : 0U));\n"
        "}\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_buf_cat(
        hdr, &len,
        "__CDD_CKD_INL int __cdd_ckd_af(void *r, unsigned sz, int sg, "
        "__cdd_ckd_u a, int an, __cdd_ckd_u b, int bn) {\n"
        "  if (an == bn) { __cdd_ckd_u s = a + b; return (s < a) ? "
        "(__cdd_ckd_st(r, sz, sg, s, 0), 1) : __cdd_ckd_st(r, sz, sg, s, s ? "
        "an : 0); }\n"
        "  return (a >= b) ? __cdd_ckd_st(r, sz, sg, a - b, (a > b) ? an : 0) "
        ": __cdd_ckd_st(r, sz, sg, b - a, bn);\n"
        "}\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_buf_cat(
        hdr, &len,
        "__CDD_CKD_INL int __cdd_ckd_mf(void *r, unsigned sz, int sg, "
        "__cdd_ckd_u a, int an, __cdd_ckd_u b, int bn) {\n"
        "  __cdd_ckd_u p; int ng = (an != bn);\n"
        "  if (!a || !b) return __cdd_ckd_st(r, sz, sg, 0, 0);\n"
        "  p = a * b;\n"
        "  return ((p / a) != b) ? (__cdd_ckd_st(r, sz, sg, p, ng), 1) : "
        "__cdd_ckd_st(r, sz, sg, p, ng);\n"
        "}\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_buf_cat(
        hdr, &len,
        "#define __CDD_CKD_U(x) (((__cdd_ckd_one() ? 0 : (x)) - 1) > 0)\n"
        "#define __CDD_CKD_N(x) (!((x) > 0) && ((x) != 0))\n"
        "#define __CDD_CKD_M(x) (__CDD_CKD_N(x) ? (0 - "
        "(__cdd_ckd_u)(__cdd_ckd_s)(x)) : (__cdd_ckd_u)(x))\n"
        "#define __cdd_ckd_add(r, a, b) __cdd_ckd_af((r), "
        "(unsigned)sizeof(*(r)), !__CDD_CKD_U(*(r)), __CDD_CKD_M(a), "
        "__CDD_CKD_N(a), __CDD_CKD_M(b), __CDD_CKD_N(b))\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_buf_cat(
        hdr, &len,
        "#define __cdd_ckd_sub(r, a, b) __cdd_ckd_af((r), "
        "(unsigned)sizeof(*(r)), !__CDD_CKD_U(*(r)), __CDD_CKD_M(a), "
        "__CDD_CKD_N(a), __CDD_CKD_M(b), (__CDD_CKD_M(b) ? !__CDD_CKD_N(b) : "
        "0))\n"
        "#define __cdd_ckd_mul(r, a, b) __cdd_ckd_mf((r), "
        "(unsigned)sizeof(*(r)), !__CDD_CKD_U(*(r)), __CDD_CKD_M(a), "
        "__CDD_CKD_N(a), __CDD_CKD_M(b), __CDD_CKD_N(b))\n"
        "#endif\n"
        "#endif\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (ctx->used_atomic && (ctx->used_atomic_cas || ctx->used_atomic_hdr ||
                           !(ctx->config && (ctx->config->with_auto_win_msvc &
                                             CDD_AWM_FLAG_ACTIVE) != 0))) {
    rc = c_low_buf_cat(hdr, &len,
                       "#ifndef AWM_ATOM_INLINE\n"
                       "#if defined(_MSC_VER) || defined(__WATCOMC__)\n"
                       "#define AWM_ATOM_INLINE __inline\n"
                       "#elif defined(__GNUC__) || defined(__clang__)\n"
                       "#define AWM_ATOM_INLINE __inline__ "
                       "__attribute__((__unused__))\n"
                       "#else\n#define AWM_ATOM_INLINE\n#endif\n"
                       "#endif\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (ctx->used_atomic_cas) {
      rc = c_low_buf_cat(hdr, &len,
                         "#ifndef AWM_ATOM_CAS_RET_H\n"
                         "#define AWM_ATOM_CAS_RET_H\n"
                         "static AWM_ATOM_INLINE int __awm_atom_cas_ret("
                         "int r) { return r; }\n"
                         "#endif\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (ctx->used_atomic_hdr) {
      rc = c_low_buf_cat(hdr, &len,
                         "#ifndef memory_order_relaxed\n"
                         "#define memory_order_relaxed 0\n"
                         "#define memory_order_consume 1\n"
                         "#define memory_order_acquire 2\n"
                         "#define memory_order_release 3\n"
                         "#define memory_order_acq_rel 4\n"
                         "#define memory_order_seq_cst 5\n"
                         "#endif\n"
                         "#ifndef ATOMIC_VAR_INIT\n"
                         "#define ATOMIC_VAR_INIT(v) (v)\n"
                         "#define atomic_thread_fence(m) ((void)0)\n"
                         "#define atomic_signal_fence(m) ((void)0)\n"
                         "#endif\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = c_low_buf_cat(
          hdr, &len,
          "#ifndef CDD_STDATOMIC_TYPES_DEFINED\n"
          "#define CDD_STDATOMIC_TYPES_DEFINED 1\n"
          "typedef volatile unsigned char atomic_bool;\n"
          "typedef volatile char atomic_char;\n"
          "typedef volatile signed char atomic_schar;\n"
          "typedef volatile unsigned char atomic_uchar;\n"
          "typedef volatile signed char atomic_int_least8_t;\n"
          "typedef volatile unsigned char atomic_uint_least8_t;\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = c_low_buf_cat(hdr, &len,
                         "typedef volatile short atomic_short;\n"
                         "typedef volatile unsigned short atomic_ushort;\n"
                         "typedef volatile int atomic_int;\n"
                         "typedef volatile unsigned int atomic_uint;\n"
                         "typedef volatile long atomic_long;\n"
                         "typedef volatile unsigned long atomic_ulong;\n"
                         "#endif\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (ctx->used_atomic_hdr ||
        !(ctx->config &&
          (ctx->config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) != 0)) {
      rc = c_low_buf_cat(hdr, &len,
                         "#ifndef atomic_load\n"
                         "static AWM_ATOM_INLINE long __awm_atom_val("
                         "long v) { return v; }\n"
                         "#define atomic_load(p) (*(p))\n"
                         "#define atomic_store(p, v) (*(p) = (v))\n"
                         "#define atomic_fetch_add(p, v) "
                         "__awm_atom_val((long)((*(p) += (v)) - (v)))\n"
                         "#define atomic_fetch_sub(p, v) "
                         "__awm_atom_val((long)((*(p) -= (v)) + (v)))\n"
                         "#define atomic_fetch_or(p, v) (*(p) |= (v))\n"
                         "#define atomic_fetch_and(p, v) (*(p) &= (v))\n"
                         "#define atomic_fetch_xor(p, v) (*(p) ^= (v))\n"
                         "#endif\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

  if (ctx->used_complex) {
    rc = c_low_buf_cat(hdr, &len,
                       "#ifndef AWM_C99_COMPLEX_SHIM_H\n"
                       "#define AWM_C99_COMPLEX_SHIM_H\n"
                       "#if defined(_MSC_VER) || defined(__WATCOMC__)\n"
                       "#define AWM_CPLX_INLINE __inline\n"
                       "#elif defined(__GNUC__) || defined(__clang__)\n"
                       "#define AWM_CPLX_INLINE __inline__ "
                       "__attribute__((__unused__))\n"
                       "#else\n#define AWM_CPLX_INLINE\n#endif\n"
                       "#ifndef _C_COMPLEX_T\n#define _C_COMPLEX_T\n"
                       "typedef struct { double _Val[2]; } _Dcomplex;\n"
                       "typedef struct { float _Val[2]; } _Fcomplex;\n"
                       "typedef struct { long double _Val[2]; } "
                       "_Lcomplex;\n#endif\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_buf_cat(hdr, &len,
                       "static AWM_CPLX_INLINE _Dcomplex awm_cmake("
                       "double r, double i) { _Dcomplex c; c._Val[0] = "
                       "r; c._Val[1] = i; return c; }\n"
                       "static AWM_CPLX_INLINE _Dcomplex awm_cadd("
                       "_Dcomplex a, _Dcomplex b) { return awm_cmake("
                       "a._Val[0] + b._Val[0], a._Val[1] + b._Val[1]); }"
                       "\n"
                       "static AWM_CPLX_INLINE _Dcomplex awm_csub("
                       "_Dcomplex a, _Dcomplex b) { return awm_cmake("
                       "a._Val[0] - b._Val[0], a._Val[1] - b._Val[1]); }"
                       "\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_buf_cat(hdr, &len,
                       "static AWM_CPLX_INLINE _Dcomplex awm_cmul("
                       "_Dcomplex a, _Dcomplex b) { return awm_cmake("
                       "a._Val[0] * b._Val[0] - a._Val[1] * b._Val[1], "
                       "a._Val[0] * b._Val[1] + a._Val[1] * b._Val[0]); "
                       "}\n"
                       "static AWM_CPLX_INLINE _Dcomplex awm_cdiv("
                       "_Dcomplex a, _Dcomplex b) { double d = b._Val[0] "
                       "* b._Val[0] + b._Val[1] * b._Val[1]; return "
                       "awm_cmake((a._Val[0] * b._Val[0] + a._Val[1] * "
                       "b._Val[1]) / d, (a._Val[1] * b._Val[0] - "
                       "a._Val[0] * b._Val[1]) / d); }\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_buf_cat(hdr, &len,
                       "static AWM_CPLX_INLINE double awm_creal("
                       "_Dcomplex a) { return a._Val[0]; }\n"
                       "static AWM_CPLX_INLINE double awm_cimag("
                       "_Dcomplex a) { return a._Val[1]; }\n"
                       "static AWM_CPLX_INLINE _Dcomplex awm_conj("
                       "_Dcomplex a) { return awm_cmake(a._Val[0], "
                       "-a._Val[1]); }\n"
                       "static AWM_CPLX_INLINE int awm_ceq(_Dcomplex a, "
                       "_Dcomplex b) { return a._Val[0] == b._Val[0] && "
                       "a._Val[1] == b._Val[1]; }\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_buf_cat(hdr, &len,
                       "static AWM_CPLX_INLINE _Fcomplex awm_cmakef("
                       "float r, float i) { _Fcomplex c; c._Val[0] = r; "
                       "c._Val[1] = i; return c; }\n"
                       "static AWM_CPLX_INLINE _Fcomplex awm_caddf("
                       "_Fcomplex a, _Fcomplex b) { return awm_cmakef("
                       "a._Val[0] + b._Val[0], a._Val[1] + b._Val[1]); }"
                       "\n"
                       "static AWM_CPLX_INLINE _Fcomplex awm_csubf("
                       "_Fcomplex a, _Fcomplex b) { return awm_cmakef("
                       "a._Val[0] - b._Val[0], a._Val[1] - b._Val[1]); }"
                       "\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_buf_cat(hdr, &len,
                       "static AWM_CPLX_INLINE _Fcomplex awm_cmulf("
                       "_Fcomplex a, _Fcomplex b) { return awm_cmakef("
                       "a._Val[0] * b._Val[0] - a._Val[1] * b._Val[1], "
                       "a._Val[0] * b._Val[1] + a._Val[1] * b._Val[0]); "
                       "}\n"
                       "static AWM_CPLX_INLINE _Fcomplex awm_cdivf("
                       "_Fcomplex a, _Fcomplex b) { float d = b._Val[0] "
                       "* b._Val[0] + b._Val[1] * b._Val[1]; return "
                       "awm_cmakef((a._Val[0] * b._Val[0] + a._Val[1] * "
                       "b._Val[1]) / d, (a._Val[1] * b._Val[0] - "
                       "a._Val[0] * b._Val[1]) / d); }\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_buf_cat(hdr, &len,
                       "static AWM_CPLX_INLINE float awm_crealf("
                       "_Fcomplex a) { return a._Val[0]; }\n"
                       "static AWM_CPLX_INLINE float awm_cimagf("
                       "_Fcomplex a) { return a._Val[1]; }\n"
                       "static AWM_CPLX_INLINE _Fcomplex awm_conjf("
                       "_Fcomplex a) { return awm_cmakef(a._Val[0], "
                       "-a._Val[1]); }\n"
                       "static AWM_CPLX_INLINE int awm_ceqf(_Fcomplex a, "
                       "_Fcomplex b) { return a._Val[0] == b._Val[0] && "
                       "a._Val[1] == b._Val[1]; }\n#endif\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  rc = c_low_prepend_root(ctx->tree, hdr);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  C_CDD_FREE(hdr);
  return CDD_C_SUCCESS;

cleanup:
  C_CDD_FREE(hdr);
  return rc;
}

/**
 * @brief Hoists `<string-literal> + <integer-literal>` expressions out of
 * static-storage initializers into file-scope `static const char[]` arrays on
 * OpenWatcom targets (`E1054: Expression must be constant`).
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
c_lower_watcom_static_str_offsets(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  int brace_d = 0;
  int next_is_top = 1;
  size_t top_decl_start = 0;
  int saw_block_static = 0;
  int in_static_init = 0;
  int init_stmt_bd = 0;
  unsigned int wstr_id = 0;
  cdd_c_error_t rc;

  if (!ctx->config || ctx->config->target_profile != CDD_TARGET_PROFILE_WATCOM)
    return CDD_C_SUCCESS;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    int is_pp = 0;
    if (t->length == 0)
      continue;
    rc = c_low_is_pp_tok(t, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp)
      continue;
    if (brace_d == 0 && next_is_top) {
      top_decl_start = i;
      next_is_top = 0;
    }
    if (t->kind == CDD_TOKEN_LBRACE) {
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      if (brace_d == 0 && !in_static_init)
        next_is_top = 1;
      continue;
    }
    if (t->kind == CDD_TOKEN_SEMICOLON) {
      if (in_static_init && brace_d == init_stmt_bd)
        in_static_init = 0;
      if (brace_d == 0)
        next_is_top = 1;
      saw_block_static = 0;
      continue;
    }
    if (brace_d > 0 && !in_static_init && t->kind == CDD_TOKEN_IDENTIFIER &&
        t->length == 6 && memcmp(t->start, "static", 6) == 0) {
      saw_block_static = 1;
      continue;
    }
    if (!in_static_init && t->kind == CDD_TOKEN_ASSIGN &&
        (brace_d == 0 || saw_block_static)) {
      in_static_init = 1;
      init_stmt_bd = brace_d;
      saw_block_static = 0;
      continue;
    }
    if (in_static_init && t->kind == CDD_TOKEN_STRING &&
        i + 2 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_PLUS &&
        tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_NUMBER) {
      size_t s_start = i;
      char lit_buf[512];
      char hoist_buf[768];
      char id_buf[48];
      while (tree->base_tokens->tokens[s_start - 1].kind == CDD_TOKEN_STRING ||
             tree->base_tokens->tokens[s_start - 1].kind ==
                 CDD_TOKEN_IDENTIFIER) {
        s_start--;
      }
      rc = c_low_slice_text(tree->base_tokens->tokens, s_start, i + 1, lit_buf,
                            sizeof(lit_buf));
      if (rc != CDD_C_SUCCESS)
        return rc;
      CDD_SNPRINTF(hoist_buf, sizeof(hoist_buf),
                   "static const char __cdd_wstr_%u[] = %s;\n"
                   "static __inline void __cdd_wstr_ref_%u(void) { "
                   "(void)__cdd_wstr_%u; }\n",
                   wstr_id, lit_buf, wstr_id, wstr_id);
      CDD_SNPRINTF(id_buf, sizeof(id_buf), "__cdd_wstr_%u", wstr_id);
      wstr_id++;
      rc = c_low_prepend_tok(tree, &tree->base_tokens->tokens[top_decl_start],
                             hoist_buf);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_replace_span(tree, s_start, i, id_buf);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Silences `-Wunused-variable` and `C4189` on block-local variables
 * whose only references in their enclosing `{ ... }` scope occur inside deeper
 * `#if` / `#ifdef` / `#ifndef` conditional blocks (such as `int optval = 1;`
 * referenced solely inside `#ifdef IP_BIND_ADDRESS_NO_PORT` in
 * `memcached/vendor/mcmc/mcmc.c`) by prepending `(void)<var>;` onto the first
 * enclosing preprocessor conditional directive.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
c_lower_cond_only_unused_locals(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  int blk_pp[64];
  size_t i;
  int brace_d = 0;
  int paren_d = 0;
  int pp_d = 0;
  size_t st_s = 0;
  cdd_c_error_t rc;

  memset(blk_pp, 0, sizeof(blk_pp));
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *toks = tree->base_tokens->tokens;
    size_t n = tree->base_tokens->size;
    const cdd_token_t *t = &toks[i];
    int is_pp = 0;
    if (t->length == 0)
      continue;
    rc = c_low_is_pp_tok(t, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp) {
      if (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
          t->kind == CDD_TOKEN_PREPROC_IFNDEF) {
        pp_d++;
      } else if (t->kind == CDD_TOKEN_PREPROC_ENDIF) {
        pp_d -= (pp_d > 0);
      }
      st_s = i + 1;
      continue;
    }
    if (t->kind == CDD_TOKEN_LBRACE) {
      blk_pp[(size_t)brace_d & 63U] = pp_d;
      brace_d++;
      paren_d = 0;
      st_s = i + 1;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      brace_d -= (brace_d > 0);
      paren_d = 0;
      st_s = i + 1;
      continue;
    }
    if (C_LOW_TOK_NEST_DELTA(t->kind) > 0) {
      paren_d++;
      continue;
    }
    if (C_LOW_TOK_NEST_DELTA(t->kind) < 0) {
      paren_d -= (paren_d > 0);
      continue;
    }
    if (t->kind != CDD_TOKEN_SEMICOLON || paren_d != 0)
      continue;

    if (brace_d > 0 && pp_d == blk_pp[(size_t)(brace_d - 1) & 63U]) {
      size_t hs = st_s;
      int has_ty = 0;
      rc = c_low_next_nz(toks, st_s, i, &hs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (hs < i) {
        int is_bi = 0;
        rc = c_low_is_builtin_type_or_qual(&toks[hs], &is_bi);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_bi) {
          has_ty = 1;
        } else if (toks[hs].kind == CDD_TOKEN_IDENTIFIER &&
                   toks[hs].length < 64) {
          char tnm[64];
          cdd_cst_symbol_t *tsym = NULL;
          memcpy(tnm, toks[hs].start, toks[hs].length);
          tnm[toks[hs].length] = '\0';
          rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, tnm,
                                      CDD_CST_SYMBOL_TYPEDEF, &tsym);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (tsym != NULL)
            has_ty = 1;
        }
      }
      if (has_ty) {
        size_t dk = hs + 1;
        size_t id_i = 0;
        while (dk < i) {
          int is_q = 0;
          if (toks[dk].length == 0 || toks[dk].kind == CDD_TOKEN_STAR) {
            dk++;
            continue;
          }
          rc = c_low_is_builtin_type_or_qual(&toks[dk], &is_q);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_q || (toks[dk].kind == CDD_TOKEN_IDENTIFIER &&
                       (toks[dk + 1].kind == CDD_TOKEN_STAR ||
                        toks[dk + 1].kind == CDD_TOKEN_IDENTIFIER))) {
            dk++;
            continue;
          }
          if (toks[dk].kind == CDD_TOKEN_IDENTIFIER && toks[dk].length < 64 &&
              (toks[dk + 1].kind == CDD_TOKEN_ASSIGN ||
               toks[dk + 1].kind == CDD_TOKEN_SEMICOLON)) {
            id_i = dk;
          }
          break;
        }
        if (id_i != 0) {
          const cdd_token_t *vt = &toks[id_i];
          int rel_bd = 1;
          int rel_pp = 0;
          size_t cur_pp_open = 0;
          size_t first_pp_tok = 0;
          int has_uncond = 0;
          size_t uk;
          for (uk = i + 1; uk < n; uk++) {
            const cdd_token_t *ut = &toks[uk];
            if (ut->length == 0)
              continue;
            if (ut->kind == CDD_TOKEN_LBRACE) {
              rel_bd++;
              continue;
            }
            if (ut->kind == CDD_TOKEN_RBRACE) {
              rel_bd--;
              if (rel_bd == 0)
                break;
              continue;
            }
            if (ut->kind == CDD_TOKEN_PREPROC_IFDEF ||
                ut->kind == CDD_TOKEN_PREPROC_IFNDEF) {
              if (rel_pp == 0)
                cur_pp_open = uk;
              rel_pp++;
              continue;
            }
            if (ut->kind == CDD_TOKEN_PREPROC_ELSE ||
                ut->kind == CDD_TOKEN_PREPROC_ELIF) {
              if (rel_pp == 0) {
                has_uncond = 1;
                break;
              }
              continue;
            }
            if (ut->kind == CDD_TOKEN_PREPROC_ENDIF) {
              if (rel_pp == 0) {
                has_uncond = 1;
                break;
              }
              rel_pp--;
              continue;
            }
            if (ut->kind == CDD_TOKEN_IDENTIFIER && ut->length == vt->length &&
                memcmp(ut->start, vt->start, vt->length) == 0 &&
                toks[uk - 1].kind != CDD_TOKEN_DOT &&
                toks[uk - 1].kind != CDD_TOKEN_ARROW) {
              if (rel_pp == 0) {
                has_uncond = 1;
                break;
              }
              if (first_pp_tok == 0)
                first_pp_tok = cur_pp_open;
            }
          }
          if (!has_uncond && first_pp_tok != 0) {
            char sil_buf[80];
            CDD_SNPRINTF(sil_buf, sizeof(sil_buf), "(void)%.*s;\n",
                         (int)vt->length, (const char *)vt->start);
            rc = c_low_prepend_tok(tree, &toks[first_pp_tok], sil_buf);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
    }
    st_s = i + 1;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Executes Phase 3.1 C99/C11/C23 lowering passes required on both Legacy
 * and Modern MSVC.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t c_lower_modern_passes(struct c_lowering_ctx_t *ctx) {
  cdd_c_error_t rc;
  rc = c_lower_bool_conversions(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_lower_hygiene_and_preproc(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_lower_keywords_and_c23(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_lower_cond_only_unused_locals(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_lower_fam_member_decls(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_lower_const_fold_typedefs_and_inline(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_lower_ieee754_div0(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_lower_array_params(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_lower_vlas(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_lower_complex(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_lower_atomics(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_lower_watcom_static_str_offsets(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return c_lower_inject_runtime_shims(ctx);
}
