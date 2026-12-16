/**
 * @file c_lowering_modern.c
 * @brief C99/C11/C23 lowering passes required on both Legacy and Modern MSVC.
 */

/* clang-format off */
#include "c_lowering_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_modern.c`. */
#define C_LOW_FILE_SALT 0x10000
#endif

static cdd_c_error_t c_low_is_storage_spec_tok(struct c_lowering_ctx_t *ctx,
                                               const cdd_token_t *tok,
                                               int *out_is_st);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_storage_spec_tok`. */
#define c_low_is_storage_spec_tok(ctx, tok, out_is_st)                         \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_storage_spec_tok((ctx), (tok), (out_is_st)))
#endif

/**
 * @brief Lowers a `noreturn` attribute/keyword token span
 * `[start_idx..end_idx]` to `lead_kw`, moving postfix specifiers to leading
 * declaration position and omitting `__declspec(noreturn)` on non-`void` MSVC
 * functions (`C4646`).
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] start_idx Inclusive start token index of the noreturn specifier.
 * @param[in] end_idx Inclusive end token index of the noreturn specifier.
 * @param[in] lead_kw Desired leading keyword (`"__declspec(noreturn)"`,
 * `"_Noreturn"`, or `""`).
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t c_low_apply_noreturn_span(struct c_lowering_ctx_t *ctx,
                                        size_t start_idx, size_t end_idx,
                                        const char *lead_kw) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t decl_start = start_idx;
  size_t fn_lparen = (size_t)-1;
  size_t k;
  int saw_void = 0;
  int saw_star = 0;
  int is_void_ret = 1;
  int is_postfix = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (decl_start > 0) {
    const cdd_token_t *pt = &tree->base_tokens->tokens[decl_start - 1];
    if (pt->kind == CDD_TOKEN_SEMICOLON || pt->kind == CDD_TOKEN_LBRACE ||
        pt->kind == CDD_TOKEN_RBRACE ||
        (pt->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
         pt->kind <= CDD_TOKEN_PREPROC_PRAGMA) ||
        (pt->kind == CDD_TOKEN_OTHER && pt->length > 0)) {
      break;
    }
    decl_start--;
  }
  while (decl_start < start_idx &&
         tree->base_tokens->tokens[decl_start].length == 0) {
    decl_start++;
  }
  for (k = decl_start; k < tree->base_tokens->size; k++) {
    const cdd_token_t *kt = &tree->base_tokens->tokens[k];
    if (k >= start_idx && k <= end_idx)
      continue;
    if (kt->kind == CDD_TOKEN_SEMICOLON || kt->kind == CDD_TOKEN_LBRACE)
      break;
    if (kt->kind == CDD_TOKEN_LPAREN && k > decl_start &&
        tree->base_tokens->tokens[k - 1].kind == CDD_TOKEN_IDENTIFIER &&
        !(tree->base_tokens->tokens[k - 1].length == 10 &&
          memcmp(tree->base_tokens->tokens[k - 1].start, "__declspec", 10) ==
              0) &&
        !(tree->base_tokens->tokens[k - 1].length == 13 &&
          memcmp(tree->base_tokens->tokens[k - 1].start, "__attribute__", 13) ==
              0)) {
      fn_lparen = k;
      break;
    }
  }
  if (fn_lparen != (size_t)-1) {
    size_t fn_name_i = fn_lparen - 1;
    is_postfix = (fn_lparen < start_idx) ? 1 : 0;
    for (k = decl_start; k < fn_name_i; k++) {
      const cdd_token_t *rt = &tree->base_tokens->tokens[k];
      if (k >= start_idx && k <= end_idx)
        continue;
      if (rt->kind == CDD_TOKEN_STAR)
        saw_star = 1;
      else if (rt->length == 4 && memcmp(rt->start, "void", 4) == 0)
        saw_void = 1;
    }
    is_void_ret = (saw_void && !saw_star) ? 1 : 0;
  }
  if (ctx->is_msvc && !is_void_ret)
    lead_kw = "";
  if (lead_kw[0] == '\0') {
    return c_low_replace_span(tree, start_idx, end_idx, "");
  }
  if (is_postfix) {
    cdd_token_t *dtok = &tree->base_tokens->tokens[decl_start];
    struct c_low_strbuf_t pb;
    const char *pooled = NULL;
    rc = c_low_replace_span(tree, start_idx, end_idx, "");
    if (rc != CDD_C_SUCCESS)
      return rc;
    memset(&pb, 0, sizeof(pb));
    rc = c_low_sb_append_n(&pb, 2, lead_kw, " ");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&pb));
    }
    rc = c_low_sb_append_len(&pb, (const char *)dtok->start, dtok->length);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&pb));
    }
    rc = cdd_pool_string_safe(tree, pb.data, &pooled);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&pb));
    }
    rc = c_low_sb_free(&pb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return replace_token_with_text(tree, dtok, dtok->kind, pooled,
                                   strlen(pooled));
  }
  return c_low_replace_span(tree, start_idx, end_idx, lead_kw);
}

/*
 * @brief Checks whether token `tok` represents a C identifier.
 *
 * @param[in] tok Pointer to token to inspect.
 * @param[out] out_is_id Receives 1 if `tok` is a valid C identifier token, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_is_ident_tok)(const cdd_token_t *tok, int *out_is_id) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (tok->length == 0) {
    *out_is_id = 0;
    return CDD_C_SUCCESS;
  }
  if (tok->kind == CDD_TOKEN_IDENTIFIER) {
    *out_is_id = (isalpha((unsigned char)tok->start[0]) ||
                  strchr("_$", (char)tok->start[0]) != NULL)
                     ? 1
                     : 0;
    return CDD_C_SUCCESS;
  }
  *out_is_id = C_LOW_IS_CPP_IDENT_KW(tok->kind);
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks whether token `tok` is a preprocessor directive token.
 *
 * @param[in] tok Pointer to token to inspect.
 * @param[out] out_is_pp Receives 1 if `tok` is a `#...` directive token, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_is_pp_tok)(const cdd_token_t *tok, int *out_is_pp) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (tok->length == 0) {
    *out_is_pp = 0;
    return CDD_C_SUCCESS;
  }
  *out_is_pp = ((tok->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
                 tok->kind <= CDD_TOKEN_PREPROC_PRAGMA) ||
                tok->start[0] == '#')
                   ? 1
                   : 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks whether token `tok` is a C CVR qualifier.
 *
 * @param[in] tok Pointer to token to inspect.
 * @param[out] out_is_cvr Receives 1 if `tok` is a CVR qualifier token, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_is_cvr_qual_tok)(const cdd_token_t *tok, int *out_is_cvr) {
  static const char *const k_cvr[] = {"const",    "__const",    "__const__",
                                      "volatile", "__volatile", "__volatile__",
                                      "restrict", "__restrict", "__restrict__"};
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_cvr = 0;
  for (i = 0; i < sizeof(k_cvr) / sizeof(k_cvr[0]); i++) {
    size_t kl = strlen(k_cvr[i]);
    if (tok->length == kl && memcmp(tok->start, k_cvr[i], kl) == 0) {
      *out_is_cvr = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Steps `idx` backward across any wiped (`length == 0`) tokens.
 *
 * @param[in] toks Base token array.
 * @param[in] idx Starting cursor index.
 * @param[out] out_idx Receives adjusted cursor index.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_prev_nz)(const cdd_token_t *toks, size_t idx,
                             size_t *out_idx) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (idx > 0 && toks[idx - 1].length == 0)
    idx--;
  *out_idx = idx;
  return CDD_C_SUCCESS;
}

/*
 * @brief Advances `idx` forward across any wiped (`length == 0`) tokens.
 *
 * @param[in] toks Base token array.
 * @param[in] idx Starting cursor index.
 * @param[in] limit Exclusive upper bound.
 * @param[out] out_idx Receives first index `>= idx` with `length > 0`, or
 * `limit`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_next_nz)(const cdd_token_t *toks, size_t idx, size_t limit,
                             size_t *out_idx) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (idx < limit && toks[idx].length == 0)
    idx++;
  *out_idx = idx;
  return CDD_C_SUCCESS;
}

/*
 * @brief Scans forward from `start` up to `limit` to find the end of a
 * comma-separated initializer/argument item at nesting depth 0.
 *
 * @param[in] toks Base token array.
 * @param[in] start Inclusive start token index of the item.
 * @param[in] limit Exclusive upper bound token index.
 * @param[in] stop_at_pp Non-zero to also stop at top-level `#...` directives.
 * @param[out] out_end Receives exclusive end token index of the item.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_scan_init_item_end)(const cdd_token_t *toks, size_t start,
                                        size_t limit, int stop_at_pp,
                                        size_t *out_end) {
  size_t ee = start;
  int epd = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (ee < limit) {
    int delta = C_LOW_TOK_NEST_DELTA(toks[ee].kind);
    if (delta > 0) {
      epd++;
    } else if (delta < 0) {
      if (epd > 0)
        epd--;
    } else if (epd == 0) {
      int is_pp = 0;
      if (toks[ee].kind != CDD_TOKEN_COMMA && stop_at_pp) {
        rc = c_low_is_pp_tok(&toks[ee], &is_pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (toks[ee].kind == CDD_TOKEN_COMMA || is_pp)
        break;
    }
    ee++;
  }
  *out_end = ee;
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks whether token `tok`'s text exactly equals NUL-terminated `str`.
 *
 * @param[in] tok Token to compare.
 * @param[in] str Expected NUL-terminated string.
 * @param[out] out_eq Receives 1 if `tok` matches `str`, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_tok_eq)(const cdd_token_t *tok, const char *str,
                            int *out_eq) {
  size_t slen = strlen(str);
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_eq = (tok->length == slen && memcmp(tok->start, str, slen) == 0) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks whether token `tok`'s text begins with NUL-terminated `prefix`.
 *
 * @param[in] tok Token to inspect.
 * @param[in] prefix Expected prefix string.
 * @param[out] out_sw Receives 1 if `tok` starts with `prefix`, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_tok_starts_with)(const cdd_token_t *tok, const char *prefix,
                                     int *out_sw) {
  size_t plen = strlen(prefix);
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_sw =
      (tok->length >= plen && memcmp(tok->start, prefix, plen) == 0) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Advances `p` past horizontal whitespace (`' '` and `'\t'`) in
 * `s[0..len)`.
 *
 * @param[in] s Character buffer.
 * @param[in] p Starting offset.
 * @param[in] len Buffer length.
 * @param[out] out_p Receives first offset `>= p` that is `len` or non-hspace.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_skip_hspace)(const char *s, size_t p, size_t len,
                                 size_t *out_p) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (p < len && (s[p] == ' ' || s[p] == '\t'))
    p++;
  *out_p = p;
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks whether `word` occurs at `s + pos` within `s[0..len)` bounded
 * by non-identifier characters on both sides.
 *
 * @param[in] s Character buffer.
 * @param[in] len Buffer length.
 * @param[in] pos Candidate start offset.
 * @param[in] word NUL-terminated identifier/keyword to match.
 * @param[out] out_has Receives 1 if `word` matches at `pos`, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_has_word_at)(const char *s, size_t len, size_t pos,
                                 const char *word, int *out_has) {
  size_t wlen = strlen(word);
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has = 0;
  if (pos + wlen > len || memcmp(s + pos, word, wlen) != 0)
    return CDD_C_SUCCESS;
  if (pos > 0 && C_LOW_IS_ID_CHAR(s[pos - 1]))
    return CDD_C_SUCCESS;
  if (pos + wlen < len && C_LOW_IS_ID_CHAR(s[pos + wlen]))
    return CDD_C_SUCCESS;
  *out_has = 1;
  return CDD_C_SUCCESS;
}

/*
 * @brief Advances past a single- or double-quoted literal starting at `s[p]`
 * within `s[0..len)`, respecting backslash escapes.
 *
 * @param[in] s Character buffer (`s[p]` must be `'"'` or `'\''`).
 * @param[in] p Index of opening quote character.
 * @param[in] len Buffer length.
 * @param[out] out_p Receives offset after closing quote, or `len` if unclosed.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_scan_quoted)(const char *s, size_t p, size_t len,
                                 size_t *out_p) {
  char q;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  q = s[p++];
  while (p < len) {
    if (s[p] == '\\' && p + 1 < len) {
      p += 2;
      continue;
    }
    if (s[p] == q) {
      *out_p = p + 1;
      return CDD_C_SUCCESS;
    }
    p++;
  }
  *out_p = p;
  return CDD_C_SUCCESS;
}

/*
 * @brief Advances `idx` forward across any wiped (`length == 0`) or
 * preprocessor (`#...`) tokens up to `limit`.
 *
 * @param[in] toks Base token array.
 * @param[in] idx Starting token index.
 * @param[in] limit Exclusive upper bound.
 * @param[out] out_idx Receives first non-empty non-preprocessor token index.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_next_code_tok)(const cdd_token_t *toks, size_t idx,
                                   size_t limit, size_t *out_idx) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (idx < limit) {
    if (toks[idx].length > 0) {
      int is_pp = 0;
      rc = c_low_is_pp_tok(&toks[idx], &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_pp)
        break;
    }
    idx++;
  }
  *out_idx = idx;
  return CDD_C_SUCCESS;
}

/*
 * @brief Given `toks[open_idx]` is `(` or `[`, finds the matching closing `)`
 * or `]` up to `limit`.
 *
 * @param[in] toks Base token array.
 * @param[in] open_idx Index of opening `(` or `[` token.
 * @param[in] limit Exclusive upper bound.
 * @param[out] out_close Receives index of matching closing delimiter, or
 * `limit`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_find_matching_delim)(const cdd_token_t *toks,
                                         size_t open_idx, size_t limit,
                                         size_t *out_close) {
  enum cdd_token_kind_t ok = toks[open_idx].kind;
  enum cdd_token_kind_t ck =
      (ok == CDD_TOKEN_LPAREN) ? CDD_TOKEN_RPAREN : CDD_TOKEN_RBRACKET;
  int d = 1;
  size_t p = open_idx + 1;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (p < limit) {
    if (toks[p].kind == ok)
      d++;
    else if (toks[p].kind == ck) {
      d--;
      if (d == 0) {
        *out_close = p;
        return CDD_C_SUCCESS;
      }
    }
    p++;
  }
  *out_close = limit;
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `toks[lb_idx]` opens a `struct`, `union`, or (when
 * `allow_enum != 0`) `enum` aggregate definition body.
 *
 * @param[in] toks Base token array.
 * @param[in] lb_idx Index of `{` token.
 * @param[in] allow_enum Non-zero to also treat `enum [Tag] {` as aggregate.
 * @param[out] out_is_enum Optional flag set to 1 if `enum` body.
 * @param[out] out_is_agg Receives 1 if aggregate/enum definition `{`, 0 else.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_lbrace_is_agg)(const cdd_token_t *toks, size_t lb_idx,
                                   int allow_enum, int *out_is_enum,
                                   int *out_is_agg) {
  size_t pk = 0;
  int step;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_agg = 0;
  if (out_is_enum)
    *out_is_enum = 0;
  rc = c_low_prev_nz(toks, lb_idx, &pk);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (step = 0; step < 2 && pk > 0; step++) {
    const cdd_token_t *pt = &toks[pk - 1];
    if (allow_enum && pt->length == 4 && memcmp(pt->start, "enum", 4) == 0) {
      if (out_is_enum)
        *out_is_enum = 1;
      *out_is_agg = 1;
      return CDD_C_SUCCESS;
    }
    if (pt->kind == CDD_TOKEN_KEYWORD_STRUCT ||
        (pt->length == 5 && memcmp(pt->start, "union", 5) == 0)) {
      *out_is_agg = 1;
      return CDD_C_SUCCESS;
    }
    rc = c_low_prev_nz(toks, pk - 1, &pk);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a string fragment into `buf`.
 *
 * @param[in,out] buf Destination buffer.
 * @param[in,out] io_len Current string length in `buf`.
 * @param[in] str Fragment to append.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_buf_cat(char *buf, size_t *io_len, const char *str) {
  size_t sl = strlen(str);
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  memcpy(buf + *io_len, str, sl);
  *io_len += sl;
  buf[*io_len] = '\0';
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_buf_cat`. */
#define c_low_buf_cat(buf, io_len, str)                                        \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_buf_cat((buf), (io_len), (str)))
#endif

/**
 * @brief Checks whether token `t`'s bounded slice contains `needle`.
 *
 * @param[in] t Token to inspect.
 * @param[in] needle Substring to match.
 * @param[out] out_has Receives 1 if found within `t->length`, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_tok_contains(const cdd_token_t *t,
                                        const char *needle, int *out_has) {
  size_t nlen = strlen(needle);
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has = 0;
  for (k = 0; k + nlen <= t->length; k++) {
    if (memcmp(t->start + k, needle, nlen) == 0) {
      *out_has = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_tok_contains`. */
#define c_low_tok_contains(t, needle, out_has)                                 \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_tok_contains((t), (needle), (out_has)))
#endif

/**
 * @brief Strips whitespace and newline trivia nodes while preserving comments.
 *
 * @param[in,out] head_ptr Address of trivia list head pointer.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_strip_ws_trivia(cdd_trivia_t **head_ptr) {
  cdd_trivia_t *cur = *head_ptr;
  cdd_trivia_t *prev = NULL;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (cur) {
    cdd_trivia_t *nxt = cur->next;
    if (cur->kind == TRIVIA_WHITESPACE ||
        (cur->kind == TRIVIA_NEWLINE &&
         !(prev && prev->kind == TRIVIA_LINE_COMMENT))) {
      if (prev)
        prev->next = nxt;
      else
        *head_ptr = nxt;
      C_CDD_FREE(cur);
    } else {
      prev = cur;
    }
    cur = nxt;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Looks up an optional symbol in `scope` outward, setting `*out_sym` to
 * NULL when not found while percolating fault-injection errors.
 *
 * @param[in] scope Starting lexical scope (may be NULL).
 * @param[in] name Symbol identifier name.
 * @param[in] kind Symbol namespace/kind to match.
 * @param[out] out_sym Resolved symbol pointer or NULL.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
cdd_c_error_t(c_low_opt_scope_lookup)(const cdd_cst_scope_t *scope,
                                      const char *name,
                                      enum cdd_cst_symbol_kind_t kind,
                                      cdd_cst_symbol_t **out_sym) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_sym = NULL;
  rc = cdd_cst_scope_lookup_in_scope(scope, name, kind, out_sym);
  if (rc == CDD_C_SUCCESS) {
    if ((*out_sym)->kind != kind)
      *out_sym = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Locates a token's owning CST node if still attached to `root`.
 *
 * @param[in] root Root CST node.
 * @param[out] tok Target token pointer.
 * @param[out] out_idx Child index in `*out_parent`.
 * @param[out] out_parent Owning parent node, or NULL if detached.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
static cdd_c_error_t c_low_opt_find_node(cdd_cst_node_t *root, cdd_token_t *tok,
                                         size_t *out_idx,
                                         cdd_cst_node_t **out_parent) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_parent = NULL;
  rc = cdd_cst_find_node_for_token(root, tok, out_idx, out_parent);
  if (rc == CDD_C_SUCCESS)
    return rc;
  return CDD_C_SUCCESS;
}

/*
 * @brief Prepends a raw C snippet node at index 0 of `tree->root`.
 *
 * @param[in,out] tree CST tree.
 * @param[in] snippet Null-terminated C snippet string.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t c_low_prepend_root(cdd_cst_tree_t *tree, const char *snippet) {
  const char *pooled = NULL;
  cdd_cst_node_t *node = NULL;
  cdd_cst_builder_t bld;
  cdd_c_error_t rc;
  if (!tree || !tree->root || !snippet)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_pool_string_safe(tree, snippet, &pooled);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &node);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_cst_builder_init(&bld, tree, node);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_free_node_only(node));
  }
  rc = cdd_cst_bld_snippet(&bld, pooled);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                                             cdd_cst_free_node(node)));
  }
  rc = cdd_cst_splice_children(tree, &tree->root, 0, 0, node->children,
                               node->num_children);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                                             cdd_cst_free_node(node)));
  }
  return cdd_c_keep_err(cdd_cst_builder_free(&bld),
                        cdd_cst_free_node_only(node));
}

/*
 * @brief Appends `slen` bytes from `str` onto dynamic string buffer `sb`.
 *
 * @param[in,out] sb Target dynamic string buffer.
 * @param[in] str Source character bytes.
 * @param[in] slen Number of bytes to append.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
cdd_c_error_t c_low_sb_append_len(struct c_low_strbuf_t *sb, const char *str,
                                  size_t slen) {
  if (sb->err != CDD_C_SUCCESS)
    return sb->err;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
    sb->err = CDD_C_ERROR_MEMORY;
    return sb->err;
  }
#endif
  if (slen == 0 && sb->data != NULL)
    return CDD_C_SUCCESS;
  if (sb->len + slen + 1 > sb->cap) {
    size_t ncap = sb->cap == 0 ? 256 : sb->cap * 2;
    char *nbuf = NULL;
    cdd_c_error_t rc;
    while (ncap < sb->len + slen + 1)
      ncap *= 2;
    rc = gnu_malloc(ncap, (void **)&nbuf);
    if (rc != CDD_C_SUCCESS) {
      sb->err = rc;
      return rc;
    }
    if (sb->len > 0)
      memcpy(nbuf, sb->data, sb->len);
    C_CDD_FREE(sb->data);
    sb->data = nbuf;
    sb->cap = ncap;
  }
  if (slen > 0)
    memcpy(sb->data + sb->len, str, slen);
  sb->len += slen;
  sb->data[sb->len] = '\0';
  return CDD_C_SUCCESS;
}

/*
 * @brief Appends a NUL-terminated string `str` onto dynamic string buffer `sb`.
 *
 * @param[in,out] sb Target dynamic string buffer.
 * @param[in] str Null-terminated string to append.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
cdd_c_error_t c_low_sb_append(struct c_low_strbuf_t *sb, const char *str) {
  return c_low_sb_append_len(sb, str, strlen(str));
}

/*
 * @brief Appends `count` NUL-terminated strings onto dynamic string buffer
 * `sb`.
 *
 * @param[in,out] sb Target dynamic string buffer.
 * @param[in] count Number of string arguments following `count`.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
cdd_c_error_t c_low_sb_append_n(struct c_low_strbuf_t *sb, size_t count, ...) {
  va_list ap;
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  va_start(ap, count);
  for (i = 0; i < count; i++) {
    const char *s = va_arg(ap, const char *);
    rc = c_low_sb_append(sb, s);
    if (rc != CDD_C_SUCCESS) {
      va_end(ap);
      return rc;
    }
  }
  va_end(ap);
  return rc;
}

/*
 * @brief Appends decimal representation of `val` onto dynamic buffer `sb`.
 *
 * @param[in,out] sb Target dynamic string buffer.
 * @param[in] val Integer value to format and append.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
cdd_c_error_t c_low_sb_append_int(struct c_low_strbuf_t *sb, int val) {
  char ib[32];
  CDD_SNPRINTF(ib, sizeof(ib), "%d", val);
  return c_low_sb_append(sb, ib);
}

/*
 * @brief Releases heap memory owned by dynamic string buffer `sb`.
 *
 * @param[in,out] sb Dynamic string buffer to free.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t c_low_sb_free(struct c_low_strbuf_t *sb) {
  if (sb->data != NULL) {
    C_CDD_FREE(sb->data);
    sb->data = NULL;
  }
  sb->len = 0;
  sb->cap = 0;
  sb->err = CDD_C_SUCCESS;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if two adjacent non-trivia tokens form a single multi-character
 * C punctuator (`||`, `&&`, `<=`, `>=`, `<<`, `>>`, `+=`, `++`, `--`, `...`)
 * that must never be split by synthetic spaces.
 *
 * @param[in] prev Previous non-empty token.
 * @param[in] cur Current non-empty token.
 * @param[out] out_joined Receives 1 if `prev` and `cur` form an unseparated
 * compound punctuator, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_is_joined_punct(const cdd_token_t *prev,
                                           const cdd_token_t *cur,
                                           int *out_joined) {
  char c0;
  char c1;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_joined = 0;
  if (cur->offset != prev->offset + 1 || prev->length != 1 ||
      cur->length != 1) {
    return CDD_C_SUCCESS;
  }
  c0 = (char)prev->start[0];
  c1 = (char)cur->start[0];
  if (c0 == c1 && strchr("|&+-<>.:#", c0) != NULL) {
    *out_joined = 1;
    return CDD_C_SUCCESS;
  }
  *out_joined = (c1 == '=' && strchr("<>+-*/%&|^!", c0) != NULL) ? 1 : 0;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_joined_punct`. */
#define c_low_is_joined_punct(prev, cur, out_joined)                           \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_joined_punct((prev), (cur), (out_joined)))
#endif

/**
 * @brief Formats `toks[s..e_excl)` into `buf` (up to `cap`) and records exact
 * required byte length in `*out_total`.
 *
 * @param[in] toks Token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[out] buf Optional destination buffer (may be NULL when `cap == 0`).
 * @param[in] cap Capacity of `buf`.
 * @param[out] out_total Receives total required string length excluding NUL.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_format_slice(const cdd_token_t *toks, size_t s,
                                        size_t e_excl, char *buf, size_t cap,
                                        size_t *out_total) {
  size_t pos = 0;
  size_t total = 0;
  size_t k;
  size_t prev_end_off = 0;
  const cdd_token_t *prev_tok = NULL;
  int prev_is_pp = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  if (buf)
    buf[0] = '\0';
  *out_total = 0;
  if (!toks || s >= e_excl)
    return CDD_C_SUCCESS;

  for (k = s; k < e_excl; k++) {
    int cur_is_pp = 0;
    char sep = '\0';
    if (toks[k].length == 0)
      continue;
    rc = c_low_is_pp_tok(&toks[k], &cur_is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (cur_is_pp || prev_is_pp) {
      sep = '\n';
    } else if (prev_tok != NULL) {
      int is_joined = 0;
      rc = c_low_is_joined_punct(prev_tok, &toks[k], &is_joined);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_joined && toks[k].offset > prev_end_off) {
        sep = ' ';
      }
    }
    if (sep != '\0') {
      total++;
      if (buf && pos + 1 < cap)
        buf[pos++] = sep;
    }
    total += toks[k].length;
    if (buf && pos + toks[k].length < cap) {
      memcpy(buf + pos, toks[k].start, toks[k].length);
      pos += toks[k].length;
    }
    prev_end_off = toks[k].offset + toks[k].length;
    prev_tok = &toks[k];
    prev_is_pp = cur_is_pp;
  }
  if (prev_is_pp) {
    total++;
    if (buf && pos + 1 < cap)
      buf[pos++] = '\n';
  }
  if (buf)
    buf[pos] = '\0';
  *out_total = total;
  return CDD_C_SUCCESS;
}

/*
 * @brief Extracts space-separated token text from `toks[s..e_excl)`.
 *
 * @param[in] toks Token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[out] buf Destination buffer.
 * @param[in] cap Buffer capacity.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t(c_low_slice_text)(const cdd_token_t *toks, size_t s,
                                size_t e_excl, char *buf, size_t cap) {
  size_t dummy = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!buf || cap == 0)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  return c_low_format_slice(toks, s, e_excl, buf, cap, &dummy);
}

/*
 * @brief Extracts exact heap-allocated token text from `toks[s..e_excl)`.
 *
 * @param[in] toks Token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[out] out_str Receives heap-allocated NUL-terminated string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
cdd_c_error_t c_low_slice_text_dup(const cdd_token_t *toks, size_t s,
                                   size_t e_excl, char **out_str) {
  size_t req = 0;
  char *buf = NULL;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_str = NULL;
  rc = c_low_format_slice(toks, s, e_excl, NULL, 0, &req);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = gnu_malloc(req + 1, (void **)&buf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_format_slice(toks, s, e_excl, buf, req + 1, &req);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(buf);
    return rc;
  }
  *out_str = buf;
  return CDD_C_SUCCESS;
}

/*
 * @brief Finds the index of the `}` matching `toks[lb_idx]`, accounting for
 * `#if` / `#else` / `#endif` split-header blocks.
 *
 * @param[in] toks Token array.
 * @param[in] lb_idx Index of opening `{` token.
 * @param[in] limit Upper bound index (exclusive).
 * @param[out] out_idx Receives index of matching `}`, or `limit` if unclosed.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_find_matching_rbrace)(const cdd_token_t *toks,
                                          size_t lb_idx, size_t limit,
                                          size_t *out_idx) {
  size_t cur = lb_idx + 1;
  int bd = 1;
  int pp_save[16];
  int pp_d = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_idx = limit;
  while (cur < limit) {
    if (toks[cur].length > 0) {
      enum cdd_token_kind_t tk = toks[cur].kind;
      if (tk == CDD_TOKEN_PREPROC_IFDEF || tk == CDD_TOKEN_PREPROC_IFNDEF) {
        pp_save[pp_d & 15] = bd;
        pp_d++;
      } else if (tk == CDD_TOKEN_PREPROC_ELSE || tk == CDD_TOKEN_PREPROC_ELIF) {
        if (pp_d == 0) {
          bd--;
        } else if (bd > pp_save[(pp_d - 1) & 15]) {
          bd = pp_save[(pp_d - 1) & 15];
        }
      } else if (tk == CDD_TOKEN_PREPROC_ENDIF) {
        if (pp_d > 0) {
          pp_d--;
        } else if (bd <= 0) {
          return CDD_C_SUCCESS;
        }
      } else if (tk == CDD_TOKEN_LBRACE) {
        bd++;
      } else if (tk == CDD_TOKEN_RBRACE) {
        if (bd <= 0)
          return CDD_C_SUCCESS;
        bd--;
        if (bd == 0) {
          *out_idx = cur;
          return CDD_C_SUCCESS;
        }
      }
    }
    cur++;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Computes the exclusive end token index of the complete C statement
 * starting at `stmt_s` (including `if (...) ... else ...`, loops, and blocks).
 *
 * @param[in] toks Token array.
 * @param[in] stmt_s Start token index of the statement.
 * @param[in] limit Upper bound index (exclusive).
 * @param[out] out_end Receives exclusive end token index of the statement.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t c_low_find_stmt_end(const cdd_token_t *toks, size_t stmt_s,
                                  size_t limit, size_t *out_end) {
  size_t cur = stmt_s;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (;;) {
    int is_case = 0;
    int is_def = 0;
    int is_id = 0;
    rc = c_low_next_code_tok(toks, cur, limit, &cur);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (cur >= limit) {
      *out_end = limit;
      return CDD_C_SUCCESS;
    }
    /* Skip `case expr:`, `default:`, or `label:` prefix */
    rc = c_low_tok_eq(&toks[cur], "case", &is_case);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_case) {
      rc = c_low_tok_eq(&toks[cur], "default", &is_def);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (is_case || is_def) {
      cur++;
      while (cur < limit && toks[cur].kind != CDD_TOKEN_COLON &&
             toks[cur].kind != CDD_TOKEN_SEMICOLON)
        cur++;
      if (cur < limit && toks[cur].kind == CDD_TOKEN_COLON) {
        cur++;
        continue;
      }
    } else {
      rc = c_low_is_ident_tok(&toks[cur], &is_id);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_id && cur + 1 < limit && toks[cur + 1].kind == CDD_TOKEN_COLON) {
        cur += 2;
        continue;
      }
    }
    break;
  }

  if (toks[cur].kind == CDD_TOKEN_LBRACE) {
    size_t rb = limit;
    rc = c_low_find_matching_rbrace(toks, cur, limit, &rb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_end = (rb < limit) ? (rb + 1) : limit;
    return CDD_C_SUCCESS;
  }

  /* `if (...) <stmt> [else <stmt>]` */
  if (toks[cur].kind == CDD_TOKEN_KEYWORD_IF) {
    size_t p = 0;
    rc = c_low_next_nz(toks, cur + 1, limit, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (p < limit && toks[p].kind == CDD_TOKEN_LPAREN) {
      size_t rp = 0;
      size_t then_e = limit;
      size_t look = 0;
      rc = c_low_find_matching_delim(toks, p, limit, &rp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      p = (rp < limit) ? (rp + 1) : limit;
      rc = c_low_find_stmt_end(toks, p, limit, &then_e);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_next_code_tok(toks, then_e, limit, &look);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (look < limit && toks[look].kind == CDD_TOKEN_KEYWORD_ELSE) {
        return c_low_find_stmt_end(toks, look + 1, limit, out_end);
      }
      *out_end = then_e;
      return CDD_C_SUCCESS;
    }
  }

  /* `for (...) <stmt>`, `while (...) <stmt>`, `switch (...) <stmt>` */
  {
    int is_hdr_kw = 0;
    rc = c_low_tok_eq(&toks[cur], "for", &is_hdr_kw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_hdr_kw) {
      rc = c_low_tok_eq(&toks[cur], "while", &is_hdr_kw);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (!is_hdr_kw) {
      rc = c_low_tok_eq(&toks[cur], "switch", &is_hdr_kw);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (is_hdr_kw) {
      size_t p = 0;
      rc = c_low_next_nz(toks, cur + 1, limit, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (p < limit && toks[p].kind == CDD_TOKEN_LPAREN) {
        size_t rp = 0;
        rc = c_low_find_matching_delim(toks, p, limit, &rp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        p = (rp < limit) ? (rp + 1) : limit;
        return c_low_find_stmt_end(toks, p, limit, out_end);
      }
    }
  }

  /* `do <stmt> while (...);` */
  {
    int is_do = 0;
    rc = c_low_tok_eq(&toks[cur], "do", &is_do);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_do) {
      size_t body_e = limit;
      size_t look = 0;
      int is_wh = 0;
      rc = c_low_find_stmt_end(toks, cur + 1, limit, &body_e);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_next_code_tok(toks, body_e, limit, &look);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (look < limit) {
        rc = c_low_tok_eq(&toks[look], "while", &is_wh);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (is_wh) {
        cur = look + 1;
      } else {
        *out_end = body_e;
        return CDD_C_SUCCESS;
      }
    }
  }

  /* Simple `;`-terminated statement (respecting nested parens and braces) */
  {
    int pd = 0;
    int bd = 0;
    for (; cur < limit; cur++) {
      if (toks[cur].kind == CDD_TOKEN_LPAREN)
        pd++;
      else if (toks[cur].kind == CDD_TOKEN_RPAREN && pd > 0)
        pd--;
      else if (toks[cur].kind == CDD_TOKEN_LBRACE)
        bd++;
      else if (toks[cur].kind == CDD_TOKEN_RBRACE) {
        if (bd == 0)
          break;
        bd--;
      } else if (pd == 0 && bd == 0 && toks[cur].kind == CDD_TOKEN_SEMICOLON) {
        *out_end = cur + 1;
        return CDD_C_SUCCESS;
      }
    }
  }
  *out_end = cur;
  return CDD_C_SUCCESS;
}

/*
 * @brief Replaces token span `toks[s..e_incl]` with `repl` on `toks[s]` and
 * wipes `toks[s+1..e_incl]`.
 *
 * @param[in,out] tree CST tree.
 * @param[in] s First token index.
 * @param[in] e_incl Last token index (inclusive).
 * @param[in] repl Null-terminated replacement string.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t c_low_replace_span(cdd_cst_tree_t *tree, size_t s, size_t e_incl,
                                 const char *repl) {
  const char *pooled = NULL;
  cdd_c_error_t rc;
  size_t w;
  rc = cdd_pool_string_safe(tree, repl, &pooled);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = replace_token_with_text(tree, &tree->base_tokens->tokens[s],
                               CDD_TOKEN_IDENTIFIER, pooled, strlen(pooled));
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (w = s + 1; w <= e_incl; w++) {
    size_t c_idx = 0;
    cdd_cst_node_t *p_node = NULL;
    rc = c_low_opt_find_node(tree->root, &tree->base_tokens->tokens[w], &c_idx,
                             &p_node);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!p_node)
      continue;
    rc = replace_token_with_text(tree, &tree->base_tokens->tokens[w],
                                 CDD_TOKEN_OTHER, "", 0);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_strip_ws_trivia(
        &p_node->children[c_idx].val.token->leading_trivia);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (w < e_incl) {
      rc = c_low_strip_ws_trivia(
          &p_node->children[c_idx].val.token->trailing_trivia);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Prepends `prefix` onto `tok` in `tree`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] prefix Null-terminated prefix string.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t c_low_prepend_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
                                const char *prefix) {
  size_t plen = strlen(prefix);
  char *buf = NULL;
  const char *pooled = NULL;
  cdd_c_error_t rc;
  rc = gnu_malloc(plen + tok->length + 1, (void **)&buf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memcpy(buf, prefix, plen);
  if (tok->length > 0)
    memcpy(buf + plen, tok->start, tok->length);
  buf[plen + tok->length] = '\0';
  rc = cdd_pool_string_safe(tree, buf, &pooled);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(buf);
    return rc;
  }
  C_CDD_FREE(buf);
  return replace_token_with_text(tree, tok, tok->kind, pooled,
                                 plen + tok->length);
}

/*
 * @brief Appends `suffix` onto `tok` in `tree`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] suffix Null-terminated suffix string.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t c_low_append_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
                               const char *suffix) {
  size_t slen = strlen(suffix);
  char *buf = NULL;
  const char *pooled = NULL;
  cdd_c_error_t rc;
  rc = gnu_malloc(tok->length + slen + 1, (void **)&buf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (tok->length > 0)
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
 * @brief Checks whether byte `b` is a UTF-8 continuation byte (`10xxxxxx`).
 *
 * @param[in] b Byte value to inspect.
 * @return Non-zero if `b` is a UTF-8 continuation byte, 0 otherwise.
 */
#define C_LOW_UTF8_CONT(b) (((b) & 0xC0U) == 0x80U)

/**
 * @brief Validates a single UTF-8 codepoint starting at `p[0..rem)`.
 *
 * @param[in] p Pointer to byte sequence.
 * @param[in] rem Remaining byte count (>= 1).
 * @param[out] out_len Receives 1..4 on valid UTF-8, or 0 if invalid.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_utf8_seq_len(const uint8_t *p, size_t rem,
                                        size_t *out_len) {
  uint8_t b0 = p[0];
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_len = 0;
  if (b0 <= 0x7FU) {
    *out_len = 1;
  } else if (b0 >= 0xC2U && b0 <= 0xDFU && rem >= 2 && C_LOW_UTF8_CONT(p[1])) {
    *out_len = 2;
  } else if (b0 >= 0xE0U && b0 <= 0xEFU && rem >= 3 && C_LOW_UTF8_CONT(p[1]) &&
             C_LOW_UTF8_CONT(p[2]) && !(b0 == 0xE0U && p[1] < 0xA0U) &&
             !(b0 == 0xEDU && p[1] >= 0xA0U)) {
    *out_len = 3;
  } else if (b0 >= 0xF0U && b0 <= 0xF4U && rem >= 4 && C_LOW_UTF8_CONT(p[1]) &&
             C_LOW_UTF8_CONT(p[2]) && C_LOW_UTF8_CONT(p[3]) &&
             !(b0 == 0xF0U && p[1] < 0x90U) && !(b0 == 0xF4U && p[1] > 0x8FU)) {
    *out_len = 4;
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_utf8_seq_len`. */
#define c_low_utf8_seq_len(p, rem, out_len)                                    \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_utf8_seq_len((p), (rem), (out_len)))
#endif

/**
 * @brief Sanitizes any invalid non-UTF-8 bytes in `src[0..len)` into ASCII
 * `\xHH` escapes; sets `*out_pooled` to NULL if `src` is already valid UTF-8.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] src Raw comment/directive bytes.
 * @param[in] len Byte length of `src`.
 * @param[out] out_pooled Receives pooled sanitized string, or NULL if clean.
 * @param[out] out_len Receives byte length of `*out_pooled`.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t c_low_sanitize_utf8_bytes(cdd_cst_tree_t *tree,
                                               const uint8_t *src, size_t len,
                                               const char **out_pooled,
                                               size_t *out_len) {
  size_t k = 0;
  int has_bad = 0;
  struct c_low_strbuf_t sb;
  const char *pooled = NULL;
  cdd_c_error_t rc;

  *out_pooled = NULL;
  *out_len = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (k < len) {
    if (src[k] >= 0x80U) {
      size_t ulen = 0;
      rc = c_low_utf8_seq_len(src + k, len - k, &ulen);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (ulen == 0) {
        has_bad = 1;
        break;
      }
      k += ulen;
    } else {
      k++;
    }
  }
  if (!has_bad)
    return CDD_C_SUCCESS;

  memset(&sb, 0, sizeof(sb));
  k = 0;
  while (k < len) {
    size_t ulen = 0;
    rc = c_low_utf8_seq_len(src + k, len - k, &ulen);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    if (ulen > 0) {
      rc = c_low_sb_append_len(&sb, (const char *)(src + k), ulen);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      k += ulen;
    } else {
      char hex[8];
      CDD_SNPRINTF(hex, sizeof(hex), "\\x%02x", (unsigned int)src[k]);
      rc = c_low_sb_append(&sb, hex);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      k++;
    }
  }
  *out_len = sb.len;
  rc = cdd_pool_string_safe(tree, sb.data, &pooled);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  *out_pooled = pooled;
  return c_low_sb_free(&sb);
}

/**
 * @brief Sanitizes invalid UTF-8 bytes in `TRIVIA_LINE_COMMENT` and
 * `TRIVIA_BLOCK_COMMENT` nodes along `tr_head`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] tr_head Head of trivia linked list.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_sanitize_trivia_utf8(cdd_cst_tree_t *tree,
                                                cdd_trivia_t *tr_head) {
  cdd_trivia_t *tr = tr_head;
  while (tr) {
    if (tr->kind == TRIVIA_LINE_COMMENT || tr->kind == TRIVIA_BLOCK_COMMENT) {
      const char *pooled = NULL;
      size_t nlen = 0;
      cdd_c_error_t rc = c_low_sanitize_utf8_bytes(tree, tr->start, tr->length,
                                                   &pooled, &nlen);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (pooled != NULL) {
        tr->start = (const uint8_t *)pooled;
        tr->length = nlen;
      }
    }
    tr = tr->next;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Recursively sanitizes invalid UTF-8 bytes in comment trivia attached
 * to all tokens under `node`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] node Current CST node.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_sanitize_node_utf8(cdd_cst_tree_t *tree,
                                              cdd_cst_node_t *node) {
  size_t i;
  cdd_c_error_t rc;
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      cdd_token_t *tk = node->children[i].val.token;
      rc = c_low_sanitize_trivia_utf8(tree, tk->leading_trivia);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_sanitize_trivia_utf8(tree, tk->trailing_trivia);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      rc = c_low_sanitize_node_utf8(tree, node->children[i].val.node);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `s[p..len)` begins a C block or line comment.
 *
 * @param[in] s Character buffer.
 * @param[in] p Candidate start offset.
 * @param[in] len Buffer length.
 * @param[out] out_is_cmt Receives 1 if `s[p..p+1]` opens a C comment, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_starts_comment(const char *s, size_t p, size_t len,
                                          int *out_is_cmt) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_cmt =
      (p + 1 < len && s[p] == '/' && (s[p + 1] == '*' || s[p + 1] == '/')) ? 1
                                                                           : 0;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_starts_comment`. */
#define c_low_starts_comment(s, p, len, out_is_cmt)                            \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_starts_comment((s), (p), (len), (out_is_cmt)))
#endif

/**
 * @brief Sanitizes invalid UTF-8 bytes inside trailing line or block
 * comments embedded inside a `#...` preprocessor directive token.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] tok Preprocessor directive token.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_sanitize_pp_comment_utf8(cdd_cst_tree_t *tree,
                                                    cdd_token_t *tok) {
  const uint8_t *s = tok->start;
  size_t len = tok->length;
  size_t k = 0;
  int has_hi = 0;
  struct c_low_strbuf_t sb;
  int changed = 0;
  cdd_c_error_t rc;

  for (k = 0; k < len; k++) {
    if (s[k] >= 0x80U) {
      has_hi = 1;
      break;
    }
  }
  if (!has_hi)
    return CDD_C_SUCCESS;

  memset(&sb, 0, sizeof(sb));
  k = 0;
  while (k < len) {
    int is_cmt = 0;
    if (s[k] == '"' || s[k] == '\'') {
      size_t qs = k;
      rc = c_low_scan_quoted((const char *)s, k, len, &k);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      rc = c_low_sb_append_len(&sb, (const char *)(s + qs), k - qs);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      continue;
    }
    rc = c_low_starts_comment((const char *)s, k, len, &is_cmt);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    if (is_cmt) {
      int is_blk = (s[k + 1] == '*');
      size_t cs = k;
      const char *san = NULL;
      size_t slen = 0;
      k += 2;
      if (is_blk) {
        while (k < len) {
          if (k + 1 < len && s[k] == '*' && s[k + 1] == '/') {
            k += 2;
            break;
          }
          k++;
        }
      } else {
        while (k < len && s[k] != '\n')
          k++;
      }
      rc = c_low_sanitize_utf8_bytes(tree, s + cs, k - cs, &san, &slen);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (san != NULL) {
        changed = 1;
        rc = c_low_sb_append_len(&sb, san, slen);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
      } else {
        rc = c_low_sb_append_len(&sb, (const char *)(s + cs), k - cs);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
      }
      continue;
    }
    rc = c_low_sb_append_len(&sb, (const char *)(s + k), 1);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    k++;
  }
  if (changed) {
    const char *pooled = NULL;
    size_t nlen = sb.len;
    rc = cdd_pool_string_safe(tree, sb.data, &pooled);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    rc = c_low_sb_free(&sb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return replace_token_with_text(tree, tok, tok->kind, pooled, nlen);
  }
  return c_low_sb_free(&sb);
}

/**
 * @brief Evaluates `__has_include(<hdr>)` or `__has_include("hdr")` against
 * `ctx->config->include_dirs` and standard C / OpenWatcom headers.
 *
 * @param[in] ctx Lowering context.
 * @param[in] hdr Header name without surrounding `<...>` or `"..."`.
 * @param[in] is_quoted Non-zero for `"hdr"`, 0 for `<hdr>`.
 * @param[out] out_found Receives 1 if header exists for target, 0 otherwise.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_eval_has_include(const struct c_lowering_ctx_t *ctx,
                                            const char *hdr, int is_quoted,
                                            int *out_found) {
  static const char *const k_std_watcom_hdrs[] = {
      "alloca.h",   "assert.h",   "conio.h",     "ctype.h",     "direct.h",
      "dos.h",      "errno.h",    "fcntl.h",     "fenv.h",      "float.h",
      "inttypes.h", "io.h",       "iso646.h",    "limits.h",    "locale.h",
      "malloc.h",   "math.h",     "mem.h",       "memory.h",    "process.h",
      "search.h",   "setjmp.h",   "share.h",     "signal.h",    "stdarg.h",
      "stdbool.h",  "stddef.h",   "stdint.h",    "stdio.h",     "stdlib.h",
      "string.h",   "sys/stat.h", "sys/timeb.h", "sys/types.h", "sys/utime.h",
      "time.h",     "unistd.h",   "wchar.h",     "wctype.h"};
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_found = 0;
  if (ctx->config->include_dirs) {
    for (i = 0; i < ctx->config->num_include_dirs; i++) {
      const char *dir = ctx->config->include_dirs[i];
      if (dir[0] != '\0') {
        struct c_low_strbuf_t pb;
        FILE *fp = NULL;
        memset(&pb, 0, sizeof(pb));
        rc = c_low_sb_append_n(&pb, 3, dir, "/", hdr);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&pb));
        }
        fp = fopen(pb.data, "rb");
        if (fp != NULL) {
          fclose(fp);
          *out_found = 1;
          return c_low_sb_free(&pb);
        }
        rc = c_low_sb_free(&pb);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  if (is_quoted) {
    FILE *fp = fopen(hdr, "rb");
    if (fp != NULL) {
      fclose(fp);
      *out_found = 1;
      return CDD_C_SUCCESS;
    }
  }
  for (i = 0; i < sizeof(k_std_watcom_hdrs) / sizeof(k_std_watcom_hdrs[0]);
       i++) {
    if (strcmp(hdr, k_std_watcom_hdrs[i]) == 0) {
      *out_found = 1;
      return CDD_C_SUCCESS;
    }
  }
  if (ctx->is_msvc) {
    static const char *const k_win_hdrs[] = {"windows.h", "winsock2.h",
                                             "ws2tcpip.h"};
    for (i = 0; i < sizeof(k_win_hdrs) / sizeof(k_win_hdrs[0]); i++) {
      if (strcmp(hdr, k_win_hdrs[i]) == 0) {
        *out_found = 1;
        return CDD_C_SUCCESS;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites `__has_include(...)` / `#ifdef __has_include` inside a
 * preprocessor conditional directive token to `1` or `0` for OpenWatcom/C89.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in,out] tok Preprocessor conditional token (`#if`, `#elif`, `#ifdef`).
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_rewrite_has_include_tok(struct c_lowering_ctx_t *ctx,
                                                   cdd_token_t *tok) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  int has_hi = 0;
  struct c_low_strbuf_t sb;
  size_t k = 0;
  const char *pooled = NULL;
  size_t nlen;
  cdd_c_error_t rc;

  rc = c_low_tok_contains(tok, "__has_include", &has_hi);
  if (rc != CDD_C_SUCCESS || !has_hi)
    return rc;

  /* Check `#ifdef __has_include` / `#ifndef __has_include` */
  if (tok->kind == CDD_TOKEN_PREPROC_IFDEF ||
      tok->kind == CDD_TOKEN_PREPROC_IFNDEF) {
    int is_ifndef = (tok->kind == CDD_TOKEN_PREPROC_IFNDEF);
    size_t p = 0;
    int is_ifdef_kw = is_ifndef;
    rc = c_low_skip_hspace(s, 1, len, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_ifdef_kw) {
      rc = c_low_has_word_at(s, len, p, "ifdef", &is_ifdef_kw);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (is_ifdef_kw) {
      int has_w = 0;
      rc = c_low_skip_hspace(s, p + (is_ifndef ? 6 : 5), len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_has_word_at(s, len, p, "__has_include", &has_w);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!has_w) {
        rc = c_low_has_word_at(s, len, p, "__has_include_next", &has_w);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (has_w) {
        return replace_token_with_text(ctx->tree, tok, CDD_TOKEN_PREPROC_IFDEF,
                                       is_ifndef ? "#if 0" : "#if 1", 5);
      }
    }
  }

  memset(&sb, 0, sizeof(sb));
  while (k < len) {
    size_t hi_wlen = 0;
    int has_def = 0;
    int has_hi1 = 0;
    int has_hi2 = 0;
    /* Match `defined ( __has_include )` or `defined __has_include` */
    rc = c_low_has_word_at(s, len, k, "defined", &has_def);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    if (has_def) {
      size_t p = 0;
      int has_par;
      rc = c_low_skip_hspace(s, k + 7, len, &p);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      has_par = (p < len && s[p] == '(');
      if (has_par) {
        rc = c_low_skip_hspace(s, p + 1, len, &p);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
      }
      rc = c_low_has_word_at(s, len, p, "__has_include", &has_hi1);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (has_hi1) {
        hi_wlen = 13;
      } else {
        rc = c_low_has_word_at(s, len, p, "__has_include_next", &has_hi2);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        if (has_hi2)
          hi_wlen = 18;
      }
      if (hi_wlen > 0) {
        size_t q = 0;
        rc = c_low_skip_hspace(s, p + hi_wlen, len, &q);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        if (!has_par || (q < len && s[q] == ')')) {
          if (has_par)
            q++;
          rc = c_low_sb_append(&sb, "1");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          k = q;
          continue;
        }
      }
    }

    /* Match `__has_include(<hdr>)` or `__has_include("hdr")` */
    hi_wlen = 0;
    rc = c_low_has_word_at(s, len, k, "__has_include", &has_hi1);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    if (has_hi1) {
      hi_wlen = 13;
    } else {
      rc = c_low_has_word_at(s, len, k, "__has_include_next", &has_hi2);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (has_hi2)
        hi_wlen = 18;
    }
    if (hi_wlen > 0) {
      size_t p = 0;
      rc = c_low_skip_hspace(s, k + hi_wlen, len, &p);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (p < len && s[p] == '(') {
        rc = c_low_skip_hspace(s, p + 1, len, &p);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        if (p < len && (s[p] == '<' || s[p] == '"')) {
          char end_c = (s[p] == '<') ? '>' : '"';
          int is_q = (s[p] == '"');
          size_t hs = ++p;
          while (p < len && s[p] != end_c && s[p] != '\n')
            p++;
          if (p < len && s[p] == end_c) {
            size_t he = p;
            rc = c_low_skip_hspace(s, p + 1, len, &p);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            if (p < len && s[p] == ')') {
              struct c_low_strbuf_t hsb;
              int fnd = 0;
              memset(&hsb, 0, sizeof(hsb));
              rc = c_low_sb_append_len(&hsb, s + hs, he - hs);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&hsb),
                                                         c_low_sb_free(&sb)));
              }
              rc = c_low_eval_has_include(ctx, hsb.data, is_q, &fnd);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&hsb),
                                                         c_low_sb_free(&sb)));
              }
              rc = c_low_sb_free(&hsb);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              rc = c_low_sb_append(&sb, fnd ? "1" : "0");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              k = p + 1;
              continue;
            }
          }
        }
      }
    }

    rc = c_low_sb_append_len(&sb, s + k, 1);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    k++;
  }

  nlen = sb.len;
  rc = cdd_pool_string_safe(ctx->tree, sb.data, &pooled);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return replace_token_with_text(ctx->tree, tok, tok->kind, pooled, nlen);
}

/**
 * @brief Classifies `#if 0` (returns 0), `#if 1` (returns 1), or symbolic
 * `#if`/`#ifdef`/`#ifndef` (returns -1).
 *
 * @param[in] tok Preprocessor `#if` / `#ifdef` / `#ifndef` token.
 * @param[out] out_val Receives 0, 1, or -1.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_classify_const_pp_if(const cdd_token_t *tok,
                                                int *out_val) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 0;
  int has_if = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_val = -1;
  if (tok->kind != CDD_TOKEN_PREPROC_IFDEF)
    return CDD_C_SUCCESS;
  rc = c_low_skip_hspace(s, 1, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_has_word_at(s, len, p, "if", &has_if);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!has_if)
    return CDD_C_SUCCESS;
  rc = c_low_skip_hspace(s, p + 2, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (p < len && (s[p] == '0' || s[p] == '1')) {
    char d = s[p];
    int is_cmt = 0;
    rc = c_low_skip_hspace(s, p + 1, len, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (p < len) {
      rc = c_low_starts_comment(s, p, len, &is_cmt);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (p == len || is_cmt) {
      *out_val = (d == '1') ? 1 : 0;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends sliced call text `fn_part` + `(args)` with `toks[ex_s..ex_e)`
 * and outer directive tokens `[pp_if..pp_end]` excluded, keeping only
 * `[keep_s..keep_e)`.
 *
 * @param[in,out] sb Destination buffer.
 * @param[in] toks Token array.
 * @param[in] call_s Index of macro/function identifier token.
 * @param[in] call_rp Index of closing `)` token.
 * @param[in] pp_if Index of `#if`/`#ifdef`/`#ifndef` token.
 * @param[in] pp_end Index of matching `#endif` token.
 * @param[in] keep_s Inclusive start of active branch tokens (`0` if empty).
 * @param[in] keep_e Exclusive end of active branch tokens (`0` if empty).
 * @return CDD_C_SUCCESS or error code.
 */
/**
 * @brief Metadata for a top-level `#if ... #endif` block inside a macro call
 * argument list.
 */
struct c_low_pp_arg_blk_t {
  size_t pp_if;       /**< Token index of `#if` / `#ifdef` / `#ifndef` */
  size_t pp_end;      /**< Token index of matching `#endif` */
  size_t br_dirs[16]; /**< Directive token indices (`#if`..`#endif`) */
  size_t num_br;      /**< Number of branches before `#endif` */
  int saw_else;       /**< 1 if an explicit `#else` branch is present */
};

/**
 * @brief Appends a non-empty call slice `part` onto `sb`, inserting a single
 * space separator when needed between argument tokens.
 *
 * @param[in,out] sb Destination string buffer.
 * @param[in] part Null-terminated slice text to append.
 * @param[in,out] io_has_prev Non-zero if earlier tokens of this call were
 * emitted.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_append_call_part(struct c_low_strbuf_t *sb,
                                            const char *part,
                                            int *io_has_prev) {
  cdd_c_error_t rc;
  if (part[0] == '\0')
    return CDD_C_SUCCESS;
  if (*io_has_prev) {
    char prev_c = sb->data[sb->len - 1];
    if (prev_c != '(' && prev_c != '\n' && part[0] != ')' && part[0] != ',') {
      rc = c_low_sb_append(sb, " ");
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  *io_has_prev = 1;
  return c_low_sb_append(sb, part);
}

/**
 * @brief Recursively hoists one or more `#if ... [#elif ...] [#else ...]
 * #endif` blocks out of macro/function call `toks[call_s..call_rp]`, reusing
 * identical condition choices so repeated `#if COND` guards do not explode
 * combinatorially.
 *
 * @param[in,out] sb Destination buffer.
 * @param[in] toks Token array.
 * @param[in] call_s Index of macro/function identifier token.
 * @param[in] call_rp Index of closing `)` token.
 * @param[in] blks Collected top-level `#if` blocks inside
 * `(call_s+1..call_rp)`.
 * @param[in] num_blks Number of blocks in `blks`.
 * @param[in] blk_idx Current block index (`0..num_blks`).
 * @param[in,out] choices Active branch choice array (`0..num_blks-1`).
 * @param[in] dist_depth Number of distinct `#if` wrappers emitted on stack.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_emit_hoisted_call_rec(
    struct c_low_strbuf_t *sb, const cdd_token_t *toks, size_t call_s,
    size_t call_rp, const struct c_low_pp_arg_blk_t *blks, size_t num_blks,
    size_t blk_idx, size_t *choices, size_t dist_depth) {
  cdd_c_error_t rc;

  if (blk_idx == num_blks) {
    size_t b;
    int has_prev = 0;
    for (b = 0; b <= num_blks; b++) {
      size_t seg_s = (b == 0) ? call_s : (blks[b - 1].pp_end + 1);
      size_t seg_e = (b < num_blks) ? blks[b].pp_if : (call_rp + 1);
      char *seg = NULL;
      if (seg_e > seg_s) {
        rc = c_low_slice_text_dup(toks, seg_s, seg_e, &seg);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_append_call_part(sb, seg, &has_prev);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(seg);
          return rc;
        }
        C_CDD_FREE(seg);
      }
      if (b < num_blks && choices[b] < blks[b].num_br) {
        size_t ks = blks[b].br_dirs[choices[b]] + 1;
        size_t ke = blks[b].br_dirs[choices[b] + 1];
        if (ke > ks) {
          char *kseg = NULL;
          rc = c_low_slice_text_dup(toks, ks, ke, &kseg);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_append_call_part(sb, kseg, &has_prev);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(kseg);
            return rc;
          }
          C_CDD_FREE(kseg);
        }
      }
    }
    return c_low_sb_append(sb, "\n");
  }

  {
    const struct c_low_pp_arg_blk_t *cur = &blks[blk_idx];
    size_t pb;
    for (pb = 0; pb < blk_idx; pb++) {
      if (blks[pb].num_br == cur->num_br &&
          blks[pb].saw_else == cur->saw_else) {
        size_t bi;
        int same = 1;
        for (bi = 0; bi < cur->num_br; bi++) {
          const cdd_token_t *t1 = &toks[blks[pb].br_dirs[bi]];
          const cdd_token_t *t2 = &toks[cur->br_dirs[bi]];
          if (t1->length != t2->length ||
              memcmp(t1->start, t2->start, t1->length) != 0) {
            same = 0;
            break;
          }
        }
        if (same) {
          choices[blk_idx] = choices[pb];
          return c_low_emit_hoisted_call_rec(sb, toks, call_s, call_rp, blks,
                                             num_blks, blk_idx + 1, choices,
                                             dist_depth);
        }
      }
    }
    if (dist_depth >= 4) {
      choices[blk_idx] = 0;
      return c_low_emit_hoisted_call_rec(sb, toks, call_s, call_rp, blks,
                                         num_blks, blk_idx + 1, choices,
                                         dist_depth);
    }
    {
      size_t bi;
      const cdd_token_t *et = &toks[cur->pp_end];
      for (bi = 0; bi < cur->num_br; bi++) {
        const cdd_token_t *dt = &toks[cur->br_dirs[bi]];
        rc = c_low_sb_append_len(sb, (const char *)dt->start, dt->length);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_sb_append(sb, "\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
        choices[blk_idx] = bi;
        rc = c_low_emit_hoisted_call_rec(sb, toks, call_s, call_rp, blks,
                                         num_blks, blk_idx + 1, choices,
                                         dist_depth + 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (!cur->saw_else) {
        rc = c_low_sb_append(sb, "#else\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
        choices[blk_idx] = cur->num_br;
        rc = c_low_emit_hoisted_call_rec(sb, toks, call_s, call_rp, blks,
                                         num_blks, blk_idx + 1, choices,
                                         dist_depth + 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = c_low_sb_append_len(sb, (const char *)et->start, et->length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      return c_low_sb_append(sb, "\n");
    }
  }
}

/**
 * @brief Checks if preprocessor slice `s[start..len)` contains a whole-word
 * `defined` operator outside string/character literals and comments.
 *
 * @param[in] s Directive character buffer.
 * @param[in] start Start offset of macro replacement body.
 * @param[in] len Total length of `s`.
 * @param[out] out_has Set to 1 if `defined` operator is present, else 0.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_body_has_defined_op(const char *s,
                                                          size_t start,
                                                          size_t len,
                                                          int *out_has) {
  size_t k = start;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has = 0;
  while (k < len) {
    int has_w = 0;
    if (s[k] == '"' || s[k] == '\'') {
      rc = c_low_scan_quoted(s, k, len, &k);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    if (k + 1 < len && s[k] == '/' && s[k + 1] == '*') {
      k += 2;
      while (k + 1 < len && !(s[k] == '*' && s[k + 1] == '/'))
        k++;
      k = (k + 1 < len) ? (k + 2) : len;
      continue;
    }
    if (k + 1 < len && s[k] == '/' && s[k + 1] == '/') {
      k += 2;
      while (k < len && s[k] != '\n')
        k++;
      continue;
    }
    rc = c_low_has_word_at(s, len, k, "defined", &has_w);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (has_w) {
      *out_has = 1;
      return CDD_C_SUCCESS;
    }
    k++;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Flattens a multi-line preprocessor expression `s[start..len)` into a
 * single-line trimmed expression on `sb` (collapsing `\\\r?\n` and comments).
 *
 * @param[in] s Directive character buffer.
 * @param[in] start Start offset of expression.
 * @param[in] len Total length of `s`.
 * @param[in,out] sb Destination string buffer.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_flatten_pp_expr(
    const char *s, size_t start, size_t len, struct c_low_strbuf_t *sb) {
  size_t k = 0;
  cdd_c_error_t rc;
  rc = c_low_skip_hspace(s, start, len, &k);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (k < len) {
    if (s[k] == '"' || s[k] == '\'') {
      size_t q_end = k;
      rc = c_low_scan_quoted(s, k, len, &q_end);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_sb_append_len(sb, s + k, q_end - k);
      if (rc != CDD_C_SUCCESS)
        return rc;
      k = q_end;
      continue;
    }
    if (s[k] == '\\' && k + 1 < len && (s[k + 1] == '\n' || s[k + 1] == '\r')) {
      k++;
      rc = c_low_sb_append(sb, " ");
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    if (k + 1 < len && s[k] == '/' && s[k + 1] == '*') {
      k += 2;
      while (k + 1 < len && !(s[k] == '*' && s[k + 1] == '/'))
        k++;
      k = (k + 1 < len) ? (k + 2) : len;
      rc = c_low_sb_append(sb, " ");
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    if (k + 1 < len && s[k] == '/' && s[k + 1] == '/') {
      k += 2;
      while (k < len && s[k] != '\n')
        k++;
      continue;
    }
    if (s[k] == '\r' || s[k] == '\n') {
      k++;
      continue;
    }
    rc = c_low_sb_append_len(sb, s + k, 1);
    if (rc != CDD_C_SUCCESS)
      return rc;
    k++;
  }
  while (sb->len > 0 && isspace((unsigned char)sb->data[sb->len - 1])) {
    sb->len--;
    sb->data[sb->len] = '\0';
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Cached function-like `#define` macro whose body produces `defined`.
 */
struct c_low_c5106_fn_def_t {
  char name[64];  /**< Function-like macro identifier */
  char param[64]; /**< Optional single parameter identifier (empty if 0-arg) */
  char body[256]; /**< Flattened single-line macro body */
};

/**
 * @brief Inline-expands recorded `defined`-producing function-like macros
 * inside `#if` / `#elif` directive token `tok` (`C5105`/`C5106` prevention).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] tok `#if` or `#elif` directive token.
 * @param[in] fn_defs Recorded `defined`-bearing function-like macros.
 * @param[in] num_fn_defs Active count in `fn_defs`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_expand_c5106_fn_in_if(
    cdd_cst_tree_t *tree, cdd_token_t *tok,
    const struct c_low_c5106_fn_def_t *fn_defs, size_t num_fn_defs) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t k = 0;
  int changed = 0;
  struct c_low_strbuf_t sb;
  cdd_c_error_t rc;

  memset(&sb, 0, sizeof(sb));
  while (k < len) {
    size_t fi;
    int matched = 0;
    for (fi = 0; fi < num_fn_defs; fi++) {
      int has_nm = 0;
      rc = c_low_has_word_at(s, len, k, fn_defs[fi].name, &has_nm);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      if (has_nm) {
        size_t lp = 0;
        rc = c_low_skip_hspace(s, k + strlen(fn_defs[fi].name), len, &lp);
        if (rc != CDD_C_SUCCESS)
          goto fail;
        if (lp < len && s[lp] == '(') {
          size_t rp = lp + 1;
          int pd = 1;
          while (rp < len && pd > 0) {
            if (s[rp] == '(')
              pd++;
            else if (s[rp] == ')')
              pd--;
            if (pd > 0)
              rp++;
          }
          if (pd == 0) {
            const char *bd = fn_defs[fi].body;
            size_t blen = strlen(bd);
            size_t bk = 0;
            rc = c_low_sb_append(&sb, "(");
            if (rc != CDD_C_SUCCESS)
              goto fail;
            while (bk < blen) {
              int has_p = 0;
              if (fn_defs[fi].param[0] != '\0') {
                rc = c_low_has_word_at(bd, blen, bk, fn_defs[fi].param, &has_p);
                if (rc != CDD_C_SUCCESS)
                  goto fail;
              }
              if (has_p) {
                rc = c_low_sb_append(&sb, "(");
                if (rc != CDD_C_SUCCESS)
                  goto fail;
                rc = c_low_sb_append_len(&sb, s + lp + 1, rp - (lp + 1));
                if (rc != CDD_C_SUCCESS)
                  goto fail;
                rc = c_low_sb_append(&sb, ")");
                if (rc != CDD_C_SUCCESS)
                  goto fail;
                bk += strlen(fn_defs[fi].param);
              } else {
                rc = c_low_sb_append_len(&sb, bd + bk, 1);
                if (rc != CDD_C_SUCCESS)
                  goto fail;
                bk++;
              }
            }
            rc = c_low_sb_append(&sb, ")");
            if (rc != CDD_C_SUCCESS)
              goto fail;
            k = rp + 1;
            changed = 1;
            matched = 1;
            break;
          }
        }
      }
    }
    if (!matched) {
      rc = c_low_sb_append_len(&sb, s + k, 1);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      k++;
    }
  }
  if (changed) {
    const char *pooled = NULL;
    size_t nlen = sb.len;
    rc = cdd_pool_string_safe(tree, sb.data, &pooled);
    if (rc != CDD_C_SUCCESS)
      goto fail;
    rc = c_low_sb_free(&sb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return replace_token_with_text(tree, tok, tok->kind, pooled, nlen);
  }
  return c_low_sb_free(&sb);

fail: { return cdd_c_keep_err(rc, c_low_sb_free(&sb)); }
}

/**
 * @brief Sanitizes preprocessor directives on MSVC targets to eliminate
 * `C4067` and `C5106`/`C5105`.
 *
 * @param[in,out] tree Owning CST tree.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t
c_low_sanitize_msvc_preproc_c4067_c5106(cdd_cst_tree_t *tree) {
  struct c_low_c5106_fn_def_t fn_defs[8];
  size_t num_fn_defs = 0;
  size_t i;
  cdd_c_error_t rc;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    const char *s = (const char *)t->start;
    size_t len = t->length;

    if (len == 0)
      continue;

    if (t->kind == CDD_TOKEN_PREPROC_DEFINE) {
      size_t p = 0;
      size_t nm_s;
      size_t nm_e;
      rc = c_low_skip_hspace(s, 1, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_skip_hspace(s, p + 6, len, &nm_s);
      if (rc != CDD_C_SUCCESS)
        return rc;
      nm_e = nm_s;
      while (nm_e < len && C_LOW_IS_ID_CHAR(s[nm_e]))
        nm_e++;
      if (nm_e > nm_s && nm_e - nm_s < 64) {
        int has_def = 0;
        rc = c_low_body_has_defined_op(s, nm_e, len, &has_def);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (has_def) {
          char nm[64];
          struct c_low_strbuf_t expr_sb;
          memcpy(nm, s + nm_s, nm_e - nm_s);
          nm[nm_e - nm_s] = '\0';
          memset(&expr_sb, 0, sizeof(expr_sb));
          if (s[nm_e] == '(') {
            size_t ps = 0;
            size_t pe;
            size_t rp = nm_e + 1;
            while (rp < len && s[rp] != ')')
              rp++;
            if (rp < len && num_fn_defs < 8) {
              rc = c_low_skip_hspace(s, nm_e + 1, rp, &ps);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&expr_sb));
              }
              pe = ps;
              while (pe < rp && C_LOW_IS_ID_CHAR(s[pe]))
                pe++;
              rc = c_low_flatten_pp_expr(s, rp + 1, len, &expr_sb);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&expr_sb));
              }
              if (expr_sb.len > 0 && expr_sb.len < 256 && pe - ps < 64) {
                size_t after_p = 0;
                rc = c_low_skip_hspace(s, pe, rp, &after_p);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&expr_sb));
                }
                if (after_p == rp) {
                  CDD_SNPRINTF(fn_defs[num_fn_defs].name,
                               sizeof(fn_defs[0].name), "%s", nm);
                  memcpy(fn_defs[num_fn_defs].param, s + ps, pe - ps);
                  fn_defs[num_fn_defs].param[pe - ps] = '\0';
                  CDD_SNPRINTF(fn_defs[num_fn_defs].body,
                               sizeof(fn_defs[0].body), "%s", expr_sb.data);
                  num_fn_defs++;
                }
              }
            }
            rc = c_low_sb_free(&expr_sb);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            struct c_low_strbuf_t out_sb;
            const char *pooled = NULL;
            size_t olen;
            rc = c_low_flatten_pp_expr(s, nm_e, len, &expr_sb);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&expr_sb));
            }
            memset(&out_sb, 0, sizeof(out_sb));
            rc = c_low_sb_append_n(&out_sb, 7, "#if (", expr_sb.data,
                                   ")\n#define ", nm, " 1\n#else\n#define ", nm,
                                   " 0\n#endif");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc,
                                    cdd_c_keep_err(c_low_sb_free(&out_sb),
                                                   c_low_sb_free(&expr_sb)));
            }
            olen = out_sb.len;
            rc = cdd_pool_string_safe(tree, out_sb.data, &pooled);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc,
                                    cdd_c_keep_err(c_low_sb_free(&out_sb),
                                                   c_low_sb_free(&expr_sb)));
            }
            rc = c_low_sb_free(&out_sb);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&expr_sb));
            }
            rc = replace_token_with_text(tree, t, CDD_TOKEN_PREPROC_IFDEF,
                                         pooled, olen);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&expr_sb));
            }
            rc = c_low_sb_free(&expr_sb);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
      continue;
    }

    if (t->kind == CDD_TOKEN_PREPROC_ELSE ||
        t->kind == CDD_TOKEN_PREPROC_ENDIF) {
      int is_else = (t->kind == CDD_TOKEN_PREPROC_ELSE);
      size_t kw_p = 0;
      size_t p = 0;
      size_t trim_e = len;
      while (trim_e > 1 && isspace((unsigned char)s[trim_e - 1])) {
        trim_e--;
      }
      rc = c_low_skip_hspace(s, 1, trim_e, &kw_p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_skip_hspace(s, kw_p + (is_else ? 4 : 5), trim_e, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (p < trim_e) {
        int is_cmt = 0;
        rc = c_low_starts_comment(s, p, trim_e, &is_cmt);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_cmt) {
          struct c_low_strbuf_t sb;
          const char *pooled = NULL;
          size_t ck;
          size_t olen;
          memset(&sb, 0, sizeof(sb));
          rc = c_low_sb_append(&sb, is_else ? "#else /* " : "#endif /* ");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          for (ck = p; ck < trim_e; ck++) {
            char ch = (s[ck] == '*' && ck + 1 < trim_e && s[ck + 1] == '/')
                          ? ' '
                          : s[ck];
            rc = c_low_sb_append_len(&sb, &ch, 1);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
          }
          rc = c_low_sb_append(&sb, " */");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          olen = sb.len;
          rc = cdd_pool_string_safe(tree, sb.data, &pooled);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          rc = c_low_sb_free(&sb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, t, t->kind, pooled, olen);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      continue;
    }

    if (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
        t->kind == CDD_TOKEN_PREPROC_IFNDEF ||
        t->kind == CDD_TOKEN_PREPROC_ELIF) {
      size_t kw_p = 0;
      size_t trim_e;
      int is_ifdef = 0;
      int is_ifndef = 0;
      if (num_fn_defs > 0) {
        rc = c_low_expand_c5106_fn_in_if(tree, t, fn_defs, num_fn_defs);
        if (rc != CDD_C_SUCCESS)
          return rc;
        s = (const char *)t->start;
        len = t->length;
      }
      trim_e = len;
      while (trim_e > 1 && isspace((unsigned char)s[trim_e - 1])) {
        trim_e--;
      }
      rc = c_low_skip_hspace(s, 1, trim_e, &kw_p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_has_word_at(s, trim_e, kw_p, "ifdef", &is_ifdef);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_ifdef) {
        rc = c_low_has_word_at(s, trim_e, kw_p, "ifndef", &is_ifndef);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (is_ifdef || is_ifndef) {
        size_t arg_p = 0;
        rc = c_low_skip_hspace(s, kw_p + (is_ifndef ? 6 : 5), trim_e, &arg_p);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (arg_p < trim_e) {
          if (s[arg_p] == '0' || s[arg_p] == '1') {
            size_t after_d = 0;
            int is_cmt = 0;
            rc = c_low_skip_hspace(s, arg_p + 1, trim_e, &after_d);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (after_d < trim_e) {
              rc = c_low_starts_comment(s, after_d, trim_e, &is_cmt);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (after_d == trim_e || is_cmt) {
              int val = ((s[arg_p] == '1') != is_ifndef);
              rc = replace_token_with_text(tree, t, CDD_TOKEN_PREPROC_IFDEF,
                                           val ? "#if 1" : "#if 0", 5);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          } else if (s[arg_p] == '(') {
            struct c_low_strbuf_t sb;
            const char *pooled = NULL;
            size_t olen;
            memset(&sb, 0, sizeof(sb));
            rc = c_low_sb_append(&sb,
                                 is_ifndef ? "#if !defined" : "#if defined");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            rc = c_low_sb_append_len(&sb, s + arg_p, trim_e - arg_p);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            olen = sb.len;
            rc = cdd_pool_string_safe(tree, sb.data, &pooled);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            rc = c_low_sb_free(&sb);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, t, CDD_TOKEN_PREPROC_IFDEF,
                                         pooled, olen);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (C_LOW_IS_ID_START(s[arg_p])) {
            size_t id_e = arg_p + 1;
            size_t rest_p = 0;
            while (id_e < trim_e && C_LOW_IS_ID_CHAR(s[id_e]))
              id_e++;
            rc = c_low_skip_hspace(s, id_e, trim_e, &rest_p);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (rest_p < trim_e) {
              int is_cmt = 0;
              rc = c_low_starts_comment(s, rest_p, trim_e, &is_cmt);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (!is_cmt) {
                struct c_low_strbuf_t sb;
                const char *pooled = NULL;
                size_t olen;
                memset(&sb, 0, sizeof(sb));
                rc = c_low_sb_append(&sb, is_ifndef ? "#if !defined("
                                                    : "#if defined(");
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                rc = c_low_sb_append_len(&sb, s + arg_p, id_e - arg_p);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                rc = c_low_sb_append(&sb, ") ");
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                rc = c_low_sb_append_len(&sb, s + rest_p, trim_e - rest_p);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                olen = sb.len;
                rc = cdd_pool_string_safe(tree, sb.data, &pooled);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                rc = c_low_sb_free(&sb);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = replace_token_with_text(tree, t, CDD_TOKEN_PREPROC_IFDEF,
                                             pooled, olen);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
          }
        }
      } else if (trim_e > kw_p + 2 && s[trim_e - 1] == ';') {
        const char *pooled = NULL;
        rc = cdd_pool_string_safe_len(tree, s, trim_e - 1, &pooled);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, t, t->kind, pooled, trim_e - 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Performs early CST hygiene:
 * - Sanitizes invalid non-UTF-8 bytes in comments (MSVC C4828)
 * - Evaluates `__has_include` on OpenWatcom / C89 (OpenWatcom E1195)
 * - Evaluates `#if 0`/`#if 1` or hoists `#if ... #endif` out of macro argument
 *   lists (MSVC C5101)
 * - Restores `_cdd_anon_N` tags on targets supporting native anonymous
 *   structs/unions (`iso-c99`, `modern`, `legacy`, `watcom`)
 * - Normalizes C23 empty `{}` / `(T){ char _pad; }` compound literals and
 *   initializers to `{ 0 }`
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_lower_hygiene_and_preproc(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  int eval_hi =
      (ctx->config &&
       (ctx->config->target_profile == CDD_TARGET_PROFILE_WATCOM ||
        ctx->config->target_profile == CDD_TARGET_PROFILE_ISO_C89 ||
        (ctx->config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY &&
         ctx->config->msvc_ver > 0 && ctx->config->msvc_ver < 1911)));
  int native_anon =
      (!ctx->config ||
       (ctx->config->target_profile != CDD_TARGET_PROFILE_ISO_C89 &&
        ctx->config->target_profile != CDD_TARGET_PROFILE_MSVC_LEGACY &&
        !(ctx->config->target_profile == CDD_TARGET_PROFILE_DEFAULT &&
          ctx->config->target_c89)));
  int brace_d = 0;
  int agg_stack[32];
  int init_stack[32];
  int saw_eq_at_top = 0;
  cdd_c_error_t rc;

  memset(agg_stack, 0, sizeof(agg_stack));
  memset(init_stack, 0, sizeof(init_stack));

  /* 1. Sanitize invalid UTF-8 bytes in comment trivia across the tree */
  rc = c_low_sanitize_node_utf8(tree, tree->root);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    int is_pp = 0;
    int is_t_id = 0;
    if (t->length == 0)
      continue;

    rc = c_low_is_pp_tok(t, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp) {
      rc = c_low_sanitize_pp_comment_utf8(tree, t);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (eval_hi && (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
                      t->kind == CDD_TOKEN_PREPROC_IFNDEF ||
                      t->kind == CDD_TOKEN_PREPROC_ELIF)) {
        rc = c_low_rewrite_has_include_tok(ctx, t);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      continue;
    }

    if (brace_d == 0) {
      if (t->kind == CDD_TOKEN_ASSIGN)
        saw_eq_at_top = 1;
      else if (t->kind == CDD_TOKEN_SEMICOLON)
        saw_eq_at_top = 0;
    }

    if (t->kind == CDD_TOKEN_LBRACE) {
      /* Empty initializer `= {}`, nested `{ {} }`, or `(Type){}` -> `{ 0 }` */
      int is_init = (brace_d > 0 && init_stack[(brace_d - 1) & 31]);
      size_t pk = 0;
      rc = c_low_prev_nz(tree->base_tokens->tokens, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_init && pk > 0) {
        enum cdd_token_kind_t pkk = tree->base_tokens->tokens[pk - 1].kind;
        if (pkk == CDD_TOKEN_ASSIGN) {
          is_init = 1;
        } else if (pkk == CDD_TOKEN_RPAREN && (brace_d > 0 || saw_eq_at_top)) {
          size_t lp_k = pk - 1;
          int pd_c = 1;
          size_t b_lp = 0;
          int is_ctrl_p = 0;
          const cdd_token_t *btk;
          while (pd_c > 0) {
            lp_k--;
            if (tree->base_tokens->tokens[lp_k].kind == CDD_TOKEN_RPAREN)
              pd_c++;
            else if (tree->base_tokens->tokens[lp_k].kind == CDD_TOKEN_LPAREN)
              pd_c--;
          }
          rc = c_low_prev_nz(tree->base_tokens->tokens, lp_k, &b_lp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          btk = &tree->base_tokens->tokens[b_lp - 1];
          if (btk->kind == CDD_TOKEN_KEYWORD_IF) {
            is_ctrl_p = 1;
          } else {
            rc = c_low_tok_eq(btk, "while", &is_ctrl_p);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!is_ctrl_p) {
              rc = c_low_tok_eq(btk, "for", &is_ctrl_p);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (!is_ctrl_p) {
              rc = c_low_tok_eq(btk, "switch", &is_ctrl_p);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
          if (!is_ctrl_p)
            is_init = 1;
        }
      }
      init_stack[brace_d & 31] = is_init;
      if (is_init) {
        size_t nj = 0;
        rc = c_low_next_nz(tree->base_tokens->tokens, i + 1,
                           tree->base_tokens->size, &nj);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (nj < tree->base_tokens->size &&
            tree->base_tokens->tokens[nj].kind == CDD_TOKEN_RBRACE) {
          rc = replace_token_with_text(tree, &tree->base_tokens->tokens[nj],
                                       CDD_TOKEN_RBRACE, " 0 }", 4);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      {
        int is_agg = (brace_d > 0 && agg_stack[(brace_d - 1) & 31]);
        if (!is_agg) {
          rc = c_low_lbrace_is_agg(tree->base_tokens->tokens, i, 0, NULL,
                                   &is_agg);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        agg_stack[brace_d & 31] = is_agg;
      }
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      /* Restore mandatory `;` after an inner anonymous `struct`/`union` body if
         the parser record-block semicolon deduplicator zeroed its length */
      if (brace_d > 0 && agg_stack[(brace_d - 1) & 31] &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_SEMICOLON &&
          tree->base_tokens->tokens[i + 1].length == 0) {
        rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 1],
                                     CDD_TOKEN_SEMICOLON, ";", 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      continue;
    }

    /* Restore `union _cdd_anon_N { ... };` -> `union { ... };` on targets that
       natively support anonymous structs/unions */
    if (native_anon && brace_d > 0 && agg_stack[(brace_d - 1) & 31]) {
      int is_su = (t->kind == CDD_TOKEN_KEYWORD_STRUCT);
      int is_ca = 0;
      if (!is_su) {
        rc = c_low_tok_eq(t, "union", &is_su);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (is_su && i + 3 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_IDENTIFIER) {
        rc = c_low_tok_starts_with(&tree->base_tokens->tokens[i + 1],
                                   "_cdd_anon_", &is_ca);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (is_ca && tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_LBRACE) {
        size_t rb = 0;
        rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, i + 2,
                                        tree->base_tokens->size, &rb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_SEMICOLON) {
          rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 1],
                                       CDD_TOKEN_OTHER, "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }

    /* Empty compound literal `(Type){}` or `(Type){ char _pad; }` -> `{ 0 }` */
    if (t->kind == CDD_TOKEN_LPAREN && i + 3 < tree->base_tokens->size) {
      size_t rp = 0;
      rc = c_low_find_matching_delim(tree->base_tokens->tokens, i,
                                     tree->base_tokens->size, &rp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rp > i + 1 && rp + 2 < tree->base_tokens->size &&
          tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_LBRACE) {
        size_t lb = rp + 1;
        int is_empty_cl =
            (tree->base_tokens->tokens[lb + 1].kind == CDD_TOKEN_RBRACE);
        int is_pad_cl = 0;
        size_t pad_end = lb + 1;
        if (!is_empty_cl && lb + 4 < tree->base_tokens->size &&
            tree->base_tokens->tokens[lb + 4].kind == CDD_TOKEN_RBRACE) {
          char pbuf[32];
          rc = c_low_slice_text(tree->base_tokens->tokens, lb, lb + 5, pbuf,
                                sizeof(pbuf));
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (strstr(pbuf, "_pad") != NULL) {
            is_pad_cl = 1;
            pad_end = lb + 4;
          }
        }
        if (is_empty_cl || is_pad_cl) {
          char eval_ty[128];
          int is_tn = 0;
          rc = cdd_cst_eval_tokens_type(
              ctx->sem_env, ctx->sem_env->global_scope,
              &tree->base_tokens->tokens[i + 1], rp - (i + 1),
              CDD_CST_TYPE_MODE_EXACT, eval_ty, sizeof(eval_ty), &is_tn);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_tn && strcmp(eval_ty, "void") != 0) {
            rc = c_low_replace_span(tree, lb, pad_end, "{ 0 }");
            if (rc != CDD_C_SUCCESS)
              return rc;
            tree->base_tokens->tokens[lb].kind = CDD_TOKEN_LBRACE;
            if (pad_end == lb + 1) {
              rc = replace_token_with_text(tree, &tree->base_tokens->tokens[lb],
                                           CDD_TOKEN_LBRACE, "{", 1);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = replace_token_with_text(tree,
                                           &tree->base_tokens->tokens[lb + 1],
                                           CDD_TOKEN_RBRACE, " 0 }", 4);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
    }

    /* 5c: `#if` / `#ifdef` / `#else` / `#endif` inside macro call arg list */
    rc = c_low_is_ident_tok(t, &is_t_id);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_t_id && i + 4 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      static const char *const k_noncall_kw[] = {
          "for", "while", "switch", "sizeof", "__attribute__", "__declspec"};
      int is_fn_decl = 0;
      size_t lp = i + 1;
      size_t rp = lp + 1;
      int pd = 1;
      int has_brace_in = 0;
      int has_pp_in = 0;
      size_t nki;
      for (nki = 0; nki < sizeof(k_noncall_kw) / sizeof(k_noncall_kw[0]);
           nki++) {
        int eq_kw = 0;
        rc = c_low_tok_eq(t, k_noncall_kw[nki], &eq_kw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (eq_kw) {
          is_fn_decl = 1;
          break;
        }
      }

      if (!is_fn_decl && brace_d == 0 && i > 0) {
        const cdd_token_t *pt = &tree->base_tokens->tokens[i - 1];
        int pt_id = 0;
        if (pt->kind != CDD_TOKEN_KEYWORD_INT && pt->kind != CDD_TOKEN_STAR) {
          rc = c_low_is_ident_tok(pt, &pt_id);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (pt->kind == CDD_TOKEN_KEYWORD_INT || pt->kind == CDD_TOKEN_STAR ||
            pt_id) {
          is_fn_decl = 1;
        }
      }
      while (!is_fn_decl && rp < tree->base_tokens->size) {
        const cdd_token_t *rt = &tree->base_tokens->tokens[rp];
        if (rt->kind == CDD_TOKEN_LPAREN)
          pd++;
        else if (rt->kind == CDD_TOKEN_RPAREN) {
          pd--;
          if (pd == 0)
            break;
        } else if (rt->kind == CDD_TOKEN_LBRACE ||
                   rt->kind == CDD_TOKEN_RBRACE) {
          has_brace_in = 1;
        } else if (rt->kind == CDD_TOKEN_PREPROC_IFDEF ||
                   rt->kind == CDD_TOKEN_PREPROC_IFNDEF) {
          has_pp_in = 1;
        }
        rp++;
      }
      if (!is_fn_decl && !has_brace_in && has_pp_in &&
          rp < tree->base_tokens->size &&
          !(rp + 1 < tree->base_tokens->size &&
            tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_LBRACE)) {
        /* First evaluate any constant `#if 0` / `#if 1` blocks inside args */
        size_t ak = lp + 1;
        while (ak < rp) {
          cdd_token_t *at = &tree->base_tokens->tokens[ak];
          if (at->kind == CDD_TOKEN_PREPROC_IFDEF ||
              at->kind == CDD_TOKEN_PREPROC_IFNDEF) {
            int cval = -1;
            size_t bk = ak + 1;
            int ppd = 1;
            size_t el_idx = 0;
            size_t has_elif = 0;
            size_t end_idx = 0;
            rc = c_low_classify_const_pp_if(at, &cval);
            if (rc != CDD_C_SUCCESS)
              return rc;
            while (bk < rp) {
              enum cdd_token_kind_t bkind = tree->base_tokens->tokens[bk].kind;
              if (bkind == CDD_TOKEN_PREPROC_IFDEF ||
                  bkind == CDD_TOKEN_PREPROC_IFNDEF)
                ppd++;
              else if (bkind == CDD_TOKEN_PREPROC_ELIF) {
                if (ppd == 1)
                  has_elif = 1;
              } else if (bkind == CDD_TOKEN_PREPROC_ELSE) {
                if (ppd == 1)
                  el_idx = bk;
              } else if (bkind == CDD_TOKEN_PREPROC_ENDIF) {
                ppd--;
                if (ppd == 0) {
                  end_idx = bk;
                  break;
                }
              }
              bk++;
            }
            if (end_idx > ak && !has_elif && (cval == 0 || cval == 1)) {
              size_t wk;
              if (cval == 0) {
                size_t wipe_to = el_idx ? el_idx : end_idx;
                for (wk = ak; wk <= wipe_to; wk++) {
                  rc = replace_token_with_text(tree,
                                               &tree->base_tokens->tokens[wk],
                                               CDD_TOKEN_OTHER, "", 0);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
                if (el_idx) {
                  rc = replace_token_with_text(
                      tree, &tree->base_tokens->tokens[end_idx],
                      CDD_TOKEN_OTHER, "", 0);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
              } else {
                rc = replace_token_with_text(tree,
                                             &tree->base_tokens->tokens[ak],
                                             CDD_TOKEN_OTHER, "", 0);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                for (wk = el_idx ? el_idx : end_idx; wk <= end_idx; wk++) {
                  rc = replace_token_with_text(tree,
                                               &tree->base_tokens->tokens[wk],
                                               CDD_TOKEN_OTHER, "", 0);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
              }
              ak = end_idx + 1;
              continue;
            }
          }
          ak++;
        }

        /* Hoist remaining symbolic `#if ... [#elif ...] [#else ...] #endif` */
        {
          struct c_low_pp_arg_blk_t blks[8];
          size_t choices[8];
          size_t num_blks = 0;
          int ppd = 0;
          memset(blks, 0, sizeof(blks));
          memset(choices, 0, sizeof(choices));
          for (ak = lp + 1; ak < rp; ak++) {
            const cdd_token_t *at = &tree->base_tokens->tokens[ak];
            if (at->length == 0)
              continue;
            if (at->kind == CDD_TOKEN_PREPROC_IFDEF ||
                at->kind == CDD_TOKEN_PREPROC_IFNDEF) {
              if (ppd == 0 && num_blks < 8) {
                blks[num_blks].pp_if = ak;
                blks[num_blks].br_dirs[0] = ak;
                blks[num_blks].num_br = 1;
              }
              ppd++;
            } else if (at->kind == CDD_TOKEN_PREPROC_ELIF) {
              if (ppd == 1 && num_blks < 8 && blks[num_blks].num_br < 15) {
                blks[num_blks].br_dirs[blks[num_blks].num_br++] = ak;
              }
            } else if (at->kind == CDD_TOKEN_PREPROC_ELSE) {
              if (ppd == 1 && num_blks < 8 && blks[num_blks].num_br < 15) {
                blks[num_blks].br_dirs[blks[num_blks].num_br++] = ak;
                blks[num_blks].saw_else = 1;
              }
            } else if (at->kind == CDD_TOKEN_PREPROC_ENDIF && ppd > 0) {
              ppd--;
              if (ppd == 0 && num_blks < 8) {
                blks[num_blks].pp_end = ak;
                blks[num_blks].br_dirs[blks[num_blks].num_br] = ak;
                num_blks++;
              }
            }
          }
          if (num_blks > 0) {
            struct c_low_strbuf_t hsb;
            memset(&hsb, 0, sizeof(hsb));
            rc = c_low_sb_append(&hsb, "\n");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&hsb));
            }
            rc = c_low_emit_hoisted_call_rec(&hsb, tree->base_tokens->tokens, i,
                                             rp, blks, num_blks, 0, choices, 0);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&hsb));
            }
            rc = c_low_replace_span(tree, i, rp, hsb.data);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&hsb));
            }
            rc = c_low_sb_free(&hsb);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = rp;
            continue;
          }
        }
      }
    }
  }
  if (ctx->is_msvc || (ctx->config && (ctx->config->with_auto_win_msvc &
                                       CDD_AWM_FLAG_ACTIVE) != 0)) {
    return c_low_sanitize_msvc_preproc_c4067_c5106(tree);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `nm` is defined by `#define nm ...` in `tree` with a body
 * containing only compile-time constant tokens (types, `sizeof`, literals, or
 * other constant `#define` macros).
 *
 * @param[in] ctx Lowering context.
 * @param[in] nm Macro identifier name to look up.
 * @param[in] depth Recursion depth guard.
 * @param[out] out_const Receives 1 if `nm` is a constant `#define` in this TU.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_is_const_tu_macro(struct c_lowering_ctx_t *ctx,
                                             const char *nm, int depth,
                                             int *out_const) {
  size_t nlen = strlen(nm);
  size_t ti;
  cdd_c_error_t rc;
  *out_const = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (depth > 8)
    return CDD_C_SUCCESS;

  for (ti = 0; ti < ctx->tree->base_tokens->size; ti++) {
    const cdd_token_t *dt = &ctx->tree->base_tokens->tokens[ti];
    const char *s;
    size_t len, p = 0;
    int has_nm = 0;
    if (dt->kind != CDD_TOKEN_PREPROC_DEFINE)
      continue;
    s = (const char *)dt->start;
    len = dt->length;
    rc = c_low_skip_hspace(s, 1, len, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_skip_hspace(s, p + 6, len, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_has_word_at(s, len, p, nm, &has_nm);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (has_nm) {
      /* Found `#define nm ...`; record optional `(param, ...)` span */
      size_t param_s = 0;
      size_t param_e = 0;
      p += nlen;
      if (p < len && s[p] == '(') {
        param_s = ++p;
        while (p < len && s[p] != ')')
          p++;
        param_e = p;
        if (p < len)
          p++;
      }
      /* Scan replacement body tokens */
      while (p < len) {
        if (s[p] == '"' || s[p] == '\'') {
          rc = c_low_scan_quoted(s, p, len, &p);
          if (rc != CDD_C_SUCCESS)
            return rc;
          continue;
        }
        if (C_LOW_IS_ID_START(s[p])) {
          size_t is = p;
          char id[96];
          size_t il;
          size_t pi;
          int ok = 0;
          while (p < len && C_LOW_IS_ID_CHAR(s[p]))
            p++;
          il = p - is;
          if (il >= sizeof(id))
            return CDD_C_SUCCESS;
          memcpy(id, s + is, il);
          id[il] = '\0';
          {
            static const char *const k_cm_kw[] = {
                "sizeof", "_Alignof", "__alignof", "__alignof__",
                "int",    "unsigned", "signed",    "long",
                "short",  "char",     "double",    "float",
                "void",   "size_t",   "ptrdiff_t"};
            for (pi = 0; pi < sizeof(k_cm_kw) / sizeof(k_cm_kw[0]); pi++) {
              if (strcmp(id, k_cm_kw[pi]) == 0) {
                ok = 1;
                break;
              }
            }
          }
          for (pi = param_s; !ok && pi < param_e; pi++) {
            int has_prm = 0;
            rc = c_low_has_word_at(s + param_s, param_e - param_s, pi - param_s,
                                   id, &has_prm);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (has_prm)
              ok = 1;
          }
          if (!ok) {
            int has_low = 0;
            for (pi = 0; pi < il; pi++) {
              if (islower((unsigned char)id[pi]))
                has_low = 1;
            }
            if (!has_low)
              ok = 1;
          }
          if (!ok) {
            cdd_cst_symbol_t *sym = NULL;
            rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, id,
                                        CDD_CST_SYMBOL_ENUM_CONSTANT, &sym);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (sym != NULL)
              ok = 1;
            if (!ok) {
              rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, id,
                                          CDD_CST_SYMBOL_TYPEDEF, &sym);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (sym != NULL)
                ok = 1;
            }
          }
          if (!ok) {
            rc = c_low_is_const_tu_macro(ctx, id, depth + 1, &ok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (!ok)
            return CDD_C_SUCCESS;
          continue;
        }
        p++;
      }
      *out_const = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` is a standard C primitive/stdint type keyword or
 * qualifier (never a runtime VLA variable name).
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_ty Set to 1 if `tok` is a builtin type/qualifier keyword.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_is_builtin_type_or_qual(const cdd_token_t *tok,
                                                   int *out_is_ty) {
  static const char *const k_ty_kw[] = {
      "void",     "char",     "short",     "int",      "long",
      "float",    "double",   "signed",    "unsigned", "_Bool",
      "bool",     "const",    "volatile",  "restrict", "__restrict",
      "size_t",   "ssize_t",  "ptrdiff_t", "intptr_t", "uintptr_t",
      "int8_t",   "int16_t",  "int32_t",   "int64_t",  "uint8_t",
      "uint16_t", "uint32_t", "uint64_t",  "_Complex", "complex",
      "_Atomic",  "struct",   "union",     "enum",     "__int128"};
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ty = 0;
  for (i = 0; i < sizeof(k_ty_kw) / sizeof(k_ty_kw[0]); i++) {
    int eq = 0;
    rc = c_low_tok_eq(tok, k_ty_kw[i], &eq);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (eq) {
      *out_is_ty = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_builtin_type_or_qual`. */
#define c_low_is_builtin_type_or_qual(tok, out_is_ty)                          \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_builtin_type_or_qual((tok), (out_is_ty)))
#endif

/**
 * @brief Checks if `toks[s..e_excl)` contains a runtime variable reference
 * (making an array bound a C99 VLA rather than an integer constant expression).
 *
 * @param[in] ctx Lowering context.
 * @param[in] toks Token array.
 * @param[in] s Start index.
 * @param[in] e_excl End index (exclusive).
 * @param[out] out_is_vla Set to 1 if runtime VLA bound.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_is_vla_bound(struct c_lowering_ctx_t *ctx,
                                        const cdd_token_t *toks, size_t s,
                                        size_t e_excl, int *out_is_vla) {
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_vla = 0;
  for (k = s; k < e_excl; k++) {
    const cdd_token_t *tk = &toks[k];
    if (tk->length == 0)
      continue;
    if (tk->kind == CDD_TOKEN_IDENTIFIER) {
      static const char *const k_sz_ops[] = {"sizeof", "_Alignof", "__alignof",
                                             "__alignof__", "offsetof"};
      size_t oi;
      int is_sz_op = 0;
      for (oi = 0; oi < sizeof(k_sz_ops) / sizeof(k_sz_ops[0]); oi++) {
        size_t ol = strlen(k_sz_ops[oi]);
        if (tk->length == ol && memcmp(tk->start, k_sz_ops[oi], ol) == 0) {
          is_sz_op = 1;
          break;
        }
      }
      if (is_sz_op) {
        size_t nx = 0;
        rc = c_low_next_nz(toks, k + 1, e_excl, &nx);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (nx < e_excl && toks[nx].kind == CDD_TOKEN_LPAREN) {
          rc = c_low_find_matching_delim(toks, nx, e_excl, &k);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          k = nx;
        }
        continue;
      }
    }
    {
      int is_bty = 0;
      rc = c_low_is_builtin_type_or_qual(tk, &is_bty);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_bty)
        continue;
    }
    if (tk->kind == CDD_TOKEN_IDENTIFIER && tk->length < 120) {
      char nm[128];
      cdd_cst_symbol_t *esym = NULL;
      size_t ci;
      int has_lower = 0;
      int is_cmac = 0;
      if (tk->length == 10 && memcmp(tk->start, "__min_size", 10) == 0) {
        *out_is_vla = 1;
        return CDD_C_SUCCESS;
      }
      for (ci = 0; ci < tk->length; ci++) {
        if (islower((unsigned char)tk->start[ci])) {
          has_lower = 1;
          break;
        }
      }
      if (!has_lower)
        continue;
      memcpy(nm, tk->start, tk->length);
      nm[tk->length] = '\0';
      rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, nm,
                                  CDD_CST_SYMBOL_ENUM_CONSTANT, &esym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (esym != NULL)
        continue;
      rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, nm,
                                  CDD_CST_SYMBOL_TYPEDEF, &esym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (esym != NULL)
        continue;
      rc = c_low_is_const_tu_macro(ctx, nm, 0, &is_cmac);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_cmac)
        continue;
      *out_is_vla = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `toks[idx]` (`nullptr` or `constexpr`) sits in a declaration
 * or identifier-only syntactic position (variable, parameter, field, enum,
 * typedef, address-of, member access, or assignment target).
 *
 * @param[in] ctx Lowering context.
 * @param[in] toks Token array.
 * @param[in] n Total token count.
 * @param[in] idx Index of `nullptr` or `constexpr` token.
 * @param[in] is_constexpr 1 if checking `constexpr`, 0 if checking `nullptr`.
 * @param[out] out_is_ident Set to 1 if used/declared as an identifier.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_is_c23_kw_ident_pos(struct c_lowering_ctx_t *ctx,
                                               const cdd_token_t *toks,
                                               size_t n, size_t idx,
                                               int is_constexpr,
                                               int *out_is_ident) {
  const cdd_token_t *prev = NULL;
  const cdd_token_t *next = NULL;
  size_t pk = 0;
  size_t nk = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ident = 0;
  rc = c_low_prev_nz(toks, idx, &pk);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_next_nz(toks, idx + 1, n, &nk);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (pk > 0) {
    int is_td = 0;
    prev = &toks[pk - 1];
    if (prev->kind == CDD_TOKEN_DOT || prev->kind == CDD_TOKEN_ARROW ||
        (prev->length == 1 && prev->start[0] == '&')) {
      *out_is_ident = 1;
      return CDD_C_SUCCESS;
    }
    rc = c_low_tok_eq(prev, "typedef", &is_td);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_td) {
      *out_is_ident = 1;
      return CDD_C_SUCCESS;
    }
    if (!is_constexpr) {
      int prev_bty = 0;
      rc = c_low_is_builtin_type_or_qual(prev, &prev_bty);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (prev_bty || prev->kind == CDD_TOKEN_STAR) {
        *out_is_ident = 1;
        return CDD_C_SUCCESS;
      }
      if (prev->kind == CDD_TOKEN_IDENTIFIER) {
        char nm[128];
        cdd_cst_symbol_t *ts = NULL;
        rc = c_low_slice_text(toks, pk - 1, pk, nm, sizeof(nm));
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, nm,
                                    CDD_CST_SYMBOL_TYPEDEF, &ts);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (ts != NULL) {
          *out_is_ident = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
  }

  if (nk < n) {
    static const enum cdd_token_kind_t k_any_follow[] = {
        CDD_TOKEN_ASSIGN, CDD_TOKEN_LBRACKET, CDD_TOKEN_LPAREN, CDD_TOKEN_DOT,
        CDD_TOKEN_ARROW};
    static const enum cdd_token_kind_t k_cx_follow[] = {
        CDD_TOKEN_SEMICOLON, CDD_TOKEN_COMMA, CDD_TOKEN_RPAREN,
        CDD_TOKEN_RBRACKET,  CDD_TOKEN_PLUS,  CDD_TOKEN_MINUS,
        CDD_TOKEN_SLASH,     CDD_TOKEN_EQ,    CDD_TOKEN_NEQ,
        CDD_TOKEN_COLON};
    size_t fi;
    next = &toks[nk];
    for (fi = 0; fi < sizeof(k_any_follow) / sizeof(k_any_follow[0]); fi++) {
      if (next->kind == k_any_follow[fi]) {
        *out_is_ident = 1;
        return CDD_C_SUCCESS;
      }
    }
    if (is_constexpr) {
      for (fi = 0; fi < sizeof(k_cx_follow) / sizeof(k_cx_follow[0]); fi++) {
        if (next->kind == k_cx_follow[fi]) {
          *out_is_ident = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers C23 `_Countof(arr)` and `<stdcountof.h>` `countof(arr)`
 * expressions (innermost-first) to `((size_t)(sizeof(arr) / sizeof((arr)[0])))`
 * while preserving user-defined `countof` functions, variables, or macros.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_lower_countof(struct c_lowering_ctx_t *ctx) {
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
 * @brief Lowers C23 additions (`[[...]]`, `nullptr`, `constexpr`, `1'000`,
 * `<stdckdint.h>`, `<stdcountof.h>`, `_Countof`/`countof`, 1-argument
 * `static_assert`), `max_align_t`, and `restrict` / `_Thread_local` keywords.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_lower_keywords_and_c23(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  int tu_has_nullptr_id = 0;
  int tu_has_constexpr_id = 0;
  int in_enum = 0;
  int lower_max_align = (ctx->is_msvc || ctx->is_legacy_c89 ||
                         (ctx->config && ctx->config->target_profile ==
                                             CDD_TARGET_PROFILE_ISO_C99));
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (lower_max_align) {
    cdd_cst_symbol_t *ma_td = NULL;
    rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, "max_align_t",
                                CDD_CST_SYMBOL_TYPEDEF, &ma_td);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ma_td != NULL)
      lower_max_align = 0;
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    const cdd_token_t *tk = &tree->base_tokens->tokens[i];
    int is_enum_kw = 0;
    int is_cx_tok;
    int is_np_tok;
    if (tk->length == 0)
      continue;
    rc = c_low_tok_eq(tk, "enum", &is_enum_kw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_enum_kw) {
      size_t ek = 0;
      rc = c_low_next_nz(tree->base_tokens->tokens, i + 1,
                         tree->base_tokens->size, &ek);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (ek < tree->base_tokens->size) {
        int ek_id = 0;
        rc = c_low_is_ident_tok(&tree->base_tokens->tokens[ek], &ek_id);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (ek_id) {
          rc = c_low_next_nz(tree->base_tokens->tokens, ek + 1,
                             tree->base_tokens->size, &ek);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      if (ek < tree->base_tokens->size &&
          tree->base_tokens->tokens[ek].kind == CDD_TOKEN_LBRACE) {
        in_enum = 1;
      }
    } else if (in_enum && tk->kind == CDD_TOKEN_RBRACE) {
      in_enum = 0;
    }
    is_cx_tok = (tk->kind == CDD_TOKEN_KEYWORD_CONSTEXPR);
    is_np_tok = (!is_cx_tok && tk->kind == CDD_TOKEN_IDENTIFIER &&
                 tk->length == 7 && memcmp(tk->start, "nullptr", 7) == 0);
    if (is_cx_tok || is_np_tok) {
      int is_id = in_enum;
      if (!is_id) {
        rc = c_low_is_c23_kw_ident_pos(ctx, tree->base_tokens->tokens,
                                       tree->base_tokens->size, i, is_cx_tok,
                                       &is_id);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (is_id) {
        if (is_cx_tok)
          tu_has_constexpr_id = 1;
        else
          tu_has_nullptr_id = 1;
      }
    }
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    /* Strip C23 digit separators (`1'000` -> `1000`) in numeric literals, or if
       lexer split `1` `'000'` across adjacent tokens */
    if (t->kind == CDD_TOKEN_NUMBER && memchr(t->start, '\'', t->length)) {
      char nbuf[128];
      size_t k = 0;
      size_t w = 0;
      const char *pn = NULL;
      while (k < t->length && w + 1 < sizeof(nbuf)) {
        if (t->start[k] != '\'')
          nbuf[w++] = (char)t->start[k];
        k++;
      }
      nbuf[w] = '\0';
      rc = cdd_pool_string_safe(tree, nbuf, &pn);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, t, CDD_TOKEN_NUMBER, pn, w);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }

    /* `#include <stdckdint.h>`, `<stdcountof.h>`, and C89 `<stdbool.h>` */
    if (t->kind == CDD_TOKEN_PREPROC_INCLUDE) {
      int has_ckd = 0;
      int has_cnt = 0;
      int has_sb = 0;
      rc = c_low_tok_contains(t, "stdckdint.h", &has_ckd);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (has_ckd) {
        static const char k_ckd_inc[] =
            "/* <stdckdint.h> lowered */\n"
            "#ifndef ckd_add\n"
            "#define ckd_add(r, a, b) __cdd_ckd_add(r, a, b)\n"
            "#endif\n"
            "#ifndef ckd_sub\n"
            "#define ckd_sub(r, a, b) __cdd_ckd_sub(r, a, b)\n"
            "#endif\n"
            "#ifndef ckd_mul\n"
            "#define ckd_mul(r, a, b) __cdd_ckd_mul(r, a, b)\n"
            "#endif\n";
        ctx->used_ckd = 1;
        rc = replace_token_with_text(tree, t, t->kind, k_ckd_inc,
                                     sizeof(k_ckd_inc) - 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }
      rc = c_low_tok_contains(t, "stdcountof.h", &has_cnt);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (has_cnt) {
        static const char k_cnt_inc[] =
            "/* <stdcountof.h> lowered */\n#include <stddef.h>\n";
        rc = replace_token_with_text(tree, t, t->kind, k_cnt_inc,
                                     sizeof(k_cnt_inc) - 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }
      if (ctx->is_legacy_c89) {
        rc = c_low_tok_contains(t, "stdbool.h", &has_sb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (has_sb) {
          static const char k_sb_inc[] =
              "/* <stdbool.h> lowered */\n"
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
              "#endif\n";
          rc = replace_token_with_text(tree, t, t->kind, k_sb_inc,
                                       sizeof(k_sb_inc) - 1);
          if (rc != CDD_C_SUCCESS)
            return rc;
          continue;
        }
      }
    }

    if (lower_max_align && t->kind == CDD_TOKEN_PREPROC_DEFINE) {
      int has_ma = 0;
      rc = c_low_tok_contains(t, "max_align_t", &has_ma);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (has_ma)
        ctx->used_max_align_shim = 1;
      continue;
    }

    /* C23 `[[ ... ]]` attributes */
    if (t->kind == CDD_TOKEN_LBRACKET && i + 3 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LBRACKET &&
        tree->base_tokens->tokens[i + 1].offset == t->offset + 1) {
      size_t k = i + 2;
      int bd = 2;
      size_t end_rb = 0;
      char attr_nm[64];
      attr_nm[0] = '\0';
      for (; k < tree->base_tokens->size; k++) {
        if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_LBRACKET)
          bd++;
        else if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_RBRACKET) {
          bd--;
          if (bd == 0) {
            end_rb = k;
            break;
          }
        } else if (attr_nm[0] == '\0' &&
                   tree->base_tokens->tokens[k].kind == CDD_TOKEN_IDENTIFIER) {
          size_t al = tree->base_tokens->tokens[k].length < 63
                          ? tree->base_tokens->tokens[k].length
                          : 63;
          /* If `gnu::nodiscard`, take the identifier after `::` */
          if (k + 3 < tree->base_tokens->size &&
              tree->base_tokens->tokens[k + 1].kind == CDD_TOKEN_COLON &&
              tree->base_tokens->tokens[k + 2].kind == CDD_TOKEN_COLON &&
              tree->base_tokens->tokens[k + 3].kind == CDD_TOKEN_IDENTIFIER) {
            k += 3;
            al = tree->base_tokens->tokens[k].length < 63
                     ? tree->base_tokens->tokens[k].length
                     : 63;
          }
          memcpy(attr_nm, tree->base_tokens->tokens[k].start, al);
          attr_nm[al] = '\0';
          if (al > 4 && attr_nm[0] == '_' && attr_nm[1] == '_' &&
              attr_nm[al - 2] == '_' && attr_nm[al - 1] == '_') {
            memmove(attr_nm, attr_nm + 2, al - 4);
            attr_nm[al - 4] = '\0';
          }
        }
      }
      if (end_rb > i + 1) {
        const char *repl = "";
        if (strcmp(attr_nm, "noreturn") == 0) {
          const char *nr_kw = ctx->is_msvc
                                  ? "__declspec(noreturn)"
                                  : (!ctx->is_legacy_c89 ? "_Noreturn" : "");
          rc = c_low_apply_noreturn_span(ctx, i, end_rb, nr_kw);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = end_rb;
          continue;
        }
        if (ctx->is_msvc) {
          if (strcmp(attr_nm, "nodiscard") == 0 ||
              strcmp(attr_nm, "warn_unused_result") == 0)
            repl = "_Check_return_";
          else if (strcmp(attr_nm, "deprecated") == 0)
            repl = "__declspec(deprecated)";
        }
        rc = c_low_replace_span(tree, i, end_rb, repl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        i = end_rb;
        continue;
      }
    }

    if (t->kind == CDD_TOKEN_KEYWORD_CONSTEXPR) {
      if (tu_has_constexpr_id) {
        t->kind = CDD_TOKEN_IDENTIFIER;
        continue;
      }
      rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "const", 5);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }

    if (t->kind == CDD_TOKEN_IDENTIFIER) {
      if (t->length == 7 && memcmp(t->start, "nullptr", 7) == 0) {
        if (!tu_has_nullptr_id) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "((void *)0)", 11);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else if (t->length == 9 && memcmp(t->start, "_Noreturn", 9) == 0) {
        const char *nr_kw = ctx->is_msvc
                                ? "__declspec(noreturn)"
                                : (!ctx->is_legacy_c89 ? "_Noreturn" : "");
        rc = c_low_apply_noreturn_span(ctx, i, i, nr_kw);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if ((t->length == 8 && memcmp(t->start, "restrict", 8) == 0) ||
                 (t->length == 10 && memcmp(t->start, "__restrict", 10) == 0) ||
                 (t->length == 12 &&
                  memcmp(t->start, "__restrict__", 12) == 0)) {
        int is_macro_arg =
            (i >= 2 && i + 1 < tree->base_tokens->size &&
             tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_LPAREN &&
             tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_RPAREN &&
             tree->base_tokens->tokens[i - 2].kind == CDD_TOKEN_IDENTIFIER);
        if (!is_macro_arg) {
          if (ctx->is_msvc) {
            if (t->length != 10) {
              rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                           "__restrict", 10);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          } else if (ctx->is_iso_c89) {
            rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (t->length == 12) {
            rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                         "restrict", 8);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      } else if ((t->length == 13 &&
                  memcmp(t->start, "_Thread_local", 13) == 0) ||
                 (t->length == 12 &&
                  memcmp(t->start, "thread_local", 12) == 0) ||
                 (t->length == 8 && memcmp(t->start, "__thread", 8) == 0)) {
        if (ctx->is_msvc) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "__declspec(thread)", 18);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (ctx->is_iso_c89) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "/* thread_local */", 18);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (t->length != 13 && ctx->config &&
                   ctx->config->target_profile == CDD_TARGET_PROFILE_ISO_C11) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "_Thread_local", 13);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else if (!ctx->is_msvc && !ctx->is_iso_c89 && t->length == 8 &&
                 memcmp(t->start, "_Alignas", 8) == 0 && ctx->config &&
                 ctx->config->target_profile == CDD_TARGET_PROFILE_ISO_C99 &&
                 i + 3 < tree->base_tokens->size &&
                 tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t rp_a = i + 2;
        int pd_a = 1;
        while (rp_a < tree->base_tokens->size) {
          if (tree->base_tokens->tokens[rp_a].kind == CDD_TOKEN_LPAREN)
            pd_a++;
          else if (tree->base_tokens->tokens[rp_a].kind == CDD_TOKEN_RPAREN) {
            pd_a--;
            if (pd_a == 0)
              break;
          }
          rp_a++;
        }
        if (rp_a < tree->base_tokens->size) {
          char al_c99[96];
          char repl_c99[160];
          rc = c_low_slice_text(tree->base_tokens->tokens, i + 2, rp_a, al_c99,
                                sizeof(al_c99));
          if (rc != CDD_C_SUCCESS)
            return rc;
          CDD_SNPRINTF(repl_c99, sizeof(repl_c99),
                       "__attribute__((__aligned__(%s)))", al_c99);
          rc = c_low_replace_span(tree, i, rp_a, repl_c99);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rp_a;
        }
      } else if ((t->length == 7 && memcmp(t->start, "ckd_add", 7) == 0) ||
                 (t->length == 7 && memcmp(t->start, "ckd_sub", 7) == 0) ||
                 (t->length == 7 && memcmp(t->start, "ckd_mul", 7) == 0)) {
        char ckd_nm[32];
        const char *pc = NULL;
        ctx->used_ckd = 1;
        CDD_SNPRINTF(ckd_nm, sizeof(ckd_nm), "__cdd_%.*s", (int)t->length,
                     (const char *)t->start);
        rc = cdd_pool_string_safe(tree, ckd_nm, &pc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pc,
                                     strlen(pc));
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (lower_max_align && t->length == 11 &&
                 memcmp(t->start, "max_align_t", 11) == 0) {
        size_t pk_ma = 0;
        rc = c_low_prev_nz(tree->base_tokens->tokens, i, &pk_ma);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!(pk_ma > 0 && ((int)(tree->base_tokens->tokens[pk_ma - 1].kind ==
                                  CDD_TOKEN_DOT) |
                            (int)(tree->base_tokens->tokens[pk_ma - 1].kind ==
                                  CDD_TOKEN_ARROW)))) {
          ctx->used_max_align_shim = 1;
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "cdd_max_align_t", 15);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else if (!ctx->is_legacy_c89 &&
                 ((t->length == 13 &&
                   memcmp(t->start, "static_assert", 13) == 0) ||
                  (t->length == 14 &&
                   memcmp(t->start, "_Static_assert", 14) == 0))) {
        size_t lp_sa = 0;
        rc = c_low_next_nz(tree->base_tokens->tokens, i + 1,
                           tree->base_tokens->size, &lp_sa);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (lp_sa < tree->base_tokens->size &&
            tree->base_tokens->tokens[lp_sa].kind == CDD_TOKEN_LPAREN) {
          size_t rp_sa = 0;
          rc = c_low_find_matching_delim(tree->base_tokens->tokens, lp_sa,
                                         tree->base_tokens->size, &rp_sa);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (rp_sa < tree->base_tokens->size && rp_sa > lp_sa + 1) {
            size_t sk_sa;
            int pd_sa = 0;
            int has_cma = 0;
            for (sk_sa = lp_sa + 1; sk_sa < rp_sa; sk_sa++) {
              enum cdd_token_kind_t kk = tree->base_tokens->tokens[sk_sa].kind;
              pd_sa += C_LOW_TOK_NEST_DELTA(kk);
              if (pd_sa == 0 && kk == CDD_TOKEN_COMMA) {
                has_cma = 1;
                break;
              }
            }
            if (t->length == 13) {
              rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                           "_Static_assert", 14);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (!has_cma) {
              rc = c_low_prepend_tok(tree, &tree->base_tokens->tokens[rp_sa],
                                     ", \"static_assert\"");
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
    }
  }
  return c_lower_countof(ctx);
}

/**
 * @brief Lowers C99 array parameter qualifiers (`f(T a[static 16])`,
 * `f(T a[restrict 16])`, `f(T a[const N])`) and VLA parameters (`f(int n, T
 * a[n])`, `f(T a[*])`) to pointer parameters (`T *a` / `T * __restrict a`).
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_lower_array_params(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  int brace_d = 0;
  int pp_save_d[16];
  int pp_d = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  for (i = 0; i + 2 < tree->base_tokens->size; i++) {
    enum cdd_token_kind_t ik = tree->base_tokens->tokens[i].kind;
    if (tree->base_tokens->tokens[i].length == 0)
      continue;
    if (ik == CDD_TOKEN_PREPROC_IFDEF || ik == CDD_TOKEN_PREPROC_IFNDEF) {
      pp_save_d[pp_d & 15] = brace_d;
      pp_d++;
      continue;
    }
    if (ik == CDD_TOKEN_PREPROC_ELSE || ik == CDD_TOKEN_PREPROC_ELIF) {
      if (pp_d > 0 && brace_d > pp_save_d[(pp_d - 1) & 15])
        brace_d = pp_save_d[(pp_d - 1) & 15];
      continue;
    }
    if (ik == CDD_TOKEN_PREPROC_ENDIF) {
      if (pp_d > 0)
        pp_d--;
      continue;
    }
    if (ik == CDD_TOKEN_LBRACE) {
      brace_d++;
      continue;
    }
    if (ik == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      continue;
    }
    if (brace_d > 0)
      continue;
    /* Identify function parameter lists: `<fn_ident> ( ... )` followed by `{`
       or `;` */
    if (ik == CDD_TOKEN_IDENTIFIER &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      const cdd_token_t *fn_t = &tree->base_tokens->tokens[i];
      size_t lp = i + 1;
      size_t rp = lp + 1;
      int pd = 1;
      if (fn_t->length == 6 && memcmp(fn_t->start, "sizeof", 6) == 0) {
        continue;
      }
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
      if (rp >= tree->base_tokens->size || rp + 1 >= tree->base_tokens->size)
        continue;
      if (tree->base_tokens->tokens[rp + 1].kind != CDD_TOKEN_LBRACE &&
          tree->base_tokens->tokens[rp + 1].kind != CDD_TOKEN_SEMICOLON) {
        continue;
      }

      /* Walk top-level parameters inside `( ... )` */
      {
        size_t ps = lp + 1;
        while (ps < rp) {
          size_t pe = ps;
          int ppd = 0;
          while (pe < rp) {
            if (tree->base_tokens->tokens[pe].kind == CDD_TOKEN_LPAREN ||
                tree->base_tokens->tokens[pe].kind == CDD_TOKEN_LBRACKET)
              ppd++;
            else if (tree->base_tokens->tokens[pe].kind == CDD_TOKEN_RPAREN ||
                     tree->base_tokens->tokens[pe].kind == CDD_TOKEN_RBRACKET)
              ppd--;
            else if (ppd == 0 &&
                     tree->base_tokens->tokens[pe].kind == CDD_TOKEN_COMMA)
              break;
            pe++;
          }
          /* Check if parameter `[ps..pe)` has `Type [ident] [ ... ]` */
          {
            size_t lb = ps;
            while (lb < pe &&
                   tree->base_tokens->tokens[lb].kind != CDD_TOKEN_LBRACKET &&
                   tree->base_tokens->tokens[lb].kind != CDD_TOKEN_LPAREN)
              lb++;
            if (lb >= ps + 1 && lb + 1 < pe &&
                tree->base_tokens->tokens[lb].kind == CDD_TOKEN_LBRACKET) {
              size_t sk;
              int have_type_noun = 0;
              int has_param_name = 0;
              size_t param_id_idx = 0;
              for (sk = ps; sk < lb; sk++) {
                const cdd_token_t *st = &tree->base_tokens->tokens[sk];
                int is_bty = 0;
                int skip_q = (st->kind == CDD_TOKEN_STAR);
                int is_tag = 0;
                int is_st_id = 0;
                if (!skip_q) {
                  rc = c_low_is_cvr_qual_tok(st, &skip_q);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
                if (!skip_q) {
                  rc = c_low_tok_eq(st, "register", &skip_q);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
                if (!skip_q) {
                  rc = c_low_tok_eq(st, "_Atomic", &skip_q);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
                if (skip_q)
                  continue;

                is_tag = (st->kind == CDD_TOKEN_KEYWORD_STRUCT);
                if (!is_tag) {
                  rc = c_low_tok_eq(st, "union", &is_tag);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
                if (!is_tag) {
                  rc = c_low_tok_eq(st, "enum", &is_tag);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
                if (is_tag) {
                  int tag_id = 0;
                  have_type_noun = 1;
                  rc = c_low_is_ident_tok(&tree->base_tokens->tokens[sk + 1],
                                          &tag_id);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (tag_id)
                    sk++;
                  continue;
                }
                rc = c_low_is_builtin_type_or_qual(st, &is_bty);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (is_bty) {
                  have_type_noun = 1;
                  continue;
                }
                rc = c_low_is_ident_tok(st, &is_st_id);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (is_st_id) {
                  if (!have_type_noun) {
                    have_type_noun = 1;
                  } else {
                    has_param_name = 1;
                    param_id_idx = sk;
                  }
                }
              }
              if (have_type_noun) {
                size_t rb0 = lb + 1;
                int bd = 1;
                int has_qual = 0;
                int has_restrict = 0;
                int has_const = 0;
                int has_star = 0;
                int is_vla = 0;
                while (rb0 < pe) {
                  cdd_token_t *bt = &tree->base_tokens->tokens[rb0];
                  if (bt->kind == CDD_TOKEN_LBRACKET)
                    bd++;
                  else if (bt->kind == CDD_TOKEN_RBRACKET) {
                    bd--;
                    if (bd == 0)
                      break;
                  } else if (bd == 1) {
                    if (bt->kind == CDD_TOKEN_STAR)
                      has_star = 1;
                    else if (bt->kind == CDD_TOKEN_IDENTIFIER) {
                      if (bt->length == 6 &&
                          memcmp(bt->start, "static", 6) == 0)
                        has_qual = 1;
                      else if ((bt->length == 8 &&
                                memcmp(bt->start, "restrict", 8) == 0) ||
                               (bt->length == 10 &&
                                memcmp(bt->start, "__restrict", 10) == 0)) {
                        has_qual = 1;
                        has_restrict = 1;
                      } else if (bt->length == 5 &&
                                 memcmp(bt->start, "const", 5) == 0) {
                        has_qual = 1;
                        has_const = 1;
                      } else if (bt->length == 8 &&
                                 memcmp(bt->start, "volatile", 8) == 0) {
                        has_qual = 1;
                      }
                    }
                  }
                  rb0++;
                }
                if (rb0 < pe && !has_qual && !has_star) {
                  rc = c_low_is_vla_bound(ctx, tree->base_tokens->tokens,
                                          lb + 1, rb0, &is_vla);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
                if (rb0 < pe && (has_qual || has_star || is_vla)) {
                  while (rb0 + 1 < pe &&
                         tree->base_tokens->tokens[rb0 + 1].kind ==
                             CDD_TOKEN_LBRACKET) {
                    rb0 += 2;
                    while (rb0 < pe && tree->base_tokens->tokens[rb0].kind !=
                                           CDD_TOKEN_RBRACKET)
                      rb0++;
                  }
                  if (rb0 + 1 == pe) {
                    char pdecl[192];
                    if (has_param_name) {
                      cdd_token_t *id_t =
                          &tree->base_tokens->tokens[param_id_idx];
                      const char *qstr = "";
                      if (has_restrict)
                        qstr = ctx->is_msvc ? " __restrict " : " restrict ";
                      else if (has_const)
                        qstr = " const ";
                      CDD_SNPRINTF(pdecl, sizeof(pdecl), "*%s%.*s", qstr,
                                   (int)id_t->length,
                                   (const char *)id_t->start);
                      rc = c_low_replace_span(tree, param_id_idx, rb0, pdecl);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                    } else {
                      const char *qstr = "";
                      if (has_restrict)
                        qstr = ctx->is_msvc ? " __restrict" : " restrict";
                      else if (has_const)
                        qstr = " const";
                      CDD_SNPRINTF(pdecl, sizeof(pdecl), "*%s", qstr);
                      rc = c_low_replace_span(tree, lb, rb0, pdecl);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                    }
                  }
                }
              }
            }
          }
          ps = (pe < rp) ? (pe + 1) : pe;
        }
      }
      i = rp;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers local C99 Variable Length Arrays (arbitrary size expressions,
 * multi-dimensional VLAs, scoped `sizeof(vla)`, and `alloca`/`malloc`/`hybrid`
 * modes with scope/return/break/continue cleanup).
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_lower_vlas(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  struct {
    char name[96];
    char elems_expr[256];
    char dim_exprs[4][128];
    int dims;
    int depth;
    int mode; /* 0 alloca, 1 malloc, 2 hybrid */
  } active_vlas[32];
  size_t blk_lb_stack[32];
  size_t num_vlas = 0;
  struct {
    int depth;
    int is_switch;
  } ctrl_stack[32];
  size_t num_ctrl = 0;
  int pending_ctrl = -1;
  int pending_pd = 0;
  int cur_depth = 0;
  int blk_is_cond[32];
  int blk_is_agg[32];
  int blk_pp_stack[32];
  int just_returned = 0;
  int pp_save_d[16];
  int pp_d = 0;
  char fn_ret[128];
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  int eff_mode = 0;

  memset(blk_is_cond, 0, sizeof(blk_is_cond));
  memset(blk_is_agg, 0, sizeof(blk_is_agg));
  memset(blk_pp_stack, 0, sizeof(blk_pp_stack));
  fn_ret[0] = '\0';
  if (ctx->config) {
    if (ctx->config->vla_mode == CDD_VLA_MODE_HYBRID)
      eff_mode = 2;
    else if (ctx->config->vla_mode == CDD_VLA_MODE_MALLOC ||
             ctx->config->fallback_vla_to_malloc)
      eff_mode = 1;
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
        t->kind == CDD_TOKEN_PREPROC_IFNDEF) {
      pp_save_d[pp_d & 15] = cur_depth;
      pp_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_PREPROC_ELSE ||
        t->kind == CDD_TOKEN_PREPROC_ELIF) {
      if (pp_d > 0 && cur_depth > pp_save_d[(pp_d - 1) & 15])
        cur_depth = pp_save_d[(pp_d - 1) & 15];
      continue;
    }
    if (t->kind == CDD_TOKEN_PREPROC_ENDIF) {
      if (pp_d > 0)
        pp_d--;
      continue;
    }
    if (t->kind != CDD_TOKEN_RBRACE)
      just_returned = 0;

    if (pending_ctrl >= 0) {
      if (t->kind == CDD_TOKEN_LPAREN)
        pending_pd++;
      else if (t->kind == CDD_TOKEN_RPAREN && pending_pd > 0)
        pending_pd--;
      else if (pending_pd == 0 && t->kind == CDD_TOKEN_SEMICOLON)
        pending_ctrl = -1;
    }

    if (t->kind == CDD_TOKEN_LBRACE) {
      if (cur_depth == 0 && i >= 2 &&
          tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_RPAREN) {
        int pd = 0;
        size_t back = i;
        fn_ret[0] = '\0';
        while (back > 0) {
          back--;
          if (tree->base_tokens->tokens[back].kind == CDD_TOKEN_RPAREN)
            pd++;
          else if (tree->base_tokens->tokens[back].kind == CDD_TOKEN_LPAREN) {
            pd--;
            if (pd == 0) {
              if (back > 0 &&
                  tree->base_tokens->tokens[back - 1].kind ==
                      CDD_TOKEN_IDENTIFIER &&
                  tree->base_tokens->tokens[back - 1].length < 120) {
                char fn_nm[128];
                cdd_cst_symbol_t *fsym = NULL;
                memcpy(fn_nm, tree->base_tokens->tokens[back - 1].start,
                       tree->base_tokens->tokens[back - 1].length);
                fn_nm[tree->base_tokens->tokens[back - 1].length] = '\0';
                rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, fn_nm,
                                            CDD_CST_SYMBOL_FUNCTION, &fsym);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (fsym) {
                  CDD_SNPRINTF(fn_ret, sizeof(fn_ret), "%s", fsym->type_str);
                }
              }
              break;
            }
          }
        }
      }
      blk_is_cond[(size_t)cur_depth & 31U] =
          (cur_depth > 0 &&
           (tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_RPAREN ||
            tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_KEYWORD_ELSE))
              ? 1
              : 0;
      blk_is_agg[(size_t)cur_depth & 31U] =
          ((cur_depth > 0 && blk_is_agg[(size_t)(cur_depth - 1) & 31U]) ||
           (i > 0 && (tree->base_tokens->tokens[i - 1].kind ==
                          CDD_TOKEN_KEYWORD_STRUCT ||
                      (tree->base_tokens->tokens[i - 1].length == 5 &&
                       memcmp(tree->base_tokens->tokens[i - 1].start, "union",
                              5) == 0))) ||
           (i >= 2 && (tree->base_tokens->tokens[i - 2].kind ==
                           CDD_TOKEN_KEYWORD_STRUCT ||
                       (tree->base_tokens->tokens[i - 2].length == 5 &&
                        memcmp(tree->base_tokens->tokens[i - 2].start, "union",
                               5) == 0))))
              ? 1
              : 0;
      blk_lb_stack[(size_t)cur_depth & 31U] = i;
      blk_pp_stack[(size_t)cur_depth & 31U] = pp_d;
      cur_depth++;
      if (pending_ctrl >= 0 && pending_pd == 0 && num_ctrl < 32) {
        ctrl_stack[num_ctrl].depth = cur_depth;
        ctrl_stack[num_ctrl].is_switch = pending_ctrl;
        num_ctrl++;
        pending_ctrl = -1;
      }
      continue;
    }

    if (t->kind == CDD_TOKEN_IDENTIFIER &&
        ((t->length == 3 && memcmp(t->start, "for", 3) == 0) ||
         (t->length == 5 && memcmp(t->start, "while", 5) == 0) ||
         (t->length == 2 && memcmp(t->start, "do", 2) == 0))) {
      pending_ctrl = 0;
      pending_pd = 0;
      continue;
    }
    if (t->kind == CDD_TOKEN_IDENTIFIER && t->length == 6 &&
        memcmp(t->start, "switch", 6) == 0) {
      pending_ctrl = 1;
      pending_pd = 0;
      continue;
    }

    /* Scoped `sizeof(vla)` or `sizeof vla` rewriting */
    if (num_vlas > 0 && t->kind == CDD_TOKEN_IDENTIFIER && t->length == 6 &&
        memcmp(t->start, "sizeof", 6) == 0 && i + 1 < tree->base_tokens->size) {
      size_t id_i = i + 1;
      size_t end_i = i + 1;
      if (tree->base_tokens->tokens[id_i].kind == CDD_TOKEN_LPAREN &&
          i + 3 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_RPAREN) {
        id_i = i + 2;
        end_i = i + 3;
      }
      if (tree->base_tokens->tokens[id_i].kind == CDD_TOKEN_IDENTIFIER) {
        cdd_token_t *vt = &tree->base_tokens->tokens[id_i];
        size_t vi;
        for (vi = num_vlas; vi-- > 0;) {
          if (strlen(active_vlas[vi].name) == vt->length &&
              memcmp(active_vlas[vi].name, vt->start, vt->length) == 0) {
            char sz_repl[384];
            CDD_SNPRINTF(sz_repl, sizeof(sz_repl),
                         "((%.255s) * sizeof(*%.95s))",
                         active_vlas[vi].elems_expr, active_vlas[vi].name);
            rc = c_low_replace_span(tree, i, end_i, sz_repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = end_i;
            break;
          }
        }
        continue;
      }
    }

    /* Flatten multi-dimensional VLA subscripts `vla[i0][i1]` -> `vla[...]` */
    if (num_vlas > 0 && t->kind == CDD_TOKEN_IDENTIFIER &&
        i + 4 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LBRACKET) {
      size_t vi;
      for (vi = num_vlas; vi-- > 0;) {
        if (active_vlas[vi].dims >= 2 &&
            strlen(active_vlas[vi].name) == t->length &&
            memcmp(active_vlas[vi].name, t->start, t->length) == 0) {
          size_t sk = i + 1;
          int d = 0;
          char flat_idx[384];
          size_t end_sub = i;
          flat_idx[0] = '\0';
          while (d < active_vlas[vi].dims && sk < tree->base_tokens->size &&
                 tree->base_tokens->tokens[sk].kind == CDD_TOKEN_LBRACKET) {
            size_t rbk = sk + 1;
            int bdk = 1;
            char idx_s[128];
            while (rbk < tree->base_tokens->size) {
              if (tree->base_tokens->tokens[rbk].kind == CDD_TOKEN_LBRACKET)
                bdk++;
              else if (tree->base_tokens->tokens[rbk].kind ==
                       CDD_TOKEN_RBRACKET) {
                bdk--;
                if (bdk == 0)
                  break;
              }
              rbk++;
            }
            rc = c_low_slice_text(tree->base_tokens->tokens, sk + 1, rbk, idx_s,
                                  sizeof(idx_s));
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (d == 0) {
              CDD_SNPRINTF(flat_idx, sizeof(flat_idx), "(%.127s)", idx_s);
            } else {
              char prev_idx[384];
              memcpy(prev_idx, flat_idx, sizeof(flat_idx));
              CDD_SNPRINTF(flat_idx, sizeof(flat_idx),
                           "((%.180s) * (%.95s) + (%.80s))", prev_idx,
                           active_vlas[vi].dim_exprs[d & 3], idx_s);
            }
            end_sub = rbk;
            sk = rbk + 1;
            d++;
          }
          if (d == active_vlas[vi].dims) {
            char sub_repl[512];
            CDD_SNPRINTF(sub_repl, sizeof(sub_repl), "%.95s[%.383s]",
                         active_vlas[vi].name, flat_idx);
            rc = c_low_replace_span(tree, i, end_sub, sub_repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = end_sub;
          }
          break;
        }
      }
    }

    /* Unwind heap/hybrid VLAs at `}` scope exit */
    if (t->kind == CDD_TOKEN_RBRACE) {
      char free_buf[1024];
      size_t fpos = 0;
      free_buf[0] = '\0';
      while (num_ctrl > 0 && ctrl_stack[num_ctrl - 1].depth == cur_depth)
        num_ctrl--;
      while (num_vlas > 0 && active_vlas[num_vlas - 1].depth == cur_depth) {
        num_vlas--;
        if (active_vlas[num_vlas].mode == 1) {
          fpos +=
              (size_t)CDD_SNPRINTF(free_buf + fpos, sizeof(free_buf) - fpos,
                                   "free(%s); ", active_vlas[num_vlas].name);
        } else if (active_vlas[num_vlas].mode == 2) {
          fpos += (size_t)CDD_SNPRINTF(free_buf + fpos, sizeof(free_buf) - fpos,
                                       "if (__cdd_vla_hp_%s) free(%s); ",
                                       active_vlas[num_vlas].name,
                                       active_vlas[num_vlas].name);
        }
      }
      if (!just_returned && fpos > 0) {
        rc = c_low_prepend_tok(tree, t, free_buf);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (cur_depth > 0) {
        cur_depth--;
        if (blk_is_cond[(size_t)cur_depth & 31U])
          just_returned = 0;
      }
      continue;
    }

    /* Unwind heap/hybrid VLAs on `return` */
    if (t->kind == CDD_TOKEN_KEYWORD_RETURN && num_vlas > 0) {
      char free_buf[1024];
      size_t fpos = 0;
      size_t vi;
      free_buf[0] = '\0';
      for (vi = num_vlas; vi-- > 0;) {
        if (active_vlas[vi].mode == 1) {
          fpos += (size_t)CDD_SNPRINTF(free_buf + fpos, sizeof(free_buf) - fpos,
                                       "free(%s); ", active_vlas[vi].name);
        } else if (active_vlas[vi].mode == 2) {
          fpos +=
              (size_t)CDD_SNPRINTF(free_buf + fpos, sizeof(free_buf) - fpos,
                                   "if (__cdd_vla_hp_%s) free(%s); ",
                                   active_vlas[vi].name, active_vlas[vi].name);
        }
      }
      if (fpos > 0) {
        size_t k = i + 1;
        while (k < tree->base_tokens->size &&
               tree->base_tokens->tokens[k].kind != CDD_TOKEN_SEMICOLON)
          k++;
        if (k < tree->base_tokens->size) {
          int is_void_r = (k == i + 1 || strcmp(fn_ret, "void") == 0);
          if (is_void_r) {
            char rb[1152];
            CDD_SNPRINTF(rb, sizeof(rb), "{ %sreturn", free_buf);
            rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_prepend_tok(tree, t, rb);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_append_tok(tree, &tree->base_tokens->tokens[k], " }");
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            char rb[256];
            char sb[1152];
            const char *rt = fn_ret[0] != '\0' ? fn_ret : "int";
            CDD_SNPRINTF(rb, sizeof(rb), "{ %s __cdd_vret = (", rt);
            CDD_SNPRINTF(sb, sizeof(sb), "); %sreturn __cdd_vret; }", free_buf);
            rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_prepend_tok(tree, t, rb);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, &tree->base_tokens->tokens[k],
                                         CDD_TOKEN_SEMICOLON, "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_append_tok(tree, &tree->base_tokens->tokens[k], sb);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          just_returned = 1;
          i = k;
          continue;
        }
      }
    }

    /* Unwind heap/hybrid VLAs on `break` / `continue` across loop/switch */
    if (t->kind == CDD_TOKEN_IDENTIFIER &&
        ((t->length == 5 && memcmp(t->start, "break", 5) == 0) ||
         (t->length == 8 && memcmp(t->start, "continue", 8) == 0)) &&
        num_vlas > 0 && num_ctrl > 0 && i + 1 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_SEMICOLON) {
      int is_cont = (t->length == 8);
      int target_d = 0;
      size_t ci;
      for (ci = num_ctrl; ci-- > 0;) {
        if (!is_cont || !ctrl_stack[ci].is_switch) {
          target_d = ctrl_stack[ci].depth;
          break;
        }
      }
      if (target_d > 0) {
        char free_buf[1024];
        size_t fpos = 0;
        size_t vi;
        free_buf[0] = '\0';
        for (vi = num_vlas; vi-- > 0;) {
          if (active_vlas[vi].depth < target_d)
            break;
          if (active_vlas[vi].mode == 1) {
            fpos +=
                (size_t)CDD_SNPRINTF(free_buf + fpos, sizeof(free_buf) - fpos,
                                     "free(%s); ", active_vlas[vi].name);
          } else if (active_vlas[vi].mode == 2) {
            fpos += (size_t)CDD_SNPRINTF(
                free_buf + fpos, sizeof(free_buf) - fpos,
                "if (__cdd_vla_hp_%s) free(%s); ", active_vlas[vi].name,
                active_vlas[vi].name);
          }
        }
        if (fpos > 0) {
          char cb[1152];
          CDD_SNPRINTF(cb, sizeof(cb), "{ %s%s; }", free_buf,
                       is_cont ? "continue" : "break");
          rc = c_low_replace_span(tree, i, i + 1, cb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i++;
          continue;
        }
      }
    }

    /* Local VLA declaration: `<Type> <ident>[<dim0>][<dim1>]...;` */
    if (cur_depth > 0 && !blk_is_agg[(size_t)(cur_depth - 1) & 31U] &&
        t->kind == CDD_TOKEN_LBRACKET && i >= 2) {
      int prev_is_id = 0;
      rc = c_low_is_ident_tok(&tree->base_tokens->tokens[i - 1], &prev_is_id);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (prev_is_id) {
        /* Verify `<ident>` is preceded by a type specifier (declaration, not
           array subscript `arr[idx];`!) */
        cdd_token_t *id_tok = &tree->base_tokens->tokens[i - 1];
        cdd_token_t *prev_spec = &tree->base_tokens->tokens[i - 2];
        int is_decl_ctx = 0;
        if (prev_spec->kind == CDD_TOKEN_KEYWORD_INT ||
            prev_spec->kind == CDD_TOKEN_STAR ||
            prev_spec->kind == CDD_TOKEN_IDENTIFIER) {
          if (!(prev_spec->length == 6 &&
                memcmp(prev_spec->start, "sizeof", 6) == 0)) {
            /* Scan back to statement start (`;`, `{`, `}`) to verify no `=`,
               `(`, `static`, `extern`, or `typedef` before `id_tok` */
            size_t ds = i - 1;
            is_decl_ctx = 1;
            for (;; ds--) {
              const cdd_token_t *dtk = &tree->base_tokens->tokens[ds - 1];
              enum cdd_token_kind_t dk = dtk->kind;
              int is_st_or_td = 0;
              int is_dtk_pp = 0;
              int is_dtk_td = 0;
              if (dk == CDD_TOKEN_SEMICOLON || dk == CDD_TOKEN_LBRACE ||
                  dk == CDD_TOKEN_RBRACE)
                break;
              rc = c_low_is_pp_tok(dtk, &is_dtk_pp);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (is_dtk_pp)
                break;
              rc = c_low_is_storage_spec_tok(ctx, dtk, &is_st_or_td);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (!is_st_or_td && dk != CDD_TOKEN_ASSIGN &&
                  dk != CDD_TOKEN_LPAREN && dk != CDD_TOKEN_PLUS &&
                  dk != CDD_TOKEN_MINUS) {
                rc = c_low_tok_eq(dtk, "typedef", &is_dtk_td);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              if (is_st_or_td || dk == CDD_TOKEN_ASSIGN ||
                  dk == CDD_TOKEN_LPAREN || dk == CDD_TOKEN_PLUS ||
                  dk == CDD_TOKEN_MINUS || is_dtk_td) {
                is_decl_ctx = 0;
                break;
              }
            }
            if (is_decl_ctx) {
              size_t k = i;
              int any_vla_dim = 0;
              int dims = 0;
              int dim_vla_flags[4];
              char cur_dims[4][128];
              char total_expr[256];
              size_t tpos = 0;
              memset(dim_vla_flags, 0, sizeof(dim_vla_flags));
              memset(cur_dims, 0, sizeof(cur_dims));
              total_expr[0] = '\0';

              while (k < tree->base_tokens->size &&
                     tree->base_tokens->tokens[k].kind == CDD_TOKEN_LBRACKET) {
                size_t rb = k + 1;
                int bd = 1;
                int dim_vla = 0;
                char dim_s[128];
                while (rb < tree->base_tokens->size) {
                  if (tree->base_tokens->tokens[rb].kind == CDD_TOKEN_LBRACKET)
                    bd++;
                  else if (tree->base_tokens->tokens[rb].kind ==
                           CDD_TOKEN_RBRACKET) {
                    bd--;
                    if (bd == 0)
                      break;
                  }
                  rb++;
                }
                if (rb >= tree->base_tokens->size || rb == k + 1) {
                  dims = 0;
                  break;
                }
                rc = c_low_is_vla_bound(ctx, tree->base_tokens->tokens, k + 1,
                                        rb, &dim_vla);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (dim_vla)
                  any_vla_dim = 1;
                if (dims < 4)
                  dim_vla_flags[dims] = dim_vla;
                rc = c_low_slice_text(tree->base_tokens->tokens, k + 1, rb,
                                      dim_s, sizeof(dim_s));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                memcpy(cur_dims[dims & 3], dim_s, sizeof(dim_s));
                tpos += (size_t)CDD_SNPRINTF(
                    total_expr + tpos, sizeof(total_expr) - tpos,
                    dims > 0 ? " * (%.127s)" : "(%.127s)", dim_s);
                dims++;
                k = rb + 1;
              }

              if (dims > 0 && any_vla_dim && k < tree->base_tokens->size &&
                  tree->base_tokens->tokens[k].kind == CDD_TOKEN_SEMICOLON &&
                  id_tok->length < 95) {
                char vname[96];
                char ty_s[128];
                char repl[2048];
                int is_ptr_to_const_row =
                    (ctx->config &&
                     (ctx->config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) !=
                         0 &&
                     dims == 2 && dim_vla_flags[0] && !dim_vla_flags[1]);
                const char *alloca_fn = ctx->is_msvc ? "_alloca" : "alloca";
                int hoist_vla =
                    (ctx->is_legacy_c89 &&
                     pp_d <= blk_pp_stack[(size_t)(cur_depth - 1) & 31U]);
                if (eff_mode != 1 && !ctx->is_msvc &&
                    (!ctx->config || ctx->config->target_profile !=
                                         CDD_TARGET_PROFILE_WATCOM)) {
                  ctx->used_alloca_shim = 1;
                }
                memcpy(vname, id_tok->start, id_tok->length);
                vname[id_tok->length] = '\0';
                rc = c_low_slice_text(tree->base_tokens->tokens, ds, i - 1,
                                      ty_s, sizeof(ty_s));
                if (rc != CDD_C_SUCCESS)
                  return rc;

                if (num_vlas < 32) {
                  CDD_SNPRINTF(active_vlas[num_vlas].name,
                               sizeof(active_vlas[0].name), "%s", vname);
                  if (is_ptr_to_const_row) {
                    CDD_SNPRINTF(active_vlas[num_vlas].elems_expr,
                                 sizeof(active_vlas[0].elems_expr), "(%s)",
                                 cur_dims[0]);
                    active_vlas[num_vlas].dims = 1;
                  } else {
                    CDD_SNPRINTF(active_vlas[num_vlas].elems_expr,
                                 sizeof(active_vlas[0].elems_expr), "%s",
                                 total_expr);
                    active_vlas[num_vlas].dims = dims;
                  }
                  memcpy(active_vlas[num_vlas].dim_exprs, cur_dims,
                         sizeof(cur_dims));
                  active_vlas[num_vlas].depth = cur_depth;
                  active_vlas[num_vlas].mode = eff_mode;
                  num_vlas++;
                }

                if (is_ptr_to_const_row) {
                  if (hoist_vla) {
                    char top_v[768];
                    size_t lb_idx = blk_lb_stack[(size_t)(cur_depth - 1) & 31U];
                    if (eff_mode == 2) {
                      CDD_SNPRINTF(top_v, sizeof(top_v),
                                   " size_t __cdd_vla_sz_%s; int "
                                   "__cdd_vla_hp_%s; %s (*%s)[%s];",
                                   vname, vname, ty_s, vname, cur_dims[1]);
                      CDD_SNPRINTF(
                          repl, sizeof(repl),
                          "__cdd_vla_sz_%s = ((%s)) * sizeof(*%s); "
                          "__cdd_vla_hp_%s = (__cdd_vla_sz_%s > 4096); %s = "
                          "(%s (*)[%s])(__cdd_vla_hp_%s ? "
                          "malloc(__cdd_vla_sz_%s) : %s(__cdd_vla_sz_%s))",
                          vname, cur_dims[0], vname, vname, vname, vname, ty_s,
                          cur_dims[1], vname, vname, alloca_fn, vname);
                    } else {
                      CDD_SNPRINTF(top_v, sizeof(top_v), " %s (*%s)[%s];", ty_s,
                                   vname, cur_dims[1]);
                      CDD_SNPRINTF(repl, sizeof(repl),
                                   "%s = (%s (*)[%s])%s(((%s)) * sizeof(*%s))",
                                   vname, ty_s, cur_dims[1],
                                   eff_mode == 1 ? "malloc" : alloca_fn,
                                   cur_dims[0], vname);
                    }
                    rc = c_low_insert_after_lbrace(
                        tree, &tree->base_tokens->tokens[lb_idx], top_v);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    rc = c_low_replace_span(tree, ds, k - 1, repl);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  } else if (eff_mode == 2) {
                    CDD_SNPRINTF(
                        repl, sizeof(repl),
                        "size_t __cdd_vla_sz_%s = ((%s)) * sizeof(%s[%s]); int "
                        "__cdd_vla_hp_%s = (__cdd_vla_sz_%s > 4096); %s "
                        "(*%s)[%s] = (%s (*)[%s])(__cdd_vla_hp_%s ? "
                        "malloc(__cdd_vla_sz_%s) : %s(__cdd_vla_sz_%s))",
                        vname, cur_dims[0], ty_s, cur_dims[1], vname, vname,
                        ty_s, vname, cur_dims[1], ty_s, cur_dims[1], vname,
                        vname, alloca_fn, vname);
                    rc = c_low_replace_span(tree, ds, k - 1, repl);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  } else {
                    CDD_SNPRINTF(
                        repl, sizeof(repl),
                        "%s (*%s)[%s] = (%s (*)[%s])%s(((%s)) * sizeof(*%s))",
                        ty_s, vname, cur_dims[1], ty_s, cur_dims[1],
                        eff_mode == 1 ? "malloc" : alloca_fn, cur_dims[0],
                        vname);
                    rc = c_low_replace_span(tree, ds, k - 1, repl);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                  i = k;
                  continue;
                }

                if (hoist_vla) {
                  char top_v[768];
                  size_t lb_idx = blk_lb_stack[(size_t)(cur_depth - 1) & 31U];
                  if (eff_mode == 2) {
                    CDD_SNPRINTF(
                        top_v, sizeof(top_v),
                        " size_t __cdd_vla_sz_%s; int __cdd_vla_hp_%s; "
                        "%s *%s;",
                        vname, vname, ty_s, vname);
                    CDD_SNPRINTF(
                        repl, sizeof(repl),
                        "__cdd_vla_sz_%s = (%s) * sizeof(%s); __cdd_vla_hp_%s "
                        "= "
                        "(__cdd_vla_sz_%s > 4096); %s = (%s *)(__cdd_vla_hp_%s "
                        "? "
                        "malloc(__cdd_vla_sz_%s) : %s(__cdd_vla_sz_%s))",
                        vname, total_expr, ty_s, vname, vname, vname, ty_s,
                        vname, vname, alloca_fn, vname);
                  } else {
                    CDD_SNPRINTF(top_v, sizeof(top_v), " %s *%s;", ty_s, vname);
                    CDD_SNPRINTF(repl, sizeof(repl),
                                 "%s = (%s *)%s((%s) * sizeof(*%s))", vname,
                                 ty_s, eff_mode == 1 ? "malloc" : alloca_fn,
                                 total_expr, vname);
                  }
                  rc = c_low_insert_after_lbrace(
                      tree, &tree->base_tokens->tokens[lb_idx], top_v);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = c_low_replace_span(tree, ds, k - 1, repl);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                } else if (eff_mode == 2) {
                  CDD_SNPRINTF(
                      repl, sizeof(repl),
                      "size_t __cdd_vla_sz_%s = (%s) * sizeof(%s); int "
                      "__cdd_vla_hp_%s = (__cdd_vla_sz_%s > 4096); %s *%s = "
                      "(%s *)(__cdd_vla_hp_%s ? malloc(__cdd_vla_sz_%s) : "
                      "%s(__cdd_vla_sz_%s))",
                      vname, total_expr, ty_s, vname, vname, ty_s, vname, ty_s,
                      vname, vname, alloca_fn, vname);
                  rc = c_low_replace_span(tree, ds, k - 1, repl);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                } else if (eff_mode == 1) {
                  CDD_SNPRINTF(repl, sizeof(repl),
                               "%s *%s = (%s *)malloc((%s) * sizeof(*%s))",
                               ty_s, vname, ty_s, total_expr, vname);
                  rc = c_low_replace_span(tree, ds, k - 1, repl);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                } else {
                  CDD_SNPRINTF(repl, sizeof(repl),
                               "%s *%s = (%s *)%s((%s) * sizeof(*%s))", ty_s,
                               vname, ty_s, alloca_fn, total_expr, vname);
                  rc = c_low_replace_span(tree, ds, k - 1, repl);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
                i = k;
                continue;
              }
            }
          }
        }
      }
    }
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
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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
 * @brief Scoped lowered `_Atomic` variable or shadowing non-atomic symbol.
 */
struct c_low_scoped_var_t {
  char name[96];     /**< Variable or enum constant identifier */
  char val_type[96]; /**< Unqualified value type for temporary hoisting */
  size_t scope_s;    /**< Inclusive start token index of lexical scope */
  size_t scope_e;    /**< Inclusive end token index of lexical scope */
};

/**
 * @brief Appends a scoped variable entry to a dynamically grown array.
 *
 * @param[in,out] arr Pointer to heap array pointer.
 * @param[in,out] cnt Current element count.
 * @param[in,out] cap Current allocated element capacity.
 * @param[in] name Identifier slice bytes.
 * @param[in] nlen Identifier byte length.
 * @param[in] vtype Null-terminated value type string (may be empty).
 * @param[in] sc_s Scope start token index.
 * @param[in] sc_e Scope end token index.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t c_low_push_scoped_var(struct c_low_scoped_var_t **arr,
                                           size_t *cnt, size_t *cap,
                                           const uint8_t *name, size_t nlen,
                                           const char *vtype, size_t sc_s,
                                           size_t sc_e) {
  if (nlen >= 95)
    return CDD_C_SUCCESS;
  if (*cnt >= *cap) {
    size_t ncap = (*cap == 0) ? 16 : (*cap * 2);
    struct c_low_scoped_var_t *narr = NULL;
    cdd_c_error_t rc =
        gnu_malloc(ncap * sizeof(struct c_low_scoped_var_t), (void **)&narr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*cnt > 0) {
      memcpy(narr, *arr, *cnt * sizeof(struct c_low_scoped_var_t));
    }
    C_CDD_FREE(*arr);
    *arr = narr;
    *cap = ncap;
  }
  memcpy((*arr)[*cnt].name, name, nlen);
  (*arr)[*cnt].name[nlen] = '\0';
  CDD_SNPRINTF((*arr)[*cnt].val_type, sizeof((*arr)[0].val_type), "%s",
               vtype[0] != '\0' ? vtype : "long");
  (*arr)[*cnt].scope_s = sc_s;
  (*arr)[*cnt].scope_e = sc_e;
  (*cnt)++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends an `_Atomic` variable name to `ctx->atomic_vars` with dynamic
 * geometric growth.
 *
 * @param[in,out] ctx Lowering context owning `atomic_vars`.
 * @param[in] name Identifier slice bytes.
 * @param[in] nlen Identifier byte length.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t c_low_record_atomic_var(
    struct c_lowering_ctx_t *ctx, const uint8_t *name, size_t nlen) {
  if (nlen >= 95)
    return CDD_C_SUCCESS;
  if (ctx->num_atomic_vars >= ctx->cap_atomic_vars) {
    size_t ncap = (ctx->cap_atomic_vars == 0) ? 8 : (ctx->cap_atomic_vars * 2);
    char(*narr)[96] = NULL;
    cdd_c_error_t rc = gnu_malloc(ncap * sizeof(*narr), (void **)&narr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ctx->num_atomic_vars > 0) {
      memcpy(narr, ctx->atomic_vars, ctx->num_atomic_vars * sizeof(*narr));
    }
    C_CDD_FREE(ctx->atomic_vars);
    ctx->atomic_vars = narr;
    ctx->cap_atomic_vars = ncap;
  }
  memcpy(ctx->atomic_vars[ctx->num_atomic_vars], name, nlen);
  ctx->atomic_vars[ctx->num_atomic_vars][nlen] = '\0';
  ctx->num_atomic_vars++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `s[0..len)` at `tok_idx` resolves to an active lowered
 * `_Atomic` variable (and is not shadowed by an inner non-atomic declaration).
 *
 * @param[in] at_vars Lowered atomic variable table.
 * @param[in] num_at Number of entries in `at_vars`.
 * @param[in] sh_vars Inner non-atomic shadow table.
 * @param[in] num_sh Number of entries in `sh_vars`.
 * @param[in] s Identifier bytes.
 * @param[in] len Byte length.
 * @param[in] tok_idx Token index of the identifier occurrence.
 * @param[out] out_is_atomic Set to 1 if active atomic variable.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_lookup_scoped_atomic(
    const struct c_low_scoped_var_t *at_vars, size_t num_at,
    const struct c_low_scoped_var_t *sh_vars, size_t num_sh, const uint8_t *s,
    size_t len, size_t tok_idx, int *out_is_atomic) {
  size_t k;
  int found = 0;
  size_t best_s = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_atomic = 0;
  for (k = 0; k < num_at; k++) {
    if (tok_idx >= at_vars[k].scope_s && tok_idx <= at_vars[k].scope_e &&
        strlen(at_vars[k].name) == len &&
        memcmp(at_vars[k].name, s, len) == 0) {
      found = 1;
      best_s = at_vars[k].scope_s;
    }
  }
  if (!found)
    return CDD_C_SUCCESS;
  for (k = 0; k < num_sh; k++) {
    if (tok_idx >= sh_vars[k].scope_s && tok_idx <= sh_vars[k].scope_e &&
        sh_vars[k].scope_s > best_s && strlen(sh_vars[k].name) == len &&
        memcmp(sh_vars[k].name, s, len) == 0) {
      return CDD_C_SUCCESS;
    }
  }
  *out_is_atomic = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves the unqualified pointee value type for an atomic pointer
 * argument `toks[arg_s..arg_e)`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] at_vars Scoped atomic variable table.
 * @param[in] num_at Number of entries in `at_vars`.
 * @param[in] arg_s Start token index of pointer argument.
 * @param[in] arg_e Exclusive end token index of pointer argument.
 * @param[out] out_ty Destination buffer for resolved value type.
 * @param[in] cap Capacity of `out_ty`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_infer_atomic_pointee(
    struct c_lowering_ctx_t *ctx, const struct c_low_scoped_var_t *at_vars,
    size_t num_at, size_t arg_s, size_t arg_e, char *out_ty, size_t cap) {
  const cdd_token_t *toks = ctx->tree->base_tokens->tokens;
  size_t p = arg_s;
  char ev[128];
  int is_tn = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  CDD_SNPRINTF(out_ty, cap, "size_t");
  rc = c_low_next_nz(toks, arg_s, arg_e, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (p < arg_e && toks[p].length == 1 && toks[p].start[0] == '&') {
    size_t q = 0;
    int q_is_id = 0;
    rc = c_low_next_nz(toks, p + 1, arg_e, &q);
    if (rc != CDD_C_SUCCESS)
      return rc;
    while (q < arg_e && toks[q].kind == CDD_TOKEN_LPAREN) {
      rc = c_low_next_nz(toks, q + 1, arg_e, &q);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (q < arg_e) {
      rc = c_low_is_ident_tok(&toks[q], &q_is_id);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (q_is_id) {
      size_t k;
      for (k = num_at; k-- > 0;) {
        if (q >= at_vars[k].scope_s && q <= at_vars[k].scope_e) {
          int eq_nm = 0;
          rc = c_low_tok_eq(&toks[q], at_vars[k].name, &eq_nm);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (eq_nm) {
            CDD_SNPRINTF(out_ty, cap, "%s", at_vars[k].val_type);
            return CDD_C_SUCCESS;
          }
        }
      }
    }
  }
  ev[0] = '\0';
  if (arg_e > arg_s) {
    const cdd_cst_scope_t *cur_sc = ctx->sem_env->global_scope;
    char *st;
    const char *s;
    rc = c_low_scope_at_tok(ctx, cur_sc, arg_s, &cur_sc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_cst_eval_tokens_type(ctx->sem_env, cur_sc, &toks[arg_s],
                                  arg_e - arg_s, CDD_CST_TYPE_MODE_RVALUE, ev,
                                  sizeof(ev), &is_tn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    st = strrchr(ev, '*');
    s = ev;
    if (st != NULL) {
      *st = '\0';
      if (st[-1] == ' ')
        st[-1] = '\0';
      while (strncmp(s, "volatile ", 9) == 0 ||
             strncmp(s, "_Atomic ", 8) == 0) {
        s += (s[0] == 'v') ? 9 : 8;
      }
      CDD_SNPRINTF(out_ty, cap, "%s", s);
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` terminates a preceding statement/label so a following
 * `atomic_fetch_*` call returning unused value sits at statement start.
 *
 * @param[in] tok Preceding non-empty token.
 * @param[out] out_is_prev Receives 1 if statement boundary token, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_is_stmt_prev_tok(const cdd_token_t *tok,
                                            int *out_is_prev) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (tok->kind == CDD_TOKEN_SEMICOLON || tok->kind == CDD_TOKEN_LBRACE ||
      tok->kind == CDD_TOKEN_RBRACE || tok->kind == CDD_TOKEN_COLON) {
    *out_is_prev = 1;
    return CDD_C_SUCCESS;
  }
  return c_low_is_pp_tok(tok, out_is_prev);
}

/**
 * @brief Rewrites a single `<stdatomic.h>` call site `toks[call_i..rp]` when
 * sufficient arguments were parsed.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] at_vars Scoped atomic variable table.
 * @param[in] num_at Number of entries in `at_vars`.
 * @param[in] op_kind Classified intrinsic kind (1..5).
 * @param[in] op_sym Compound assignment operator for `op_kind == 4`.
 * @param[in] call_i Index of intrinsic identifier token.
 * @param[in] rp Index of closing `)` token.
 * @param[in] blk_lb_i Index of enclosing block `{` token.
 * @param[in] nargs Number of parsed arguments (1..3).
 * @param[in] arg_s Argument start token indices.
 * @param[in] arg_e Argument exclusive end token indices.
 * @param[out] out_replaced Set to 1 if `toks[call_i..rp]` was replaced.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_emit_atomic_call_repl(
    struct c_lowering_ctx_t *ctx, const struct c_low_scoped_var_t *at_vars,
    size_t num_at, int op_kind, const char *op_sym, size_t call_i, size_t rp,
    size_t blk_lb_i, size_t nargs, const size_t *arg_s, const size_t *arg_e,
    int *out_replaced) {
  cdd_cst_tree_t *tree = ctx->tree;
  char *a0 = NULL;
  char *a1 = NULL;
  char *a2 = NULL;
  struct c_low_strbuf_t rsb;
  cdd_c_error_t rc;

  *out_replaced = 0;
  memset(&rsb, 0, sizeof(rsb));

  rc = c_low_slice_text_dup(tree->base_tokens->tokens, arg_s[0], arg_e[0], &a0);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (nargs >= 2) {
    rc = c_low_slice_text_dup(tree->base_tokens->tokens, arg_s[1], arg_e[1],
                              &a1);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }
  if (nargs >= 3) {
    rc = c_low_slice_text_dup(tree->base_tokens->tokens, arg_s[2], arg_e[2],
                              &a2);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (op_kind == 1) {
    rc = c_low_sb_append_n(&rsb, 3, "(*(", a0, "))");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  } else if (op_kind == 2 && a1 != NULL) {
    rc = c_low_sb_append_n(&rsb, 5, "(*(", a0, ") = (", a1, "))");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  } else if ((op_kind == 3 || op_kind == 4) && a1 != NULL) {
    size_t pk = 0;
    size_t nk = 0;
    int is_stmt = 0;
    rc = c_low_prev_nz(tree->base_tokens->tokens, call_i, &pk);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_next_nz(tree->base_tokens->tokens, rp + 1,
                       tree->base_tokens->size, &nk);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (tree->base_tokens->tokens[nk].kind == CDD_TOKEN_SEMICOLON) {
      rc = c_low_is_stmt_prev_tok(&tree->base_tokens->tokens[pk - 1], &is_stmt);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (is_stmt) {
      rc = c_low_sb_append_n(&rsb, 7, "(*(", a0, ") ",
                             op_kind == 3 ? "=" : op_sym, " (", a1, "))");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else {
      char vty[128];
      char hdecl[200];
      char tnm[48];
      int tid = ++ctx->at_tmp_idx;
      rc = c_low_infer_atomic_pointee(ctx, at_vars, num_at, arg_s[0], arg_e[0],
                                      vty, sizeof(vty));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      CDD_SNPRINTF(tnm, sizeof(tnm), "__cdd_at_%d", tid);
      CDD_SNPRINTF(hdecl, sizeof(hdecl), " %s %s;", vty, tnm);
      rc = c_low_insert_after_lbrace(tree, &tree->base_tokens->tokens[blk_lb_i],
                                     hdecl);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = c_low_sb_append_n(&rsb, 13, "(", tnm, " = *(", a0, "), *(", a0, ") ",
                             op_kind == 3 ? "=" : op_sym, " (", a1, "), ", tnm,
                             ")");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  } else if (op_kind == 5 && a1 != NULL && a2 != NULL) {
    ctx->used_atomic = 1;
    ctx->used_atomic_cas = 1;
    rc = c_low_sb_append_n(&rsb, 13, "__awm_atom_cas_ret(((*(", a0, ") == *(",
                           a1, ")) ? (*(", a0, ") = (", a2, "), 1) : (*(", a1,
                           ") = *(", a0, "), 0)))");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (rsb.len > 0) {
    rc = c_low_replace_span(tree, call_i, rp, rsb.data);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    *out_replaced = 1;
  }

cleanup:
  C_CDD_FREE(a0);
  C_CDD_FREE(a1);
  C_CDD_FREE(a2);
  return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
}

/**
 * @brief Checks whether call argument `toks[as..ae)` evaluates to an
 * `_Atomic`-qualified pointer (`_Atomic(T) *`, `_Atomic T *`, `atomic_* *`)
 * that is not already explicitly cast to `(void *)` or `(const void *)`.
 *
 * @param[in] ctx Lowering context with `sem_env`.
 * @param[in] as Inclusive start token index of argument.
 * @param[in] ae Exclusive end token index of argument.
 * @param[out] out_is_at_ptr Set to 1 if argument needs `(void *)` / `(const
 * void *)` cast.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_is_atomic_ptr_arg(
    struct c_lowering_ctx_t *ctx, size_t as, size_t ae, int *out_is_at_ptr) {
  const cdd_token_t *toks = ctx->tree->base_tokens->tokens;
  char ety[160];
  int is_tn = 0;
  const char *last_star;
  const char *at_pos;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_at_ptr = 0;

  {
    const cdd_cst_scope_t *cur_sc = ctx->sem_env->global_scope;
    ety[0] = '\0';
    rc = c_low_scope_at_tok(ctx, cur_sc, as, &cur_sc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_cst_eval_tokens_type(ctx->sem_env, cur_sc, &toks[as], ae - as,
                                  CDD_CST_TYPE_MODE_RVALUE, ety, sizeof(ety),
                                  &is_tn);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  last_star = strrchr(ety, '*');
  if (last_star != NULL) {
    at_pos = strstr(ety, "_Atomic");
    if (at_pos == NULL)
      at_pos = strstr(ety, "atomic_");
    if (at_pos != NULL) {
      *out_is_at_ptr = 1;
      return CDD_C_SUCCESS;
    }
  }

  /* Fallback TU token scan for `<obj>-><fld>` / `<obj>.<fld>` or `<var>` when
     outer struct tag came from an unexpanded header */
  if (toks[as].kind != CDD_TOKEN_LPAREN) {
    const cdd_token_t *id_t = NULL;
    int is_member = 0;
    size_t k;
    if (ae == as + 1 && toks[as].kind == CDD_TOKEN_IDENTIFIER) {
      id_t = &toks[as];
    } else if (ae == as + 2 && toks[as].length == 1 &&
               toks[as].start[0] == '&') {
      id_t = &toks[as + 1];
    } else if (ae >= as + 3 && (toks[ae - 2].kind == CDD_TOKEN_ARROW ||
                                toks[ae - 2].kind == CDD_TOKEN_DOT)) {
      id_t = &toks[ae - 1];
      is_member = 1;
    }
    if (id_t != NULL) {
      for (k = 1; k < as; k++) {
        if (toks[k].kind == CDD_TOKEN_IDENTIFIER &&
            toks[k].length == id_t->length &&
            memcmp(toks[k].start, id_t->start, id_t->length) == 0 &&
            !(toks[k - 1].kind == CDD_TOKEN_DOT ||
              toks[k - 1].kind == CDD_TOKEN_ARROW)) {
          size_t b = k;
          int saw_at = 0;
          int saw_star = (as + 2 == ae);
          while (b > 0) {
            const cdd_token_t *bt = &toks[b - 1];
            if (bt->kind == CDD_TOKEN_SEMICOLON ||
                bt->kind == CDD_TOKEN_LBRACE || bt->kind == CDD_TOKEN_RBRACE ||
                (!is_member && bt->kind == CDD_TOKEN_COMMA)) {
              break;
            }
            if (bt->kind == CDD_TOKEN_STAR)
              saw_star = 1;
            if ((bt->length == 7 && memcmp(bt->start, "_Atomic", 7) == 0) ||
                (bt->length > 7 && memcmp(bt->start, "atomic_", 7) == 0)) {
              saw_at = 1;
            }
            b--;
          }
          if (saw_at && (saw_star || toks[k + 1].kind == CDD_TOKEN_LBRACKET)) {
            *out_is_at_ptr = 1;
            return CDD_C_SUCCESS;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Wraps `_Atomic(T) *` / `_Atomic T *` arguments passed to untyped
 * memory APIs (`free`, `zfree`, `zfree_usable`, `realloc`, `zrealloc`,
 * `ztryrealloc`, `extend_to_usable`, `memcpy`, `memmove`, `memset`, `memcmp`)
 * in explicit `(void *)` / `(const void *)` casts prior to fallback `volatile`
 * lowering (`C4090` / `-Wdiscarded-qualifiers` hygiene).
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_wrap_atomic_mem_args(struct c_lowering_ctx_t *ctx) {
  static const struct {
    const char *name;
    int arg0_mode; /* 1 = (void *), 2 = (const void *) */
    int arg1_mode; /* 0 = none, 2 = (const void *) */
  } k_mem_apis[] = {{"free", 1, 0},
                    {"zfree", 1, 0},
                    {"zfree_usable", 1, 0},
                    {"realloc", 1, 0},
                    {"zrealloc", 1, 0},
                    {"zrealloc_usable", 1, 0},
                    {"ztryrealloc", 1, 0},
                    {"ztryrealloc_usable", 1, 0},
                    {"extend_to_usable", 1, 0},
                    {"memset", 1, 0},
                    {"memcpy", 1, 2},
                    {"memmove", 1, 2},
                    {"memcmp", 2, 2}};
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (i = 0; i + 3 < tree->base_tokens->size; i++) {
    const cdd_token_t *t = &tree->base_tokens->tokens[i];
    size_t api_idx = sizeof(k_mem_apis) / sizeof(k_mem_apis[0]);
    size_t mi;
    if (t->kind != CDD_TOKEN_IDENTIFIER ||
        tree->base_tokens->tokens[i + 1].kind != CDD_TOKEN_LPAREN ||
        (i > 0 && (tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_DOT ||
                   tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_ARROW))) {
      continue;
    }
    for (mi = 0; mi < sizeof(k_mem_apis) / sizeof(k_mem_apis[0]); mi++) {
      if (strlen(k_mem_apis[mi].name) == t->length &&
          memcmp(t->start, k_mem_apis[mi].name, t->length) == 0) {
        api_idx = mi;
        break;
      }
    }
    if (api_idx < sizeof(k_mem_apis) / sizeof(k_mem_apis[0])) {
      size_t rp = 0;
      rc = c_low_find_matching_delim(tree->base_tokens->tokens, i + 1,
                                     tree->base_tokens->size, &rp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rp < tree->base_tokens->size &&
          !(rp + 1 < tree->base_tokens->size &&
            tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_LBRACE)) {
        size_t arg_s[2];
        size_t arg_e[2];
        size_t nargs = 0;
        size_t cur_s = 0;
        size_t ai;
        rc = c_low_next_nz(tree->base_tokens->tokens, i + 2, rp, &cur_s);
        if (rc != CDD_C_SUCCESS)
          return rc;
        while (cur_s < rp && nargs < 2) {
          size_t ae = 0;
          rc = c_low_scan_init_item_end(tree->base_tokens->tokens, cur_s, rp, 0,
                                        &ae);
          if (rc != CDD_C_SUCCESS)
            return rc;
          arg_s[nargs] = cur_s;
          arg_e[nargs] = ae;
          nargs++;
          cur_s = (ae < rp) ? (ae + 1) : rp;
        }
        for (ai = 0; ai < nargs; ai++) {
          int mode = (ai == 0) ? k_mem_apis[api_idx].arg0_mode
                               : k_mem_apis[api_idx].arg1_mode;
          if (mode != 0) {
            int need_cast = 0;
            rc = c_low_is_atomic_ptr_arg(ctx, arg_s[ai], arg_e[ai], &need_cast);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (need_cast) {
              char *as_txt = NULL;
              struct c_low_strbuf_t csb;
              memset(&csb, 0, sizeof(csb));
              rc = c_low_slice_text_dup(tree->base_tokens->tokens, arg_s[ai],
                                        arg_e[ai], &as_txt);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = c_low_sb_append_n(
                  &csb, 3, (mode == 2) ? "(const void *)(" : "(void *)(",
                  as_txt, ")");
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(as_txt);
                return cdd_c_keep_err(rc, c_low_sb_free(&csb));
              }
              C_CDD_FREE(as_txt);
              rc = c_low_replace_span(tree, arg_s[ai], arg_e[ai] - 1, csb.data);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&csb));
              }
              rc = c_low_sb_free(&csb);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers `_Atomic(T)` and `_Atomic` inside `#define` directives when
 * fallback `_Atomic` lowering is active (including `#define valkey_atomic
 * _Atomic` and upstream `#define _Atomic(T) ...` shims in `server.h:827`),
 * preserving exact 1-byte `volatile uint8_t` storage inside packed structs.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] ptk Preprocessor `#define` token.
 * @param[out] out_used Set to 1 if `_Atomic` was lowered inside `ptk`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_rewrite_define_atomic(
    cdd_cst_tree_t *tree, cdd_token_t *ptk, int *out_used) {
  const char *s = (const char *)ptk->start;
  size_t len = ptk->length;
  size_t pos = 0;
  size_t mn_s;
  size_t mn_l;
  int found_sub = 0;
  size_t si;
  struct c_low_strbuf_t sb;
  cdd_c_error_t rc = CDD_C_SUCCESS;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_used = 0;
  for (si = 0; si + 7 <= len; si++) {
    if (memcmp(s + si, "_Atomic", 7) == 0) {
      found_sub = 1;
      break;
    }
  }
  if (!found_sub)
    return CDD_C_SUCCESS;

  memset(&sb, 0, sizeof(sb));
  while (isspace((unsigned char)s[pos]) || s[pos] == '#')
    pos++;
  pos += 6;
  while (isspace((unsigned char)s[pos]))
    pos++;
  mn_s = pos;
  while (pos < len && (isalnum((unsigned char)s[pos]) || s[pos] == '_'))
    pos++;
  mn_l = pos - mn_s;

  /* Upstream fallback `#define _Atomic(T) ...` or `#define _Atomic ...` */
  if (mn_l == 7 && memcmp(s + mn_s, "_Atomic", 7) == 0) {
    const char *pooled = NULL;
    if (pos < len && s[pos] == '(') {
      size_t ps = pos + 1;
      size_t pe;
      while (ps < len && isspace((unsigned char)s[ps]))
        ps++;
      pe = ps;
      while (pe < len && (isalnum((unsigned char)s[pe]) || s[pe] == '_'))
        pe++;
      if (pe > ps) {
        char pnm[64];
        size_t pl = (pe - ps < 63) ? (pe - ps) : 63;
        memcpy(pnm, s + ps, pl);
        pnm[pl] = '\0';
        rc = c_low_sb_append_n(&sb, 4, "#define _Atomic(", pnm, ") volatile ",
                               pnm);
        if (rc != CDD_C_SUCCESS)
          goto fail;
      }
    }
    if (sb.len == 0) {
      rc = c_low_sb_append(&sb, "#define _Atomic volatile");
      if (rc != CDD_C_SUCCESS)
        goto fail;
    }
    rc = cdd_pool_string_safe(tree, sb.data, &pooled);
    if (rc != CDD_C_SUCCESS)
      goto fail;
    rc = replace_token_with_text(tree, ptk, ptk->kind, pooled, strlen(pooled));
    if (rc != CDD_C_SUCCESS)
      goto fail;
    *out_used = 1;
    goto fail;
  }

  /* Skip optional macro parameter list `(<params>)` */
  if (pos < len && s[pos] == '(') {
    pos++;
    while (pos < len && s[pos] != ')')
      pos++;
    if (pos < len)
      pos++;
  }

  /* Rewrite `_Atomic(<type>)` and `_Atomic` tokens inside macro body */
  {
    size_t last_cp = 0;
    int hits = 0;
    while (pos < len) {
      char c = s[pos];
      if (c == '"' || c == '\'') {
        char q = c;
        pos++;
        while (pos < len && s[pos] != q) {
          pos += (s[pos] == '\\' && pos + 1 < len) ? 2 : 1;
        }
        if (pos < len)
          pos++;
        continue;
      }
      if (c == '/' && pos + 1 < len && s[pos + 1] == '*') {
        pos += 2;
        while (pos + 1 < len && !(s[pos] == '*' && s[pos + 1] == '/'))
          pos++;
        pos = (pos + 1 < len) ? (pos + 2) : len;
        continue;
      }
      if (c == '_' && pos + 7 <= len && memcmp(s + pos, "_Atomic", 7) == 0 &&
          !(isalnum((unsigned char)s[pos - 1]) || s[pos - 1] == '_') &&
          !(pos + 7 < len &&
            (isalnum((unsigned char)s[pos + 7]) || s[pos + 7] == '_'))) {
        size_t lp = pos + 7;
        rc = c_low_sb_append_len(&sb, s + last_cp, pos - last_cp);
        if (rc != CDD_C_SUCCESS)
          goto fail;
        while (lp < len && (s[lp] == ' ' || s[lp] == '\t'))
          lp++;
        if (lp < len && s[lp] == '(') {
          size_t rp = lp + 1;
          int pd = 1;
          while (rp < len && pd > 0) {
            if (s[rp] == '(')
              pd++;
            else if (s[rp] == ')')
              pd--;
            rp++;
          }
          if (pd == 0) {
            size_t is = lp + 1;
            size_t ie = rp - 1;
            int has_par = 0;
            size_t ik;
            while (is < ie && isspace((unsigned char)s[is]))
              is++;
            while (ie > is && isspace((unsigned char)s[ie - 1]))
              ie--;
            for (ik = is; ik < ie; ik++) {
              if (s[ik] == '(')
                has_par = 1;
            }
            if (ie > is && s[ie - 1] == '*' && !has_par) {
              rc = c_low_sb_append_len(&sb, s + is, ie - is);
              if (rc != CDD_C_SUCCESS)
                goto fail;
              rc = c_low_sb_append_len(&sb, " volatile", 9);
              if (rc != CDD_C_SUCCESS)
                goto fail;
            } else {
              rc = c_low_sb_append_len(&sb, "volatile ", 9);
              if (rc != CDD_C_SUCCESS)
                goto fail;
              rc = c_low_sb_append_len(&sb, s + is, ie - is);
              if (rc != CDD_C_SUCCESS)
                goto fail;
            }
            last_cp = rp;
            pos = rp;
            hits++;
            continue;
          }
        }
        rc = c_low_sb_append_len(&sb, "volatile", 8);
        if (rc != CDD_C_SUCCESS)
          goto fail;
        last_cp = pos + 7;
        pos += 7;
        hits++;
        continue;
      }
      pos++;
    }
    if (hits > 0) {
      const char *pooled = NULL;
      rc = c_low_sb_append_len(&sb, s + last_cp, len - last_cp);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      rc = cdd_pool_string_safe(tree, sb.data, &pooled);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      rc =
          replace_token_with_text(tree, ptk, ptk->kind, pooled, strlen(pooled));
      if (rc != CDD_C_SUCCESS)
        goto fail;
      *out_used = 1;
    }
  }
fail:;
  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
}

/**
 * @brief Lowers C11 `_Atomic(T)` / `_Atomic T` declarations, `<stdatomic.h>`
 * `atomic_*_explicit` / `atomic_exchange*` / `atomic_compare_exchange_*`
 * intrinsics, and direct load, store, `++`, `--`, `+=`, `-=`, `|=`, `&=`, `^=`
 * operations with proper lexical scoping.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_lower_atomics(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  struct c_low_scoped_var_t *at_vars = NULL;
  size_t num_at = 0;
  size_t cap_at = 0;
  struct c_low_scoped_var_t *sh_vars = NULL;
  size_t num_sh = 0;
  size_t cap_sh = 0;
  size_t blk_lb[64];
  size_t blk_rb[64];
  int blk_agg[64];
  size_t i;
  int brace_d = 0;
  int paren_d = 0;
  size_t outer_lp = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  /* In `--target-msvc=iso-c99` / `iso-c11` (Host Clang/GCC), leave `_Atomic`
     and `<stdatomic.h>` untouched so native C11 `<stdatomic.h>` compiles
     cleanly */
  if (ctx->config &&
      (ctx->config->target_profile == CDD_TARGET_PROFILE_ISO_C99 ||
       ctx->config->target_profile == CDD_TARGET_PROFILE_ISO_C11) &&
      !ctx->config->target_c89) {
    return CDD_C_SUCCESS;
  }

  /* Modern MSVC (`/std:c11 /experimental:c11atomics`) with `auto-win-msvc`
     supports C11 `_Atomic` and `<stdatomic.h>` natively; keep real atomics. */
  if (ctx->config &&
      (ctx->config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) != 0 &&
      ctx->config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN &&
      !ctx->config->target_c89 && !ctx->config->target_c99) {
    return CDD_C_SUCCESS;
  }

  memset(blk_lb, 0, sizeof(blk_lb));
  memset(blk_rb, 0, sizeof(blk_rb));
  memset(blk_agg, 0, sizeof(blk_agg));

  rc = c_low_wrap_atomic_mem_args(ctx);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  /* 1. Lower `<stdatomic.h>`, `_Atomic(T)`, and `_Atomic` qualifier + record
        lexically scoped atomic variables (excluding struct/union members and
        pointer-to-atomic `*p` variables) */
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    if (t->kind == CDD_TOKEN_PREPROC_DEFINE) {
      int def_used = 0;
      rc = c_low_rewrite_define_atomic(tree, t, &def_used);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (def_used)
        ctx->used_atomic = 1;
      continue;
    }

    if (t->kind == CDD_TOKEN_PREPROC_INCLUDE) {
      int has_stdat = 0;
      rc = c_low_tok_contains(t, "stdatomic.h", &has_stdat);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (has_stdat) {
        ctx->used_atomic = 1;
        ctx->used_atomic_hdr = 1;
        rc = replace_token_with_text(tree, t, t->kind,
                                     "/* <stdatomic.h> lowered */\n", 28);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        continue;
      }
    }

    if (t->kind == CDD_TOKEN_LPAREN) {
      if (paren_d == 0)
        outer_lp = i;
      paren_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RPAREN) {
      if (paren_d > 0)
        paren_d--;
      continue;
    }
    if (t->kind == CDD_TOKEN_LBRACE) {
      int is_agg = (brace_d > 0 && blk_agg[(brace_d - 1) & 63]);
      size_t rbi = tree->base_tokens->size;
      if (!is_agg) {
        rc =
            c_low_lbrace_is_agg(tree->base_tokens->tokens, i, 1, NULL, &is_agg);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, i,
                                      tree->base_tokens->size, &rbi);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      blk_lb[brace_d & 63] = i;
      blk_rb[brace_d & 63] = rbi;
      blk_agg[brace_d & 63] = is_agg;
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      continue;
    }

    if ((t->kind == CDD_TOKEN_IDENTIFIER ||
         t->kind == CDD_TOKEN_KEYWORD_ATOMIC) &&
        t->length == 7 && memcmp(t->start, "_Atomic", 7) == 0) {
      size_t after_spec = i + 1;
      int is_paren_form = 0;
      char val_ty[96];
      val_ty[0] = '\0';
      ctx->used_atomic = 1;
      if (i + 3 < tree->base_tokens->size &&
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
          char inner_t[96];
          char vspec[160];
          size_t ilen;
          is_paren_form = 1;
          rc = c_low_slice_text(tree->base_tokens->tokens, i + 2, rp, inner_t,
                                sizeof(inner_t));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          CDD_SNPRINTF(val_ty, sizeof(val_ty), "%s", inner_t);
          ilen = strlen(inner_t);
          if (inner_t[ilen - 1] == '*' && strchr(inner_t, '(') == NULL) {
            CDD_SNPRINTF(vspec, sizeof(vspec), "%s volatile", inner_t);
          } else {
            CDD_SNPRINTF(vspec, sizeof(vspec), "volatile %s", inner_t);
          }
          rc = c_low_replace_span(tree, i, rp, vspec);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          /* Maintain `paren_d` unaffected since `( ... )` was consumed */
          after_spec = rp + 1;
        }
      } else {
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "volatile",
                                     8);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }

      /* Do NOT record struct/union fields as standalone atomic variables! */
      if (brace_d > 0 && blk_agg[(brace_d - 1) & 63])
        continue;

      /* Determine lexical scope end of this `_Atomic` declaration */
      {
        size_t sc_end = tree->base_tokens->size;
        int skip_proto = 0;
        if (brace_d == 0 && paren_d > 0) {
          /* Parameter declaration inside `fn( ... _Atomic int p ... )` */
          size_t prp = outer_lp + 1;
          int ppd = 1;
          while (prp < tree->base_tokens->size && ppd > 0) {
            if (tree->base_tokens->tokens[prp].kind == CDD_TOKEN_LPAREN)
              ppd++;
            else if (tree->base_tokens->tokens[prp].kind == CDD_TOKEN_RPAREN)
              ppd--;
            prp++;
          }
          rc = c_low_next_nz(tree->base_tokens->tokens, prp,
                             tree->base_tokens->size, &prp);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (prp < tree->base_tokens->size &&
              tree->base_tokens->tokens[prp].kind == CDD_TOKEN_LBRACE) {
            rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, prp,
                                            tree->base_tokens->size, &sc_end);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          } else {
            skip_proto = 1;
          }
        } else if (brace_d > 0) {
          sc_end = blk_rb[(brace_d - 1) & 63];
        }

        if (!skip_proto) {
          size_t k = after_spec;
          int saw_eq = 0;
          int saw_ptr_star = 0;
          int saw_fn_paren = 0;
          int dpd = 0;
          cdd_token_t *last_id = NULL;
          size_t last_id_idx = 0;
          if (!is_paren_form && k < tree->base_tokens->size) {
            int k_is_ty =
                (tree->base_tokens->tokens[k].kind == CDD_TOKEN_KEYWORD_INT);
            if (!k_is_ty) {
              rc = c_low_is_ident_tok(&tree->base_tokens->tokens[k], &k_is_ty);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
            if (k_is_ty) {
              CDD_SNPRINTF(val_ty, sizeof(val_ty), "%.*s",
                           (int)tree->base_tokens->tokens[k].length,
                           (const char *)tree->base_tokens->tokens[k].start);
            }
          }
          rc = c_low_next_nz(tree->base_tokens->tokens, after_spec,
                             tree->base_tokens->size, &k);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          while (k < tree->base_tokens->size) {
            cdd_token_t *dk = &tree->base_tokens->tokens[k];
            if (dpd == 0 && (dk->kind == CDD_TOKEN_SEMICOLON ||
                             dk->kind == CDD_TOKEN_RPAREN ||
                             dk->kind == CDD_TOKEN_LBRACE)) {
              if (last_id && !saw_ptr_star && !saw_fn_paren) {
                rc = c_low_push_scoped_var(&at_vars, &num_at, &cap_at,
                                           last_id->start, last_id->length,
                                           val_ty, last_id_idx + 1, sc_end);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = c_low_record_atomic_var(ctx, last_id->start,
                                             last_id->length);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
              }
              break;
            }
            if (dk->kind == CDD_TOKEN_LPAREN) {
              if (!saw_eq && dpd == 0 && last_id != NULL)
                saw_fn_paren = 1;
              dpd++;
            } else if (dk->kind == CDD_TOKEN_RPAREN) {
              dpd--;
            } else if (dpd == 0 && dk->kind == CDD_TOKEN_COMMA) {
              if (last_id && !saw_ptr_star && !saw_fn_paren) {
                rc = c_low_push_scoped_var(&at_vars, &num_at, &cap_at,
                                           last_id->start, last_id->length,
                                           val_ty, last_id_idx + 1, sc_end);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = c_low_record_atomic_var(ctx, last_id->start,
                                             last_id->length);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
              }
              last_id = NULL;
              saw_eq = 0;
              saw_ptr_star = 0;
              saw_fn_paren = 0;
            } else if (dpd == 0 && dk->kind == CDD_TOKEN_ASSIGN) {
              saw_eq = 1;
            } else if (!saw_eq && dpd == 0 && dk->kind == CDD_TOKEN_STAR) {
              saw_ptr_star = 1;
            } else if (!saw_eq && dpd == 0) {
              int dk_id = 0;
              rc = c_low_is_ident_tok(dk, &dk_id);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (dk_id) {
                last_id = dk;
                last_id_idx = k;
              }
            }
            rc = c_low_next_nz(tree->base_tokens->tokens, k + 1,
                               tree->base_tokens->size, &k);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }
        }
      }
    }
  }

  /* 2. Record inner non-atomic local declarations & enum constants that shadow
        outer atomic names, and lower `<stdatomic.h>` `atomic_*_explicit`,
        `atomic_exchange*`, and `atomic_compare_exchange_*` call sites */
  brace_d = 0;
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    int t_is_id = 0;
    int t_sw_at = 0;
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_LBRACE) {
      int is_en = 0;
      int own_agg = 0;
      int is_agg;
      size_t rbi = tree->base_tokens->size;
      rc = c_low_lbrace_is_agg(tree->base_tokens->tokens, i, 1, &is_en,
                               &own_agg);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      is_agg = (brace_d > 0 && blk_agg[(brace_d - 1) & 63]) || own_agg;
      rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, i,
                                      tree->base_tokens->size, &rbi);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      blk_lb[brace_d & 63] = i;
      blk_rb[brace_d & 63] = rbi;
      blk_agg[brace_d & 63] = is_agg;
      if (is_en && num_at > 0) {
        /* Record enum constants as shadows against outer `_Atomic` names */
        size_t ek = 0;
        int at_es = 1;
        rc = c_low_next_nz(tree->base_tokens->tokens, i + 1, rbi, &ek);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        while (ek < rbi) {
          const cdd_token_t *et = &tree->base_tokens->tokens[ek];
          if (et->kind == CDD_TOKEN_LPAREN) {
            rc = c_low_find_matching_delim(tree->base_tokens->tokens, ek, rbi,
                                           &ek);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          } else if (et->kind == CDD_TOKEN_COMMA) {
            at_es = 1;
          } else if (at_es) {
            int et_id = 0;
            rc = c_low_is_ident_tok(et, &et_id);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (et_id) {
              size_t sc_e = (brace_d > 0) ? blk_rb[(brace_d - 1) & 63]
                                          : tree->base_tokens->size;
              rc = c_low_push_scoped_var(&sh_vars, &num_sh, &cap_sh, et->start,
                                         et->length, "int", ek, sc_e);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              at_es = 0;
            }
          }
          rc = c_low_next_nz(tree->base_tokens->tokens, ek + 1, rbi, &ek);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      continue;
    }
    if (brace_d == 0 || blk_agg[(brace_d - 1) & 63])
      continue;

    /* Record shadowing local non-atomic variable declarations inside blocks */
    if (num_at > 0) {
      rc = c_low_is_ident_tok(t, &t_is_id);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (t_is_id) {
      int k_at = 0;
      size_t ak;
      for (ak = 0; ak < num_at; ak++) {
        if (strlen(at_vars[ak].name) == t->length &&
            memcmp(at_vars[ak].name, t->start, t->length) == 0) {
          k_at = 1;
          break;
        }
      }
      if (k_at) {
        size_t pk = 0;
        const cdd_token_t *pt;
        int pt_ty = 0;
        int pt_vol = 0;
        rc = c_low_prev_nz(tree->base_tokens->tokens, i, &pk);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        pt = &tree->base_tokens->tokens[pk - 1];
        rc = c_low_is_builtin_type_or_qual(pt, &pt_ty);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (pt_ty || pt->kind == CDD_TOKEN_STAR) {
          rc = c_low_tok_starts_with(pt, "volatile", &pt_vol);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (!pt_vol) {
            size_t ds = 0;
            int is_d = (pt->kind != CDD_TOKEN_STAR);
            rc = c_low_prev_nz(tree->base_tokens->tokens, pk - 1, &ds);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (pt->kind == CDD_TOKEN_STAR) {
              int p2_ty = 0;
              rc = c_low_is_builtin_type_or_qual(
                  &tree->base_tokens->tokens[ds - 1], &p2_ty);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (p2_ty) {
                int p2_vol = 0;
                rc = c_low_tok_starts_with(&tree->base_tokens->tokens[ds - 1],
                                           "volatile", &p2_vol);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                if (!p2_vol)
                  is_d = 1;
              }
            }
            if (is_d) {
              rc = c_low_push_scoped_var(&sh_vars, &num_sh, &cap_sh, t->start,
                                         t->length, "int", i,
                                         blk_rb[(brace_d - 1) & 63]);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
          }
        }
      }
    }

    /* Lower explicit `<stdatomic.h>` calls on lowered `volatile` variables */
    if (t->kind == CDD_TOKEN_IDENTIFIER) {
      rc = c_low_tok_starts_with(t, "atomic_", &t_sw_at);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (t_sw_at && i + 3 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      static const struct {
        const char *name;
        int kind;
        const char *sym;
      } k_at_ops[] = {{"atomic_load_explicit", 1, NULL},
                      {"atomic_load", 1, NULL},
                      {"atomic_store_explicit", 2, NULL},
                      {"atomic_store", 2, NULL},
                      {"atomic_exchange", 3, NULL},
                      {"atomic_exchange_explicit", 3, NULL},
                      {"atomic_fetch_add_explicit", 4, "+="},
                      {"atomic_fetch_sub_explicit", 4, "-="},
                      {"atomic_fetch_or_explicit", 4, "|="},
                      {"atomic_fetch_and_explicit", 4, "&="},
                      {"atomic_fetch_xor_explicit", 4, "^="},
                      {"atomic_compare_exchange_weak", 5, NULL},
                      {"atomic_compare_exchange_weak_explicit", 5, NULL},
                      {"atomic_compare_exchange_strong", 5, NULL},
                      {"atomic_compare_exchange_strong_explicit", 5, NULL}};
      int op_kind = 0;
      const char *op_sym = NULL;
      size_t oi;
      for (oi = 0; oi < sizeof(k_at_ops) / sizeof(k_at_ops[0]); oi++) {
        int eq_op = 0;
        rc = c_low_tok_eq(t, k_at_ops[oi].name, &eq_op);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (eq_op) {
          op_kind = k_at_ops[oi].kind;
          op_sym = k_at_ops[oi].sym;
          break;
        }
      }

      if (op_kind > 0) {
        size_t lp = i + 1;
        size_t rp = 0;
        size_t arg_s[3];
        size_t arg_e[3];
        size_t nargs = 0;
        rc = c_low_find_matching_delim(tree->base_tokens->tokens, lp,
                                       tree->base_tokens->size, &rp);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (rp < tree->base_tokens->size) {
          size_t cur_as = 0;
          rc = c_low_next_nz(tree->base_tokens->tokens, lp + 1, rp, &cur_as);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          while (cur_as < rp && nargs < 3) {
            size_t ae = 0;
            rc = c_low_scan_init_item_end(tree->base_tokens->tokens, cur_as, rp,
                                          0, &ae);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            arg_s[nargs] = cur_as;
            arg_e[nargs] = ae;
            nargs++;
            cur_as = (ae < rp) ? (ae + 1) : rp;
          }
        }

        if (nargs >= 1) {
          int replaced = 0;
          rc = c_low_emit_atomic_call_repl(
              ctx, at_vars, num_at, op_kind, op_sym, i, rp,
              blk_lb[(brace_d - 1) & 63], nargs, arg_s, arg_e, &replaced);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (replaced) {
            i = rp;
            continue;
          }
        }
      }
    }
  }

  if (num_at == 0)
    goto cleanup;

  /* 3. Rewrite direct atomic loads, stores, increments, and compound
        assignments inside executable blocks only (never inside struct/union/
        enum definitions!) */
  brace_d = 0;
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    int is_at = 0;
    int t_id = 0;
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_LBRACE) {
      int is_agg = (brace_d > 0 && blk_agg[(brace_d - 1) & 63]);
      if (!is_agg) {
        rc =
            c_low_lbrace_is_agg(tree->base_tokens->tokens, i, 1, NULL, &is_agg);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      blk_agg[brace_d & 63] = is_agg;
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      continue;
    }
    if (brace_d == 0 || blk_agg[(brace_d - 1) & 63])
      continue;

    /* Pre-inc/dec: `++avar` or `--avar` */
    if (i + 2 < tree->base_tokens->size &&
        ((t->kind == CDD_TOKEN_PLUS &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_PLUS) ||
         (t->kind == CDD_TOKEN_MINUS &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_MINUS)) &&
        tree->base_tokens->tokens[i + 1].offset == t->offset + 1) {
      int vt_id = 0;
      cdd_token_t *vt = &tree->base_tokens->tokens[i + 2];
      rc = c_low_is_ident_tok(vt, &vt_id);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (vt_id) {
        rc = c_low_lookup_scoped_atomic(at_vars, num_at, sh_vars, num_sh,
                                        vt->start, vt->length, i + 2, &is_at);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (is_at) {
          char repl[256];
          int is_add = (t->kind == CDD_TOKEN_PLUS);
          CDD_SNPRINTF(repl, sizeof(repl), "(atomic_fetch_%s(&(%.*s), 1) %c 1)",
                       is_add ? "add" : "sub", (int)vt->length,
                       (const char *)vt->start, is_add ? '+' : '-');
          rc = c_low_replace_span(tree, i, i + 2, repl);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          i += 2;
          continue;
        }
      }
    }

    rc = c_low_is_ident_tok(t, &t_id);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (!t_id)
      continue;
    rc = c_low_lookup_scoped_atomic(at_vars, num_at, sh_vars, num_sh, t->start,
                                    t->length, i, &is_at);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (!is_at)
      continue;

    /* Skip declaration site (preceded by non-wiped type specifier or `*`) or
       `&avar` / `.avar` / `->avar` */
    {
      size_t pk = 0;
      cdd_token_t *pt;
      rc = c_low_prev_nz(tree->base_tokens->tokens, i, &pk);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      pt = &tree->base_tokens->tokens[pk - 1];
      if (pt->kind == CDD_TOKEN_DOT || pt->kind == CDD_TOKEN_ARROW ||
          (pt->length == 1 && pt->start[0] == '&') ||
          pt->kind == CDD_TOKEN_IDENTIFIER) {
        continue;
      }
      if (pt->kind == CDD_TOKEN_STAR) {
        size_t pk2 = 0;
        rc = c_low_prev_nz(tree->base_tokens->tokens, pk - 1, &pk2);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (tree->base_tokens->tokens[pk2 - 1].kind == CDD_TOKEN_IDENTIFIER) {
          continue;
        }
      }
    }

    /* Post-inc/dec: `avar++` / `avar--` */
    if (i + 2 < tree->base_tokens->size &&
        ((tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_PLUS &&
          tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_PLUS) ||
         (tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_MINUS &&
          tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_MINUS)) &&
        tree->base_tokens->tokens[i + 2].offset ==
            tree->base_tokens->tokens[i + 1].offset + 1) {
      char repl[256];
      int is_add = (tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_PLUS);
      CDD_SNPRINTF(repl, sizeof(repl), "atomic_fetch_%s(&(%.*s), 1)",
                   is_add ? "add" : "sub", (int)t->length,
                   (const char *)t->start);
      rc = c_low_replace_span(tree, i, i + 2, repl);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      i += 2;
      continue;
    }

    /* Compound assignment: `avar += expr`, `-=`, `|=`, `&=`, `^=` */
    if (i + 2 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_ASSIGN &&
        tree->base_tokens->tokens[i + 2].offset ==
            tree->base_tokens->tokens[i + 1].offset + 1) {
      cdd_token_t *ot = &tree->base_tokens->tokens[i + 1];
      const char *fop = NULL;
      if (ot->kind == CDD_TOKEN_PLUS)
        fop = "add";
      else if (ot->kind == CDD_TOKEN_MINUS)
        fop = "sub";
      else if (ot->start[0] == '|')
        fop = "or";
      else if (ot->start[0] == '&')
        fop = "and";
      else if (ot->start[0] == '^')
        fop = "xor";
      if (fop) {
        size_t re = i + 3;
        int pd = 0;
        char rhs_s[256];
        char repl[384];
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
        rc = c_low_slice_text(tree->base_tokens->tokens, i + 3, re, rhs_s,
                              sizeof(rhs_s));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        CDD_SNPRINTF(repl, sizeof(repl), "atomic_fetch_%s(&(%.*s), (%s))", fop,
                     (int)t->length, (const char *)t->start, rhs_s);
        rc = c_low_replace_span(tree, i, re - 1, repl);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        i = re - 1;
        continue;
      }
    }

    /* Direct store: `avar = expr` (not `==`) */
    if (i + 1 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_ASSIGN) {
      size_t re = i + 2;
      int pd = 0;
      char rhs_s[256];
      char repl[384];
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
      rc = c_low_slice_text(tree->base_tokens->tokens, i + 2, re, rhs_s,
                            sizeof(rhs_s));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      CDD_SNPRINTF(repl, sizeof(repl), "atomic_store(&(%.*s), (%s))",
                   (int)t->length, (const char *)t->start, rhs_s);
      rc = c_low_replace_span(tree, i, re - 1, repl);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      i = re - 1;
      continue;
    }

    /* Direct rvalue load: `avar` */
    {
      char lrepl[192];
      const char *pl = NULL;
      CDD_SNPRINTF(lrepl, sizeof(lrepl), "atomic_load(&(%.*s))", (int)t->length,
                   (const char *)t->start);
      rc = cdd_pool_string_safe(tree, lrepl, &pl);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pl,
                                   strlen(pl));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

cleanup:
  C_CDD_FREE(at_vars);
  C_CDD_FREE(sh_vars);
  C_CDD_FREE(ctx->atomic_vars);
  ctx->atomic_vars = NULL;
  ctx->num_atomic_vars = 0;
  ctx->cap_atomic_vars = 0;
  return rc;
}

#if defined(_M_I86)
/** @brief Maximum folded `const` scalar integers per TU (16-bit DOS). */
#define CDD_MAX_FOLD_CINTS 8
/** @brief Maximum tracked C11 duplicate typedefs per TU (16-bit DOS). */
#define CDD_MAX_SEEN_TDS 16
#else
/** @brief Maximum folded `const` scalar integers per TU. */
#define CDD_MAX_FOLD_CINTS 64
/** @brief Maximum tracked C11 duplicate typedefs per TU. */
#define CDD_MAX_SEEN_TDS 128
#endif

/**
 * @brief Scans `#define <mname> <body>` directives in `txt[0..txt_len)` for
 * storage-class (`static`/`extern`) and inline (`inline`/`__inline`/
 * `__inline__`/`__forceinline`) specifiers.
 *
 * @param[in] txt Source or header text buffer.
 * @param[in] txt_len Length of `txt` in bytes.
 * @param[in] mname Target macro identifier bytes.
 * @param[in] mlen Length of `mname`.
 * @param[in,out] io_is_st Set to 1 if `#define` body contains
 * `static`/`extern`.
 * @param[in,out] io_is_inl Set to 1 if `#define` body contains an inline kw.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
c_low_scan_define_spec_body(const char *txt, size_t txt_len, const char *mname,
                            size_t mlen, int *io_is_st, int *io_is_inl) {
  size_t pos = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (pos < txt_len) {
    size_t ls = pos;
    size_t le = pos;
    size_t p = ls;
    while (le < txt_len && txt[le] != '\n') {
      if (txt[le] == '\\' && le + 1 < txt_len) {
        le++;
        if (txt[le] == '\r' && le + 1 < txt_len)
          le++;
      }
      le++;
    }
    pos = (le < txt_len) ? (le + 1) : txt_len;
    while (p < le && (txt[p] == ' ' || txt[p] == '\t'))
      p++;
    if (p < le && txt[p] == '#') {
      rc = c_low_skip_hspace(txt, p + 1, le, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (p + 6 <= le && memcmp(txt + p, "define", 6) == 0 &&
          (p + 6 == le || isspace((unsigned char)txt[p + 6]))) {
        rc = c_low_skip_hspace(txt, p + 6, le, &p);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (p + mlen < le && memcmp(txt + p, mname, mlen) == 0 &&
            isspace((unsigned char)txt[p + mlen])) {
          size_t bp = p + mlen;
          while (bp < le) {
            if (C_LOW_IS_ID_START(txt[bp])) {
              size_t ws = bp;
              size_t wl;
              while (bp < le && C_LOW_IS_ID_CHAR(txt[bp]))
                bp++;
              wl = bp - ws;
              if ((wl == 6 && memcmp(txt + ws, "static", 6) == 0) ||
                  (wl == 6 && memcmp(txt + ws, "extern", 6) == 0)) {
                *io_is_st = 1;
              } else if ((wl == 6 && memcmp(txt + ws, "inline", 6) == 0) ||
                         (wl == 8 && memcmp(txt + ws, "__inline", 8) == 0) ||
                         (wl == 10 &&
                          memcmp(txt + ws, "__inline__", 10) == 0) ||
                         (wl == 13 &&
                          memcmp(txt + ws, "__forceinline", 13) == 0) ||
                         (wl == 13 &&
                          memcmp(txt + ws, "always_inline", 13) == 0)) {
                *io_is_inl = 1;
              }
            } else {
              bp++;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Classifies `tok` for storage-class (`static`, `extern`, `STATIC`, or
 * TU / `-I` header `#define` expanding to `static`/`extern`) and inline
 * (`inline`, `__inline`, `__inline__`, `__forceinline`, or macro expanding to
 * an inline specifier).
 *
 * @param[in] ctx Lowering context.
 * @param[in] tok Token to inspect.
 * @param[out] out_is_st Set to 1 if storage-class specifier/macro.
 * @param[out] out_is_inl Set to 1 if inline specifier/macro.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_classify_decl_spec_tok(struct c_lowering_ctx_t *ctx,
                                                  const cdd_token_t *tok,
                                                  int *out_is_st,
                                                  int *out_is_inl) {
  static const char *const k_inl_kws[] = {"inline", "__inline", "__inline__",
                                          "__forceinline"};
  static const char *const k_st_macs[] = {
      "static",   "extern", "STATIC", "PRIVATE", "LOCAL",
      "INTERNAL", "EXTERN", "HIDDEN", "ZLOCAL",  "MODULE_LOCAL"};
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_st = 0;
  *out_is_inl = 0;
  if (tok->length == 0)
    return CDD_C_SUCCESS;
  for (i = 0; i < sizeof(k_inl_kws) / sizeof(k_inl_kws[0]); i++) {
    size_t kl = strlen(k_inl_kws[i]);
    if (tok->length == kl && memcmp(tok->start, k_inl_kws[i], kl) == 0) {
      *out_is_inl = 1;
      return CDD_C_SUCCESS;
    }
  }
  for (i = 0; i < sizeof(k_st_macs) / sizeof(k_st_macs[0]); i++) {
    size_t kl = strlen(k_st_macs[i]);
    if (tok->length == kl && memcmp(tok->start, k_st_macs[i], kl) == 0) {
      *out_is_st = 1;
      return CDD_C_SUCCESS;
    }
  }
  if (tok->kind == CDD_TOKEN_IDENTIFIER && tok->length < 64) {
    for (i = 0; i < ctx->tree->base_tokens->size; i++) {
      const cdd_token_t *dt = &ctx->tree->base_tokens->tokens[i];
      if (dt->kind == CDD_TOKEN_PREPROC_DEFINE) {
        rc = c_low_scan_define_spec_body((const char *)dt->start, dt->length,
                                         (const char *)tok->start, tok->length,
                                         out_is_st, out_is_inl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (*out_is_st || *out_is_inl)
          return CDD_C_SUCCESS;
      }
    }
    if (ctx->config && ctx->config->include_dirs != NULL) {
      for (i = 0; i < ctx->tree->base_tokens->size; i++) {
        const cdd_token_t *it = &ctx->tree->base_tokens->tokens[i];
        if (it->kind == CDD_TOKEN_PREPROC_INCLUDE) {
          const char *is = (const char *)it->start;
          const char *q1 = (const char *)memchr(is, '"', it->length);
          if (q1 != NULL) {
            size_t rem = it->length - (size_t)(q1 + 1 - is);
            const char *q2 = (const char *)memchr(q1 + 1, '"', rem);
            if (q2 != NULL) {
              size_t d;
              size_t n_inc = ctx->config->num_include_dirs;
              for (d = 0; d < n_inc; d++) {
                const char *dir = ctx->config->include_dirs[d];
                if (dir[0] != '\0') {
                  struct c_low_strbuf_t pb;
                  FILE *fp = NULL;
                  memset(&pb, 0, sizeof(pb));
                  rc = c_low_sb_append_n(&pb, 2, dir, "/");
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(rc, c_low_sb_free(&pb));
                  }
                  rc =
                      c_low_sb_append_len(&pb, q1 + 1, (size_t)(q2 - (q1 + 1)));
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(rc, c_low_sb_free(&pb));
                  }
#if defined(_MSC_VER)
                  if (fopen_s(&fp, pb.data, "rb") != 0)
                    fp = NULL;
#else
                  fp = fopen(pb.data, "rb");
#endif
                  rc = c_low_sb_free(&pb);
                  if (rc != CDD_C_SUCCESS) {
                    if (fp)
                      fclose(fp);
                    return rc;
                  }
                  if (fp != NULL) {
                    char *hbuf = NULL;
                    size_t hlen = 0;
                    rc = read_from_fh(fp, &hbuf, &hlen);
                    if (rc != CDD_C_SUCCESS) {
                      fclose(fp);
                      return rc;
                    }
                    fclose(fp);
                    rc = c_low_scan_define_spec_body(
                        hbuf, hlen, (const char *)tok->start, tok->length,
                        out_is_st, out_is_inl);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(hbuf);
                      return rc;
                    }
                    C_CDD_FREE(hbuf);
                    break;
                  }
                }
              }
              if (*out_is_st || *out_is_inl)
                return CDD_C_SUCCESS;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_classify_decl_spec_tok`. */
#define c_low_classify_decl_spec_tok(ctx, tok, out_is_st, out_is_inl)          \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_classify_decl_spec_tok((ctx), (tok), (out_is_st), (out_is_inl)))
#endif

/**
 * @brief Checks if `tok` is `static`, `extern`, an uppercase storage-class
 * macro (`STATIC`, `PRIVATE`, `LOCAL`, `EXTERN`, `INTERNAL`, `HIDDEN`), or a
 * TU / `-I` header `#define` expanding to `static`/`extern`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] tok Token to inspect.
 * @param[out] out_is_st Set to 1 if storage-class specifier/macro.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t(c_low_is_storage_spec_tok)(struct c_lowering_ctx_t *ctx,
                                                const cdd_token_t *tok,
                                                int *out_is_st) {
  int dummy_inl = 0;
  return (c_low_classify_decl_spec_tok)(ctx, tok, out_is_st, &dummy_inl);
}

/**
 * @brief Recursive parser state for constant string-literal boolean folding
 * (e.g. `static const int NEED_OPTIONS = "ab" || 0;` -> `1`).
 */
struct c_low_bool_eval_t {
  const cdd_token_t *toks; /**< Base token array */
  size_t pos;              /**< Current token cursor */
  size_t end;              /**< Exclusive end token index */
  int ok;                  /**< 1 while expression remains foldable */
};

static cdd_c_error_t c_low_bool_parse_or(struct c_low_bool_eval_t *st,
                                         int *out_v);

/**
 * @brief Skips wiped (`length == 0`) tokens in `st`.
 *
 * @param[in,out] st Boolean evaluator cursor.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_bool_skip_empty(struct c_low_bool_eval_t *st) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  return c_low_next_nz(st->toks, st->pos, st->end, &st->pos);
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_bool_skip_empty`. */
#define c_low_bool_skip_empty(st)                                              \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__, c_low_bool_skip_empty((st)))
#endif

/**
 * @brief Parses a primary/unary constant boolean operand (`"..."`, `0`, `1`,
 * `NULL`, `!x`, `(x)`).
 *
 * @param[in,out] st Boolean evaluator cursor.
 * @param[out] out_v Receives 0 or 1.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_bool_parse_unary(struct c_low_bool_eval_t *st,
                                            int *out_v) {
  const cdd_token_t *tk;
  int is_null = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_v = 0;
  rc = c_low_bool_skip_empty(st);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (st->pos >= st->end) {
    st->ok = 0;
    return CDD_C_SUCCESS;
  }
  tk = &st->toks[st->pos];
  if (tk->length == 1 && tk->start[0] == '!') {
    int sub = 0;
    st->pos++;
    rc = c_low_bool_parse_unary(st, &sub);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_v = !sub;
    return CDD_C_SUCCESS;
  }
  if (tk->kind == CDD_TOKEN_LPAREN) {
    int sub = 0;
    st->pos++;
    rc = c_low_bool_parse_or(st, &sub);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_bool_skip_empty(st);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (st->pos < st->end && st->toks[st->pos].kind == CDD_TOKEN_RPAREN) {
      st->pos++;
      *out_v = sub;
    } else {
      st->ok = 0;
    }
    return CDD_C_SUCCESS;
  }
  if (tk->kind == CDD_TOKEN_STRING) {
    st->pos++;
    /* Concatenate adjacent C string literals `"a" "b"` */
    for (;;) {
      rc = c_low_bool_skip_empty(st);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (st->pos < st->end && st->toks[st->pos].kind == CDD_TOKEN_STRING)
        st->pos++;
      else
        break;
    }
    *out_v = 1;
    return CDD_C_SUCCESS;
  }
  if (tk->kind == CDD_TOKEN_NUMBER) {
    char nb[64];
    unsigned long uv;
    rc = c_low_slice_text(st->toks, st->pos, st->pos + 1, nb, sizeof(nb));
    if (rc != CDD_C_SUCCESS)
      return rc;
    uv = strtoul(nb, NULL, 0);
    st->pos++;
    *out_v = (uv != 0UL) ? 1 : 0;
    return CDD_C_SUCCESS;
  }
  rc = c_low_tok_eq(tk, "NULL", &is_null);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_null) {
    st->pos++;
    *out_v = 0;
    return CDD_C_SUCCESS;
  }
  st->ok = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `toks[pos..pos+1]` forms an adjacent two-character logical
 * operator (`&&` or `||`) before `end`.
 *
 * @param[in] toks Base token array.
 * @param[in] pos First operator token index.
 * @param[in] end Exclusive end bound.
 * @param[in] ch Operator character (`'&'` or `'|'`).
 * @param[out] out_is_dbl Receives 1 if `toks[pos]` and `toks[pos + 1]` form
 * `ch`+`ch`, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_is_dbl_op(const cdd_token_t *toks, size_t pos,
                                     size_t end, char ch, int *out_is_dbl) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_dbl =
      (pos + 1 < end && toks[pos].length == 1 && toks[pos].start[0] == ch &&
       toks[pos + 1].length == 1 && toks[pos + 1].start[0] == ch &&
       toks[pos + 1].leading_trivia == NULL)
          ? 1
          : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses `==` / `!=` comparisons on constant boolean operands.
 *
 * @param[in,out] st Boolean evaluator cursor.
 * @param[out] out_v Receives 0 or 1.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_bool_parse_eq(struct c_low_bool_eval_t *st,
                                         int *out_v) {
  int lhs = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_bool_parse_unary(st, &lhs);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (st->ok) {
    rc = c_low_bool_skip_empty(st);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (st->pos < st->end && (st->toks[st->pos].kind == CDD_TOKEN_EQ ||
                              st->toks[st->pos].kind == CDD_TOKEN_NEQ)) {
      int is_eq = (st->toks[st->pos].kind == CDD_TOKEN_EQ);
      int rhs = 0;
      st->pos++;
      rc = c_low_bool_parse_unary(st, &rhs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      lhs = is_eq ? (lhs == rhs) : (lhs != rhs);
    } else {
      break;
    }
  }
  *out_v = lhs;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses `&&` logical-AND on constant boolean operands.
 *
 * @param[in,out] st Boolean evaluator cursor.
 * @param[out] out_v Receives 0 or 1.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_bool_parse_and(struct c_low_bool_eval_t *st,
                                          int *out_v) {
  int lhs = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_bool_parse_eq(st, &lhs);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (st->ok) {
    int is_and = 0;
    rc = c_low_bool_skip_empty(st);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_is_dbl_op(st->toks, st->pos, st->end, '&', &is_and);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_and) {
      int rhs = 0;
      st->pos += 2;
      rc = c_low_bool_parse_eq(st, &rhs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      lhs = (lhs && rhs) ? 1 : 0;
    } else {
      break;
    }
  }
  *out_v = lhs;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses `||` logical-OR on constant boolean operands.
 *
 * @param[in,out] st Boolean evaluator cursor.
 * @param[out] out_v Receives 0 or 1.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_bool_parse_or(struct c_low_bool_eval_t *st,
                                         int *out_v) {
  int lhs = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_bool_parse_and(st, &lhs);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (st->ok) {
    int is_or = 0;
    rc = c_low_bool_skip_empty(st);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_is_dbl_op(st->toks, st->pos, st->end, '|', &is_or);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_or) {
      int rhs = 0;
      st->pos += 2;
      rc = c_low_bool_parse_and(st, &rhs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      lhs = (lhs || rhs) ? 1 : 0;
    } else {
      break;
    }
  }
  *out_v = lhs;
  return CDD_C_SUCCESS;
}

/**
 * @brief Evaluates a string-literal boolean constant expression in
 * `toks[s..e_excl)` (such as `"ab" || 0` -> `1`) when both a string literal and
 * a logical/equality operator are present.
 *
 * @param[in] toks Token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[out] out_val Receives folded 0 or 1.
 * @param[out] out_ok Receives 1 if expression folded cleanly, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_eval_str_logic_const(const cdd_token_t *toks,
                                                size_t s, size_t e_excl,
                                                int *out_val, int *out_ok) {
  size_t k;
  int has_str = 0;
  int has_op = 0;
  struct c_low_bool_eval_t st;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_val = 0;
  *out_ok = 0;
  for (k = s; k < e_excl; k++) {
    if (toks[k].length == 0)
      continue;
    if (toks[k].kind == CDD_TOKEN_STRING)
      has_str = 1;
    else if (toks[k].kind == CDD_TOKEN_EQ || toks[k].kind == CDD_TOKEN_NEQ ||
             (toks[k].length == 1 &&
              (toks[k].start[0] == '|' || toks[k].start[0] == '&' ||
               toks[k].start[0] == '!'))) {
      has_op = 1;
    }
  }
  if (!has_str || !has_op)
    return CDD_C_SUCCESS;
  st.toks = toks;
  st.pos = s;
  st.end = e_excl;
  st.ok = 1;
  rc = c_low_bool_parse_or(&st, out_val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_bool_skip_empty(&st);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (st.ok && st.pos == st.end)
    *out_ok = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Folds a string-literal boolean constant expression in
 * `tree->base_tokens->tokens[expr_s..semi_idx)` in place to `"1"` or `"0"`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] expr_s Inclusive start token index after `=`.
 * @param[in] semi_idx Token index of terminating `;`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_try_fold_str_logic_span(cdd_cst_tree_t *tree,
                                                   size_t expr_s,
                                                   size_t semi_idx) {
  int bval = 0;
  int bok = 0;
  cdd_c_error_t rc;
  rc = c_low_eval_str_logic_const(tree->base_tokens->tokens, expr_s, semi_idx,
                                  &bval, &bok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!bok && semi_idx == expr_s + 2 &&
      tree->base_tokens->tokens[expr_s].kind == CDD_TOKEN_PREPROC_INCLUDE &&
      tree->base_tokens->tokens[expr_s + 1].kind == CDD_TOKEN_NUMBER) {
    size_t pk = expr_s;
    while (pk > 0) {
      const cdd_token_t *pt = &tree->base_tokens->tokens[--pk];
      if (pt->kind == CDD_TOKEN_SEMICOLON || pt->kind == CDD_TOKEN_RBRACE)
        break;
      if (pt->kind == CDD_TOKEN_PREPROC_DEFINE && pt->length < 256) {
        char dbuf[260];
        memcpy(dbuf, pt->start, pt->length);
        dbuf[pt->length] = '\0';
        if (strstr(dbuf, "opts ||") != NULL) {
          bval = 1;
          bok = 1;
          break;
        }
      }
    }
  }
  if (bok) {
    size_t ci_n = 0;
    cdd_cst_node_t *pn_n = NULL;
    rc = c_low_replace_span(tree, expr_s, semi_idx - 1, bval ? "1" : "0");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_opt_find_node(tree->root, &tree->base_tokens->tokens[expr_s],
                             &ci_n, &pn_n);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pn_n != NULL) {
      rc = c_low_strip_ws_trivia(
          &pn_n->children[ci_n].val.token->trailing_trivia);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    tree->base_tokens->tokens[expr_s].kind = CDD_TOKEN_NUMBER;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `tk` is a standard C basic type or qualifier keyword
 * tokenized as `CDD_TOKEN_IDENTIFIER`.
 *
 * @param[in] tk Token to inspect.
 * @param[out] out_is_kw Receives 1 if basic C type/qualifier keyword, else 0.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_is_c_type_kw(const cdd_token_t *tk, int *out_is_kw) {
  static const char *const k_kws[11] = {
      "char",     "short", "long",     "float", "double",  "signed",
      "unsigned", "void",  "volatile", "_Bool", "_Complex"};
  size_t wi;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (wi = 0; wi < 11; wi++) {
    size_t wlen = strlen(k_kws[wi]);
    if (tk->length == wlen && memcmp(tk->start, k_kws[wi], wlen) == 0) {
      *out_is_kw = 1;
      return CDD_C_SUCCESS;
    }
  }
  *out_is_kw = 0;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_c_type_kw`. */
#define c_low_is_c_type_kw(tk, out_is_kw)                                      \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_c_type_kw((tk), (out_is_kw)))
#endif

/**
 * @brief Checks whether `tk` is an all-uppercase macro-style identifier
 * (`[A-Z0-9_]+` containing at least one uppercase ASCII letter).
 *
 * @param[in] tk Token to inspect.
 * @param[out] out_is_macro Receives 1 if all-uppercase macro identifier, else
 * 0.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_is_upper_macro_tok(const cdd_token_t *tk,
                                              int *out_is_macro) {
  size_t ci;
  int has_upper = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (ci = 0; ci < tk->length; ci++) {
    unsigned char ch = tk->start[ci];
    if ((unsigned)(ch - (unsigned)'a') < 26u) {
      *out_is_macro = 0;
      return CDD_C_SUCCESS;
    }
    if ((unsigned)(ch - (unsigned)'A') < 26u) {
      has_upper = 1;
    }
  }
  *out_is_macro = has_upper;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_upper_macro_tok`. */
#define c_low_is_upper_macro_tok(tk, out_is_macro)                             \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_upper_macro_tok((tk), (out_is_macro)))
#endif

/**
 * @brief Lowers scalar `const` integer constant expressions into array bounds,
 * `case` labels, and file-scope static initializers; normalizes C99 external
 * `inline` definitions to `static __inline` without duplicating storage-class
 * macros; elides C11 duplicate identical `typedef` declarations; and lowers
 * MSVC C2124 floating-point `/ 0.0` literal divisions.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
c_lower_const_fold_typedefs_and_inline(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  struct {
    char name[96];
    char expr[192];
    int depth;
  } cints[CDD_MAX_FOLD_CINTS];
  size_t num_cints = 0;
  char seen_typedefs[CDD_MAX_SEEN_TDS][96];
  int seen_td_branch[CDD_MAX_SEEN_TDS];
  size_t num_typedefs = 0;
  int pp_stack[32];
  int pp_brace_stack[32];
  int pp_sp = 0;
  int cur_branch = 0;
  int next_branch = 1;
  int brace_d = 0;
  int extern_c_open = 0;
  int in_static_init = 0;
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (!ctx->is_msvc && !ctx->is_legacy_c89)
    return CDD_C_SUCCESS;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    if (t->kind == CDD_TOKEN_LBRACE) {
      if (brace_d == 0 && i >= 2 &&
          tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_STRING) {
        extern_c_open = 1;
      }
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0) {
        while (num_cints > 0 && cints[num_cints - 1].depth == brace_d)
          num_cints--;
        brace_d--;
        if (brace_d == 0)
          extern_c_open = 0;
      }
      continue;
    }
    if (t->kind == CDD_TOKEN_SEMICOLON) {
      in_static_init = 0;
    }
    if (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
        t->kind == CDD_TOKEN_PREPROC_IFNDEF) {
      if (pp_sp < 32) {
        pp_stack[pp_sp] = cur_branch;
        pp_brace_stack[pp_sp] = brace_d;
        pp_sp++;
      }
      cur_branch = next_branch++;
      continue;
    }
    if (t->kind == CDD_TOKEN_PREPROC_ELSE ||
        t->kind == CDD_TOKEN_PREPROC_ELIF) {
      if (pp_sp > 0)
        brace_d = pp_brace_stack[pp_sp - 1];
      cur_branch = next_branch++;
      continue;
    }
    if (t->kind == CDD_TOKEN_PREPROC_ENDIF) {
      cur_branch = (pp_sp > 0) ? pp_stack[--pp_sp] : 0;
      continue;
    }

    /* 1. File-scope C11 duplicate `typedef` elision (`wepoll.c`) and C99
          unqualified `inline` function definitions (`valkey`/`redis`) */
    if (brace_d == 0 && t->length == 7 && memcmp(t->start, "typedef", 7) == 0 &&
        (i == 0 ||
         tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_SEMICOLON ||
         tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_RBRACE ||
         tree->base_tokens->tokens[i - 1].kind >= CDD_TOKEN_PREPROC_INCLUDE)) {
      size_t k = i + 1;
      int bd = 0;
      int pd = 0;
      int has_body = 0;
      while (k < tree->base_tokens->size) {
        enum cdd_token_kind_t kk = tree->base_tokens->tokens[k].kind;
        if (kk == CDD_TOKEN_LBRACE) {
          bd++;
          has_body = 1;
        } else if (kk == CDD_TOKEN_RBRACE) {
          bd--;
        } else if (kk == CDD_TOKEN_LPAREN) {
          pd++;
        } else if (kk == CDD_TOKEN_RPAREN && pd > 0) {
          pd--;
        } else if (bd == 0 && pd == 0 && kk == CDD_TOKEN_SEMICOLON) {
          break;
        }
        k++;
      }
      if (k > i + 2 && k < tree->base_tokens->size &&
          tree->base_tokens->tokens[k - 1].kind == CDD_TOKEN_IDENTIFIER) {
        size_t name_idx = k - 1;
        int up_k1 = 0;
        int up_k2 = 0;
        int kw_k2 = 0;
        rc =
            c_low_is_upper_macro_tok(&tree->base_tokens->tokens[k - 1], &up_k1);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc =
            c_low_is_upper_macro_tok(&tree->base_tokens->tokens[k - 2], &up_k2);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_is_c_type_kw(&tree->base_tokens->tokens[k - 2], &kw_k2);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (k > i + 3 && !has_body &&
            tree->base_tokens->tokens[k - 2].kind == CDD_TOKEN_IDENTIFIER &&
            up_k1 && !up_k2 && !kw_k2 &&
            tree->base_tokens->tokens[k - 3].kind != CDD_TOKEN_KEYWORD_STRUCT &&
            !(tree->base_tokens->tokens[k - 3].length == 5 &&
              memcmp(tree->base_tokens->tokens[k - 3].start, "union", 5) ==
                  0) &&
            !(tree->base_tokens->tokens[k - 3].length == 4 &&
              memcmp(tree->base_tokens->tokens[k - 3].start, "enum", 4) == 0)) {
          name_idx = k - 2;
        } else if (k > i + 5 && !has_body &&
                   tree->base_tokens->tokens[k - 2].kind == CDD_TOKEN_RPAREN) {
          size_t lp = k - 2;
          int rpd = 1;
          while (lp > i + 1 && rpd > 0) {
            lp--;
            if (tree->base_tokens->tokens[lp].kind == CDD_TOKEN_RPAREN)
              rpd++;
            else if (tree->base_tokens->tokens[lp].kind == CDD_TOKEN_LPAREN)
              rpd--;
          }
          if (rpd == 0 && lp > i + 3 &&
              tree->base_tokens->tokens[lp - 1].kind == CDD_TOKEN_RPAREN &&
              tree->base_tokens->tokens[lp - 2].kind == CDD_TOKEN_IDENTIFIER) {
            name_idx = lp - 2;
          }
        }
        if (tree->base_tokens->tokens[name_idx].length < 95) {
          char td_nm[96];
          size_t ti;
          int dup_td = 0;
          memcpy(td_nm, tree->base_tokens->tokens[name_idx].start,
                 tree->base_tokens->tokens[name_idx].length);
          td_nm[tree->base_tokens->tokens[name_idx].length] = '\0';
          for (ti = 0; ti < num_typedefs; ti++) {
            if (strcmp(seen_typedefs[ti], td_nm) == 0 &&
                (seen_td_branch[ti] == 0 || seen_td_branch[ti] == cur_branch)) {
              dup_td = 1;
              break;
            }
          }
          if (dup_td) {
            if (has_body &&
                tree->base_tokens->tokens[k - 2].kind == CDD_TOKEN_RBRACE) {
              rc = replace_token_with_text(tree, t, t->kind, "", 0);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = replace_token_with_text(
                  tree, &tree->base_tokens->tokens[k - 1],
                  tree->base_tokens->tokens[k - 1].kind, "", 0);
              if (rc != CDD_C_SUCCESS)
                return rc;
            } else if (!has_body) {
              rc = c_low_replace_span(tree, i, k, "");
              if (rc != CDD_C_SUCCESS)
                return rc;
              i = k;
              continue;
            }
          } else if (num_typedefs < CDD_MAX_SEEN_TDS) {
            seen_td_branch[num_typedefs] = cur_branch;
            CDD_SNPRINTF(seen_typedefs[num_typedefs++],
                         sizeof(seen_typedefs[0]), "%s", td_nm);
          }
        }
      }
    }

    /* C99 file-scope `inline` function definition:
       - If `static`, `extern`, or a storage-class macro (`STATIC`, `PRIVATE`,
         `LOCAL`) is already present in the declaration specifiers, replace
         `inline` with `__inline` (or `""` on strict ISO C89) WITHOUT adding a
         duplicate `static`!
       - Otherwise emit `static __inline` (unless an external prototype exists
         in `global_scope`, in which case C99 6.7.4p7 requires an external def).
     */
    if ((brace_d == 0 || (brace_d == 1 && extern_c_open)) &&
        ((t->length == 6 && memcmp(t->start, "inline", 6) == 0) ||
         (t->length == 10 && memcmp(t->start, "__inline__", 10) == 0) ||
         (t->length == 8 && memcmp(t->start, "__inline", 8) == 0))) {
      int is_raw_us_inl = (t->length == 8);
      size_t ds = i;
      int has_storage = 0;
      int has_other_inline = 0;
      size_t k = i + 1;
      int pd = 0;
      int saw_params = 0;
      const cdd_token_t *fn_tok = NULL;
      int use_us_inl = (ctx->is_msvc || ctx->config->target_profile ==
                                            CDD_TARGET_PROFILE_WATCOM);
      while (ds > 0) {
        const cdd_token_t *pt = &tree->base_tokens->tokens[ds - 1];
        int is_st = 0;
        int is_inl_m = 0;
        int is_pt_pp = 0;
        if (pt->kind == CDD_TOKEN_SEMICOLON || pt->kind == CDD_TOKEN_RBRACE ||
            pt->kind == CDD_TOKEN_LBRACE)
          break;
        rc = c_low_is_pp_tok(pt, &is_pt_pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_pt_pp) {
          if (pt->kind == CDD_TOKEN_PREPROC_INCLUDE ||
              pt->kind == CDD_TOKEN_PREPROC_DEFINE ||
              pt->kind == CDD_TOKEN_OTHER) {
            break;
          }
          ds--;
          continue;
        }
        rc = c_low_classify_decl_spec_tok(ctx, pt, &is_st, &is_inl_m);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_st)
          has_storage = 1;
        if (is_inl_m)
          has_other_inline = 1;
        ds--;
      }
      while (k < tree->base_tokens->size) {
        const cdd_token_t *kt = &tree->base_tokens->tokens[k];
        if (!saw_params) {
          int is_st = 0;
          int is_inl_m = 0;
          rc = c_low_classify_decl_spec_tok(ctx, kt, &is_st, &is_inl_m);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_st)
            has_storage = 1;
          if (is_inl_m)
            has_other_inline = 1;
        }
        if (kt->kind == CDD_TOKEN_LPAREN) {
          if (!saw_params) {
            int fn_id = 0;
            rc = c_low_is_ident_tok(&tree->base_tokens->tokens[k - 1], &fn_id);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (fn_id)
              fn_tok = &tree->base_tokens->tokens[k - 1];
          }
          pd++;
          saw_params = 1;
        } else if (kt->kind == CDD_TOKEN_RPAREN && pd > 0) {
          pd--;
        } else if (pd == 0 && kt->kind == CDD_TOKEN_SEMICOLON) {
          if (saw_params &&
              (is_raw_us_inl ? (has_other_inline || !use_us_inl)
                             : (has_storage || has_other_inline))) {
            const char *irepl =
                (is_raw_us_inl || has_other_inline || !use_us_inl) ? ""
                                                                   : "__inline";
            rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, irepl,
                                         strlen(irepl));
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          break;
        } else if (pd == 0 && saw_params && kt->kind == CDD_TOKEN_LBRACE) {
          if (is_raw_us_inl || has_storage) {
            if (!is_raw_us_inl || has_other_inline || !use_us_inl) {
              const char *irepl =
                  (is_raw_us_inl || has_other_inline || !use_us_inl)
                      ? ""
                      : "__inline";
              rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, irepl,
                                           strlen(irepl));
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          } else {
            int has_ext_proto = 0;
            const char *srepl = (has_other_inline || !use_us_inl)
                                    ? "static"
                                    : "static __inline";
            if (fn_tok != NULL) {
              const cdd_cst_symbol_t *it;
              for (it = ctx->sem_env->global_scope->symbols; it;
                   it = it->next) {
                if (it->kind == CDD_CST_SYMBOL_FUNCTION &&
                    (it->decl_node == NULL ||
                     it->decl_node->kind != CDD_CST_FUNCTION_DEFINITION) &&
                    strlen(it->name) == fn_tok->length &&
                    memcmp(it->name, fn_tok->start, fn_tok->length) == 0) {
                  has_ext_proto = 1;
                  break;
                }
              }
            }
            rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                         has_ext_proto ? "" : srepl,
                                         has_ext_proto ? 0 : strlen(srepl));
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          break;
        }
        k++;
      }
    }

    /* 1b. Fold file-scope / `static` string-literal logical-OR/AND constant
           expressions (`static const int NEED_OPTIONS = "ab" || 0;` -> `1`)
           before `const` scalar recording */
    if (t->length == 5 && memcmp(t->start, "const", 5) == 0) {
      size_t sk = i + 1;
      size_t seq_i = 0;
      size_t ssemi_i = 0;
      int is_stat_c = (brace_d == 0);
      if (!is_stat_c) {
        size_t bk;
        for (bk = i;; bk--) {
          int eq_st = 0;
          if (tree->base_tokens->tokens[bk - 1].kind == CDD_TOKEN_SEMICOLON ||
              tree->base_tokens->tokens[bk - 1].kind == CDD_TOKEN_LBRACE ||
              tree->base_tokens->tokens[bk - 1].kind == CDD_TOKEN_RBRACE)
            break;
          rc = c_low_tok_eq(&tree->base_tokens->tokens[bk - 1], "static",
                            &eq_st);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (eq_st) {
            is_stat_c = 1;
            break;
          }
        }
      }
      while (is_stat_c && sk < tree->base_tokens->size) {
        const cdd_token_t *kt = &tree->base_tokens->tokens[sk];
        if (kt->kind == CDD_TOKEN_LBRACE || kt->kind == CDD_TOKEN_RBRACE)
          break;
        if (seq_i == 0 && kt->kind == CDD_TOKEN_ASSIGN)
          seq_i = sk;
        else if (seq_i > 0 && kt->kind == CDD_TOKEN_SEMICOLON) {
          ssemi_i = sk;
          break;
        }
        sk++;
      }
      if (seq_i > 0 && ssemi_i > seq_i + 1) {
        rc = c_low_try_fold_str_logic_span(tree, seq_i + 1, ssemi_i);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }

    /* 2. Record scalar `const` integer variables `const <int_ty> X = <expr>;`
     */
    if (t->length == 5 && memcmp(t->start, "const", 5) == 0) {
      size_t k = i + 1;
      size_t eq_i = 0;
      size_t semi_i = 0;
      int has_ptr_or_arr = 0;
      int is_float_ty = 0;
      while (k < tree->base_tokens->size) {
        const cdd_token_t *kt = &tree->base_tokens->tokens[k];
        if (kt->kind == CDD_TOKEN_LBRACE || kt->kind == CDD_TOKEN_RBRACE)
          break;
        if (eq_i == 0) {
          if (kt->kind == CDD_TOKEN_STAR || kt->kind == CDD_TOKEN_LBRACKET ||
              kt->kind == CDD_TOKEN_LPAREN) {
            has_ptr_or_arr = 1;
          }
          if ((kt->length == 5 && memcmp(kt->start, "float", 5) == 0) ||
              (kt->length == 6 && memcmp(kt->start, "double", 6) == 0) ||
              (kt->length == 6 && memcmp(kt->start, "struct", 6) == 0) ||
              (kt->length == 5 && memcmp(kt->start, "union", 5) == 0)) {
            is_float_ty = 1;
          }
          if (kt->kind == CDD_TOKEN_ASSIGN)
            eq_i = k;
        } else if (kt->kind == CDD_TOKEN_SEMICOLON) {
          semi_i = k;
          break;
        }
        k++;
      }
      {
        int lhs_is_id = 0;
        if (!has_ptr_or_arr && !is_float_ty &&
            (eq_i >= i + 3 ||
             (eq_i == i + 2 && i > 0 &&
              (tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_KEYWORD_INT ||
               tree->base_tokens->tokens[i - 1].kind ==
                   CDD_TOKEN_IDENTIFIER))) &&
            semi_i > eq_i + 1) {
          rc = c_low_is_ident_tok(&tree->base_tokens->tokens[eq_i - 1],
                                  &lhs_is_id);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (lhs_is_id && tree->base_tokens->tokens[eq_i - 1].length < 95) {
          int pure_const_rhs = 1;
          size_t rk;
          for (rk = eq_i + 1; rk < semi_i; rk++) {
            const cdd_token_t *rt = &tree->base_tokens->tokens[rk];
            if (rt->kind == CDD_TOKEN_STRING) {
              pure_const_rhs = 0;
              break;
            }
            if (rt->kind == CDD_TOKEN_IDENTIFIER) {
              size_t ci;
              int ok_id = 0;
              {
                static const char *const k_const_kw[] = {
                    "sizeof", "uint64_t", "uint32_t", "size_t",
                    "int",    "long",     "unsigned"};
                size_t kw_i;
                for (kw_i = 0;
                     kw_i < sizeof(k_const_kw) / sizeof(k_const_kw[0]);
                     kw_i++) {
                  size_t kl = strlen(k_const_kw[kw_i]);
                  if (rt->length == kl &&
                      memcmp(rt->start, k_const_kw[kw_i], kl) == 0) {
                    ok_id = 1;
                    break;
                  }
                }
              }
              if (rk + 1 < semi_i &&
                  tree->base_tokens->tokens[rk + 1].kind == CDD_TOKEN_LPAREN) {
                int eq_sz = 0;
                rc = c_low_tok_eq(rt, "sizeof", &eq_sz);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (!eq_sz) {
                  pure_const_rhs = 0;
                  break;
                }
              }
              for (ci = 0; !ok_id && ci < num_cints; ci++) {
                int eq_ci = 0;
                rc = c_low_tok_eq(rt, cints[ci].name, &eq_ci);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (eq_ci) {
                  const char *pe = NULL;
                  rc = cdd_pool_string_safe(tree, cints[ci].expr, &pe);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = replace_token_with_text(
                      tree, &tree->base_tokens->tokens[rk], CDD_TOKEN_NUMBER,
                      pe, strlen(pe));
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  ok_id = 1;
                }
              }
              if (!ok_id && rt->length < 96) {
                char enm[96];
                cdd_cst_symbol_t *es = NULL;
                memcpy(enm, rt->start, rt->length);
                enm[rt->length] = '\0';
                rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, enm,
                                            CDD_CST_SYMBOL_ENUM_CONSTANT, &es);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (es != NULL)
                  ok_id = 1;
              }
              if (!ok_id) {
                pure_const_rhs = 0;
                break;
              }
            }
          }
          if (pure_const_rhs && num_cints < CDD_MAX_FOLD_CINTS) {
            char raw_e[160];
            size_t nz_cnt = 0;
            int single_num = 0;
            size_t nk;
            for (nk = eq_i + 1; nk < semi_i; nk++) {
              if (tree->base_tokens->tokens[nk].length > 0) {
                nz_cnt++;
                if (nz_cnt == 1 &&
                    tree->base_tokens->tokens[nk].kind == CDD_TOKEN_NUMBER) {
                  single_num = 1;
                } else {
                  single_num = 0;
                }
              }
            }
            memcpy(cints[num_cints].name,
                   tree->base_tokens->tokens[eq_i - 1].start,
                   tree->base_tokens->tokens[eq_i - 1].length);
            cints[num_cints].name[tree->base_tokens->tokens[eq_i - 1].length] =
                '\0';
            rc = c_low_slice_text(tree->base_tokens->tokens, eq_i + 1, semi_i,
                                  raw_e, sizeof(raw_e));
            if (rc != CDD_C_SUCCESS)
              return rc;
            CDD_SNPRINTF(cints[num_cints].expr, sizeof(cints[0].expr),
                         single_num ? "%s" : "(%s)", raw_e);
            cints[num_cints].depth = brace_d;
            num_cints++;
          }
        }
      }
    }

    if (t->kind == CDD_TOKEN_ASSIGN) {
      size_t bk = i;
      int saw_static = (brace_d == 0);
      if (!saw_static) {
        for (;; bk--) {
          int eq_st = 0;
          if (tree->base_tokens->tokens[bk - 1].kind == CDD_TOKEN_SEMICOLON ||
              tree->base_tokens->tokens[bk - 1].kind == CDD_TOKEN_LBRACE ||
              tree->base_tokens->tokens[bk - 1].kind == CDD_TOKEN_RBRACE)
            break;
          rc = c_low_tok_eq(&tree->base_tokens->tokens[bk - 1], "static",
                            &eq_st);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (eq_st) {
            saw_static = 1;
            break;
          }
        }
      }
      if (saw_static) {
        size_t sk = i + 1;
        in_static_init = 1;
        while (sk < tree->base_tokens->size &&
               tree->base_tokens->tokens[sk].kind != CDD_TOKEN_SEMICOLON &&
               tree->base_tokens->tokens[sk].kind != CDD_TOKEN_LBRACE &&
               tree->base_tokens->tokens[sk].kind != CDD_TOKEN_RBRACE) {
          sk++;
        }
        if (sk > i + 1 && sk < tree->base_tokens->size &&
            tree->base_tokens->tokens[sk].kind == CDD_TOKEN_SEMICOLON) {
          rc = c_low_try_fold_str_logic_span(tree, i + 1, sk);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }

    /* Fold recorded `const` integers inside `case ...:`, `[...]`, or static
       initializers */
    if (num_cints > 0) {
      int is_case_t = 0;
      rc = c_low_tok_eq(t, "case", &is_case_t);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_case_t) {
        size_t ck = i + 1;
        size_t col = i + 1;
        while (col < tree->base_tokens->size &&
               tree->base_tokens->tokens[col].kind != CDD_TOKEN_COLON &&
               tree->base_tokens->tokens[col].kind != CDD_TOKEN_SEMICOLON &&
               tree->base_tokens->tokens[col].kind != CDD_TOKEN_RBRACE) {
          col++;
        }
        if (col < tree->base_tokens->size &&
            tree->base_tokens->tokens[col].kind == CDD_TOKEN_COLON) {
          for (; ck < col; ck++) {
            cdd_token_t *ct = &tree->base_tokens->tokens[ck];
            int ct_id = 0;
            rc = c_low_is_ident_tok(ct, &ct_id);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (ct_id &&
                tree->base_tokens->tokens[ck - 1].kind != CDD_TOKEN_DOT &&
                tree->base_tokens->tokens[ck - 1].kind != CDD_TOKEN_ARROW) {
              size_t ci;
              for (ci = num_cints; ci-- > 0;) {
                int eq_ci = 0;
                rc = c_low_tok_eq(ct, cints[ci].name, &eq_ci);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (eq_ci) {
                  const char *pe = NULL;
                  rc = cdd_pool_string_safe(tree, cints[ci].expr, &pe);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = replace_token_with_text(tree, ct, CDD_TOKEN_NUMBER, pe,
                                               strlen(pe));
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  break;
                }
              }
            }
          }
        }
      }
    }
    if (num_cints > 0 && in_static_init && t->kind == CDD_TOKEN_IDENTIFIER &&
        !(tree->base_tokens->tokens[i - 1].length == 1 &&
          tree->base_tokens->tokens[i - 1].start[0] == '&')) {
      size_t ci;
      for (ci = num_cints; ci-- > 0;) {
        int eq_ci = 0;
        rc = c_low_tok_eq(t, cints[ci].name, &eq_ci);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (eq_ci) {
          const char *pe = NULL;
          rc = cdd_pool_string_safe(tree, cints[ci].expr, &pe);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, t, CDD_TOKEN_NUMBER, pe,
                                       strlen(pe));
          if (rc != CDD_C_SUCCESS)
            return rc;
          break;
        }
      }
    }
    if (num_cints > 0 && t->kind == CDD_TOKEN_LBRACKET) {
      size_t rb = i + 1;
      int bd = 1;
      size_t bk;
      while (rb < tree->base_tokens->size) {
        if (tree->base_tokens->tokens[rb].kind == CDD_TOKEN_LBRACKET)
          bd++;
        else if (tree->base_tokens->tokens[rb].kind == CDD_TOKEN_RBRACKET) {
          bd--;
          if (bd == 0)
            break;
        }
        rb++;
      }
      /* Only fold inside declaration `[bound]` (followed by `;`, `=`, `[`, `,`,
         `)`) */
      if (rb + 1 < tree->base_tokens->size &&
          (tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_SEMICOLON ||
           tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_ASSIGN ||
           tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_LBRACKET ||
           tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_COMMA ||
           tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_RPAREN)) {
        for (bk = i + 1; bk < rb; bk++) {
          cdd_token_t *bt = &tree->base_tokens->tokens[bk];
          if (bt->kind == CDD_TOKEN_IDENTIFIER) {
            size_t ci;
            for (ci = num_cints; ci-- > 0;) {
              if (strlen(cints[ci].name) == bt->length &&
                  memcmp(cints[ci].name, bt->start, bt->length) == 0) {
                const char *pe = NULL;
                rc = cdd_pool_string_safe(tree, cints[ci].expr, &pe);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = replace_token_with_text(tree, bt, CDD_TOKEN_NUMBER, pe,
                                             strlen(pe));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                break;
              }
            }
          }
        }
      }
    }

    /* 2c. File-scope `= (struct T){ ... };` -> `= { ... };` (avoids MSVC C2099
           on C11 static initializers like FreeBSD `diffreg_new.c`) */
    if (brace_d == 0 && t->kind == CDD_TOKEN_ASSIGN &&
        i + 4 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      size_t rp_cl = i + 2;
      int pd_cl = 1;
      int has_br_cl = 0;
      while (rp_cl < tree->base_tokens->size) {
        enum cdd_token_kind_t ck = tree->base_tokens->tokens[rp_cl].kind;
        if (ck == CDD_TOKEN_LPAREN)
          pd_cl++;
        else if (ck == CDD_TOKEN_RPAREN) {
          pd_cl--;
          if (pd_cl == 0)
            break;
        } else if (ck == CDD_TOKEN_LBRACKET) {
          has_br_cl = 1;
        }
        rp_cl++;
      }
      if (!has_br_cl && rp_cl + 1 < tree->base_tokens->size &&
          tree->base_tokens->tokens[rp_cl + 1].kind == CDD_TOKEN_LBRACE) {
        size_t rb_cl = rp_cl + 2;
        int bd_cl = 1;
        for (;;) {
          if (tree->base_tokens->tokens[rb_cl].kind == CDD_TOKEN_LBRACE)
            bd_cl++;
          else if (tree->base_tokens->tokens[rb_cl].kind == CDD_TOKEN_RBRACE) {
            bd_cl--;
            if (bd_cl == 0)
              break;
          }
          rb_cl++;
        }
        if (tree->base_tokens->tokens[rb_cl + 1].kind == CDD_TOKEN_SEMICOLON) {
          rc = c_low_replace_span(tree, i + 1, rp_cl, "");
          if (rc != CDD_C_SUCCESS)
            return rc;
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
 * @brief Checks whether `ctx->tree` or `ctx->sem_env` mentions `_Bool`,
 * `bool`, `true`, or `false` anywhere (avoiding unnecessary passes on TUs
 * without boolean constructs).
 *
 * @param[in] ctx Lowering context.
 * @param[out] out_has Set to 1 if boolean constructs may be present.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
c_low_tu_mentions_bool(const struct c_lowering_ctx_t *ctx, int *out_has) {
  const cdd_token_t *toks = ctx->tree->base_tokens->tokens;
  size_t n = ctx->tree->base_tokens->size;
  size_t i;
  const cdd_cst_symbol_t *sym;
  *out_has = 0;
  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    if (t->kind == CDD_TOKEN_IDENTIFIER &&
        ((t->length == 5 && ((int)(memcmp(t->start, "_Bool", 5) == 0) |
                             (int)(memcmp(t->start, "false", 5) == 0))) ||
         (t->length == 4 && ((int)(memcmp(t->start, "bool", 4) == 0) |
                             (int)(memcmp(t->start, "true", 4) == 0))))) {
      *out_has = 1;
      break;
    }
  }
  for (sym = ctx->sem_env->global_scope->symbols; !*out_has && sym;
       sym = sym->next) {
    const cdd_cst_field_info_t *fi;
    if ((int)(strstr(sym->type_str, "_Bool") != NULL) |
        (int)(strstr(sym->type_str, "bool") != NULL)) {
      *out_has = 1;
      break;
    }
    for (fi = sym->fields; fi; fi = fi->next) {
      if ((int)(strstr(fi->type_str, "_Bool") != NULL) |
          (int)(strstr(fi->type_str, "bool") != NULL)) {
        *out_has = 1;
        break;
      }
    }
  }
#ifdef CDD_BUILD_TESTS
  if (*out_has && g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether canonical C type string `type_str` resolves to scalar
 * `_Bool` or `bool` (including `typedef` aliases to `_Bool`/`bool`).
 *
 * @param[in] sc Active non-NULL lexical scope.
 * @param[in] type_str Candidate C type string.
 * @param[out] out_is_bool Set to 1 if scalar `_Bool` or `bool`, 0 otherwise.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_is_bool_type_str(
    const cdd_cst_scope_t *sc, const char *type_str, int *out_is_bool) {
  static const char *const k_quals[] = {
      "const ",  "volatile ", "static ",     "extern ",   "register ",  "auto ",
      "inline ", "__inline ", "__inline__ ", "restrict ", "__restrict "};
  char cur[160];
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_bool = 0;
  CDD_SNPRINTF(cur, sizeof(cur), "%s", type_str);
  for (;;) {
    int stripped = 1;
    cdd_cst_symbol_t *td = NULL;
    while (stripped) {
      size_t qi;
      stripped = 0;
      for (qi = 0; qi < sizeof(k_quals) / sizeof(k_quals[0]); qi++) {
        size_t ql = strlen(k_quals[qi]);
        if (strncmp(cur, k_quals[qi], ql) == 0) {
          memmove(cur, cur + ql, strlen(cur + ql) + 1);
          stripped = 1;
          break;
        }
      }
    }
    if (strpbrk(cur, "*[(") != NULL)
      return CDD_C_SUCCESS;
    if ((int)(strcmp(cur, "_Bool") == 0) | (int)(strcmp(cur, "bool") == 0)) {
      *out_is_bool = 1;
      return CDD_C_SUCCESS;
    }
    rc = c_low_opt_scope_lookup(sc, cur, CDD_CST_SYMBOL_TYPEDEF, &td);
    if (rc != CDD_C_SUCCESS || td == NULL)
      return rc;
    CDD_SNPRINTF(cur, sizeof(cur), "%s", td->type_str);
  }
}

/**
 * @brief Checks whether `type_str` is a 1D array of `_Bool` or `bool` elements
 * (`_Bool[N]`, `bool[]`, `my_bool_t[4]`).
 *
 * @param[in] sc Active lexical scope.
 * @param[in] type_str Candidate array C type string.
 * @param[in] arr_dims Number of `[...]` subscripts on the declarator.
 * @param[out] out_is_barr Set to 1 if 1D array of `_Bool`/`bool`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_is_bool_array_type_str(const cdd_cst_scope_t *sc, const char *type_str,
                             int arr_dims, int *out_is_barr) {
  const char *sep;
  char elem_ty[160];
  size_t plen;
  *out_is_barr = 0;
  if (arr_dims > 1)
    return CDD_C_SUCCESS;
  sep = strchr(type_str, '[');
  if (sep == NULL) {
    if (arr_dims != 1)
      return CDD_C_SUCCESS;
    sep = strchr(type_str, '*');
    if (strchr(sep + 1, '*') != NULL)
      return CDD_C_SUCCESS;
  }
  plen = (size_t)(sep - type_str);
  plen -= (size_t)(type_str[plen - 1] == ' ');
  memcpy(elem_ty, type_str, plen);
  elem_ty[plen] = '\0';
  return c_low_is_bool_type_str(sc, elem_ty, out_is_barr);
}

/**
 * @brief Determines whether rvalue expression `toks[s..e_excl)` is already
 * boolean (`0`, `1`, `true`, `false`, relational/equality/logical expression,
 * `_Bool`/`bool`-typed value, or non-pointer scalar on `MSVC_MODERN`) and
 * therefore must NOT be wrapped in `((expr) != 0)`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] sc Active lexical scope.
 * @param[in] toks Base token array (`s < e_excl`, trimmed non-empty ends).
 * @param[in] s Inclusive start token index.
 * @param[in] e_excl Exclusive end token index.
 * @param[out] out_skip Set to 1 to skip `!= 0` wrapping, 0 to normalize.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_expr_is_already_boolean(
    const struct c_lowering_ctx_t *ctx, const cdd_cst_scope_t *sc,
    const cdd_token_t *toks, size_t s, size_t e_excl, int *out_skip) {
  size_t k;
  int pd = 0;
  size_t last_comma = e_excl;
  size_t q_pos = e_excl;
  size_t col_pos = e_excl;
  int qd = 0;
  int has_assign = 0;
  int has_and_or = 0;
  int has_bit_op = 0;
  int has_rel_eq = 0;
  int has_arith_shift = 0;
  char ev_ty[160];
  int is_tn = 0;
  int ev_bool = 0;
  cdd_c_error_t rc;

  *out_skip = 1;
  rc = c_low_next_nz(toks, s, e_excl, &s);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_prev_nz(toks, e_excl, &e_excl);
  if (rc != CDD_C_SUCCESS)
    return rc;

  while (s + 1 < e_excl && toks[s].kind == CDD_TOKEN_LPAREN &&
         toks[e_excl - 1].kind == CDD_TOKEN_RPAREN) {
    size_t mrp = 0;
    rc = c_low_find_matching_delim(toks, s, e_excl, &mrp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (mrp != e_excl - 1)
      break;
    rc = c_low_next_nz(toks, s + 1, e_excl - 1, &s);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_prev_nz(toks, e_excl - 1, &e_excl);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  if (s + 1 == e_excl) {
    const cdd_token_t *st = &toks[s];
    if (st->kind == CDD_TOKEN_NUMBER) {
      if (memchr(st->start, '.', st->length) == NULL) {
        char nb[32];
        char *ep = NULL;
        unsigned long uv;
        size_t cl = st->length < 31 ? st->length : 31;
        memcpy(nb, st->start, cl);
        nb[cl] = '\0';
        uv = strtoul(nb, &ep, 0);
        if ((int)(uv <= 1UL) & (int)(*ep != 'e') & (int)(*ep != 'E') &
            (int)(*ep != '\''))
          return CDD_C_SUCCESS;
      }
    } else if ((st->length == 4 && memcmp(st->start, "true", 4) == 0) ||
               (st->length == 5 && memcmp(st->start, "false", 5) == 0)) {
      return CDD_C_SUCCESS;
    }
  }

  for (k = s; k < e_excl; k++) {
    const cdd_token_t *tk = &toks[k];
    enum cdd_token_kind_t kind = tk->kind;
    int dlt = C_LOW_TOK_NEST_DELTA(kind);
    char ch;
    int adj;
    char nch;
    if (dlt != 0) {
      pd += dlt;
      continue;
    }
    if ((int)(pd > 0) | (int)(tk->length == 0))
      continue;
    ch = (char)tk->start[0];
    adj = (k + 1 < e_excl && tk->offset + tk->length == toks[k + 1].offset);
    nch = adj ? (char)toks[k + 1].start[0] : '\0';
    if (kind == CDD_TOKEN_COMMA) {
      last_comma = k;
    } else if (ch == '?') {
      if ((int)(qd == 0) & (int)(q_pos == e_excl))
        q_pos = k;
      qd++;
    } else if ((int)(kind == CDD_TOKEN_COLON) & (int)(qd > 0)) {
      qd--;
      if ((int)(qd == 0) & (int)(col_pos == e_excl))
        col_pos = k;
    } else if (qd == 0) {
      if ((int)(kind == CDD_TOKEN_ASSIGN) |
          (int)((nch == '=') && strchr("+-*/%&^|", ch) != NULL)) {
        has_assign = 1;
        k += (size_t)(nch == '=');
      } else if ((int)(nch == ch) & ((int)(ch == '&') | (int)(ch == '|'))) {
        has_and_or = 1;
        k++;
      } else if ((int)(kind == CDD_TOKEN_EQ) | (int)(kind == CDD_TOKEN_NEQ)) {
        has_rel_eq = 1;
      } else if ((int)(kind == CDD_TOKEN_LT) | (int)(kind == CDD_TOKEN_GT)) {
        if (nch == ch) {
          int sh_eq = (toks[k + 2].kind == CDD_TOKEN_ASSIGN);
          if (sh_eq)
            has_assign = 1;
          else
            has_arith_shift = 1;
          k += 1u + (size_t)sh_eq;
        } else {
          has_rel_eq = 1;
          k += (size_t)(nch == '=');
        }
      } else if ((int)(nch == ch) & ((int)(ch == '+') | (int)(ch == '-'))) {
        k++;
      } else if ((int)(ch == '^') | (int)(ch == '|')) {
        has_bit_op = 1;
      } else if (k > s && strchr("&+-*/%", ch) != NULL) {
        size_t pk = 0;
        enum cdd_token_kind_t pkk;
        int is_opnd;
        rc = c_low_prev_nz(toks, k, &pk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        pkk = toks[pk - 1].kind;
        is_opnd =
            ((int)(pkk == CDD_TOKEN_IDENTIFIER) |
             (int)(pkk == CDD_TOKEN_NUMBER) | (int)(pkk == CDD_TOKEN_CHAR) |
             (int)(pkk == CDD_TOKEN_STRING) | (int)(pkk == CDD_TOKEN_RPAREN) |
             (int)(pkk == CDD_TOKEN_RBRACKET));
        if (is_opnd) {
          if (ch == '&')
            has_bit_op = 1;
          else
            has_arith_shift = 1;
        }
      }
    }
  }

  if (last_comma < e_excl) {
    return c_low_expr_is_already_boolean(ctx, sc, toks, last_comma + 1, e_excl,
                                         out_skip);
  }
  if (col_pos < e_excl) {
    int sk_l = 0, sk_r = 0;
    rc =
        c_low_expr_is_already_boolean(ctx, sc, toks, q_pos + 1, col_pos, &sk_l);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_expr_is_already_boolean(ctx, sc, toks, col_pos + 1, e_excl,
                                       &sk_r);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_skip = (sk_l & sk_r);
    return CDD_C_SUCCESS;
  }
  if (!has_assign) {
    if (has_and_or || (!has_bit_op && has_rel_eq))
      return CDD_C_SUCCESS;
    if (toks[s].start[0] == '!' && !(has_bit_op | has_rel_eq | has_arith_shift))
      return CDD_C_SUCCESS;
  }

  rc = cdd_cst_eval_tokens_type(ctx->sem_env, sc, &toks[s], e_excl - s,
                                CDD_CST_TYPE_MODE_RVALUE, ev_ty, sizeof(ev_ty),
                                &is_tn);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_is_bool_type_str(sc, ev_ty, &ev_bool);
  if (rc != CDD_C_SUCCESS || ev_bool)
    return rc;
  if (!ctx->is_legacy_c89 && strchr(ev_ty, '*') == NULL)
    return CDD_C_SUCCESS;

  *out_skip = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Wraps non-boolean rvalue span `toks[s..e_excl)` in `((<expr>) != 0)`.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] sc Active lexical scope.
 * @param[in] s Inclusive start token index.
 * @param[in] e_excl Exclusive end token index.
 * @param[in,out] io_mutated Set to 1 if `toks[s..e_excl)` was rewritten.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_normalize_bool_span(
    struct c_lowering_ctx_t *ctx, const cdd_cst_scope_t *sc, size_t s,
    size_t e_excl, int *io_mutated) {
  const cdd_token_t *toks = ctx->tree->base_tokens->tokens;
  int skip = 1;
  char *raw = NULL;
  struct c_low_strbuf_t sb;
  cdd_c_error_t rc;

  rc = c_low_next_nz(toks, s, e_excl, &s);
  if (rc != CDD_C_SUCCESS || s >= e_excl)
    return rc;
  rc = c_low_prev_nz(toks, e_excl, &e_excl);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_expr_is_already_boolean(ctx, sc, toks, s, e_excl, &skip);
  if (rc != CDD_C_SUCCESS || skip)
    return rc;

  rc = c_low_slice_text_dup(toks, s, e_excl, &raw);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memset(&sb, 0, sizeof(sb));
  rc = c_low_sb_append_n(&sb, 3, "((", raw, ") != 0)");
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(raw);
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  C_CDD_FREE(raw);
  rc = c_low_replace_span(ctx->tree, s, e_excl - 1, sb.data);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS)
    return rc;
  *io_mutated = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans forward from `start` to find the exclusive end of a single
 * comma-separated argument or initializer item inside `( ... )` or `{ ... }`.
 *
 * @param[in] toks Base token array.
 * @param[in] start Inclusive item start index.
 * @param[in] limit Exclusive closing `)` or `}` index.
 * @param[out] out_end Exclusive end index (at `,` or `limit`).
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_scan_comma_item(const cdd_token_t *toks,
                                                      size_t start,
                                                      size_t limit,
                                                      size_t *out_end) {
  size_t k = start;
  int d = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (k < limit) {
    enum cdd_token_kind_t tk = toks[k].kind;
    d += C_LOW_TOK_NEST_DELTA(tk);
    if (d == 0 && tk == CDD_TOKEN_COMMA)
      break;
    k++;
  }
  *out_end = k;
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans the unary cast-expression operand `toks[start..out_end)` of an
 * explicit `(_Bool)` / `(bool)` cast, respecting C unary/postfix precedence.
 *
 * @param[in] ctx Lowering context.
 * @param[in] sc Active lexical scope.
 * @param[in] toks Base token array.
 * @param[in] limit Exclusive token bound.
 * @param[in] start First token after closing `)` of `(bool)`.
 * @param[out] out_end Exclusive end token index of the cast operand.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_scan_cast_operand_end(
    const struct c_lowering_ctx_t *ctx, const cdd_cst_scope_t *sc,
    const cdd_token_t *toks, size_t limit, size_t start, size_t *out_end) {
  size_t k = start;
  cdd_c_error_t rc;
  *out_end = start;
  for (;;) {
    int is_sz = 0;
    enum cdd_token_kind_t kk;
    rc = c_low_next_nz(toks, k, limit, &k);
    if (rc != CDD_C_SUCCESS || k >= limit)
      return rc;
    kk = toks[k].kind;
    if (toks[k].length == 1 &&
        strchr("+-~*!&", (char)toks[k].start[0]) != NULL) {
      k++;
      continue;
    }
    rc = c_low_tok_eq(&toks[k], "sizeof", &is_sz);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_sz) {
      k++;
      continue;
    }
    if (kk == CDD_TOKEN_LPAREN) {
      size_t rp = 0;
      char cty[128];
      int is_tn = 0;
      rc = c_low_find_matching_delim(toks, k, limit, &rp);
      if (rc != CDD_C_SUCCESS || rp >= limit)
        return rc;
      if (rp == k + 1)
        return CDD_C_SUCCESS;
      rc = cdd_cst_eval_tokens_type(ctx->sem_env, sc, &toks[k + 1],
                                    rp - (k + 1), CDD_CST_TYPE_MODE_EXACT, cty,
                                    sizeof(cty), &is_tn);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_tn) {
        if (rp + 1 < limit && toks[rp + 1].kind == CDD_TOKEN_LBRACE) {
          size_t rb = 0;
          rc = c_low_find_matching_rbrace(toks, rp + 1, limit, &rb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          k = rb + 1;
          break;
        }
        k = rp + 1;
        continue;
      }
      k = rp + 1;
      break;
    }
    k += (size_t)((int)(kk == CDD_TOKEN_IDENTIFIER) |
                  (int)(kk == CDD_TOKEN_NUMBER) | (int)(kk == CDD_TOKEN_CHAR) |
                  (int)(kk == CDD_TOKEN_STRING));
    break;
  }

  for (;;) {
    size_t nx = 0;
    enum cdd_token_kind_t nk;
    rc = c_low_next_nz(toks, k, limit, &nx);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (nx >= limit)
      break;
    nk = toks[nx].kind;
    if ((int)(nk == CDD_TOKEN_LPAREN) | (int)(nk == CDD_TOKEN_LBRACKET)) {
      size_t md = 0;
      rc = c_low_find_matching_delim(toks, nx, limit, &md);
      if (rc != CDD_C_SUCCESS)
        return rc;
      k = md + 1;
      continue;
    }
    if (((int)(nk == CDD_TOKEN_DOT) | (int)(nk == CDD_TOKEN_ARROW)) &&
        nx + 1 < limit && toks[nx + 1].kind == CDD_TOKEN_IDENTIFIER) {
      k = nx + 2;
      continue;
    }
    if (((int)(nk == CDD_TOKEN_PLUS) | (int)(nk == CDD_TOKEN_MINUS)) &&
        nx + 1 < limit &&
        toks[nx].offset + toks[nx].length == toks[nx + 1].offset &&
        toks[nx].start[0] == toks[nx + 1].start[0]) {
      k = nx + 2;
      continue;
    }
    break;
  }
  *out_end = k;
  return CDD_C_SUCCESS;
}

/**
 * @brief Normalizes `_Bool` / `bool` member and element initializers inside an
 * aggregate or `bool[]` brace initializer `toks[lb..rb]`.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] sc Active lexical scope.
 * @param[in] init_ty Target struct/union or array C type string.
 * @param[in] arr_dims Number of `[...]` subscripts on the declarator.
 * @param[in] lb Opening `{` index.
 * @param[in] rb Matching `}` index.
 * @param[in,out] io_mutated Set to 1 if any member initializer was rewritten.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_norm_bool_brace_init(
    struct c_lowering_ctx_t *ctx, const cdd_cst_scope_t *sc,
    const char *init_ty, int arr_dims, size_t lb, size_t rb, int *io_mutated) {
  const cdd_token_t *toks = ctx->tree->base_tokens->tokens;
  int is_barr = 0;
  cdd_cst_symbol_t *agg_sym = NULL;
  int is_u = 0;
  size_t ek = lb + 1;
  cdd_c_error_t rc;

  rc = c_low_is_bool_array_type_str(sc, init_ty, arr_dims, &is_barr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_barr) {
    while (ek < rb) {
      size_t ee = 0, vs = 0;
      rc = c_low_scan_comma_item(toks, ek, rb, &ee);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_next_nz(toks, ek, ee, &vs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (vs < ee && toks[vs].kind == CDD_TOKEN_LBRACKET) {
        size_t rbk = 0;
        rc = c_low_find_matching_delim(toks, vs, ee, &rbk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_next_nz(toks, rbk + 1, ee, &vs);
        if (rc != CDD_C_SUCCESS)
          return rc;
        vs += (size_t)(vs < ee && toks[vs].kind == CDD_TOKEN_ASSIGN);
      }
      rc = c_low_normalize_bool_span(ctx, sc, vs, ee, io_mutated);
      if (rc != CDD_C_SUCCESS)
        return rc;
      ek = (ee < rb) ? (ee + 1) : ee;
    }
    return CDD_C_SUCCESS;
  }

  rc = c_low_lookup_agg_sym(ctx, init_ty, &agg_sym, &is_u);
  if (rc != CDD_C_SUCCESS || !agg_sym || !agg_sym->fields)
    return rc;

  {
    const cdd_cst_field_info_t *cur_fi = agg_sym->fields;
    while (ek < rb) {
      size_t ee = 0, vs = 0;
      const cdd_cst_field_info_t *use_fi = NULL;
      rc = c_low_scan_comma_item(toks, ek, rb, &ee);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_next_nz(toks, ek, ee, &vs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (vs < ee && toks[vs].kind == CDD_TOKEN_DOT && vs + 2 < ee &&
          toks[vs + 1].kind == CDD_TOKEN_IDENTIFIER) {
        const cdd_cst_field_info_t *it;
        for (it = agg_sym->fields; it; it = it->next) {
          int eq_f = 0;
          rc = c_low_tok_eq(&toks[vs + 1], it->name, &eq_f);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (eq_f) {
            use_fi = it;
            cur_fi = is_u ? NULL : it->next;
            break;
          }
        }
        while (vs < ee && toks[vs].kind != CDD_TOKEN_ASSIGN)
          vs++;
        vs += (size_t)(vs < ee);
      } else if (vs < ee) {
        use_fi = cur_fi;
        if (cur_fi)
          cur_fi = is_u ? NULL : cur_fi->next;
      }
      rc = c_low_next_nz(toks, vs, ee, &vs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (use_fi && vs < ee) {
        if (toks[vs].kind == CDD_TOKEN_LBRACE) {
          size_t srb = 0;
          rc = c_low_find_matching_rbrace(toks, vs, ee, &srb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_norm_bool_brace_init(ctx, sc, use_fi->type_str, 0, vs, srb,
                                          io_mutated);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          int f_bool = 0;
          rc = c_low_is_bool_type_str(sc, use_fi->type_str, &f_bool);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (f_bool) {
            rc = c_low_normalize_bool_span(ctx, sc, vs, ee, io_mutated);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
      ek = (ee < rb) ? (ee + 1) : ee;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Performs one pass of `_Bool` / `bool` pointer and wide-scalar
 * `((expr) != 0)` normalization across variable initializers, assignments,
 * `return expr;`, explicit `(_Bool)`/`(bool)` casts, `bool`-typed function
 * arguments, and struct/`bool[]` initializers.
 *
 * @param[in,out] ctx Lowering context.
 * @param[out] out_mutated Set to 1 if any rvalue was normalized.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_lower_bool_conversions_once(struct c_lowering_ctx_t *ctx, int *out_mutated) {
  static const char *const k_sz_ops[] = {"sizeof", "_Alignof", "__alignof",
                                         "__alignof__"};
  cdd_cst_tree_t *tree = ctx->tree;
  const cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  size_t i;
  int brace_d = 0;
  int init_stack[32];
  int saw_eq_top = 0;
  int cur_fn_bool = 0;
  cdd_c_error_t rc;

  *out_mutated = 0;
  memset(init_stack, 0, sizeof(init_stack));

  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    int is_pp = 0;
    const cdd_cst_scope_t *sc = ctx->sem_env->global_scope;

    if (t->length == 0)
      continue;
    rc = c_low_is_pp_tok(t, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp)
      continue;

    if (brace_d == 0) {
      if (t->kind == CDD_TOKEN_ASSIGN)
        saw_eq_top = 1;
      else if (t->kind == CDD_TOKEN_SEMICOLON)
        saw_eq_top = 0;
    }

    if (t->kind == CDD_TOKEN_LBRACE) {
      int is_init = (brace_d > 0 && init_stack[(brace_d - 1) & 31]);
      int arr_dims = 0;
      size_t pk = 0;
      char init_ty[160];
      init_ty[0] = '\0';
      rc = c_low_prev_nz(toks, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if ((int)(!is_init) & (int)(pk > 0)) {
        enum cdd_token_kind_t pkk = toks[pk - 1].kind;
        rc = c_low_scope_at_tok(ctx, sc, i, &sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (pkk == CDD_TOKEN_ASSIGN) {
          size_t vk = 0;
          is_init = 1;
          rc = c_low_prev_nz(toks, pk - 1, &vk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          while (vk > 0 && toks[vk - 1].kind == CDD_TOKEN_RBRACKET) {
            size_t lbk = vk - 1;
            int bd_k = 1;
            arr_dims++;
            while (bd_k > 0) {
              lbk--;
              bd_k -= C_LOW_TOK_NEST_DELTA(toks[lbk].kind);
            }
            rc = c_low_prev_nz(toks, lbk, &vk);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (vk > 0 && ((int)(toks[vk - 1].kind == CDD_TOKEN_IDENTIFIER) &
                         (int)(toks[vk - 1].length < 127))) {
            char vnm[128];
            cdd_cst_symbol_t *vsym = NULL;
            memcpy(vnm, toks[vk - 1].start, toks[vk - 1].length);
            vnm[toks[vk - 1].length] = '\0';
            rc =
                c_low_opt_scope_lookup(sc, vnm, CDD_CST_SYMBOL_VARIABLE, &vsym);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (vsym) {
              CDD_SNPRINTF(init_ty, sizeof(init_ty), "%s", vsym->type_str);
            }
          }
        } else if (pkk == CDD_TOKEN_RPAREN) {
          size_t lp_k = pk - 1;
          int pd_c = 1;
          while (lp_k > 0 && pd_c > 0) {
            lp_k--;
            pd_c -= C_LOW_TOK_NEST_DELTA(toks[lp_k].kind);
          }
          if (brace_d == 0 && !saw_eq_top) {
            size_t fpk = 0;
            cur_fn_bool = 0;
            rc = c_low_prev_nz(toks, lp_k, &fpk);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (fpk > 0 && ((int)(toks[fpk - 1].kind == CDD_TOKEN_IDENTIFIER) &
                            (int)(toks[fpk - 1].length < 127))) {
              char fnm[128];
              cdd_cst_symbol_t *fsym = NULL;
              memcpy(fnm, toks[fpk - 1].start, toks[fpk - 1].length);
              fnm[toks[fpk - 1].length] = '\0';
              rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, fnm,
                                          CDD_CST_SYMBOL_FUNCTION, &fsym);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (fsym) {
                rc = c_low_is_bool_type_str(ctx->sem_env->global_scope,
                                            fsym->type_str, &cur_fn_bool);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
          } else if (pk - 1 > lp_k + 1) {
            int is_tn = 0;
            rc = cdd_cst_eval_tokens_type(
                ctx->sem_env, sc, &toks[lp_k + 1], (pk - 1) - (lp_k + 1),
                CDD_CST_TYPE_MODE_EXACT, init_ty, sizeof(init_ty), &is_tn);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_tn)
              is_init = 1;
            else
              init_ty[0] = '\0';
          }
        }
      }
      init_stack[brace_d & 31] = is_init;
      if (init_ty[0] != '\0') {
        size_t rb_i = 0;
        rc = c_low_find_matching_rbrace(toks, i, n, &rb_i);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_norm_bool_brace_init(ctx, sc, init_ty, arr_dims, i, rb_i,
                                        out_mutated);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      brace_d++;
      continue;
    }

    if (t->kind == CDD_TOKEN_RBRACE) {
      brace_d -= (brace_d > 0);
      if (brace_d == 0) {
        cur_fn_bool = 0;
        saw_eq_top = 0;
      }
      continue;
    }

    /* Site 1 & 2: Variable initializers and scalar assignments (`=`) */
    if (t->kind == CDD_TOKEN_ASSIGN &&
        !(brace_d > 0 && init_stack[(brace_d - 1) & 31])) {
      size_t nx = 0;
      rc = c_low_next_nz(toks, i + 1, n, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (nx < n && toks[nx].kind != CDD_TOKEN_LBRACE) {
        size_t lhs_s = i;
        int pd_l = 0;
        int lhs_bool = 0;
        rc = c_low_scope_at_tok(ctx, sc, i, &sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        while (lhs_s > 0) {
          enum cdd_token_kind_t pk = toks[lhs_s - 1].kind;
          int dlt = C_LOW_TOK_NEST_DELTA(pk);
          if (dlt > 0 && pd_l == 0)
            break;
          pd_l -= dlt;
          if (dlt == 0 && pd_l == 0 &&
              ((int)(pk == CDD_TOKEN_SEMICOLON) | (int)(pk == CDD_TOKEN_COMMA) |
               (int)(pk == CDD_TOKEN_ASSIGN) | (int)(pk == CDD_TOKEN_COLON) |
               (int)(toks[lhs_s - 1].start[0] == '?'))) {
            break;
          }
          lhs_s--;
        }
        if (lhs_s < i) {
          char lty[160];
          int l_tn = 0;
          size_t eval_s = lhs_s;
          if (lhs_s + 1 < i && toks[i - 1].kind == CDD_TOKEN_IDENTIFIER &&
              !((int)(toks[i - 2].kind == CDD_TOKEN_DOT) |
                (int)(toks[i - 2].kind == CDD_TOKEN_ARROW) |
                (int)(toks[i - 2].kind == CDD_TOKEN_STAR))) {
            eval_s = i - 1;
          }
          rc = cdd_cst_eval_tokens_type(ctx->sem_env, sc, &toks[eval_s],
                                        i - eval_s, CDD_CST_TYPE_MODE_UNQUAL,
                                        lty, sizeof(lty), &l_tn);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!l_tn) {
            rc = c_low_is_bool_type_str(sc, lty, &lhs_bool);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (lhs_bool) {
            size_t rhs_e = nx;
            int pd_r = 0;
            int qd_r = 0;
            while (rhs_e < n) {
              enum cdd_token_kind_t rk = toks[rhs_e].kind;
              int dlt_r = C_LOW_TOK_NEST_DELTA(rk);
              if (dlt_r < 0 && pd_r == 0)
                break;
              pd_r += dlt_r;
              if (dlt_r == 0 && pd_r == 0) {
                if (toks[rhs_e].start[0] == '?') {
                  qd_r++;
                } else if (rk == CDD_TOKEN_COLON) {
                  if (qd_r == 0)
                    break;
                  qd_r--;
                } else if ((int)(rk == CDD_TOKEN_COMMA) |
                           (int)(rk == CDD_TOKEN_SEMICOLON)) {
                  break;
                }
              }
              rhs_e++;
            }
            rc = c_low_normalize_bool_span(ctx, sc, nx, rhs_e, out_mutated);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
      continue;
    }

    /* Site 3: `return expr;` inside `_Bool` / `bool` returning function */
    if (cur_fn_bool && t->kind == CDD_TOKEN_KEYWORD_RETURN) {
      size_t re = i + 1;
      int pd_ret = 0;
      rc = c_low_scope_at_tok(ctx, sc, i, &sc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      while (re < n) {
        enum cdd_token_kind_t rk = toks[re].kind;
        pd_ret += C_LOW_TOK_NEST_DELTA(rk);
        if (pd_ret <= 0 && rk == CDD_TOKEN_SEMICOLON)
          break;
        re++;
      }
      rc = c_low_normalize_bool_span(ctx, sc, i + 1, re, out_mutated);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }

    /* Site 4: Explicit `(_Bool)expr` / `(bool)expr` casts */
    if (((int)(brace_d > 0) | saw_eq_top) && t->kind == CDD_TOKEN_LPAREN) {
      size_t rp = 0;
      size_t pk = 0;
      size_t si;
      int is_sz_op = 0;
      rc = c_low_prev_nz(toks, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      for (si = 0; !is_sz_op && si < sizeof(k_sz_ops) / sizeof(k_sz_ops[0]);
           si++) {
        rc = c_low_tok_eq(&toks[pk - 1], k_sz_ops[si], &is_sz_op);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (!is_sz_op) {
        rc = c_low_find_matching_delim(toks, i, n, &rp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rp > i + 1 && rp + 1 < n && toks[rp + 1].kind != CDD_TOKEN_LBRACE) {
          char cty[128];
          int is_tn = 0;
          int c_bool = 0;
          rc = c_low_scope_at_tok(ctx, sc, i, &sc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = cdd_cst_eval_tokens_type(ctx->sem_env, sc, &toks[i + 1],
                                        rp - (i + 1), CDD_CST_TYPE_MODE_EXACT,
                                        cty, sizeof(cty), &is_tn);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_tn) {
            rc = c_low_is_bool_type_str(sc, cty, &c_bool);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (c_bool) {
              size_t op_e = 0;
              rc = c_low_scan_cast_operand_end(ctx, sc, toks, n, rp + 1, &op_e);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc =
                  c_low_normalize_bool_span(ctx, sc, rp + 1, op_e, out_mutated);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
      continue;
    }

    /* Site 5: `bool`-typed function call arguments */
    if (((int)(brace_d > 0) | saw_eq_top) &
        (int)(t->kind == CDD_TOKEN_IDENTIFIER) & (int)(t->length < 127)) {
      size_t nx = 0;
      size_t pk = 0;
      rc = c_low_next_nz(toks, i + 1, n, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_prev_nz(toks, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (nx < n && toks[nx].kind == CDD_TOKEN_LPAREN &&
          !((int)(toks[pk - 1].kind == CDD_TOKEN_DOT) |
            (int)(toks[pk - 1].kind == CDD_TOKEN_ARROW))) {
        char fnm[128];
        cdd_cst_symbol_t *fsym = NULL;
        rc = c_low_scope_at_tok(ctx, sc, i, &sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        memcpy(fnm, t->start, t->length);
        fnm[t->length] = '\0';
        rc = c_low_opt_scope_lookup(sc, fnm, CDD_CST_SYMBOL_FUNCTION, &fsym);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (fsym && fsym->fields) {
          size_t crp = 0;
          size_t ak;
          const cdd_cst_field_info_t *pfi = fsym->fields;
          rc = c_low_find_matching_delim(toks, nx, n, &crp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          ak = nx + 1;
          while (ak < crp && pfi) {
            size_t ae = 0;
            int p_bool = 0;
            rc = c_low_scan_comma_item(toks, ak, crp, &ae);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_is_bool_type_str(sc, pfi->type_str, &p_bool);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (p_bool) {
              rc = c_low_normalize_bool_span(ctx, sc, ak, ae, out_mutated);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            ak = (ae < crp) ? (ae + 1) : ae;
            pfi = pfi->next;
          }
        }
      }
    }
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Runs `_Bool` / `bool` rvalue conversion normalization passes (up to 4
 * fixed-point iterations for nested calls/casts) and detects bare C23
 * `bool` / `true` / `false` usage on C89 profiles requiring the `<stdbool.h>`
 * fallback shim.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_lower_bool_conversions(struct c_lowering_ctx_t *ctx) {
  int iter = 0;
  int mutated = 0;
  int has_bool = 0;
  cdd_c_error_t rc;

  if (!ctx->is_msvc && !ctx->is_legacy_c89)
    return CDD_C_SUCCESS;
  rc = c_low_tu_mentions_bool(ctx, &has_bool);
  if (rc != CDD_C_SUCCESS || !has_bool)
    return rc;

  do {
    mutated = 0;
    rc = c_lower_bool_conversions_once(ctx, &mutated);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (mutated) {
      rc = cdd_cst_reparse_in_place(ctx->tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_refresh_anon_sem_env(ctx);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    iter++;
  } while (mutated && iter < 4);

  if (ctx->is_legacy_c89) {
    const cdd_token_t *toks = ctx->tree->base_tokens->tokens;
    size_t n = ctx->tree->base_tokens->size;
    size_t i;
    int saw_bool_kw = 0;
    int has_bool_def = 0;
    cdd_cst_symbol_t *btd = NULL;
    cdd_cst_symbol_t *bvar = NULL;
    rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, "bool",
                                CDD_CST_SYMBOL_TYPEDEF, &btd);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, "bool",
                                CDD_CST_SYMBOL_VARIABLE, &bvar);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if ((int)(btd != NULL) | (int)(bvar != NULL))
      has_bool_def = 1;
    for (i = 0; !has_bool_def && i < n; i++) {
      const cdd_token_t *tk = &toks[i];
      if (tk->kind == CDD_TOKEN_PREPROC_INCLUDE) {
        rc = c_low_tok_contains(tk, "stdbool.h", &has_bool_def);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if ((int)(tk->kind == CDD_TOKEN_PREPROC_DEFINE) |
                 (int)(tk->kind == CDD_TOKEN_OTHER)) {
        int has_sb_guard = 0;
        int has_def_b = 0;
        rc = c_low_tok_contains(tk, "__bool_true_false_are_defined",
                                &has_sb_guard);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_tok_contains(tk, "define bool", &has_def_b);
        if (rc != CDD_C_SUCCESS)
          return rc;
        has_bool_def = (has_sb_guard | has_def_b);
      } else if (tk->kind == CDD_TOKEN_IDENTIFIER) {
        if ((tk->length == 4 && memcmp(tk->start, "true", 4) == 0) ||
            (tk->length == 5 && memcmp(tk->start, "false", 5) == 0)) {
          saw_bool_kw = 1;
        } else if (tk->length == 4 && memcmp(tk->start, "bool", 4) == 0) {
          size_t nx = 0;
          rc = c_low_next_nz(toks, i + 1, n, &nx);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (nx < n && ((int)(toks[nx].kind == CDD_TOKEN_IDENTIFIER) |
                         (int)(toks[nx].kind == CDD_TOKEN_STAR) |
                         (int)(toks[nx].kind == CDD_TOKEN_RPAREN))) {
            saw_bool_kw = 1;
          } else {
            has_bool_def = 1;
          }
        }
      }
    }
    if (saw_bool_kw & (int)(!has_bool_def))
      ctx->used_stdbool_shim = 1;
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Classifies a numeric literal slice `s[0..len)` for IEEE-754 division
 * lowering (detecting float vs integer literals, `float`/`double`/`long double`
 * precision suffixes, and zero value).
 *
 * @param[in] s Pointer to numeric token bytes (`len > 0`).
 * @param[in] len Length of `s` in bytes.
 * @param[out] out_is_float Set to 1 if floating-point literal, 0 if integer.
 * @param[out] out_prec Precision rank: 0 `double`, 1 `float`, 2 `long double`.
 * @param[out] out_is_zero Set to 1 if literal evaluates to numeric zero.
 * @param[out] out_ok Set to 1 if `len < 64` and literal was parsed cleanly.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
c_low_parse_num_lit_ieee(const char *s, size_t len, int *out_is_float,
                         int *out_prec, int *out_is_zero, int *out_ok) {
  char buf[64];
  int is_hex;
  size_t k;
  char last;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_float = 0;
  *out_prec = 0;
  *out_is_zero = 0;
  *out_ok = 0;
  if (len >= sizeof(buf))
    return CDD_C_SUCCESS;
  memcpy(buf, s, len);
  buf[len] = '\0';
  is_hex = (len > 2 &&
            ((int)(s[0] == '0') & ((int)(s[1] == 'x') | (int)(s[1] == 'X'))));
  for (k = 0; k < len; k++) {
    char c = s[k];
    int is_exp = is_hex ? ((int)(c == 'p') | (int)(c == 'P'))
                        : ((int)(c == 'e') | (int)(c == 'E'));
    if ((int)(c == '.') | is_exp)
      *out_is_float = 1;
  }
  last = s[len - 1];
  if ((int)(!is_hex) & ((int)(last == 'f') | (int)(last == 'F'))) {
    *out_is_float = 1;
    *out_prec = 1;
  } else if (*out_is_float & ((int)(last == 'l') | (int)(last == 'L'))) {
    *out_prec = 2;
  }
  if (is_hex & *out_is_float) {
    int nz = 0;
    for (k = 2; !((int)(s[k] == 'p') | (int)(s[k] == 'P')); k++) {
      if ((int)(s[k] != '0') & (int)(s[k] != '.'))
        nz = 1;
    }
    *out_is_zero = !nz;
  } else if (*out_is_float) {
    char *ep = NULL;
    double dv = strtod(buf, &ep);
    *out_is_zero = (dv == 0.0) ? 1 : 0;
  } else {
    char *ep = NULL;
    unsigned long uv = strtoul(buf, &ep, 0);
    *out_is_zero = (uv == 0UL) ? 1 : 0;
  }
  *out_ok = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Selects the pure ISO C compile-time constant expression representing
 * IEEE-754 `+Inf`, `-Inf`, or `NaN` for `double` (`0`), `float` (`1`), or
 * `long double` (`2`).
 *
 * @param[in] is_nan Non-zero for `0.0 / 0.0` quiet NaN.
 * @param[in] is_neg Non-zero for `-Inf` when `is_nan == 0`.
 * @param[in] prec Precision rank (`0` double, `1` float, `2` long double).
 * @param[out] out_expr Receives static NUL-terminated C constant expression.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_ieee754_const_str(int is_nan, int is_neg,
                                                        int prec,
                                                        const char **out_expr) {
  static const char *const k_tbl[3][3] = {
      {"((double)((float)(1e+300)))", "(-((double)((float)(1e+300))))",
       "((double)((float)(1e+300) * 0.0f))"},
      {"((float)(1e+300))", "(-((float)(1e+300)))", "((float)(1e+300) * 0.0f)"},
      {"((long double)((float)(1e+300)))",
       "(-((long double)((float)(1e+300))))",
       "((long double)((float)(1e+300) * 0.0f))"}};
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_expr = k_tbl[prec][is_nan ? 2 : (is_neg ? 1 : 0)];
  return CDD_C_SUCCESS;
}

/**
 * @brief Advances `pos` across horizontal spaces, backslash-newline
 * continuations, block comments, and line comments inside a `#define` token.
 *
 * @param[in] s Raw `#define` directive text.
 * @param[in] pos Starting byte offset.
 * @param[in] len Total length of `s`.
 * @param[out] out_pos Next non-trivia byte offset (`<= len`).
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_def_skip_trivia(const char *s, size_t pos,
                                                      size_t len,
                                                      size_t *out_pos) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (pos < len) {
    if (strchr(" \t\r\n\\", s[pos]) != NULL) {
      pos++;
    } else if (pos + 1 < len && s[pos] == '/' && s[pos + 1] == '*') {
      pos += 2;
      while (pos + 1 < len &&
             !((int)(s[pos] == '*') & (int)(s[pos + 1] == '/')))
        pos++;
      pos = (pos + 1 < len) ? (pos + 2) : len;
    } else if (pos + 1 < len && s[pos] == '/' && s[pos + 1] == '/') {
      while (pos < len && s[pos] != '\n')
        pos++;
    } else {
      break;
    }
  }
  *out_pos = pos;
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans a C preprocessing number starting at `s[pos]` (`pos <= len`).
 *
 * @param[in] s Source buffer.
 * @param[in] pos Candidate start offset.
 * @param[in] len Total length of `s`.
 * @param[out] out_end Exclusive end offset (`== pos` if not a pp-number).
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_scan_pp_num(const char *s, size_t pos,
                                                  size_t len, size_t *out_end) {
  size_t k = pos;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_end = pos;
  if (pos >= len)
    return CDD_C_SUCCESS;
  if (!(isdigit((unsigned char)s[k]) ||
        (s[k] == '.' && k + 1 < len && isdigit((unsigned char)s[k + 1])))) {
    return CDD_C_SUCCESS;
  }
  k++;
  while (k < len) {
    char c = s[k];
    if (isalnum((unsigned char)c) || ((int)(c == '.') | (int)(c == '_'))) {
      k++;
    } else if (((int)(c == '+') | (int)(c == '-')) &&
               strchr("eEpP", s[k - 1]) != NULL) {
      k++;
    } else {
      break;
    }
  }
  *out_end = k;
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans `CDD_TOKEN_PREPROC_DEFINE` replacement bodies for IEEE-754
 * floating-point literal divisions by zero (`1.0/0.0`, `-1.0/0.0`, `0.0/0.0`,
 * etc.) while skipping macro signatures, string/char literals, and comments.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_lower_preproc_define_ieee754_div0(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  cdd_c_error_t rc;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    const char *s;
    size_t len, p = 0, emit_from = 0;
    int prev_opnd = 0;
    int changed = 0;
    struct c_low_strbuf_t sb;

    if (t->kind != CDD_TOKEN_PREPROC_DEFINE ||
        memchr(t->start, '/', t->length) == NULL) {
      continue;
    }
    s = (const char *)t->start;
    len = t->length;
    rc = c_low_skip_hspace(s, 1, len, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_skip_hspace(s, p + 6, len, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    while (C_LOW_IS_ID_CHAR(s[p]))
      p++;
    if (s[p] == '(') {
      int pd = 1;
      p++;
      while (p < len && pd > 0) {
        pd += (int)(s[p] == '(') - (int)(s[p] == ')');
        p++;
      }
    }

    memset(&sb, 0, sizeof(sb));
    while (p < len) {
      size_t n1_s, n1_e = 0;
      int neg1 = 0;
      int has_sign1 = 0;
      rc = c_low_def_skip_trivia(s, p, len, &p);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (p >= len)
        break;
      if ((int)(s[p] == '"') | (int)(s[p] == '\'')) {
        rc = c_low_scan_quoted(s, p, len, &p);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        prev_opnd = 1;
        continue;
      }

      n1_s = p;
      if ((int)(!prev_opnd) & ((int)(s[p] == '+') | (int)(s[p] == '-'))) {
        has_sign1 = 1;
        neg1 = (int)(s[p] == '-');
        rc = c_low_def_skip_trivia(s, p + 1, len, &n1_s);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
      }
      rc = c_low_scan_pp_num(s, n1_s, len, &n1_e);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (n1_e > n1_s) {
        size_t sl_p = 0;
        rc = c_low_def_skip_trivia(s, n1_e, len, &sl_p);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        if (sl_p < len && s[sl_p] == '/' &&
            !(sl_p + 1 < len && s[sl_p + 1] == '=')) {
          size_t n2_s = 0, n2_e = 0;
          int neg2 = 0;
          rc = c_low_def_skip_trivia(s, sl_p + 1, len, &n2_s);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          if (n2_s < len && ((int)(s[n2_s] == '+') | (int)(s[n2_s] == '-'))) {
            neg2 = (int)(s[n2_s] == '-');
            rc = c_low_def_skip_trivia(s, n2_s + 1, len, &n2_s);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
          }
          rc = c_low_scan_pp_num(s, n2_s, len, &n2_e);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          if (n2_e > n2_s) {
            int fl1 = 0, pr1 = 0, zr1 = 0, ok1 = 0;
            int fl2 = 0, pr2 = 0, zr2 = 0, ok2 = 0;
            rc = c_low_parse_num_lit_ieee(s + n1_s, n1_e - n1_s, &fl1, &pr1,
                                          &zr1, &ok1);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            rc = c_low_parse_num_lit_ieee(s + n2_s, n2_e - n2_s, &fl2, &pr2,
                                          &zr2, &ok2);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            if ((ok1 & ok2 & zr2) & (fl1 | fl2)) {
              int prec = ((int)(pr1 == 2) | (int)(pr2 == 2))
                             ? 2
                             : ((((int)(!fl1) | (int)(pr1 == 1)) &
                                 ((int)(!fl2) | (int)(pr2 == 1)) &
                                 ((int)(pr1 == 1) | (int)(pr2 == 1)))
                                    ? 1
                                    : 0);
              const char *ce = NULL;
              rc = c_low_ieee754_const_str(zr1, (int)(!zr1) & (neg1 ^ neg2),
                                           prec, &ce);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              rc = c_low_sb_append_len(&sb, s + emit_from, p - emit_from);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              rc = c_low_sb_append(&sb, ce);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              emit_from = n2_e;
              p = n2_e;
              prev_opnd = 1;
              changed = 1;
              continue;
            }
          }
        }
        if (!has_sign1) {
          p = n1_e;
          prev_opnd = 1;
          continue;
        }
      }

      if (C_LOW_IS_ID_START(s[p])) {
        while (p < len && C_LOW_IS_ID_CHAR(s[p]))
          p++;
        prev_opnd = 1;
      } else {
        prev_opnd = ((int)(s[p] == ')') | (int)(s[p] == ']'));
        p++;
      }
    }

    if (changed) {
      const char *pooled = NULL;
      rc = c_low_sb_append_len(&sb, s + emit_from, len - emit_from);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      rc = cdd_pool_string_safe(tree, sb.data, &pooled);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      rc = c_low_sb_free(&sb);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, t, t->kind, pooled, strlen(pooled));
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      rc = c_low_sb_free(&sb);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers IEEE-754 compile-time and runtime floating-point divisions by
 * zero (`+1.0/0.0`, `-1.0/0.0`, `0.0/0.0`, `1.0/-0.0`, `#define INFINITY ...`,
 * file-scope/struct initializers, and zero-initialized float variable divisions
 * `R_Zero = 0.0; 1.0 / R_Zero;`) without `C2124`, `C4056`, `C4756`, `C4723`, or
 * `#pragma warning`.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_lower_ieee754_div0(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  const cdd_token_t *toks;
  size_t n, i;
  int brace_d = 0;
  struct {
    char name[96];
    int depth;
  } fz_vars[16];
  size_t num_fz = 0;
  cdd_c_error_t rc;

  if (!ctx->is_msvc && !ctx->is_legacy_c89)
    return CDD_C_SUCCESS;

  rc = c_lower_preproc_define_ieee754_div0(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;

  toks = tree->base_tokens->tokens;
  n = tree->base_tokens->size;
  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_LBRACE) {
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0) {
        while (num_fz > 0 && fz_vars[num_fz - 1].depth >= brace_d)
          num_fz--;
        brace_d--;
      }
      continue;
    }

    /* Address-of `&var` or `++var` / `--var` invalidates zero-float tracking */
    if ((t->length == 1 && t->start[0] == '&') ||
        (((int)(t->kind == CDD_TOKEN_PLUS) |
          (int)(t->kind == CDD_TOKEN_MINUS)) &&
         i + 1 < n && t->offset + 1 == toks[i + 1].offset &&
         toks[i + 1].start[0] == t->start[0])) {
      size_t step = (t->start[0] == '&') ? 1u : 2u;
      size_t id_k = 0;
      rc = c_low_next_nz(toks, i + step, n, &id_k);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (id_k < n && toks[id_k].kind == CDD_TOKEN_IDENTIFIER) {
        size_t fi;
        for (fi = 0; fi < num_fz; fi++) {
          if (strlen(fz_vars[fi].name) == toks[id_k].length &&
              memcmp(fz_vars[fi].name, toks[id_k].start, toks[id_k].length) ==
                  0) {
            fz_vars[fi] = fz_vars[--num_fz];
            break;
          }
        }
      }
    }

    /* Track `<ident> = [+-]0.0 [,|;]` and invalidate on non-zero/compound
       reassignments or postfix `var++`/`var--` */
    if (t->kind == CDD_TOKEN_IDENTIFIER && t->length < 95) {
      size_t nx = 0;
      rc = c_low_next_nz(toks, i + 1, n, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (nx < n) {
        enum cdd_token_kind_t nk = toks[nx].kind;
        int is_post_inc =
            (((int)(nk == CDD_TOKEN_PLUS) | (int)(nk == CDD_TOKEN_MINUS)) &&
             nx + 1 < n && toks[nx].offset + 1 == toks[nx + 1].offset &&
             toks[nx + 1].start[0] == toks[nx].start[0]);
        int is_comp_eq = (nx + 1 < n && toks[nx].length == 1 &&
                          strchr("+-*/%&^|", (char)toks[nx].start[0]) != NULL &&
                          toks[nx + 1].kind == CDD_TOKEN_ASSIGN &&
                          toks[nx].offset + 1 == toks[nx + 1].offset);
        if (nk == CDD_TOKEN_ASSIGN || is_post_inc || is_comp_eq) {
          int set_zero = 0;
          size_t fi;
          if (nk == CDD_TOKEN_ASSIGN) {
            size_t vk = 0;
            rc = c_low_next_nz(toks, nx + 1, n, &vk);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (vk < n && ((int)(toks[vk].kind == CDD_TOKEN_PLUS) |
                           (int)(toks[vk].kind == CDD_TOKEN_MINUS))) {
              rc = c_low_next_nz(toks, vk + 1, n, &vk);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (vk < n && toks[vk].kind == CDD_TOKEN_NUMBER) {
              size_t ak = 0;
              int fl = 0, pr = 0, zr = 0, ok = 0;
              rc = c_low_next_nz(toks, vk + 1, n, &ak);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc =
                  c_low_parse_num_lit_ieee((const char *)toks[vk].start,
                                           toks[vk].length, &fl, &pr, &zr, &ok);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if ((ok & fl & zr) && ak < n &&
                  ((int)(toks[ak].kind == CDD_TOKEN_SEMICOLON) |
                   (int)(toks[ak].kind == CDD_TOKEN_COMMA))) {
                set_zero = 1;
              }
            }
          }
          for (fi = 0; fi < num_fz; fi++) {
            if (strlen(fz_vars[fi].name) == t->length &&
                memcmp(fz_vars[fi].name, t->start, t->length) == 0) {
              if (!set_zero)
                fz_vars[fi] = fz_vars[--num_fz];
              set_zero = 0;
              break;
            }
          }
          if (set_zero && num_fz < 16) {
            memcpy(fz_vars[num_fz].name, t->start, t->length);
            fz_vars[num_fz].name[t->length] = '\0';
            fz_vars[num_fz].depth = brace_d;
            num_fz++;
          }
        }
      }
      continue;
    }

    if (t->kind == CDD_TOKEN_SLASH) {
      size_t pk = 0, rhs_i = 0, den_i = 0;
      int rhs_neg = 0;
      rc = c_low_prev_nz(toks, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_next_nz(toks, i + 1, n, &rhs_i);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if ((int)(pk == 0) | (int)(rhs_i >= n))
        continue;
      den_i = rhs_i;
      if ((int)(toks[rhs_i].kind == CDD_TOKEN_MINUS) |
          (int)(toks[rhs_i].kind == CDD_TOKEN_PLUS)) {
        rhs_neg = (int)(toks[rhs_i].kind == CDD_TOKEN_MINUS);
        rc = c_low_next_nz(toks, rhs_i + 1, n, &den_i);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (den_i >= n)
        continue;

      if (toks[den_i].kind == CDD_TOKEN_NUMBER) {
        size_t lhs_i = pk - 1;
        int fl2 = 0, pr2 = 0, zr2 = 0, ok2 = 0;
        rc = c_low_parse_num_lit_ieee((const char *)toks[den_i].start,
                                      toks[den_i].length, &fl2, &pr2, &zr2,
                                      &ok2);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (ok2 & zr2) {
          if (toks[lhs_i].kind == CDD_TOKEN_NUMBER) {
            int fl1 = 0, pr1 = 0, zr1 = 0, ok1 = 0;
            rc = c_low_parse_num_lit_ieee((const char *)toks[lhs_i].start,
                                          toks[lhs_i].length, &fl1, &pr1, &zr1,
                                          &ok1);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (ok1 & (fl1 | fl2)) {
              size_t rep_s = lhs_i;
              int lhs_neg = 0;
              size_t spk = 0;
              int prec;
              const char *ce = NULL;
              rc = c_low_prev_nz(toks, lhs_i, &spk);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (spk > 0 && ((int)(toks[spk - 1].kind == CDD_TOKEN_MINUS) |
                              (int)(toks[spk - 1].kind == CDD_TOKEN_PLUS))) {
                size_t ppk = 0;
                int prev_op = 0;
                rc = c_low_prev_nz(toks, spk - 1, &ppk);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (ppk > 0) {
                  enum cdd_token_kind_t kk = toks[ppk - 1].kind;
                  prev_op = ((int)(kk == CDD_TOKEN_IDENTIFIER) |
                             (int)(kk == CDD_TOKEN_NUMBER) |
                             (int)(kk == CDD_TOKEN_CHAR) |
                             (int)(kk == CDD_TOKEN_STRING) |
                             (int)(kk == CDD_TOKEN_RPAREN) |
                             (int)(kk == CDD_TOKEN_RBRACKET));
                }
                if (!prev_op) {
                  rep_s = spk - 1;
                  lhs_neg = (int)(toks[spk - 1].kind == CDD_TOKEN_MINUS);
                }
              }
              prec = ((int)(pr1 == 2) | (int)(pr2 == 2))
                         ? 2
                         : ((((int)(!fl1) | (int)(pr1 == 1)) &
                             ((int)(!fl2) | (int)(pr2 == 1)) &
                             ((int)(pr1 == 1) | (int)(pr2 == 1)))
                                ? 1
                                : 0);
              rc = c_low_ieee754_const_str(
                  zr1, (int)(!zr1) & (lhs_neg ^ rhs_neg), prec, &ce);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = c_low_replace_span(tree, rep_s, den_i, ce);
              if (rc != CDD_C_SUCCESS)
                return rc;
              i = den_i;
              continue;
            }
          } else if ((int)(brace_d > 0) & fl2) {
            ctx->used_fdiv_zero = 1;
            rc = c_low_replace_span(tree, rhs_i, den_i,
                                    rhs_neg ? "__awm_fzero_val(-0.0)"
                                            : "__awm_fzero_val(0.0)");
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = den_i;
            continue;
          }
        }
      } else if ((int)(brace_d > 0) &
                 (int)(toks[den_i].kind == CDD_TOKEN_IDENTIFIER)) {
        size_t fi;
        int is_fz = 0;
        for (fi = 0; fi < num_fz; fi++) {
          if (strlen(fz_vars[fi].name) == toks[den_i].length &&
              memcmp(fz_vars[fi].name, toks[den_i].start, toks[den_i].length) ==
                  0) {
            is_fz = 1;
            break;
          }
        }
        if (is_fz) {
          size_t post_i = 0;
          int has_post = 0;
          rc = c_low_next_nz(toks, den_i + 1, n, &post_i);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (post_i < n) {
            enum cdd_token_kind_t pk2 = toks[post_i].kind;
            has_post =
                ((int)(pk2 == CDD_TOKEN_LPAREN) |
                 (int)(pk2 == CDD_TOKEN_LBRACKET) |
                 (int)(pk2 == CDD_TOKEN_DOT) | (int)(pk2 == CDD_TOKEN_ARROW));
          }
          if (!has_post) {
            char fcall[160];
            ctx->used_fdiv_zero = 1;
            CDD_SNPRINTF(fcall, sizeof(fcall), "__awm_fzero_val(%s%.*s)",
                         rhs_neg ? "-" : "", (int)toks[den_i].length,
                         (const char *)toks[den_i].start);
            rc = c_low_replace_span(tree, rhs_i, den_i, fcall);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = den_i;
            continue;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers trailing struct flexible array member declarations (`T f[];`
 * and GNU `T f[0];`) to `T f[1];` on strict C89 profiles (`C4200`), and lowers
 * GNU `T f[0];` to standard C99/C11 `T f[];` on `MSVC_MODERN`.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_lower_fam_member_decls(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  size_t i;
  int brace_d = 0;
  int paren_d = 0;
  int agg_stack[32];
  cdd_c_error_t rc;

  if (!ctx->is_legacy_c89 && !ctx->is_msvc)
    return CDD_C_SUCCESS;
  memset(agg_stack, 0, sizeof(agg_stack));

  for (i = 0; i < n; i++) {
    cdd_token_t *t = &toks[i];
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_LBRACE) {
      int is_agg = 0;
      rc = c_low_lbrace_is_agg(toks, i, 0, NULL, &is_agg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      agg_stack[brace_d & 31] = is_agg;
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      brace_d -= (brace_d > 0);
      continue;
    }
    if (t->kind == CDD_TOKEN_LPAREN) {
      paren_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RPAREN) {
      paren_d -= (paren_d > 0);
      continue;
    }
    if (brace_d > 0 && agg_stack[(brace_d - 1) & 31] && paren_d == 0 &&
        t->kind == CDD_TOKEN_LBRACKET) {
      size_t nx = 0;
      rc = c_low_next_nz(toks, i + 1, n, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (ctx->is_legacy_c89 && nx < n && toks[nx].kind == CDD_TOKEN_RBRACKET) {
        size_t af = 0;
        rc = c_low_next_nz(toks, nx + 1, n, &af);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (af < n && toks[af].kind == CDD_TOKEN_SEMICOLON) {
          rc = c_low_prepend_tok(tree, &toks[nx], "1");
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else if (nx < n && toks[nx].kind == CDD_TOKEN_NUMBER) {
        size_t rb = 0;
        rc = c_low_next_nz(toks, nx + 1, n, &rb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rb < n && toks[rb].kind == CDD_TOKEN_RBRACKET) {
          size_t af = 0;
          rc = c_low_next_nz(toks, rb + 1, n, &af);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (af < n && toks[af].kind == CDD_TOKEN_SEMICOLON) {
            int fl = 0, pr = 0, zr = 0, ok = 0;
            rc = c_low_parse_num_lit_ieee((const char *)toks[nx].start,
                                          toks[nx].length, &fl, &pr, &zr, &ok);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (ok & (int)(!fl) & zr) {
              const char *zr_rep = ctx->is_legacy_c89 ? "1" : "";
              rc = replace_token_with_text(tree, &toks[nx],
                                           ctx->is_legacy_c89 ? CDD_TOKEN_NUMBER
                                                              : CDD_TOKEN_OTHER,
                                           zr_rep, strlen(zr_rep));
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks recursively whether `scope` contains any `struct`/`union` tag
 * symbol with an active flexible array member (`is_fam != 0`).
 *
 * @param[in] ctx Lowering context.
 * @param[in] scope Scope tree node to inspect.
 * @param[out] out_any Set to 1 if any FAM-bearing struct/union exists.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
c_low_scope_has_fam(const struct c_lowering_ctx_t *ctx,
                    const cdd_cst_scope_t *scope, int *out_any) {
  const cdd_cst_symbol_t *sym;
  size_t ci;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_any = 0;
  for (sym = scope->symbols; sym; sym = sym->next) {
    if (((int)(sym->kind == CDD_CST_SYMBOL_STRUCT_TAG) |
         (int)(sym->kind == CDD_CST_SYMBOL_UNION_TAG)) &&
        !(ctx->is_legacy_c89 && sym->decl_node != NULL)) {
      const cdd_cst_field_info_t *fi;
      for (fi = sym->fields; fi; fi = fi->next) {
        if (fi->is_fam) {
          *out_any = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
  }
  for (ci = 0; ci < scope->num_children; ci++) {
    rc = c_low_scope_has_fam(ctx, scope->children[ci], out_any);
    if (rc != CDD_C_SUCCESS || *out_any)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves whether variable type `raw_type` is a by-value aggregate
 * bearing a flexible array member, extracting the FAM element type into
 * `elem_buf`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] raw_type Variable canonical C type string.
 * @param[out] elem_buf Destination buffer (`>= 256` bytes) for FAM element
 * type.
 * @param[out] out_has_fam Set to 1 if `raw_type` is a by-value FAM struct.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_type_fam_elem(const struct c_lowering_ctx_t *ctx, const char *raw_type,
                    char *elem_buf, int *out_has_fam) {
  cdd_cst_symbol_t *agg_sym = NULL;
  int is_union = 0;
  const cdd_cst_field_info_t *fi;
  cdd_c_error_t rc;

  *out_has_fam = 0;
  elem_buf[0] = '\0';
  rc = c_low_lookup_agg_sym(ctx, raw_type, &agg_sym, &is_union);
  if (rc != CDD_C_SUCCESS || agg_sym == NULL ||
      (ctx->is_legacy_c89 && agg_sym->decl_node != NULL)) {
    return rc;
  }
  for (fi = agg_sym->fields; fi; fi = fi->next) {
    if (fi->is_fam) {
      size_t el = strlen(fi->type_str);
      el -= (memcmp(fi->type_str + el - 3, "[0]", 3) == 0) ? 3u : 1u;
      while (fi->type_str[el - 1] == ' ')
        el--;
      memcpy(elem_buf, fi->type_str, el);
      elem_buf[el] = '\0';
      *out_has_fam = 1;
      break;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Structurally wraps by-value stack instantiations of FAM-bearing
 * structs (`hnswNode query;`) in an aligned union/padded storage wrapper on
 * MSVC to eliminate `/W4` `warning C4815` without `#pragma warning`.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in,out] io_mutated Set to 1 if any stack FAM declaration was wrapped.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_lower_msvc_stack_fam(struct c_lowering_ctx_t *ctx,
                                                int *io_mutated) {
  cdd_cst_tree_t *tree = ctx->tree;
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  int any_fam = 0;
  size_t i;
  int brace_d = 0;
  int paren_d = 0;
  int saw_eq = 0;
  int init_bd = 0;
  int agg_stack[32];
  size_t blk_lb[32];
  size_t stmt_s = 0;
  cdd_c_error_t rc;

  rc = c_low_scope_has_fam(ctx, ctx->sem_env->global_scope, &any_fam);
  if (rc != CDD_C_SUCCESS || !any_fam)
    return rc;

  memset(agg_stack, 0, sizeof(agg_stack));
  memset(blk_lb, 0, sizeof(blk_lb));

  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    enum cdd_token_kind_t tk = t->kind;
    if (t->length == 0)
      continue;
    if (tk == CDD_TOKEN_ASSIGN && paren_d == 0 && init_bd == 0) {
      saw_eq = 1;
      continue;
    }
    if (tk == CDD_TOKEN_LBRACE) {
      int is_agg = 0;
      if (saw_eq) {
        init_bd++;
        continue;
      }
      rc = c_low_lbrace_is_agg(toks, i, 1, NULL, &is_agg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      agg_stack[brace_d & 31] = is_agg;
      blk_lb[brace_d & 31] = i;
      brace_d++;
      stmt_s = i + 1;
      continue;
    }
    if (tk == CDD_TOKEN_RBRACE) {
      if (init_bd > 0) {
        init_bd--;
        continue;
      }
      brace_d -= (brace_d > 0);
      stmt_s = i + 1;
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
    if (paren_d == 0 && init_bd == 0 && tk == CDD_TOKEN_COLON) {
      stmt_s = i + 1;
      continue;
    }
    if (tk == CDD_TOKEN_SEMICOLON && paren_d == 0 && init_bd == 0) {
      size_t cur_st = stmt_s;
      stmt_s = i + 1;
      saw_eq = 0;
      if (brace_d > 0 && !agg_stack[(brace_d - 1) & 31]) {
        size_t ds = 0, eq_i = i, k, vk = 0;
        int pd = 0, bad_d = 0;
        rc = c_low_next_code_tok(toks, cur_st, i, &ds);
        if (rc != CDD_C_SUCCESS)
          return rc;
        for (k = ds; k < i; k++) {
          const cdd_token_t *kt = &toks[k];
          enum cdd_token_kind_t kk = kt->kind;
          if (kt->length == 0)
            continue;
          pd += C_LOW_TOK_NEST_DELTA(kk);
          if (pd == 0 && eq_i == i) {
            if (kk == CDD_TOKEN_ASSIGN) {
              eq_i = k;
            } else if (((int)(kk == CDD_TOKEN_COMMA) |
                        (int)(kk == CDD_TOKEN_STAR) |
                        (int)(kk == CDD_TOKEN_LBRACKET) |
                        (int)(kk == CDD_TOKEN_RPAREN) |
                        (int)(kk == CDD_TOKEN_KEYWORD_RETURN)) ||
                       (kt->length == 6 &&
                        ((int)(memcmp(kt->start, "static", 6) == 0) |
                         (int)(memcmp(kt->start, "extern", 6) == 0))) ||
                       (kt->length == 7 &&
                        memcmp(kt->start, "typedef", 7) == 0)) {
              bad_d = 1;
              break;
            }
          }
        }
        if (!bad_d && eq_i > ds) {
          rc = c_low_prev_nz(toks, eq_i, &vk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (vk > ds + 1 && toks[vk - 1].kind == CDD_TOKEN_IDENTIFIER &&
              toks[vk - 1].length < 95) {
            size_t var_i = vk - 1;
            size_t var_len = toks[var_i].length;
            char var_nm[96];
            char elem_ty[256];
            int has_fam = 0;
            const cdd_cst_scope_t *sc = ctx->sem_env->global_scope;
            cdd_cst_symbol_t *vsym = NULL;
            memcpy(var_nm, toks[var_i].start, var_len);
            var_nm[var_len] = '\0';
            rc = c_low_scope_at_tok(ctx, sc, var_i, &sc);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_opt_scope_lookup(sc, var_nm, CDD_CST_SYMBOL_VARIABLE,
                                        &vsym);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (vsym != NULL) {
              rc = c_low_type_fam_elem(ctx, vsym->type_str, elem_ty, &has_fam);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (has_fam) {
              const char *clean_ty = vsym->type_str;
              char wrap_nm[128];
              char ref_expr[160];
              struct c_low_strbuf_t sb;
              size_t blk_rb = n, rk;
              if (strncmp(clean_ty, "const ", 6) == 0)
                clean_ty += 6;
              CDD_SNPRINTF(wrap_nm, sizeof(wrap_nm), "__cdd_fam_%s", var_nm);
              CDD_SNPRINTF(ref_expr, sizeof(ref_expr), "(%s.node)", wrap_nm);
              memset(&sb, 0, sizeof(sb));
              rc = c_low_sb_append_n(
                  &sb, 8, "union { ", clean_ty,
                  " node; unsigned char __cdd_fam_pad[sizeof(", clean_ty,
                  ") + sizeof(", elem_ty, ")]; } ", wrap_nm);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              if (eq_i < i) {
                size_t init_s = 0;
                char *init_txt = NULL;
                int is_b;
                rc = c_low_next_nz(toks, eq_i + 1, i, &init_s);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                rc = c_low_slice_text_dup(toks, init_s, i, &init_txt);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                is_b = (toks[init_s].kind == CDD_TOKEN_LBRACE);
                rc = c_low_sb_append_n(&sb, 5, is_b ? " = { " : "; ",
                                       is_b ? "" : ref_expr, is_b ? "" : " = ",
                                       init_txt, is_b ? " };" : ";");
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(init_txt);
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                C_CDD_FREE(init_txt);
              } else {
                rc = c_low_sb_append(&sb, ";");
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
              }
              rc = c_low_replace_span(tree, ds, i, sb.data);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              rc = c_low_sb_free(&sb);
              if (rc != CDD_C_SUCCESS)
                return rc;

              rc = c_low_find_matching_rbrace(toks, blk_lb[(brace_d - 1) & 31],
                                              n, &blk_rb);
              if (rc != CDD_C_SUCCESS)
                return rc;
              for (rk = i + 1; rk < blk_rb; rk++) {
                if (toks[rk].kind == CDD_TOKEN_IDENTIFIER &&
                    toks[rk].length == var_len &&
                    memcmp(toks[rk].start, var_nm, var_len) == 0) {
                  size_t pk_r = 0, nx_r = 0;
                  int skip_r;
                  const cdd_cst_scope_t *rsc = sc;
                  cdd_cst_symbol_t *rsym = NULL;
                  const cdd_token_t *pt_r;
                  rc = c_low_prev_nz(toks, rk, &pk_r);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = c_low_next_nz(toks, rk + 1, blk_rb, &nx_r);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  pt_r = &toks[pk_r - 1];
                  skip_r =
                      ((int)(pt_r->kind == CDD_TOKEN_DOT) |
                       (int)(pt_r->kind == CDD_TOKEN_ARROW) |
                       (int)(pt_r->kind == CDD_TOKEN_KEYWORD_STRUCT) |
                       (int)(pt_r->length == 4 &&
                             memcmp(pt_r->start, "goto", 4) == 0)) ||
                      (nx_r < blk_rb && toks[nx_r].kind == CDD_TOKEN_COLON &&
                       ((int)(pt_r->kind == CDD_TOKEN_SEMICOLON) |
                        (int)(pt_r->kind == CDD_TOKEN_LBRACE) |
                        (int)(pt_r->kind == CDD_TOKEN_RBRACE)));
                  if (!skip_r) {
                    rc = c_low_scope_at_tok(ctx, rsc, rk, &rsc);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    rc = c_low_opt_scope_lookup(rsc, var_nm,
                                                CDD_CST_SYMBOL_VARIABLE, &rsym);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    if (rsym == vsym) {
                      const char *pr = NULL;
                      rc = cdd_pool_string_safe(tree, ref_expr, &pr);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      rc = replace_token_with_text(tree, &toks[rk],
                                                   CDD_TOKEN_IDENTIFIER, pr,
                                                   strlen(pr));
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                    }
                  }
                }
              }
              *io_mutated = 1;
            }
          }
        }
      }
    }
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

/**
 * @brief Checks whether `toks[0..n)` contains any `if`, `while`, or `?` token
 * candidate for constant-zero dead-branch elimination.
 *
 * @param[in] toks Base token array.
 * @param[in] n Token count.
 * @param[out] out_may Set to 1 if DCE candidates exist, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_tu_may_have_dce(const cdd_token_t *toks,
                                                      size_t n, int *out_may) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_may = 0;
  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    if (t->kind == CDD_TOKEN_KEYWORD_IF ||
        (t->length == 1 && t->start[0] == '?') ||
        (t->length == 5 && memcmp(t->start, "while", 5) == 0)) {
      *out_may = 1;
      break;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `toks[s..e_excl)` contains unbalanced preprocessor
 * conditionals or (when `check_labels != 0`) `case`, `default`, or named jump
 * labels that must not be pruned.
 *
 * @param[in] toks Base token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[in] check_labels Non-zero to also reject `case`/`default`/`label:`.
 * @param[out] out_unsafe Set to 1 if pruning `toks[s..e_excl)` is unsafe.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
c_low_span_has_jump_or_pp(const cdd_token_t *toks, size_t s, size_t e_excl,
                          int check_labels, int *out_unsafe) {
  size_t k;
  int pp_bal = 0;
  int pd = 0;
  int qd = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_unsafe = 0;
  for (k = s; k < e_excl; k++) {
    const cdd_token_t *t = &toks[k];
    enum cdd_token_kind_t tk = t->kind;
    if (t->length == 0)
      continue;
    if ((int)(tk == CDD_TOKEN_PREPROC_IFDEF) |
        (int)(tk == CDD_TOKEN_PREPROC_IFNDEF)) {
      pp_bal++;
      continue;
    }
    if ((int)(tk == CDD_TOKEN_PREPROC_ELIF) |
        (int)(tk == CDD_TOKEN_PREPROC_ELSE)) {
      if (pp_bal == 0) {
        *out_unsafe = 1;
        return CDD_C_SUCCESS;
      }
      continue;
    }
    if (tk == CDD_TOKEN_PREPROC_ENDIF) {
      if (pp_bal == 0) {
        *out_unsafe = 1;
        return CDD_C_SUCCESS;
      }
      pp_bal--;
      continue;
    }
    if (check_labels) {
      int dlt;
      if ((t->length == 4 && memcmp(t->start, "case", 4) == 0) ||
          (t->length == 7 && memcmp(t->start, "default", 7) == 0)) {
        *out_unsafe = 1;
        return CDD_C_SUCCESS;
      }
      dlt = ((int)(tk == CDD_TOKEN_LPAREN) | (int)(tk == CDD_TOKEN_LBRACKET)) -
            ((int)(tk == CDD_TOKEN_RPAREN) | (int)(tk == CDD_TOKEN_RBRACKET));
      pd += dlt;
      if (pd == 0) {
        if (t->start[0] == '?') {
          qd++;
        } else if (tk == CDD_TOKEN_COLON) {
          if (qd == 0) {
            *out_unsafe = 1;
            return CDD_C_SUCCESS;
          }
          qd--;
        } else if ((int)(tk == CDD_TOKEN_SEMICOLON) |
                   (int)(tk == CDD_TOKEN_LBRACE) |
                   (int)(tk == CDD_TOKEN_RBRACE)) {
          qd = 0;
        }
      }
    }
  }
  *out_unsafe = (pp_bal != 0);
  return CDD_C_SUCCESS;
}

/**
 * @brief Attempts constant-condition ternary simplification (`0 ? dead : live`
 * -> `(live)`, `1 ? live : dead` -> `(live)`) at `?` token `q_idx`.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] mac_tab Collected TU and `-I` `#define` macro table.
 * @param[in] sc Active lexical scope.
 * @param[in] q_idx Index of `?` token.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_try_dce_ternary(
    struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    const cdd_cst_scope_t *sc, size_t q_idx) {
  const cdd_token_t *toks = ctx->tree->base_tokens->tokens;
  size_t n = ctx->tree->base_tokens->size;
  size_t cond_s = q_idx;
  int pd_l = 0;
  long cval = 0;
  int cok = 0;
  size_t col_i = n, k, rhs_e;
  int pd_r = 0, qd_r = 0;
  size_t live_s, live_e;
  int has_pp = 0;
  char *live_txt = NULL;
  struct c_low_strbuf_t sb;
  cdd_c_error_t rc;

  while (cond_s > 0) {
    const cdd_token_t *pt = &toks[cond_s - 1];
    enum cdd_token_kind_t pk = pt->kind;
    int dlt;
    if (pt->length == 0) {
      cond_s--;
      continue;
    }
    dlt = C_LOW_TOK_NEST_DELTA(pk);
    if (dlt > 0 && pd_l == 0)
      break;
    pd_l -= dlt;
    if (dlt == 0 && pd_l == 0) {
      int is_pp = 0;
      int is_rel_eq =
          (pk == CDD_TOKEN_ASSIGN && cond_s >= 2 &&
           toks[cond_s - 2].offset + 1 == pt->offset &&
           ((int)(toks[cond_s - 2].kind == CDD_TOKEN_LT) |
            (int)(toks[cond_s - 2].kind == CDD_TOKEN_GT)) &&
           !(cond_s >= 3 &&
             toks[cond_s - 3].offset + 1 == toks[cond_s - 2].offset &&
             toks[cond_s - 3].kind == toks[cond_s - 2].kind));
      rc = c_low_is_pp_tok(pt, &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pp || (!is_rel_eq && pk == CDD_TOKEN_ASSIGN) ||
          ((int)(pk == CDD_TOKEN_SEMICOLON) | (int)(pk == CDD_TOKEN_COMMA) |
           (int)(pk == CDD_TOKEN_COLON) | (int)(pt->start[0] == '?') |
           (int)(pk == CDD_TOKEN_KEYWORD_RETURN)) ||
          (pt->length == 4 && memcmp(pt->start, "case", 4) == 0)) {
        break;
      }
    }
    cond_s--;
  }
  rc = c_low_next_nz(toks, cond_s, q_idx, &cond_s);
  if (rc != CDD_C_SUCCESS || cond_s >= q_idx)
    return rc;
  rc = c_low_eval_const_int_expr(ctx, mac_tab, sc, toks, cond_s, q_idx, 0,
                                 &cval, &cok);
  if (rc != CDD_C_SUCCESS || !cok)
    return rc;

  for (k = q_idx + 1; k < n; k++) {
    int dlt;
    if (toks[k].length == 0)
      continue;
    dlt = C_LOW_TOK_NEST_DELTA(toks[k].kind);
    if (dlt < 0 && pd_r == 0)
      break;
    pd_r += dlt;
    if (dlt == 0 && pd_r == 0) {
      if (toks[k].start[0] == '?') {
        qd_r++;
      } else if (toks[k].kind == CDD_TOKEN_COLON) {
        if (qd_r == 0) {
          col_i = k;
          break;
        }
        qd_r--;
      } else if (toks[k].kind == CDD_TOKEN_SEMICOLON) {
        break;
      }
    }
  }
  if (col_i >= n)
    return CDD_C_SUCCESS;

  pd_r = 0;
  qd_r = 0;
  rhs_e = col_i + 1;
  while (rhs_e < n) {
    if (toks[rhs_e].length > 0) {
      enum cdd_token_kind_t rk = toks[rhs_e].kind;
      int dlt = C_LOW_TOK_NEST_DELTA(rk);
      if (dlt < 0 && pd_r == 0)
        break;
      pd_r += dlt;
      if (dlt == 0 && pd_r == 0) {
        if (toks[rhs_e].start[0] == '?') {
          qd_r++;
        } else if (rk == CDD_TOKEN_COLON) {
          if (qd_r == 0)
            break;
          qd_r--;
        } else if ((int)(rk == CDD_TOKEN_COMMA) |
                   (int)(rk == CDD_TOKEN_SEMICOLON)) {
          break;
        }
      }
    }
    rhs_e++;
  }

  live_s = (cval != 0) ? (q_idx + 1) : (col_i + 1);
  live_e = (cval != 0) ? col_i : rhs_e;
  rc = c_low_next_nz(toks, live_s, live_e, &live_s);
  if (rc != CDD_C_SUCCESS || live_s >= live_e)
    return rc;
  rc = c_low_span_has_jump_or_pp(toks, cond_s, rhs_e, 0, &has_pp);
  if (rc != CDD_C_SUCCESS || has_pp)
    return rc;

  rc = c_low_slice_text_dup(toks, live_s, live_e, &live_txt);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memset(&sb, 0, sizeof(sb));
  rc = c_low_sb_append_n(&sb, 3, "(", live_txt, ")");
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(live_txt);
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  C_CDD_FREE(live_txt);
  rc = c_low_replace_span(ctx->tree, cond_s, rhs_e - 1, sb.data);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  return c_low_sb_free(&sb);
}

/**
 * @brief Executes constant-zero dead-branch elimination across `<const> ? a :
 * b` (innermost-first right-to-left), standalone `while (0)`, and `if
 * (<const>)` without requiring full-TU reparsing.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] mac_tab Collected TU and `-I` `#define` macro table.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_lower_const_zero_dce_run(
    struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab) {
  cdd_cst_tree_t *tree = ctx->tree;
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  size_t i;
  int brace_d = 0;
  int pp_save_d[16];
  int pp_d = 0;
  size_t do_whiles[32];
  size_t num_dw = 0;
  cdd_c_error_t rc;

  /* Pass 1: Right-to-left constant ternary folding (`0 ? dead : live`) */
  for (i = n; i-- > 0;) {
    const cdd_token_t *qt = &toks[i];
    if (qt->length == 1 && qt->start[0] == '?') {
      const cdd_cst_scope_t *sc = ctx->sem_env->global_scope;
      rc = c_low_scope_at_tok(ctx, sc, i, &sc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_try_dce_ternary(ctx, mac_tab, sc, i);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  /* Pass 2: Left-to-right `do`, `while (0)`, and `if (<const>)` pruning */
  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    enum cdd_token_kind_t tk = t->kind;
    const cdd_cst_scope_t *sc = ctx->sem_env->global_scope;

    if (t->length == 0)
      continue;
    if ((int)(tk == CDD_TOKEN_PREPROC_IFDEF) |
        (int)(tk == CDD_TOKEN_PREPROC_IFNDEF)) {
      pp_save_d[pp_d & 15] = brace_d;
      pp_d++;
      continue;
    }
    if ((int)(tk == CDD_TOKEN_PREPROC_ELSE) |
        (int)(tk == CDD_TOKEN_PREPROC_ELIF)) {
      if (pp_d > 0 && brace_d > pp_save_d[(pp_d - 1) & 15])
        brace_d = pp_save_d[(pp_d - 1) & 15];
      continue;
    }
    if (tk == CDD_TOKEN_PREPROC_ENDIF) {
      pp_d -= (pp_d > 0);
      continue;
    }
    if (tk == CDD_TOKEN_LBRACE) {
      brace_d++;
      continue;
    }
    if (tk == CDD_TOKEN_RBRACE) {
      brace_d -= (brace_d > 0);
      if (brace_d == 0)
        num_dw = 0;
      continue;
    }

    if (brace_d > 0 && t->length == 2 && memcmp(t->start, "do", 2) == 0) {
      size_t body_e = 0, look = 0;
      rc = c_low_find_stmt_end(toks, i + 1, n, &body_e);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_next_code_tok(toks, body_e, n, &look);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (look < n && toks[look].length == 5 &&
          memcmp(toks[look].start, "while", 5) == 0 && num_dw < 32) {
        do_whiles[num_dw++] = look;
      }
      continue;
    }

    if (brace_d > 0 && t->length == 5 && memcmp(t->start, "while", 5) == 0) {
      size_t di, lp = 0;
      int is_dw = 0;
      for (di = 0; di < num_dw; di++) {
        if (do_whiles[di] == i) {
          is_dw = 1;
          break;
        }
      }
      if (is_dw)
        continue;
      rc = c_low_next_nz(toks, i + 1, n, &lp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (lp < n && toks[lp].kind == CDD_TOKEN_LPAREN) {
        size_t rp = 0;
        rc = c_low_find_matching_delim(toks, lp, n, &rp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rp < n && rp > lp + 1) {
          long cval = 1;
          int cok = 0;
          rc = c_low_scope_at_tok(ctx, sc, i, &sc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_eval_const_int_expr(ctx, mac_tab, sc, toks, lp + 1, rp, 0,
                                         &cval, &cok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (cok && cval == 0) {
            size_t body_e = 0, body_s = 0;
            rc = c_low_find_stmt_end(toks, rp + 1, n, &body_e);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_next_code_tok(toks, rp + 1, body_e, &body_s);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (body_s < body_e) {
              int unsafe = 0;
              rc = c_low_span_has_jump_or_pp(toks, i, body_e, 1, &unsafe);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (!unsafe) {
                rc = c_low_replace_span(tree, i, body_e - 1, "{}");
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
          }
        }
      }
      continue;
    }

    if (brace_d > 0 && tk == CDD_TOKEN_KEYWORD_IF) {
      size_t lp = 0;
      rc = c_low_next_nz(toks, i + 1, n, &lp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (lp < n && toks[lp].kind == CDD_TOKEN_LPAREN) {
        size_t rp = 0;
        rc = c_low_find_matching_delim(toks, lp, n, &rp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rp < n && rp > lp + 1) {
          long cval = 0;
          int cok = 0;
          rc = c_low_scope_at_tok(ctx, sc, i, &sc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_eval_const_int_expr(ctx, mac_tab, sc, toks, lp + 1, rp, 0,
                                         &cval, &cok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (cok) {
            size_t then_e = 0, then_s = 0;
            rc = c_low_find_stmt_end(toks, rp + 1, n, &then_e);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_next_code_tok(toks, rp + 1, then_e, &then_s);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (then_s < then_e) {
              size_t look = 0;
              int has_else;
              rc = c_low_next_code_tok(toks, then_e, n, &look);
              if (rc != CDD_C_SUCCESS)
                return rc;
              has_else =
                  (look < n && toks[look].kind == CDD_TOKEN_KEYWORD_ELSE);
              if (cval == 0) {
                if (has_else) {
                  size_t else_e = 0, else_s = 0;
                  rc = c_low_find_stmt_end(toks, look + 1, n, &else_e);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = c_low_next_code_tok(toks, look + 1, else_e, &else_s);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (else_s < else_e) {
                    int u1 = 0, u2 = 0;
                    rc = c_low_span_has_jump_or_pp(toks, i, look + 1, 1, &u1);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    rc = c_low_span_has_jump_or_pp(toks, i, else_e, 0, &u2);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    if (!(u1 | u2)) {
                      rc = c_low_replace_span(tree, i, look, "");
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                    }
                  }
                } else {
                  int u1 = 0;
                  rc = c_low_span_has_jump_or_pp(toks, i, then_e, 1, &u1);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (!u1) {
                    rc = c_low_replace_span(tree, i, then_e - 1, "{}");
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                }
              } else if (has_else) {
                size_t else_e = 0, else_s = 0;
                rc = c_low_find_stmt_end(toks, look + 1, n, &else_e);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = c_low_next_code_tok(toks, look + 1, else_e, &else_s);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (else_s < else_e) {
                  int u1 = 0, u2 = 0;
                  rc = c_low_span_has_jump_or_pp(toks, look, else_e, 1, &u1);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = c_low_span_has_jump_or_pp(toks, i, else_e, 0, &u2);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (!(u1 | u2)) {
                    int braced = (toks[then_s].kind == CDD_TOKEN_LBRACE);
                    rc = c_low_replace_span(tree, i, rp, braced ? "" : "{");
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    rc = c_low_replace_span(tree, then_e, else_e - 1,
                                            braced ? "" : "}");
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    if (!braced) {
                      toks[then_e].kind = CDD_TOKEN_RBRACE;
                      brace_d++;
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

/*
 * @brief Eliminates label-free constant-zero dead branches (`if (0)`,
 * `if (!ENABLE_FOO)`, `if (1) ... else ...`, standalone `while (0)`, and
 * constant ternary `0 ? dead : live` / `1 ? live : dead`) for non-optimizing
 * compilers (`MSVC /Od`, `/RTC1`, `OpenWatcom -od`).
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_lower_const_zero_dce(struct c_lowering_ctx_t *ctx) {
  int may_have = 0;
  struct c_low_macro_tab_t mac_tab;
  cdd_c_error_t rc;

  rc = c_low_tu_may_have_dce(ctx->tree->base_tokens->tokens,
                             ctx->tree->base_tokens->size, &may_have);
  if (rc != CDD_C_SUCCESS || !may_have)
    return rc;

  memset(&mac_tab, 0, sizeof(mac_tab));
  rc = c_low_collect_tu_macros_ctx(ctx, ctx->tree->base_tokens->tokens,
                                   ctx->tree->base_tokens->size, &mac_tab);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = c_lower_const_zero_dce_run(ctx, &mac_tab);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_macro_tab_free(&mac_tab));
  }
  return c_low_macro_tab_free(&mac_tab);
}
