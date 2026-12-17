/**
 * @file gnu_standardizer_stmt_expr_helpers.c
 * @brief Statement-expression classification, token collection, and CST
 * block-splicing helpers for GNU standardizer.
 */

/* clang-format off */
#include "gnu_standardizer_unroll_internal.h"
/* clang-format on */

/**
 * @brief Checks if a token matches a keyword string.
 *
 * @param[in] tok Token to inspect.
 * @param[in] kw Null-terminated keyword.
 * @param[out] out_eq Receives 1 if equal, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t unroll_tok_eq(const cdd_token_t *tok,
                                              const char *kw, int *out_eq) {
  size_t l = strlen(kw);
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_eq = 0;
  if (tok->length == l && memcmp(tok->start, kw, l) == 0)
    *out_eq = 1;
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks whether `tok` is a preprocessor directive token (`#...`).
 */
NO_DISCARD cdd_c_error_t gnu_unroll_is_preproc_tok(const cdd_token_t *tok,
                                                   int *out_is_pp) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (tok->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
      tok->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
    *out_is_pp = 1;
    return CDD_C_SUCCESS;
  }
  *out_is_pp = (tok->start[0] == '#') ? 1 : 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks whether `prev_tok` immediately preceding `(` makes `({` a
 * function or macro call argument rather than a GNU statement expression (`3`).
 */
NO_DISCARD cdd_c_error_t gnu_unroll_is_call_brace_arg(
    const cdd_token_t *prev_tok, int *out_is_call_arg) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (prev_tok->kind == CDD_TOKEN_IDENTIFIER) {
    if ((prev_tok->length == 2 && memcmp(prev_tok->start, "do", 2) == 0) ||
        (prev_tok->length == 6 && memcmp(prev_tok->start, "sizeof", 6) == 0)) {
      *out_is_call_arg = 0;
      return CDD_C_SUCCESS;
    }
    *out_is_call_arg = 1;
    return CDD_C_SUCCESS;
  }
  *out_is_call_arg = 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Appends `suffix` onto `tok` in `tree` while preserving `tok->kind`.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_append_tok(cdd_cst_tree_t *tree,
                                               cdd_token_t *tok,
                                               const char *suffix) {
  size_t slen = strlen(suffix);
  char *buf = NULL;
  const char *pooled = NULL;
  cdd_c_error_t rc;
  rc = gnu_malloc(tok->length + slen + 1, (void **)&buf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memcpy(buf, tok->start, tok->length);
  memcpy(buf + tok->length, suffix, slen);
  buf[tok->length + slen] = '\0';
  rc = cdd_pool_string_safe(tree, buf, &pooled);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(buf);
    return rc;
  }
  C_CDD_FREE(buf);
  return replace_token_with_text(tree, tok, tok->kind, pooled,
                                 tok->length + slen);
}

/**
 * @brief Recursively counts and copies non-empty CST leaf tokens inside `node`.
 *
 * @param[in] node CST node to traverse.
 * @param[out] out_arr Optional destination token array.
 * @param[in,out] io_cnt Incremented by number of non-empty leaf tokens.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t unroll_gather_leaves_rec(
    const cdd_cst_node_t *node, cdd_token_t *out_arr, size_t *io_cnt) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      const cdd_token_t *tk = node->children[i].val.token;
      if (tk->length > 0) {
        if (out_arr)
          out_arr[*io_cnt] = *tk;
        (*io_cnt)++;
      }
    } else {
      rc =
          unroll_gather_leaves_rec(node->children[i].val.node, out_arr, io_cnt);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Collects all non-empty leaf tokens inside `inner_block` (excluding its
 * outermost `{` and `}` tokens) into a newly allocated array.
 */
NO_DISCARD cdd_c_error_t
gnu_unroll_collect_inner_tokens(const cdd_cst_node_t *inner_block,
                                cdd_token_t **out_toks, size_t *out_cnt) {
  size_t total_cnt = 0;
  size_t fill_cnt = 0;
  cdd_token_t *arr = NULL;
  cdd_c_error_t rc;

  *out_toks = NULL;
  *out_cnt = 0;
  rc = unroll_gather_leaves_rec(inner_block, NULL, &total_cnt);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = gnu_malloc(total_cnt * sizeof(cdd_token_t), (void **)&arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = unroll_gather_leaves_rec(inner_block, arr, &fill_cnt);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(arr);
    return rc;
  }
  if (fill_cnt <= 2) {
    C_CDD_FREE(arr);
    return CDD_C_SUCCESS;
  }
  memmove(arr, arr + 1, (fill_cnt - 2) * sizeof(cdd_token_t));
  *out_toks = arr;
  *out_cnt = fill_cnt - 2;
  return CDD_C_SUCCESS;
}

/*
 * @brief Parses a single-declarator scalar local variable declaration
 * `Type [*quals] name [= init]` from `toks[0..cnt)` if valid.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_parse_scalar_decl(
    struct gnu_standardizer_ctx_t *gctx, cdd_cst_node_t *scope_node,
    const cdd_token_t *toks, size_t cnt, int *out_is_decl, int *out_is_scalar,
    struct unroll_local_var_t *out_var, int *out_has_init, size_t *out_init_s) {
  int starts_with_type = 0;
  size_t eq_idx = cnt;
  size_t k;
  int pd = 0;
  size_t decl_name_idx;
  cdd_c_error_t rc;

  *out_is_decl = 0;
  *out_is_scalar = 0;
  *out_has_init = 0;
  *out_init_s = 0;
  if (cnt < 2)
    return CDD_C_SUCCESS;

  rc = gnu_is_type_kw_tok(&toks[0], &starts_with_type);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (k = 0; k < cnt; k++) {
    if (toks[k].kind == CDD_TOKEN_LPAREN || toks[k].kind == CDD_TOKEN_LBRACKET)
      pd++;
    else if (toks[k].kind == CDD_TOKEN_RPAREN ||
             toks[k].kind == CDD_TOKEN_RBRACKET) {
      if (pd > 0)
        pd--;
    } else if (pd == 0 && toks[k].kind == CDD_TOKEN_ASSIGN && eq_idx == cnt) {
      eq_idx = k;
    }
  }

  if (!starts_with_type && toks[0].kind == CDD_TOKEN_IDENTIFIER) {
    if (toks[1].kind == CDD_TOKEN_IDENTIFIER) {
      starts_with_type = 1;
    } else if (toks[1].kind == CDD_TOKEN_STAR) {
      if (eq_idx < cnt) {
        starts_with_type = 1;
      } else if (gctx->sem_env && toks[0].length < 120) {
        char tnm[128];
        cdd_cst_scope_t *sc = gctx->sem_env->global_scope;
        cdd_cst_symbol_t *tsym = NULL;
        memcpy(tnm, toks[0].start, toks[0].length);
        tnm[toks[0].length] = '\0';
        rc = gnu_opt_scope_for_node(gctx->sem_env, scope_node, &sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = gnu_opt_scope_lookup(sc, tnm, CDD_CST_SYMBOL_TYPEDEF, &tsym);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (tsym)
          starts_with_type = 1;
      }
    }
  }

  if (!starts_with_type)
    return CDD_C_SUCCESS;
  *out_is_decl = 1;

  /* Reject `static`, `extern`, `typedef`, arrays `[...]`, braces `{...}`,
     multi-declarator `,`, or function-pointer declarators `(*fp)` from scalar
     inline lowering. */
  for (k = 0; k < eq_idx; k++) {
    if ((toks[k].length == 6 && memcmp(toks[k].start, "static", 6) == 0) ||
        (toks[k].length == 6 && memcmp(toks[k].start, "extern", 6) == 0) ||
        (toks[k].length == 7 && memcmp(toks[k].start, "typedef", 7) == 0) ||
        toks[k].kind == CDD_TOKEN_LBRACKET ||
        toks[k].kind == CDD_TOKEN_LPAREN || toks[k].kind == CDD_TOKEN_COMMA) {
      return CDD_C_SUCCESS;
    }
  }
  for (k = eq_idx + 1; k < cnt; k++) {
    if (toks[k].kind == CDD_TOKEN_LBRACE)
      return CDD_C_SUCCESS;
    if (toks[k].kind == CDD_TOKEN_COMMA) {
      /* Check if comma is at top level (multi-declarator `int a = 1, b = 2;`)
       */
      size_t ck;
      int cpd = 0;
      for (ck = eq_idx + 1; ck < k; ck++) {
        if (toks[ck].kind == CDD_TOKEN_LPAREN ||
            toks[ck].kind == CDD_TOKEN_LBRACKET)
          cpd++;
        else if ((toks[ck].kind == CDD_TOKEN_RPAREN ||
                  toks[ck].kind == CDD_TOKEN_RBRACKET) &&
                 cpd > 0)
          cpd--;
      }
      if (cpd == 0)
        return CDD_C_SUCCESS;
    }
  }

  if (eq_idx < 2 || toks[eq_idx - 1].kind != CDD_TOKEN_IDENTIFIER ||
      toks[eq_idx - 1].length >= sizeof(out_var->name)) {
    return CDD_C_SUCCESS;
  }
  decl_name_idx = eq_idx - 1;

  /* Assemble `<type>` from `toks[0 .. decl_name_idx)` (stripping
   * `register`/`auto`) */
  {
    size_t ts = 0;
    while (
        ts < decl_name_idx &&
        ((toks[ts].length == 8 && memcmp(toks[ts].start, "register", 8) == 0) ||
         (toks[ts].length == 4 && memcmp(toks[ts].start, "auto", 4) == 0))) {
      ts++;
    }
    if (ts >= decl_name_idx)
      return CDD_C_SUCCESS;
    rc = gnu_tokens_to_str(&toks[ts], decl_name_idx - ts, out_var->type,
                           sizeof(out_var->type));
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  memcpy(out_var->name, toks[decl_name_idx].start, toks[decl_name_idx].length);
  out_var->name[toks[decl_name_idx].length] = '\0';
  out_var->fresh[0] = '\0';
  if (eq_idx < cnt && eq_idx + 1 < cnt) {
    *out_has_init = 1;
    *out_init_s = eq_idx + 1;
  }
  *out_is_scalar = 1;
  return CDD_C_SUCCESS;
}

/*
 * @brief Formats `toks[0..cnt)` into `out_buf`, alpha-renaming any identifier
 * matching `vars[0..num_vars)` (when not a `.` or `->` member access).
 */
NO_DISCARD cdd_c_error_t gnu_unroll_format_renamed_tokens(
    const cdd_token_t *toks, size_t cnt, const struct unroll_local_var_t *vars,
    size_t num_vars, char *out_buf, size_t cap) {
  cdd_token_t *tmp = NULL;
  size_t k;
  cdd_c_error_t rc;
  rc = gnu_malloc(cnt * sizeof(cdd_token_t), (void **)&tmp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memcpy(tmp, toks, cnt * sizeof(cdd_token_t));
  for (k = 0; k < cnt; k++) {
    size_t vi;
    if (tmp[k].kind != CDD_TOKEN_IDENTIFIER)
      continue;
    if (k > 0 && (tmp[k - 1].kind == CDD_TOKEN_DOT ||
                  tmp[k - 1].kind == CDD_TOKEN_ARROW)) {
      continue;
    }
    for (vi = 0; vi < num_vars; vi++) {
      size_t nl = strlen(vars[vi].name);
      if (tmp[k].length == nl && memcmp(tmp[k].start, vars[vi].name, nl) == 0) {
        tmp[k].start = (const uint8_t *)vars[vi].fresh;
        tmp[k].length = strlen(vars[vi].fresh);
        break;
      }
    }
  }
  rc = gnu_tokens_to_str(tmp, cnt, out_buf, cap);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(tmp);
    return rc;
  }
  C_CDD_FREE(tmp);
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `tokens[start..end)` inside a statement expression starts
 * with a control statement or declaration rather than a value expression, and
 * infers the exact result type (`4f`).
 */
NO_DISCARD cdd_c_error_t gnu_unroll_classify_final_stmt(
    struct gnu_standardizer_ctx_t *gctx, cdd_cst_node_t *scope_node,
    const cdd_token_t *tokens, size_t start, size_t end,
    const struct unroll_local_var_t *vars, size_t num_vars,
    const cdd_token_t *base_toks, size_t lp_idx, int *out_is_void,
    char *out_type, size_t type_cap) {
  static const char *const k_non_expr[] = {
      "if",     "for",      "while",    "do",      "switch", "return",
      "goto",   "break",    "continue", "typedef", "static", "extern",
      "struct", "union",    "enum",     "void",    "char",   "short",
      "int",    "long",     "float",    "double",  "signed", "unsigned",
      "const",  "volatile", "asm",      "__asm",   "__asm__"};
  size_t w;
  int is_tn = 0;
  int ev_ok = 0;
  size_t fs;
  size_t fe;
  cdd_c_error_t rc;

  *out_is_void = 1;
  out_type[0] = '\0';
  if (start >= end)
    return CDD_C_SUCCESS;

  if ((tokens[start].length >= 17 &&
       memcmp(tokens[start].start, "_ReadWriteBarrier", 17) == 0) ||
      (tokens[start].length >= 9 &&
       memcmp(tokens[start].start, "_mm_pause", 9) == 0) ||
      (tokens[start].length >= 7 &&
       memcmp(tokens[start].start, "((void)", 7) == 0)) {
    return CDD_C_SUCCESS;
  }

  if (tokens[start].kind == CDD_TOKEN_KEYWORD_RETURN ||
      tokens[start].kind == CDD_TOKEN_KEYWORD_GOTO ||
      tokens[start].kind == CDD_TOKEN_KEYWORD_INT ||
      tokens[start].kind == CDD_TOKEN_KEYWORD_STRUCT ||
      tokens[start].kind == CDD_TOKEN_KEYWORD___INT128) {
    return CDD_C_SUCCESS;
  }
  for (w = 0; w < sizeof(k_non_expr) / sizeof(k_non_expr[0]); w++) {
    int m = 0;
    rc = unroll_tok_eq(&tokens[start], k_non_expr[w], &m);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (m) {
      return CDD_C_SUCCESS;
    }
  }
  {
    int tkw0 = 0;
    rc = gnu_is_type_kw_tok(&tokens[start], &tkw0);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (tkw0)
      return CDD_C_SUCCESS;
  }
  /* Label `lbl:` with nothing after `:` */
  if (end == start + 2 && tokens[start].kind == CDD_TOKEN_IDENTIFIER &&
      tokens[start + 1].kind == CDD_TOKEN_COLON) {
    return CDD_C_SUCCESS;
  }
  /* Typedef-named variable declaration `my_t x = ...` */
  if (end > start + 1 && tokens[start].kind == CDD_TOKEN_IDENTIFIER &&
      (tokens[start + 1].kind == CDD_TOKEN_IDENTIFIER ||
       (tokens[start + 1].kind == CDD_TOKEN_STAR && gctx->sem_env)) &&
      tokens[start].length < 120) {
    if (tokens[start + 1].kind == CDD_TOKEN_IDENTIFIER) {
      return CDD_C_SUCCESS;
    }
    {
      char tname[128];
      cdd_cst_scope_t *sc = gctx->sem_env->global_scope;
      cdd_cst_symbol_t *tsym = NULL;
      memcpy(tname, tokens[start].start, tokens[start].length);
      tname[tokens[start].length] = '\0';
      rc = gnu_opt_scope_for_node(gctx->sem_env, scope_node, &sc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = gnu_opt_scope_lookup(sc, tname, CDD_CST_SYMBOL_TYPEDEF, &tsym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (tsym && tsym->kind == CDD_CST_SYMBOL_TYPEDEF) {
        return CDD_C_SUCCESS;
      }
    }
  }

  /* Strip outer grouping parentheses around final value expression */
  fs = start;
  fe = end;
  while (fe > fs + 1 && tokens[fs].kind == CDD_TOKEN_LPAREN &&
         tokens[fe - 1].kind == CDD_TOKEN_RPAREN) {
    size_t pk;
    int pd = 0;
    int wraps = 1;
    for (pk = fs; pk < fe; pk++) {
      if (tokens[pk].kind == CDD_TOKEN_LPAREN)
        pd++;
      else if (tokens[pk].kind == CDD_TOKEN_RPAREN) {
        pd--;
        if (pd == 0 && pk + 1 < fe) {
          wraps = 0;
          break;
        }
      }
    }
    if (!wraps)
      break;
    fs++;
    fe--;
  }

  /* 1. Single local variable reference declared inside `({ ... })` (including
        `__typeof` / `size_t` / `intptr_t` / pointer locals) */
  if (fe == fs + 1 && tokens[fs].kind == CDD_TOKEN_IDENTIFIER) {
    size_t vi;
    for (vi = 0; vi < num_vars; vi++) {
      if (strlen(vars[vi].name) == tokens[fs].length &&
          memcmp(vars[vi].name, tokens[fs].start, tokens[fs].length) == 0) {
        CDD_SNPRINTF(out_type, type_cap, "%s", vars[vi].type);
        *out_is_void = 0;
        return CDD_C_SUCCESS;
      }
    }
  }

  /* 2. Top-level relational / equality / logical boolean expression -> `int` */
  {
    size_t pk;
    int pd = 0;
    int has_bool_op = 0;
    int has_qmark = 0;
    for (pk = fs; pk < fe; pk++) {
      enum cdd_token_kind_t kk = tokens[pk].kind;
      if (kk == CDD_TOKEN_LPAREN || kk == CDD_TOKEN_LBRACKET)
        pd++;
      else if ((kk == CDD_TOKEN_RPAREN || kk == CDD_TOKEN_RBRACKET) && pd > 0)
        pd--;
      else if (pd == 0) {
        if (tokens[pk].length == 1 && tokens[pk].start[0] == '?') {
          has_qmark = 1;
          break;
        }
        if (kk == CDD_TOKEN_EQ || kk == CDD_TOKEN_NEQ || kk == CDD_TOKEN_LT ||
            kk == CDD_TOKEN_GT ||
            (pk + 1 < fe && tokens[pk].length == 1 &&
             tokens[pk + 1].length == 1 &&
             tokens[pk + 1].offset == tokens[pk].offset + 1 &&
             ((tokens[pk].start[0] == '&' && tokens[pk + 1].start[0] == '&') ||
              (tokens[pk].start[0] == '|' &&
               tokens[pk + 1].start[0] == '|')))) {
          has_bool_op = 1;
        }
      }
    }
    if (has_bool_op && !has_qmark) {
      CDD_SNPRINTF(out_type, type_cap, "int");
      *out_is_void = 0;
      return CDD_C_SUCCESS;
    }
  }

  /* 3. Leading C cast `(Type)expr` */
  if (fe > fs + 3 && tokens[fs].kind == CDD_TOKEN_LPAREN) {
    size_t pk;
    int pd = 0;
    size_t rp_c = 0;
    for (pk = fs; pk < fe; pk++) {
      if (tokens[pk].kind == CDD_TOKEN_LPAREN)
        pd++;
      else if (tokens[pk].kind == CDD_TOKEN_RPAREN) {
        pd--;
        if (pd == 0) {
          rp_c = pk;
          break;
        }
      }
    }
    if (rp_c > fs + 1) {
      int has_tkw = 0;
      size_t tk_i;
      for (tk_i = fs + 1; tk_i < rp_c; tk_i++) {
        int kw = 0;
        if (tokens[tk_i].kind == CDD_TOKEN_STAR)
          has_tkw = 1;
        rc = gnu_is_type_kw_tok(&tokens[tk_i], &kw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (kw)
          has_tkw = 1;
      }
      if (has_tkw) {
        char cty[160];
        rc = gnu_tokens_to_str(&tokens[fs + 1], rp_c - (fs + 1), cty,
                               sizeof(cty));
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (strcmp(cty, "void") == 0) {
          *out_is_void = 1;
          return CDD_C_SUCCESS;
        }
        CDD_SNPRINTF(out_type, type_cap, "%s", cty);
        *out_is_void = 0;
        return CDD_C_SUCCESS;
      }
    }
  }

  /* 4. Scoped semantic type evaluator */
  CDD_SNPRINTF(out_type, type_cap, "int");
  rc = gnu_opt_eval_type_scoped(gctx, scope_node, &tokens[fs], fe - fs,
                                CDD_CST_TYPE_MODE_RVALUE, out_type, type_cap,
                                &is_tn, &ev_ok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (strcmp(out_type, "void") == 0) {
    *out_is_void = 1;
    return CDD_C_SUCCESS;
  }

  /* 5. Fallback promotion from inner local variables or enclosing declaration
   */
  if (!ev_ok || strcmp(out_type, "int") == 0) {
    size_t pk;
    int pd = 0;
    int found_var = 0;
    for (pk = fs; pk < fe; pk++) {
      if (tokens[pk].kind == CDD_TOKEN_LPAREN ||
          tokens[pk].kind == CDD_TOKEN_LBRACKET)
        pd++;
      else if ((tokens[pk].kind == CDD_TOKEN_RPAREN ||
                tokens[pk].kind == CDD_TOKEN_RBRACKET) &&
               pd > 0)
        pd--;
      else if (pd == 0 && tokens[pk].kind == CDD_TOKEN_IDENTIFIER) {
        size_t vi;
        if (pk + 1 < fe && tokens[pk + 1].kind == CDD_TOKEN_LPAREN)
          continue;
        if (pk > fs && (tokens[pk - 1].kind == CDD_TOKEN_DOT ||
                        tokens[pk - 1].kind == CDD_TOKEN_ARROW))
          continue;
        for (vi = 0; vi < num_vars; vi++) {
          if (strlen(vars[vi].name) == tokens[pk].length &&
              memcmp(vars[vi].name, tokens[pk].start, tokens[pk].length) == 0 &&
              strcmp(vars[vi].type, "int") != 0 &&
              strcmp(vars[vi].type, "short") != 0 &&
              strcmp(vars[vi].type, "char") != 0 &&
              strcmp(vars[vi].type, "signed char") != 0 &&
              strcmp(vars[vi].type, "unsigned char") != 0) {
            CDD_SNPRINTF(out_type, type_cap, "%s", vars[vi].type);
            found_var = 1;
            break;
          }
        }
        if (found_var)
          break;
      }
    }
    if (!found_var && lp_idx >= 3) {
      size_t eq_k = lp_idx;
      while (eq_k > 0 && base_toks[eq_k - 1].length == 0)
        eq_k--;
      if (eq_k >= 2 && base_toks[eq_k - 1].kind == CDD_TOKEN_ASSIGN) {
        size_t vk = eq_k - 1;
        if (base_toks[vk - 1].kind == CDD_TOKEN_IDENTIFIER) {
          size_t ds = vk - 1;
          size_t ts = ds;
          while (ts > 0) {
            const cdd_token_t *dt = &base_toks[ts - 1];
            int is_pp = 0;
            if (dt->length == 0) {
              ts--;
              continue;
            }
            if (dt->kind == CDD_TOKEN_SEMICOLON ||
                dt->kind == CDD_TOKEN_LBRACE || dt->kind == CDD_TOKEN_RBRACE) {
              break;
            }
            rc = gnu_unroll_is_preproc_tok(dt, &is_pp);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_pp) {
              break;
            }
            ts--;
          }
          if (ts < ds) {
            size_t fk = ts;
            char dty[160];
            while (fk < ds &&
                   (base_toks[fk].length == 0 ||
                    (base_toks[fk].length == 6 &&
                     memcmp(base_toks[fk].start, "static", 6) == 0) ||
                    (base_toks[fk].length == 8 &&
                     memcmp(base_toks[fk].start, "register", 8) == 0))) {
              fk++;
            }
            if (fk < ds) {
              int valid_decl_lhs = 1;
              size_t tk_i;
              for (tk_i = fk; tk_i < ds; tk_i++) {
                enum cdd_token_kind_t qk = base_toks[tk_i].kind;
                if (base_toks[tk_i].length == 0)
                  continue;
                if (qk != CDD_TOKEN_STAR && qk != CDD_TOKEN_IDENTIFIER &&
                    qk != CDD_TOKEN_KEYWORD_INT &&
                    qk != CDD_TOKEN_KEYWORD_STRUCT &&
                    qk != CDD_TOKEN_KEYWORD___INT128 &&
                    qk != CDD_TOKEN_KEYWORD_TYPEOF) {
                  valid_decl_lhs = 0;
                  break;
                }
              }
              if (valid_decl_lhs) {
                rc = gnu_tokens_to_str(&base_toks[fk], ds - fk, dty,
                                       sizeof(dty));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (dty[0] != '\0') {
                  CDD_SNPRINTF(out_type, type_cap, "%s", dty);
                }
              }
            }
          }
        }
      }
    }
  }

  {
    size_t otl = strlen(out_type);
    if (strchr(out_type, '*') == NULL && strncmp(out_type, "const ", 6) == 0) {
      memmove(out_type, out_type + 6, otl - 5);
    } else if (otl >= 7 && strcmp(out_type + otl - 7, "* const") == 0) {
      out_type[otl - 6] = '\0';
    } else if (otl >= 6 && strcmp(out_type + otl - 6, "*const") == 0) {
      out_type[otl - 5] = '\0';
    }
  }

  *out_is_void = 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Finds the last non-empty lexical token inside a CST child entry.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_last_nonempty_tok(
    const cdd_cst_child_t *ch, const cdd_token_t **out_tok) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_tok = NULL;
  if (ch->kind == CDD_CST_CHILD_TOKEN) {
    if (ch->val.token->length > 0)
      *out_tok = ch->val.token;
    return CDD_C_SUCCESS;
  }
  for (i = ch->val.node->num_children; i > 0; i--) {
    rc = gnu_unroll_last_nonempty_tok(&ch->val.node->children[i - 1], out_tok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*out_tok)
      return CDD_C_SUCCESS;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Finds the first lexical token (including empty tokens carrying trivia)
 * inside a CST child entry.
 *
 * @param[in] ch CST child entry.
 * @param[out] out_tok Receives pointer to first token, or NULL if none.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t unroll_first_tok(const cdd_cst_child_t *ch,
                                                 cdd_token_t **out_tok) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_tok = NULL;
  if (ch->kind == CDD_CST_CHILD_TOKEN) {
    *out_tok = ch->val.token;
    return CDD_C_SUCCESS;
  }
  for (i = 0; i < ch->val.node->num_children; i++) {
    rc = unroll_first_tok(&ch->val.node->children[i], out_tok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*out_tok)
      return CDD_C_SUCCESS;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Wraps a detached `inner_block` between an optional header snippet and
 * trailing whitespace/newline token, splicing the resulting children into
 * `*enc_container` at `enc_stmt_idx`.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_splice_wrapped_block(
    cdd_cst_tree_t *tree, enum cdd_cst_node_kind_t wrap_kind,
    const char *hdr_snip, cdd_cst_node_t *inner_block, int is_newline,
    cdd_cst_node_t **enc_container, size_t enc_stmt_idx) {
  cdd_cst_node_t *wrap = NULL;
  cdd_cst_builder_t bld;
  cdd_c_error_t rc;

  rc = gnu_alloc_node(wrap_kind, &wrap);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_free_node(inner_block));
  }
  rc = cdd_cst_builder_init(&bld, tree, wrap);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_free_node_only(wrap),
                                             cdd_cst_free_node(inner_block)));
  }
  if (hdr_snip) {
    rc = cdd_cst_bld_snippet(&bld, hdr_snip);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                             cdd_c_keep_err(cdd_cst_free_node(wrap),
                                            cdd_cst_free_node(inner_block))));
    }
  }
  rc = cdd_cst_append_child_node(wrap, inner_block);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(
        rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                           cdd_c_keep_err(cdd_cst_free_node(wrap),
                                          cdd_cst_free_node(inner_block))));
  }
  rc = is_newline ? cdd_cst_bld_newline(&bld) : cdd_cst_bld_space(&bld);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                                             cdd_cst_free_node(wrap)));
  }

  /* Transfer leading trivia (such as `\n` after `#endif`, `4b`) from the
     target sibling onto the first spliced token so `#endifint` never forms. */
  {
    cdd_token_t *w_first = NULL;
    cdd_token_t *t_first = NULL;
    rc = unroll_first_tok(&wrap->children[0], &w_first);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                                               cdd_cst_free_node(wrap)));
    }
    rc = unroll_first_tok(&(*enc_container)->children[enc_stmt_idx], &t_first);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                                               cdd_cst_free_node(wrap)));
    }
    if (t_first->leading_trivia) {
      cdd_trivia_t *tr_tail = t_first->leading_trivia;
      while (tr_tail->next)
        tr_tail = tr_tail->next;
      tr_tail->next = w_first->leading_trivia;
      w_first->leading_trivia = t_first->leading_trivia;
      t_first->leading_trivia = NULL;
    }
  }

  rc = cdd_cst_splice_children(tree, enc_container, enc_stmt_idx, 0,
                               wrap->children, wrap->num_children);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                                             cdd_cst_free_node(wrap)));
  }
  return cdd_c_keep_err(cdd_cst_builder_free(&bld),
                        cdd_cst_free_node_only(wrap));
}

/*
 * @brief Scans forward from `*io_sk` to the terminating `;` of an unbraced
 * sub-statement while tracking balanced parentheses, brackets, and braces.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_scan_substmt_end(cdd_token_t *tokens,
                                                     size_t total,
                                                     size_t *io_sk,
                                                     cdd_token_t **out_semi) {
  size_t sk = *io_sk;
  int spd = 0;
  int sbd = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_semi = NULL;
  while (sk < total) {
    enum cdd_token_kind_t etk = tokens[sk].kind;
    if (spd == 0 && sbd == 0) {
      int is_pp = 0;
      cdd_c_error_t rc = gnu_unroll_is_preproc_tok(&tokens[sk], &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pp)
        break;
    }
    if (etk == CDD_TOKEN_LPAREN || etk == CDD_TOKEN_LBRACKET)
      spd++;
    else if (etk == CDD_TOKEN_RPAREN || etk == CDD_TOKEN_RBRACKET) {
      if (spd == 0)
        break;
      spd--;
    } else if (etk == CDD_TOKEN_LBRACE)
      sbd++;
    else if (etk == CDD_TOKEN_RBRACE) {
      if (sbd == 0)
        break;
      sbd--;
    } else if (spd == 0 && sbd == 0 && etk == CDD_TOKEN_SEMICOLON) {
      *out_semi = &tokens[sk];
      sk++;
      break;
    }
    sk++;
  }
  *io_sk = sk;
  return CDD_C_SUCCESS;
}

/*
 * @brief Appends a null statement `;` after any bare label `label:` immediately
 * preceding a preprocessor directive (`alloc:\n#endif\n\tINTOFF;`) so the label
 * remains valid inside its conditional branch while lowered blocks stay
 * strictly after `#endif`.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_guard_label_before_preproc(
    cdd_cst_tree_t *tree, cdd_token_t *tokens, size_t lp_idx) {
  size_t k;
  cdd_c_error_t rc;
  for (k = lp_idx - 1;; k--) {
    int is_pp = 0;
    if (tokens[k].length == 0)
      continue;
    if (tokens[k].kind == CDD_TOKEN_SEMICOLON ||
        tokens[k].kind == CDD_TOKEN_LBRACE ||
        tokens[k].kind == CDD_TOKEN_RBRACE) {
      break;
    }
    rc = gnu_unroll_is_preproc_tok(&tokens[k], &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp) {
      size_t c = k - 1;
      while (tokens[c].length == 0)
        c--;
      if (tokens[c].kind == CDD_TOKEN_COLON) {
        rc = replace_token_with_text(tree, &tokens[c], CDD_TOKEN_COLON, ": ;",
                                     3);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Locates the opening `{` token index of the enclosing
 * compound-statement block (or outermost function block when `force_fn_top` is
 * non-zero) for hoisting uninitialized `T __cdd_stmt_expr_N;` declarations.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_find_hoist_lbrace(const cdd_token_t *tokens,
                                                      size_t lp_idx,
                                                      int force_fn_top,
                                                      size_t *out_lb_idx) {
  size_t bk = lp_idx;
  int bd = 0;
  size_t first_lb = (size_t)-1;
  size_t fn_lb = (size_t)-1;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (bk > 0) {
    bk--;
    if (tokens[bk].length == 0)
      continue;
    if (tokens[bk].kind == CDD_TOKEN_RBRACE) {
      bd++;
    } else if (tokens[bk].kind == CDD_TOKEN_LBRACE) {
      if (bd > 0) {
        bd--;
      } else {
        int is_init_or_sw = 0;
        int is_ctrl_rp = 0;
        enum cdd_token_kind_t prev_k =
            (bk > 0) ? tokens[bk - 1].kind : CDD_TOKEN_WHITESPACE;
        if (prev_k == CDD_TOKEN_ASSIGN || prev_k == CDD_TOKEN_COMMA) {
          is_init_or_sw = 1;
        } else if (prev_k == CDD_TOKEN_RPAREN) {
          size_t pk = bk - 1;
          int pd = 1;
          const cdd_token_t *kw;
          while (pd > 0) {
            pk--;
            if (tokens[pk].kind == CDD_TOKEN_RPAREN)
              pd++;
            else if (tokens[pk].kind == CDD_TOKEN_LPAREN)
              pd--;
          }
          kw = &tokens[pk - 1];
          if (kw->length == 6 && memcmp(kw->start, "switch", 6) == 0) {
            is_init_or_sw = 1;
          } else if (kw->kind == CDD_TOKEN_KEYWORD_IF ||
                     (kw->length == 5 && memcmp(kw->start, "while", 5) == 0) ||
                     (kw->length == 3 && memcmp(kw->start, "for", 3) == 0)) {
            is_ctrl_rp = 1;
          } else if (kw->kind != CDD_TOKEN_IDENTIFIER &&
                     kw->kind != CDD_TOKEN_RPAREN) {
            /* C99 compound literal `(struct S){ ... }` initializer brace */
            is_init_or_sw = 1;
          }
        }
        if (!is_init_or_sw) {
          if (first_lb == (size_t)-1)
            first_lb = bk;
          if (prev_k == CDD_TOKEN_RPAREN && !is_ctrl_rp) {
            fn_lb = bk;
            break;
          }
        }
      }
    }
  }
  *out_lb_idx = (!force_fn_top && first_lb != (size_t)-1)
                    ? first_lb
                    : (fn_lb != (size_t)-1 ? fn_lb : first_lb);
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks whether `({ ... })` at `lp_idx .. rparen_idx` is the sole
 * expression of a void-context expression statement (`({ ... });`).
 */
NO_DISCARD cdd_c_error_t gnu_unroll_is_void_stmt_context(
    const cdd_token_t *tokens, size_t lp_idx, size_t rparen_idx,
    size_t *out_outer_lp, size_t *out_outer_rp, size_t *out_semi_idx,
    int *out_is_void_ctx) {
  size_t olp = lp_idx;
  size_t orp = rparen_idx;
  size_t sk;
  size_t prev_k;
  int is_pp = 0;
  cdd_c_error_t rc;

  *out_is_void_ctx = 0;
  *out_outer_lp = lp_idx;
  *out_outer_rp = rparen_idx;
  *out_semi_idx = 0;

  for (;;) {
    size_t pl = olp;
    size_t nr = orp + 1;
    size_t bpl;
    while (tokens[pl - 1].length == 0)
      pl--;
    if (tokens[pl - 1].kind != CDD_TOKEN_LPAREN ||
        tokens[nr].kind != CDD_TOKEN_RPAREN) {
      break;
    }
    bpl = pl - 1;
    while (tokens[bpl - 1].length == 0)
      bpl--;
    {
      const cdd_token_t *bt = &tokens[bpl - 1];
      if (bt->kind == CDD_TOKEN_IDENTIFIER ||
          bt->kind == CDD_TOKEN_KEYWORD_IF) {
        break;
      }
    }
    olp = pl - 1;
    orp = nr;
  }

  sk = orp + 1;
  if (tokens[sk].kind != CDD_TOKEN_SEMICOLON)
    return CDD_C_SUCCESS;

  prev_k = olp;
  while (tokens[prev_k - 1].length == 0)
    prev_k--;

  {
    const cdd_token_t *pt = &tokens[prev_k - 1];
    rc = gnu_unroll_is_preproc_tok(pt, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp || pt->kind == CDD_TOKEN_SEMICOLON ||
        pt->kind == CDD_TOKEN_LBRACE || pt->kind == CDD_TOKEN_RBRACE ||
        pt->kind == CDD_TOKEN_COLON || pt->kind == CDD_TOKEN_KEYWORD_ELSE ||
        (pt->length == 2 && memcmp(pt->start, "do", 2) == 0)) {
      *out_outer_lp = olp;
      *out_outer_rp = orp;
      *out_semi_idx = sk;
      *out_is_void_ctx = 1;
      return CDD_C_SUCCESS;
    }
    if (pt->kind == CDD_TOKEN_RPAREN) {
      size_t bk = prev_k - 1;
      int pd = 1;
      const cdd_token_t *kw;
      while (pd > 0) {
        bk--;
        if (tokens[bk].length == 0)
          continue;
        if (tokens[bk].kind == CDD_TOKEN_RPAREN)
          pd++;
        else if (tokens[bk].kind == CDD_TOKEN_LPAREN)
          pd--;
      }
      kw = &tokens[bk - 1];
      if (kw->kind == CDD_TOKEN_KEYWORD_IF ||
          (kw->length == 5 && memcmp(kw->start, "while", 5) == 0) ||
          (kw->length == 3 && memcmp(kw->start, "for", 3) == 0)) {
        *out_outer_lp = olp;
        *out_outer_rp = orp;
        *out_semi_idx = sk;
        *out_is_void_ctx = 1;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Classifies whether a final value expression `toks[s..e)` inside a
 * void-context statement expression already has a top-level side effect (`=`,
 * `++`, `--`, or call) vs. is a pure constant or variable expression.
 */
NO_DISCARD cdd_c_error_t
gnu_unroll_classify_void_final_expr(const cdd_token_t *toks, size_t s, size_t e,
                                    int *out_has_top_sfx, int *out_has_ident) {
  size_t k;
  int pd = 0;
  int in_top_call = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has_top_sfx = 0;
  *out_has_ident = 0;
  for (k = s; k < e; k++) {
    enum cdd_token_kind_t tk = toks[k].kind;
    if (tk == CDD_TOKEN_IDENTIFIER)
      *out_has_ident = 1;
    if (tk == CDD_TOKEN_LPAREN || tk == CDD_TOKEN_LBRACKET) {
      if (pd == 0 && tk == CDD_TOKEN_LPAREN && k > s &&
          toks[k - 1].kind == CDD_TOKEN_IDENTIFIER) {
        in_top_call = 1;
      }
      pd++;
    } else if (tk == CDD_TOKEN_RPAREN || tk == CDD_TOKEN_RBRACKET) {
      pd--;
      if (pd == 0 && in_top_call) {
        if (k + 1 == e)
          *out_has_top_sfx = 1;
        in_top_call = 0;
      }
    } else if (pd == 0) {
      if (tk == CDD_TOKEN_ASSIGN) {
        int is_rel_eq = ((toks[k - 1].kind == CDD_TOKEN_LT ||
                          toks[k - 1].kind == CDD_TOKEN_GT) &&
                         toks[k - 2].kind != toks[k - 1].kind);
        if (!is_rel_eq)
          *out_has_top_sfx = 1;
      } else if ((tk == CDD_TOKEN_PLUS || tk == CDD_TOKEN_MINUS) && k + 1 < e &&
                 toks[k + 1].kind == tk &&
                 toks[k + 1].offset == toks[k].offset + 1) {
        *out_has_top_sfx = 1;
      }
    }
  }
  return CDD_C_SUCCESS;
}
