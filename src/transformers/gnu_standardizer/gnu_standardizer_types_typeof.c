/**
 * @file gnu_standardizer_types_typeof.c
 * @brief `typeof` / `__typeof__` / `__auto_type` resolution, `sizeof`
 * anonymous aggregate lifting, and declaration token mutation helpers.
 */

/* clang-format off */
#include "gnu_standardizer_types_internal.h"
/* clang-format on */

/*
 * @brief Checks whether any trivia node in `tr` contains a newline character.
 */
NO_DISCARD cdd_c_error_t gnu_trivia_has_newline(const cdd_trivia_t *tr,
                                                int *out_has_nl) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has_nl = 0;
  while (tr) {
    if (tr->kind == TRIVIA_NEWLINE ||
        (tr->length > 0 && (memchr(tr->start, '\n', tr->length) != NULL ||
                            memchr(tr->start, '\r', tr->length) != NULL))) {
      *out_has_nl = 1;
      return CDD_C_SUCCESS;
    }
    tr = tr->next;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `toks[lb_idx]` (`{`) opens a `struct`, `union`, `enum`,
 * or `= { ... }` brace-initializer body inside a declaration (as opposed to a
 * preceding function body or compound statement block).
 *
 * @param[in] toks Base token array.
 * @param[in] lb_idx Index of `{` token.
 * @param[out] out_is_agg Receives 1 if declaration-internal `{`, 0 otherwise.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t gnu_lbrace_is_agg_def(const cdd_token_t *toks,
                                                      size_t lb_idx,
                                                      int *out_is_agg) {
  size_t pk = lb_idx;
  int step;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_agg = 0;
  for (step = 0; step < 2; step++) {
    const cdd_token_t *pt;
    while (pk > 0 && toks[pk - 1].length == 0)
      pk--;
    if (pk == 0)
      break;
    pk--;
    pt = &toks[pk];
    if ((step == 0 && pt->kind == CDD_TOKEN_ASSIGN) ||
        pt->kind == CDD_TOKEN_KEYWORD_STRUCT ||
        (pt->length == 5 && memcmp(pt->start, "union", 5) == 0) ||
        (pt->length == 4 && memcmp(pt->start, "enum", 4) == 0)) {
      *out_is_agg = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks whether `tok` is immediately preceded by a preprocessor
 * directive token with no intervening newline.
 */
NO_DISCARD cdd_c_error_t gnu_needs_newline_after_prev_preproc(
    const cdd_cst_tree_t *tree, const cdd_token_t *tok, int *out_needs_nl) {
  const cdd_token_t *base = tree->base_tokens->tokens;
  size_t idx = (size_t)(tok - base);
  size_t p;
  int has_nl = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_needs_nl = 0;
  if (idx == 0)
    return CDD_C_SUCCESS;
  if (tok->length > 0 && tok->start[0] == '\n')
    return CDD_C_SUCCESS;
  rc = gnu_trivia_has_newline(tok->leading_trivia, &has_nl);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (has_nl)
    return CDD_C_SUCCESS;
  p = idx;
  while (p > 0) {
    const cdd_token_t *pt;
    p--;
    pt = &base[p];
    rc = gnu_trivia_has_newline(pt->trailing_trivia, &has_nl);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!has_nl) {
      rc = gnu_trivia_has_newline(pt->leading_trivia, &has_nl);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (has_nl)
      return CDD_C_SUCCESS;
    if (pt->length > 0) {
      if (pt->start[pt->length - 1] == '\n' ||
          pt->start[pt->length - 1] == '\r') {
        return CDD_C_SUCCESS;
      }
      return gnu_is_preproc_tok(pt, out_needs_nl);
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks whether `tk` is a preprocessor directive token (`#...`).
 */
NO_DISCARD cdd_c_error_t gnu_is_preproc_tok(const cdd_token_t *tk,
                                            int *out_is_pp) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_pp = 0;
  if (tk->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
      tk->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
    *out_is_pp = 1;
    return CDD_C_SUCCESS;
  }
  if (tk->length > 0 && tk->start[0] == '#') {
    *out_is_pp = 1;
    return CDD_C_SUCCESS;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Inspects the declaration starting at or after `decl_idx` to classify
 * `typedef`, `struct`/`union`, function declarations, and `void` return types.
 */
NO_DISCARD cdd_c_error_t
gnu_inspect_decl_context(const cdd_token_t *toks, size_t total, size_t decl_idx,
                         struct gnu_decl_attr_info_t *out_info) {
  size_t k = decl_idx;
  size_t scan_start = decl_idx;
  int bd = 0;
  int pd = 0;
  int in_init = 0;
  size_t rbrace_pos = (size_t)-1;
  int saw_ident_after_rbrace = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  memset(out_info, 0, sizeof(*out_info));
  out_info->full_decl_idx = decl_idx;
  out_info->real_decl_idx = decl_idx;
  out_info->struct_kw_idx = (size_t)-1;
  out_info->fn_name_idx = (size_t)-1;
  out_info->fn_rparen_idx = (size_t)-1;
  out_info->end_idx = total;

  /* Also peek past `#if`/`#endif` lines back to previous `;` / `{` / `}` for
     return-type & `typedef` inspection without moving `real_decl_idx`. */
  {
    size_t bk = decl_idx;
    int b_bd = 0;
    int b_pd = 0;
    while (bk > 0) {
      const cdd_token_t *bt;
      int is_pp = 0;
      bk--;
      bt = &toks[bk];
      if (bt->length == 0)
        continue;
      rc = gnu_is_preproc_tok(bt, &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pp)
        continue;
      if (bt->kind == CDD_TOKEN_RBRACE) {
        b_bd++;
        continue;
      }
      if (bt->kind == CDD_TOKEN_LBRACE) {
        if (b_bd > 0) {
          b_bd--;
          if (b_bd == 0) {
            int is_agg_b = 0;
            rc = gnu_lbrace_is_agg_def(toks, bk, &is_agg_b);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!is_agg_b) {
              break;
            }
          }
          continue;
        }
        break;
      }
      if (b_bd > 0)
        continue;
      if (bt->kind == CDD_TOKEN_RPAREN) {
        b_pd++;
        continue;
      }
      if (bt->kind == CDD_TOKEN_LPAREN) {
        if (b_pd > 0) {
          b_pd--;
          continue;
        }
        break;
      }
      if (b_pd > 0)
        continue;
      if (bt->kind == CDD_TOKEN_SEMICOLON)
        break;
      scan_start = bk;
    }
  }
  out_info->full_decl_idx = scan_start;
  k = scan_start;

  for (; k < total; k++) {
    const cdd_token_t *tk = &toks[k];
    if (tk->length == 0)
      continue;
    if (bd == 0 && pd == 0) {
      int is_pp = 0;
      rc = gnu_is_preproc_tok(tk, &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pp)
        continue;
    }
    /* Skip `__attribute__((...))` and `__declspec(...)` */
    if (bd == 0 && pd == 0 && tk->kind == CDD_TOKEN_IDENTIFIER &&
        k + 1 < total && toks[k + 1].kind == CDD_TOKEN_LPAREN &&
        ((tk->length == 13 && memcmp(tk->start, "__attribute__", 13) == 0) ||
         (tk->length == 11 && memcmp(tk->start, "__attribute", 11) == 0) ||
         (tk->length == 10 && memcmp(tk->start, "__declspec", 10) == 0) ||
         (tk->length == 9 && memcmp(tk->start, "__aligned", 9) == 0) ||
         (tk->length == 8 && memcmp(tk->start, "_Alignas", 8) == 0))) {
      int apd = 0;
      k++;
      while (k < total) {
        if (toks[k].kind == CDD_TOKEN_LPAREN)
          apd++;
        else if (toks[k].kind == CDD_TOKEN_RPAREN) {
          apd--;
          if (apd == 0)
            break;
        }
        k++;
      }
      continue;
    }

    if (tk->kind == CDD_TOKEN_LBRACE) {
      if (bd == 0 && pd == 0 && out_info->is_fn_decl) {
        out_info->end_idx = k;
        out_info->has_fn_body = 1;
        break;
      }
      bd++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_RBRACE) {
      if (bd > 0) {
        bd--;
        if (bd == 0 && pd == 0) {
          rbrace_pos = k;
        }
      }
      continue;
    }
    if (bd > 0)
      continue;

    if (tk->kind == CDD_TOKEN_LPAREN) {
      pd++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_RPAREN) {
      if (pd > 0) {
        pd--;
        if (pd == 0 && out_info->is_fn_decl &&
            out_info->fn_rparen_idx == (size_t)-1) {
          out_info->fn_rparen_idx = k;
        }
      }
      continue;
    }
    if (pd > 0)
      continue;

    if (tk->kind == CDD_TOKEN_SEMICOLON) {
      out_info->end_idx = k;
      break;
    }
    if (tk->kind == CDD_TOKEN_ASSIGN) {
      in_init = 1;
      continue;
    }
    if (tk->kind == CDD_TOKEN_COMMA) {
      in_init = 0;
      continue;
    }

    if (tk->length == 7 && memcmp(tk->start, "typedef", 7) == 0) {
      out_info->is_typedef = 1;
      continue;
    }
    if (out_info->struct_kw_idx == (size_t)-1 &&
        (tk->kind == CDD_TOKEN_KEYWORD_STRUCT ||
         (tk->length == 5 && memcmp(tk->start, "union", 5) == 0))) {
      out_info->struct_kw_idx = k;
      continue;
    }
    if (rbrace_pos != (size_t)-1 &&
        (tk->kind == CDD_TOKEN_IDENTIFIER || tk->kind == CDD_TOKEN_STAR) &&
        !(tk->length == 8 && memcmp(tk->start, "__packed", 8) == 0) &&
        !(tk->length == 6 && memcmp(tk->start, "PACKED", 6) == 0)) {
      saw_ident_after_rbrace = 1;
    }

    if (!in_init && !out_info->is_fn_decl && tk->kind == CDD_TOKEN_IDENTIFIER &&
        k + 1 < total && toks[k + 1].kind == CDD_TOKEN_LPAREN) {
      size_t rk;
      int saw_void = 0;
      int saw_star = 0;
      /* Check if `MACRO(type) real_fn(...)` wrapper macro precedes `real_fn` */
      {
        size_t wp = k + 2;
        int wpd = 1;
        while (wp < total && wpd > 0) {
          if (toks[wp].kind == CDD_TOKEN_LPAREN)
            wpd++;
          else if (toks[wp].kind == CDD_TOKEN_RPAREN)
            wpd--;
          wp++;
        }
        if (wpd == 0 && wp + 1 < total &&
            ((toks[wp].kind == CDD_TOKEN_IDENTIFIER &&
              toks[wp + 1].kind == CDD_TOKEN_LPAREN &&
              !(toks[wp].length >= 11 &&
                memcmp(toks[wp].start, "__attribute", 11) == 0) &&
              !(toks[wp].length == 10 &&
                memcmp(toks[wp].start, "__declspec", 10) == 0) &&
              !(toks[wp].length == 9 &&
                memcmp(toks[wp].start, "__aligned", 9) == 0)) ||
             toks[wp].kind == CDD_TOKEN_STAR)) {
          size_t mk;
          for (mk = k + 2; mk + 1 < wp; mk++) {
            if (toks[mk].kind == CDD_TOKEN_STAR)
              out_info->has_ptr_ret = 1;
          }
          k = wp - 1;
          continue;
        }
      }
      out_info->is_fn_decl = 1;
      out_info->fn_name_idx = k;
      out_info->fn_lparen_idx = k + 1;
      for (rk = scan_start; rk < k; rk++) {
        const cdd_token_t *rtk = &toks[rk];
        int is_pp = 0;
        if (rtk->length == 0)
          continue;
        rc = gnu_is_preproc_tok(rtk, &is_pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_pp)
          continue;
        if (rtk->kind == CDD_TOKEN_STAR)
          saw_star = 1;
        else if (rtk->length == 4 && memcmp(rtk->start, "void", 4) == 0)
          saw_void = 1;
      }
      if (saw_star)
        out_info->has_ptr_ret = 1;
      if (saw_void && !saw_star && !out_info->is_typedef) {
        out_info->is_void_fn = 1;
      }
    }
  }

  if (out_info->struct_kw_idx != (size_t)-1 && rbrace_pos != (size_t)-1 &&
      !saw_ident_after_rbrace && !out_info->is_typedef) {
    out_info->is_tag_only_agg = 1;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Rewrites `unsigned` / `unsigned int` bitfield members to `unsigned
 * char` on MSVC when a packed `struct` consists solely of `unsigned` bitfields
 * whose total bit width is `<= 8` (`sizeof(S) == 1`).
 */
NO_DISCARD cdd_c_error_t gnu_rewrite_msvc_packed_bitfields(cdd_cst_tree_t *tree,
                                                           size_t decl_idx,
                                                           size_t semi_idx) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t k;
  size_t lb_idx = (size_t)-1;
  size_t rb_idx = (size_t)-1;
  int saw_struct = 0;
  unsigned long total_bits = 0;
  size_t unsigned_idxs[16];
  size_t int_idxs[16];
  size_t num_rewrites = 0;
  cdd_c_error_t rc;

  for (k = decl_idx; k <= semi_idx; k++) {
    if (toks[k].kind == CDD_TOKEN_KEYWORD_STRUCT) {
      saw_struct = 1;
    } else if (saw_struct && toks[k].kind == CDD_TOKEN_LBRACE) {
      lb_idx = k;
      break;
    }
  }
  if (lb_idx == (size_t)-1)
    return CDD_C_SUCCESS;

  for (k = lb_idx + 1; toks[k].kind != CDD_TOKEN_RBRACE; k++) {
    if (toks[k].kind == CDD_TOKEN_LBRACE)
      return CDD_C_SUCCESS;
  }
  rb_idx = k;
  if (rb_idx <= lb_idx + 1)
    return CDD_C_SUCCESS;

  k = lb_idx + 1;
  while (k < rb_idx && num_rewrites < 16) {
    size_t u_idx;
    size_t i_idx = (size_t)-1;
    if (!(toks[k].length == 8 && memcmp(toks[k].start, "unsigned", 8) == 0))
      return CDD_C_SUCCESS;
    u_idx = k++;
    if (k < rb_idx && toks[k].kind == CDD_TOKEN_KEYWORD_INT) {
      i_idx = k++;
    }
    unsigned_idxs[num_rewrites] = u_idx;
    int_idxs[num_rewrites] = i_idx;
    num_rewrites++;

    for (;;) {
      unsigned long w_val = 0;
      char nbuf[16];
      size_t nl;
      if (k < rb_idx && toks[k].kind == CDD_TOKEN_IDENTIFIER)
        k++;
      if (k >= rb_idx || toks[k].kind != CDD_TOKEN_COLON)
        return CDD_C_SUCCESS;
      k++;
      if (k >= rb_idx || toks[k].kind != CDD_TOKEN_NUMBER ||
          toks[k].length >= sizeof(nbuf))
        return CDD_C_SUCCESS;
      nl = toks[k].length;
      memcpy(nbuf, toks[k].start, nl);
      nbuf[nl] = '\0';
      w_val = strtoul(nbuf, NULL, 0);
      total_bits += w_val;
      if (total_bits > 8)
        return CDD_C_SUCCESS;
      k++;
      if (k < rb_idx && toks[k].kind == CDD_TOKEN_COMMA) {
        k++;
        continue;
      }
      if (k < rb_idx && toks[k].kind == CDD_TOKEN_SEMICOLON) {
        k++;
        break;
      }
      return CDD_C_SUCCESS;
    }
  }

  if (total_bits == 0)
    return CDD_C_SUCCESS;

  for (k = 0; k < num_rewrites; k++) {
    if (int_idxs[k] != (size_t)-1) {
      rc = replace_token_with_text(tree, &toks[int_idxs[k]],
                                   CDD_TOKEN_IDENTIFIER, "char", 4);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      rc = replace_token_with_text(tree, &toks[unsigned_idxs[k]],
                                   CDD_TOKEN_IDENTIFIER, "unsigned char", 13);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Strips optional leading and trailing `__` from a GNU attribute name.
 */
NO_DISCARD cdd_c_error_t gnu_norm_attr_name(const uint8_t *s, size_t len,
                                            char *out, size_t cap) {
  size_t off = 0;
  size_t n = len;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (n > 4 && s[0] == '_' && s[1] == '_' && s[n - 2] == '_' &&
      s[n - 1] == '_') {
    off = 2;
    n -= 4;
  }
  if (n >= cap)
    n = cap - 1;
  memcpy(out, s + off, n);
  out[n] = '\0';
  return CDD_C_SUCCESS;
}

/*
 * @brief Finds the first token of the declaration containing `attr_idx`
 * (stepping backward across balanced `{ ... }` struct bodies and `(...)`
 * parameter lists).
 */
NO_DISCARD cdd_c_error_t gnu_find_decl_start(const cdd_token_t *toks,
                                             size_t attr_idx,
                                             size_t *out_decl_idx) {
  size_t k = attr_idx;
  int brace_d = 0;
  int paren_d = 0;
  size_t best = attr_idx;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (k > 0) {
    const cdd_token_t *tk;
    int is_pp = 0;
    k--;
    tk = &toks[k];
    if (tk->length == 0)
      continue;
    if (tk->kind == CDD_TOKEN_RBRACE) {
      brace_d++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_LBRACE) {
      if (brace_d > 0) {
        brace_d--;
        if (brace_d == 0) {
          int is_agg_k = 0;
          rc = gnu_lbrace_is_agg_def(toks, k, &is_agg_k);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_agg_k) {
            /* Preceding `{ ... }` was a function body or block, not a struct */
            break;
          }
        }
        continue;
      }
      break;
    }
    if (brace_d > 0)
      continue;
    if (tk->kind == CDD_TOKEN_RPAREN) {
      paren_d++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_LPAREN) {
      if (paren_d > 0) {
        paren_d--;
        continue;
      }
      break;
    }
    if (paren_d > 0)
      continue;
    if (tk->kind == CDD_TOKEN_SEMICOLON)
      break;
    rc = gnu_is_preproc_tok(tk, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp)
      break;
    if (tk->kind == CDD_TOKEN_IDENTIFIER && toks[best].line > tk->line &&
        ((toks[best].length == 6 &&
          (memcmp(toks[best].start, "extern", 6) == 0 ||
           memcmp(toks[best].start, "static", 6) == 0)) ||
         (toks[best].length == 7 &&
          memcmp(toks[best].start, "typedef", 7) == 0))) {
      break;
    }
    best = k;
  }
  *out_decl_idx = best;
  return CDD_C_SUCCESS;
}

/*
 * @brief Prepends `prefix` onto `tok`'s text in `tree`.
 */
NO_DISCARD cdd_c_error_t gnu_prepend_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
                                         const char *prefix) {
  size_t plen = strlen(prefix);
  int add_nl = 0;
  size_t total_len;
  char *buf = NULL;
  const char *pooled = NULL;
  cdd_c_error_t rc;
  if (prefix[0] != '\n') {
    rc = gnu_needs_newline_after_prev_preproc(tree, tok, &add_nl);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  total_len = (size_t)add_nl + plen + tok->length;
  rc = gnu_malloc(total_len + 1, (void **)&buf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (add_nl)
    buf[0] = '\n';
  memcpy(buf + add_nl, prefix, plen);
  if (tok->length > 0)
    memcpy(buf + add_nl + plen, tok->start, tok->length);
  buf[total_len] = '\0';
  rc = cdd_pool_string_safe(tree, buf, &pooled);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(buf);
    return rc;
  }
  C_CDD_FREE(buf);
  return replace_token_with_text(tree, tok, tok->kind, pooled, total_len);
}

/*
 * @brief Appends `suffix` onto `tok`'s text in `tree`.
 */
NO_DISCARD cdd_c_error_t gnu_append_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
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

/*
 * @brief Injects SAL `_Printf_format_string_ ` before 1-based parameter
 * `fmt_idx` of the function declaration starting at `decl_idx`.
 */
NO_DISCARD cdd_c_error_t gnu_inject_printf_sal(cdd_cst_tree_t *tree,
                                               size_t decl_idx, size_t attr_end,
                                               int fmt_idx) {
  size_t k;
  size_t param_lp = 0;
  int found_lp = 0;
  if (fmt_idx <= 0)
    return CDD_C_SUCCESS;
  for (k = decl_idx; k < tree->base_tokens->size; k++) {
    cdd_token_t *tk = &tree->base_tokens->tokens[k];
    if (k >= attr_end &&
        (tk->kind == CDD_TOKEN_SEMICOLON || tk->kind == CDD_TOKEN_LBRACE)) {
      break;
    }
    if (tk->kind == CDD_TOKEN_IDENTIFIER && k + 1 < tree->base_tokens->size &&
        tree->base_tokens->tokens[k + 1].kind == CDD_TOKEN_LPAREN &&
        !(tk->length == 13 && memcmp(tk->start, "__attribute__", 13) == 0) &&
        !(tk->length == 10 && memcmp(tk->start, "__declspec", 10) == 0)) {
      param_lp = k + 1;
      found_lp = 1;
      break;
    }
  }
  if (!found_lp)
    return CDD_C_SUCCESS;
  {
    int cur_p = 1;
    int pd = 0;
    for (k = param_lp + 1; k < tree->base_tokens->size; k++) {
      cdd_token_t *tk = &tree->base_tokens->tokens[k];
      if (pd == 0 && tk->kind == CDD_TOKEN_RPAREN)
        break;
      if (pd == 0 && cur_p == fmt_idx && tk->length > 0) {
        return gnu_prepend_tok(tree, tk, "_Printf_format_string_ ");
      }
      if (tk->kind == CDD_TOKEN_LPAREN)
        pd++;
      else if (tk->kind == CDD_TOKEN_RPAREN)
        pd--;
      else if (pd == 0 && tk->kind == CDD_TOKEN_COMMA)
        cur_p++;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Appends MSVC `.CRT$XCU` initializer registration after a `constructor`
 * or `destructor` function declaration/definition.
 */
NO_DISCARD cdd_c_error_t gnu_emit_msvc_crt_xcu(cdd_cst_tree_t *tree,
                                               size_t decl_idx, size_t attr_end,
                                               int is_dtor) {
  char fn_name[128];
  size_t k;
  size_t end_tok = 0;
  int bd = 0;
  int saw_body = 0;
  char reg_buf[1024];
  fn_name[0] = '\0';

  for (k = decl_idx; k < tree->base_tokens->size; k++) {
    cdd_token_t *tk = &tree->base_tokens->tokens[k];
    if (fn_name[0] == '\0' && tk->kind == CDD_TOKEN_IDENTIFIER &&
        k + 1 < tree->base_tokens->size &&
        tree->base_tokens->tokens[k + 1].kind == CDD_TOKEN_LPAREN &&
        !(tk->length == 13 && memcmp(tk->start, "__attribute__", 13) == 0) &&
        !(tk->length == 10 && memcmp(tk->start, "__declspec", 10) == 0)) {
      size_t nl =
          tk->length < sizeof(fn_name) - 1 ? tk->length : sizeof(fn_name) - 1;
      memcpy(fn_name, tk->start, nl);
      fn_name[nl] = '\0';
    }
    if (tk->kind == CDD_TOKEN_LBRACE) {
      bd++;
      saw_body = 1;
    } else if (tk->kind == CDD_TOKEN_RBRACE) {
      bd--;
      if (saw_body && bd == 0) {
        end_tok = k;
        break;
      }
    } else if (!saw_body && k >= attr_end && tk->kind == CDD_TOKEN_SEMICOLON) {
      end_tok = k;
      break;
    }
  }
  if (fn_name[0] == '\0' || end_tok == 0)
    return CDD_C_SUCCESS;

  if (is_dtor) {
    CDD_SNPRINTF(
        reg_buf, sizeof(reg_buf),
        "\nstatic void __cdecl __cdd_dtor_atexit_%s(void) { atexit(%s); }\n"
        "#pragma push_macro(\"read\")\n"
        "#undef read\n"
        "#pragma section(\".CRT$XCU\", read)\n"
        "#pragma pop_macro(\"read\")\n"
        "__declspec(allocate(\".CRT$XCU\")) static void (__cdecl "
        "*__cdd_dtor_%s)(void) = __cdd_dtor_atexit_%s;\n",
        fn_name, fn_name, fn_name, fn_name);
  } else {
    CDD_SNPRINTF(reg_buf, sizeof(reg_buf),
                 "\n#pragma push_macro(\"read\")\n"
                 "#undef read\n"
                 "#pragma section(\".CRT$XCU\", read)\n"
                 "#pragma pop_macro(\"read\")\n"
                 "__declspec(allocate(\".CRT$XCU\")) static void (__cdecl "
                 "*__cdd_ctor_%s)(void) = %s;\n",
                 fn_name, fn_name);
  }
  return gnu_append_tok(tree, &tree->base_tokens->tokens[end_tok], reg_buf);
}

/*
 * @brief Appends `s[0..slen)` to `buf[0..cap)` at `*io_w` with an optional
 * leading space (when `sep_sp != 0 && *io_w > 0`), truncating safely at
 * `cap - 1`.
 */
NO_DISCARD cdd_c_error_t gnu_buf_cat_len(char *buf, size_t cap, size_t *io_w,
                                         int sep_sp, const char *s,
                                         size_t slen) {
  size_t w = *io_w;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (sep_sp && w > 0 && w + 1 < cap)
    buf[w++] = ' ';
  if (w + slen >= cap)
    slen = (w + 1 < cap) ? (cap - 1 - w) : 0;
  if (slen > 0) {
    memcpy(buf + w, s, slen);
    w += slen;
  }
  buf[w] = '\0';
  *io_w = w;
  return CDD_C_SUCCESS;
}

/**
 * @brief Computes a 32-bit FNV-1a hash of `<kw>` + whitespace-normalized
 * `<body_s..body_e)` for cross-header-deduplicated `__cdd_sizeof_type_<hex>`
 * tag synthesis (`MSVC C4116` fix).
 *
 * @param[in] kw Aggregate keyword (`"struct"` or `"union"`).
 * @param[in] body_s Start of `{ ... }` member list (after `{`).
 * @param[in] blen Byte length inside `{ ... }`.
 * @param[out] out_hash Receives 32-bit FNV-1a hash.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t gnu_hash_anon_sizeof_body(
    const char *kw, const char *body_s, size_t blen, unsigned long *out_hash) {
  unsigned long h = 2166136261UL;
  size_t i;
  int in_ws = 1;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (i = 0; kw[i] != '\0'; i++) {
    h = ((h ^ (unsigned long)(unsigned char)kw[i]) * 16777619UL) & 0xFFFFFFFFUL;
  }
  for (i = 0; i < blen; i++) {
    unsigned char c = (unsigned char)body_s[i];
    if (isspace(c) || c == '\\') {
      if (!in_ws) {
        h = ((h ^ 32UL) * 16777619UL) & 0xFFFFFFFFUL;
        in_ws = 1;
      }
      continue;
    }
    in_ws = 0;
    h = ((h ^ (unsigned long)c) * 16777619UL) & 0xFFFFFFFFUL;
  }
  *out_hash = h;
  return CDD_C_SUCCESS;
}

/*
 * @brief Lifts unnamed `struct { ... }` / `union { ... }` definitions inside
 * `sizeof(...)`, `_Alignof(...)`, or `__alignof__(...)` (both inside `#define`
 * directives like `dash/src/memalloc.h:76` `SHELL_ALIGN` and in C expressions)
 * to deduplicated file-scope `#ifndef __CDD_SIZEOF_TYPE_<HASH>` tag
 * declarations, eliminating MSVC `warning C4116`.
 */
NO_DISCARD cdd_c_error_t gnu_lift_sizeof_anon_aggregates(cdd_cst_tree_t *tree,
                                                         int is_msvc,
                                                         int is_iso_c89) {
  static const char *const k_def_sz_ops[] = {"sizeof", "_Alignof",
                                             "__alignof__", "__alignof"};
  static const char *const k_c_sz_ops[] = {"sizeof", "_Alignof", "__alignof",
                                           "__alignof__", "alignof"};
  unsigned long seen_slots[64];
  size_t i;
  size_t total = tree->base_tokens->size;
  int brace_d = 0;
  size_t top_decl_idx = 0;
  cdd_c_error_t rc;

  if (!(is_msvc || is_iso_c89))
    return CDD_C_SUCCESS;

  memset(seen_slots, 0, sizeof(seen_slots));

  for (i = 0; i < total; i++) {
    cdd_token_t *tk = &tree->base_tokens->tokens[i];
    if (tk->length == 0)
      continue;

    /* 1. Lift `sizeof(union { ... })` / `sizeof(struct { ... })` inside
          `#define` directives (`SHELL_ALIGN`) */
    if (tk->kind == CDD_TOKEN_PREPROC_DEFINE) {
      char *clean = NULL;
      size_t clen;
      char *out_def = NULL;
      char pre_tags[2048];
      size_t pre_w = 0;
      size_t r = 0;
      size_t w = 0;
      int changed = 0;

      rc = gnu_clean_define_text(tk->start, tk->length, &clean);
      if (rc != CDD_C_SUCCESS)
        return rc;
      clen = strlen(clean);
      rc = gnu_malloc(clen * 2 + 256, (void **)&out_def);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(clean);
        return rc;
      }
      pre_tags[0] = '\0';

      while (r < clen) {
        size_t op_len = 0;
        int prev_id = (r > 0 && (isalnum((unsigned char)clean[r - 1]) ||
                                 clean[r - 1] == '_'));
        if (!prev_id) {
          size_t oi;
          for (oi = 0; oi < sizeof(k_def_sz_ops) / sizeof(k_def_sz_ops[0]);
               oi++) {
            size_t olen = strlen(k_def_sz_ops[oi]);
            if (r + olen <= clen &&
                memcmp(clean + r, k_def_sz_ops[oi], olen) == 0 &&
                !(isalnum((unsigned char)clean[r + olen]) ||
                  clean[r + olen] == '_')) {
              op_len = olen;
              break;
            }
          }
        }
        if (op_len > 0) {
          size_t q = r + op_len;
          while (q < clen && (clean[q] == ' ' || clean[q] == '\t'))
            q++;
          if (q < clen && clean[q] == '(') {
            size_t a = q + 1;
            const char *agg_kw = NULL;
            size_t agg_len = 0;
            while (a < clen && (clean[a] == ' ' || clean[a] == '\t'))
              a++;
            if (a + 6 <= clen && memcmp(clean + a, "struct", 6) == 0 &&
                (clean[a + 6] == ' ' || clean[a + 6] == '\t' ||
                 clean[a + 6] == '{')) {
              agg_kw = "struct";
              agg_len = 6;
            } else if (a + 5 <= clen && memcmp(clean + a, "union", 5) == 0 &&
                       (clean[a + 5] == ' ' || clean[a + 5] == '\t' ||
                        clean[a + 5] == '{')) {
              agg_kw = "union";
              agg_len = 5;
            }
            if (agg_kw) {
              size_t lb = a + agg_len;
              while (clean[lb] == ' ' || clean[lb] == '\t')
                lb++;
              if (clean[lb] == '{') {
                size_t rb = lb + 1;
                int abd = 1;
                while (rb < clen) {
                  if (clean[rb] == '{')
                    abd++;
                  else if (clean[rb] == '}')
                    abd--;
                  if (abd == 0)
                    break;
                  rb++;
                }
                if (rb < clen) {
                  unsigned long h = 0;
                  rc = gnu_hash_anon_sizeof_body(agg_kw, clean + lb + 1,
                                                 rb - (lb + 1), &h);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(out_def);
                    C_CDD_FREE(clean);
                    return rc;
                  }
                  if (seen_slots[h & 63UL] != (h | 1UL)) {
                    seen_slots[h & 63UL] = (h | 1UL);
                    pre_w += (size_t)CDD_SNPRINTF(
                        pre_tags + pre_w, sizeof(pre_tags) - pre_w,
                        "#ifndef __CDD_SIZEOF_TYPE_%08lX\n"
                        "#define __CDD_SIZEOF_TYPE_%08lX\n"
                        "%s __cdd_sizeof_type_%08lx { %.*s };\n"
                        "#endif\n",
                        h, h, agg_kw, h, (int)(rb - (lb + 1)), clean + lb + 1);
                  }
                  memcpy(out_def + w, clean + r, (q + 1) - r);
                  w += (q + 1) - r;
                  w += (size_t)CDD_SNPRINTF(out_def + w, clen * 2 + 256 - w,
                                            "%s __cdd_sizeof_type_%08lx",
                                            agg_kw, h);
                  r = rb + 1;
                  changed = 1;
                  continue;
                }
              }
            }
          }
        }
        out_def[w++] = clean[r++];
      }
      out_def[w] = '\0';

      if (changed) {
        size_t full_cap = pre_w + w + 4;
        char *combined = NULL;
        const char *pooled = NULL;
        rc = gnu_malloc(full_cap, (void **)&combined);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out_def);
          C_CDD_FREE(clean);
          return rc;
        }
        CDD_SNPRINTF(combined, full_cap, "%s%s", pre_tags, out_def);
        rc = cdd_pool_string_safe(tree, combined, &pooled);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(combined);
          C_CDD_FREE(out_def);
          C_CDD_FREE(clean);
          return rc;
        }
        C_CDD_FREE(combined);
        rc = replace_token_with_text(tree, tk, CDD_TOKEN_PREPROC_DEFINE, pooled,
                                     strlen(pooled));
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out_def);
          C_CDD_FREE(clean);
          return rc;
        }
      }
      C_CDD_FREE(out_def);
      C_CDD_FREE(clean);
      continue;
    }

    if (brace_d == 0) {
      int is_pp = 0;
      rc = gnu_is_preproc_tok(tk, &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_pp && tk->kind != CDD_TOKEN_SEMICOLON &&
          tk->kind != CDD_TOKEN_RBRACE) {
        if (i == 0 ||
            tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_SEMICOLON ||
            tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_RBRACE ||
            (tree->base_tokens->tokens[i - 1].kind >=
                 CDD_TOKEN_PREPROC_INCLUDE &&
             tree->base_tokens->tokens[i - 1].kind <=
                 CDD_TOKEN_PREPROC_PRAGMA)) {
          top_decl_idx = i;
        }
      }
    }
    if (tk->kind == CDD_TOKEN_LBRACE) {
      brace_d++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      continue;
    }

    /* 2. Lift `sizeof(struct/union { ... })` / `_Alignof(...)` in C tokens */
    if (tk->kind == CDD_TOKEN_IDENTIFIER && i + 4 < total &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      int is_sz_kw = 0;
      size_t oi;
      for (oi = 0; oi < sizeof(k_c_sz_ops) / sizeof(k_c_sz_ops[0]); oi++) {
        size_t olen = strlen(k_c_sz_ops[oi]);
        if (tk->length == olen &&
            memcmp(tk->start, k_c_sz_ops[oi], olen) == 0) {
          is_sz_kw = 1;
          break;
        }
      }
      if (is_sz_kw) {
        size_t ak = i + 2;
        const char *agg_kw = NULL;
        if ((tree->base_tokens->tokens[ak].length == 5 &&
             memcmp(tree->base_tokens->tokens[ak].start, "const", 5) == 0) ||
            (tree->base_tokens->tokens[ak].length == 8 &&
             memcmp(tree->base_tokens->tokens[ak].start, "volatile", 8) == 0)) {
          ak++;
        }
        if (ak + 2 < total &&
            tree->base_tokens->tokens[ak + 1].kind == CDD_TOKEN_LBRACE) {
          if (tree->base_tokens->tokens[ak].kind == CDD_TOKEN_KEYWORD_STRUCT)
            agg_kw = "struct";
          else if (tree->base_tokens->tokens[ak].length == 5 &&
                   memcmp(tree->base_tokens->tokens[ak].start, "union", 5) == 0)
            agg_kw = "union";
        }
        if (agg_kw != NULL) {
          size_t lb_i = ak + 1;
          size_t rb_i = lb_i + 1;
          int abd = 1;
          while (rb_i < total) {
            if (tree->base_tokens->tokens[rb_i].kind == CDD_TOKEN_LBRACE)
              abd++;
            else if (tree->base_tokens->tokens[rb_i].kind == CDD_TOKEN_RBRACE)
              abd--;
            if (abd == 0)
              break;
            rb_i++;
          }
          /* Do not lift C99 compound literals `(struct { ... }){ init }`: in
             `sizeof`, `rb_i + 1` is `)` or `*` (and if `)`, token after `)`
             must NOT be `{`!) */
          if (rb_i > lb_i + 1 && rb_i + 1 < total) {
            size_t close_p = rb_i + 1;
            while (close_p < total &&
                   tree->base_tokens->tokens[close_p].kind == CDD_TOKEN_STAR) {
              close_p++;
            }
            if (close_p < total &&
                tree->base_tokens->tokens[close_p].kind == CDD_TOKEN_RPAREN &&
                !(close_p + 1 < total &&
                  tree->base_tokens->tokens[close_p + 1].kind ==
                      CDD_TOKEN_LBRACE)) {
              char body_s[512];
              unsigned long h = 0;
              char tag_ref[64];
              const char *pooled_t = NULL;
              size_t wk;
              rc = gnu_tokens_to_str(&tree->base_tokens->tokens[lb_i + 1],
                                     rb_i - (lb_i + 1), body_s, sizeof(body_s));
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc =
                  gnu_hash_anon_sizeof_body(agg_kw, body_s, strlen(body_s), &h);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (seen_slots[h & 63UL] != (h | 1UL)) {
                char tag_def[768];
                size_t hoist_at = (brace_d > 0) ? top_decl_idx : i;
                seen_slots[h & 63UL] = (h | 1UL);
                CDD_SNPRINTF(tag_def, sizeof(tag_def),
                             "#ifndef __CDD_SIZEOF_TYPE_%08lX\n"
                             "#define __CDD_SIZEOF_TYPE_%08lX\n"
                             "%s __cdd_sizeof_type_%08lx { %s };\n"
                             "#endif\n",
                             h, h, agg_kw, h, body_s);
                rc = gnu_prepend_tok(tree, &tree->base_tokens->tokens[hoist_at],
                                     tag_def);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              CDD_SNPRINTF(tag_ref, sizeof(tag_ref),
                           "%s __cdd_sizeof_type_%08lx", agg_kw, h);
              rc = cdd_pool_string_safe(tree, tag_ref, &pooled_t);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = replace_token_with_text(tree, &tree->base_tokens->tokens[ak],
                                           CDD_TOKEN_IDENTIFIER, pooled_t,
                                           strlen(pooled_t));
              if (rc != CDD_C_SUCCESS)
                return rc;
              for (wk = lb_i; wk <= rb_i; wk++) {
                rc = replace_token_with_text(tree,
                                             &tree->base_tokens->tokens[wk],
                                             CDD_TOKEN_OTHER, "", 0);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              i = rb_i;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Resolves a `typeof(...)`, `__typeof__(...)`, or
 * `__typeof_unqual__(...)` specifier at `*io_i` in `tree->base_tokens`.
 */
NO_DISCARD cdd_c_error_t gnu_types_handle_typeof_tok(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *ctx_p, size_t *io_i) {
  size_t i = *io_i;
  cdd_token_t *tok = &tree->base_tokens->tokens[i];
  cdd_c_error_t rc;
  int is_unqual = (tok->length == 13 || tok->length == 15 || tok->length == 17);
  if (ctx_p->config &&
      ctx_p->config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN &&
      ctx_p->config->msvc_ver >= 1939 && !ctx_p->config->target_c89 &&
      !ctx_p->config->target_c99) {
    const char *kw = is_unqual ? "typeof_unqual" : "typeof";
    rc = replace_token_with_text(tree, tok, CDD_TOKEN_KEYWORD_TYPEOF, kw,
                                 strlen(kw));
    if (rc != CDD_C_SUCCESS)
      return rc;
    return CDD_C_SUCCESS;
  }
  if (i + 2 < tree->base_tokens->size &&
      tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
    size_t rparen_idx = 0;
    int paren_depth = 0;
    size_t j;
    for (j = i + 1; j < tree->base_tokens->size; j++) {
      if (tree->base_tokens->tokens[j].kind == CDD_TOKEN_LPAREN)
        paren_depth++;
      else if (tree->base_tokens->tokens[j].kind == CDD_TOKEN_RPAREN) {
        paren_depth--;
        if (paren_depth == 0) {
          rparen_idx = j;
          break;
        }
      }
    }
    if (rparen_idx > 0) {
      size_t num_inner = rparen_idx - (i + 1) - 1;
      cdd_token_t *inner = &tree->base_tokens->tokens[i + 2];
      size_t child_idx;
      cdd_cst_node_t *owning_node = NULL;
      char eval_buf[512];
      int is_type_expr = 0;
      int has_unmatched_bracket = 0;
      size_t k;
      int b_depth = 0;

      for (k = 0; k < num_inner; k++) {
        if (inner[k].kind == CDD_TOKEN_LBRACKET)
          b_depth++;
        else if (inner[k].kind == CDD_TOKEN_RBRACKET)
          b_depth--;
      }
      if (b_depth != 0)
        has_unmatched_bracket = 1;

      rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
      if (rc != CDD_C_SUCCESS)
        return rc;

      eval_buf[0] = '\0';
      if (!has_unmatched_bracket && num_inner > 0) {
        int ev_ok = 0;
        rc = gnu_opt_eval_type_scoped(
            ctx_p, owning_node, inner, num_inner,
            is_unqual ? CDD_CST_TYPE_MODE_UNQUAL : CDD_CST_TYPE_MODE_EXACT,
            eval_buf, sizeof(eval_buf), &is_type_expr, &ev_ok);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!ev_ok)
          eval_buf[0] = '\0';
      }

      {
        char *lb_in_eval = strchr(eval_buf, '[');

        if (!has_unmatched_bracket && eval_buf[0] != '\0' && !lb_in_eval &&
            !is_type_expr) {
          char snip[540];
          CDD_SNPRINTF(snip, sizeof(snip), "%s ", eval_buf);
          rc = gnu_splice_snippet_at(tree, &owning_node, child_idx,
                                     (rparen_idx - i) + 1, snip);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          /* Parse CST declarator or evaluated array type into base + dims
           */
          char base[512];
          char arr_dims[512];
          char *bp = base;
          char *ap = arr_dims;
          size_t first_lbracket = num_inner;
          int has_matching_rbracket = 0;

          base[0] = '\0';
          arr_dims[0] = '\0';

          if (!has_unmatched_bracket && lb_in_eval && !is_type_expr) {
            size_t b_len = (size_t)(lb_in_eval - eval_buf);
            memcpy(base, eval_buf, b_len);
            base[b_len] = ' ';
            base[b_len + 1] = '\0';
            CDD_SNPRINTF(arr_dims, sizeof(arr_dims), "%s", lb_in_eval);
            has_matching_rbracket = 1;
          } else {
            for (k = 0; k < num_inner; k++) {
              if (inner[k].kind == CDD_TOKEN_LBRACKET &&
                  first_lbracket == num_inner) {
                first_lbracket = k;
              } else if (inner[k].kind == CDD_TOKEN_RBRACKET) {
                has_matching_rbracket = 1;
              }
            }
            if (has_unmatched_bracket)
              has_matching_rbracket = 0;

            for (k = 0; k < num_inner; k++) {
              int is_qual = 0;
              if (inner[k].kind == CDD_TOKEN_IDENTIFIER) {
                if ((inner[k].length == 5 &&
                     memcmp(inner[k].start, "const", 5) == 0) ||
                    (inner[k].length == 8 &&
                     memcmp(inner[k].start, "volatile", 8) == 0) ||
                    (inner[k].length == 8 &&
                     memcmp(inner[k].start, "restrict", 8) == 0)) {
                  is_qual = 1;
                }
              }
              if (is_unqual && is_qual) {
                continue;
              }
              if (has_matching_rbracket && k >= first_lbracket) {
                memcpy(ap, inner[k].start, inner[k].length);
                ap += inner[k].length;
              } else {
                if (bp != base && inner[k].kind != CDD_TOKEN_STAR) {
                  *bp++ = ' ';
                }
                memcpy(bp, inner[k].start, inner[k].length);
                bp += inner[k].length;
              }
            }
            *bp++ = ' ';
            *bp = '\0';
            *ap = '\0';
          }

          if (has_matching_rbracket) {
            char snip[1280];
            int cur_arr_idx = ctx_p->typeof_arr_idx++;
            CDD_SNPRINTF(snip, sizeof(snip),
                         "typedef %s__cdd_typeof_arr_%d%s; "
                         "__cdd_typeof_arr_%d ",
                         base, cur_arr_idx, arr_dims, cur_arr_idx);
            rc = gnu_splice_snippet_at(tree, &owning_node, child_idx,
                                       (rparen_idx - i) + 1, snip);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            rc = gnu_splice_snippet_at(tree, &owning_node, child_idx,
                                       (rparen_idx - i) + 1, base);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        for (k = i; k <= rparen_idx; k++) {
          tree->base_tokens->tokens[k].kind = CDD_TOKEN_OTHER;
        }
        *io_i = rparen_idx;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Resolves a GNU `__auto_type` specifier at `i` in `tree->base_tokens`.
 */
NO_DISCARD cdd_c_error_t gnu_types_handle_auto_type_tok(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *ctx_p, size_t i) {
  cdd_token_t *tok = &tree->base_tokens->tokens[i];
  cdd_c_error_t rc;
  size_t child_idx;
  cdd_cst_node_t *owning_node = NULL;
  rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
  if (rc != CDD_C_SUCCESS)
    return rc;
  {
    /* __auto_type inference: search forward for = and infer full RHS */
    size_t j;
    char auto_buf[256];
    char snip[280];
    const char *inferred = "int";
    auto_buf[0] = '\0';
    for (j = i + 1; j < tree->base_tokens->size &&
                    tree->base_tokens->tokens[j].kind != CDD_TOKEN_SEMICOLON;
         j++) {
      if (tree->base_tokens->tokens[j].kind == CDD_TOKEN_ASSIGN) {
        size_t rhs_end = j + 1;
        int d = 0;
        while (rhs_end < tree->base_tokens->size) {
          enum cdd_token_kind_t rk = tree->base_tokens->tokens[rhs_end].kind;
          if (rk == CDD_TOKEN_LPAREN || rk == CDD_TOKEN_LBRACKET ||
              rk == CDD_TOKEN_LBRACE)
            d++;
          else if (rk == CDD_TOKEN_RPAREN || rk == CDD_TOKEN_RBRACKET ||
                   rk == CDD_TOKEN_RBRACE) {
            if (d == 0)
              break;
            d--;
          } else if (d == 0 &&
                     (rk == CDD_TOKEN_SEMICOLON || rk == CDD_TOKEN_COMMA)) {
            break;
          }
          rhs_end++;
        }
        if (rhs_end > j + 1) {
          int is_tn = 0;
          int ev_ok = 0;
          rc = gnu_opt_eval_type_scoped(
              ctx_p, owning_node, &tree->base_tokens->tokens[j + 1],
              rhs_end - (j + 1), CDD_CST_TYPE_MODE_RVALUE, auto_buf,
              sizeof(auto_buf), &is_tn, &ev_ok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (ev_ok && !is_tn) {
            inferred = auto_buf;
          }
        }
        break;
      }
    }
    CDD_SNPRINTF(snip, sizeof(snip), "%s ", inferred);
    rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 1, snip);
    if (rc != CDD_C_SUCCESS)
      return rc;
    tok->kind = CDD_TOKEN_OTHER;
  }
  return CDD_C_SUCCESS;
}
