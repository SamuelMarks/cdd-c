/**
 * @file c_lowering_strbuf.c
 * @brief Dynamic string buffer, token classification, CST span helpers, and
 * UTF-8 comment trivia sanitization.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_modern_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_strbuf.c`. */
#define C_LOW_FILE_SALT 0x11000
#endif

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

/*
 * @brief Appends a string fragment into `buf`.
 *
 * @param[in,out] buf Destination buffer.
 * @param[in,out] io_len Current string length in `buf`.
 * @param[in] str Fragment to append.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t(c_low_buf_cat)(char *buf, size_t *io_len,
                                        const char *str) {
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

/*
 * @brief Checks whether token `t`'s bounded slice contains `needle`.
 *
 * @param[in] t Token to inspect.
 * @param[in] needle Substring to match.
 * @param[out] out_has Receives 1 if found within `t->length`, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t(c_low_tok_contains)(const cdd_token_t *t,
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

/*
 * @brief Strips whitespace and newline trivia nodes while preserving comments.
 *
 * @param[in,out] head_ptr Address of trivia list head pointer.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t(c_low_strip_ws_trivia)(cdd_trivia_t **head_ptr) {
  cdd_trivia_t *cur = *head_ptr;
  cdd_trivia_t *prev = NULL;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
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

/*
 * @brief Locates a token's owning CST node if still attached to `root`.
 *
 * @param[in] root Root CST node.
 * @param[out] tok Target token pointer.
 * @param[out] out_idx Child index in `*out_parent`.
 * @param[out] out_parent Owning parent node, or NULL if detached.
 * @return CDD_C_SUCCESS on completion, or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t(c_low_opt_find_node)(cdd_cst_node_t *root,
                                              cdd_token_t *tok, size_t *out_idx,
                                              cdd_cst_node_t **out_parent) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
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

/**
 * @brief Appends `slen` raw bytes from `str` onto dynamic string buffer `sb`
 * without step-level fault injection.
 *
 * @param[in,out] sb Target dynamic string buffer.
 * @param[in] str Source character bytes.
 * @param[in] slen Number of bytes to append.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t c_low_sb_write_raw(struct c_low_strbuf_t *sb,
                                        const char *str, size_t slen) {
  if (sb->err != CDD_C_SUCCESS)
    return sb->err;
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
 * @brief Appends `slen` bytes from `str` onto dynamic string buffer `sb`.
 *
 * @param[in,out] sb Target dynamic string buffer.
 * @param[in] str Source character bytes.
 * @param[in] slen Number of bytes to append.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
cdd_c_error_t(c_low_sb_append_len)(struct c_low_strbuf_t *sb, const char *str,
                                   size_t slen) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    sb->err = CDD_C_ERROR_MEMORY;
  }
#endif
  return c_low_sb_write_raw(sb, str, slen);
}

/*
 * @brief Appends a NUL-terminated string `str` onto dynamic string buffer `sb`.
 *
 * @param[in,out] sb Target dynamic string buffer.
 * @param[in] str Null-terminated string to append.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
cdd_c_error_t(c_low_sb_append)(struct c_low_strbuf_t *sb, const char *str) {
  return (c_low_sb_append_len)(sb, str, strlen(str));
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
#ifdef CDD_BUILD_TESTS
    if (i == 0 && g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
      sb->err = CDD_C_ERROR_MEMORY;
    }
#endif
    rc = c_low_sb_write_raw(sb, s, strlen(s));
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
cdd_c_error_t(c_low_sb_append_int)(struct c_low_strbuf_t *sb, int val) {
  char ib[32];
  CDD_SNPRINTF(ib, sizeof(ib), "%d", val);
  return (c_low_sb_append_len)(sb, ib, strlen(ib));
}

/*
 * @brief Releases heap memory owned by dynamic string buffer `sb`.
 *
 * @param[in,out] sb Dynamic string buffer to free.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t(c_low_sb_free)(struct c_low_strbuf_t *sb) {
  if (sb->data != NULL) {
    C_CDD_FREE(sb->data);
    sb->data = NULL;
  }
  sb->len = 0;
  sb->cap = 0;
  sb->err = CDD_C_SUCCESS;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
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
  if (CDD_STEP_FAIL_TRIGGERED())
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
    if (toks[k].length == 0 ||
        (toks[k].kind == CDD_TOKEN_OTHER && toks[k].length == 1 &&
         toks[k].start[0] == '\\'))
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
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_format_slice`. */
#define c_low_format_slice(toks, s, e_excl, buf, cap, out_total)               \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_format_slice((toks), (s), (e_excl), (buf), (cap), (out_total)))
#endif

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
cdd_c_error_t(c_low_slice_text_dup)(const cdd_token_t *toks, size_t s,
                                    size_t e_excl, char **out_str) {
  size_t req = 0;
  char *buf = NULL;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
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
cdd_c_error_t(c_low_find_stmt_end)(const cdd_token_t *toks, size_t stmt_s,
                                   size_t limit, size_t *out_end) {
  size_t cur = stmt_s;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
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

/**
 * @brief Wipes an already-located CST token `(p_node, c_idx)` to empty text
 * without re-scanning `tree->root`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Base token entry to clear.
 * @param[in,out] p_node Owning CST parent node.
 * @param[in] c_idx Child index of `tok` inside `p_node`.
 * @param[in] check_rep_fault Non-zero to decrement `g_gnu_replace_fail`.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t c_low_wipe_located_tok(cdd_cst_tree_t *tree,
                                            cdd_token_t *tok,
                                            cdd_cst_node_t *p_node,
                                            size_t c_idx, int check_rep_fault) {
  cdd_token_t *active_tok = p_node->children[c_idx].val.token;
  cdd_token_t *n_tok = NULL;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (check_rep_fault && g_gnu_replace_fail > 0 && --g_gnu_replace_fail == 0)
    return CDD_C_ERROR_MEMORY;
#endif
  rc = cdd_cst_create_token_len(tree, CDD_TOKEN_OTHER, "", 0, &n_tok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  n_tok->line = active_tok->line;
  n_tok->column = active_tok->column;
  n_tok->offset = active_tok->offset;
  n_tok->leading_trivia = active_tok->leading_trivia;
  n_tok->trailing_trivia = active_tok->trailing_trivia;
  active_tok->leading_trivia = NULL;
  active_tok->trailing_trivia = NULL;
  tok->kind = CDD_TOKEN_OTHER;
  tok->start = (const uint8_t *)"";
  tok->length = 0;
  if (check_rep_fault) {
    rc = cdd_cst_replace_token_child(p_node, c_idx, n_tok);
    if (rc != CDD_C_SUCCESS)
      return rc;
  } else {
    p_node->children[c_idx].val.token = n_tok;
  }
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
  int first_wiped = 1;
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
    rc = c_low_wipe_located_tok(tree, &tree->base_tokens->tokens[w], p_node,
                                c_idx, first_wiped);
    if (rc != CDD_C_SUCCESS)
      return rc;
    first_wiped = 0;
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
  if (CDD_STEP_FAIL_TRIGGERED())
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
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_sanitize_utf8_bytes`. */
#define c_low_sanitize_utf8_bytes(tree, src, len, out_pooled, out_len)         \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_sanitize_utf8_bytes((tree), (src), (len), (out_pooled),  \
                                          (out_len)))
#endif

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

/*
 * @brief Recursively sanitizes invalid UTF-8 bytes in comment trivia attached
 * to all tokens under `node`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] node Current CST node.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_low_sanitize_node_utf8(cdd_cst_tree_t *tree,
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

/*
 * @brief Checks whether `s[p..len)` begins a C block or line comment.
 *
 * @param[in] s Character buffer.
 * @param[in] p Candidate start offset.
 * @param[in] len Buffer length.
 * @param[out] out_is_cmt Receives 1 if `s[p..p+1]` opens a C comment, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t(c_low_starts_comment)(const char *s, size_t p,
                                               size_t len, int *out_is_cmt) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_cmt =
      (p + 1 < len && s[p] == '/' && (s[p + 1] == '*' || s[p + 1] == '/')) ? 1
                                                                           : 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Sanitizes invalid UTF-8 bytes inside trailing line or block
 * comments embedded inside a `#...` preprocessor directive token.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] tok Preprocessor directive token.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_low_sanitize_pp_comment_utf8(cdd_cst_tree_t *tree,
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
