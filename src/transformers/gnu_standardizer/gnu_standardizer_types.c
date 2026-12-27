/**
 * @file gnu_standardizer_types.c
 * @brief Type and macro standardization orchestration (`__int128`,
 * `_Complex`, decimal/half floats, variadic macros, BSD shorthands, and
 * `restrict`) for GNU standardizer.
 */

/* clang-format off */
#include "gnu_standardizer_types_internal.h"
/* clang-format on */

/**
 * @brief Standardizes GNU `\e` character/string escapes, `_Pragma("...")`
 * operators, and BSD/BusyBox shorthand attribute tokens (`__packed`, `PACKED`,
 * `__aligned`, `__dead2`, `__unused`, `__pure2`).
 *
 * @param[in,out] tree CST tree.
 * @param[in] cfg Optional transform configuration.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / OpenWatcom.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_standardize_bsd_and_escapes(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *cfg, int is_msvc,
    int is_iso_c89) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    /* 0. Strip `#pragma unroll` / `#pragma GCC` / `#pragma clang` on MSVC and
          strict ISO C89 / OpenWatcom */
    if ((is_msvc || is_iso_c89) && t->kind == CDD_TOKEN_PREPROC_PRAGMA &&
        t->start[0] == '#') {
      const char *ps = (const char *)t->start;
      size_t pl = t->length;
      size_t pk = 1;
      while (isspace((unsigned char)ps[pk]))
        pk++;
      pk += 6;
      while (pk < pl && (ps[pk] == ' ' || ps[pk] == '\t'))
        pk++;
      if ((pk + 6 <= pl && memcmp(ps + pk, "unroll", 6) == 0 &&
           (pk + 6 == pl || !isalnum((unsigned char)ps[pk + 6]))) ||
          (pk + 8 <= pl && memcmp(ps + pk, "nounroll", 8) == 0 &&
           (pk + 8 == pl || !isalnum((unsigned char)ps[pk + 8]))) ||
          (pk + 4 <= pl && memcmp(ps + pk, "GCC ", 4) == 0) ||
          (pk + 6 <= pl && memcmp(ps + pk, "clang ", 6) == 0)) {
        rc = replace_token_with_text(tree, t, t->kind, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }
    }

    /* 1. `_Pragma("...")` -> standalone `#pragma ...` directive (always lower
          SunPro `pack 1` / `pack 0`; lower all `_Pragma` on MSVC / ISO C89) */
    if (t->length == 7 && memcmp(t->start, "_Pragma", 7) == 0 &&
        i + 3 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN &&
        tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_STRING &&
        tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_RPAREN) {
      const cdd_token_t *st = &tree->base_tokens->tokens[i + 2];
      char body[248];
      char pbuf[320];
      const char *pp = NULL;
      size_t si;
      size_t bw = 0;
      size_t pw = 0;
      int is_pack_1;
      int is_pack_0;
      for (si = 1; si + 1 < st->length && bw + 1 < sizeof(body); si++) {
        if (st->start[si] == '\\' &&
            (st->start[si + 1] == '"' || st->start[si + 1] == '\\')) {
          si++;
        }
        body[bw++] = (char)st->start[si];
      }
      body[bw] = '\0';
      is_pack_1 = (strcmp(body, "pack 1") == 0);
      is_pack_0 = (strcmp(body, "pack 0") == 0);
      if (is_msvc || is_iso_c89 || is_pack_1 || is_pack_0) {
        if (is_pack_1) {
          pw = (size_t)CDD_SNPRINTF(pbuf, sizeof(pbuf),
                                    "\n#pragma pack(push, 1)\n");
        } else if (is_pack_0) {
          if (i + 4 < tree->base_tokens->size &&
              tree->base_tokens->tokens[i + 4].kind == CDD_TOKEN_SEMICOLON) {
            rc = gnu_append_tok(tree, &tree->base_tokens->tokens[i + 4],
                                "\n#pragma pack(pop)\n");
            if (rc != CDD_C_SUCCESS)
              return rc;
            pbuf[0] = '\0';
            pw = 0;
          } else {
            pw = (size_t)CDD_SNPRINTF(pbuf, sizeof(pbuf),
                                      "\n#pragma pack(pop)\n");
          }
        } else if ((bw >= 6 && memcmp(body, "unroll", 6) == 0 &&
                    (bw == 6 || !isalnum((unsigned char)body[6]))) ||
                   (bw >= 8 && memcmp(body, "nounroll", 8) == 0 &&
                    (bw == 8 || !isalnum((unsigned char)body[8])))) {
          pbuf[0] = '\0';
          pw = 0;
        } else if ((bw >= 4 && memcmp(body, "GCC ", 4) == 0) ||
                   (bw >= 6 && memcmp(body, "clang ", 6) == 0)) {
          pw = (size_t)CDD_SNPRINTF(pbuf, sizeof(pbuf),
                                    "\n#ifdef __GNUC__\n#pragma %s\n#endif\n",
                                    body);
        } else {
          pw = (size_t)CDD_SNPRINTF(pbuf, sizeof(pbuf), "\n#pragma %s\n", body);
        }
        rc = cdd_pool_string_safe(tree, pbuf, &pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, t, CDD_TOKEN_PREPROC_PRAGMA, pp, pw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 1],
                                     CDD_TOKEN_LPAREN, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 2],
                                     CDD_TOKEN_STRING, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 3],
                                     CDD_TOKEN_RPAREN, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        i += 3;
        continue;
      }
    }

    /* 3. BSD/BusyBox shorthand attributes (`__packed`, `PACKED`, `__aligned`,
          `__dead2`, `__unused`, `__pure2`) */
    if ((is_msvc || is_iso_c89) && t->kind == CDD_TOKEN_IDENTIFIER) {
      if (((i > 0 &&
            tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_RBRACE) ||
           (i > 1 &&
            tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_IDENTIFIER &&
            tree->base_tokens->tokens[i - 2].kind == CDD_TOKEN_RBRACE)) &&
          ((t->length == 8 && memcmp(t->start, "__packed", 8) == 0) ||
           (t->length == 6 && memcmp(t->start, "PACKED", 6) == 0))) {
        size_t decl_idx = i;
        size_t k_semi;
        size_t found_semi = tree->base_tokens->size;
        int bd = 0;
        rc = gnu_find_decl_start(tree->base_tokens->tokens, i, &decl_idx);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = gnu_prepend_tok(tree, &tree->base_tokens->tokens[decl_idx],
                             "\n#pragma pack(push, 1)\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
        for (k_semi = i + 1; k_semi < tree->base_tokens->size; k_semi++) {
          if (tree->base_tokens->tokens[k_semi].kind == CDD_TOKEN_LBRACE)
            bd++;
          else if (tree->base_tokens->tokens[k_semi].kind == CDD_TOKEN_RBRACE)
            bd--;
          else if (bd == 0 && tree->base_tokens->tokens[k_semi].kind ==
                                  CDD_TOKEN_SEMICOLON) {
            found_semi = k_semi;
            rc = gnu_append_tok(tree, &tree->base_tokens->tokens[k_semi],
                                "\n#pragma pack(pop)\n");
            if (rc != CDD_C_SUCCESS)
              return rc;
            break;
          }
        }
        if (is_msvc && found_semi < tree->base_tokens->size) {
          rc = gnu_rewrite_msvc_packed_bitfields(tree, decl_idx, found_semi);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        rc = replace_token_with_text(tree, t, t->kind, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (t->length == 9 && memcmp(t->start, "__aligned", 9) == 0 &&
                 i + 2 < tree->base_tokens->size &&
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
          unsigned long eval_a = 0;
          size_t decl_idx = i;
          size_t wk;
          rc = gnu_eval_align_tokens(tree, cfg,
                                     &tree->base_tokens->tokens[i + 2],
                                     rp - (i + 2), is_msvc, &eval_a);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_msvc && eval_a > 0) {
            struct gnu_decl_attr_info_t dinfo;
            rc = gnu_find_decl_start(tree->base_tokens->tokens, i, &decl_idx);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = gnu_inspect_decl_context(tree->base_tokens->tokens,
                                          tree->base_tokens->size, decl_idx,
                                          &dinfo);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!dinfo.is_fn_decl &&
                (!dinfo.is_typedef || dinfo.struct_kw_idx != (size_t)-1)) {
              char dspec[64];
              size_t tgt_i = dinfo.is_typedef ? dinfo.struct_kw_idx : decl_idx;
              CDD_SNPRINTF(dspec, sizeof(dspec), "__declspec(align(%lu)) ",
                           eval_a);
              rc = gnu_prepend_tok(tree, &tree->base_tokens->tokens[tgt_i],
                                   dspec);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
          for (wk = i; wk <= rp; wk++) {
            rc = replace_token_with_text(tree, &tree->base_tokens->tokens[wk],
                                         tree->base_tokens->tokens[wk].kind, "",
                                         0);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          i = rp;
        }
      } else if ((t->length == 7 && memcmp(t->start, "__dead2", 7) == 0) ||
                 (is_msvc && i > 0 &&
                  tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_RPAREN &&
                  t->length == 8 && memcmp(t->start, "NORETURN", 8) == 0)) {
        if (is_msvc) {
          size_t decl_idx = i;
          struct gnu_decl_attr_info_t dinfo;
          rc = gnu_find_decl_start(tree->base_tokens->tokens, i, &decl_idx);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = gnu_inspect_decl_context(tree->base_tokens->tokens,
                                        tree->base_tokens->size, decl_idx,
                                        &dinfo);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (dinfo.is_void_fn) {
            rc = gnu_prepend_tok(
                tree, &tree->base_tokens->tokens[dinfo.real_decl_idx],
                "__declspec(noreturn) ");
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        rc = replace_token_with_text(tree, t, t->kind, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (is_msvc && i > 0 &&
                 (tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_RBRACKET ||
                  tree->base_tokens->tokens[i - 1].kind ==
                      CDD_TOKEN_IDENTIFIER) &&
                 t->length >= 6 && memcmp(t->start, "ALIGN", 5) == 0) {
        static const struct {
          const char *nm;
          unsigned long al;
        } k_bb_als[] = {{"ALIGN1", 1},   {"ALIGN2", 2},       {"ALIGN4", 4},
                        {"ALIGN8", 8},   {"ALIGN_SUFFIX", 4}, {"ALIGN_INT", 4},
                        {"ALIGN_PTR", 0}};
        unsigned long b_al = 0;
        int is_bb_al = 0;
        size_t ai;
        for (ai = 0; ai < sizeof(k_bb_als) / sizeof(k_bb_als[0]); ai++) {
          if (strlen(k_bb_als[ai].nm) == t->length &&
              memcmp(t->start, k_bb_als[ai].nm, t->length) == 0) {
            b_al = k_bb_als[ai].al;
            is_bb_al = 1;
            break;
          }
        }
        if (is_bb_al) {
          if (b_al > 0) {
            size_t decl_idx = i;
            char dspec[64];
            rc = gnu_find_decl_start(tree->base_tokens->tokens, i, &decl_idx);
            if (rc != CDD_C_SUCCESS)
              return rc;
            CDD_SNPRINTF(dspec, sizeof(dspec), "__declspec(align(%lu)) ", b_al);
            rc = gnu_prepend_tok(tree, &tree->base_tokens->tokens[decl_idx],
                                 dspec);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          rc = replace_token_with_text(tree, t, t->kind, "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else if ((t->length == 8 && memcmp(t->start, "__unused", 8) == 0) ||
                 (t->length == 7 && memcmp(t->start, "__pure2", 7) == 0)) {
        rc = replace_token_with_text(tree, t, t->kind, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Strips C23 digit separators (`'`) from `raw` and checks whether the
 * token is strictly an integer literal (decimal or hex, with optional `u`/`l`
 * suffixes and no floating/imaginary characters).
 *
 * @param[in] raw Raw number token string.
 * @param[in] len Byte length of `raw`.
 * @param[out] clean_out Destination buffer with `'` removed.
 * @param[out] out_len Receives byte length of `clean_out`.
 * @param[out] out_is_int Set to 1 if `clean_out` is a plain integer literal.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
gnu_strip_and_check_int_literal(const char *raw, size_t len, char *clean_out,
                                size_t *out_len, int *out_is_int) {
  size_t i, w = 0;
  int is_hex = 0;
  size_t k = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (i = 0; i < len; i++) {
    if (raw[i] != '\'')
      clean_out[w++] = raw[i];
  }
  clean_out[w] = '\0';
  *out_len = w;
  *out_is_int = 0;

  if (w >= 3 && clean_out[0] == '0' &&
      tolower((unsigned char)clean_out[1]) == 'x') {
    is_hex = 1;
    k = 2;
  }
  while (k < w) {
    unsigned char uc = (unsigned char)clean_out[k];
    if (!(isxdigit(uc) && (is_hex || isdigit(uc))))
      break;
    k++;
  }
  if (k == (is_hex ? 2 : 0))
    return CDD_C_SUCCESS;
  while (k < w && (tolower((unsigned char)clean_out[k]) == 'u' ||
                   tolower((unsigned char)clean_out[k]) == 'l')) {
    k++;
  }
  if (k == w)
    *out_is_int = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites unescaped GNU `\e` escape sequences to octal `\033` inside a
 * string or character literal token.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok String or char token.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_lower_esc_e_token(cdd_cst_tree_t *tree,
                                                      cdd_token_t *tok) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t j;
  size_t count = 0;
  int esc = 0;

  for (j = 0; j < len; j++) {
    if (esc) {
      if (s[j] == 'e')
        count++;
      esc = 0;
    } else if (s[j] == '\\') {
      esc = 1;
    }
  }
  if (count == 0)
    return CDD_C_SUCCESS;

  {
    size_t cap = len + count * 3 + 1;
    char *buf = NULL;
    char *w;
    const char *pooled = NULL;
    cdd_c_error_t rc;
    rc = gnu_malloc(cap, (void **)&buf);
    if (rc != CDD_C_SUCCESS)
      return rc;
    w = buf;
    esc = 0;
    for (j = 0; j < len; j++) {
      if (esc) {
        if (s[j] == 'e') {
          *w++ = '0';
          *w++ = '3';
          *w++ = '3';
        } else {
          *w++ = s[j];
        }
        esc = 0;
      } else if (s[j] == '\\') {
        *w++ = '\\';
        esc = 1;
      } else {
        *w++ = s[j];
      }
    }
    *w = '\0';
    rc = cdd_pool_string_safe(tree, buf, &pooled);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(buf);
      return rc;
    }
    C_CDD_FREE(buf);
    return replace_token_with_text(tree, tok, tok->kind, pooled,
                                   (size_t)(w - buf));
  }
}

/**
 * @brief Classifies whether an integer literal string fits in 64 bits or
 * overflows 64 bits (`CDD_C_ERROR_PARSE`) while percolating fault injection.
 *
 * @param[in] str Cleaned integer literal string.
 * @param[out] out_fits_64 Set to 1 if `parse_numeric_literal` succeeded.
 * @param[out] out_exceeds_64 Set to 1 if `parse_numeric_literal` overflowed.
 * @return CDD_C_SUCCESS on classification, or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t gnu_classify_num_literal(const char *str,
                                                         int *out_fits_64,
                                                         int *out_exceeds_64) {
  struct NumericValue nv;
  cdd_c_error_t rc;
  *out_fits_64 = 0;
  *out_exceeds_64 = 0;
  rc = parse_numeric_literal(str, &nv);
  if (rc == CDD_C_SUCCESS) {
    *out_fits_64 = 1;
    return rc;
  }
  if (rc == CDD_C_ERROR_PARSE) {
    *out_exceeds_64 = 1;
    return CDD_C_SUCCESS;
  }
  return rc;
}

/**
 * @brief Checks if `toks[idx]` is passed as a bare single-token identifier
 * argument inside `MACRO(restrict)`.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens.
 * @param[in] idx Token index of restrict keyword.
 * @param[out] out_is_arg Receives 1 if bare macro argument, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t gnu_is_bare_macro_ident_arg(
    const cdd_token_t *toks, size_t total, size_t idx, int *out_is_arg) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_arg = 0;
  if (idx >= 2 && idx + 1 < total &&
      (toks[idx - 1].kind == CDD_TOKEN_LPAREN ||
       toks[idx - 1].kind == CDD_TOKEN_COMMA) &&
      (toks[idx + 1].kind == CDD_TOKEN_RPAREN ||
       toks[idx + 1].kind == CDD_TOKEN_COMMA)) {
    size_t s = idx - 1;
    int pd = 0;
    for (;;) {
      if (toks[s].kind == CDD_TOKEN_LPAREN) {
        if (pd == 0) {
          if (s > 0 && toks[s - 1].kind == CDD_TOKEN_IDENTIFIER &&
              !(toks[s - 1].length == 6 &&
                memcmp(toks[s - 1].start, "sizeof", 6) == 0)) {
            *out_is_arg = 1;
          }
          break;
        }
        pd--;
      } else if (toks[s].kind == CDD_TOKEN_RPAREN) {
        pd++;
      } else if (pd == 0 && (toks[s].kind == CDD_TOKEN_SEMICOLON ||
                             toks[s].kind == CDD_TOKEN_LBRACE ||
                             toks[s].kind == CDD_TOKEN_RBRACE)) {
        break;
      }
      if (s == 0)
        break;
      s--;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers all three `restrict` spellings (`restrict`, `__restrict`,
 * `__restrict__`) across `tree` (preserving separating whitespace when stripped
 * on `watcom`/`iso-c89`) and lowers GCC self-initialization declarations
 * `T x = x;` (and `struct S uninitialized_var(x);`) to `= 0` / `= { 0 }`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] ctx_p GNU standardizer context.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_watcom Non-zero when targeting OpenWatcom.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / OpenWatcom.
 * @param[in] is_iso_c99 Non-zero when targeting ISO C99.
 * @param[in] is_iso_c11 Non-zero when targeting ISO C11.
 * @param[in] self_init_mac Optional 1-arg self-init macro name (`""` if none).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_lower_restrict_and_self_init(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *ctx_p, int is_msvc,
    int is_watcom, int is_iso_c89, int is_iso_c99, int is_iso_c11,
    const char *self_init_mac) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  size_t sim_len = strlen(self_init_mac);
  int brace_d = 0;
  size_t i;
  cdd_c_error_t rc;

  for (i = 0; i < total; i++) {
    cdd_token_t *t = &toks[i];
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_LBRACE) {
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      continue;
    }
    if (t->kind != CDD_TOKEN_IDENTIFIER)
      continue;

    /* 1. `restrict` / `__restrict` / `__restrict__` */
    if ((t->length == 8 && memcmp(t->start, "restrict", 8) == 0) ||
        (t->length == 10 && memcmp(t->start, "__restrict", 10) == 0) ||
        (t->length == 12 && memcmp(t->start, "__restrict__", 12) == 0)) {
      int is_arg = 0;
      const char *r_repl = NULL;
      rc = gnu_is_bare_macro_ident_arg(toks, total, i, &is_arg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_arg) {
        if (is_msvc) {
          if (t->length != 10)
            r_repl = "__restrict";
        } else if (is_watcom || is_iso_c89) {
          r_repl = "";
        } else if ((is_iso_c99 || is_iso_c11) && t->length != 8) {
          r_repl = "restrict";
        }
        if (r_repl != NULL) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, r_repl,
                                       strlen(r_repl));
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      continue;
    }

    /* 2. Aggregate call site `struct Tag uninitialized_var(s);` -> `s = { 0 }`
     */
    if (brace_d > 0 && sim_len > 0 && t->length == sim_len &&
        memcmp(t->start, self_init_mac, sim_len) == 0 && i + 4 < total &&
        toks[i + 1].kind == CDD_TOKEN_LPAREN &&
        toks[i + 2].kind == CDD_TOKEN_IDENTIFIER &&
        toks[i + 3].kind == CDD_TOKEN_RPAREN &&
        (toks[i + 4].kind == CDD_TOKEN_SEMICOLON ||
         toks[i + 4].kind == CDD_TOKEN_COMMA)) {
      size_t bk = i;
      int saw_agg = 0;
      int saw_star = 0;
      for (;;) {
        bk--;
        if (toks[bk].kind == CDD_TOKEN_SEMICOLON ||
            toks[bk].kind == CDD_TOKEN_LBRACE ||
            toks[bk].kind == CDD_TOKEN_RBRACE) {
          break;
        }
        if (toks[bk].kind == CDD_TOKEN_STAR)
          saw_star = 1;
        else if (toks[bk].kind == CDD_TOKEN_KEYWORD_STRUCT ||
                 (toks[bk].length == 5 &&
                  memcmp(toks[bk].start, "union", 5) == 0)) {
          saw_agg = 1;
        }
      }
      if (saw_agg && !saw_star) {
        char *ag_init = NULL;
        const char *pooled_a = NULL;
        rc = gnu_malloc(toks[i + 2].length + 16, (void **)&ag_init);
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(ag_init, toks[i + 2].length + 16, "%.*s = { 0 }",
                     (int)toks[i + 2].length, (const char *)toks[i + 2].start);
        rc = cdd_pool_string_safe(tree, ag_init, &pooled_a);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(ag_init);
          return rc;
        }
        C_CDD_FREE(ag_init);
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pooled_a,
                                     strlen(pooled_a));
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc =
            replace_token_with_text(tree, &toks[i + 1], CDD_TOKEN_OTHER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc =
            replace_token_with_text(tree, &toks[i + 2], CDD_TOKEN_OTHER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc =
            replace_token_with_text(tree, &toks[i + 3], CDD_TOKEN_OTHER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        i += 3;
        continue;
      }
    }

    /* 3. Local GCC self-initialization `T x = x;` / `T x = (x);` */
    if (brace_d > 0 && i + 3 < total && toks[i + 1].kind == CDD_TOKEN_ASSIGN) {
      size_t rhs_s = i + 2;
      size_t rhs_id = rhs_s;
      size_t rhs_e = rhs_s;
      if (toks[rhs_s].kind == CDD_TOKEN_LPAREN && rhs_s + 2 < total &&
          toks[rhs_s + 2].kind == CDD_TOKEN_RPAREN) {
        rhs_id = rhs_s + 1;
        rhs_e = rhs_s + 2;
      }
      if (rhs_e + 1 < total && toks[rhs_id].kind == CDD_TOKEN_IDENTIFIER &&
          toks[rhs_id].length == t->length &&
          memcmp(toks[rhs_id].start, t->start, t->length) == 0 &&
          (toks[rhs_e + 1].kind == CDD_TOKEN_SEMICOLON ||
           toks[rhs_e + 1].kind == CDD_TOKEN_COMMA)) {
        /* Confirm `t` is a declarator (`T x = x;`), not `x = x;` statement */
        size_t bk = i;
        int has_decl_spec = 0;
        int saw_agg = 0;
        int saw_star = 0;
        int saw_comma = 0;
        int paren_d = 0;
        int in_expr_stmt = 0;
        for (;;) {
          bk--;
          if (toks[bk].length == 0)
            continue;
          if (toks[bk].kind == CDD_TOKEN_LBRACE)
            break;
          if (toks[bk].kind == CDD_TOKEN_RPAREN) {
            paren_d++;
            continue;
          }
          if (toks[bk].kind == CDD_TOKEN_LPAREN) {
            if (paren_d > 0) {
              paren_d--;
              if (paren_d == 0 &&
                  (toks[bk - 1].kind == CDD_TOKEN_KEYWORD_IF ||
                   (toks[bk - 1].length == 5 &&
                    memcmp(toks[bk - 1].start, "while", 5) == 0) ||
                   (toks[bk - 1].length == 3 &&
                    memcmp(toks[bk - 1].start, "for", 3) == 0) ||
                   (toks[bk - 1].length == 6 &&
                    memcmp(toks[bk - 1].start, "switch", 6) == 0))) {
                in_expr_stmt = 1;
                break;
              }
              continue;
            }
            if (toks[bk - 1].length == 3 &&
                memcmp(toks[bk - 1].start, "for", 3) == 0) {
              break;
            }
            in_expr_stmt = 1;
            break;
          }
          if (paren_d > 0)
            continue;
          if (toks[bk].kind == CDD_TOKEN_SEMICOLON ||
              toks[bk].kind == CDD_TOKEN_RBRACE ||
              toks[bk].kind == CDD_TOKEN_COLON) {
            break;
          }
          if (toks[bk].kind == CDD_TOKEN_KEYWORD_ELSE ||
              toks[bk].kind == CDD_TOKEN_KEYWORD_RETURN ||
              (toks[bk].length == 2 && memcmp(toks[bk].start, "do", 2) == 0)) {
            in_expr_stmt = 1;
            break;
          }
          if (toks[bk].kind == CDD_TOKEN_COMMA) {
            saw_comma = 1;
            continue;
          }
          if (!saw_comma && (((int)(toks[bk].kind == CDD_TOKEN_DOT) |
                              (int)(toks[bk].kind == CDD_TOKEN_ARROW) |
                              (int)(toks[bk].kind == CDD_TOKEN_ASSIGN)) != 0)) {
            in_expr_stmt = 1;
            break;
          }
          if (toks[bk].kind == CDD_TOKEN_STAR) {
            if (!saw_comma)
              saw_star = 1;
          } else if (toks[bk].kind == CDD_TOKEN_KEYWORD_STRUCT ||
                     (toks[bk].length == 5 &&
                      memcmp(toks[bk].start, "union", 5) == 0)) {
            saw_agg = 1;
            has_decl_spec = 1;
          } else if (toks[bk].kind == CDD_TOKEN_KEYWORD_INT) {
            has_decl_spec = 1;
          } else if (toks[bk].kind == CDD_TOKEN_IDENTIFIER) {
            size_t nx = bk + 1;
            while (nx < i && toks[nx].length == 0)
              nx++;
            if (toks[nx].kind == CDD_TOKEN_IDENTIFIER ||
                toks[nx].kind == CDD_TOKEN_STAR) {
              has_decl_spec = 1;
              if (!saw_agg && ctx_p->sem_env && toks[bk].length < 96) {
                char tnm[96];
                cdd_cst_symbol_t *tsym = NULL;
                memcpy(tnm, toks[bk].start, toks[bk].length);
                tnm[toks[bk].length] = '\0';
                rc = gnu_opt_scope_lookup(ctx_p->sem_env->global_scope, tnm,
                                          CDD_CST_SYMBOL_TYPEDEF, &tsym);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (tsym && strchr(tsym->type_str, '*') == NULL &&
                    (strncmp(tsym->type_str, "struct ", 7) == 0 ||
                     strncmp(tsym->type_str, "union ", 6) == 0 ||
                     strchr(tsym->type_str, '[') != NULL)) {
                  saw_agg = 1;
                }
              }
            }
          }
        }
        if (has_decl_spec && !in_expr_stmt) {
          const char *zinit = (saw_agg && !saw_star) ? "{ 0 }" : "0";
          size_t wk;
          rc = replace_token_with_text(tree, &toks[rhs_s], CDD_TOKEN_NUMBER,
                                       zinit, strlen(zinit));
          if (rc != CDD_C_SUCCESS)
            return rc;
          for (wk = rhs_s + 1; wk <= rhs_e; wk++) {
            rc = replace_token_with_text(tree, &toks[wk], CDD_TOKEN_OTHER, "",
                                         0);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          i = rhs_e;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Internal worker pass standardizing GNU type, attribute, `#define`
 * keyword, `noreturn`, `weak`, `ifunc`, `vector_size`, and self-initialization
 * extensions in `tree`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] ctx_p Active GNU standardizer context.
 * @param[in,out] nr_tbl TU-wide tracked `noreturn` symbol table.
 * @return CDD_C_SUCCESS on success, or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_standardize_types_inner(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *ctx_p,
    struct gnu_nr_table_t *nr_tbl) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  int saw_variadic_macro = 0;
  int saw_fn_macro = 0;
  int top_is_msvc = 0;
  int top_is_legacy_msvc = 0;
  int top_msvc_ver = 0;
  int top_is_watcom = 0;
  int top_is_iso_c89 = 0;
  int top_is_iso_c99 = 0;
  int top_is_iso_c11 = 0;
  int top_with_awm = 0;
  int emitted_weak_helper = 0;
  char self_init_mac[96];

  self_init_mac[0] = '\0';
  if (ctx_p->config) {
    rc = gnu_is_msvc_target(ctx_p->config, &top_is_msvc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = gnu_is_strict_iso_c89(ctx_p->config, &top_is_iso_c89);
    if (rc != CDD_C_SUCCESS)
      return rc;
    top_msvc_ver = ctx_p->config->msvc_ver;
    top_is_legacy_msvc =
        (ctx_p->config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
         (top_msvc_ver > 0 && top_msvc_ver < 1928));
    top_is_watcom =
        (ctx_p->config->target_profile == CDD_TARGET_PROFILE_WATCOM);
    top_is_iso_c99 =
        (ctx_p->config->target_profile == CDD_TARGET_PROFILE_ISO_C99 ||
         ctx_p->config->target_c99 != 0);
    top_is_iso_c11 =
        (ctx_p->config->target_profile == CDD_TARGET_PROFILE_ISO_C11);
    top_with_awm = (ctx_p->config->with_auto_win_msvc != 0);
  }

  /* Lift unnamed `struct { ... }` / `union { ... }` inside `sizeof(...)` /
     `_Alignof(...)` (`MSVC C4116`, `dash/src/memalloc.h:76` `SHELL_ALIGN`) */
  rc = gnu_lift_sizeof_anon_aggregates(tree, top_is_msvc, top_is_iso_c89);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* Seed `nr_tbl` from standard C/POSIX and included `-I`/local headers */
  if (ctx_p->config) {
    int act_v = (!top_is_iso_c89 && (!top_is_iso_c99 || top_with_awm)) ? 1 : 0;
    int act_nv =
        (!top_is_msvc && !top_is_iso_c89 && (!top_is_iso_c99 || top_with_awm))
            ? 1
            : 0;
    rc = gnu_collect_included_noreturns(tree, ctx_p->config, top_is_msvc, act_v,
                                        act_nv, nr_tbl);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *tok = &tree->base_tokens->tokens[i];
    if (tok->kind == CDD_TOKEN_PREPROC_DEFINE) {
      const char *p = (const char *)tok->start;
      size_t len = tok->length;
      char *buf;
      rc = gnu_malloc(len + 1, (void **)&buf);
      if (rc != CDD_C_SUCCESS)
        return rc;
      memcpy(buf, p, len);
      buf[len] = '\0';

      {
        char *id_start = buf;
        while (*id_start && *id_start != ' ' && *id_start != '\t')
          id_start++;
        while (*id_start == ' ' || *id_start == '\t')
          id_start++;

        if (*id_start) {
          char *id_end = id_start;
          while (isalnum((unsigned char)*id_end) || *id_end == '_')
            id_end++;

          /* Rewrite `#define noinline __attribute__((noinline))` on MSVC/C89 to
             avoid double `__declspec(__declspec(noinline))` (`C2485`) across
             multi-round macro + GNU lowering passes. */
          if ((id_end - id_start) == 8 &&
              memcmp(id_start, "noinline", 8) == 0 &&
              (*id_end == ' ' || *id_end == '\t')) {
            char *b_p = id_end;
            while (*b_p == ' ' || *b_p == '\t')
              b_p++;
            if ((strncmp(b_p, "__attribute__", 13) == 0 ||
                 strncmp(b_p, "__attribute", 11) == 0) &&
                strstr(b_p, "noinline") != NULL && ctx_p->config) {
              int ni_msvc = 0;
              int ni_c89 = 0;
              rc = gnu_is_msvc_target(ctx_p->config, &ni_msvc);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(buf);
                return rc;
              }
              rc = gnu_is_strict_iso_c89(ctx_p->config, &ni_c89);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(buf);
                return rc;
              }
              if (ni_msvc || ni_c89) {
                size_t nk;
                const char *ni_repl = ni_msvc ? "__declspec(noinline)" : "";
                for (nk = i + 1; nk < tree->base_tokens->size; nk++) {
                  cdd_token_t *ntk = &tree->base_tokens->tokens[nk];
                  if (ntk->kind == CDD_TOKEN_IDENTIFIER && ntk->length == 8 &&
                      memcmp(ntk->start, "noinline", 8) == 0) {
                    if (nk >= 2 &&
                        tree->base_tokens->tokens[nk - 1].kind ==
                            CDD_TOKEN_LPAREN &&
                        (tree->base_tokens->tokens[nk - 2].kind ==
                             CDD_TOKEN_LPAREN ||
                         (tree->base_tokens->tokens[nk - 2].length >= 10 &&
                          memcmp(tree->base_tokens->tokens[nk - 2].start,
                                 "__declspec", 10) == 0))) {
                      continue;
                    }
                    rc = replace_token_with_text(tree, ntk, ntk->kind, ni_repl,
                                                 strlen(ni_repl));
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(buf);
                      return rc;
                    }
                  }
                }
                rc =
                    replace_token_with_text(tree, tok, CDD_TOKEN_PREPROC_DEFINE,
                                            "/* #define noinline */", 22);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(buf);
                  return rc;
                }
                C_CDD_FREE(buf);
                continue;
              }
            }
          }

          if (*id_end == '(') {
            char *lparen = id_end;
            char *rparen = strchr(lparen, ')');
            if (rparen) {
              char *ellipsis = strstr(lparen, "...");
              saw_fn_macro = 1;
              if (!ellipsis) {
                const char *cm = strchr(rparen + 1, ',');
                while (cm) {
                  const char *cp_q = cm + 1;
                  while (*cp_q == ' ' || *cp_q == '\t')
                    cp_q++;
                  if (cp_q[0] == '#' && cp_q[1] == '#') {
                    saw_variadic_macro = 1;
                    break;
                  }
                  cm = strchr(cm + 1, ',');
                }
              }
              if (ellipsis && ellipsis < rparen) {
                char *var_name = NULL;
                size_t var_len = 0;
                char *start_id = ellipsis;
                saw_variadic_macro = 1;
                while (isalnum((unsigned char)start_id[-1]) ||
                       start_id[-1] == '_') {
                  start_id--;
                }
                if (start_id < ellipsis) {
                  var_len = (size_t)(ellipsis - start_id);
                  rc = gnu_malloc(var_len + 1, (void **)&var_name);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(buf);
                    return rc;
                  }
                  memcpy(var_name, start_id, var_len);
                  var_name[var_len] = '\0';
                } else {
                  rc = gnu_malloc(12, (void **)&var_name);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(buf);
                    return rc;
                  }
                  memcpy(var_name, "__VA_ARGS__", 11);
                  var_name[11] = '\0';
                  var_len = 11;
                }

                {
                  size_t out_cap = len * 2 + 128;
                  char *out_buf;
                  char *out_p;
                  char *in_p;
                  rc = gnu_malloc(out_cap, (void **)&out_buf);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(var_name);
                    C_CDD_FREE(buf);
                    return rc;
                  }
                  out_p = out_buf;
                  in_p = buf;

                  memcpy(out_p, in_p, (size_t)(start_id - in_p));
                  out_p += (start_id - in_p);
                  in_p = start_id;

                  memcpy(out_p, "...", 3);
                  out_p += 3;
                  in_p = ellipsis + 3;

                  memcpy(out_p, in_p, (size_t)((rparen + 1) - in_p));
                  out_p += (rparen + 1) - in_p;
                  in_p = rparen + 1;

                  while (*in_p) {
                    int matched = 0;
                    if (*in_p == ',') {
                      char *t = in_p + 1;
                      while (*t == ' ' || *t == '\t')
                        t++;
                      if (t[0] == '#' && t[1] == '#') {
                        t += 2;
                        while (*t == ' ' || *t == '\t')
                          t++;
                        if (strncmp(t, var_name, var_len) == 0 &&
                            !isalnum((unsigned char)t[var_len]) &&
                            t[var_len] != '_') {
                          const char *va_paste =
                              (ctx_p->config &&
                               (ctx_p->config->target_profile ==
                                    CDD_TARGET_PROFILE_WATCOM ||
                                ctx_p->config->with_auto_win_msvc))
                                  ? ", ##__VA_ARGS__"
                                  : ", __VA_ARGS__";
                          CDD_STRCPY(out_p, out_cap - (size_t)(out_p - out_buf),
                                     va_paste);
                          out_p += strlen(va_paste);
                          in_p = t + var_len;
                          matched = 1;
                        }
                      }
                    }
                    if (!matched && strncmp(in_p, var_name, var_len) == 0 &&
                        !isalnum((unsigned char)in_p[var_len]) &&
                        in_p[var_len] != '_' &&
                        !isalnum((unsigned char)in_p[-1]) && in_p[-1] != '_') {
                      CDD_STRCPY(out_p, out_cap - (size_t)(out_p - out_buf),
                                 "__VA_ARGS__");
                      out_p += strlen("__VA_ARGS__");
                      in_p += var_len;
                      matched = 1;
                    }

                    if (!matched) {
                      *out_p++ = *in_p++;
                    }
                  }
                  *out_p = '\0';
                  {
                    const char *pooled = NULL;
                    rc = cdd_pool_string_safe(tree, out_buf, &pooled);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(out_buf);
                      C_CDD_FREE(var_name);
                      C_CDD_FREE(buf);
                      return rc;
                    }
                    rc = replace_token_with_text(
                        tree, tok, CDD_TOKEN_PREPROC_DEFINE, pooled,
                        (size_t)(out_p - out_buf));
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(out_buf);
                      C_CDD_FREE(var_name);
                      C_CDD_FREE(buf);
                      return rc;
                    }
                    C_CDD_FREE(out_buf);
                  }
                }
                C_CDD_FREE(var_name);
              }
            }
          }
        }
      }
      C_CDD_FREE(buf);
      rc = gnu_lower_define_keywords(
          tree, tok, top_is_msvc, top_is_legacy_msvc, top_msvc_ver,
          top_is_watcom, top_is_iso_c89, top_is_iso_c99, top_is_iso_c11,
          self_init_mac, sizeof(self_init_mac));
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (tok->kind == CDD_TOKEN_KEYWORD___INT128) {
      int is_unsigned = 0;
      ctx_p->used_int128 = 1;
      if (i > 0) {
        cdd_token_t *prev = &tree->base_tokens->tokens[i - 1];
        if (prev->length == 8 && memcmp(prev->start, "unsigned", 8) == 0)
          is_unsigned = 1;
      }
      if (is_unsigned) {
        rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i - 1],
                                     CDD_TOKEN_IDENTIFIER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER,
                                     "cdd_uint128_t", 13);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER,
                                     "cdd_int128_t", 12);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      /* Rewrite scalar literal initializers `= 10` / `= -5` to `{ lo, hi }` */
      {
        size_t ik = i + 1;
        while (ik < tree->base_tokens->size &&
               tree->base_tokens->tokens[ik].kind != CDD_TOKEN_SEMICOLON &&
               tree->base_tokens->tokens[ik].kind != CDD_TOKEN_LBRACE &&
               tree->base_tokens->tokens[ik].kind != CDD_TOKEN_RPAREN) {
          if (tree->base_tokens->tokens[ik].kind == CDD_TOKEN_ASSIGN) {
            if (ik + 2 < tree->base_tokens->size &&
                tree->base_tokens->tokens[ik + 1].kind == CDD_TOKEN_NUMBER &&
                tree->base_tokens->tokens[ik + 1].length < 32 &&
                (tree->base_tokens->tokens[ik + 2].kind == CDD_TOKEN_COMMA ||
                 tree->base_tokens->tokens[ik + 2].kind ==
                     CDD_TOKEN_SEMICOLON)) {
              char nchk[36];
              size_t clen = 0;
              int is_pint = 0;
              int fits_64 = 0;
              int exc_64 = 0;
              rc = gnu_strip_and_check_int_literal(
                  (const char *)tree->base_tokens->tokens[ik + 1].start,
                  tree->base_tokens->tokens[ik + 1].length, nchk, &clen,
                  &is_pint);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (is_pint) {
                rc = gnu_classify_num_literal(nchk, &fits_64, &exc_64);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              if (fits_64) {
                char ibuf[128];
                const char *ipooled = NULL;
                CDD_SNPRINTF(ibuf, sizeof(ibuf), "{ (uint64_t)(%s), 0 }", nchk);
                rc = cdd_pool_string_safe(tree, ibuf, &ipooled);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = replace_token_with_text(
                    tree, &tree->base_tokens->tokens[ik + 1], CDD_TOKEN_OTHER,
                    ipooled, strlen(ipooled));
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            } else if (ik + 3 < tree->base_tokens->size &&
                       tree->base_tokens->tokens[ik + 1].kind ==
                           CDD_TOKEN_MINUS &&
                       tree->base_tokens->tokens[ik + 2].kind ==
                           CDD_TOKEN_NUMBER &&
                       tree->base_tokens->tokens[ik + 2].length < 24 &&
                       (tree->base_tokens->tokens[ik + 3].kind ==
                            CDD_TOKEN_COMMA ||
                        tree->base_tokens->tokens[ik + 3].kind ==
                            CDD_TOKEN_SEMICOLON)) {
              char ibuf[128];
              const char *ipooled = NULL;
              CDD_SNPRINTF(
                  ibuf, sizeof(ibuf), "{ (uint64_t)(-(int64_t)(%.*s)), %s }",
                  (int)tree->base_tokens->tokens[ik + 2].length,
                  (const char *)tree->base_tokens->tokens[ik + 2].start,
                  is_unsigned ? "(uint64_t)(-(int64_t)1)" : "-1");
              rc = cdd_pool_string_safe(tree, ibuf, &ipooled);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = replace_token_with_text(
                  tree, &tree->base_tokens->tokens[ik + 1], CDD_TOKEN_OTHER,
                  ipooled, strlen(ipooled));
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = replace_token_with_text(tree,
                                           &tree->base_tokens->tokens[ik + 2],
                                           CDD_TOKEN_OTHER, "", 0);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
          ik++;
        }
      }
    } else if (tok->kind == CDD_TOKEN_KEYWORD__DECIMAL32 ||
               tok->kind == CDD_TOKEN_KEYWORD__FRACT) {
      rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER, "float", 5);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (tok->kind == CDD_TOKEN_KEYWORD__DECIMAL64 ||
               tok->kind == CDD_TOKEN_KEYWORD__DECIMAL128 ||
               tok->kind == CDD_TOKEN_KEYWORD__ACCUM) {
      rc =
          replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER, "double", 6);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (tok->kind == CDD_TOKEN_KEYWORD___FP16 ||
               tok->kind == CDD_TOKEN_KEYWORD__FLOAT16 ||
               tok->kind == CDD_TOKEN_KEYWORD___BF16) {
      rc = replace_token_with_text(tree, tok, CDD_TOKEN_IDENTIFIER, "uint16_t",
                                   8);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (tok->kind == CDD_TOKEN_KEYWORD___COMPLEX__) {
      /* `__complex__ int` -> `struct { int real, imag; }` */
      if (i + 1 < tree->base_tokens->size) {
        cdd_token_t *next_tok = &tree->base_tokens->tokens[i + 1];
        size_t child_idx;
        cdd_cst_node_t *owning_node = NULL;
        char snip[256];
        rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(snip, sizeof(snip), "struct { %.*s real, imag; } ",
                     (int)next_tok->length, (const char *)next_tok->start);
        rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 2, snip);
        if (rc != CDD_C_SUCCESS)
          return rc;
        tok->kind = CDD_TOKEN_OTHER;
        next_tok->kind = CDD_TOKEN_OTHER;
        i++;
      }
    } else if (tok->kind == CDD_TOKEN_KEYWORD___REAL__) {
      if (i + 1 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_IDENTIFIER) {
        cdd_token_t *next_tok = &tree->base_tokens->tokens[i + 1];
        size_t child_idx;
        cdd_cst_node_t *owning_node = NULL;
        char snip[256];
        rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(snip, sizeof(snip), "%.*s.real ", (int)next_tok->length,
                     (const char *)next_tok->start);
        rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 2, snip);
        if (rc != CDD_C_SUCCESS)
          return rc;
        tok->kind = CDD_TOKEN_OTHER;
        next_tok->kind = CDD_TOKEN_OTHER;
        i++;
      }
    } else if (tok->kind == CDD_TOKEN_KEYWORD___IMAG__) {
      if (i + 1 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_IDENTIFIER) {
        cdd_token_t *next_tok = &tree->base_tokens->tokens[i + 1];
        size_t child_idx;
        cdd_cst_node_t *owning_node = NULL;
        char snip[256];
        rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(snip, sizeof(snip), "%.*s.imag ", (int)next_tok->length,
                     (const char *)next_tok->start);
        rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 2, snip);
        if (rc != CDD_C_SUCCESS)
          return rc;
        tok->kind = CDD_TOKEN_OTHER;
        next_tok->kind = CDD_TOKEN_OTHER;
        i++;
      }
    } else if (tok->kind == CDD_TOKEN_KEYWORD_TYPEOF ||
               (tok->kind == CDD_TOKEN_IDENTIFIER &&
                ((tok->length == 8 && memcmp(tok->start, "__typeof", 8) == 0) ||
                 (tok->length == 15 &&
                  memcmp(tok->start, "__typeof_unqual", 15) == 0)))) {
      rc = gnu_types_handle_typeof_tok(tree, ctx_p, &i);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (tok->kind == CDD_TOKEN_KEYWORD___AUTO_TYPE) {
      rc = gnu_types_handle_auto_type_tok(tree, ctx_p, i);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (tok->kind == CDD_TOKEN_STRING || tok->kind == CDD_TOKEN_CHAR) {
      rc = gnu_lower_esc_e_token(tree, tok);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (tok->kind == CDD_TOKEN_OTHER && tok->length >= 8 &&
               tok->start[0] == '#') {
      const char *wp = (const char *)tok->start + 1;
      size_t rem = tok->length - 1;
      while (rem > 0 && (*wp == ' ' || *wp == '\t')) {
        wp++;
        rem--;
      }
      if (rem >= 7 && memcmp(wp, "warning", 7) == 0 &&
          (rem == 7 || !isalnum((unsigned char)wp[7]))) {
        int is_msvc = 0;
        int is_iso_c89 = 0;
        if (ctx_p->config) {
          rc = gnu_is_msvc_target(ctx_p->config, &is_msvc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = gnu_is_strict_iso_c89(ctx_p->config, &is_iso_c89);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (is_msvc || is_iso_c89) {
          const char *msg = wp + 7;
          size_t mlen = rem - 7;
          char wbuf[512];
          const char *pooled_w = NULL;
          while (mlen > 0 && (*msg == ' ' || *msg == '\t')) {
            msg++;
            mlen--;
          }
          while (mlen > 0 && (msg[mlen - 1] == '\n' || msg[mlen - 1] == '\r' ||
                              msg[mlen - 1] == ' ' || msg[mlen - 1] == '\t')) {
            mlen--;
          }
          if (mlen >= 2 && msg[0] == '"' && msg[mlen - 1] == '"') {
            msg++;
            mlen -= 2;
          }
          if (is_msvc) {
            CDD_SNPRINTF(wbuf, sizeof(wbuf),
                         "#pragma message(\"warning: %.*s\")", (int)mlen, msg);
          } else {
            CDD_SNPRINTF(wbuf, sizeof(wbuf), "/* #warning %.*s */", (int)mlen,
                         msg);
          }
          rc = cdd_pool_string_safe(tree, wbuf, &pooled_w);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, tok, tok->kind, pooled_w,
                                       strlen(pooled_w));
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    } else if (tok->kind == CDD_TOKEN_NUMBER) {
      char buf[256];
      size_t copy_len = tok->length < 255 ? tok->length : 255;
      const char *u64_sfx = (ctx_p->config && ctx_p->config->msvc_ver > 0 &&
                             ctx_p->config->msvc_ver < 1400)
                                ? "UI64"
                                : "ULL";
      memcpy(buf, tok->start, copy_len);
      buf[copy_len] = '\0';
      if (copy_len >= 3 && buf[0] == '0' && (buf[1] == 'b' || buf[1] == 'B')) {
        uint64_t high = 0;
        uint64_t low = 0;
        size_t sfx_idx = 2;
        rc = cdd_parse_bin_128_literal(buf, copy_len, &high, &low);
        if (rc != CDD_C_SUCCESS)
          return rc;
        while (sfx_idx < copy_len &&
               (buf[sfx_idx] == '0' || buf[sfx_idx] == '1' ||
                buf[sfx_idx] == '\'')) {
          sfx_idx++;
        }
        if (high == 0) {
          char hex_buf[128];
          char sfx_buf[16];
          const char *pooled_hex = NULL;
          size_t sl = copy_len - sfx_idx;
          if (sl >= sizeof(sfx_buf))
            sl = sizeof(sfx_buf) - 1;
          memcpy(sfx_buf, buf + sfx_idx, sl);
          sfx_buf[sl] = '\0';
          if (ctx_p->config && ctx_p->config->msvc_ver > 0 &&
              ctx_p->config->msvc_ver < 1400) {
            if (strcmp(sfx_buf, "ULL") == 0 || strcmp(sfx_buf, "ull") == 0)
              CDD_SNPRINTF(sfx_buf, sizeof(sfx_buf), "UI64");
            else if (strcmp(sfx_buf, "LL") == 0 || strcmp(sfx_buf, "ll") == 0)
              CDD_SNPRINTF(sfx_buf, sizeof(sfx_buf), "I64");
          }
          if ((low >> 32) != 0) {
            CDD_SNPRINTF(hex_buf, sizeof(hex_buf), "0x%lx%08lx%s",
                         (unsigned long)(low >> 32),
                         (unsigned long)(low & 0xFFFFFFFFUL), sfx_buf);
          } else {
            CDD_SNPRINTF(hex_buf, sizeof(hex_buf), "0x%lx%s",
                         (unsigned long)low, sfx_buf);
          }
          rc = cdd_pool_string_safe(tree, hex_buf, &pooled_hex);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, tok, CDD_TOKEN_NUMBER, pooled_hex,
                                       strlen(pooled_hex));
          if (rc != CDD_C_SUCCESS)
            return rc;
          continue;
        }
        /* >64-bit binary literal falls through to cdd_make_uint128 */
        ctx_p->used_int128 = 1;
        {
          size_t child_idx;
          cdd_cst_node_t *owning_node = NULL;
          char snip[280];
          rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
          if (rc != CDD_C_SUCCESS)
            return rc;
          CDD_SNPRINTF(snip, sizeof(snip),
                       "cdd_make_uint128(0x%08lx%08lx%s, 0x%08lx%08lx%s)",
                       (unsigned long)(high >> 32),
                       (unsigned long)(high & 0xFFFFFFFFUL), u64_sfx,
                       (unsigned long)(low >> 32),
                       (unsigned long)(low & 0xFFFFFFFFUL), u64_sfx);
          rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 1, snip);
          if (rc != CDD_C_SUCCESS)
            return rc;
          tok->kind = CDD_TOKEN_OTHER;
        }
      } else {
        char clean_num[256];
        size_t clean_len = 0;
        int is_plain_int = 0;
        int fits_64 = 0;
        int exc_64 = 0;
        rc = gnu_strip_and_check_int_literal(buf, copy_len, clean_num,
                                             &clean_len, &is_plain_int);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_plain_int) {
          rc = gnu_classify_num_literal(clean_num, &fits_64, &exc_64);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (exc_64) {
          /* Exceeds 64-bit */
          uint64_t high = 0, low = 0;
          size_t child_idx;
          cdd_cst_node_t *owning_node = NULL;
          char snip[280];
          ctx_p->used_int128 = 1;
          if (clean_num[0] == '0' &&
              (clean_num[1] == 'x' || clean_num[1] == 'X')) {
            rc = cdd_parse_hex_128_literal(clean_num, clean_len, &high, &low);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            rc = cdd_parse_128_literal(clean_num, clean_len, &high, &low);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
          if (rc != CDD_C_SUCCESS)
            return rc;
          CDD_SNPRINTF(snip, sizeof(snip),
                       "cdd_make_uint128(0x%08lx%08lx%s, 0x%08lx%08lx%s)",
                       (unsigned long)(high >> 32),
                       (unsigned long)(high & 0xFFFFFFFF), u64_sfx,
                       (unsigned long)(low >> 32),
                       (unsigned long)(low & 0xFFFFFFFF), u64_sfx);
          rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 1, snip);
          if (rc != CDD_C_SUCCESS)
            return rc;
          tok->kind = CDD_TOKEN_OTHER;
        } else if (fits_64 && clean_len >= 10 && clean_num[0] >= '1' &&
                   ctx_p->config &&
                   (ctx_p->config->msvc_ver > 0 ||
                    ctx_p->config->target_profile ==
                        CDD_TARGET_PROFILE_MSVC_MODERN ||
                    ctx_p->config->target_profile ==
                        CDD_TARGET_PROFILE_MSVC_LEGACY ||
                    ctx_p->config->with_auto_win_msvc)) {
          size_t di = 0;
          while (di < clean_len && isdigit((unsigned char)clean_num[di]))
            di++;
          if (di == clean_len) {
            uint64_t high = 0, low = 0;
            uint64_t min_s64 = ((uint64_t)1UL) << 31;
            uint64_t max_s64 =
                (((uint64_t)0x7FFFFFFFUL) << 32) | (uint64_t)0xFFFFFFFFUL;
            rc = cdd_parse_128_literal(clean_num, clean_len, &high, &low);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (low >= min_s64 && low <= max_s64) {
              char s64_buf[272];
              const char *pooled_s64 = NULL;
              const char *s64_sfx = (ctx_p->config->msvc_ver > 0 &&
                                     ctx_p->config->msvc_ver < 1400)
                                        ? "I64"
                                        : "LL";
              CDD_SNPRINTF(s64_buf, sizeof(s64_buf), "%s%s", clean_num,
                           s64_sfx);
              rc = cdd_pool_string_safe(tree, s64_buf, &pooled_s64);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = replace_token_with_text(tree, tok, CDD_TOKEN_NUMBER,
                                           pooled_s64, strlen(pooled_s64));
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
    } else if (tok->kind == CDD_TOKEN_IDENTIFIER &&
               ((tok->length == 13 &&
                 memcmp(tok->start, "__attribute__", 13) == 0) ||
                (tok->length == 11 &&
                 memcmp(tok->start, "__attribute", 11) == 0))) {
      rc = gnu_types_handle_attribute_tok(
          tree, ctx_p, nr_tbl, &i, top_is_legacy_msvc, top_msvc_ver,
          top_is_iso_c11, top_with_awm, &emitted_weak_helper);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  if ((saw_variadic_macro || saw_fn_macro) && ctx_p->config) {
    int is_iso_c89 = 0;
    rc = gnu_is_strict_iso_c89(ctx_p->config, &is_iso_c89);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_iso_c89) {
      int did_macro_expand = 0;
      if (saw_variadic_macro) {
        rc = cdd_transform_macros(tree, ctx_p->config);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = gnu_expand_c89_macros(tree, &did_macro_expand);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (did_macro_expand) {
        rc = cdd_cst_reparse_in_place(tree);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (ctx_p->sem_env) {
          cdd_c_error_t free_rc = cdd_cst_scope_env_free(ctx_p->sem_env);
          ctx_p->sem_env = NULL;
          rc = cdd_c_keep_err(free_rc, cdd_cst_build_semantic_info_ex(
                                           tree, ctx_p->config->include_dirs,
                                           ctx_p->config->num_include_dirs,
                                           &ctx_p->sem_env));
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }
  {
    int bsd_msvc = 0;
    int bsd_c89 = 0;
    if (ctx_p->config) {
      rc = gnu_is_msvc_target(ctx_p->config, &bsd_msvc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = gnu_is_strict_iso_c89(ctx_p->config, &bsd_c89);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    rc =
        gnu_standardize_bsd_and_escapes(tree, ctx_p->config, bsd_msvc, bsd_c89);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  /* Lower `restrict` / `__restrict` / `__restrict__` and GCC `T x = x;` */
  rc = gnu_lower_restrict_and_self_init(tree, ctx_p, top_is_msvc, top_is_watcom,
                                        top_is_iso_c89, top_is_iso_c99,
                                        top_is_iso_c11, self_init_mac);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* Normalize standalone `_Noreturn` placement and synthesize fallback
     `__assume(0);` / `return (T)0;` after terminal `noreturn` calls */
  rc = gnu_normalize_noreturn_and_callers(tree, top_is_msvc, top_is_iso_c89,
                                          top_is_iso_c99, top_with_awm, nr_tbl);
  if (rc != CDD_C_SUCCESS)
    return rc;

  return CDD_C_SUCCESS;
}

/*
 * @brief Standardizes GNU type and macro extensions (named variadic macros,
 * `__int128`, decimal/half floats, `__complex__`, `typeof`, `__auto_type`, and
 * `__attribute__`) using semantic context.
 */
cdd_c_error_t gnu_standardize_types_ctx(cdd_cst_tree_t *tree,
                                        struct gnu_standardizer_ctx_t *gctx) {
  struct gnu_standardizer_ctx_t local_ctx;
  struct gnu_standardizer_ctx_t *ctx_p = gctx;
  struct gnu_nr_table_t nr_tbl;
  cdd_c_error_t rc;

  if (!ctx_p) {
    memset(&local_ctx, 0, sizeof(local_ctx));
    ctx_p = &local_ctx;
  }
  memset(&nr_tbl, 0, sizeof(nr_tbl));
  rc = gnu_standardize_types_inner(tree, ctx_p, &nr_tbl);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(nr_tbl.items);
    return rc;
  }
  C_CDD_FREE(nr_tbl.items);
  return CDD_C_SUCCESS;
}

/*
 * @brief Standardizes GNU type and macro extensions without external context.
 */
cdd_c_error_t gnu_standardize_types(cdd_cst_tree_t *tree) {
  return gnu_standardize_types_ctx(tree, NULL);
}
