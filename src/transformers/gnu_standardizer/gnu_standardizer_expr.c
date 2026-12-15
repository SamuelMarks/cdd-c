/**
 * @file gnu_standardizer_expr.c
 * @brief Expression and compound literal standardization pass for GNU
 * standardizer.
 */

/* clang-format off */
#include "gnu_standardizer_internal.h"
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
static cdd_c_error_t gnu_scan_scope_types(const cdd_cst_scope_t *sc,
                                          int *io_has_vptr, int *io_has_i128) {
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
 * @brief Checks if a condition slice `tokens[start..end)` contains side effects
 * (calls, `++`/`--`, or assignments) requiring temporary hoisting in `x ?: y`.
 *
 * @param[in] tokens Base token array.
 * @param[in] start Inclusive start index.
 * @param[in] end Exclusive end index.
 * @param[out] out_has_side_effect Receives 1 if non-trivial/side-effecting.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t expr_cond_has_side_effects(const cdd_token_t *tokens,
                                                size_t start, size_t end,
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

/**
 * @brief Locates the enclosing statement node and its index inside the nearest
 * `CDD_CST_BLOCK`, setting `*out_block` to NULL if not inside a block.
 *
 * @param[in] node Starting CST node inside a statement.
 * @param[out] out_block Parent `CDD_CST_BLOCK` node or NULL.
 * @param[out] out_stmt_idx Child index of the statement inside `out_block`.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
static cdd_c_error_t expr_find_enclosing_block_stmt(cdd_cst_node_t *node,
                                                    cdd_cst_node_t **out_block,
                                                    size_t *out_stmt_idx) {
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

/**
 * @brief Checks whether `ty` is an exact single-indirection `void *` type
 * (e.g. `void *`, `const void *`), rejecting `void **` and `void`.
 *
 * @param[in] ty Canonical C type string.
 * @param[out] out_is_vptr Receives 1 if `ty` has pointer depth 1 to `void`, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t expr_is_exact_void_ptr_type(const char *ty,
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
static cdd_c_error_t expr_is_vptr_or_fnptr(const char *ty,
                                           const cdd_token_t *expr_toks,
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
static cdd_c_error_t expr_is_unary_after_cast(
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
 * @brief Maps well-known standard C / POSIX pointer-returning function names to
 * `"void *"` or `"char *"` when system headers are not parsed.
 *
 * @param[in] tok Function identifier token.
 * @param[out] out_ret_ty Receives `"void *"`, `"char *"`, or NULL if unknown.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t expr_known_ptr_return_fn(const cdd_token_t *tok,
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

/**
 * @brief Extracts a leading pointer cast `(T *)` from `toks[0..cnt)` into
 * `out_ty` if present.
 *
 * @param[in] toks Token slice.
 * @param[in] cnt Token count.
 * @param[out] out_ty Destination type buffer.
 * @param[in] cap Capacity of `out_ty`.
 * @param[out] out_found Set to 1 if a leading pointer cast was extracted.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t expr_extract_leading_ptr_cast(const cdd_token_t *toks,
                                                   size_t cnt, char *out_ty,
                                                   size_t cap, int *out_found) {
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
static cdd_c_error_t expr_fallback_ptr_operand_type(const cdd_token_t *toks,
                                                    size_t cnt, char *out_ty,
                                                    size_t cap, int *io_ok) {
  int c_found = 0;
  cdd_c_error_t rc =
      expr_extract_leading_ptr_cast(toks, cnt, out_ty, cap, &c_found);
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
    rc = expr_known_ptr_return_fn(&toks[0], &k_ret);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (k_ret != NULL) {
      CDD_SNPRINTF(out_ty, cap, "%s", k_ret);
      *io_ok = 1;
    }
  }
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
static cdd_c_error_t expr_infer_elvis_type(struct gnu_standardizer_ctx_t *ctx_p,
                                           cdd_cst_node_t *owning_node,
                                           const cdd_token_t *tokens,
                                           size_t total, size_t lhs_start,
                                           size_t q_idx, char *cond_type,
                                           size_t cond_cap) {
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
    rc = expr_extract_leading_ptr_cast(&tokens[lhs_start], q_idx - lhs_start,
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
    rc = expr_extract_leading_ptr_cast(&tokens[rhs_s], rhs_e - rhs_s, cond_type,
                                       cond_cap, &found_rcast);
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
      rc = expr_known_ptr_return_fn(&tokens[rhs_s], &kp);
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
    rc = expr_known_ptr_return_fn(&tokens[lhs_start], &kp);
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
static cdd_c_error_t expr_is_void_fn_def(const cdd_cst_node_t *fn_node,
                                         int *out_is_void_fn) {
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

/**
 * @brief Standardizes GNU expression extensions (`__extension__`,
 * `__builtin_shuffle`, `__alignof__`, anonymous structs/unions, cast-as-lvalue,
 * omitted ternary middle operands, and `return (void)expr;`) using semantic
 * context.
 *
 * @param[in,out] tree CST tree to transform.
 * @param[in,out] gctx Optional GNU standardizer context.
 * @return CDD_C_SUCCESS on success, or error code on failure.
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
              rc = expr_find_enclosing_block_stmt(owning_node, &blk_node,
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
          rc =
              expr_known_ptr_return_fn(&tree->base_tokens->tokens[i], &k_fn_ty);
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
              rc = expr_find_enclosing_block_stmt(owner, &blk_node, &stmt_idx);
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
                    rc = expr_find_enclosing_block_stmt(owner, &blk_node,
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

  return c_lower_anon_aggregates_standalone(tree, ctx_p->config,
                                            &ctx_p->sem_env);
}

/**
 * @brief Standardizes GNU expression extensions without external context.
 *
 * @param[in,out] tree CST tree to transform.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t gnu_standardize_expr(cdd_cst_tree_t *tree) {
  return gnu_standardize_expr_ctx(tree, NULL);
}
