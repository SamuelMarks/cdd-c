/**
 * @file c_lowering_legacy.c
 * @brief Legacy MSVC (2005-2017) and strict ISO C89 dialect coordinator passes.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_legacy_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_legacy.c`. */
#define C_LOW_FILE_SALT 0x20000
#endif

/**
 * @brief Converts `// ...` `TRIVIA_LINE_COMMENT` nodes attached to `tok` into
 * C89 `TRIVIA_BLOCK_COMMENT` nodes for strict `-Za` / ISO C89 mode.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tr_head Head of trivia list.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_convert_line_comments_list(cdd_cst_tree_t *tree, cdd_trivia_t *tr_head) {
  cdd_trivia_t *tr = tr_head;
  while (tr) {
    if (tr->kind == TRIVIA_LINE_COMMENT) {
      size_t body_len = tr->length - 2;
      char *cbuf = NULL;
      size_t k, w = 0;
      const char *pooled = NULL;
      cdd_c_error_t rc;
      while (body_len > 0 && tr->start[2 + body_len - 1] == '\r') {
        body_len--;
      }
      rc = gnu_malloc(body_len * 2 + 8, (void **)&cbuf);
      if (rc != CDD_C_SUCCESS)
        return rc;
      cbuf[w++] = '/';
      cbuf[w++] = '*';
      for (k = 0; k < body_len; k++) {
        char ch = (char)tr->start[2 + k];
        cbuf[w++] = ch;
        if (ch == '*' && k + 1 < body_len && tr->start[2 + k + 1] == '/')
          cbuf[w++] = ' ';
      }
      cbuf[w++] = ' ';
      cbuf[w++] = '*';
      cbuf[w++] = '/';
      cbuf[w] = '\0';
      rc = cdd_pool_string_safe(tree, cbuf, &pooled);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(cbuf);
        return rc;
      }
      C_CDD_FREE(cbuf);
      tr->kind = TRIVIA_BLOCK_COMMENT;
      tr->start = (const uint8_t *)pooled;
      tr->length = w;
    }
    tr = tr->next;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Walks CST nodes converting `//` line comments in token trivia to C89
 * block comments.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] node Current CST node.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_convert_node_comments(cdd_cst_tree_t *tree, cdd_cst_node_t *node) {
  size_t i;
  cdd_c_error_t rc;
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      rc = c_low_convert_line_comments_list(
          tree, node->children[i].val.token->leading_trivia);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_convert_line_comments_list(
          tree, node->children[i].val.token->trailing_trivia);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      rc = c_low_convert_node_comments(tree, node->children[i].val.node);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites C99 `%z*`, `%t*`, `%j*`, and `%ll*` printf/scanf format
 * specifiers inside string literal `tok` to Legacy MSVC `%I*` / `%I64*`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok String literal token.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_rewrite_msvc_format_str(cdd_cst_tree_t *tree, cdd_token_t *tok) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t j = 0;
  char *out = NULL;
  size_t w = 0;
  int changed = 0;
  const char *pooled = NULL;
  cdd_c_error_t rc;

  if (len < 4 || memchr(s, '%', len) == NULL)
    return CDD_C_SUCCESS;

  rc = gnu_malloc(len * 2 + 16, (void **)&out);
  if (rc != CDD_C_SUCCESS)
    return rc;

  while (j < len) {
    if (s[j] == '\\' && j + 1 < len) {
      out[w++] = s[j++];
      out[w++] = s[j++];
      continue;
    }
    if (s[j] != '%') {
      out[w++] = s[j++];
      continue;
    }
    if (j + 1 < len && s[j + 1] == '%') {
      out[w++] = '%';
      out[w++] = '%';
      j += 2;
      continue;
    }
    /* Copy `%` + flags/width/precision */
    out[w++] = s[j++];
    while (j < len && (s[j] == '-' || s[j] == '+' || s[j] == ' ' ||
                       s[j] == '#' || s[j] == '0' || s[j] == '*' ||
                       s[j] == '.' || (s[j] >= '1' && s[j] <= '9'))) {
      out[w++] = s[j++];
    }
    if (j + 1 < len && (s[j] == 'z' || s[j] == 't') &&
        (s[j + 1] == 'u' || s[j + 1] == 'd' || s[j + 1] == 'i' ||
         s[j + 1] == 'x' || s[j + 1] == 'X' || s[j + 1] == 'o')) {
      out[w++] = 'I';
      out[w++] = (s[j + 1] == 'i') ? 'd' : s[j + 1];
      j += 2;
      changed = 1;
    } else if (j + 2 < len && s[j] == 'l' && s[j + 1] == 'l' &&
               (s[j + 2] == 'd' || s[j + 2] == 'i' || s[j + 2] == 'u' ||
                s[j + 2] == 'x' || s[j + 2] == 'X' || s[j + 2] == 'o')) {
      out[w++] = 'I';
      out[w++] = '6';
      out[w++] = '4';
      out[w++] = (s[j + 2] == 'i') ? 'd' : s[j + 2];
      j += 3;
      changed = 1;
    } else if (j + 1 < len && s[j] == 'j' &&
               (s[j + 1] == 'd' || s[j + 1] == 'i' || s[j + 1] == 'u' ||
                s[j + 1] == 'x' || s[j + 1] == 'X')) {
      out[w++] = 'I';
      out[w++] = '6';
      out[w++] = '4';
      out[w++] = (s[j + 1] == 'i') ? 'd' : s[j + 1];
      j += 2;
      changed = 1;
    }
  }
  out[w] = '\0';

  if (!changed) {
    C_CDD_FREE(out);
    return CDD_C_SUCCESS;
  }
  rc = cdd_pool_string_safe(tree, out, &pooled);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(out);
    return rc;
  }
  C_CDD_FREE(out);
  return replace_token_with_text(tree, tok, CDD_TOKEN_STRING, pooled, w);
}

/**
 * @brief Rewrites whole-word `_Bool` tokens inside a `#define` directive's
 * replacement body (e.g. `#define bool _Bool` in `dash/src/system.h:193`) to
 * `unsigned char` on C89 profiles while preserving macro names, signatures,
 * string/char literals, and comments.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] tok Preprocessor `#define` token.
 * @param[in,out] io_mutated Set to 1 if `tok` was rewritten.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_rewrite_preproc_define_bool_kw(
    cdd_cst_tree_t *tree, cdd_token_t *tok, int *io_mutated) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 0;
  int has_cand = 0;
  int changed = 0;
  struct c_low_strbuf_t sb;
  const char *pooled = NULL;
  cdd_c_error_t rc;

  for (p = 0; p + 5 <= len; p++) {
    if (memcmp(s + p, "_Bool", 5) == 0) {
      has_cand = 1;
      break;
    }
  }
  if (!has_cand)
    return CDD_C_SUCCESS;

  memset(&sb, 0, sizeof(sb));
  rc = c_low_skip_hspace(s, 1, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_skip_hspace(s, p + 6, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (p < len && C_LOW_IS_ID_CHAR(s[p]))
    p++;
  if (p < len && s[p] == '(') {
    int pd = 1;
    p++;
    while (p < len && pd > 0) {
      pd += (s[p] == '(') - (s[p] == ')');
      p++;
    }
  }
  rc = c_low_sb_append_len(&sb, s, p);
  if (rc != CDD_C_SUCCESS)
    goto fail;

  while (p < len) {
    if (s[p] == '"' || s[p] == '\'') {
      size_t qs = p;
      rc = c_low_scan_quoted(s, p, len, &p);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      rc = c_low_sb_append_len(&sb, s + qs, p - qs);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      continue;
    }
    if (p + 1 < len && s[p] == '/' && (s[p + 1] == '*' || s[p + 1] == '/')) {
      size_t cs = p;
      if (s[p + 1] == '/') {
        p = len;
      } else {
        p += 2;
        while (p + 1 < len && !(s[p] == '*' && s[p + 1] == '/'))
          p++;
        p = (p + 1 < len) ? (p + 2) : len;
      }
      rc = c_low_sb_append_len(&sb, s + cs, p - cs);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      continue;
    }
    if (C_LOW_IS_ID_START(s[p])) {
      size_t ws = p++;
      while (p < len && C_LOW_IS_ID_CHAR(s[p]))
        p++;
      if (p - ws == 5 && memcmp(s + ws, "_Bool", 5) == 0) {
        rc = c_low_sb_append(&sb, "unsigned char");
        if (rc != CDD_C_SUCCESS)
          goto fail;
        changed = 1;
      } else {
        rc = c_low_sb_append_len(&sb, s + ws, p - ws);
        if (rc != CDD_C_SUCCESS)
          goto fail;
      }
      continue;
    }
    rc = c_low_sb_append_len(&sb, s + p, 1);
    if (rc != CDD_C_SUCCESS)
      goto fail;
    p++;
  }

  if (changed) {
    rc = cdd_pool_string_safe(tree, sb.data, &pooled);
    if (rc != CDD_C_SUCCESS)
      goto fail;
    rc = replace_token_with_text(tree, tok, tok->kind, pooled, sb.len);
    if (rc != CDD_C_SUCCESS)
      goto fail;
    *io_mutated = 1;
  }
fail:;
  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
}

/**
 * @brief Lowers Legacy MSVC / C89 keywords (`inline`, `__func__`, `_Alignas`,
 * `_Alignof`, `_Noreturn`, `_Static_assert`), `< 1400` `UI64`/`I64` suffixes,
 * `//` comments, and `%zu`/`%lld` format specifiers.
 *
 * @param[in,out] ctx Lowering context.
 * @param[out] out_mutated Set to 1 if multi-token constructs (`_Static_assert`)
 * were synthesized and require re-parse before declaration hoisting.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_lower_legacy_dialect(struct c_lowering_ctx_t *ctx, int *out_mutated) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  int brace_d = 0;
  int agg_stack[32];
  char cur_fn[128];
  int legacy_fmt =
      (ctx->config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY &&
       (ctx->config->msvc_ver == 0 || ctx->config->msvc_ver < 1900));
  int legacy_i64_sfx =
      (ctx->config->msvc_ver > 0 && ctx->config->msvc_ver < 1400);
  cdd_c_error_t rc;

  *out_mutated = 0;
  cur_fn[0] = '\0';
  memset(agg_stack, 0, sizeof(agg_stack));

  rc = c_low_convert_node_comments(tree, tree->root);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    if (t->kind == CDD_TOKEN_LBRACE) {
      int is_agg = 0;
      rc = c_low_lbrace_is_agg(tree->base_tokens->tokens, i, 0, NULL, &is_agg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      agg_stack[brace_d & 31] = is_agg;
      if (brace_d == 0 && i >= 2 &&
          tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_RPAREN) {
        int pd = 0;
        size_t back = i;
        while (back > 0) {
          back--;
          if (tree->base_tokens->tokens[back].kind == CDD_TOKEN_RPAREN)
            pd++;
          else if (tree->base_tokens->tokens[back].kind == CDD_TOKEN_LPAREN) {
            pd--;
            if (pd == 0) {
              if (back > 0 && tree->base_tokens->tokens[back - 1].kind ==
                                  CDD_TOKEN_IDENTIFIER) {
                size_t fl = tree->base_tokens->tokens[back - 1].length < 127
                                ? tree->base_tokens->tokens[back - 1].length
                                : 127;
                memcpy(cur_fn, tree->base_tokens->tokens[back - 1].start, fl);
                cur_fn[fl] = '\0';
              }
              break;
            }
          }
        }
      }
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      if (brace_d == 0)
        cur_fn[0] = '\0';
      continue;
    }

    if (t->kind == CDD_TOKEN_PREPROC_DEFINE) {
      rc = c_low_rewrite_preproc_define_bool_kw(tree, t, out_mutated);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }

    if (legacy_fmt && t->kind == CDD_TOKEN_STRING) {
      rc = c_low_rewrite_msvc_format_str(tree, t);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }

    if (legacy_i64_sfx && t->kind == CDD_TOKEN_NUMBER && t->length >= 3) {
      const char *ns = (const char *)t->start;
      size_t nl = t->length;
      char nbuf[128];
      const char *pn = NULL;
      nbuf[0] = '\0';
      if (nl >= 4 && (memcmp(ns + nl - 3, "ULL", 3) == 0 ||
                      memcmp(ns + nl - 3, "ull", 3) == 0 ||
                      memcmp(ns + nl - 3, "uLL", 3) == 0 ||
                      memcmp(ns + nl - 3, "Ull", 3) == 0)) {
        CDD_SNPRINTF(nbuf, sizeof(nbuf), "%.*sUI64", (int)(nl - 3), ns);
      } else if (memcmp(ns + nl - 2, "LL", 2) == 0 ||
                 memcmp(ns + nl - 2, "ll", 2) == 0) {
        CDD_SNPRINTF(nbuf, sizeof(nbuf), "%.*sI64", (int)(nl - 2), ns);
      }
      if (nbuf[0] != '\0') {
        rc = cdd_pool_string_safe(tree, nbuf, &pn);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, t, CDD_TOKEN_NUMBER, pn, strlen(pn));
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }
    }

    if (t->kind == CDD_TOKEN_IDENTIFIER) {
      if ((t->length == 6 && memcmp(t->start, "inline", 6) == 0) ||
          (t->length == 10 && memcmp(t->start, "__inline__", 10) == 0)) {
        const char *inl = (ctx->is_msvc || ctx->config->target_profile ==
                                               CDD_TARGET_PROFILE_WATCOM)
                              ? "__inline"
                              : "";
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, inl,
                                     strlen(inl));
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (t->length == 8 && memcmp(t->start, "__func__", 8) == 0) {
        char fstr[160];
        const char *pf = NULL;
        CDD_SNPRINTF(fstr, sizeof(fstr), "\"%s\"",
                     cur_fn[0] != '\0' ? cur_fn : "");
        rc = cdd_pool_string_safe(tree, fstr, &pf);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, t, CDD_TOKEN_STRING, pf, strlen(pf));
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (t->length == 5 && memcmp(t->start, "_Bool", 5) == 0) {
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                     "unsigned char", 13);
        if (rc != CDD_C_SUCCESS)
          return rc;
        *out_mutated = 1;
      } else if (t->length == 9 && memcmp(t->start, "_Noreturn", 9) == 0) {
        const char *nr = ctx->is_msvc ? "__declspec(noreturn)" : "";
        rc = c_low_apply_noreturn_span(ctx, i, i, nr);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (t->length == 8 && memcmp(t->start, "_Alignas", 8) == 0 &&
                 i + 3 < tree->base_tokens->size &&
                 tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t rp = i + 2;
        int pd = 1;
        while (rp < tree->base_tokens->size) {
          if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_RPAREN) {
            pd--;
            if (pd == 0)
              break;
          }
          rp++;
        }
        if (rp < tree->base_tokens->size) {
          if (ctx->is_msvc) {
            char al_s[64], dspec[128];
            rc = c_low_slice_text(tree->base_tokens->tokens, i + 2, rp, al_s,
                                  sizeof(al_s));
            if (rc != CDD_C_SUCCESS)
              return rc;
            CDD_SNPRINTF(dspec, sizeof(dspec), "__declspec(align(%s))", al_s);
            rc = c_low_replace_span(tree, i, rp, dspec);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            rc = c_low_replace_span(tree, i, rp, "");
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          i = rp;
        }
      } else if (t->length == 8 && memcmp(t->start, "_Alignof", 8) == 0 &&
                 i + 3 < tree->base_tokens->size &&
                 tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t rp = i + 2;
        int pd = 1;
        while (rp < tree->base_tokens->size) {
          if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_RPAREN) {
            pd--;
            if (pd == 0)
              break;
          }
          rp++;
        }
        if (rp < tree->base_tokens->size) {
          char ty_a[128], arepl[256];
          rc = c_low_slice_text(tree->base_tokens->tokens, i + 2, rp, ty_a,
                                sizeof(ty_a));
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (ctx->is_msvc) {
            CDD_SNPRINTF(arepl, sizeof(arepl), "__alignof(%s)", ty_a);
          } else {
            CDD_SNPRINTF(arepl, sizeof(arepl),
                         "((size_t)&(((struct { char _c; %s _x; } *)0)->_x))",
                         ty_a);
          }
          rc = c_low_replace_span(tree, i, rp, arepl);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rp;
        }
      } else if (((t->length == 14 &&
                   memcmp(t->start, "_Static_assert", 14) == 0) ||
                  (t->length == 13 &&
                   memcmp(t->start, "static_assert", 13) == 0)) &&
                 i + 3 < tree->base_tokens->size &&
                 tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t rp = i + 2;
        size_t comma0 = 0;
        int pd = 1;
        while (rp < tree->base_tokens->size) {
          if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_RPAREN) {
            pd--;
            if (pd == 0)
              break;
          } else if (pd == 1 && comma0 == 0 &&
                     tree->base_tokens->tokens[rp].kind == CDD_TOKEN_COMMA) {
            comma0 = rp;
          }
          rp++;
        }
        if (rp < tree->base_tokens->size) {
          char *cond_dup = NULL;
          struct c_low_strbuf_t sa_sb;
          int in_agg = (brace_d > 0 && agg_stack[(brace_d - 1) & 31]);
          size_t c_end = comma0 ? comma0 : rp;
          rc = c_low_slice_text_dup(tree->base_tokens->tokens, i + 2, c_end,
                                    &cond_dup);
          if (rc != CDD_C_SUCCESS)
            return rc;
          memset(&sa_sb, 0, sizeof(sa_sb));
          rc = c_low_sb_append(&sa_sb, in_agg ? "unsigned int __cdd_sa_"
                                              : "typedef char __cdd_sa_");
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(cond_dup);
            return cdd_c_keep_err(rc, c_low_sb_free(&sa_sb));
          }
          rc = c_low_sb_append_int(&sa_sb, ++ctx->sa_idx);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(cond_dup);
            return cdd_c_keep_err(rc, c_low_sb_free(&sa_sb));
          }
          rc = c_low_sb_append_n(&sa_sb, 3, in_agg ? " : ((" : "[(", cond_dup,
                                 in_agg ? ") ? 1 : -1)" : ") ? 1 : -1]");
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(cond_dup);
            return cdd_c_keep_err(rc, c_low_sb_free(&sa_sb));
          }
          C_CDD_FREE(cond_dup);
          rc = c_low_replace_span(tree, i, rp, sa_sb.data);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sa_sb));
          }
          rc = c_low_sb_free(&sa_sb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          *out_mutated = 1;
          i = rp;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether every declaration and call site of `fn_tok` in the TU
 * and `-I` headers takes 0 arguments (`()` or `(void)`).
 *
 * @param[in] ctx Lowering context.
 * @param[in] toks Base token array.
 * @param[in] n Token count.
 * @param[in] fn_tok Function identifier token.
 * @param[out] out_zero Set to 1 if all sites take 0 arguments, 0 otherwise.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_fn_all_sites_zero_arg(
    const struct c_lowering_ctx_t *ctx, const cdd_token_t *toks, size_t n,
    const cdd_token_t *fn_tok, int *out_zero);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_fn_all_sites_zero_arg`. */
#define c_low_fn_all_sites_zero_arg(ctx, toks, n, fn_tok, out_zero)            \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_fn_all_sites_zero_arg((ctx), (toks), (n), (fn_tok), (out_zero)))
#endif

/* Checks whether every declaration and call site of `fn_tok` takes 0 args. */
static NO_DISCARD cdd_c_error_t(c_low_fn_all_sites_zero_arg)(
    const struct c_lowering_ctx_t *ctx, const cdd_token_t *toks, size_t n,
    const cdd_token_t *fn_tok, int *out_zero) {
  const cdd_cst_symbol_t *fsym;
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_zero = 0;
  for (fsym = ctx->sem_env->global_scope->symbols; fsym; fsym = fsym->next) {
    if (fsym->kind == CDD_CST_SYMBOL_FUNCTION &&
        strlen(fsym->name) == fn_tok->length &&
        memcmp(fsym->name, fn_tok->start, fn_tok->length) == 0 &&
        fsym->fields != NULL) {
      return CDD_C_SUCCESS;
    }
  }

  for (k = 0; k < n; k++) {
    size_t pk = 0, lp = 0, a1 = 0;
    if (toks[k].kind != CDD_TOKEN_IDENTIFIER ||
        toks[k].length != fn_tok->length ||
        memcmp(toks[k].start, fn_tok->start, fn_tok->length) != 0) {
      continue;
    }
    rc = c_low_prev_nz(toks, k, &pk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pk > 0 && ((int)(toks[pk - 1].kind == CDD_TOKEN_DOT) |
                   (int)(toks[pk - 1].kind == CDD_TOKEN_ARROW))) {
      continue;
    }
    rc = c_low_next_nz(toks, k + 1, n, &lp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (lp >= n || toks[lp].kind != CDD_TOKEN_LPAREN)
      continue;
    rc = c_low_next_nz(toks, lp + 1, n, &a1);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (a1 < n && toks[a1].kind != CDD_TOKEN_RPAREN) {
      size_t a2 = 0;
      if (!(toks[a1].length == 4 && memcmp(toks[a1].start, "void", 4) == 0))
        return CDD_C_SUCCESS;
      rc = c_low_next_nz(toks, a1 + 1, n, &a2);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (a2 >= n || toks[a2].kind != CDD_TOKEN_RPAREN)
        return CDD_C_SUCCESS;
    }
  }
  *out_zero = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Determines whether `main` body `toks[lb..rb]` omits a terminal
 * unconditional `return ...;` statement, and whether its final statement is a
 * `noreturn` call (`exit`, `_exit`, `_Exit`, `abort`, or
 * `__declspec(noreturn)`).
 *
 * @param[in] toks Base token array.
 * @param[in] lb Index of opening `{` of `main`.
 * @param[in] rb Index of closing `}` of `main`.
 * @param[out] out_needs Set to 1 if explicit `return 0;` is needed.
 * @param[out] out_noret Set to 1 if final statement is a `noreturn` call.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_main_needs_return0(const cdd_token_t *toks, size_t lb, size_t rb,
                         int *out_needs, int *out_noret) {
  size_t last_i = rb;
  size_t k, st = 0;
  int pd = 0;
  cdd_c_error_t rc;

  *out_needs = 1;
  *out_noret = 0;
  while (last_i > lb + 1) {
    int is_pp = 0;
    last_i--;
    if (toks[last_i].length == 0)
      continue;
    rc = c_low_is_pp_tok(&toks[last_i], &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_pp)
      break;
  }
  if (toks[last_i].length == 0 || toks[last_i].kind != CDD_TOKEN_SEMICOLON) {
    return CDD_C_SUCCESS;
  }

  k = last_i;
  while (k > lb + 1) {
    const cdd_token_t *pt = &toks[k - 1];
    int is_pp = 0;
    if (pt->length == 0) {
      k--;
      continue;
    }
    rc = c_low_is_pp_tok(pt, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp) {
      k--;
      continue;
    }
    if (pd == 0 && ((int)(pt->kind == CDD_TOKEN_SEMICOLON) |
                    (int)(pt->kind == CDD_TOKEN_LBRACE) |
                    (int)(pt->kind == CDD_TOKEN_RBRACE))) {
      break;
    }
    pd -= C_LOW_TOK_NEST_DELTA(pt->kind);
    k--;
  }

  st = k;
  for (;;) {
    size_t nx = 0;
    rc = c_low_next_code_tok(toks, st, last_i, &st);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (st >= last_i || toks[st].kind != CDD_TOKEN_IDENTIFIER)
      break;
    rc = c_low_next_code_tok(toks, st + 1, last_i, &nx);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (nx < last_i && toks[nx].kind == CDD_TOKEN_COLON) {
      st = nx + 1;
      continue;
    }
    break;
  }

  if (st < last_i && toks[st].kind == CDD_TOKEN_KEYWORD_RETURN) {
    *out_needs = 0;
    return CDD_C_SUCCESS;
  }
  if (st < last_i && toks[st].kind == CDD_TOKEN_IDENTIFIER) {
    static const char *const k_nr_std[] = {"exit", "_exit", "_Exit", "abort"};
    const cdd_token_t *ct = &toks[st];
    size_t clp = 0, ni, dk;
    rc = c_low_next_nz(toks, st + 1, last_i, &clp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (clp < last_i && toks[clp].kind == CDD_TOKEN_LPAREN) {
      for (ni = 0; ni < sizeof(k_nr_std) / sizeof(k_nr_std[0]); ni++) {
        size_t nl = strlen(k_nr_std[ni]);
        if (ct->length == nl && memcmp(ct->start, k_nr_std[ni], nl) == 0) {
          *out_noret = 1;
          return CDD_C_SUCCESS;
        }
      }
      for (dk = 0; dk < lb; dk++) {
        int has_nr = 0;
        if (toks[dk].length == 0)
          continue;
        rc = c_low_tok_starts_with(&toks[dk], "__declspec(noreturn)", &has_nr);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (has_nr) {
          size_t fk = dk + 1;
          while (toks[fk].kind != CDD_TOKEN_SEMICOLON &&
                 toks[fk].kind != CDD_TOKEN_LBRACE) {
            if (toks[fk].kind == CDD_TOKEN_IDENTIFIER &&
                toks[fk].length == ct->length &&
                memcmp(toks[fk].start, ct->start, ct->length) == 0) {
              *out_noret = 1;
              return CDD_C_SUCCESS;
            }
            fk++;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Performs C89 `va_copy` shim synthesis, 0-argument non-prototype `f()`
 * -> `f(void)` normalization, and explicit `return 0;` insertion at the end of
 * `main` when omitted.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_lower_c89_vacopy_proto_and_main(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  size_t i;
  int brace_d = 0;
  int paren_d = 0;
  int next_is_top = 1;
  size_t top_decl_start = 0;
  int saw_va_copy_def = 0;
  int emitted_va_copy = 0;
  int saw_eq_top = 0;
  int stmt_has_spec = 0;
  int stmt_has_typedef = 0;
  int stmt_has_extern = 0;
  int stmt_has_void = 0;
  cdd_c_error_t rc;

  for (i = 0; i < n; i++) {
    cdd_token_t *t = &toks[i];
    enum cdd_token_kind_t tk = t->kind;
    int is_pp = 0;
    if (t->length == 0)
      continue;
    if (tk == CDD_TOKEN_PREPROC_DEFINE) {
      const char *s = (const char *)t->start;
      size_t len = t->length, p = 0;
      int is_vc = 0;
      rc = c_low_skip_hspace(s, 1, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_skip_hspace(s, p + 6, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_has_word_at(s, len, p, "va_copy", &is_vc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_vc)
        saw_va_copy_def = 1;
      continue;
    }
    rc = c_low_is_pp_tok(t, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp)
      continue;

    if (brace_d == 0 && next_is_top) {
      top_decl_start = i;
      next_is_top = 0;
    }

    if (tk == CDD_TOKEN_LBRACE) {
      brace_d++;
      stmt_has_spec = 0;
      stmt_has_typedef = 0;
      stmt_has_extern = 0;
      stmt_has_void = 0;
      continue;
    }
    if (tk == CDD_TOKEN_RBRACE) {
      brace_d -= (brace_d > 0);
      if (brace_d == 0 && !saw_eq_top)
        next_is_top = 1;
      stmt_has_spec = 0;
      stmt_has_typedef = 0;
      stmt_has_extern = 0;
      stmt_has_void = 0;
      continue;
    }
    if (tk == CDD_TOKEN_SEMICOLON && paren_d == 0) {
      if (brace_d == 0) {
        next_is_top = 1;
        saw_eq_top = 0;
      }
      stmt_has_spec = 0;
      stmt_has_typedef = 0;
      stmt_has_extern = 0;
      stmt_has_void = 0;
      continue;
    }
    if (brace_d == 0 && paren_d == 0 && tk == CDD_TOKEN_ASSIGN) {
      saw_eq_top = 1;
      continue;
    }
    if (tk == CDD_TOKEN_LPAREN) {
      paren_d++;
      continue;
    }
    if (tk == CDD_TOKEN_RPAREN) {
      paren_d -= (paren_d > 0);
      continue;
    }

    if (!saw_va_copy_def && !emitted_va_copy && brace_d > 0 &&
        tk == CDD_TOKEN_IDENTIFIER && t->length == 7 &&
        memcmp(t->start, "va_copy", 7) == 0) {
      size_t lp_v = 0;
      rc = c_low_next_nz(toks, i + 1, n, &lp_v);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (lp_v < n && toks[lp_v].kind == CDD_TOKEN_LPAREN) {
        static const char k_va_copy_shim[] =
            "#ifndef va_copy\n"
            "#if defined(__GNUC__) || defined(__clang__)\n"
            "#define va_copy(d, s) __builtin_va_copy((d), (s))\n"
            "#else\n"
            "#define va_copy(d, s) ((d) = (s))\n"
            "#endif\n"
            "#endif\n";
        rc = c_low_prepend_tok(tree, &toks[top_decl_start], k_va_copy_shim);
        if (rc != CDD_C_SUCCESS)
          return rc;
        emitted_va_copy = 1;
      }
    }

    if (paren_d == 0 && (brace_d > 0 || !saw_eq_top)) {
      if (tk == CDD_TOKEN_IDENTIFIER) {
        size_t lp = 0;
        rc = c_low_next_nz(toks, i + 1, n, &lp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (lp < n && toks[lp].kind == CDD_TOKEN_LPAREN) {
          int is_main_id = (brace_d == 0 && t->length == 4 &&
                            memcmp(t->start, "main", 4) == 0);
          size_t rp_empty = 0;
          rc = c_low_next_nz(toks, lp + 1, n, &rp_empty);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!stmt_has_typedef &&
              ((brace_d == 0) ? (stmt_has_spec || is_main_id)
                              : stmt_has_extern) &&
              rp_empty < n && toks[rp_empty].kind == CDD_TOKEN_RPAREN) {
            size_t af = 0;
            rc = c_low_next_code_tok(toks, rp_empty + 1, n, &af);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (af < n && ((int)(toks[af].kind == CDD_TOKEN_SEMICOLON) |
                           (int)(toks[af].kind == CDD_TOKEN_COMMA) |
                           (int)(toks[af].kind == CDD_TOKEN_LBRACE))) {
              int ok_zero = 0;
              rc = c_low_fn_all_sites_zero_arg(ctx, toks, n, t, &ok_zero);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (ok_zero) {
                rc = c_low_prepend_tok(tree, &toks[rp_empty], "void");
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
          }
          if (is_main_id && !stmt_has_void && !stmt_has_typedef) {
            size_t rp_m = 0, lb_m = 0;
            rc = c_low_find_matching_delim(toks, lp, n, &rp_m);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (rp_m < n) {
              rc = c_low_next_code_tok(toks, rp_m + 1, n, &lb_m);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (lb_m < n && toks[lb_m].kind == CDD_TOKEN_LBRACE) {
                size_t rb_m = n;
                rc = c_low_find_matching_rbrace(toks, lb_m, n, &rb_m);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (rb_m < n) {
                  int needs_r0 = 0, after_nr = 0;
                  rc = c_low_main_needs_return0(toks, lb_m, rb_m, &needs_r0,
                                                &after_nr);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (needs_r0) {
                    const char *r0_s =
                        (after_nr && ctx->is_msvc)
                            ? "\n#if !defined(_MSC_VER)\n  return 0;\n#endif\n"
                            : " return 0;";
                    rc = c_low_prepend_tok(tree, &toks[rb_m], r0_s);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                }
              }
            }
          }
          continue;
        }
        if (t->length == 7 && memcmp(t->start, "typedef", 7) == 0)
          stmt_has_typedef = 1;
        else if (t->length == 6 && memcmp(t->start, "extern", 6) == 0)
          stmt_has_extern = 1;
        else if (t->length == 4 && memcmp(t->start, "void", 4) == 0)
          stmt_has_void = 1;
        stmt_has_spec = 1;
      } else if ((int)(tk == CDD_TOKEN_KEYWORD_INT) |
                 (int)(tk == CDD_TOKEN_KEYWORD_STRUCT) |
                 (int)(tk == CDD_TOKEN_STAR)) {
        stmt_has_spec = 1;
        if (tk == CDD_TOKEN_STAR)
          stmt_has_void = 0;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Executes Phase 3.2 Legacy MSVC / C89 lowering passes.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t c_lower_legacy_passes(struct c_lowering_ctx_t *ctx) {
  int mut_cl = 0;
  int mut_di = 0;
  int split_di = 0;
  int mut_ld = 0;
  cdd_c_error_t rc;
  rc = c_lower_anon_aggregates(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  do {
    mut_cl = 0;
    rc = c_lower_compound_literals(ctx, &mut_cl);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (mut_cl) {
      rc = cdd_cst_reparse_in_place(ctx->tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_refresh_anon_sem_env(ctx);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  } while (mut_cl);
  do {
    int cur_mut = 0;
    split_di = 0;
    rc = c_lower_designated_inits(ctx, &cur_mut, &split_di);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (cur_mut)
      mut_di = 1;
    if (split_di) {
      rc = cdd_cst_reparse_in_place(ctx->tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_refresh_anon_sem_env(ctx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      mut_di = 0;
    }
  } while (split_di);
  if (mut_di) {
    rc = cdd_cst_reparse_in_place(ctx->tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_refresh_anon_sem_env(ctx);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  rc = c_lower_legacy_dialect(ctx, &mut_ld);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (ctx->is_msvc) {
    rc = c_lower_msvc_stack_fam(ctx, &mut_ld);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (mut_ld) {
    rc = cdd_cst_reparse_in_place(ctx->tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_refresh_anon_sem_env(ctx);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  rc = c_lower_c89_vacopy_proto_and_main(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return c_lower_mixed_decls_and_for(ctx);
}

/*
 * @brief Lowers C99/C11/C23 language features according to target profile.
 *
 * @param[in,out] tree The CST tree to lower.
 * @param[in] config Optional configuration specifying dialect/MSVC profile.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t cdd_transform_c_lowering(cdd_cst_tree_t *tree,
                                       const cdd_transform_config_t *config) {
  struct c_lowering_ctx_t ctx;
  cdd_c_error_t rc;

  if (!tree || !tree->root)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (config && config->msvc_ver < 0)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (!tree->base_tokens || tree->base_tokens->size == 0)
    return CDD_C_SUCCESS;

  memset(&ctx, 0, sizeof(ctx));
  ctx.tree = tree;
  ctx.config = config;

  if (config) {
    if (config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
        config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN ||
        config->msvc_ver > 0) {
      ctx.is_msvc = 1;
    }
    if (config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
        config->target_profile == CDD_TARGET_PROFILE_WATCOM ||
        config->target_profile == CDD_TARGET_PROFILE_ISO_C89 ||
        config->target_c89) {
      ctx.is_legacy_c89 = 1;
    }
    if (!ctx.is_msvc && ctx.is_legacy_c89) {
      ctx.is_iso_c89 = 1;
    }
  }

  rc = cdd_cst_build_semantic_info_ex(
      tree, config ? config->include_dirs : NULL,
      config ? config->num_include_dirs : 0, &ctx.sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = c_lower_modern_passes(&ctx);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  if (ctx.is_legacy_c89) {
    rc = c_lower_legacy_passes(&ctx);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  } else if (ctx.is_msvc) {
    int unused_mut = 0;
    int unused_split = 0;
    if (ctx.config->target_c99) {
      rc = c_lower_anon_aggregates(&ctx);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    rc = c_lower_designated_inits(&ctx, &unused_mut, &unused_split);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_lower_msvc_stack_fam(&ctx, &unused_mut);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (ctx.is_msvc || ctx.is_legacy_c89) {
    rc = c_lower_const_zero_dce(&ctx);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

cleanup:;
  return cdd_c_keep_err(rc, cdd_cst_scope_env_free(ctx.sem_env));
}
