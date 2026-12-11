/**
 * @file gnu_standardizer_types.c
 * @brief Type, attribute, and macro standardization pass for GNU standardizer.
 */

/* clang-format off */
#include "gnu_standardizer_internal.h"
/* clang-format on */

/**
 * @brief Evaluates an alignment argument token slice (integer literal or
 * `sizeof(...)`) into a positive byte alignment value when statically known.
 *
 * @param[in] tokens Contiguous token slice inside `aligned(...)`.
 * @param[in] count Number of tokens in `tokens`.
 * @param[in] is_msvc Non-zero when targeting 64-bit LLP64 MSVC.
 * @param[out] out_align Receives evaluated alignment (>0) or 0 if unresolved.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_eval_align_tokens(const cdd_token_t *tokens,
                                           size_t count, int is_msvc,
                                           unsigned long *out_align) {
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_align = 0;
  if (count == 0)
    return CDD_C_SUCCESS;
  if (count == 1 && tokens[0].kind == CDD_TOKEN_NUMBER &&
      tokens[0].length < 32) {
    char nb[32];
    memcpy(nb, tokens[0].start, tokens[0].length);
    nb[tokens[0].length] = '\0';
    *out_align = strtoul(nb, NULL, 0);
    return CDD_C_SUCCESS;
  }
  if (tokens[0].length == 6 && memcmp(tokens[0].start, "sizeof", 6) == 0 &&
      count >= 3 && tokens[1].kind == CDD_TOKEN_LPAREN &&
      tokens[count - 1].kind == CDD_TOKEN_RPAREN) {
    char ty[64];
    size_t pos = 0;
    int has_star = 0;
    for (k = 2; k + 1 < count; k++) {
      size_t need = tokens[k].length + (pos > 0 ? 1u : 0u);
      if (tokens[k].kind == CDD_TOKEN_STAR)
        has_star = 1;
      if (pos + need < sizeof(ty)) {
        if (pos > 0)
          ty[pos++] = ' ';
        memcpy(ty + pos, tokens[k].start, tokens[k].length);
        pos += tokens[k].length;
      }
    }
    ty[pos] = '\0';
    if (has_star) {
      *out_align = is_msvc ? 8UL : 4UL;
    } else {
      static const struct {
        const char *name;
        unsigned long align;
      } k_align_tbl[] = {{"size_t", 0},
                         {"ssize_t", 0},
                         {"intptr_t", 0},
                         {"uintptr_t", 0},
                         {"ptrdiff_t", 0},
                         {"int64_t", 8},
                         {"uint64_t", 8},
                         {"__int64", 8},
                         {"unsigned __int64", 8},
                         {"long long", 8},
                         {"unsigned long long", 8},
                         {"double", 8},
                         {"long double", 8},
                         {"int32_t", 4},
                         {"uint32_t", 4},
                         {"int", 4},
                         {"unsigned int", 4},
                         {"unsigned", 4},
                         {"long", 4},
                         {"unsigned long", 4},
                         {"float", 4},
                         {"int16_t", 2},
                         {"uint16_t", 2},
                         {"short", 2},
                         {"unsigned short", 2},
                         {"int8_t", 1},
                         {"uint8_t", 1},
                         {"char", 1},
                         {"unsigned char", 1},
                         {"signed char", 1}};
      size_t ai;
      for (ai = 0; ai < sizeof(k_align_tbl) / sizeof(k_align_tbl[0]); ai++) {
        if (strcmp(ty, k_align_tbl[ai].name) == 0) {
          *out_align = (k_align_tbl[ai].align == 0) ? (is_msvc ? 8UL : 4UL)
                                                    : k_align_tbl[ai].align;
          break;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Finds the declaration start token index preceding an attribute.
 *
 * @param[in] toks Base token array.
 * @param[in] attr_idx Attribute token index.
 * @param[out] out_decl_idx Receives start token index of enclosing declaration.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_find_decl_start(const cdd_token_t *toks,
                                         size_t attr_idx, size_t *out_decl_idx);
/**
 * @brief Prepends `prefix` onto `tok`'s pooled text.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] prefix String prefix to prepend.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_prepend_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
                                     const char *prefix);
/**
 * @brief Appends `suffix` onto `tok`'s pooled text.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] suffix String suffix to append.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_append_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
                                    const char *suffix);
/**
 * @brief Checks whether `tk` is a preprocessor directive token (`#...`).
 *
 * @param[in] tk Token to inspect.
 * @param[out] out_is_pp Receives 1 if `tk` is a preprocessor directive token, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t gnu_is_preproc_tok(const cdd_token_t *tk, int *out_is_pp);

/**
 * @brief Summary of the declaration enclosing an attribute token.
 */
struct gnu_decl_attr_info_t {
  size_t real_decl_idx; /**< First real declaration token index */
  size_t struct_kw_idx; /**< Index of `struct`/`union` token or `(size_t)-1` */
  size_t fn_lparen_idx; /**< Index of function param `(` when `is_fn_decl` */
  size_t end_idx;       /**< Index of terminating `;` or function `{` */
  int is_typedef;       /**< 1 if declaration contains `typedef` */
  int is_fn_decl;       /**< 1 if declaration is a function proto/definition */
  int is_void_fn;       /**< 1 if `is_fn_decl` with non-pointer `void` ret */
  int is_tag_only_agg;  /**< 1 if `struct`/`union` definition without var */
};

/**
 * @brief Checks whether any trivia node in `tr` contains a newline character.
 *
 * @param[in] tr Trivia linked list head.
 * @param[out] out_has_nl Receives 1 if a newline is present, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t gnu_trivia_has_newline(const cdd_trivia_t *tr,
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
 * @brief Checks whether `tok` is immediately preceded by a preprocessor
 * directive token with no intervening newline.
 *
 * @param[in] tree CST tree.
 * @param[in] tok Target token.
 * @param[out] out_needs_nl Receives 1 if a leading newline must be inserted
 * before `tok`, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t gnu_needs_newline_after_prev_preproc(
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

/**
 * @brief Checks whether `tk` is a preprocessor directive token (`#...`).
 *
 * @param[in] tk Token to inspect.
 * @param[out] out_is_pp Receives 1 if `tk` is a preprocessor directive token, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t gnu_is_preproc_tok(const cdd_token_t *tk, int *out_is_pp) {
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

/**
 * @brief Inspects the declaration starting at or after `decl_idx` to classify
 * `typedef`, `struct`/`union`, function declarations, and `void` return types.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total number of base tokens.
 * @param[in] decl_idx Candidate start token index.
 * @param[out] out_info Populated declaration classification structure.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t
gnu_inspect_decl_context(const cdd_token_t *toks, size_t total, size_t decl_idx,
                         struct gnu_decl_attr_info_t *out_info) {
  size_t k = decl_idx;
  size_t scan_start = decl_idx;
  int bd = 0;
  int pd = 0;
  size_t rbrace_pos = (size_t)-1;
  int saw_ident_after_rbrace = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  memset(out_info, 0, sizeof(*out_info));
  out_info->real_decl_idx = decl_idx;
  out_info->struct_kw_idx = (size_t)-1;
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
            size_t pv_b = bk;
            while (pv_b > 0 && toks[pv_b - 1].length == 0)
              pv_b--;
            if (pv_b == 0 || toks[pv_b - 1].kind == CDD_TOKEN_RPAREN ||
                toks[pv_b - 1].kind == CDD_TOKEN_SEMICOLON ||
                toks[pv_b - 1].kind == CDD_TOKEN_LBRACE ||
                toks[pv_b - 1].kind == CDD_TOKEN_RBRACE) {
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
      if (pd > 0)
        pd--;
      continue;
    }
    if (pd > 0)
      continue;

    if (tk->kind == CDD_TOKEN_SEMICOLON) {
      out_info->end_idx = k;
      break;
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

    if (!out_info->is_fn_decl && tk->kind == CDD_TOKEN_IDENTIFIER &&
        k + 1 < total && toks[k + 1].kind == CDD_TOKEN_LPAREN) {
      size_t rk;
      int saw_void = 0;
      int saw_star = 0;
      out_info->is_fn_decl = 1;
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

/**
 * @brief Rewrites `unsigned` / `unsigned int` bitfield members to `unsigned
 * char` on MSVC when a packed `struct` consists solely of `unsigned` bitfields
 * whose total bit width is `<= 8` (`sizeof(S) == 1`).
 *
 * @param[in,out] tree CST tree.
 * @param[in] decl_idx Start token index of struct declaration.
 * @param[in] semi_idx End `;` token index of struct declaration.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_rewrite_msvc_packed_bitfields(cdd_cst_tree_t *tree,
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

/**
 * @brief Standardizes GNU `\e` character/string escapes, `_Pragma("...")`
 * operators, and BSD/BusyBox shorthand attribute tokens (`__packed`, `PACKED`,
 * `__aligned`, `__dead2`, `__unused`, `__pure2`).
 *
 * @param[in,out] tree CST tree.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] is_iso_c89 Non-zero when targeting strict ISO C89 / OpenWatcom.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_standardize_bsd_and_escapes(cdd_cst_tree_t *tree,
                                                     int is_msvc,
                                                     int is_iso_c89) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!(is_msvc || is_iso_c89))
    return CDD_C_SUCCESS;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    /* 0. Strip `#pragma unroll` / `#pragma GCC` / `#pragma clang` on MSVC and
          strict ISO C89 / OpenWatcom */
    if (t->kind == CDD_TOKEN_PREPROC_PRAGMA && t->start[0] == '#') {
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

    /* 1. `_Pragma("...")` -> standalone `#pragma ...` directive */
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
      for (si = 1; si + 1 < st->length && bw + 1 < sizeof(body); si++) {
        if (st->start[si] == '\\' &&
            (st->start[si + 1] == '"' || st->start[si + 1] == '\\')) {
          si++;
        }
        body[bw++] = (char)st->start[si];
      }
      body[bw] = '\0';
      if ((bw >= 6 && memcmp(body, "unroll", 6) == 0 &&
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

    /* 3. BSD/BusyBox shorthand attributes (`__packed`, `PACKED`, `__aligned`,
          `__dead2`, `__unused`, `__pure2`) */
    if (t->kind == CDD_TOKEN_IDENTIFIER) {
      if (i > 0 && tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_RBRACE &&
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
          rc = gnu_eval_align_tokens(&tree->base_tokens->tokens[i + 2],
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
      } else if (t->length == 7 && memcmp(t->start, "__dead2", 7) == 0) {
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
static cdd_c_error_t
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
 * @brief Strips optional leading and trailing `__` from a GNU attribute name.
 *
 * @param[in] s Raw attribute identifier bytes.
 * @param[in] len Byte length.
 * @param[out] out Normalized name buffer.
 * @param[in] cap Buffer capacity.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_norm_attr_name(const uint8_t *s, size_t len, char *out,
                                        size_t cap) {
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

/**
 * @brief Finds the first token of the declaration containing `attr_idx`
 * (stepping backward across balanced `{ ... }` struct bodies and `(...)`
 * parameter lists).
 *
 * @param[in] toks Base token array.
 * @param[in] attr_idx Index of `__attribute__` token.
 * @param[out] out_decl_idx Receives index of declaration start token.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_find_decl_start(const cdd_token_t *toks,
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
          size_t pv_k = k;
          while (pv_k > 0 && toks[pv_k - 1].length == 0)
            pv_k--;
          if (pv_k == 0 || toks[pv_k - 1].kind == CDD_TOKEN_RPAREN ||
              toks[pv_k - 1].kind == CDD_TOKEN_SEMICOLON ||
              toks[pv_k - 1].kind == CDD_TOKEN_LBRACE ||
              toks[pv_k - 1].kind == CDD_TOKEN_RBRACE) {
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
    best = k;
  }
  *out_decl_idx = best;
  return CDD_C_SUCCESS;
}

/**
 * @brief Prepends `prefix` onto `tok`'s text in `tree`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] prefix Null-terminated prefix string.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_prepend_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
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

/**
 * @brief Appends `suffix` onto `tok`'s text in `tree`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] suffix Null-terminated suffix string.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_append_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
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
 * @brief Injects SAL `_Printf_format_string_ ` before 1-based parameter
 * `fmt_idx` of the function declaration starting at `decl_idx`.
 *
 * @param[in,out] tree CST tree.
 * @param[in] decl_idx Start token index of function declaration.
 * @param[in] attr_end End token index of attribute.
 * @param[in] fmt_idx 1-based parameter index of format string.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_inject_printf_sal(cdd_cst_tree_t *tree,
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

/**
 * @brief Appends MSVC `.CRT$XCU` initializer registration after a `constructor`
 * or `destructor` function declaration/definition.
 *
 * @param[in,out] tree CST tree.
 * @param[in] decl_idx Start token index of function.
 * @param[in] attr_end End token index of `__attribute__((...))`.
 * @param[in] is_dtor Non-zero for `destructor`, 0 for `constructor`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_emit_msvc_crt_xcu(cdd_cst_tree_t *tree,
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

/**
 * @brief Rewrites unescaped GNU `\e` escape sequences to octal `\033` inside a
 * string or character literal token.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok String or char token.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_lower_esc_e_token(cdd_cst_tree_t *tree,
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
static cdd_c_error_t gnu_classify_num_literal(const char *str, int *out_fits_64,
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
 * @brief Parsed function-like `#define` specification for strict C89 expansion.
 */
struct gnu_c89_macro_def_t {
  char name[64];       /**< Macro identifier */
  char params[16][48]; /**< Fixed parameter names */
  size_t num_params;   /**< Count of fixed parameters */
  int is_variadic;     /**< 1 if parameter list has `...` */
  int has_comma_paste; /**< 1 if body uses `, ##` comma elision */
  char *body;          /**< Heap-allocated cleaned replacement body */
};

/**
 * @brief Splices backslash-newlines and strips comments from raw `#define` text
 * while preserving string and character literals.
 *
 * @param[in] raw Raw `#define` bytes.
 * @param[in] len Byte length of `raw`.
 * @param[out] out_clean Receives heap-allocated cleaned string.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_clean_define_text(const uint8_t *raw, size_t len,
                                           char **out_clean) {
  char *buf = NULL;
  size_t r = 0;
  size_t w = 0;
  cdd_c_error_t rc;
  rc = gnu_malloc(len + 2, (void **)&buf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (r < len) {
    if (raw[r] == '\\' && r + 1 < len &&
        (raw[r + 1] == '\n' || raw[r + 1] == '\r')) {
      r++;
      if (raw[r] == '\r' && r + 1 < len && raw[r + 1] == '\n')
        r++;
      r++;
      if (w > 0 && buf[w - 1] != ' ' && buf[w - 1] != '\t')
        buf[w++] = ' ';
      continue;
    }
    if (raw[r] == '"' || raw[r] == '\'') {
      uint8_t q = raw[r];
      buf[w++] = (char)raw[r++];
      while (r < len) {
        if (raw[r] == '\\' && r + 1 < len) {
          if (raw[r + 1] == '\n' || raw[r + 1] == '\r') {
            r++;
            if (raw[r] == '\r' && r + 1 < len && raw[r + 1] == '\n')
              r++;
            r++;
            continue;
          }
          buf[w++] = (char)raw[r++];
          buf[w++] = (char)raw[r++];
          continue;
        }
        buf[w++] = (char)raw[r];
        if (raw[r++] == q)
          break;
      }
      continue;
    }
    if (raw[r] == '/' && r + 1 < len && raw[r + 1] == '*') {
      r += 2;
      while (r + 1 < len && !(raw[r] == '*' && raw[r + 1] == '/'))
        r++;
      if (r + 1 < len)
        r += 2;
      if (w > 0 && buf[w - 1] != ' ')
        buf[w++] = ' ';
      continue;
    }
    if (raw[r] == '/' && r + 1 < len && raw[r + 1] == '/') {
      r += 2;
      while (r < len && raw[r] != '\n' && raw[r] != '\r')
        r++;
      continue;
    }
    buf[w++] = (char)raw[r++];
  }
  while (w > 0 && (buf[w - 1] == ' ' || buf[w - 1] == '\t' ||
                   buf[w - 1] == '\n' || buf[w - 1] == '\r')) {
    w--;
  }
  buf[w] = '\0';
  *out_clean = buf;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `toks[id_idx]` (`NAME ( ... )` ending at `rp_idx`) is a
 * function prototype or function definition declarator rather than a macro
 * call.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total base token count.
 * @param[in] id_idx Macro identifier token index.
 * @param[in] rp_idx Matching `)` token index.
 * @param[out] out_is_decl Set to 1 if `id_idx` is a function declarator.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_is_fn_declarator_site(const cdd_token_t *toks,
                                               size_t total, size_t id_idx,
                                               size_t rp_idx,
                                               int *out_is_decl) {
  size_t nx = rp_idx + 1;
  size_t bk;
  int saw_ret_type = 0;
  cdd_c_error_t rc;
  *out_is_decl = 0;

  while (nx < total) {
    if (toks[nx].length != 0) {
      int is_pp = 0;
      rc = gnu_is_preproc_tok(&toks[nx], &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_pp)
        break;
    }
    nx++;
  }
  if (nx >= total || (toks[nx].kind != CDD_TOKEN_SEMICOLON &&
                      toks[nx].kind != CDD_TOKEN_LBRACE)) {
    return CDD_C_SUCCESS;
  }

  /* Inspect tokens before `id_idx` for a declaration return type */
  bk = id_idx;
  while (bk > 0) {
    const cdd_token_t *bt;
    int is_tkw = 0;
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
    if (bt->kind == CDD_TOKEN_SEMICOLON || bt->kind == CDD_TOKEN_LBRACE ||
        bt->kind == CDD_TOKEN_RBRACE) {
      break;
    }
    if (bt->kind == CDD_TOKEN_STAR)
      continue;
    rc = gnu_is_type_kw_tok(bt, &is_tkw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_tkw) {
      saw_ret_type = 1;
      continue;
    }
    if (bt->kind == CDD_TOKEN_IDENTIFIER) {
      saw_ret_type = 1;
      continue;
    }
    return CDD_C_SUCCESS;
  }

  if (!saw_ret_type)
    return CDD_C_SUCCESS;
  if (toks[nx].kind == CDD_TOKEN_LBRACE) {
    *out_is_decl = 1;
    return CDD_C_SUCCESS;
  }

  /* Followed by `;`: verify `( ... )` looks like a parameter declaration list
     rather than a binary expression `a * MACRO(x)` */
  {
    size_t pk;
    int pd = 0;
    size_t seg_toks = 0;
    int seg_has_tkw = 0;
    size_t total_ptoks = 0;
    const cdd_token_t *first_ptok = NULL;
    for (pk = id_idx + 2; pk < rp_idx; pk++) {
      const cdd_token_t *pt = &toks[pk];
      int is_tkw = 0;
      if (pt->kind == CDD_TOKEN_LPAREN) {
        pd++;
        continue;
      }
      if (pt->kind == CDD_TOKEN_RPAREN) {
        pd--;
        continue;
      }
      if (pd > 0)
        continue;
      if (pt->kind == CDD_TOKEN_STRING || pt->kind == CDD_TOKEN_CHAR ||
          pt->kind == CDD_TOKEN_NUMBER || pt->kind == CDD_TOKEN_PLUS ||
          pt->kind == CDD_TOKEN_MINUS || pt->kind == CDD_TOKEN_SLASH ||
          pt->kind == CDD_TOKEN_ASSIGN) {
        return CDD_C_SUCCESS;
      }
      if (pt->kind == CDD_TOKEN_COMMA) {
        if (!(seg_has_tkw || seg_toks >= 2))
          return CDD_C_SUCCESS;
        seg_toks = 0;
        seg_has_tkw = 0;
        continue;
      }
      if (!first_ptok)
        first_ptok = pt;
      total_ptoks++;
      seg_toks++;
      rc = gnu_is_type_kw_tok(pt, &is_tkw);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_tkw)
        seg_has_tkw = 1;
    }
    if (total_ptoks == 0) {
      *out_is_decl = 1;
    } else if (total_ptoks == 1) {
      int is_tkw = 0;
      rc = gnu_is_type_kw_tok(first_ptok, &is_tkw);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_tkw)
        *out_is_decl = 1;
    } else if (seg_has_tkw || seg_toks >= 2) {
      *out_is_decl = 1;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves a parameter or `__VA_ARGS__` identifier of length `id_len`
 * against `def`, storing its argument string in `*out_val` and setting
 * `*out_matched` to 1 on match.
 *
 * @param[in] def Macro definition.
 * @param[in] id Identifier bytes.
 * @param[in] id_len Identifier length.
 * @param[in] args Fixed argument values.
 * @param[in] num_args Number of arguments passed at call site.
 * @param[in] vargs Variadic argument tail string.
 * @param[out] out_val Receives resolved replacement string on match.
 * @param[out] out_matched Receives 1 if `id` matched a parameter or
 * `__VA_ARGS__`, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t
gnu_lookup_c89_macro_param(const struct gnu_c89_macro_def_t *def,
                           const char *id, size_t id_len, char (*args)[4096],
                           size_t num_args, const char *vargs,
                           const char **out_val, int *out_matched) {
  size_t pi;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_val = NULL;
  *out_matched = 0;
  if (def->is_variadic && id_len == 11 && memcmp(id, "__VA_ARGS__", 11) == 0) {
    *out_val = vargs;
    *out_matched = 1;
    return CDD_C_SUCCESS;
  }
  for (pi = 0; pi < def->num_params; pi++) {
    if (strlen(def->params[pi]) == id_len &&
        memcmp(def->params[pi], id, id_len) == 0) {
      *out_val = (pi < num_args) ? args[pi] : "";
      *out_matched = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Substitutes fixed parameters, `__VA_ARGS__`, `, ##` comma elision,
 * `##` token pasting, and `#param` stringification into `def->body`.
 *
 * @param[in] def Parsed macro definition.
 * @param[in] args Fixed argument strings.
 * @param[in] num_args Number of arguments provided.
 * @param[in] vargs Variadic argument string.
 * @param[out] out_exp Receives heap-allocated expanded macro text.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
gnu_sub_c89_macro_body(const struct gnu_c89_macro_def_t *def,
                       char (*args)[4096], size_t num_args, const char *vargs,
                       char **out_exp) {
  const char *b = def->body;
  size_t blen = strlen(b);
  size_t cap = blen * 2 + strlen(vargs) * 2 + 1024;
  char *out = NULL;
  size_t r = 0;
  size_t w = 0;
  size_t pi;
  cdd_c_error_t rc;

  for (pi = 0; pi < num_args && pi < 16; pi++) {
    cap += strlen(args[pi]) * 3 + 16;
  }
  rc = gnu_malloc(cap, (void **)&out);
  if (rc != CDD_C_SUCCESS)
    return rc;

  while (b[r] != '\0' && w + 8 < cap) {
    /* Preserve string and char literals verbatim */
    if (b[r] == '"' || b[r] == '\'') {
      char q = b[r];
      out[w++] = b[r++];
      while (b[r] != '\0' && w + 4 < cap) {
        if (b[r] == '\\' && b[r + 1] != '\0') {
          out[w++] = b[r++];
          out[w++] = b[r++];
          continue;
        }
        out[w++] = b[r];
        if (b[r++] == q)
          break;
      }
      continue;
    }

    /* `, ## param` / `, ## __VA_ARGS__` / `, __VA_ARGS__` comma elision */
    if (b[r] == ',') {
      size_t look = r + 1;
      while (b[look] == ' ' || b[look] == '\t')
        look++;
      if (b[look] == '#' && b[look + 1] == '#') {
        size_t id_s;
        const char *pval = NULL;
        int matched_p = 0;
        look += 2;
        while (b[look] == ' ' || b[look] == '\t')
          look++;
        id_s = look;
        while (isalnum((unsigned char)b[look]) || b[look] == '_')
          look++;
        if (look > id_s) {
          rc = gnu_lookup_c89_macro_param(def, b + id_s, look - id_s, args,
                                          num_args, vargs, &pval, &matched_p);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(out);
            return rc;
          }
        }
        if (matched_p) {
          if (pval[0] != '\0') {
            size_t pl = strlen(pval);
            if (w + 2 + pl < cap) {
              out[w++] = ',';
              out[w++] = ' ';
              memcpy(out + w, pval, pl);
              w += pl;
            }
          }
          r = look;
          continue;
        }
      } else if (def->is_variadic &&
                 strncmp(b + look, "__VA_ARGS__", 11) == 0 &&
                 !isalnum((unsigned char)b[look + 11]) && b[look + 11] != '_') {
        if (vargs[0] != '\0') {
          size_t vl = strlen(vargs);
          if (w + 2 + vl < cap) {
            out[w++] = ',';
            out[w++] = ' ';
            memcpy(out + w, vargs, vl);
            w += vl;
          }
        }
        r = look + 11;
        continue;
      }
    }

    /* Standalone `##` paste operator with non-identifier LHS */
    if (b[r] == '#' && b[r + 1] == '#') {
      size_t look = r + 2;
      size_t id_s;
      const char *pval = NULL;
      while (w > 0 && (out[w - 1] == ' ' || out[w - 1] == '\t'))
        w--;
      while (b[look] == ' ' || b[look] == '\t')
        look++;
      id_s = look;
      while (isalnum((unsigned char)b[look]) || b[look] == '_')
        look++;
      if (look > id_s) {
        int matched_p = 0;
        rc = gnu_lookup_c89_macro_param(def, b + id_s, look - id_s, args,
                                        num_args, vargs, &pval, &matched_p);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out);
          return rc;
        }
        if (matched_p) {
          size_t pl = strlen(pval);
          if (w + pl < cap) {
            memcpy(out + w, pval, pl);
            w += pl;
          }
        } else if (w + (look - id_s) < cap) {
          memcpy(out + w, b + id_s, look - id_s);
          w += (look - id_s);
        }
        r = look;
      } else {
        r += 2;
      }
      continue;
    }

    /* `#param` stringification */
    if (b[r] == '#') {
      size_t look = r + 1;
      size_t id_s;
      const char *pval = NULL;
      int matched_p = 0;
      while (b[look] == ' ' || b[look] == '\t')
        look++;
      id_s = look;
      while (isalnum((unsigned char)b[look]) || b[look] == '_')
        look++;
      if (look > id_s) {
        rc = gnu_lookup_c89_macro_param(def, b + id_s, look - id_s, args,
                                        num_args, vargs, &pval, &matched_p);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out);
          return rc;
        }
      }
      if (matched_p) {
        size_t si;
        out[w++] = '"';
        for (si = 0; pval[si] != '\0' && w + 4 < cap; si++) {
          if (pval[si] == '"' || pval[si] == '\\')
            out[w++] = '\\';
          out[w++] = pval[si];
        }
        out[w++] = '"';
        r = look;
        continue;
      }
    }

    /* Identifier / parameter / `LHS ## RHS` paste chain */
    if (isalpha((unsigned char)b[r]) || b[r] == '_') {
      size_t id_s = r;
      size_t peek;
      const char *pval = NULL;
      int matched_id = 0;
      while (isalnum((unsigned char)b[r]) || b[r] == '_')
        r++;
      peek = r;
      while (b[peek] == ' ' || b[peek] == '\t')
        peek++;
      if (b[peek] == '#' && b[peek + 1] == '#') {
        int matched_lhs = 0;
        rc = gnu_lookup_c89_macro_param(def, b + id_s, r - id_s, args, num_args,
                                        vargs, &pval, &matched_lhs);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(out);
          return rc;
        }
        if (matched_lhs) {
          size_t pl = strlen(pval);
          if (w + pl < cap) {
            memcpy(out + w, pval, pl);
            w += pl;
          }
        } else if (w + (r - id_s) < cap) {
          memcpy(out + w, b + id_s, r - id_s);
          w += (r - id_s);
        }
        while (b[peek] == '#' && b[peek + 1] == '#') {
          size_t rhs_s;
          const char *rval = NULL;
          peek += 2;
          while (b[peek] == ' ' || b[peek] == '\t')
            peek++;
          rhs_s = peek;
          while (isalnum((unsigned char)b[peek]) || b[peek] == '_')
            peek++;
          if (peek > rhs_s) {
            int matched_rhs = 0;
            rc = gnu_lookup_c89_macro_param(def, b + rhs_s, peek - rhs_s, args,
                                            num_args, vargs, &rval,
                                            &matched_rhs);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(out);
              return rc;
            }
            if (matched_rhs) {
              size_t rl = strlen(rval);
              if (w + rl < cap) {
                memcpy(out + w, rval, rl);
                w += rl;
              }
            } else if (w + (peek - rhs_s) < cap) {
              memcpy(out + w, b + rhs_s, peek - rhs_s);
              w += (peek - rhs_s);
            }
          }
          r = peek;
          while (b[peek] == ' ' || b[peek] == '\t')
            peek++;
        }
        continue;
      }

      rc = gnu_lookup_c89_macro_param(def, b + id_s, r - id_s, args, num_args,
                                      vargs, &pval, &matched_id);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(out);
        return rc;
      }
      if (matched_id) {
        size_t pl = strlen(pval);
        if (w + pl < cap) {
          memcpy(out + w, pval, pl);
          w += pl;
        }
      } else if (w + (r - id_s) < cap) {
        memcpy(out + w, b + id_s, r - id_s);
        w += (r - id_s);
      }
      continue;
    }

    out[w++] = b[r++];
  }
  out[w] = '\0';
  *out_exp = out;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `body` contains unbalanced `{`/`}` or `(`/`)` delimiters
 * outside string and character literals.
 *
 * @param[in] body Cleaned macro replacement body string.
 * @param[out] out_unbal Receives 1 if braces or parentheses are unbalanced,
 * else 0.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_macro_body_has_unbalanced_delims(const char *body,
                                                          int *out_unbal) {
  size_t k = 0;
  int bd = 0;
  int pd = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (body[k] != '\0') {
    char c = body[k];
    if (c == '"' || c == '\'') {
      char q = c;
      k++;
      while (body[k] != '\0') {
        if (body[k] == '\\' && body[k + 1] != '\0') {
          k += 2;
          continue;
        }
        if (body[k++] == q)
          break;
      }
      continue;
    }
    if (c == '{') {
      bd++;
    } else if (c == '}') {
      bd--;
      if (bd < 0) {
        *out_unbal = 1;
        return CDD_C_SUCCESS;
      }
    } else if (c == '(') {
      pd++;
    } else if (c == ')') {
      pd--;
      if (pd < 0) {
        *out_unbal = 1;
        return CDD_C_SUCCESS;
      }
    }
    k++;
  }
  *out_unbal = (bd != 0 || pd != 0) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if another `#define` directive in `toks` defines `name`.
 *
 * @param[in] toks Token list for the translation unit.
 * @param[in] self_idx Token index of the current `#define`.
 * @param[in] name Macro identifier to look for.
 * @param[out] out_has Receives 1 if another `#define` defines `name`, else 0.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_has_other_define_of_name(const cdd_token_list_t *toks,
                                                  size_t self_idx,
                                                  const char *name,
                                                  int *out_has) {
  size_t nl = strlen(name);
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (k = 0; k < toks->size; k++) {
    const cdd_token_t *t = &toks->tokens[k];
    const char *p;
    size_t len;
    size_t pos = 1;
    if (k == self_idx || t->kind != CDD_TOKEN_PREPROC_DEFINE)
      continue;
    p = (const char *)t->start;
    len = t->length;
    while (p[pos] == ' ' || p[pos] == '\t')
      pos++;
    pos += 6;
    while (pos < len && (p[pos] == ' ' || p[pos] == '\t'))
      pos++;
    if (pos + nl <= len && memcmp(p + pos, name, nl) == 0 &&
        (pos + nl == len ||
         (!isalnum((unsigned char)p[pos + nl]) && p[pos + nl] != '_'))) {
      *out_has = 1;
      return CDD_C_SUCCESS;
    }
  }
  *out_has = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Expands function-like macro call sites for strict ISO C89 / OpenWatcom
 * without pointer subtraction, supporting multi-argument macros, `##` token
 * pasting, declarator protection, and CST re-synchronization.
 *
 * @param[in,out] tree CST tree.
 * @param[out] out_did_expand Set to 1 if any macro call site was expanded.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t gnu_expand_c89_macros(cdd_cst_tree_t *tree,
                                           int *out_did_expand) {
  size_t i;
  int pp_depth = 0;
  cdd_c_error_t rc;
  *out_did_expand = 0;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *dt = &tree->base_tokens->tokens[i];
    char *clean = NULL;
    struct gnu_c89_macro_def_t def;
    size_t p_i = 0;
    size_t dlen;
    size_t ms;
    int valid_params = 1;

    if (dt->kind == CDD_TOKEN_PREPROC_IFDEF ||
        dt->kind == CDD_TOKEN_PREPROC_IFNDEF) {
      pp_depth++;
      continue;
    }
    if (dt->kind == CDD_TOKEN_PREPROC_ENDIF) {
      if (pp_depth > 0)
        pp_depth--;
      continue;
    }
    if (dt->kind != CDD_TOKEN_PREPROC_DEFINE || dt->length == 0)
      continue;
    rc = gnu_clean_define_text(dt->start, dt->length, &clean);
    if (rc != CDD_C_SUCCESS)
      return rc;
    dlen = strlen(clean);
    memset(&def, 0, sizeof(def));

    while (p_i < dlen && clean[p_i] != ' ' && clean[p_i] != '\t')
      p_i++;
    while (p_i < dlen && (clean[p_i] == ' ' || clean[p_i] == '\t'))
      p_i++;
    ms = p_i;
    while (p_i < dlen &&
           (isalnum((unsigned char)clean[p_i]) || clean[p_i] == '_'))
      p_i++;
    if (!(p_i > ms && p_i - ms < sizeof(def.name) && p_i < dlen &&
          clean[p_i] == '(')) {
      C_CDD_FREE(clean);
      continue;
    }
    memcpy(def.name, clean + ms, p_i - ms);
    def.name[p_i - ms] = '\0';
    p_i++;

    while (p_i < dlen && clean[p_i] != ')') {
      size_t ps;
      while (clean[p_i] == ' ' || clean[p_i] == '\t')
        p_i++;
      if (clean[p_i] == ')')
        break;
      if (p_i + 3 <= dlen && memcmp(clean + p_i, "...", 3) == 0) {
        def.is_variadic = 1;
        p_i += 3;
        while (p_i < dlen && (clean[p_i] == ' ' || clean[p_i] == '\t'))
          p_i++;
        break;
      }
      ps = p_i;
      while (p_i < dlen &&
             (isalnum((unsigned char)clean[p_i]) || clean[p_i] == '_'))
        p_i++;
      if (p_i == ps || def.num_params >= 16 ||
          (p_i - ps) >= sizeof(def.params[0])) {
        valid_params = 0;
        break;
      }
      memcpy(def.params[def.num_params], clean + ps, p_i - ps);
      def.params[def.num_params][p_i - ps] = '\0';
      def.num_params++;
      while (p_i < dlen && (clean[p_i] == ' ' || clean[p_i] == '\t'))
        p_i++;
      if (p_i < dlen && clean[p_i] == ',') {
        p_i++;
      } else if (p_i < dlen && clean[p_i] != ')') {
        valid_params = 0;
        break;
      }
    }

    if (!valid_params || p_i >= dlen || clean[p_i] != ')') {
      C_CDD_FREE(clean);
      continue;
    }
    p_i++;
    while (p_i < dlen && (clean[p_i] == ' ' || clean[p_i] == '\t'))
      p_i++;
    {
      int unbal_body = 0;
      int has_other_def = 0;
      def.body = clean + p_i;
      rc = gnu_macro_body_has_unbalanced_delims(def.body, &unbal_body);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(clean);
        return rc;
      }
      if (unbal_body) {
        C_CDD_FREE(clean);
        continue;
      }
      if (strstr(def.body, "##") != NULL) {
        const char *cp = strchr(def.body, ',');
        while (cp != NULL) {
          const char *q = cp + 1;
          while (*q == ' ' || *q == '\t')
            q++;
          if (q[0] == '#' && q[1] == '#') {
            def.has_comma_paste = 1;
            break;
          }
          cp = strchr(cp + 1, ',');
        }
      }

      rc = gnu_has_other_define_of_name(tree->base_tokens, i, def.name,
                                        &has_other_def);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(clean);
        return rc;
      }
      if (pp_depth > 0 && ((!def.is_variadic && !def.has_comma_paste &&
                            strchr(def.body, '{') == NULL) ||
                           has_other_def)) {
        C_CDD_FREE(clean);
        continue;
      }
    }

    if (def.body[0] != '\0' || def.is_variadic) {
      size_t ci;
      size_t mnl = strlen(def.name);
      int call_bd = 0;
      for (ci = 0; ci <= i; ci++) {
        if (tree->base_tokens->tokens[ci].kind == CDD_TOKEN_LBRACE)
          call_bd++;
        else if (tree->base_tokens->tokens[ci].kind == CDD_TOKEN_RBRACE &&
                 call_bd > 0)
          call_bd--;
      }
      for (ci = i + 1; ci + 1 < tree->base_tokens->size; ci++) {
        cdd_token_t *ct = &tree->base_tokens->tokens[ci];
        size_t lp_idx;
        int is_pp = 0;
        if (ct->kind == CDD_TOKEN_LBRACE) {
          call_bd++;
          continue;
        }
        if (ct->kind == CDD_TOKEN_RBRACE) {
          if (call_bd > 0)
            call_bd--;
          continue;
        }
        rc = gnu_is_preproc_tok(ct, &is_pp);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(clean);
          return rc;
        }
        if (is_pp) {
          const char *up = (const char *)ct->start;
          size_t ul = ct->length;
          size_t ui = 0;
          if (ui < ul && up[ui] == '#')
            ui++;
          while (ui < ul && (up[ui] == ' ' || up[ui] == '\t'))
            ui++;
          if (ui + 5 < ul && memcmp(up + ui, "undef", 5) == 0 &&
              (up[ui + 5] == ' ' || up[ui + 5] == '\t')) {
            ui += 5;
            while (ui < ul && (up[ui] == ' ' || up[ui] == '\t'))
              ui++;
            if (ui + mnl <= ul && memcmp(up + ui, def.name, mnl) == 0 &&
                (ui + mnl == ul || (!isalnum((unsigned char)up[ui + mnl]) &&
                                    up[ui + mnl] != '_'))) {
              break;
            }
          }
        }
        if (ct->kind != CDD_TOKEN_IDENTIFIER || ct->length != mnl ||
            memcmp(ct->start, def.name, mnl) != 0) {
          continue;
        }
        lp_idx = ci + 1;
        if (tree->base_tokens->tokens[lp_idx].kind != CDD_TOKEN_LPAREN) {
          continue;
        }

        {
          size_t rp = 0;
          int pd = 0;
          int bd = 0;
          int kd = 0;
          size_t ak;
          size_t arg_starts[17];
          size_t arg_ends[17];
          size_t num_args = 0;
          size_t cur_s = lp_idx + 1;
          int has_tok_in_call = 0;
          int is_decl = 0;

          for (ak = lp_idx; ak < tree->base_tokens->size; ak++) {
            const cdd_token_t *atk = &tree->base_tokens->tokens[ak];
            if (atk->length == 0)
              continue;
            if (ak > lp_idx && !(pd == 1 && bd == 0 && kd == 0 &&
                                 atk->kind == CDD_TOKEN_RPAREN)) {
              has_tok_in_call = 1;
            }
            if (atk->kind == CDD_TOKEN_LPAREN) {
              pd++;
            } else if (atk->kind == CDD_TOKEN_RPAREN) {
              pd--;
              if (pd == 0) {
                rp = ak;
                break;
              }
            } else if (atk->kind == CDD_TOKEN_LBRACE) {
              bd++;
            } else if (atk->kind == CDD_TOKEN_RBRACE) {
              if (bd > 0)
                bd--;
            } else if (atk->kind == CDD_TOKEN_LBRACKET) {
              kd++;
            } else if (atk->kind == CDD_TOKEN_RBRACKET) {
              if (kd > 0)
                kd--;
            } else if (pd == 1 && bd == 0 && kd == 0 &&
                       atk->kind == CDD_TOKEN_COMMA) {
              if (def.is_variadic && num_args == def.num_params) {
                /* Keep remaining commas inside variadic tail */
              } else if (def.has_comma_paste && !def.is_variadic &&
                         def.num_params > 0 && num_args + 1 == def.num_params) {
                /* Keep remaining commas inside trailing comma-paste param */
              } else if (num_args < 16) {
                arg_starts[num_args] = cur_s;
                arg_ends[num_args] = ak;
                num_args++;
                cur_s = ak + 1;
              } else {
                num_args++;
              }
            }
          }

          if (rp <= lp_idx)
            continue;

          rc = gnu_is_fn_declarator_site(tree->base_tokens->tokens,
                                         tree->base_tokens->size, ci, rp,
                                         &is_decl);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(clean);
            return rc;
          }
          if (is_decl) {
            ci = rp;
            continue;
          }

          if (has_tok_in_call) {
            if (num_args < 17) {
              arg_starts[num_args] = cur_s;
              arg_ends[num_args] = rp;
            }
            num_args++;
          }

          /* Arity check */
          if (!def.is_variadic && !def.has_comma_paste) {
            if (def.num_params == 0) {
              if (num_args != 0)
                continue;
            } else if (!(num_args == def.num_params ||
                         (def.num_params == 1 && num_args == 0))) {
              continue;
            }
          } else if (def.has_comma_paste && !def.is_variadic) {
            if (def.num_params > 0 && num_args + 1 < def.num_params)
              continue;
          } else {
            if (def.num_params > 0 && num_args < def.num_params)
              continue;
          }

          {
            char(*args)[4096] = NULL;
            char *vargs = NULL;
            char *exp_str = NULL;
            const char *pooled_exp = NULL;
            size_t pi_a;
            size_t wipe_c;

            rc = gnu_malloc(16u * 4096u, (void **)&args);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(clean);
              return rc;
            }
            rc = gnu_malloc(8192u, (void **)&vargs);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(args);
              C_CDD_FREE(clean);
              return rc;
            }
            memset(args, 0, 16u * 4096u);
            vargs[0] = '\0';

            for (pi_a = 0; pi_a < def.num_params && pi_a < num_args; pi_a++) {
              if (arg_ends[pi_a] > arg_starts[pi_a]) {
                rc = gnu_tokens_to_str(
                    &tree->base_tokens->tokens[arg_starts[pi_a]],
                    arg_ends[pi_a] - arg_starts[pi_a], args[pi_a],
                    sizeof(args[pi_a]));
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(vargs);
                  C_CDD_FREE(args);
                  C_CDD_FREE(clean);
                  return rc;
                }
              }
            }
            if (def.is_variadic && num_args > def.num_params &&
                arg_ends[def.num_params] > arg_starts[def.num_params]) {
              rc = gnu_tokens_to_str(
                  &tree->base_tokens->tokens[arg_starts[def.num_params]],
                  arg_ends[def.num_params] - arg_starts[def.num_params], vargs,
                  8192u);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(vargs);
                C_CDD_FREE(args);
                C_CDD_FREE(clean);
                return rc;
              }
            }

            rc = gnu_sub_c89_macro_body(&def, args, num_args, vargs, &exp_str);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(vargs);
              C_CDD_FREE(args);
              C_CDD_FREE(clean);
              return rc;
            }
            C_CDD_FREE(vargs);
            C_CDD_FREE(args);
            rc = cdd_pool_string_safe(tree, exp_str, &pooled_exp);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(exp_str);
              C_CDD_FREE(clean);
              return rc;
            }
            C_CDD_FREE(exp_str);
            rc = replace_token_with_text(tree, ct, CDD_TOKEN_IDENTIFIER,
                                         pooled_exp, strlen(pooled_exp));
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(clean);
              return rc;
            }
            for (wipe_c = ci + 1; wipe_c <= rp; wipe_c++) {
              rc = replace_token_with_text(tree,
                                           &tree->base_tokens->tokens[wipe_c],
                                           CDD_TOKEN_OTHER, "", 0);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(clean);
                return rc;
              }
            }
            if (call_bd == 0 && strchr(pooled_exp, '{') != NULL) {
              size_t af_rp = rp + 1;
              if (af_rp < tree->base_tokens->size &&
                  tree->base_tokens->tokens[af_rp].kind !=
                      CDD_TOKEN_SEMICOLON) {
                *out_did_expand = 1;
              }
            }
            ci = rp;
          }
        }
      }
    }
    C_CDD_FREE(clean);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Standardizes GNU type and macro extensions (named variadic macros,
 * `__int128`, decimal/half floats, `__complex__`, `typeof`, `__auto_type`, and
 * `__attribute__`) using semantic context.
 *
 * @param[in,out] tree CST tree to transform.
 * @param[in,out] gctx Optional GNU standardizer context.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t gnu_standardize_types_ctx(cdd_cst_tree_t *tree,
                                        struct gnu_standardizer_ctx_t *gctx) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  struct gnu_standardizer_ctx_t local_ctx;
  struct gnu_standardizer_ctx_t *ctx_p = gctx;
  int saw_variadic_macro = 0;
  int saw_fn_macro = 0;

  if (!ctx_p) {
    memset(&local_ctx, 0, sizeof(local_ctx));
    ctx_p = &local_ctx;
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
      int is_unqual =
          (tok->length == 13 || tok->length == 15 || tok->length == 17);
      if (ctx_p->config &&
          ctx_p->config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN &&
          ctx_p->config->msvc_ver >= 1939 && !ctx_p->config->target_c89 &&
          !ctx_p->config->target_c99) {
        const char *kw = is_unqual ? "typeof_unqual" : "typeof";
        rc = replace_token_with_text(tree, tok, CDD_TOKEN_KEYWORD_TYPEOF, kw,
                                     strlen(kw));
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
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
            i = rparen_idx;
          }
        }
      }
    } else if (tok->kind == CDD_TOKEN_KEYWORD___AUTO_TYPE) {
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
        for (j = i + 1;
             j < tree->base_tokens->size &&
             tree->base_tokens->tokens[j].kind != CDD_TOKEN_SEMICOLON;
             j++) {
          if (tree->base_tokens->tokens[j].kind == CDD_TOKEN_ASSIGN) {
            size_t rhs_end = j + 1;
            int d = 0;
            while (rhs_end < tree->base_tokens->size) {
              enum cdd_token_kind_t rk =
                  tree->base_tokens->tokens[rhs_end].kind;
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
      if (i + 2 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN &&
          tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_LPAREN) {
        size_t attr_end = 0;
        int lp_cnt = 2;
        size_t scan_k;
        for (scan_k = i + 3; scan_k < tree->base_tokens->size; scan_k++) {
          if (tree->base_tokens->tokens[scan_k].kind == CDD_TOKEN_LPAREN)
            lp_cnt++;
          else if (tree->base_tokens->tokens[scan_k].kind == CDD_TOKEN_RPAREN) {
            lp_cnt--;
            if (lp_cnt == 0) {
              attr_end = scan_k;
              break;
            }
          }
        }
        if (attr_end > i + 3) {
          int is_msvc = 0;
          int is_iso_c89 = 0;
          int is_iso_c99 = 0;
          int inside_declspec = 0;
          int emit_in_place_before_pp = 0;
          int prev_is_agg_kw = 0;
          size_t decl_idx = i;
          size_t item_s = i + 3;
          int has_cleanup_only = 0;
          struct gnu_decl_attr_info_t dinfo;

          if (ctx_p->config) {
            rc = gnu_is_msvc_target(ctx_p->config, &is_msvc);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = gnu_is_strict_iso_c89(ctx_p->config, &is_iso_c89);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (ctx_p->config->target_profile == CDD_TARGET_PROFILE_ISO_C99 ||
                ctx_p->config->target_c99) {
              is_iso_c99 = 1;
            }
          }

          /* Detect `__declspec(__attribute__((noinline)))` (`C2485`) and
             `struct __attribute__((aligned(N))) { ... }` */
          {
            size_t pv = i;
            while (pv > 0 && tree->base_tokens->tokens[pv - 1].length == 0)
              pv--;
            if (pv > 0) {
              const cdd_token_t *ptk = &tree->base_tokens->tokens[pv - 1];
              if (ptk->kind == CDD_TOKEN_KEYWORD_STRUCT ||
                  (ptk->length == 5 && memcmp(ptk->start, "union", 5) == 0)) {
                prev_is_agg_kw = 1;
              } else if (ptk->kind == CDD_TOKEN_LPAREN) {
                size_t pv2 = pv - 1;
                if (pv2 > 0 &&
                    tree->base_tokens->tokens[pv2 - 1].length == 10 &&
                    memcmp(tree->base_tokens->tokens[pv2 - 1].start,
                           "__declspec", 10) == 0) {
                  inside_declspec = 1;
                }
              }
            }
          }

          rc = gnu_find_decl_start(tree->base_tokens->tokens, i, &decl_idx);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (decl_idx == i && attr_end + 1 < tree->base_tokens->size) {
            size_t nx_d = attr_end + 1;
            int nx_is_pp = 0;
            rc =
                gnu_is_preproc_tok(&tree->base_tokens->tokens[nx_d], &nx_is_pp);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (nx_is_pp) {
              emit_in_place_before_pp = 1;
            } else {
              decl_idx = nx_d;
            }
          }
          rc = gnu_inspect_decl_context(tree->base_tokens->tokens,
                                        tree->base_tokens->size, decl_idx,
                                        &dinfo);
          if (rc != CDD_C_SUCCESS)
            return rc;

          /* Check if single `cleanup(fn)` / `__cleanup__(fn)`: leave for
             `gnu_standardize_unroll_ctx`. */
          {
            char anm0[64];
            rc = gnu_norm_attr_name(tree->base_tokens->tokens[i + 3].start,
                                    tree->base_tokens->tokens[i + 3].length,
                                    anm0, sizeof(anm0));
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (strcmp(anm0, "cleanup") == 0)
              has_cleanup_only = 1;
          }
          if (has_cleanup_only)
            continue;

          /* Preserve exact legacy single-arg `aligned(N)` CST splice on
             default non-MSVC, non-C89/C99 object declarations so existing
             node-OOM tests hold while excluding typedefs, functions, and
             tag-only struct/union declarations (`7c`). */
          if (!is_msvc && !is_iso_c89 && !is_iso_c99 && !inside_declspec &&
              !emit_in_place_before_pp && !dinfo.is_typedef &&
              !dinfo.is_fn_decl && !dinfo.is_tag_only_agg && !prev_is_agg_kw &&
              attr_end == i + 8 &&
              tree->base_tokens->tokens[i + 4].kind == CDD_TOKEN_LPAREN &&
              tree->base_tokens->tokens[i + 6].kind == CDD_TOKEN_RPAREN) {
            char anm_al[64];
            rc = gnu_norm_attr_name(tree->base_tokens->tokens[i + 3].start,
                                    tree->base_tokens->tokens[i + 3].length,
                                    anm_al, sizeof(anm_al));
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (strcmp(anm_al, "aligned") == 0) {
              size_t child_idx;
              cdd_cst_node_t *owning_node = NULL;
              char snip[160];
              rc = gnu_find_node(tree->root, tok, &child_idx, &owning_node);
              if (rc != CDD_C_SUCCESS)
                return rc;
              CDD_SNPRINTF(
                  snip, sizeof(snip), "_Alignas(%.*s)",
                  (int)tree->base_tokens->tokens[i + 5].length,
                  (const char *)tree->base_tokens->tokens[i + 5].start);
              rc =
                  gnu_splice_snippet_at(tree, &owning_node, child_idx, 9, snip);
              if (rc != CDD_C_SUCCESS)
                return rc;
              tok->kind = CDD_TOKEN_OTHER;
              i = attr_end;
              continue;
            }
          }

          /* Walk comma-separated items inside `__attribute__(( ... ))` */
          {
            const char *inline_repl = NULL;
            char inline_dyn[256];
            int did_action = 0;
            size_t item_Count = 0;
            inline_dyn[0] = '\0';

            while (item_s < attr_end - 1) {
              size_t item_e = item_s;
              int pd = 0;
              char aname[64];
              while (item_e < attr_end - 1) {
                if (tree->base_tokens->tokens[item_e].kind == CDD_TOKEN_LPAREN)
                  pd++;
                else if (tree->base_tokens->tokens[item_e].kind ==
                         CDD_TOKEN_RPAREN) {
                  pd--;
                } else if (pd == 0 && tree->base_tokens->tokens[item_e].kind ==
                                          CDD_TOKEN_COMMA) {
                  break;
                }
                item_e++;
              }
              if (item_e > item_s) {
                cdd_token_t *at = &tree->base_tokens->tokens[item_s];
                item_Count++;
                rc = gnu_norm_attr_name(at->start, at->length, aname,
                                        sizeof(aname));
                if (rc != CDD_C_SUCCESS)
                  return rc;

                if (strcmp(aname, "packed") == 0) {
                  size_t push_idx = decl_idx;
                  size_t k_semi;
                  size_t found_semi = tree->base_tokens->size;
                  int bd = 0;
                  rc = gnu_prepend_tok(tree,
                                       &tree->base_tokens->tokens[push_idx],
                                       "\n#pragma pack(push, 1)\n");
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  for (k_semi = i; k_semi < tree->base_tokens->size; k_semi++) {
                    if (tree->base_tokens->tokens[k_semi].kind ==
                        CDD_TOKEN_LBRACE)
                      bd++;
                    else if (tree->base_tokens->tokens[k_semi].kind ==
                             CDD_TOKEN_RBRACE)
                      bd--;
                    else if (bd == 0 &&
                             tree->base_tokens->tokens[k_semi].kind ==
                                 CDD_TOKEN_SEMICOLON) {
                      found_semi = k_semi;
                      rc = gnu_append_tok(tree,
                                          &tree->base_tokens->tokens[k_semi],
                                          "\n#pragma pack(pop)\n");
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      break;
                    }
                  }
                  if (is_msvc && found_semi < tree->base_tokens->size) {
                    rc = gnu_rewrite_msvc_packed_bitfields(tree, decl_idx,
                                                           found_semi);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                  inline_repl = "";
                  did_action = 1;
                } else if (strcmp(aname, "aligned") == 0) {
                  char al_val[64];
                  int al_all_digits = 1;
                  size_t ak;
                  al_val[0] = '\0';
                  if (item_s + 2 < item_e &&
                      tree->base_tokens->tokens[item_s + 1].kind ==
                          CDD_TOKEN_LPAREN) {
                    size_t av_s = item_s + 2;
                    size_t av_e = av_s;
                    int apd = 1;
                    for (;;) {
                      if (tree->base_tokens->tokens[av_e].kind ==
                          CDD_TOKEN_LPAREN)
                        apd++;
                      else if (tree->base_tokens->tokens[av_e].kind ==
                               CDD_TOKEN_RPAREN) {
                        apd--;
                        if (apd == 0)
                          break;
                      }
                      av_e++;
                    }
                    if (av_e > av_s) {
                      unsigned long eval_al = 0;
                      rc = gnu_eval_align_tokens(
                          &tree->base_tokens->tokens[av_s], av_e - av_s,
                          is_msvc, &eval_al);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      if (eval_al > 0) {
                        CDD_SNPRINTF(al_val, sizeof(al_val), "%lu", eval_al);
                      } else {
                        size_t pos_a = 0;
                        size_t tk_i;
                        for (tk_i = av_s; tk_i < av_e; tk_i++) {
                          size_t tl = tree->base_tokens->tokens[tk_i].length;
                          if (pos_a > 0 && pos_a + 1 < sizeof(al_val))
                            al_val[pos_a++] = ' ';
                          if (pos_a + tl < sizeof(al_val)) {
                            memcpy(al_val + pos_a,
                                   tree->base_tokens->tokens[tk_i].start, tl);
                            pos_a += tl;
                          }
                        }
                        al_val[pos_a] = '\0';
                      }
                    }
                  }
                  if (al_val[0] == '\0') {
                    CDD_SNPRINTF(al_val, sizeof(al_val), "16");
                  }
                  for (ak = 0; al_val[ak] != '\0'; ak++) {
                    if (!isdigit((unsigned char)al_val[ak])) {
                      al_all_digits = 0;
                      break;
                    }
                  }
                  if (dinfo.is_fn_decl) {
                    /* Never emit `_Alignas` or `__declspec(align)` on functions
                       (`7c`) */
                    if (is_msvc) {
                      inline_repl = "";
                    } else {
                      CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                                   "/* aligned(%s) */", al_val);
                      inline_repl = inline_dyn;
                    }
                  } else if (dinfo.is_typedef) {
                    /* Never emit `_Alignas` inside `typedef` (`C7704`, `7c`) */
                    if (is_msvc && al_all_digits &&
                        dinfo.struct_kw_idx != (size_t)-1 &&
                        !emit_in_place_before_pp) {
                      char dspec[96];
                      CDD_SNPRINTF(dspec, sizeof(dspec),
                                   "__declspec(align(%s)) ", al_val);
                      rc = gnu_prepend_tok(
                          tree, &tree->base_tokens->tokens[dinfo.struct_kw_idx],
                          dspec);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      inline_repl = "";
                    } else if (is_msvc) {
                      inline_repl = "";
                    } else {
                      CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                                   "/* aligned(%s) */", al_val);
                      inline_repl = inline_dyn;
                    }
                  } else if (is_msvc) {
                    if (al_all_digits) {
                      if (emit_in_place_before_pp) {
                        CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                                     "__declspec(align(%s))", al_val);
                        inline_repl = inline_dyn;
                      } else {
                        char dspec[96];
                        CDD_SNPRINTF(dspec, sizeof(dspec),
                                     "__declspec(align(%s)) ", al_val);
                        rc = gnu_prepend_tok(
                            tree, &tree->base_tokens->tokens[decl_idx], dspec);
                        if (rc != CDD_C_SUCCESS)
                          return rc;
                        inline_repl = "";
                      }
                    } else if (!prev_is_agg_kw && !dinfo.is_tag_only_agg &&
                               ctx_p->config->target_profile ==
                                   CDD_TARGET_PROFILE_MSVC_MODERN &&
                               !ctx_p->config->target_c89 &&
                               !ctx_p->config->target_c99) {
                      CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                                   "_Alignas(%s)", al_val);
                      inline_repl = inline_dyn;
                    } else {
                      CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                                   "/* aligned(%s) */", al_val);
                      inline_repl = inline_dyn;
                    }
                  } else if (is_iso_c89 || is_iso_c99 ||
                             dinfo.is_tag_only_agg) {
                    CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn),
                                 "/* aligned(%s) */", al_val);
                    inline_repl = inline_dyn;
                  } else if (prev_is_agg_kw) {
                    char aspec[96];
                    CDD_SNPRINTF(aspec, sizeof(aspec), "_Alignas(%s) ", al_val);
                    rc = gnu_prepend_tok(
                        tree, &tree->base_tokens->tokens[decl_idx], aspec);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    inline_repl = "";
                  } else {
                    CDD_SNPRINTF(inline_dyn, sizeof(inline_dyn), "_Alignas(%s)",
                                 al_val);
                    inline_repl = inline_dyn;
                  }
                  did_action = 1;
                } else if (strcmp(aname, "noreturn") == 0) {
                  if (inside_declspec) {
                    inline_repl = "noreturn";
                  } else if (is_msvc) {
                    if ((dinfo.is_fn_decl && !dinfo.is_void_fn) ||
                        dinfo.is_typedef) {
                      /* Avoid MSVC `C4646` on non-`void` return functions */
                      inline_repl = "";
                    } else if (emit_in_place_before_pp) {
                      inline_repl =
                          (dinfo.is_fn_decl && i > dinfo.fn_lparen_idx)
                              ? ""
                              : "__declspec(noreturn)";
                    } else {
                      rc = gnu_prepend_tok(tree,
                                           &tree->base_tokens->tokens[decl_idx],
                                           "__declspec(noreturn) ");
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      inline_repl = "";
                    }
                  } else if (is_iso_c89 || is_iso_c99 || dinfo.is_typedef) {
                    inline_repl = "/* noreturn */";
                  } else if (emit_in_place_before_pp) {
                    inline_repl = (dinfo.is_fn_decl && i > dinfo.fn_lparen_idx)
                                      ? "/* noreturn */"
                                      : "_Noreturn";
                  } else if (dinfo.is_fn_decl && i > dinfo.fn_lparen_idx) {
                    rc = gnu_prepend_tok(tree,
                                         &tree->base_tokens->tokens[decl_idx],
                                         "_Noreturn ");
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    inline_repl = "";
                  } else {
                    inline_repl = "_Noreturn";
                  }
                  did_action = 1;
                } else if (strcmp(aname, "noinline") == 0) {
                  if (inside_declspec) {
                    inline_repl = "noinline";
                    did_action = 1;
                  } else if (is_msvc) {
                    if (emit_in_place_before_pp) {
                      inline_repl =
                          (dinfo.is_fn_decl && i > dinfo.fn_lparen_idx)
                              ? ""
                              : "__declspec(noinline)";
                    } else {
                      rc = gnu_prepend_tok(tree,
                                           &tree->base_tokens->tokens[decl_idx],
                                           "__declspec(noinline) ");
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      inline_repl = "";
                    }
                    did_action = 1;
                  } else {
                    inline_repl = "/* noinline */";
                  }
                } else if (strcmp(aname, "always_inline") == 0) {
                  if (inside_declspec) {
                    inline_repl = "";
                    did_action = 1;
                  } else if (is_msvc) {
                    size_t ki;
                    size_t scan_lim =
                        (dinfo.is_fn_decl && dinfo.fn_lparen_idx > attr_end)
                            ? dinfo.fn_lparen_idx
                            : attr_end;
                    if (!dinfo.is_fn_decl) {
                      size_t ek = attr_end + 1;
                      while (ek < tree->base_tokens->size &&
                             tree->base_tokens->tokens[ek].kind !=
                                 CDD_TOKEN_LPAREN &&
                             tree->base_tokens->tokens[ek].kind !=
                                 CDD_TOKEN_SEMICOLON &&
                             tree->base_tokens->tokens[ek].kind !=
                                 CDD_TOKEN_LBRACE) {
                        int ek_is_pp = 0;
                        rc = gnu_is_preproc_tok(&tree->base_tokens->tokens[ek],
                                                &ek_is_pp);
                        if (rc != CDD_C_SUCCESS)
                          return rc;
                        if (ek_is_pp)
                          break;
                        ek++;
                      }
                      scan_lim = ek;
                    }
                    for (ki = decl_idx < i ? decl_idx : i; ki < scan_lim;
                         ki++) {
                      cdd_token_t *itk;
                      if (ki >= i && ki <= attr_end)
                        continue;
                      itk = &tree->base_tokens->tokens[ki];
                      if (itk->kind == CDD_TOKEN_IDENTIFIER &&
                          ((itk->length == 6 &&
                            memcmp(itk->start, "inline", 6) == 0) ||
                           (itk->length == 8 &&
                            memcmp(itk->start, "__inline", 8) == 0) ||
                           (itk->length == 10 &&
                            memcmp(itk->start, "__inline__", 10) == 0) ||
                           (itk->length == 13 &&
                            memcmp(itk->start, "__forceinline", 13) == 0))) {
                        if (ki > attr_end) {
                          cdd_trivia_t *tr = itk->leading_trivia;
                          while (tr) {
                            cdd_trivia_t *nxt = tr->next;
                            C_CDD_FREE(tr);
                            tr = nxt;
                          }
                          itk->leading_trivia = NULL;
                        }
                        rc = replace_token_with_text(tree, itk, itk->kind, "",
                                                     0);
                        if (rc != CDD_C_SUCCESS)
                          return rc;
                      }
                    }
                    if (emit_in_place_before_pp) {
                      inline_repl =
                          (dinfo.is_fn_decl && i > dinfo.fn_lparen_idx)
                              ? ""
                              : "__forceinline";
                    } else if (!dinfo.is_fn_decl || i < dinfo.fn_lparen_idx) {
                      inline_repl = "__forceinline";
                    } else {
                      rc = gnu_prepend_tok(tree,
                                           &tree->base_tokens->tokens[decl_idx],
                                           "__forceinline ");
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      inline_repl = "";
                    }
                    did_action = 1;
                  } else {
                    inline_repl = "/* always_inline */";
                  }
                } else if (strcmp(aname, "visibility") == 0) {
                  /* Strip `visibility("...")` cleanly (`7e`, avoiding MSVC
                     `C2375` against unannotated public header prototypes) */
                  inline_repl = is_msvc ? "" : "/* attribute */";
                  did_action = 1;
                } else if (strcmp(aname, "deprecated") == 0) {
                  if (inside_declspec) {
                    inline_repl = "deprecated";
                    did_action = 1;
                  } else if (is_msvc) {
                    if (emit_in_place_before_pp) {
                      inline_repl =
                          (dinfo.is_fn_decl && i > dinfo.fn_lparen_idx)
                              ? ""
                              : "__declspec(deprecated)";
                    } else {
                      rc = gnu_prepend_tok(tree,
                                           &tree->base_tokens->tokens[decl_idx],
                                           "__declspec(deprecated) ");
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      inline_repl = "";
                    }
                    did_action = 1;
                  }
                } else if (strcmp(aname, "section") == 0 && is_msvc &&
                           item_s + 2 < item_e &&
                           tree->base_tokens->tokens[item_s + 2].kind ==
                               CDD_TOKEN_STRING) {
                  char s_spec[128];
                  cdd_token_t *st = &tree->base_tokens->tokens[item_s + 2];
                  CDD_SNPRINTF(s_spec, sizeof(s_spec),
                               "__declspec(allocate(%.*s)) ", (int)st->length,
                               (const char *)st->start);
                  rc = gnu_prepend_tok(
                      tree, &tree->base_tokens->tokens[decl_idx], s_spec);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  inline_repl = "";
                  did_action = 1;
                } else if (strcmp(aname, "warn_unused_result") == 0 &&
                           is_msvc) {
                  rc = gnu_prepend_tok(tree,
                                       &tree->base_tokens->tokens[decl_idx],
                                       "_Check_return_ ");
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  inline_repl = "";
                  did_action = 1;
                } else if (strcmp(aname, "format") == 0 &&
                           item_s + 4 < item_e) {
                  char archetype[32];
                  cdd_token_t *arch_t = &tree->base_tokens->tokens[item_s + 2];
                  rc = gnu_norm_attr_name(arch_t->start, arch_t->length,
                                          archetype, sizeof(archetype));
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (is_msvc && strcmp(archetype, "printf") == 0 &&
                      tree->base_tokens->tokens[item_s + 4].kind ==
                          CDD_TOKEN_NUMBER) {
                    char fnum[16];
                    size_t fl = tree->base_tokens->tokens[item_s + 4].length;
                    if (fl >= sizeof(fnum))
                      fl = sizeof(fnum) - 1;
                    memcpy(fnum, tree->base_tokens->tokens[item_s + 4].start,
                           fl);
                    fnum[fl] = '\0';
                    rc = gnu_inject_printf_sal(tree, decl_idx, attr_end,
                                               atoi(fnum));
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    inline_repl = "";
                  } else {
                    inline_repl = "/* attribute */";
                  }
                  did_action = 1;
                } else if ((strcmp(aname, "constructor") == 0 ||
                            strcmp(aname, "destructor") == 0) &&
                           is_msvc) {
                  rc = gnu_emit_msvc_crt_xcu(
                      tree, decl_idx, attr_end,
                      strcmp(aname, "destructor") == 0 ? 1 : 0);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  inline_repl = "";
                  did_action = 1;
                } else if (strcmp(aname, "vector_size") == 0) {
                  inline_repl = "";
                  did_action = 1;
                } else if (strcmp(aname, "mode") == 0 && item_s + 2 < item_e) {
                  char mnorm[16];
                  cdd_token_t *mv = &tree->base_tokens->tokens[item_s + 2];
                  rc = gnu_norm_attr_name(mv->start, mv->length, mnorm,
                                          sizeof(mnorm));
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (strcmp(mnorm, "QI") == 0)
                    inline_repl = "/* mode(QI) -> int8_t */";
                  else if (strcmp(mnorm, "HI") == 0)
                    inline_repl = "/* mode(HI) -> int16_t */";
                  else if (strcmp(mnorm, "SI") == 0)
                    inline_repl = "/* mode(SI) -> int32_t */";
                  else if (strcmp(mnorm, "DI") == 0)
                    inline_repl = "/* mode(DI) -> int64_t */";
                  else if (strcmp(mnorm, "TI") == 0)
                    inline_repl = "/* mode(TI) -> int128_t */";
                  else
                    inline_repl = "";
                  did_action = 1;
                } else if (strcmp(aname, "unused") == 0) {
                  inline_repl = "/* unused */";
                  did_action = 1;
                } else if (strcmp(aname, "transparent_union") == 0) {
                  inline_repl = "/* transparent_union */";
                  did_action = 1;
                }
              }
              item_s = (item_e < attr_end - 1) ? (item_e + 1) : item_e;
            }

            if (!did_action) {
              if (item_Count == 1 && attr_end == i + 5) {
                cdd_token_t *attr = &tree->base_tokens->tokens[i + 3];
                char *heap_buf = NULL;
                const char *pooled = NULL;
                rc = gnu_malloc(attr->length + 7, (void **)&heap_buf);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                memcpy(heap_buf, "/* ", 3);
                memcpy(heap_buf + 3, attr->start, attr->length);
                memcpy(heap_buf + 3 + attr->length, " */", 3);
                heap_buf[6 + attr->length] = '\0';
                rc = cdd_pool_string_safe(tree, heap_buf, &pooled);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(heap_buf);
                  return rc;
                }
                C_CDD_FREE(heap_buf);
                inline_repl = pooled;
              } else {
                inline_repl = "/* attribute */";
              }
            } else if (inline_repl == inline_dyn) {
              const char *pooled_d = NULL;
              rc = cdd_pool_string_safe(tree, inline_dyn, &pooled_d);
              if (rc != CDD_C_SUCCESS)
                return rc;
              inline_repl = pooled_d;
            }

            {
              int need_nl_pre = 0;
              size_t wipe;
              int has_nl_to_pp = 1;
              if (inline_repl[0] != '\0') {
                rc = gnu_needs_newline_after_prev_preproc(tree, tok,
                                                          &need_nl_pre);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              rc = replace_token_with_text(tree, tok, tok->kind, inline_repl,
                                           strlen(inline_repl));
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (need_nl_pre) {
                rc = gnu_prepend_tok(tree, tok, "\n");
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              if (attr_end + 1 < tree->base_tokens->size) {
                has_nl_to_pp = 0;
                rc = gnu_trivia_has_newline(
                    tree->base_tokens->tokens[attr_end + 1].leading_trivia,
                    &has_nl_to_pp);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (!has_nl_to_pp) {
                  rc = gnu_trivia_has_newline(
                      tree->base_tokens->tokens[attr_end].trailing_trivia,
                      &has_nl_to_pp);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
              }
              for (wipe = i + 1; wipe <= attr_end; wipe++) {
                rc = replace_token_with_text(tree,
                                             &tree->base_tokens->tokens[wipe],
                                             CDD_TOKEN_OTHER, "", 0);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              if (attr_end + 1 < tree->base_tokens->size) {
                int next_is_pp = 0;
                rc = gnu_is_preproc_tok(
                    &tree->base_tokens->tokens[attr_end + 1], &next_is_pp);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (next_is_pp && !has_nl_to_pp) {
                  int prev_pp_nl = 0;
                  rc = gnu_needs_newline_after_prev_preproc(
                      tree, &tree->base_tokens->tokens[attr_end + 1],
                      &prev_pp_nl);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (!prev_pp_nl) {
                    rc = gnu_append_tok(
                        tree, &tree->base_tokens->tokens[attr_end], "\n");
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                }
              }
            }
            i = attr_end;
          }
        }
      }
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
    rc = gnu_standardize_bsd_and_escapes(tree, bsd_msvc, bsd_c89);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Standardizes GNU type and macro extensions without external context.
 *
 * @param[in,out] tree CST tree to transform.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t gnu_standardize_types(cdd_cst_tree_t *tree) {
  return gnu_standardize_types_ctx(tree, NULL);
}
