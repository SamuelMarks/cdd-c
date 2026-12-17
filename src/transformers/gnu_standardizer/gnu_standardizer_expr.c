/**
 * @file gnu_standardizer_expr.c
 * @brief Expression and compound literal standardization pass for GNU
 * standardizer.
 */

/* clang-format off */
#include "gnu_standardizer_expr_internal.h"
/* clang-format on */

/**
 * @brief Checks if a condition slice `tokens[start..end)` contains side effects
 * (calls, `++`/`--`, or assignments) requiring temporary hoisting in `x ?: y`.
 *
 * @param[in] tokens Base token array.
 * @param[in] start Inclusive start index.
 * @param[in] end Exclusive end index.
 * @param[out] out_has_side_effect Receives 1 if non-trivial/side-effecting.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
expr_cond_has_side_effects(const cdd_token_t *tokens, size_t start, size_t end,
                           int *out_has_side_effect) {
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has_side_effect = 0;
  for (k = start; k < end; k++) {
    if (tokens[k].kind == CDD_TOKEN_IDENTIFIER && k + 1 < end &&
        tokens[k + 1].kind == CDD_TOKEN_LPAREN) {
      *out_has_side_effect = 1;
      return CDD_C_SUCCESS;
    }
    if (tokens[k].kind == CDD_TOKEN_ASSIGN ||
        tokens[k].kind == CDD_TOKEN_LBRACE) {
      *out_has_side_effect = 1;
      return CDD_C_SUCCESS;
    }
    if (k + 1 < end && ((tokens[k].kind == CDD_TOKEN_PLUS &&
                         tokens[k + 1].kind == CDD_TOKEN_PLUS) ||
                        (tokens[k].kind == CDD_TOKEN_MINUS &&
                         tokens[k + 1].kind == CDD_TOKEN_MINUS))) {
      *out_has_side_effect = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Locates the enclosing statement node and its index inside the nearest
 * `CDD_CST_BLOCK`, setting `*out_block` to NULL if not inside a block.
 */
NO_DISCARD cdd_c_error_t gnu_expr_find_enclosing_block_stmt(
    cdd_cst_node_t *node, cdd_cst_node_t **out_block, size_t *out_stmt_idx) {
  cdd_cst_node_t *cur = node;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_block = NULL;
  *out_stmt_idx = 0;
  while (cur->parent) {
    if (cur->parent->kind == CDD_CST_BLOCK) {
      cdd_cst_node_t *blk = cur->parent;
      size_t j = 0;
      while (blk->children[j].kind != CDD_CST_CHILD_NODE ||
             blk->children[j].val.node != cur) {
        j++;
      }
      *out_block = blk;
      *out_stmt_idx = j;
      return CDD_C_SUCCESS;
    }
    cur = cur->parent;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Maps well-known standard C / POSIX pointer-returning function names to
 * `"void *"` or `"char *"` when system headers are not parsed.
 */
NO_DISCARD cdd_c_error_t gnu_expr_known_ptr_return_fn(const cdd_token_t *tok,
                                                      const char **out_ret_ty) {
  static const char *const k_voidp[] = {
      "newlocale", "duplocale", "uselocale", "fopen",  "fdopen",  "freopen",
      "tmpfile",   "opendir",   "readdir",   "dlopen", "dlsym",   "mmap",
      "malloc",    "calloc",    "realloc",   "memchr", "memrchr", "memmem",
      "memcpy",    "mempcpy",   "memmove",   "memset", "bsearch"};
  static const char *const k_charp[] = {
      "setlocale", "getenv",    "secure_getenv", "strdup",  "strndup",
      "strchr",    "strrchr",   "strchrnul",     "strstr",  "strcasestr",
      "strpbrk",   "strtok",    "strtok_r",      "strsep",  "stpcpy",
      "stpncpy",   "strcpy",    "strncpy",       "strcat",  "strncat",
      "strerror",  "strsignal", "dlerror",       "fgets",   "fgetln",
      "realpath",  "getcwd",    "ttyname",       "dirname", "basename",
      "mkdtemp",   "mktemp"};
  static const char *const k_wcharp[] = {"wcschr", "wcsrchr", "wcsstr",
                                         "wmemchr"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_ret_ty = NULL;
  for (k = 0; k < sizeof(k_voidp) / sizeof(k_voidp[0]); k++) {
    size_t l = strlen(k_voidp[k]);
    if (tok->length == l && memcmp(tok->start, k_voidp[k], l) == 0) {
      *out_ret_ty = "void *";
      return CDD_C_SUCCESS;
    }
  }
  for (k = 0; k < sizeof(k_charp) / sizeof(k_charp[0]); k++) {
    size_t l = strlen(k_charp[k]);
    if (tok->length == l && memcmp(tok->start, k_charp[k], l) == 0) {
      *out_ret_ty = "char *";
      return CDD_C_SUCCESS;
    }
  }
  for (k = 0; k < sizeof(k_wcharp) / sizeof(k_wcharp[0]); k++) {
    size_t l = strlen(k_wcharp[k]);
    if (tok->length == l && memcmp(tok->start, k_wcharp[k], l) == 0) {
      *out_ret_ty = "wchar_t *";
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Extracts a leading pointer cast `(T *)` from `toks[0..cnt)` into
 * `out_ty` if present.
 */
NO_DISCARD cdd_c_error_t
gnu_expr_extract_leading_ptr_cast(const cdd_token_t *toks, size_t cnt,
                                  char *out_ty, size_t cap, int *out_found) {
  size_t rp = 0;
  int pd = 0;
  size_t k;
  int has_star = 0;
  cdd_c_error_t rc;
  *out_found = 0;
  if (cnt <= 2 || toks[0].kind != CDD_TOKEN_LPAREN)
    return CDD_C_SUCCESS;
  for (k = 0; k < cnt; k++) {
    if (toks[k].kind == CDD_TOKEN_LPAREN)
      pd++;
    else if (toks[k].kind == CDD_TOKEN_RPAREN) {
      pd--;
      if (pd == 0) {
        rp = k;
        break;
      }
    } else if (pd == 1 && toks[k].kind == CDD_TOKEN_STAR) {
      has_star = 1;
    }
  }
  if (!has_star || rp <= 1 || rp + 1 >= cnt)
    return CDD_C_SUCCESS;
  rc = gnu_tokens_to_str(&toks[1], rp - 1, out_ty, cap);
  if (rc != CDD_C_SUCCESS)
    return rc;
  *out_found = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Infers the temporary declaration type for GNU Elvis `lhs ?: rhs`
 * (`5`), inspecting semantic types, pointer casts, string literals, enclosing
 * variable declarations/assignments, return types, and POSIX calls.
 *
 * @param[in] ctx_p GNU standardizer context.
 * @param[in] owning_node Enclosing CST node.
 * @param[in] tokens Base token array.
 * @param[in] total Total base token count.
 * @param[in] lhs_start Inclusive start token index of LHS.
 * @param[in] q_idx Index of `?` token (`:` is at `q_idx + 1`).
 * @param[out] cond_type Destination buffer for inferred C type.
 * @param[in] cond_cap Capacity of `cond_type`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t expr_infer_elvis_type(
    struct gnu_standardizer_ctx_t *ctx_p, cdd_cst_node_t *owning_node,
    const cdd_token_t *tokens, size_t total, size_t lhs_start, size_t q_idx,
    char *cond_type, size_t cond_cap) {
  int ev_ok = 0;
  size_t rhs_s = q_idx + 2;
  size_t rhs_e;
  int pd = 0;
  cdd_c_error_t rc;

  CDD_SNPRINTF(cond_type, cond_cap, "int");
  rc = gnu_opt_eval_type_scoped(ctx_p, owning_node, &tokens[lhs_start],
                                q_idx - lhs_start, CDD_CST_TYPE_MODE_RVALUE,
                                cond_type, cond_cap, NULL, &ev_ok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (ev_ok && strcmp(cond_type, "int") != 0 &&
      strcmp(cond_type, "int *") != 0) {
    return CDD_C_SUCCESS;
  }

  if (ev_ok && ctx_p->sem_env) {
    if (tokens[lhs_start].kind == CDD_TOKEN_IDENTIFIER &&
        tokens[lhs_start + 1].kind == CDD_TOKEN_LPAREN &&
        tokens[lhs_start].length < 96) {
      cdd_cst_scope_t *sc = ctx_p->sem_env->global_scope;
      cdd_cst_symbol_t *fsym = NULL;
      char fnm[96];
      memcpy(fnm, tokens[lhs_start].start, tokens[lhs_start].length);
      fnm[tokens[lhs_start].length] = '\0';
      rc = gnu_opt_scope_for_node(ctx_p->sem_env, owning_node, &sc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = gnu_opt_scope_lookup(sc, fnm, CDD_CST_SYMBOL_FUNCTION, &fsym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (fsym && fsym->type_str && strcmp(fsym->type_str, "int") == 0) {
        return CDD_C_SUCCESS;
      }
    }
  }

  {
    int found_cast = 0;
    rc =
        gnu_expr_extract_leading_ptr_cast(&tokens[lhs_start], q_idx - lhs_start,
                                          cond_type, cond_cap, &found_cast);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (found_cast)
      return CDD_C_SUCCESS;
  }

  if (lhs_start >= 2 && tokens[lhs_start - 1].kind == CDD_TOKEN_ASSIGN) {
    size_t eq_idx = lhs_start - 1;
    size_t ts = eq_idx;
    int b_pd = 0;
    int has_lv_op = 0;
    while (ts > 0) {
      const cdd_token_t *dt = &tokens[ts - 1];
      if (dt->kind == CDD_TOKEN_RPAREN || dt->kind == CDD_TOKEN_RBRACKET) {
        b_pd++;
        has_lv_op = 1;
      } else if (dt->kind == CDD_TOKEN_LPAREN ||
                 dt->kind == CDD_TOKEN_LBRACKET) {
        if (b_pd == 0)
          break;
        b_pd--;
      } else if (b_pd == 0 &&
                 (dt->kind == CDD_TOKEN_SEMICOLON ||
                  dt->kind == CDD_TOKEN_LBRACE ||
                  dt->kind == CDD_TOKEN_RBRACE || dt->kind == CDD_TOKEN_COLON ||
                  dt->kind == CDD_TOKEN_KEYWORD_ELSE ||
                  (dt->length == 2 && memcmp(dt->start, "do", 2) == 0))) {
        break;
      } else if (b_pd == 0 &&
                 (dt->kind == CDD_TOKEN_DOT || dt->kind == CDD_TOKEN_ARROW ||
                  dt->kind == CDD_TOKEN_ASSIGN)) {
        has_lv_op = 1;
      }
      ts--;
    }
    while (ts < eq_idx && tokens[ts].length == 0)
      ts++;
    /* Skip unbraced `if (cond)` / `while (cond)` / `for (...)` header before
       assignment lvalue */
    if (ts < eq_idx &&
        (tokens[ts].kind == CDD_TOKEN_KEYWORD_IF ||
         (tokens[ts].length == 5 &&
          memcmp(tokens[ts].start, "while", 5) == 0) ||
         (tokens[ts].length == 3 && memcmp(tokens[ts].start, "for", 3) == 0)) &&
        ts + 1 < eq_idx && tokens[ts + 1].kind == CDD_TOKEN_LPAREN) {
      size_t h_rp = ts + 1;
      int h_pd = 0;
      for (;; h_rp++) {
        if (tokens[h_rp].kind == CDD_TOKEN_LPAREN)
          h_pd++;
        else if (tokens[h_rp].kind == CDD_TOKEN_RPAREN) {
          h_pd--;
          if (h_pd == 0) {
            ts = h_rp + 1;
            break;
          }
        }
      }
      while (ts < eq_idx && tokens[ts].length == 0)
        ts++;
    }
    if (ts < eq_idx && tokens[ts].kind == CDD_TOKEN_STAR)
      has_lv_op = 1;

    if (!has_lv_op && eq_idx >= ts + 2 &&
        tokens[eq_idx - 1].kind == CDD_TOKEN_IDENTIFIER) {
      size_t ds = eq_idx - 1;
      size_t fk = ts;
      char decl_ty[160];
      while (fk < ds && (tokens[fk].length == 0 ||
                         (tokens[fk].length == 6 &&
                          memcmp(tokens[fk].start, "static", 6) == 0) ||
                         (tokens[fk].length == 8 &&
                          memcmp(tokens[fk].start, "register", 8) == 0) ||
                         (tokens[fk].length == 4 &&
                          memcmp(tokens[fk].start, "auto", 4) == 0))) {
        fk++;
      }
      if (fk < ds) {
        rc = gnu_tokens_to_str(&tokens[fk], ds - fk, decl_ty, sizeof(decl_ty));
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (decl_ty[0] != '\0' && strcmp(decl_ty, "__auto_type") != 0) {
          CDD_SNPRINTF(cond_type, cond_cap, "%s", decl_ty);
          return CDD_C_SUCCESS;
        }
      }
    } else if (ts < eq_idx) {
      char aty[160];
      int aok = 0;
      rc = gnu_opt_eval_type_scoped(ctx_p, owning_node, &tokens[ts],
                                    eq_idx - ts, CDD_CST_TYPE_MODE_RVALUE, aty,
                                    sizeof(aty), NULL, &aok);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (aok && strcmp(aty, "int") != 0 &&
          !(strcmp(cond_type, "int *") == 0 && strchr(aty, '*') == NULL)) {
        CDD_SNPRINTF(cond_type, cond_cap, "%s", aty);
        return CDD_C_SUCCESS;
      }
    }
  }

  rhs_e = rhs_s;
  while (rhs_e < total) {
    enum cdd_token_kind_t rk = tokens[rhs_e].kind;
    if (rk == CDD_TOKEN_LPAREN || rk == CDD_TOKEN_LBRACKET ||
        rk == CDD_TOKEN_LBRACE) {
      pd++;
    } else if (rk == CDD_TOKEN_RPAREN || rk == CDD_TOKEN_RBRACKET ||
               rk == CDD_TOKEN_RBRACE) {
      if (pd == 0)
        break;
      pd--;
    } else if (pd == 0 && (rk == CDD_TOKEN_SEMICOLON || rk == CDD_TOKEN_COMMA ||
                           rk == CDD_TOKEN_COLON)) {
      break;
    }
    rhs_e++;
  }
  if (rhs_e > rhs_s) {
    char rty[160];
    int rok = 0;
    int found_rcast = 0;
    if (tokens[rhs_s].kind == CDD_TOKEN_STRING) {
      CDD_SNPRINTF(cond_type, cond_cap, "const char *");
      return CDD_C_SUCCESS;
    }
    if (rhs_s + 1 < rhs_e && tokens[rhs_s].kind == CDD_TOKEN_IDENTIFIER &&
        tokens[rhs_s].length == 1 && tokens[rhs_s].start[0] == 'L' &&
        tokens[rhs_s + 1].kind == CDD_TOKEN_STRING) {
      CDD_SNPRINTF(cond_type, cond_cap, "const wchar_t *");
      return CDD_C_SUCCESS;
    }
    rc = gnu_expr_extract_leading_ptr_cast(&tokens[rhs_s], rhs_e - rhs_s,
                                           cond_type, cond_cap, &found_rcast);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (found_rcast)
      return CDD_C_SUCCESS;
    rc = gnu_opt_eval_type_scoped(ctx_p, owning_node, &tokens[rhs_s],
                                  rhs_e - rhs_s, CDD_CST_TYPE_MODE_RVALUE, rty,
                                  sizeof(rty), NULL, &rok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rok && strcmp(rty, "int") != 0 &&
        !(strcmp(cond_type, "int *") == 0 &&
          (strchr(rty, '*') == NULL || strcmp(rty, "void *") == 0))) {
      CDD_SNPRINTF(cond_type, cond_cap, "%s", rty);
      return CDD_C_SUCCESS;
    }
    if (tokens[rhs_s].kind == CDD_TOKEN_IDENTIFIER) {
      const char *kp = NULL;
      rc = gnu_expr_known_ptr_return_fn(&tokens[rhs_s], &kp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (kp) {
        CDD_SNPRINTF(cond_type, cond_cap, "%s", kp);
        return CDD_C_SUCCESS;
      }
    }
  }

  if (tokens[lhs_start].kind == CDD_TOKEN_IDENTIFIER) {
    const char *kp = NULL;
    rc = gnu_expr_known_ptr_return_fn(&tokens[lhs_start], &kp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (kp) {
      CDD_SNPRINTF(cond_type, cond_cap, "%s", kp);
      return CDD_C_SUCCESS;
    }
  }
  if (lhs_start >= 2 && tokens[lhs_start - 1].kind == CDD_TOKEN_LPAREN &&
      tokens[lhs_start - 2].kind == CDD_TOKEN_IDENTIFIER) {
    const cdd_token_t *ot = &tokens[lhs_start - 2];
    if ((ot->length == 9 && memcmp(ot->start, "uselocale", 9) == 0) ||
        (ot->length == 10 && memcmp(ot->start, "freelocale", 10) == 0) ||
        (ot->length == 4 && memcmp(ot->start, "free", 4) == 0)) {
      CDD_SNPRINTF(cond_type, cond_cap, "void *");
      return CDD_C_SUCCESS;
    }
    if ((ot->length == 4 && memcmp(ot->start, "puts", 4) == 0) ||
        (ot->length == 6 && memcmp(ot->start, "strlen", 6) == 0) ||
        (ot->length == 6 && memcmp(ot->start, "strcmp", 6) == 0) ||
        (ot->length == 6 && memcmp(ot->start, "strdup", 6) == 0)) {
      CDD_SNPRINTF(cond_type, cond_cap, "const char *");
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `fn_node` (`CDD_CST_FUNCTION_DEFINITION`) has a
 * non-pointer `void` return type, even when attributes or parenthesized
 * function names precede the parameter list (`6`).
 *
 * @param[in] fn_node Enclosing `CDD_CST_FUNCTION_DEFINITION` node.
 * @param[out] out_is_void_fn Receives 1 if `fn_node` returns `void`, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
expr_is_void_fn_def(const cdd_cst_node_t *fn_node, int *out_is_void_fn) {
  size_t body_j = fn_node->num_children;
  size_t j;
  size_t param_lp_j = 0;
  int found_params = 0;
  int saw_void = 0;
  int saw_star = 0;
  int inner_pd = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_void_fn = 0;

  for (j = 0; j < fn_node->num_children; j++) {
    if (fn_node->children[j].kind == CDD_CST_CHILD_NODE &&
        fn_node->children[j].val.node->kind == CDD_CST_BLOCK) {
      body_j = j;
      break;
    }
  }
  if (body_j == 0 || body_j == fn_node->num_children)
    return CDD_C_SUCCESS;

  j = body_j;
  while (j > 0) {
    const cdd_token_t *tk;
    j--;
    tk = fn_node->children[j].val.token;
    if (tk->length == 0)
      continue;
    if (tk->kind == CDD_TOKEN_RPAREN) {
      int pd = 1;
      while (j > 0 && pd > 0) {
        j--;
        if (fn_node->children[j].kind == CDD_CST_CHILD_TOKEN) {
          const cdd_token_t *pt = fn_node->children[j].val.token;
          if (pt->length == 0)
            continue;
          if (pt->kind == CDD_TOKEN_RPAREN)
            pd++;
          else if (pt->kind == CDD_TOKEN_LPAREN)
            pd--;
        }
      }
      if (pd == 0) {
        size_t prev_j = j;
        while (prev_j > 0 &&
               fn_node->children[prev_j - 1].kind == CDD_CST_CHILD_TOKEN &&
               fn_node->children[prev_j - 1].val.token->length == 0) {
          prev_j--;
        }
        if (prev_j > 0 &&
            fn_node->children[prev_j - 1].kind == CDD_CST_CHILD_TOKEN) {
          const cdd_token_t *at = fn_node->children[prev_j - 1].val.token;
          if ((at->length == 13 &&
               memcmp(at->start, "__attribute__", 13) == 0) ||
              (at->length == 11 && memcmp(at->start, "__attribute", 11) == 0) ||
              (at->length == 7 && memcmp(at->start, "__asm__", 7) == 0) ||
              (at->length == 3 && memcmp(at->start, "asm", 3) == 0)) {
            j = prev_j - 1;
            continue;
          }
        }
        param_lp_j = j;
        found_params = 1;
        break;
      }
    }
  }
  if (!found_params || param_lp_j == 0)
    return CDD_C_SUCCESS;

  for (j = 0; j < param_lp_j; j++) {
    const cdd_token_t *st;
    if (fn_node->children[j].kind != CDD_CST_CHILD_TOKEN)
      continue;
    st = fn_node->children[j].val.token;
    if (st->length == 0)
      continue;
    {
      size_t ci = 0;
      while (ci < st->length) {
        char ch = (char)st->start[ci];
        if (ch == '(') {
          inner_pd++;
          ci++;
          continue;
        }
        if (ch == ')') {
          if (inner_pd > 0)
            inner_pd--;
          ci++;
          continue;
        }
        if (ch == '*' && inner_pd <= 1) {
          saw_star = 1;
          ci++;
          continue;
        }
        if (inner_pd == 0) {
          if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              ch == '_') {
            size_t ws = ci;
            while (ci < st->length &&
                   ((st->start[ci] >= 'a' && st->start[ci] <= 'z') ||
                    (st->start[ci] >= 'A' && st->start[ci] <= 'Z') ||
                    (st->start[ci] >= '0' && st->start[ci] <= '9') ||
                    st->start[ci] == '_')) {
              ci++;
            }
            if (ci - ws == 4 && memcmp(st->start + ws, "void", 4) == 0) {
              saw_void = 1;
            }
            continue;
          }
        }
        ci++;
      }
    }
  }
  *out_is_void_fn = (saw_void && !saw_star) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Standardizes GNU expression extensions (`__extension__`,
 * `__builtin_shuffle`, `__alignof__`, anonymous structs/unions, cast-as-lvalue,
 * omitted ternary middle operands, and `return (void)expr;`) using semantic
 * context.
 */
cdd_c_error_t gnu_standardize_expr_ctx(cdd_cst_tree_t *tree,
                                       struct gnu_standardizer_ctx_t *gctx) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  struct gnu_standardizer_ctx_t local_ctx;
  struct gnu_standardizer_ctx_t *ctx_p = gctx;
  int is_msvc = 0;
  int is_iso_c89 = 0;

  if (!ctx_p) {
    memset(&local_ctx, 0, sizeof(local_ctx));
    ctx_p = &local_ctx;
  }
  rc = gnu_is_msvc_target(ctx_p->config, &is_msvc);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = gnu_is_strict_iso_c89(ctx_p->config, &is_iso_c89);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *tok = &tree->base_tokens->tokens[i];
    if (tok->kind == CDD_TOKEN_IDENTIFIER) {
      if (tok->length == 13 && memcmp(tok->start, "__extension__", 13) == 0) {
        rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (tok->length == 17 &&
                 memcmp(tok->start, "__builtin_shuffle", 17) == 0) {
        rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER,
                                     "cdd_builtin_shuffle", 19);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (tok->length == 23 &&
                 memcmp(tok->start, "__builtin_shufflevector", 23) == 0) {
        rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER,
                                     "cdd_builtin_shufflevector", 25);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if ((tok->length == 11 &&
                  memcmp(tok->start, "__alignof__", 11) == 0) ||
                 (tok->length == 9 &&
                  memcmp(tok->start, "__alignof", 9) == 0)) {
        int handled_c89_align = 0;
        if (is_iso_c89 && i + 2 < tree->base_tokens->size &&
            tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
          size_t rp_a = 0;
          int apd = 0;
          size_t ak;
          for (ak = i + 1; ak < tree->base_tokens->size && rp_a == 0; ak++) {
            if (tree->base_tokens->tokens[ak].kind == CDD_TOKEN_LPAREN)
              apd++;
            else if (tree->base_tokens->tokens[ak].kind == CDD_TOKEN_RPAREN) {
              apd--;
              if (apd == 0)
                rp_a = ak;
            }
          }
          if (rp_a > i + 2) {
            char inner_a[256];
            char repl_a[384];
            const char *pooled_a = NULL;
            int is_type_op = 0;
            int has_brack = 0;
            int in_const_ctx = 0;
            size_t bk_a;
            int b_br = 0;

            for (ak = i + 2; ak < rp_a; ak++) {
              int tkw = 0;
              if (tree->base_tokens->tokens[ak].kind == CDD_TOKEN_LBRACKET)
                has_brack = 1;
              else if (tree->base_tokens->tokens[ak].kind == CDD_TOKEN_STAR)
                is_type_op = 1;
              rc = gnu_is_type_kw_tok(&tree->base_tokens->tokens[ak], &tkw);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (tkw)
                is_type_op = 1;
            }
            if (!is_type_op && !has_brack) {
              size_t oc_i = 0;
              cdd_cst_node_t *on_a = NULL;
              char eb_a[128];
              int ev_tn = 0;
              int ev_ok = 0;
              rc = gnu_opt_find_node(tree->root, tok, &oc_i, &on_a);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = gnu_opt_eval_type_scoped(
                  ctx_p, on_a, &tree->base_tokens->tokens[i + 2],
                  rp_a - (i + 2), CDD_CST_TYPE_MODE_EXACT, eb_a, sizeof(eb_a),
                  &ev_tn, &ev_ok);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (ev_ok && ev_tn)
                is_type_op = 1;
            }
            for (bk_a = i; bk_a > 0;) {
              const cdd_token_t *btk;
              bk_a--;
              btk = &tree->base_tokens->tokens[bk_a];
              if (btk->kind == CDD_TOKEN_RBRACKET)
                b_br++;
              else if (btk->kind == CDD_TOKEN_LBRACKET) {
                if (b_br == 0) {
                  in_const_ctx = 1;
                  break;
                }
                b_br--;
              } else if (btk->kind == CDD_TOKEN_SEMICOLON ||
                         btk->kind == CDD_TOKEN_LBRACE ||
                         btk->kind == CDD_TOKEN_RBRACE) {
                break;
              } else if (btk->length == 4 &&
                         (memcmp(btk->start, "case", 4) == 0 ||
                          memcmp(btk->start, "enum", 4) == 0)) {
                in_const_ctx = 1;
                break;
              }
            }
            rc = gnu_tokens_to_str(&tree->base_tokens->tokens[i + 2],
                                   rp_a - (i + 2), inner_a, sizeof(inner_a));
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_type_op && !has_brack && !in_const_ctx) {
              CDD_SNPRINTF(repl_a, sizeof(repl_a),
                           "((unsigned long)&(((struct { char __c; %s __x; } "
                           "*)0)->__x))",
                           inner_a);
            } else {
              CDD_SNPRINTF(repl_a, sizeof(repl_a), "sizeof(%s)", inner_a);
            }
            rc = cdd_pool_string_safe(tree, repl_a, &pooled_a);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER,
                                         pooled_a, strlen(pooled_a));
            if (rc != CDD_C_SUCCESS)
              return rc;
            for (ak = i + 1; ak <= rp_a; ak++) {
              rc = replace_token_with_text(tree, &tree->base_tokens->tokens[ak],
                                           CDD_TOKEN_OTHER, "", 0);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            i = rp_a;
            handled_c89_align = 1;
          }
        }
        if (!handled_c89_align) {
          const char *align_kw =
              is_msvc ? "__alignof" : (is_iso_c89 ? "sizeof" : "_Alignof");
          rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER,
                                       align_kw, strlen(align_kw));
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    } else if (tok->kind == CDD_TOKEN_LPAREN) {
      size_t k;
      int is_cast_lvalue = 0;
      size_t rparen_idx = 0;
      for (k = i + 1; k < tree->base_tokens->size; k++) {
        if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_RPAREN) {
          rparen_idx = k;
          break;
        } else if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_SEMICOLON ||
                   tree->base_tokens->tokens[k].kind == CDD_TOKEN_LBRACE ||
                   tree->base_tokens->tokens[k].kind == CDD_TOKEN_RBRACE) {
          break;
        }
      }
      if (rparen_idx > i + 1 && rparen_idx + 2 < tree->base_tokens->size) {
        if (tree->base_tokens->tokens[rparen_idx + 1].kind ==
                CDD_TOKEN_IDENTIFIER &&
            tree->base_tokens->tokens[rparen_idx + 2].kind ==
                CDD_TOKEN_ASSIGN) {
          size_t tk_i;
          is_cast_lvalue = 1;
          if (i > 0) {
            enum cdd_token_kind_t pk = tree->base_tokens->tokens[i - 1].kind;
            if (pk != CDD_TOKEN_SEMICOLON && pk != CDD_TOKEN_LBRACE &&
                pk != CDD_TOKEN_RBRACE && pk != CDD_TOKEN_COLON &&
                pk != CDD_TOKEN_LPAREN && pk != CDD_TOKEN_COMMA &&
                pk != CDD_TOKEN_ASSIGN) {
              is_cast_lvalue = 0;
            }
          }
          for (tk_i = i + 1; is_cast_lvalue && tk_i < rparen_idx; tk_i++) {
            const cdd_token_t *ctk = &tree->base_tokens->tokens[tk_i];
            if (ctk->length > 0 && ctk->kind != CDD_TOKEN_STAR &&
                !(isalpha((unsigned char)ctk->start[0]) ||
                  ctk->start[0] == '_')) {
              is_cast_lvalue = 0;
            }
          }
          if (is_cast_lvalue &&
              tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_IDENTIFIER &&
              tree->base_tokens->tokens[i + 1].length == 5 &&
              memcmp(tree->base_tokens->tokens[i + 1].start, "union", 5) == 0) {
            is_cast_lvalue = 2;
          }
        }
      }

      if (is_cast_lvalue == 2) {
        rc = replace_token_with_text(tree,
                                     &tree->base_tokens->tokens[rparen_idx],
                                     CDD_TOKEN_RPAREN, "){", 2);
        if (rc != CDD_C_SUCCESS)
          return rc;

        rc = replace_token_with_text(
            tree, &tree->base_tokens->tokens[rparen_idx + 1],
            tree->base_tokens->tokens[rparen_idx + 1].kind, "}", 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (is_cast_lvalue == 1) {
        size_t val_len = tree->base_tokens->tokens[rparen_idx + 1].length;
        char *buf;
        const char *pooled;

        rc = replace_token_with_text(tree, tok, CDD_TOKEN_LPAREN, "*(", 2);
        if (rc != CDD_C_SUCCESS)
          return rc;

        rc = replace_token_with_text(tree,
                                     &tree->base_tokens->tokens[rparen_idx],
                                     CDD_TOKEN_RPAREN, "*)", 2);
        if (rc != CDD_C_SUCCESS)
          return rc;

        rc = gnu_malloc(val_len + 2, (void **)&buf);
        if (rc != CDD_C_SUCCESS)
          return rc;
        buf[0] = '&';
        memcpy(buf + 1, tree->base_tokens->tokens[rparen_idx + 1].start,
               val_len);
        buf[val_len + 1] = '\0';
        rc = cdd_pool_string_safe(tree, buf, &pooled);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(buf);
          return rc;
        }
        C_CDD_FREE(buf);
        rc = replace_token_with_text(
            tree, &tree->base_tokens->tokens[rparen_idx + 1],
            tree->base_tokens->tokens[rparen_idx + 1].kind, pooled,
            val_len + 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    } else if (tok->kind == CDD_TOKEN_OTHER && tok->start[0] == '?') {
      if (i + 1 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_COLON) {
        /* Elvis `x ?: y`: hoist typed temporary if `x` has side effects */
        size_t k;
        size_t lhs_start = i;
        int depth = 0;
        for (k = i; k-- > 0;) {
          int k_kind = (int)tree->base_tokens->tokens[k].kind;
          if (k_kind == CDD_TOKEN_RPAREN || k_kind == CDD_TOKEN_RBRACKET ||
              k_kind == CDD_TOKEN_RBRACE) {
            depth++;
          } else if (k_kind == CDD_TOKEN_LPAREN ||
                     k_kind == CDD_TOKEN_LBRACKET ||
                     k_kind == CDD_TOKEN_LBRACE) {
            depth--;
          }
          if (depth == 0) {
            if (k_kind == CDD_TOKEN_ASSIGN || k_kind == CDD_TOKEN_COMMA ||
                k_kind == CDD_TOKEN_SEMICOLON ||
                k_kind == CDD_TOKEN_KEYWORD_RETURN ||
                k_kind == CDD_TOKEN_COLON) {
              lhs_start = k + 1;
              break;
            } else if (k_kind == CDD_TOKEN_OTHER) {
              if (tree->base_tokens->tokens[k].start[0] == '?') {
                lhs_start = k + 1;
                break;
              }
            } else if (k_kind == CDD_TOKEN_IDENTIFIER) {
              if ((tree->base_tokens->tokens[k].length == 4 &&
                   memcmp(tree->base_tokens->tokens[k].start, "case", 4) ==
                       0) ||
                  (tree->base_tokens->tokens[k].length == 5 &&
                   memcmp(tree->base_tokens->tokens[k].start, "while", 5) ==
                       0) ||
                  (tree->base_tokens->tokens[k].length == 3 &&
                   memcmp(tree->base_tokens->tokens[k].start, "for", 3) == 0) ||
                  (tree->base_tokens->tokens[k].length == 2 &&
                   memcmp(tree->base_tokens->tokens[k].start, "do", 2) == 0) ||
                  (tree->base_tokens->tokens[k].length == 6 &&
                   memcmp(tree->base_tokens->tokens[k].start, "switch", 6) ==
                       0)) {
                lhs_start = k + 1;
                break;
              }
            }
          } else if (depth < 0) {
            lhs_start = k + 1;
            break;
          }
        }
        if (k == (size_t)-1) {
          lhs_start = 0;
        }

        if (lhs_start < i) {
          size_t lhs_cap = 16;
          size_t lk_i;
          char *lhs_str = NULL;
          size_t len;
          int has_se = 0;
          cdd_cst_node_t *owning_node = NULL;
          cdd_cst_node_t *blk_node = NULL;
          size_t tok_cidx = 0;
          size_t stmt_idx = 0;

          for (lk_i = lhs_start; lk_i < i; lk_i++) {
            lhs_cap += tree->base_tokens->tokens[lk_i].length + 2;
          }
          rc = gnu_malloc(lhs_cap, (void **)&lhs_str);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = gnu_tokens_to_str(&tree->base_tokens->tokens[lhs_start],
                                 i - lhs_start, lhs_str, lhs_cap);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(lhs_str);
            return rc;
          }
          len = strlen(lhs_str);

          rc = expr_cond_has_side_effects(tree->base_tokens->tokens, lhs_start,
                                          i, &has_se);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(lhs_str);
            return rc;
          }
          if (has_se) {
            rc = gnu_opt_find_node(tree->root, tok, &tok_cidx, &owning_node);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(lhs_str);
              return rc;
            }
            if (owning_node) {
              rc = gnu_expr_find_enclosing_block_stmt(owning_node, &blk_node,
                                                      &stmt_idx);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(lhs_str);
                return rc;
              }
            }
          }
          if (has_se && blk_node) {
            char cond_type[160];
            char tmp_name[64];
            char q_repl[96];
            char *decl_snip = NULL;
            char *lhs_repl = NULL;
            const char *pooled_tmp = NULL;
            const char *pooled_q = NULL;
            size_t wipe;
            int cidx = ctx_p->cond_idx++;
            int defer_eval = 0;
            cdd_cst_node_t *st_n = blk_node->children[stmt_idx].val.node;
            size_t ins_after = 0;
            int wrap_case = 0;
            cdd_token_t *st_semi = NULL;

            rc = expr_infer_elvis_type(ctx_p, owning_node,
                                       tree->base_tokens->tokens,
                                       tree->base_tokens->size, lhs_start, i,
                                       cond_type, sizeof(cond_type));
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(lhs_str);
              return rc;
            }
            CDD_SNPRINTF(tmp_name, sizeof(tmp_name), "__cdd_cond_%d", cidx);
            CDD_SNPRINTF(q_repl, sizeof(q_repl),
                         tok->trailing_trivia ? "? %s" : "? %s ", tmp_name);

            /* Inspect `st_n` tokens up to `lhs_start` to detect:
               1) unbraced `if (...)`, `else if (...)`, `else`, `while (...)`,
                  `for (...)`, `do`, `case:`, and `label:` bodies requiring
                  `{ decl; stmt; }` wrapping;
               2) short-circuit (`&&`, `||`, `?`, `:`) or loop-condition
                  (`while (...)`, `for (...; cond; step)`) deferred evaluation.
             */
            {
              size_t sk;
              int ternary_q = 0;
              for (sk = 0; sk < st_n->num_children; sk++) {
                if (st_n->children[sk].kind == CDD_CST_CHILD_TOKEN) {
                  const cdd_token_t *stk = st_n->children[sk].val.token;
                  int is_if_kw, is_wh_kw, is_for_kw, is_el_kw, is_do_kw;
                  if (stk == &tree->base_tokens->tokens[lhs_start])
                    break;
                  is_if_kw = (stk->kind == CDD_TOKEN_KEYWORD_IF);
                  is_wh_kw =
                      (stk->length == 5 && memcmp(stk->start, "while", 5) == 0);
                  is_for_kw =
                      (stk->length == 3 && memcmp(stk->start, "for", 3) == 0);
                  is_el_kw = (stk->kind == CDD_TOKEN_KEYWORD_ELSE);
                  is_do_kw =
                      (stk->length == 2 && memcmp(stk->start, "do", 2) == 0);

                  if ((is_if_kw || is_wh_kw || is_for_kw) &&
                      st_n->children[sk + 1].kind == CDD_CST_CHILD_TOKEN &&
                      st_n->children[sk + 1].val.token->kind ==
                          CDD_TOKEN_LPAREN) {
                    size_t hk;
                    int hpd = 0;
                    int lhs_in_hdr = 0;
                    int hdr_sc = 0;
                    int semi_in_for = 0;
                    size_t rp_sk = st_n->num_children;
                    for (hk = sk + 1; hk < st_n->num_children; hk++) {
                      if (st_n->children[hk].kind == CDD_CST_CHILD_TOKEN) {
                        const cdd_token_t *htk = st_n->children[hk].val.token;
                        if (htk == &tree->base_tokens->tokens[lhs_start])
                          lhs_in_hdr = 1;
                        if (!lhs_in_hdr) {
                          if (hpd == 1 && htk->kind == CDD_TOKEN_SEMICOLON)
                            semi_in_for++;
                          if (htk->kind == CDD_TOKEN_OTHER && htk->length > 0 &&
                              (htk->start[0] == '?' ||
                               ((htk->start[0] == '&' ||
                                 htk->start[0] == '|') &&
                                htk[1].start[0] == htk->start[0]))) {
                            hdr_sc = 1;
                          }
                        }
                        if (htk->kind == CDD_TOKEN_LPAREN)
                          hpd++;
                        else if (htk->kind == CDD_TOKEN_RPAREN) {
                          hpd--;
                          if (hpd == 0) {
                            rp_sk = hk;
                            break;
                          }
                        }
                      }
                    }
                    if (lhs_in_hdr) {
                      if (is_wh_kw || (is_for_kw && semi_in_for > 0) || hdr_sc)
                        defer_eval = 1;
                      break;
                    }
                    if (rp_sk < st_n->num_children) {
                      ins_after = rp_sk + 1;
                      wrap_case = 1;
                      defer_eval = 0;
                      sk = rp_sk;
                      continue;
                    }
                  }
                  if (is_el_kw || is_do_kw) {
                    ins_after = sk + 1;
                    wrap_case = 1;
                    defer_eval = 0;
                    continue;
                  }
                  if (stk->kind == CDD_TOKEN_OTHER && stk->length > 0 &&
                      stk->start[0] == '?') {
                    ternary_q++;
                    defer_eval = 1;
                  } else if (stk->kind == CDD_TOKEN_COLON) {
                    if (ternary_q > 0) {
                      ternary_q--;
                      defer_eval = 1;
                    } else {
                      ins_after = sk + 1;
                      wrap_case = 1;
                      defer_eval = 0;
                    }
                  } else if (stk->kind == CDD_TOKEN_OTHER && stk->length > 0 &&
                             (stk->start[0] == '&' || stk->start[0] == '|') &&
                             stk[1].start[0] == stk->start[0]) {
                    defer_eval = 1;
                  }
                }
              }
              if (wrap_case &&
                  st_n->children[st_n->num_children - 1].kind ==
                      CDD_CST_CHILD_TOKEN &&
                  st_n->children[st_n->num_children - 1].val.token->kind ==
                      CDD_TOKEN_SEMICOLON) {
                st_semi = st_n->children[st_n->num_children - 1].val.token;
              } else {
                wrap_case = 0;
              }
            }

            if (defer_eval) {
              size_t dcap = strlen(cond_type) + strlen(tmp_name) + 8;
              size_t lcap = strlen(tmp_name) + len + 24;
              rc = gnu_malloc(dcap, (void **)&decl_snip);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(lhs_str);
                return rc;
              }
              CDD_SNPRINTF(decl_snip, dcap, "%s %s; ", cond_type, tmp_name);
              rc = gnu_malloc(lcap, (void **)&lhs_repl);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(decl_snip);
                C_CDD_FREE(lhs_str);
                return rc;
              }
              CDD_SNPRINTF(lhs_repl, lcap, "((%s = (%s)) != 0)", tmp_name,
                           lhs_str);
            } else {
              size_t dcap = strlen(cond_type) + strlen(tmp_name) + len + 20;
              rc = gnu_malloc(dcap, (void **)&decl_snip);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(lhs_str);
                return rc;
              }
              CDD_SNPRINTF(decl_snip, dcap, "%s %s = (%s); ", cond_type,
                           tmp_name, lhs_str);
            }
            C_CDD_FREE(lhs_str);
            lhs_str = NULL;

            if (wrap_case) {
              char *wrap_snip = NULL;
              rc = gnu_malloc(strlen(decl_snip) + 8, (void **)&wrap_snip);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(lhs_repl);
                C_CDD_FREE(decl_snip);
                return rc;
              }
              CDD_SNPRINTF(wrap_snip, strlen(decl_snip) + 8, "{ %s", decl_snip);
              rc = gnu_splice_snippet_at(tree, &st_n, ins_after, 0, wrap_snip);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(wrap_snip);
                C_CDD_FREE(lhs_repl);
                C_CDD_FREE(decl_snip);
                return rc;
              }
              C_CDD_FREE(wrap_snip);
              rc = replace_token_with_text(tree, st_semi, CDD_TOKEN_SEMICOLON,
                                           "; }", 3);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(lhs_repl);
                C_CDD_FREE(decl_snip);
                return rc;
              }
            } else {
              rc = gnu_splice_snippet_at(tree, &blk_node, stmt_idx, 0,
                                         decl_snip);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(lhs_repl);
                C_CDD_FREE(decl_snip);
                return rc;
              }
            }
            C_CDD_FREE(decl_snip);

            rc = cdd_pool_string_safe(tree, lhs_repl ? lhs_repl : tmp_name,
                                      &pooled_tmp);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(lhs_repl);
              return rc;
            }
            C_CDD_FREE(lhs_repl);
            rc = cdd_pool_string_safe(tree, q_repl, &pooled_q);
            if (rc != CDD_C_SUCCESS)
              return rc;

            rc = replace_token_with_text(
                tree, &tree->base_tokens->tokens[lhs_start],
                CDD_TOKEN_IDENTIFIER, pooled_tmp, strlen(pooled_tmp));
            if (rc != CDD_C_SUCCESS)
              return rc;
            for (wipe = lhs_start + 1; wipe < i; wipe++) {
              rc = replace_token_with_text(tree,
                                           &tree->base_tokens->tokens[wipe],
                                           CDD_TOKEN_OTHER, "", 0);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            rc = replace_token_with_text(tree, tok, tok->kind, pooled_q,
                                         strlen(pooled_q));
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            char *buf;
            char *p;
            const char *pooled;
            rc = gnu_malloc(len + 4, (void **)&buf);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(lhs_str);
              return rc;
            }
            p = buf;
            *p++ = '?';
            *p++ = ' ';
            memcpy(p, lhs_str, len);
            p += len;
            *p++ = ' ';
            *p = '\0';
            C_CDD_FREE(lhs_str);
            rc = cdd_pool_string_safe(tree, buf, &pooled);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(buf);
              return rc;
            }
            C_CDD_FREE(buf);
            rc = replace_token_with_text(tree, tok, tok->kind, pooled,
                                         strlen(pooled));
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }

    } else if (tok->kind == CDD_TOKEN_KEYWORD_RETURN) {
      if (i + 4 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN &&
          tree->base_tokens->tokens[i + 2].length == 4 &&
          memcmp(tree->base_tokens->tokens[i + 2].start, "void", 4) == 0 &&
          tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_RPAREN) {
        /* Rewrite `return (void)expr;` to `{ (void)expr; return; }` (`6`) */
        size_t k;
        int pd = 0;
        for (k = i + 4; k < tree->base_tokens->size; k++) {
          enum cdd_token_kind_t kk = tree->base_tokens->tokens[k].kind;
          if (kk == CDD_TOKEN_LPAREN)
            pd++;
          else if (kk == CDD_TOKEN_RPAREN && pd > 0)
            pd--;
          else if (pd == 0 && kk == CDD_TOKEN_SEMICOLON) {
            rc = replace_token_with_text(tree, tok, CDD_TOKEN_KEYWORD_RETURN,
                                         "{", 1);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc =
                replace_token_with_text(tree, &tree->base_tokens->tokens[k],
                                        CDD_TOKEN_SEMICOLON, "; return; }", 11);
            if (rc != CDD_C_SUCCESS)
              return rc;
            break;
          }
        }
      } else if (i + 1 < tree->base_tokens->size &&
                 tree->base_tokens->tokens[i + 1].kind != CDD_TOKEN_SEMICOLON) {
        /* GNU `return void_expr;` inside a `void` function -> `{ expr; return;
         * }` */
        size_t rc_idx = 0;
        cdd_cst_node_t *r_owner = NULL;
        int is_vfn = 0;
        rc = gnu_opt_find_node(tree->root, tok, &rc_idx, &r_owner);
        if (rc != CDD_C_SUCCESS)
          return rc;
        while (r_owner && r_owner->kind != CDD_CST_FUNCTION_DEFINITION) {
          r_owner = r_owner->parent;
        }
        if (r_owner) {
          rc = expr_is_void_fn_def(r_owner, &is_vfn);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (is_vfn) {
          size_t k;
          int pd = 0;
          for (k = i + 1; k < tree->base_tokens->size; k++) {
            enum cdd_token_kind_t kk = tree->base_tokens->tokens[k].kind;
            if (kk == CDD_TOKEN_LPAREN)
              pd++;
            else if (kk == CDD_TOKEN_RPAREN && pd > 0)
              pd--;
            else if (pd == 0 && kk == CDD_TOKEN_SEMICOLON) {
              rc = replace_token_with_text(tree, tok, CDD_TOKEN_KEYWORD_RETURN,
                                           "{ ", 2);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = replace_token_with_text(tree, &tree->base_tokens->tokens[k],
                                           CDD_TOKEN_SEMICOLON, "; return; }",
                                           11);
              if (rc != CDD_C_SUCCESS)
                return rc;
              break;
            }
          }
        }
      }
    }
  }

  /* Lower `void *` / function-pointer arithmetic and `__int128` operators */
  rc = gnu_expr_lower_vptr_and_i128(tree, ctx_p);
  if (rc != CDD_C_SUCCESS)
    return rc;

  return c_lower_anon_aggregates_standalone(tree, ctx_p->config,
                                            &ctx_p->sem_env);
}

/*
 * @brief Standardizes GNU expression extensions without external context.
 */
cdd_c_error_t gnu_standardize_expr(cdd_cst_tree_t *tree) {
  return gnu_standardize_expr_ctx(tree, NULL);
}
