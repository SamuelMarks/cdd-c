/**
 * @file gnu_standardizer_expr_vptr.c
 * @brief GNU `void *` / function-pointer byte-stride arithmetic and `__int128`
 * operator lowering pass.
 */

/* clang-format off */
#include "gnu_standardizer_expr_internal.h"
/* clang-format on */

/**
 * @brief Recursively scans `sc` and its child scopes for `void *`,
 * function-pointer, or 128-bit integer symbols.
 *
 * @param[in] sc Scope subtree root.
 * @param[in,out] io_has_vptr Set to 1 if a `void *` or fn-ptr symbol exists.
 * @param[in,out] io_has_i128 Set to 1 if an `int128` symbol exists.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t gnu_scan_scope_types(const cdd_cst_scope_t *sc,
                                                     int *io_has_vptr,
                                                     int *io_has_i128) {
  const cdd_cst_symbol_t *sym;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (sym = sc->symbols; sym; sym = sym->next) {
    const cdd_cst_field_info_t *fld;
    if (sym->type_str) {
      if (strstr(sym->type_str, "void *") != NULL ||
          strstr(sym->type_str, "(*)") != NULL) {
        *io_has_vptr = 1;
      }
      if (strstr(sym->type_str, "int128") != NULL) {
        *io_has_i128 = 1;
      }
    }
    for (fld = sym->fields; fld; fld = fld->next) {
      if (strstr(fld->type_str, "void *") != NULL ||
          strstr(fld->type_str, "(*)") != NULL) {
        *io_has_vptr = 1;
      }
    }
  }
  for (i = 0; i < sc->num_children; i++) {
    rc = gnu_scan_scope_types(sc->children[i], io_has_vptr, io_has_i128);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `ty` is an exact single-indirection `void *` type
 * (e.g. `void *`, `const void *`), rejecting `void **` and `void`.
 *
 * @param[in] ty Canonical C type string.
 * @param[out] out_is_vptr Receives 1 if `ty` has pointer depth 1 to `void`, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t expr_is_exact_void_ptr_type(const char *ty,
                                                            int *out_is_vptr) {
  size_t r = 0;
  int stars = 0;
  int saw_void = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_vptr = 0;
  while (ty[r] != '\0') {
    if (ty[r] == '*') {
      stars++;
      r++;
    } else if (ty[r] == ' ' || ty[r] == '\t') {
      r++;
    } else {
      size_t s = r;
      size_t wl;
      do {
        r++;
      } while (isalnum((unsigned char)ty[r]) || ty[r] == '_');
      wl = r - s;
      if (wl == 4 && memcmp(ty + s, "void", 4) == 0) {
        saw_void = 1;
      } else if (!((wl == 5 && memcmp(ty + s, "const", 5) == 0) ||
                   (wl == 8 && memcmp(ty + s, "volatile", 8) == 0) ||
                   (wl == 8 && memcmp(ty + s, "restrict", 8) == 0) ||
                   (wl == 10 && memcmp(ty + s, "__restrict", 10) == 0) ||
                   (wl == 7 && memcmp(ty + s, "__const", 7) == 0))) {
        return CDD_C_SUCCESS;
      }
    }
  }
  *out_is_vptr = (saw_void && stars == 1) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether an operand with evaluated type `ty` and token slice
 * `expr_toks[0..expr_cnt)` is eligible for GNU `void *` / function-pointer
 * byte-stride arithmetic lowering (`8b`).
 *
 * @param[in] ty Evaluated C type string.
 * @param[in] expr_toks Operand token slice.
 * @param[in] expr_cnt Number of tokens in `expr_toks`.
 * @param[out] out_is_vptr Receives 1 if eligible (`void *` depth 1 or uncalled
 * function pointer), 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
expr_is_vptr_or_fnptr(const char *ty, const cdd_token_t *expr_toks,
                      size_t expr_cnt, int *out_is_vptr) {
  const char *fn_mark = strstr(ty, "(*)");
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_vptr = 0;
  if (fn_mark != NULL) {
    size_t s = 0;
    size_t e = expr_cnt;
    int is_call = 0;
    while (e > s + 1 && expr_toks[s].kind == CDD_TOKEN_LPAREN &&
           expr_toks[e - 1].kind == CDD_TOKEN_RPAREN) {
      size_t k;
      int pd = 0;
      int wraps_all = 1;
      for (k = s; k < e; k++) {
        if (expr_toks[k].kind == CDD_TOKEN_LPAREN)
          pd++;
        else if (expr_toks[k].kind == CDD_TOKEN_RPAREN) {
          pd--;
          if (pd == 0 && k + 1 < e) {
            wraps_all = 0;
            break;
          }
        }
      }
      if (!wraps_all)
        break;
      s++;
      e--;
    }
    if (e > s + 1 && expr_toks[e - 1].kind == CDD_TOKEN_RPAREN) {
      size_t k = e - 1;
      int pd = 1;
      while (k > s && pd > 0) {
        k--;
        if (expr_toks[k].kind == CDD_TOKEN_RPAREN)
          pd++;
        else if (expr_toks[k].kind == CDD_TOKEN_LPAREN)
          pd--;
      }
      if (pd == 0) {
        is_call = 1;
      }
    }
    if (is_call) {
      char ret_ty[160];
      size_t rl = (size_t)(fn_mark - ty);
      memcpy(ret_ty, ty, rl);
      ret_ty[rl] = '\0';
      return expr_is_exact_void_ptr_type(ret_ty, out_is_vptr);
    }
    *out_is_vptr = (strstr(ty, "(**") == NULL) ? 1 : 0;
    return CDD_C_SUCCESS;
  }
  return expr_is_exact_void_ptr_type(ty, out_is_vptr);
}

/**
 * @brief Checks whether the `)` at `rp_k` closes a C type cast `(T)`, making
 * `+`/`-`/`*`/`&` immediately following `rp_k` a unary operator (`8b`).
 *
 * @param[in] ctx_p GNU standardizer context.
 * @param[in] context_node Enclosing CST node for scope lookup.
 * @param[in] tokens Base token array.
 * @param[in] rp_k Closing `)` token index preceding candidate operator.
 * @param[out] out_is_cast Set to 1 if `rp_k` closes a type cast.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t expr_is_unary_after_cast(
    struct gnu_standardizer_ctx_t *ctx_p, cdd_cst_node_t *context_node,
    const cdd_token_t *tokens, size_t rp_k, int *out_is_cast) {
  size_t lp_k = rp_k;
  int pd = 1;
  size_t pre_k;
  int chained_after_rparen = 0;
  size_t inner_cnt = 0;
  const cdd_token_t *first_in = NULL;
  const cdd_token_t *last_in = NULL;
  size_t k;
  cdd_c_error_t rc;

  *out_is_cast = 0;
  while (lp_k > 0 && pd > 0) {
    lp_k--;
    if (tokens[lp_k].kind == CDD_TOKEN_RPAREN)
      pd++;
    else if (tokens[lp_k].kind == CDD_TOKEN_LPAREN)
      pd--;
  }
  if (pd != 0 || rp_k <= lp_k + 1)
    return CDD_C_SUCCESS;

  pre_k = lp_k;
  while (pre_k > 0 && tokens[pre_k - 1].length == 0)
    pre_k--;
  if (pre_k > 0) {
    const cdd_token_t *pt = &tokens[pre_k - 1];
    if (pt->kind == CDD_TOKEN_RPAREN) {
      chained_after_rparen = 1;
    } else if (pt->kind == CDD_TOKEN_IDENTIFIER &&
               !((pt->length == 6 && memcmp(pt->start, "sizeof", 6) == 0) ||
                 (pt->length == 4 && memcmp(pt->start, "case", 4) == 0) ||
                 (pt->length == 2 && memcmp(pt->start, "do", 2) == 0))) {
      return CDD_C_SUCCESS;
    }
  }

  for (k = lp_k + 1; k < rp_k; k++) {
    int is_tkw = 0;
    if (tokens[k].length == 0)
      continue;
    if (!first_in) {
      first_in = &tokens[k];
      if (first_in->kind == CDD_TOKEN_LPAREN)
        return CDD_C_SUCCESS;
    }
    last_in = &tokens[k];
    inner_cnt++;
    rc = gnu_is_type_kw_tok(&tokens[k], &is_tkw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_tkw) {
      *out_is_cast = 1;
      return CDD_C_SUCCESS;
    }
  }
  if (last_in && last_in->kind == CDD_TOKEN_STAR) {
    *out_is_cast = 1;
    return CDD_C_SUCCESS;
  }

  {
    char cbuf[128];
    int is_tn = 0;
    int cok = 0;
    rc = gnu_opt_eval_type_scoped(ctx_p, context_node, &tokens[lp_k + 1],
                                  rp_k - (lp_k + 1), CDD_CST_TYPE_MODE_EXACT,
                                  cbuf, sizeof(cbuf), &is_tn, &cok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (cok && is_tn) {
      *out_is_cast = 1;
      return CDD_C_SUCCESS;
    }
  }

  if (inner_cnt == 1 && first_in->kind == CDD_TOKEN_IDENTIFIER &&
      first_in->length < 96) {
    int is_var = 0;
    if (ctx_p->sem_env) {
      cdd_cst_scope_t *sc = ctx_p->sem_env->global_scope;
      cdd_cst_symbol_t *vsym = NULL;
      char nm[96];
      memcpy(nm, first_in->start, first_in->length);
      nm[first_in->length] = '\0';
      rc = gnu_opt_scope_for_node(ctx_p->sem_env, context_node, &sc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = gnu_opt_scope_lookup(sc, nm, CDD_CST_SYMBOL_VARIABLE, &vsym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (vsym)
        is_var = 1;
    }
    if (!is_var &&
        (chained_after_rparen ||
         (first_in->length > 2 &&
          memcmp(first_in->start + first_in->length - 2, "_t", 2) == 0))) {
      *out_is_cast = 1;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Recovers a `"void *"` / pointer type from a leading pointer cast
 * `(T *)expr` or well-known standard C/POSIX pointer-returning call `fn(...)`
 * when semantic evaluation fails on unparsed macro arguments.
 *
 * @param[in] toks Operand token slice.
 * @param[in] cnt Number of tokens in `toks`.
 * @param[out] out_ty Destination type string buffer.
 * @param[in] cap Capacity of `out_ty`.
 * @param[in,out] io_ok Set to 1 if a pointer type was recovered.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t expr_fallback_ptr_operand_type(
    const cdd_token_t *toks, size_t cnt, char *out_ty, size_t cap, int *io_ok) {
  int c_found = 0;
  cdd_c_error_t rc =
      gnu_expr_extract_leading_ptr_cast(toks, cnt, out_ty, cap, &c_found);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (c_found) {
    *io_ok = 1;
    return CDD_C_SUCCESS;
  }
  if (cnt >= 3 && toks[0].kind == CDD_TOKEN_IDENTIFIER &&
      toks[1].kind == CDD_TOKEN_LPAREN &&
      toks[cnt - 1].kind == CDD_TOKEN_RPAREN) {
    const char *k_ret = NULL;
    rc = gnu_expr_known_ptr_return_fn(&toks[0], &k_ret);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (k_ret != NULL) {
      CDD_SNPRINTF(out_ty, cap, "%s", k_ret);
      *io_ok = 1;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Lowers GNU `void *` / function-pointer byte-stride arithmetic and
 * `__int128` operators across `tree`.
 */
NO_DISCARD cdd_c_error_t gnu_expr_lower_vptr_and_i128(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *ctx_p) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (ctx_p->sem_env || ctx_p->used_int128) {
    int has_vptr = 0;
    int has_i128 = ctx_p->used_int128;

    if (ctx_p->sem_env) {
      rc = gnu_scan_scope_types(ctx_p->sem_env->global_scope, &has_vptr,
                                &has_i128);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (!has_vptr) {
      for (i = 0; i + 1 < tree->base_tokens->size; i++) {
        const char *k_fn_ty = NULL;
        if ((tree->base_tokens->tokens[i].length == 4 &&
             memcmp(tree->base_tokens->tokens[i].start, "void", 4) == 0 &&
             (tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_STAR ||
              (i + 2 < tree->base_tokens->size &&
               tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_STAR))) ||
            (tree->base_tokens->tokens[i].length >= 9 &&
             memcmp(tree->base_tokens->tokens[i].start, "((void *)", 9) == 0) ||
            (tree->base_tokens->tokens[i].length >= 15 &&
             memcmp(tree->base_tokens->tokens[i].start, "((const void *)",
                    15) == 0)) {
          has_vptr = 1;
          break;
        }
        if (tree->base_tokens->tokens[i].kind == CDD_TOKEN_IDENTIFIER &&
            tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
          rc = gnu_expr_known_ptr_return_fn(&tree->base_tokens->tokens[i],
                                            &k_fn_ty);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (k_fn_ty != NULL && strcmp(k_fn_ty, "void *") == 0) {
            has_vptr = 1;
            break;
          }
        }
      }
    }

    if (has_vptr || has_i128) {
      for (i = 0; i < tree->base_tokens->size; i++) {
        cdd_token_t *tk = &tree->base_tokens->tokens[i];
        size_t cidx = 0;
        cdd_cst_node_t *owner = NULL;
        cdd_cst_node_t *blk_node = NULL;
        size_t stmt_idx = 0;
        int in_exec = 0;

        if (tk->length == 0)
          continue;

        /* Pre/post `++` / `--` on `void *` or fn-ptr */
        if (has_vptr && i + 1 < tree->base_tokens->size &&
            ((tk->kind == CDD_TOKEN_PLUS &&
              tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_PLUS) ||
             (tk->kind == CDD_TOKEN_MINUS &&
              tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_MINUS)) &&
            tree->base_tokens->tokens[i + 1].offset == tk->offset + 1) {
          char op_ch = (tk->kind == CDD_TOKEN_PLUS) ? '+' : '-';
          /* Post-inc/dec: `v++` */
          if (i > 0 &&
              tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_IDENTIFIER &&
              tree->base_tokens->tokens[i - 1].length < 96) {
            cdd_token_t *vt = &tree->base_tokens->tokens[i - 1];
            char vty[128];
            int is_tn = 0;
            int is_vp = 0;
            rc = gnu_opt_find_node(tree->root, vt, &cidx, &owner);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (owner) {
              rc = cdd_eval_expr_type_scoped(ctx_p, owner, vt, 1,
                                             CDD_CST_TYPE_MODE_RVALUE, vty,
                                             sizeof(vty), &is_tn);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (!is_tn) {
                rc = expr_is_vptr_or_fnptr(vty, vt, 1, &is_vp);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              if (is_vp) {
                const char *vp =
                    (strstr(vty, "const ") != NULL) ? "const void *" : "void *";
                const char *cp =
                    (strstr(vty, "const ") != NULL) ? "const char *" : "char *";
                char repl[320];
                const char *pooled_r = NULL;
                CDD_SNPRINTF(repl, sizeof(repl),
                             "((%s)((%s)(%.*s = (%s)((%s)(%.*s) %c 1)) %c 1))",
                             vp, cp, (int)vt->length, (const char *)vt->start,
                             vp, cp, (int)vt->length, (const char *)vt->start,
                             op_ch, op_ch == '+' ? '-' : '+');
                rc = cdd_pool_string_safe(tree, repl, &pooled_r);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = replace_token_with_text(tree, vt, CDD_TOKEN_IDENTIFIER,
                                             pooled_r, strlen(pooled_r));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = replace_token_with_text(tree, tk, tk->kind, "", 0);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = replace_token_with_text(
                    tree, &tree->base_tokens->tokens[i + 1],
                    tree->base_tokens->tokens[i + 1].kind, "", 0);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                i++;
                continue;
              }
            }
          }
          /* Pre-inc/dec: `++v` */
          if (i + 2 < tree->base_tokens->size &&
              tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_IDENTIFIER &&
              tree->base_tokens->tokens[i + 2].length < 96) {
            cdd_token_t *vt = &tree->base_tokens->tokens[i + 2];
            char vty[128];
            int is_tn = 0;
            int is_vp = 0;
            rc = gnu_opt_find_node(tree->root, vt, &cidx, &owner);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (owner) {
              rc = cdd_eval_expr_type_scoped(ctx_p, owner, vt, 1,
                                             CDD_CST_TYPE_MODE_RVALUE, vty,
                                             sizeof(vty), &is_tn);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (!is_tn) {
                rc = expr_is_vptr_or_fnptr(vty, vt, 1, &is_vp);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              if (is_vp) {
                const char *vp =
                    (strstr(vty, "const ") != NULL) ? "const void *" : "void *";
                const char *cp =
                    (strstr(vty, "const ") != NULL) ? "const char *" : "char *";
                char repl[256];
                const char *pooled_r = NULL;
                CDD_SNPRINTF(repl, sizeof(repl),
                             "(%.*s = (%s)((%s)(%.*s) %c 1))", (int)vt->length,
                             (const char *)vt->start, vp, cp, (int)vt->length,
                             (const char *)vt->start, op_ch);
                rc = cdd_pool_string_safe(tree, repl, &pooled_r);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = replace_token_with_text(tree, tk, CDD_TOKEN_IDENTIFIER,
                                             pooled_r, strlen(pooled_r));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = replace_token_with_text(
                    tree, &tree->base_tokens->tokens[i + 1],
                    tree->base_tokens->tokens[i + 1].kind, "", 0);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = replace_token_with_text(tree, vt, vt->kind, "", 0);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                i += 2;
                continue;
              }
            }
          }
        }

        /* Compound assignments: `+=`, `-=`, `*=`, `/=`, `%=`, `&=`, `|=`,
           `^=`, `<<=`, `>>=` */
        {
          size_t op_len = 0;
          const char *i128_op = NULL;
          int is_shift_assign = 0;
          char vop_ch = 0;

          if (i + 1 < tree->base_tokens->size &&
              tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_ASSIGN &&
              tree->base_tokens->tokens[i + 1].offset == tk->offset + 1) {
            if (tk->kind == CDD_TOKEN_PLUS) {
              op_len = 2;
              i128_op = "add";
              vop_ch = '+';
            } else if (tk->kind == CDD_TOKEN_MINUS) {
              op_len = 2;
              i128_op = "sub";
              vop_ch = '-';
            } else if (tk->kind == CDD_TOKEN_STAR) {
              op_len = 2;
              i128_op = "mul";
            } else if (tk->kind == CDD_TOKEN_SLASH) {
              op_len = 2;
              i128_op = "div";
            } else if (tk->start[0] == '%') {
              op_len = 2;
              i128_op = "mod";
            } else if (tk->start[0] == '&') {
              op_len = 2;
              i128_op = "and";
            } else if (tk->start[0] == '|') {
              op_len = 2;
              i128_op = "or";
            } else if (tk->start[0] == '^') {
              op_len = 2;
              i128_op = "xor";
            }
          } else if (i + 2 < tree->base_tokens->size &&
                     ((tk->kind == CDD_TOKEN_LT &&
                       tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LT) ||
                      (tk->kind == CDD_TOKEN_GT &&
                       tree->base_tokens->tokens[i + 1].kind ==
                           CDD_TOKEN_GT)) &&
                     tree->base_tokens->tokens[i + 2].kind ==
                         CDD_TOKEN_ASSIGN &&
                     tree->base_tokens->tokens[i + 1].offset ==
                         tk->offset + 1 &&
                     tree->base_tokens->tokens[i + 2].offset ==
                         tk->offset + 2) {
            op_len = 3;
            is_shift_assign = 1;
            i128_op = (tk->kind == CDD_TOKEN_LT) ? "shl" : "shr";
          }

          if (op_len > 0 && i > 0 && i + op_len < tree->base_tokens->size) {
            size_t ls = i;
            size_t re = i + op_len;
            int pd = 0;
            while (ls > 0) {
              enum cdd_token_kind_t lk = tree->base_tokens->tokens[ls - 1].kind;
              if (lk == CDD_TOKEN_RPAREN || lk == CDD_TOKEN_RBRACKET)
                pd++;
              else if (lk == CDD_TOKEN_LPAREN || lk == CDD_TOKEN_LBRACKET) {
                if (pd == 0)
                  break;
                pd--;
              } else if (pd == 0 &&
                         (lk == CDD_TOKEN_SEMICOLON || lk == CDD_TOKEN_COMMA ||
                          lk == CDD_TOKEN_LBRACE || lk == CDD_TOKEN_RBRACE ||
                          lk == CDD_TOKEN_ASSIGN)) {
                break;
              }
              ls--;
            }
            pd = 0;
            while (re < tree->base_tokens->size) {
              enum cdd_token_kind_t rk = tree->base_tokens->tokens[re].kind;
              if (rk == CDD_TOKEN_LPAREN || rk == CDD_TOKEN_LBRACKET)
                pd++;
              else if (rk == CDD_TOKEN_RPAREN || rk == CDD_TOKEN_RBRACKET) {
                if (pd == 0)
                  break;
                pd--;
              } else if (pd == 0 &&
                         (rk == CDD_TOKEN_SEMICOLON || rk == CDD_TOKEN_COMMA ||
                          rk == CDD_TOKEN_RBRACE)) {
                break;
              }
              re++;
            }
            if (ls < i && re > i + op_len) {
              char lty[128];
              int l_tn = 0;
              int ev_ok = 0;
              rc = gnu_opt_find_node(tree->root, tk, &cidx, &owner);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (owner) {
                rc = gnu_opt_eval_type_scoped(
                    ctx_p, owner, &tree->base_tokens->tokens[ls], i - ls,
                    CDD_CST_TYPE_MODE_RVALUE, lty, sizeof(lty), &l_tn, &ev_ok);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              if (ev_ok && !l_tn) {
                char lhs_s[160];
                char rhs_s[256];
                int is_lvp = 0;
                rc = gnu_tokens_to_str(&tree->base_tokens->tokens[ls], i - ls,
                                       lhs_s, sizeof(lhs_s));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = gnu_tokens_to_str(&tree->base_tokens->tokens[i + op_len],
                                       re - (i + op_len), rhs_s, sizeof(rhs_s));
                if (rc != CDD_C_SUCCESS)
                  return rc;

                if (has_vptr && vop_ch != 0) {
                  rc = expr_is_vptr_or_fnptr(
                      lty, &tree->base_tokens->tokens[ls], i - ls, &is_lvp);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
                if (is_lvp) {
                  const char *vp = (strstr(lty, "const ") != NULL)
                                       ? "const void *"
                                       : "void *";
                  const char *cp = (strstr(lty, "const ") != NULL)
                                       ? "const char *"
                                       : "char *";
                  char repl[640];
                  const char *pooled_r = NULL;
                  size_t w;
                  CDD_SNPRINTF(repl, sizeof(repl),
                               "%s = (%s)((%s)(%s) %c (%s))", lhs_s, vp, cp,
                               lhs_s, vop_ch, rhs_s);
                  rc = cdd_pool_string_safe(tree, repl, &pooled_r);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = replace_token_with_text(
                      tree, &tree->base_tokens->tokens[ls],
                      CDD_TOKEN_IDENTIFIER, pooled_r, strlen(pooled_r));
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  for (w = ls + 1; w < re; w++) {
                    rc = replace_token_with_text(
                        tree, &tree->base_tokens->tokens[w],
                        tree->base_tokens->tokens[w].kind, "", 0);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                  i = re - 1;
                  continue;
                }

                if (has_i128 && strstr(lty, "int128") != NULL) {
                  int is_u = (strstr(lty, "uint128") != NULL ||
                              strstr(lty, "unsigned") != NULL);
                  const char *pfx = is_u ? "cdd_uint128" : "cdd_int128";
                  char repl[640];
                  const char *pooled_r = NULL;
                  size_t w;
                  ctx_p->used_int128 = 1;
                  if (is_shift_assign) {
                    CDD_SNPRINTF(repl, sizeof(repl),
                                 "%s_%s(%s, (unsigned int)(%s), &(%s))", pfx,
                                 i128_op, lhs_s, rhs_s, lhs_s);
                  } else {
                    CDD_SNPRINTF(repl, sizeof(repl), "%s_%s(%s, %s, &(%s))",
                                 pfx, i128_op, lhs_s, rhs_s, lhs_s);
                  }
                  rc = cdd_pool_string_safe(tree, repl, &pooled_r);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = replace_token_with_text(
                      tree, &tree->base_tokens->tokens[ls],
                      CDD_TOKEN_IDENTIFIER, pooled_r, strlen(pooled_r));
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  for (w = ls + 1; w < re; w++) {
                    rc = replace_token_with_text(
                        tree, &tree->base_tokens->tokens[w],
                        tree->base_tokens->tokens[w].kind, "", 0);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                  i = re - 1;
                  continue;
                }
              }
            }
          }
        }

        /* Unary `-x` or `~x` on 128-bit integer inside a statement block */
        if (has_i128 &&
            (tk->kind == CDD_TOKEN_TILDE || tk->kind == CDD_TOKEN_MINUS) &&
            i + 1 < tree->base_tokens->size &&
            tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_IDENTIFIER) {
          int is_unary = (tk->kind == CDD_TOKEN_TILDE);
          if (!is_unary && i > 0) {
            enum cdd_token_kind_t pk = tree->base_tokens->tokens[i - 1].kind;
            if (pk == CDD_TOKEN_ASSIGN || pk == CDD_TOKEN_LPAREN ||
                pk == CDD_TOKEN_COMMA || pk == CDD_TOKEN_KEYWORD_RETURN ||
                pk == CDD_TOKEN_COLON || pk == CDD_TOKEN_SEMICOLON ||
                pk == CDD_TOKEN_LBRACE) {
              is_unary = 1;
            }
          }
          if (is_unary) {
            rc = gnu_opt_find_node(tree->root, tk, &cidx, &owner);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (owner) {
              rc = gnu_expr_find_enclosing_block_stmt(owner, &blk_node,
                                                      &stmt_idx);
              if (rc != CDD_C_SUCCESS)
                return rc;
              in_exec = (blk_node != NULL);
            }
            if (in_exec) {
              cdd_token_t *ut = &tree->base_tokens->tokens[i + 1];
              char uty[128];
              int u_tn = 0;
              rc = cdd_eval_expr_type_scoped(ctx_p, owner, ut, 1,
                                             CDD_CST_TYPE_MODE_RVALUE, uty,
                                             sizeof(uty), &u_tn);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (!u_tn && strstr(uty, "int128") != NULL) {
                int is_u = (strstr(uty, "uint128") != NULL ||
                            strstr(uty, "unsigned") != NULL);
                int tid = ++ctx_p->i128_idx;
                char tmp_nm[64];
                char h_snip[320];
                const char *pooled_tmp = NULL;
                ctx_p->used_int128 = 1;
                CDD_SNPRINTF(tmp_nm, sizeof(tmp_nm), "__cdd_i128_%d", tid);
                CDD_SNPRINTF(h_snip, sizeof(h_snip),
                             "%s %s; { cdd_c_error_t __cdd_rc_%d = "
                             "%s_%s(%.*s, &%s); if (__cdd_rc_%d != "
                             "CDD_C_SUCCESS) {} } ",
                             is_u ? "cdd_uint128_t" : "cdd_int128_t", tmp_nm,
                             tid, is_u ? "cdd_uint128" : "cdd_int128",
                             tk->kind == CDD_TOKEN_TILDE ? "not" : "neg",
                             (int)ut->length, (const char *)ut->start, tmp_nm,
                             tid);
                rc =
                    gnu_splice_snippet_at(tree, &blk_node, stmt_idx, 0, h_snip);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = cdd_pool_string_safe(tree, tmp_nm, &pooled_tmp);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = replace_token_with_text(tree, tk, CDD_TOKEN_IDENTIFIER,
                                             pooled_tmp, strlen(pooled_tmp));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = replace_token_with_text(tree, ut, ut->kind, "", 0);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                i++;
                continue;
              }
            }
          }
        }

        /* Binary `+`, `-`, `*`, `/`, `%`, `&`, `|`, `^`, `<<`, `>>`, `==`,
           `!=`, `<`, `<=`, `>`, `>=` */
        {
          size_t bop_len = 0;
          const char *i128_fn = NULL;
          const char *cmp_sym = NULL;
          int is_shift = 0;
          char v_addsub = 0;

          if (tk->kind == CDD_TOKEN_PLUS) {
            bop_len = 1;
            i128_fn = "add";
            v_addsub = '+';
          } else if (tk->kind == CDD_TOKEN_MINUS) {
            bop_len = 1;
            i128_fn = "sub";
            v_addsub = '-';
          } else if (tk->kind == CDD_TOKEN_STAR) {
            bop_len = 1;
            i128_fn = "mul";
          } else if (tk->kind == CDD_TOKEN_SLASH) {
            bop_len = 1;
            i128_fn = "div";
          } else if (tk->length == 1 && tk->start[0] == '%') {
            bop_len = 1;
            i128_fn = "mod";
          } else if (tk->length == 1 && tk->start[0] == '&' &&
                     !(i + 1 < tree->base_tokens->size &&
                       tree->base_tokens->tokens[i + 1].length == 1 &&
                       tree->base_tokens->tokens[i + 1].start[0] == '&' &&
                       tree->base_tokens->tokens[i + 1].offset ==
                           tk->offset + 1)) {
            bop_len = 1;
            i128_fn = "and";
          } else if (tk->length == 1 && tk->start[0] == '|' &&
                     !(i + 1 < tree->base_tokens->size &&
                       tree->base_tokens->tokens[i + 1].length == 1 &&
                       tree->base_tokens->tokens[i + 1].start[0] == '|' &&
                       tree->base_tokens->tokens[i + 1].offset ==
                           tk->offset + 1)) {
            bop_len = 1;
            i128_fn = "or";
          } else if (tk->length == 1 && tk->start[0] == '^') {
            bop_len = 1;
            i128_fn = "xor";
          } else if (i + 1 < tree->base_tokens->size &&
                     ((tk->kind == CDD_TOKEN_LT &&
                       tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LT) ||
                      (tk->kind == CDD_TOKEN_GT &&
                       tree->base_tokens->tokens[i + 1].kind ==
                           CDD_TOKEN_GT)) &&
                     tree->base_tokens->tokens[i + 1].offset ==
                         tk->offset + 1) {
            bop_len = 2;
            is_shift = 1;
            i128_fn = (tk->kind == CDD_TOKEN_LT) ? "shl" : "shr";
          } else if (tk->kind == CDD_TOKEN_EQ) {
            bop_len = 1;
            cmp_sym = "==";
          } else if (tk->kind == CDD_TOKEN_NEQ) {
            bop_len = 1;
            cmp_sym = "!=";
          } else if (tk->kind == CDD_TOKEN_LT) {
            if (i + 1 < tree->base_tokens->size &&
                tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_ASSIGN &&
                tree->base_tokens->tokens[i + 1].offset == tk->offset + 1) {
              bop_len = 2;
              cmp_sym = "<=";
            } else {
              bop_len = 1;
              cmp_sym = "<";
            }
          } else if (tk->kind == CDD_TOKEN_GT) {
            if (i + 1 < tree->base_tokens->size &&
                tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_ASSIGN &&
                tree->base_tokens->tokens[i + 1].offset == tk->offset + 1) {
              bop_len = 2;
              cmp_sym = ">=";
            } else {
              bop_len = 1;
              cmp_sym = ">";
            }
          }

          /* Must follow an rvalue token (not unary `+`/`-`/`*`/`&`, and not a
             cast `(T)-1` `8b`) */
          if (bop_len > 0 && i > 0 && i + bop_len < tree->base_tokens->size) {
            size_t prev_bi = i;
            enum cdd_token_kind_t pk;
            while (prev_bi > 0 &&
                   tree->base_tokens->tokens[prev_bi - 1].length == 0) {
              prev_bi--;
            }
            if (prev_bi == 0)
              continue;
            pk = tree->base_tokens->tokens[prev_bi - 1].kind;
            if (pk == CDD_TOKEN_RPAREN) {
              int is_cast_u = 0;
              rc = gnu_opt_find_node(tree->root, tk, &cidx, &owner);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = expr_is_unary_after_cast(ctx_p, owner,
                                            tree->base_tokens->tokens,
                                            prev_bi - 1, &is_cast_u);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (is_cast_u)
                continue;
            }
            if (pk == CDD_TOKEN_IDENTIFIER || pk == CDD_TOKEN_NUMBER ||
                pk == CDD_TOKEN_CHAR || pk == CDD_TOKEN_RPAREN ||
                pk == CDD_TOKEN_RBRACKET ||
                (pk == CDD_TOKEN_OTHER &&
                 tree->base_tokens->tokens[prev_bi - 1]
                         .start[tree->base_tokens->tokens[prev_bi - 1].length -
                                1] == ')')) {
              size_t ls = i;
              size_t re = i + bop_len;
              int pd = 0;

              while (ls > 0) {
                cdd_token_t *ltok = &tree->base_tokens->tokens[ls - 1];
                enum cdd_token_kind_t lk = ltok->kind;
                if (lk == CDD_TOKEN_RPAREN || lk == CDD_TOKEN_RBRACKET)
                  pd++;
                else if (lk == CDD_TOKEN_LPAREN || lk == CDD_TOKEN_LBRACKET) {
                  if (pd == 0)
                    break;
                  pd--;
                } else if (pd == 0) {
                  if (lk == CDD_TOKEN_SEMICOLON || lk == CDD_TOKEN_COMMA ||
                      lk == CDD_TOKEN_LBRACE || lk == CDD_TOKEN_RBRACE ||
                      lk == CDD_TOKEN_ASSIGN || lk == CDD_TOKEN_COLON ||
                      lk == CDD_TOKEN_KEYWORD_RETURN ||
                      (ltok->length == 1 &&
                       (ltok->start[0] == '?' || ltok->start[0] == '|' ||
                        ltok->start[0] == '^'))) {
                    break;
                  }
                  if (ltok->length == 1 && ltok->start[0] == '&') {
                    const cdd_token_t *plt = &tree->base_tokens->tokens[ls - 2];
                    if ((plt->length == 1 && plt->start[0] == '&') ||
                        plt->kind == CDD_TOKEN_IDENTIFIER ||
                        plt->kind == CDD_TOKEN_NUMBER ||
                        plt->kind == CDD_TOKEN_RPAREN ||
                        plt->kind == CDD_TOKEN_RBRACKET) {
                      break;
                    }
                  }
                  if (cmp_sym == NULL &&
                      (lk == CDD_TOKEN_EQ || lk == CDD_TOKEN_NEQ ||
                       lk == CDD_TOKEN_LT || lk == CDD_TOKEN_GT)) {
                    break;
                  }
                }
                ls--;
              }

              pd = 0;
              while (re < tree->base_tokens->size) {
                cdd_token_t *rtok = &tree->base_tokens->tokens[re];
                enum cdd_token_kind_t rk = rtok->kind;
                if (rk == CDD_TOKEN_LPAREN || rk == CDD_TOKEN_LBRACKET)
                  pd++;
                else if (rk == CDD_TOKEN_RPAREN || rk == CDD_TOKEN_RBRACKET) {
                  if (pd == 0)
                    break;
                  pd--;
                } else if (pd == 0) {
                  if (rk == CDD_TOKEN_SEMICOLON || rk == CDD_TOKEN_COMMA ||
                      rk == CDD_TOKEN_RBRACE || rk == CDD_TOKEN_COLON ||
                      rk == CDD_TOKEN_ASSIGN ||
                      (rtok->length == 1 &&
                       (rtok->start[0] == '?' || rtok->start[0] == '|' ||
                        rtok->start[0] == '^'))) {
                    break;
                  }
                  if (re > i + bop_len && rtok->length == 1 &&
                      rtok->start[0] == '&') {
                    enum cdd_token_kind_t prk =
                        tree->base_tokens->tokens[re - 1].kind;
                    if (prk == CDD_TOKEN_IDENTIFIER ||
                        prk == CDD_TOKEN_NUMBER || prk == CDD_TOKEN_RPAREN ||
                        prk == CDD_TOKEN_RBRACKET) {
                      break;
                    }
                  }
                  if (cmp_sym == NULL &&
                      (rk == CDD_TOKEN_EQ || rk == CDD_TOKEN_NEQ ||
                       rk == CDD_TOKEN_LT || rk == CDD_TOKEN_GT)) {
                    break;
                  }
                  if (v_addsub != 0 && re > i + bop_len &&
                      (rk == CDD_TOKEN_PLUS || rk == CDD_TOKEN_MINUS)) {
                    break;
                  }
                }
                re++;
              }

              if (re > i + bop_len) {
                char lty[128];
                char rty[128];
                int l_tn = 0;
                int r_tn = 0;
                int ok_l = 0;
                int ok_r = 0;
                lty[0] = '\0';
                rty[0] = '\0';
                rc = gnu_opt_find_node(tree->root, tk, &cidx, &owner);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (owner) {
                  if (tree->base_tokens->tokens[ls].length >= 9 &&
                      memcmp(tree->base_tokens->tokens[ls].start, "((void *)",
                             9) == 0) {
                    CDD_SNPRINTF(lty, sizeof(lty), "%s", "void *");
                    ok_l = 1;
                  } else if (tree->base_tokens->tokens[ls].length >= 15 &&
                             memcmp(tree->base_tokens->tokens[ls].start,
                                    "((const void *)", 15) == 0) {
                    CDD_SNPRINTF(lty, sizeof(lty), "%s", "const void *");
                    ok_l = 1;
                  } else {
                    rc = gnu_opt_eval_type_scoped(
                        ctx_p, owner, &tree->base_tokens->tokens[ls], i - ls,
                        CDD_CST_TYPE_MODE_RVALUE, lty, sizeof(lty), &l_tn,
                        &ok_l);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    if (!ok_l || strcmp(lty, "int") == 0) {
                      rc = expr_fallback_ptr_operand_type(
                          &tree->base_tokens->tokens[ls], i - ls, lty,
                          sizeof(lty), &ok_l);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                    }
                  }
                  rc = gnu_opt_eval_type_scoped(
                      ctx_p, owner, &tree->base_tokens->tokens[i + bop_len],
                      re - (i + bop_len), CDD_CST_TYPE_MODE_RVALUE, rty,
                      sizeof(rty), &r_tn, &ok_r);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (!ok_r || strcmp(rty, "int") == 0) {
                    rc = expr_fallback_ptr_operand_type(
                        &tree->base_tokens->tokens[i + bop_len],
                        re - (i + bop_len), rty, sizeof(rty), &ok_r);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                }
                if ((ok_l || ok_r) && !l_tn && !r_tn) {
                  char lhs_s[192];
                  char rhs_s[192];
                  int l_vptr = 0;
                  int r_vptr = 0;
                  int l_i128 = (ok_l && strstr(lty, "int128") != NULL);
                  int r_i128 = (ok_r && strstr(rty, "int128") != NULL);

                  if (ok_l) {
                    rc = expr_is_vptr_or_fnptr(
                        lty, &tree->base_tokens->tokens[ls], i - ls, &l_vptr);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                  if (ok_r) {
                    rc = expr_is_vptr_or_fnptr(
                        rty, &tree->base_tokens->tokens[i + bop_len],
                        re - (i + bop_len), &r_vptr);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }

                  lhs_s[0] = '\0';
                  rhs_s[0] = '\0';
                  if ((has_vptr && v_addsub != 0 && (l_vptr || r_vptr)) ||
                      (has_i128 && ok_l && ok_r && (l_i128 || r_i128))) {
                    rc = gnu_tokens_to_str(&tree->base_tokens->tokens[ls],
                                           i - ls, lhs_s, sizeof(lhs_s));
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    rc = gnu_tokens_to_str(
                        &tree->base_tokens->tokens[i + bop_len],
                        re - (i + bop_len), rhs_s, sizeof(rhs_s));
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }

                  /* 1. `void *` / function-pointer binary `+` / `-` */
                  if (has_vptr && v_addsub != 0 && (l_vptr || r_vptr)) {
                    char repl[512];
                    const char *pooled_r = NULL;
                    int r_any_ptr =
                        ok_r && (r_vptr || strchr(rty, '*') != NULL);
                    int l_any_ptr =
                        ok_l && (l_vptr || strchr(lty, '*') != NULL);
                    size_t w;
                    repl[0] = '\0';
                    if (v_addsub == '-' &&
                        ((l_vptr && r_any_ptr) || (r_vptr && l_any_ptr))) {
                      CDD_SNPRINTF(repl, sizeof(repl),
                                   "((const char *)(%s) - (const char *)(%s))",
                                   lhs_s, rhs_s);
                    } else if (l_vptr && !r_vptr && !r_any_ptr) {
                      const char *vp = (strstr(lty, "const ") != NULL)
                                           ? "const void *"
                                           : "void *";
                      const char *cp = (strstr(lty, "const ") != NULL)
                                           ? "const char *"
                                           : "char *";
                      CDD_SNPRINTF(repl, sizeof(repl),
                                   "((%s)((%s)(%s) %c (%s)))", vp, cp, lhs_s,
                                   v_addsub, rhs_s);
                    } else if (r_vptr && !l_vptr && v_addsub == '+' &&
                               !l_any_ptr) {
                      const char *vp = (strstr(rty, "const ") != NULL)
                                           ? "const void *"
                                           : "void *";
                      const char *cp = (strstr(rty, "const ") != NULL)
                                           ? "const char *"
                                           : "char *";
                      CDD_SNPRINTF(repl, sizeof(repl),
                                   "((%s)((%s) + (%s)(%s)))", vp, lhs_s, cp,
                                   rhs_s);
                    }
                    if (repl[0] != '\0') {
                      rc = cdd_pool_string_safe(tree, repl, &pooled_r);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      rc = replace_token_with_text(
                          tree, &tree->base_tokens->tokens[ls],
                          CDD_TOKEN_IDENTIFIER, pooled_r, strlen(pooled_r));
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      for (w = ls + 1; w < re; w++) {
                        rc = replace_token_with_text(
                            tree, &tree->base_tokens->tokens[w],
                            tree->base_tokens->tokens[w].kind, "", 0);
                        if (rc != CDD_C_SUCCESS)
                          return rc;
                      }
                      i = re - 1;
                      continue;
                    }
                  }

                  /* 2. `__int128` binary & comparison operators */
                  if (has_i128 && ok_l && ok_r && (l_i128 || r_i128)) {
                    rc = gnu_expr_find_enclosing_block_stmt(owner, &blk_node,
                                                            &stmt_idx);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    in_exec = (blk_node != NULL);
                    if (in_exec) {
                      int is_u = (strstr(lty, "uint128") != NULL ||
                                  strstr(lty, "unsigned") != NULL ||
                                  strstr(rty, "uint128") != NULL ||
                                  strstr(rty, "unsigned") != NULL);
                      const char *pfx = is_u ? "cdd_uint128" : "cdd_int128";
                      int tid = ++ctx_p->i128_idx;
                      char h_snip[640];
                      char expr_repl[128];
                      const char *pooled_er = NULL;
                      size_t w;
                      ctx_p->used_int128 = 1;

                      if (cmp_sym != NULL) {
                        CDD_SNPRINTF(
                            h_snip, sizeof(h_snip),
                            "int __cdd_i128_cmp_%d = 0; { cdd_c_error_t "
                            "__cdd_rc_%d = %s_cmp(%s, %s, &__cdd_i128_cmp_%d); "
                            "if (__cdd_rc_%d != CDD_C_SUCCESS) {} } ",
                            tid, tid, pfx, lhs_s, rhs_s, tid, tid);
                        CDD_SNPRINTF(expr_repl, sizeof(expr_repl),
                                     "(__cdd_i128_cmp_%d %s 0)", tid, cmp_sym);
                      } else if (is_shift) {
                        CDD_SNPRINTF(
                            h_snip, sizeof(h_snip),
                            "%s_t __cdd_i128_%d; { cdd_c_error_t __cdd_rc_%d = "
                            "%s_%s(%s, (unsigned int)(%s), &__cdd_i128_%d); "
                            "if (__cdd_rc_%d != CDD_C_SUCCESS) {} } ",
                            pfx, tid, tid, pfx, i128_fn, lhs_s, rhs_s, tid,
                            tid);
                        CDD_SNPRINTF(expr_repl, sizeof(expr_repl),
                                     "__cdd_i128_%d", tid);
                      } else {
                        CDD_SNPRINTF(
                            h_snip, sizeof(h_snip),
                            "%s_t __cdd_i128_%d; { cdd_c_error_t __cdd_rc_%d = "
                            "%s_%s(%s, %s, &__cdd_i128_%d); if (__cdd_rc_%d != "
                            "CDD_C_SUCCESS) {} } ",
                            pfx, tid, tid, pfx, i128_fn, lhs_s, rhs_s, tid,
                            tid);
                        CDD_SNPRINTF(expr_repl, sizeof(expr_repl),
                                     "__cdd_i128_%d", tid);
                      }

                      rc = gnu_splice_snippet_at(tree, &blk_node, stmt_idx, 0,
                                                 h_snip);
                      if (rc != CDD_C_SUCCESS)
                        return rc;

                      rc = cdd_pool_string_safe(tree, expr_repl, &pooled_er);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      rc = replace_token_with_text(
                          tree, &tree->base_tokens->tokens[ls],
                          CDD_TOKEN_IDENTIFIER, pooled_er, strlen(pooled_er));
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      for (w = ls + 1; w < re; w++) {
                        rc = replace_token_with_text(
                            tree, &tree->base_tokens->tokens[w],
                            tree->base_tokens->tokens[w].kind, "", 0);
                        if (rc != CDD_C_SUCCESS)
                          return rc;
                      }
                      i = re - 1;
                      continue;
                    }
                  }
                }
              }
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}
