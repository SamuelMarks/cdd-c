/**
 * @file c_lowering_legacy.c
 * @brief Legacy MSVC (2005-2017) and strict ISO C89 CST lowering passes.
 */

/* clang-format off */
#include "c_lowering_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_legacy.c`. */
#define C_LOW_FILE_SALT 0x20000
#endif

/**
 * @brief Anonymous `struct`/`union` member mapping entry for strict ISO C89
 * lowering (`owner.member` -> `owner.__anon_N.member`).
 */
struct c_low_anon_map_t {
  char owner_tag[96]; /**< Enclosing struct/union tag (if named) */
  char owner_td[96];  /**< Enclosing typedef alias (if typedef'd) */
  char member[96];    /**< Direct or nested anonymous member identifier */
  char path[192];     /**< Replacement field chain (e.g. `__anon_0.score`) */
};

/**
 * @brief Checks whether `sym` is a non-NULL struct/union symbol with at least
 * one known field.
 *
 * @param[in] sym Candidate struct/union symbol (may be NULL).
 * @param[out] out_has Receives 1 if `sym != NULL && sym->fields != NULL`, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_sym_has_fields(const cdd_cst_symbol_t *sym,
                                          int *out_has) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has = (sym != NULL && sym->fields != NULL) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Advances `ee` past a trailing `,` token if `ee < limit` and
 * `toks[ee]` is `CDD_TOKEN_COMMA`.
 *
 * @param[in] toks Base token array.
 * @param[in] ee Exclusive item end index.
 * @param[in] limit Exclusive upper bound.
 * @param[out] out_next Receives `ee + 1` if `toks[ee]` is a comma before
 * `limit`, else `ee`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_step_past_comma(const cdd_token_t *toks, size_t ee,
                                           size_t limit, size_t *out_next) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_next = (ee < limit && toks[ee].kind == CDD_TOKEN_COMMA) ? (ee + 1) : ee;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_step_past_comma`. */
#define c_low_step_past_comma(toks, ee, limit, out_next)                       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_step_past_comma((toks), (ee), (limit), (out_next)))
#endif

/**
 * @brief Checks whether `tok` is an empty wiped token, a `,` separator, or a
 * `#...` preprocessor directive inside an initializer list.
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_sep Receives 1 if separator, wiped token, or directive; 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_is_init_sep_or_pp(const cdd_token_t *tok,
                                             int *out_is_sep) {
  int is_pp = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (tok->length == 0 || tok->kind == CDD_TOKEN_COMMA) {
    *out_is_sep = 1;
    return CDD_C_SUCCESS;
  }
  rc = c_low_is_pp_tok(tok, &is_pp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  *out_is_sep = is_pp ? 1 : 0;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_init_sep_or_pp`. */
#define c_low_is_init_sep_or_pp(tok, out_is_sep)                               \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_init_sep_or_pp((tok), (out_is_sep)))
#endif

/**
 * @brief Checks whether `toks[vs..ve)` is a single `IDENT(...)` call expression
 * spanning the entire item.
 *
 * @param[in] toks Base token array.
 * @param[in] vs Inclusive item start index.
 * @param[in] ve Exclusive item end index.
 * @param[out] out_is_call Receives 1 if `toks[vs..ve)` is a single `IDENT(...)`
 * call, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_is_whole_call_item(const cdd_token_t *toks,
                                              size_t vs, size_t ve,
                                              int *out_is_call) {
  int is_id = 0;
  size_t md = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_call = 0;
  if (vs + 2 >= ve)
    return CDD_C_SUCCESS;
  rc = c_low_is_ident_tok(&toks[vs], &is_id);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!is_id || toks[vs + 1].kind != CDD_TOKEN_LPAREN ||
      toks[ve - 1].kind != CDD_TOKEN_RPAREN) {
    return CDD_C_SUCCESS;
  }
  rc = c_low_find_matching_delim(toks, vs + 1, ve, &md);
  if (rc != CDD_C_SUCCESS)
    return rc;
  *out_is_call = (md == ve - 1) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans forward from `start` up to `ve` to find a top-level `=`
 * assignment token outside nested `(...)`, `[...]`, or `{...}`.
 *
 * @param[in] toks Base token array.
 * @param[in] start Starting token index.
 * @param[in] ve Exclusive upper bound.
 * @param[out] out_eq Receives index of top-level `=`, or `ve` if none.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_find_top_assign(const cdd_token_t *toks,
                                           size_t start, size_t ve,
                                           size_t *out_eq) {
  size_t eq_k = start;
  int dpd = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (eq_k < ve) {
    int dlt = C_LOW_TOK_NEST_DELTA(toks[eq_k].kind);
    if (dlt != 0)
      dpd += dlt;
    else if (dpd == 0 && toks[eq_k].kind == CDD_TOKEN_ASSIGN)
      break;
    eq_k++;
  }
  *out_eq = eq_k;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `tok` is `struct`, `union`, or `enum`.
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_tag Receives 1 if `struct`, `union`, or `enum`, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_is_tag_kw(const cdd_token_t *tok, int *out_is_tag) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_tag = (tok->kind == CDD_TOKEN_KEYWORD_STRUCT) ||
                (tok->length == 5 && memcmp(tok->start, "union", 5) == 0) ||
                (tok->length == 4 && memcmp(tok->start, "enum", 4) == 0);
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_tag_kw`. */
#define c_low_is_tag_kw(tok, out_is_tag)                                       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_tag_kw((tok), (out_is_tag)))
#endif

/*
 * @brief Inserts `ins` immediately after the opening `{` character of `tok`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Opening `{` token.
 * @param[in] ins Text to insert right after `{`.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t c_low_insert_after_lbrace(cdd_cst_tree_t *tree, cdd_token_t *tok,
                                        const char *ins) {
  size_t ilen = strlen(ins);
  size_t tail = tok->length - 1;
  char *buf = NULL;
  const char *pooled = NULL;
  cdd_c_error_t rc;
  rc = gnu_malloc(1 + ilen + tail + 1, (void **)&buf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  buf[0] = '{';
  memcpy(buf + 1, ins, ilen);
  if (tail > 0)
    memcpy(buf + 1 + ilen, tok->start + 1, tail);
  buf[1 + ilen + tail] = '\0';
  rc = cdd_pool_string_safe(tree, buf, &pooled);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(buf);
    return rc;
  }
  C_CDD_FREE(buf);
  return replace_token_with_text(tree, tok, tok->kind, pooled, 1 + ilen + tail);
}

/**
 * @brief Duplicates `len` bytes from `src` into a NUL-terminated heap string.
 *
 * @param[in] src Source character pointer.
 * @param[in] len Number of bytes to copy.
 * @param[out] out_dup Receives heap-allocated NUL-terminated copy.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t c_low_strndup_heap(const char *src, size_t len,
                                        char **out_dup) {
  char *p = NULL;
  cdd_c_error_t rc;
  *out_dup = NULL;
  rc = gnu_malloc(len + 1, (void **)&p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (len > 0)
    memcpy(p, src, len);
  p[len] = '\0';
  *out_dup = p;
  return CDD_C_SUCCESS;
}

/*
 * @brief Frees all heap allocations inside a `c_low_macro_tab_t`.
 *
 * @param[in,out] tab Macro table to release.
 * @return CDD_C_SUCCESS.
 */
cdd_c_error_t c_low_macro_tab_free(struct c_low_macro_tab_t *tab) {
  size_t i, j;
  if (!tab->items)
    return CDD_C_SUCCESS;
  for (i = 0; i < tab->count; i++) {
    C_CDD_FREE(tab->items[i].name);
    C_CDD_FREE(tab->items[i].body);
    for (j = 0; j < tab->items[i].num_params; j++) {
      C_CDD_FREE(tab->items[i].params[j]);
    }
    C_CDD_FREE(tab->items[i].params);
  }
  C_CDD_FREE(tab->items);
  tab->items = NULL;
  tab->count = 0;
  tab->cap = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Releases heap buffers owned by an array of `count` `c_low_strbuf_t`
 * elements and frees `arr`.
 *
 * @param[in,out] arr Pointer to dynamic string buffer array (may be NULL).
 * @param[in] count Number of elements in `arr`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_sb_array_free(struct c_low_strbuf_t *arr,
                                         size_t count) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (!arr)
    return CDD_C_SUCCESS;
  for (i = 0; i < count; i++) {
    rc = CDD_C_FIRST_ERR(rc, c_low_sb_free(&arr[i]));
  }
  C_CDD_FREE(arr);
  return rc;
}

/**
 * @brief Parses a single `#define` directive token and appends or updates its
 * entry in `tab`.
 *
 * @param[in,out] tab Destination macro table.
 * @param[in] tok Preprocessor `#define` token.
 * @param[in] tok_idx Index of `tok` in `tree->base_tokens`.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t c_low_add_define_tok(struct c_low_macro_tab_t *tab,
                                          const cdd_token_t *tok,
                                          size_t tok_idx) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 0;
  size_t nm_s, nm_e;
  int is_func = 0;
  int is_var = 0;
  char **params = NULL;
  size_t nparams = 0;
  size_t pcap = 0;
  struct c_low_strbuf_t body_sb;
  char *nm_dup = NULL;
  char *body_dup = NULL;
  size_t idx;
  cdd_c_error_t rc;

  memset(&body_sb, 0, sizeof(body_sb));
  rc = c_low_skip_hspace(s, 1, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_skip_hspace(s, p + 6, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  nm_s = p;
  while (p < len && C_LOW_IS_ID_CHAR(s[p]))
    p++;
  nm_e = p;

  /* Function-like macro `NAME(...)` has `(` immediately after `NAME` */
  if (p < len && s[p] == '(') {
    is_func = 1;
    p++;
    while (p < len && s[p] != ')') {
      size_t ps, pe;
      while (p < len && strchr(" \t\\\r\n,", s[p]) != NULL)
        p++;
      if (p < len && s[p] == ')')
        break;
      ps = p;
      while (p < len && C_LOW_IS_ID_CHAR(s[p]))
        p++;
      pe = p;
      if (pe > ps) {
        char *pdup = NULL;
        if (nparams == pcap) {
          size_t ncap = pcap == 0 ? 4 : pcap * 2;
          char **narr = NULL;
          rc = gnu_malloc(ncap * sizeof(char *), (void **)&narr);
          if (rc != CDD_C_SUCCESS)
            goto fail;
          if (nparams > 0)
            memcpy(narr, params, nparams * sizeof(char *));
          C_CDD_FREE(params);
          params = narr;
          pcap = ncap;
        }
        rc = c_low_strndup_heap(s + ps, pe - ps, &pdup);
        if (rc != CDD_C_SUCCESS)
          goto fail;
        params[nparams++] = pdup;
      } else {
        if (s[p] == '.')
          is_var = 1;
        p++;
      }
    }
    if (p < len)
      p++;
  }

  /* Extract replacement body, stripping `\` line continuations and comments */
  rc = c_low_skip_hspace(s, p, len, &p);
  if (rc != CDD_C_SUCCESS)
    goto fail;
  while (p < len) {
    if (p + 1 < len && s[p] == '\\' && (s[p + 1] == '\n' || s[p + 1] == '\r')) {
      p += (s[p + 1] == '\r' && p + 2 < len && s[p + 2] == '\n') ? 3 : 2;
      rc = c_low_sb_append_len(&body_sb, " ", 1);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      continue;
    }
    if (p + 1 < len && s[p] == '/' && s[p + 1] == '*') {
      p += 2;
      while (p + 1 < len && !(s[p] == '*' && s[p + 1] == '/'))
        p++;
      p = (p + 1 < len) ? (p + 2) : len;
      rc = c_low_sb_append_len(&body_sb, " ", 1);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      continue;
    }
    if (p + 1 < len && s[p] == '/' && s[p + 1] == '/') {
      break;
    }
    rc = c_low_sb_append_len(&body_sb, s + p, 1);
    if (rc != CDD_C_SUCCESS)
      goto fail;
    p++;
  }
  {
    size_t lead = 0;
    while (lead < body_sb.len &&
           (body_sb.data[lead] == ' ' || body_sb.data[lead] == '\t')) {
      lead++;
    }
    while (body_sb.len > lead && (body_sb.data[body_sb.len - 1] == ' ' ||
                                  body_sb.data[body_sb.len - 1] == '\t')) {
      body_sb.len--;
    }
    rc = c_low_strndup_heap(s + nm_s, nm_e - nm_s, &nm_dup);
    if (rc != CDD_C_SUCCESS)
      goto fail;
    rc = c_low_strndup_heap(body_sb.data ? (body_sb.data + lead) : "",
                            body_sb.len - lead, &body_dup);
    if (rc != CDD_C_SUCCESS)
      goto fail;
  }
  rc = c_low_sb_free(&body_sb);
  if (rc != CDD_C_SUCCESS)
    goto fail;

  /* Replace existing macro with same name if redefined */
  for (idx = 0; idx < tab->count; idx++) {
    if (strcmp(tab->items[idx].name, nm_dup) == 0) {
      size_t j;
      C_CDD_FREE(tab->items[idx].name);
      C_CDD_FREE(tab->items[idx].body);
      for (j = 0; j < tab->items[idx].num_params; j++)
        C_CDD_FREE(tab->items[idx].params[j]);
      C_CDD_FREE(tab->items[idx].params);
      tab->items[idx].name = nm_dup;
      tab->items[idx].is_func = is_func;
      tab->items[idx].is_variadic = is_var;
      tab->items[idx].params = params;
      tab->items[idx].num_params = nparams;
      tab->items[idx].body = body_dup;
      tab->items[idx].def_tok_idx = tok_idx;
      return CDD_C_SUCCESS;
    }
  }

  if (tab->count == tab->cap) {
    size_t ncap = tab->cap == 0 ? 16 : tab->cap * 2;
    struct c_low_tu_macro_t *narr = NULL;
    rc = gnu_malloc(ncap * sizeof(*narr), (void **)&narr);
    if (rc != CDD_C_SUCCESS)
      goto fail;
    if (tab->count > 0)
      memcpy(narr, tab->items, tab->count * sizeof(*narr));
    C_CDD_FREE(tab->items);
    tab->items = narr;
    tab->cap = ncap;
  }
  tab->items[tab->count].name = nm_dup;
  tab->items[tab->count].is_func = is_func;
  tab->items[tab->count].is_variadic = is_var;
  tab->items[tab->count].params = params;
  tab->items[tab->count].num_params = nparams;
  tab->items[tab->count].body = body_dup;
  tab->items[tab->count].def_tok_idx = tok_idx;
  tab->count++;
  return CDD_C_SUCCESS;

fail: {
  size_t j;
  for (j = 0; j < nparams; j++)
    C_CDD_FREE(params[j]);
  C_CDD_FREE(params);
  C_CDD_FREE(nm_dup);
  C_CDD_FREE(body_dup);
}
  return cdd_c_keep_err(rc, c_low_sb_free(&body_sb));
}

/**
 * @brief Removes a macro entry matching `#undef NAME` from `tab`.
 *
 * @param[in,out] tab Target macro table.
 * @param[in] tok Preprocessor `#undef` token.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_remove_undef_tok(struct c_low_macro_tab_t *tab,
                                            const cdd_token_t *tok) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 0, ns, ne, i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_skip_hspace(s, 1, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_skip_hspace(s, p + 5, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  ns = p;
  while (p < len && C_LOW_IS_ID_CHAR(s[p]))
    p++;
  ne = p;
  for (i = 0; ne > ns && i < tab->count; i++) {
    if (strlen(tab->items[i].name) == ne - ns &&
        memcmp(tab->items[i].name, s + ns, ne - ns) == 0) {
      size_t j;
      C_CDD_FREE(tab->items[i].name);
      C_CDD_FREE(tab->items[i].body);
      for (j = 0; j < tab->items[i].num_params; j++)
        C_CDD_FREE(tab->items[i].params[j]);
      C_CDD_FREE(tab->items[i].params);
      if (i + 1 < tab->count) {
        memmove(&tab->items[i], &tab->items[i + 1],
                (tab->count - i - 1) * sizeof(tab->items[0]));
      }
      tab->count--;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Extracts the header path and quote kind from a `#include` token.
 *
 * @param[in] tok `#include` / `#include_next` directive token.
 * @param[out] out_hdr Destination buffer for header relative path.
 * @param[in] hdr_cap Capacity of `out_hdr`.
 * @param[out] out_quoted Set to 1 for `"..."`, 0 for `<...>`.
 * @param[out] out_ok Set to 1 if a valid header path was extracted.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_parse_include_tok(const cdd_token_t *tok,
                                                        char *out_hdr,
                                                        size_t hdr_cap,
                                                        int *out_quoted,
                                                        int *out_ok) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 0;
  char end_ch;
  size_t hs;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_quoted = 0;
  *out_ok = 0;
  out_hdr[0] = '\0';
  while (p < len && s[p] != '"' && s[p] != '<')
    p++;
  if (p >= len)
    return CDD_C_SUCCESS;
  *out_quoted = (s[p] == '"') ? 1 : 0;
  end_ch = *out_quoted ? '"' : '>';
  hs = ++p;
  while (p < len && s[p] != end_ch)
    p++;
  if (p < len && p > hs && (p - hs) < hdr_cap) {
    memcpy(out_hdr, s + hs, p - hs);
    out_hdr[p - hs] = '\0';
    *out_ok = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Recursively collects `#define` directives from a reachable local or
 * `-I` header (up to 6 hops, deduplicated by canonical path) into `tab`.
 *
 * @param[in] rel_hdr Included header path.
 * @param[in] is_quoted Non-zero for `"..."` includes.
 * @param[in] cur_dir Optional directory of the including file.
 * @param[in] cfg Optional transform configuration providing `include_dirs`.
 * @param[in] hop Current recursion hop (`0..5`).
 * @param[in,out] visited Dynamic array of visited canonical header paths.
 * @param[in,out] num_visited Number of visited paths.
 * @param[in,out] cap_visited Capacity of `*visited`.
 * @param[in,out] tab Destination macro table.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_collect_hdr_macros_rec(
    const char *rel_hdr, int is_quoted, const char *cur_dir,
    const cdd_transform_config_t *cfg, int hop, char ***visited,
    size_t *num_visited, size_t *cap_visited, struct c_low_macro_tab_t *tab) {
  size_t use_cur =
      (is_quoted && cur_dir != NULL && cur_dir[0] != '\0') ? 1u : 0u;
  size_t n_inc = (cfg->include_dirs != NULL) ? cfg->num_include_dirs : 0u;
  size_t total_d = use_cur + n_inc;
  size_t di;
  cdd_c_error_t rc;

  for (di = 0; di < total_d; di++) {
    const char *dir_p =
        (use_cur && di == 0) ? cur_dir : cfg->include_dirs[di - use_cur];
    char *raw_j = NULL;
    char *norm_j = NULL;
    size_t vi;
    int seen = 0;
    if (dir_p[0] == '\0')
      continue;
    rc = fs_path_join(dir_p, rel_hdr, &raw_j);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = fs_path_normalize(raw_j, &norm_j);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(raw_j);
      return rc;
    }
    C_CDD_FREE(raw_j);
    for (vi = 0; vi < *num_visited; vi++) {
      if (strcmp((*visited)[vi], norm_j) == 0) {
        seen = 1;
        break;
      }
    }
    if (seen) {
      C_CDD_FREE(norm_j);
      return CDD_C_SUCCESS;
    }
#if defined(_MSC_VER)
    if (_access(norm_j, 0) == 0) {
#else
    if (access(norm_j, F_OK) == 0) {
#endif
      char *hsrc = NULL;
      size_t hsz = 0;
      char *sub_dir = NULL;
      cdd_token_list_t *hlist = NULL;
      size_t hi;
      if (*num_visited == *cap_visited) {
        size_t ncap = (*cap_visited == 0) ? 2u : (*cap_visited * 2u);
        char **narr = NULL;
        rc = gnu_malloc(ncap * sizeof(char *), (void **)&narr);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(norm_j);
          return rc;
        }
        if (*num_visited > 0)
          memcpy(narr, *visited, (*num_visited) * sizeof(char *));
        C_CDD_FREE(*visited);
        *visited = narr;
        *cap_visited = ncap;
      }
      (*visited)[(*num_visited)++] = norm_j;
      rc = read_to_file(norm_j, "rb", &hsrc, &hsz);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_lexer_tokenize(az_span_create_from_str(hsrc), &hlist);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(hsrc);
        return rc;
      }
      if (hop < 6) {
        rc = get_dirname(norm_j, &sub_dir);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(hsrc);
          return cdd_c_keep_err(rc, cdd_lexer_free_token_list(hlist));
        }
      }
      for (hi = 0; hi < hlist->size; hi++) {
        const cdd_token_t *ht = &hlist->tokens[hi];
        if (ht->kind == CDD_TOKEN_PREPROC_INCLUDE && hop < 6) {
          char sub_h[128];
          int sub_q = 0;
          int sub_ok = 0;
          rc = c_low_parse_include_tok(ht, sub_h, sizeof(sub_h), &sub_q,
                                       &sub_ok);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(sub_dir);
            C_CDD_FREE(hsrc);
            return cdd_c_keep_err(rc, cdd_lexer_free_token_list(hlist));
          }
          if (sub_ok) {
            rc = c_low_collect_hdr_macros_rec(sub_h, sub_q, sub_dir, cfg,
                                              hop + 1, visited, num_visited,
                                              cap_visited, tab);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(sub_dir);
              C_CDD_FREE(hsrc);
              return cdd_c_keep_err(rc, cdd_lexer_free_token_list(hlist));
            }
          }
        } else if (ht->kind == CDD_TOKEN_PREPROC_DEFINE) {
          rc = c_low_add_define_tok(tab, ht, (size_t)-1);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(sub_dir);
            C_CDD_FREE(hsrc);
            return cdd_c_keep_err(rc, cdd_lexer_free_token_list(hlist));
          }
        }
      }
      C_CDD_FREE(sub_dir);
      C_CDD_FREE(hsrc);
      return cdd_lexer_free_token_list(hlist);
    }
    C_CDD_FREE(norm_j);
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Collects all `#define` directives from reachable `-I` / local headers
 * and `toks[0..limit)` into `tab` (with in-TU definitions overriding headers).
 *
 * @param[in] ctx Optional lowering context providing `tree->source_dir` and
 * `config->include_dirs`.
 * @param[in] toks Token array.
 * @param[in] limit Exclusive end index.
 * @param[out] tab Initialized macro table.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
cdd_c_error_t c_low_collect_tu_macros_ctx(const struct c_lowering_ctx_t *ctx,
                                          const cdd_token_t *toks, size_t limit,
                                          struct c_low_macro_tab_t *tab) {
  size_t i;
  char **visited = NULL;
  size_t num_visited = 0;
  size_t cap_visited = 0;
  const char *sdir = ctx->tree->source_dir;
  const cdd_transform_config_t *cfg = ctx->config;
  int can_scan_hdrs = (sdir != NULL && sdir[0] != '\0') ||
                      (cfg->include_dirs != NULL && cfg->num_include_dirs > 0);
  cdd_c_error_t rc = CDD_C_SUCCESS;

  memset(tab, 0, sizeof(*tab));
  if (can_scan_hdrs) {
    for (i = 0; i < limit; i++) {
      if (toks[i].length > 0 && toks[i].kind == CDD_TOKEN_PREPROC_INCLUDE) {
        char rel_h[128];
        int is_q = 0;
        int ok_h = 0;
        rc = c_low_parse_include_tok(&toks[i], rel_h, sizeof(rel_h), &is_q,
                                     &ok_h);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (ok_h) {
          rc = c_low_collect_hdr_macros_rec(rel_h, is_q, sdir, cfg, 0, &visited,
                                            &num_visited, &cap_visited, tab);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
    }
  }
  for (i = 0; i < limit; i++) {
    if (toks[i].length > 0 && toks[i].kind == CDD_TOKEN_PREPROC_DEFINE) {
      rc = c_low_add_define_tok(tab, &toks[i], i);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

cleanup: {
  size_t vi;
  for (vi = 0; vi < num_visited; vi++)
    C_CDD_FREE(visited[vi]);
  C_CDD_FREE(visited);
}
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_macro_tab_free(tab));
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up a macro by token name `(name, nlen)` in `tab`.
 *
 * @param[in] tab Macro table.
 * @param[in] name Identifier characters.
 * @param[in] nlen Identifier length.
 * @param[out] out_mac Receives matching `c_low_tu_macro_t *` or NULL.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_find_macro(const struct c_low_macro_tab_t *tab,
                                      const char *name, size_t nlen,
                                      const struct c_low_tu_macro_t **out_mac) {
  size_t i;
  *out_mac = NULL;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!tab)
    return CDD_C_SUCCESS;
  for (i = 0; i < tab->count; i++) {
    if (strlen(tab->items[i].name) == nlen &&
        memcmp(tab->items[i].name, name, nlen) == 0) {
      *out_mac = &tab->items[i];
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_find_macro`. */
#define c_low_find_macro(tab, name, nlen, out_mac)                             \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_find_macro((tab), (name), (nlen), (out_mac)))
#endif

/**
 * @brief Expands a function-like macro invocation `toks[call_s..rp_idx]`
 * against `mac` into a newly allocated C string `*out_expanded`.
 *
 * @param[in] mac Function-like macro definition.
 * @param[in] toks Token array containing invocation `NAME(a1, a2, ...)`.
 * @param[in] lp_idx Index of opening `(` token (`call_s + 1`).
 * @param[in] rp_idx Index of matching `)` token.
 * @param[out] out_expanded Receives heap-allocated expanded text, or NULL if
 * argument arity does not match.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t
c_low_expand_func_macro_call(const struct c_low_tu_macro_t *mac,
                             const cdd_token_t *toks, size_t lp_idx,
                             size_t rp_idx, char **out_expanded) {
  char **args = NULL;
  size_t nargs = 0;
  size_t acap = 0;
  size_t ak = lp_idx + 1;
  struct c_low_strbuf_t sb;
  const char *b;
  size_t blen, bp = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  *out_expanded = NULL;
  memset(&sb, 0, sizeof(sb));
  /* Skip token-pasting `##` or stringification `#` macros cleanly */
  if (strstr(mac->body, "#") != NULL)
    return CDD_C_SUCCESS;

  while (ak < rp_idx) {
    size_t ae = 0;
    char *adup = NULL;
    rc = c_low_scan_init_item_end(toks, ak, rp_idx, 0, &ae);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (nargs == acap) {
      size_t ncap = acap == 0 ? 4 : acap * 2;
      char **narr = NULL;
      rc = gnu_malloc(ncap * sizeof(char *), (void **)&narr);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (nargs > 0)
        memcpy(narr, args, nargs * sizeof(char *));
      C_CDD_FREE(args);
      args = narr;
      acap = ncap;
    }
    rc = c_low_slice_text_dup(toks, ak, ae, &adup);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    args[nargs++] = adup;
    ak = (ae < rp_idx) ? (ae + 1) : ae;
  }
  if (nargs != mac->num_params)
    goto cleanup;

  b = mac->body;
  blen = strlen(b);
  while (bp < blen) {
    if (b[bp] == '"' || b[bp] == '\'') {
      size_t qs = bp;
      rc = c_low_scan_quoted(b, bp, blen, &bp);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = c_low_sb_append_len(&sb, b + qs, bp - qs);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      continue;
    }
    if (C_LOW_IS_ID_START(b[bp])) {
      size_t is = bp++;
      size_t ie, pi;
      int matched = 0;
      while (bp < blen && C_LOW_IS_ID_CHAR(b[bp]))
        bp++;
      ie = bp;
      for (pi = 0; pi < mac->num_params; pi++) {
        if (strlen(mac->params[pi]) == ie - is &&
            memcmp(mac->params[pi], b + is, ie - is) == 0) {
          rc = c_low_sb_append(&sb, args[pi]);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          matched = 1;
          break;
        }
      }
      if (!matched) {
        rc = c_low_sb_append_len(&sb, b + is, ie - is);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      continue;
    }
    rc = c_low_sb_append_len(&sb, b + bp, 1);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    bp++;
  }

  *out_expanded = sb.data;
  sb.data = NULL;
  sb.len = 0;
  sb.cap = 0;

cleanup: {
  size_t j;
  for (j = 0; j < nargs; j++)
    C_CDD_FREE(args[j]);
  C_CDD_FREE(args);
}
  rc = cdd_c_keep_err(rc, c_low_sb_free(&sb));
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_expanded);
    *out_expanded = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Computes inclusive `[first_idx, last_idx]` token bounds in `tree` for
 * CST subtree `node`.
 *
 * @param[in] tree Owning CST tree.
 * @param[in] node CST node to inspect.
 * @param[in,out] io_first Minimum token index seen.
 * @param[in,out] io_last Maximum token index seen.
 * @param[in,out] io_found Set to 1 if at least one token was found.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_node_tok_bounds(const cdd_cst_tree_t *tree,
                                           const cdd_cst_node_t *node,
                                           size_t *io_first, size_t *io_last,
                                           int *io_found) {
  size_t i;
  const cdd_token_t *base;
  size_t n_base;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  base = tree->base_tokens->tokens;
  n_base = tree->base_tokens->size;
  if (!node)
    return CDD_C_SUCCESS;
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      const cdd_token_t *tk = node->children[i].val.token;
      if (tk >= base && tk < base + n_base) {
        size_t idx = (size_t)(tk - base);
        if (!*io_found) {
          *io_first = idx;
          *io_found = 1;
        }
        *io_last = idx;
      }
    } else {
      cdd_c_error_t rc = c_low_node_tok_bounds(tree, node->children[i].val.node,
                                               io_first, io_last, io_found);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Finds the innermost lexical scope in `ctx->sem_env` spanning
 * `tok_idx`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] scope Candidate scope node (start at `global_scope`).
 * @param[in] tok_idx Target token index in `ctx->tree->base_tokens`.
 * @param[out] out_scope Receives innermost `cdd_cst_scope_t *` containing
 * `tok_idx`.
 * @return CDD_C_SUCCESS.
 */
cdd_c_error_t(c_low_scope_at_tok)(const struct c_lowering_ctx_t *ctx,
                                  const cdd_cst_scope_t *scope, size_t tok_idx,
                                  const cdd_cst_scope_t **out_scope) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_scope = scope;
  for (i = 0; i < scope->num_children; i++) {
    const cdd_cst_scope_t *ch = scope->children[i];
    size_t f_idx = 0, l_idx = 0;
    int found = 0;
    cdd_c_error_t rc =
        c_low_node_tok_bounds(ctx->tree, ch->ast_node, &f_idx, &l_idx, &found);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (found && tok_idx >= f_idx && tok_idx <= l_idx) {
      return c_low_scope_at_tok(ctx, ch, tok_idx, out_scope);
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` is `struct`, `union`, or `enum`.
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_agg Set to 1 if aggregate/enum tag keyword.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_tok_is_agg_kw(const cdd_token_t *tok,
                                         int *out_is_agg) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_agg = (tok->kind == CDD_TOKEN_KEYWORD_STRUCT) ||
                (tok->length == 5 && memcmp(tok->start, "union", 5) == 0) ||
                (tok->length == 4 && memcmp(tok->start, "enum", 4) == 0);
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_tok_is_agg_kw`. */
#define c_low_tok_is_agg_kw(tok, out_is_agg)                                   \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_tok_is_agg_kw((tok), (out_is_agg)))
#endif

/**
 * @brief Checks if token `tok` is any C/GNU `const` qualifier spelling
 * (`const`, `__const`, or `__const__`).
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_c Set to 1 if `tok` is a `const` qualifier token.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_is_const_qual_tok(const cdd_token_t *tok,
                                                        int *out_is_c) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_c = ((tok->length == 5 && memcmp(tok->start, "const", 5) == 0) ||
               (tok->length == 7 && memcmp(tok->start, "__const", 7) == 0) ||
               (tok->length == 9 && memcmp(tok->start, "__const__", 9) == 0))
                  ? 1
                  : 0;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_const_qual_tok`. */
#define c_low_is_const_qual_tok(tok, out_is_c)                                 \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_const_qual_tok((tok), (out_is_c)))
#endif

static cdd_c_error_t
c_low_tok_is_type_starter(const struct c_lowering_ctx_t *ctx,
                          const cdd_token_t *tok, int *out_is_type);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_tok_is_type_starter`. */
#define c_low_tok_is_type_starter(ctx, tok, out_is_type)                       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_tok_is_type_starter((ctx), (tok), (out_is_type)))
#endif

/**
 * @brief Checks if an object-like `#define` macro replacement body expands
 * purely to valid C type specifiers (e.g. `size_t`, `unsigned char *`,
 * `const struct Foo *`).
 *
 * @param[in] ctx Lowering context.
 * @param[in] sc Active lexical scope.
 * @param[in] body Trimmed macro replacement body.
 * @param[in] depth Current macro alias recursion depth (`0..3`).
 * @param[out] out_is_ty Set to 1 if `body` is a valid C type specifier.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_macro_body_is_type(
    const struct c_lowering_ctx_t *ctx, const cdd_cst_scope_t *sc,
    const char *body, int depth, int *out_is_ty) {
  size_t len = strlen(body);
  size_t p = 0;
  int saw_word = 0;
  int after_tag = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ty = 0;
  if (depth > 3 || len == 0)
    return CDD_C_SUCCESS;
  while (p < len) {
    if (body[p] == ' ' || body[p] == '\t') {
      p++;
      continue;
    }
    if (body[p] == '*') {
      if (!saw_word || after_tag)
        return CDD_C_SUCCESS;
      p++;
      continue;
    }
    if (C_LOW_IS_ID_START(body[p])) {
      size_t ws = p++;
      size_t wl;
      while (p < len && C_LOW_IS_ID_CHAR(body[p]))
        p++;
      wl = p - ws;
      if (after_tag) {
        after_tag = 0;
        saw_word = 1;
        continue;
      }
      if ((wl == 6 && memcmp(body + ws, "struct", 6) == 0) ||
          (wl == 5 && memcmp(body + ws, "union", 5) == 0) ||
          (wl == 4 && memcmp(body + ws, "enum", 4) == 0)) {
        after_tag = 1;
        continue;
      }
      {
        cdd_token_t synth;
        int sub_ty = 0;
        memset(&synth, 0, sizeof(synth));
        synth.kind = (wl == 3 && memcmp(body + ws, "int", 3) == 0)
                         ? CDD_TOKEN_KEYWORD_INT
                         : CDD_TOKEN_IDENTIFIER;
        synth.start = (const uint8_t *)(body + ws);
        synth.length = wl;
        if (wl < 120) {
          char sub_nm[128];
          cdd_cst_symbol_t *ts = NULL;
          memcpy(sub_nm, body + ws, wl);
          sub_nm[wl] = '\0';
          rc = c_low_opt_scope_lookup(sc, sub_nm, CDD_CST_SYMBOL_TYPEDEF, &ts);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (ts != NULL)
            sub_ty = 1;
        }
        if (!sub_ty) {
          struct c_lowering_ctx_t sub_ctx = *ctx;
          sub_ctx.active_local_macros = NULL;
          sub_ctx.active_tu_macros = NULL;
          rc = c_low_tok_is_type_starter(&sub_ctx, &synth, &sub_ty);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!sub_ty) {
          const struct c_low_tu_macro_t *mm = NULL;
          if (ctx->active_local_macros != NULL) {
            rc = c_low_find_macro(ctx->active_local_macros, body + ws, wl, &mm);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (!mm) {
            rc = c_low_find_macro(ctx->active_tu_macros, body + ws, wl, &mm);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (mm && !mm->is_func) {
            rc =
                c_low_macro_body_is_type(ctx, sc, mm->body, depth + 1, &sub_ty);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        if (!sub_ty)
          return CDD_C_SUCCESS;
        saw_word = 1;
      }
      continue;
    }
    return CDD_C_SUCCESS;
  }
  *out_is_ty = (saw_word && !after_tag) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` begins a C type specifier (primitive keyword,
 * qualifier, `struct`/`union`/`enum`, active lexical `typedef` in
 * `ctx->sem_env`, or `#define` type alias in `c_low_macro_tab_t`).
 *
 * @param[in] ctx Lowering context.
 * @param[in] tok Token to inspect.
 * @param[out] out_is_type Set to 1 if `tok` is a declaration type starter.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t(c_low_tok_is_type_starter)(
    const struct c_lowering_ctx_t *ctx, const cdd_token_t *tok,
    int *out_is_type) {
  static const char *const k_starters[] = {"void",
                                           "char",
                                           "short",
                                           "int",
                                           "long",
                                           "float",
                                           "double",
                                           "signed",
                                           "unsigned",
                                           "_Bool",
                                           "bool",
                                           "const",
                                           "__const",
                                           "__const__",
                                           "volatile",
                                           "__volatile",
                                           "__volatile__",
                                           "register",
                                           "auto",
                                           "size_t",
                                           "ssize_t",
                                           "ptrdiff_t",
                                           "intptr_t",
                                           "uintptr_t",
                                           "int8_t",
                                           "int16_t",
                                           "int32_t",
                                           "int64_t",
                                           "uint8_t",
                                           "uint16_t",
                                           "uint32_t",
                                           "uint64_t",
                                           "_Fcomplex",
                                           "_Dcomplex",
                                           "_Lcomplex",
                                           "cdd_int128_t",
                                           "cdd_uint128_t",
                                           "union",
                                           "enum",
                                           "_Alignas",
                                           "FILE",
                                           "fpos_t",
                                           "va_list",
                                           "time_t",
                                           "clock_t",
                                           "div_t",
                                           "ldiv_t",
                                           "jmp_buf",
                                           "sig_atomic_t",
                                           "wchar_t",
                                           "wint_t",
                                           "mbstate_t",
                                           "wctype_t",
                                           "wctrans_t",
                                           "max_align_t",
                                           "char8_t",
                                           "char16_t",
                                           "char32_t",
                                           "intmax_t",
                                           "uintmax_t",
                                           "lldiv_t",
                                           "imaxdiv_t",
                                           "int_least8_t",
                                           "int_least16_t",
                                           "int_least32_t",
                                           "int_least64_t",
                                           "uint_least8_t",
                                           "uint_least16_t",
                                           "uint_least32_t",
                                           "uint_least64_t",
                                           "int_fast8_t",
                                           "int_fast16_t",
                                           "int_fast32_t",
                                           "int_fast64_t",
                                           "uint_fast8_t",
                                           "uint_fast16_t",
                                           "uint_fast32_t",
                                           "uint_fast64_t",
                                           "DIR",
                                           "mode_t",
                                           "off_t",
                                           "off64_t",
                                           "pid_t",
                                           "uid_t",
                                           "gid_t",
                                           "id_t",
                                           "dev_t",
                                           "ino_t",
                                           "nlink_t",
                                           "blksize_t",
                                           "blkcnt_t",
                                           "fsblkcnt_t",
                                           "fsfilcnt_t",
                                           "useconds_t",
                                           "suseconds_t",
                                           "clockid_t",
                                           "timer_t",
                                           "key_t",
                                           "sigjmp_buf",
                                           "sigset_t",
                                           "locale_t",
                                           "nl_item",
                                           "fd_set",
                                           "socklen_t",
                                           "sa_family_t",
                                           "in_port_t",
                                           "in_addr_t",
                                           "pthread_t",
                                           "pthread_mutex_t",
                                           "pthread_cond_t",
                                           "pthread_key_t",
                                           "pthread_once_t",
                                           "pthread_rwlock_t",
                                           "sem_t",
                                           "regex_t",
                                           "regmatch_t",
                                           "regoff_t"};
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_type = 0;
  if (tok->kind == CDD_TOKEN_KEYWORD_INT ||
      tok->kind == CDD_TOKEN_KEYWORD_STRUCT ||
      tok->kind == CDD_TOKEN_KEYWORD___INT128) {
    *out_is_type = 1;
    return CDD_C_SUCCESS;
  }
  if (tok->kind != CDD_TOKEN_IDENTIFIER)
    return CDD_C_SUCCESS;
  if (tok->length >= 10 && memcmp(tok->start, "__declspec", 10) == 0) {
    *out_is_type = 1;
    return CDD_C_SUCCESS;
  }
  for (k = 0; k < sizeof(k_starters) / sizeof(k_starters[0]); k++) {
    size_t kl = strlen(k_starters[k]);
    if (tok->length == kl && memcmp(tok->start, k_starters[k], kl) == 0) {
      *out_is_type = 1;
      return CDD_C_SUCCESS;
    }
  }
  if (tok->length < 120) {
    char nm[128];
    const cdd_cst_scope_t *sc = ctx->sem_env->global_scope;
    cdd_cst_symbol_t *tsym = NULL;
    if (ctx->active_tok_idx > 0) {
      rc = c_low_scope_at_tok(ctx, sc, ctx->active_tok_idx, &sc);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    memcpy(nm, tok->start, tok->length);
    nm[tok->length] = '\0';
    rc = c_low_opt_scope_lookup(sc, nm, CDD_CST_SYMBOL_TYPEDEF, &tsym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (tsym != NULL) {
      *out_is_type = 1;
      return CDD_C_SUCCESS;
    }
    {
      const struct c_low_tu_macro_t *mm = NULL;
      if (ctx->active_local_macros != NULL) {
        rc = c_low_find_macro(ctx->active_local_macros,
                              (const char *)tok->start, tok->length, &mm);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (!mm && ctx->active_tu_macros != NULL) {
        rc = c_low_find_macro(ctx->active_tu_macros, (const char *)tok->start,
                              tok->length, &mm);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (mm && !mm->is_func) {
        rc = c_low_macro_body_is_type(ctx, sc, mm->body, 0, out_is_type);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Disambiguates unambiguous syntactic declaration heads at statement or
 * `for`-init start when `IDENT1` comes from an unparsed external header:
 * `IDENT1 [+ cvr] IDENT2 (= | [ | , | ;)` or
 * `IDENT1 [+ cvr] * [+ stars/cvr] IDENT2 (= | , | ; | [)` when `IDENT1` is not
 * a control-flow keyword, non-type macro, or in-scope variable/enum/function.
 *
 * @param[in] ctx Lowering context.
 * @param[in] toks Base token array.
 * @param[in] pos Index of candidate leading type identifier `IDENT1`.
 * @param[in] limit Exclusive upper bound (must include terminating `;`).
 * @param[out] out_is_decl Set to 1 if `toks[pos..limit)` is a declaration head.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_is_syntactic_decl_head(
    const struct c_lowering_ctx_t *ctx, const cdd_token_t *toks, size_t pos,
    size_t limit, int *out_is_decl) {
  static const char *const k_non_ty_kw[] = {
      "if",         "else",     "while",         "do",          "for",
      "switch",     "case",     "default",       "return",      "goto",
      "break",      "continue", "sizeof",        "typeof",      "__typeof",
      "__typeof__", "_Alignof", "__alignof",     "__alignof__", "asm",
      "__asm",      "__asm__",  "__extension__", "_Pragma"};
  const cdd_token_t *id1 = &toks[pos];
  int is_id1 = 0;
  size_t k;
  size_t nx = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_decl = 0;
  rc = c_low_is_ident_tok(id1, &is_id1);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!is_id1 || id1->length >= 120)
    return CDD_C_SUCCESS;
  for (k = 0; k < sizeof(k_non_ty_kw) / sizeof(k_non_ty_kw[0]); k++) {
    size_t kl = strlen(k_non_ty_kw[k]);
    if (id1->length == kl && memcmp(id1->start, k_non_ty_kw[k], kl) == 0)
      return CDD_C_SUCCESS;
  }
  {
    const struct c_low_tu_macro_t *mm = NULL;
    if (ctx->active_local_macros != NULL) {
      rc = c_low_find_macro(ctx->active_local_macros, (const char *)id1->start,
                            id1->length, &mm);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (!mm) {
      rc = c_low_find_macro(ctx->active_tu_macros, (const char *)id1->start,
                            id1->length, &mm);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (mm != NULL)
      return CDD_C_SUCCESS;
  }

  rc = c_low_next_nz(toks, pos + 1, limit, &nx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (1) {
    int is_cvr = 0;
    rc = c_low_is_cvr_qual_tok(&toks[nx], &is_cvr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_cvr)
      break;
    rc = c_low_next_nz(toks, nx + 1, limit, &nx);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  if (toks[nx].kind == CDD_TOKEN_STAR) {
    char nm[128];
    const cdd_cst_scope_t *sc = ctx->sem_env->global_scope;
    cdd_cst_symbol_t *vsym = NULL;
    int id2_ok = 0;
    size_t after_id2 = 0;
    rc = c_low_scope_at_tok(ctx, sc, pos, &sc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    memcpy(nm, id1->start, id1->length);
    nm[id1->length] = '\0';
    rc = c_low_opt_scope_lookup(sc, nm, CDD_CST_SYMBOL_VARIABLE, &vsym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (vsym != NULL)
      return CDD_C_SUCCESS;
    rc = c_low_opt_scope_lookup(sc, nm, CDD_CST_SYMBOL_ENUM_CONSTANT, &vsym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (vsym != NULL)
      return CDD_C_SUCCESS;
    rc = c_low_opt_scope_lookup(sc, nm, CDD_CST_SYMBOL_FUNCTION, &vsym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (vsym != NULL)
      return CDD_C_SUCCESS;

    rc = c_low_next_nz(toks, nx + 1, limit, &nx);
    if (rc != CDD_C_SUCCESS)
      return rc;
    while (1) {
      int is_cvr = 0;
      if (toks[nx].kind == CDD_TOKEN_STAR) {
        rc = c_low_next_nz(toks, nx + 1, limit, &nx);
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }
      rc = c_low_is_cvr_qual_tok(&toks[nx], &is_cvr);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_cvr)
        break;
      rc = c_low_next_nz(toks, nx + 1, limit, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    rc = c_low_is_ident_tok(&toks[nx], &id2_ok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!id2_ok)
      return CDD_C_SUCCESS;
    rc = c_low_next_nz(toks, nx + 1, limit, &after_id2);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (toks[after_id2].kind == CDD_TOKEN_ASSIGN ||
        toks[after_id2].kind == CDD_TOKEN_COMMA ||
        toks[after_id2].kind == CDD_TOKEN_SEMICOLON ||
        toks[after_id2].kind == CDD_TOKEN_LBRACKET) {
      *out_is_decl = 1;
    }
    return CDD_C_SUCCESS;
  }

  {
    int id2_ok = 0;
    size_t after_id2 = 0;
    rc = c_low_is_ident_tok(&toks[nx], &id2_ok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!id2_ok)
      return CDD_C_SUCCESS;
    rc = c_low_next_nz(toks, nx + 1, limit, &after_id2);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (toks[after_id2].kind == CDD_TOKEN_ASSIGN ||
        toks[after_id2].kind == CDD_TOKEN_LBRACKET ||
        toks[after_id2].kind == CDD_TOKEN_COMMA ||
        toks[after_id2].kind == CDD_TOKEN_SEMICOLON) {
      *out_is_decl = 1;
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_syntactic_decl_head`. */
#define c_low_is_syntactic_decl_head(ctx, toks, pos, limit, out_is_decl)       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_syntactic_decl_head((ctx), (toks), (pos), (limit),    \
                                             (out_is_decl)))
#endif

/**
 * @brief Checks if `toks[s..e_excl)` contains only C89 constant expressions
 * (literals, `sizeof`, `_Alignof`, enum constants, function addresses, global
 * object addresses/arrays, and constant `#define` macros, skipping `#if 0`
 * dead regions).
 *
 * @param[in] ctx Lowering context.
 * @param[in] toks Token array.
 * @param[in] s Start index.
 * @param[in] e_excl End index (exclusive).
 * @param[out] out_is_const Set to 1 if valid C89 constant initializer.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t
c_low_is_const_init_expr(const struct c_lowering_ctx_t *ctx,
                         const cdd_token_t *toks, size_t s, size_t e_excl,
                         int *out_is_const) {
  size_t k;
  int dead_if_d = 0;
  const cdd_cst_scope_t *cur_sc = NULL;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_const = 1;
  rc = c_low_scope_at_tok(ctx, ctx->sem_env->global_scope, s, &cur_sc);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (k = s; k < e_excl; k++) {
    const cdd_token_t *tk = &toks[k];
    int is_pp = 0;
    int is_id = 0;
    if (tk->length == 0)
      continue;
    rc = c_low_is_pp_tok(tk, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp) {
      if (dead_if_d > 0) {
        if (tk->kind == CDD_TOKEN_PREPROC_IFDEF ||
            tk->kind == CDD_TOKEN_PREPROC_IFNDEF) {
          dead_if_d++;
        } else if (tk->kind == CDD_TOKEN_PREPROC_ENDIF) {
          dead_if_d--;
        } else if (dead_if_d == 1 && (tk->kind == CDD_TOKEN_PREPROC_ELSE ||
                                      tk->kind == CDD_TOKEN_PREPROC_ELIF)) {
          dead_if_d = 0;
        }
      } else if (tk->kind == CDD_TOKEN_PREPROC_IFDEF) {
        const char *ps = (const char *)tk->start;
        size_t pl = tk->length;
        size_t pp = 0;
        int hw = 0;
        rc = c_low_skip_hspace(ps, 1, pl, &pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_has_word_at(ps, pl, pp, "if", &hw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (hw) {
          rc = c_low_skip_hspace(ps, pp + 2, pl, &pp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_has_word_at(ps, pl, pp, "0", &hw);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (hw)
            dead_if_d = 1;
        }
      }
      continue;
    }
    if (dead_if_d > 0)
      continue;

    rc = c_low_is_ident_tok(tk, &is_id);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_id) {
      static const char *const k_ci_sz[] = {"sizeof", "_Alignof", "__alignof",
                                            "offsetof"};
      size_t prev_nz = 0;
      size_t next_nz = 0;
      size_t oi;
      int is_sz_op = 0;
      int eq_null = 0;

      rc = c_low_prev_nz(toks, k, &prev_nz);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_next_nz(toks, k + 1, e_excl, &next_nz);
      if (rc != CDD_C_SUCCESS)
        return rc;

      if (prev_nz > s && (toks[prev_nz - 1].kind == CDD_TOKEN_DOT ||
                          toks[prev_nz - 1].kind == CDD_TOKEN_ARROW))
        continue;
      for (oi = 0; oi < sizeof(k_ci_sz) / sizeof(k_ci_sz[0]); oi++) {
        int eq_sz = 0;
        rc = c_low_tok_eq(tk, k_ci_sz[oi], &eq_sz);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (eq_sz) {
          is_sz_op = 1;
          break;
        }
      }
      if (is_sz_op) {
        if (toks[next_nz].kind == CDD_TOKEN_LPAREN) {
          rc = c_low_find_matching_delim(toks, next_nz, e_excl, &k);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        continue;
      }
      rc = c_low_tok_eq(tk, "NULL", &eq_null);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (eq_null)
        continue;
      /* Builtin C cast keywords inside `(unsigned long)1` */
      {
        int is_bt = 0;
        rc = c_low_tok_is_type_starter(ctx, tk, &is_bt);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_bt)
          continue;
      }
      if (tk->length < 120) {
        char nm[128];
        cdd_cst_symbol_t *es = NULL;
        cdd_cst_symbol_t *vs = NULL;
        cdd_cst_symbol_t *fs = NULL;
        memcpy(nm, tk->start, tk->length);
        nm[tk->length] = '\0';
        rc = c_low_opt_scope_lookup(cur_sc, nm, CDD_CST_SYMBOL_ENUM_CONSTANT,
                                    &es);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (es != NULL)
          continue;
        /* Check if `nm` is a variable in local or global scope */
        rc = c_low_opt_scope_lookup(cur_sc, nm, CDD_CST_SYMBOL_VARIABLE, &vs);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (vs != NULL) {
          cdd_cst_symbol_t *gvs = NULL;
          rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, nm,
                                      CDD_CST_SYMBOL_VARIABLE, &gvs);
          if (rc != CDD_C_SUCCESS)
            return rc;
          /* Address of global object `&g` or global array decay `g_arr` is a
             valid C89 link-time address constant */
          if (gvs == vs && ((prev_nz > s && toks[prev_nz - 1].length == 1 &&
                             toks[prev_nz - 1].start[0] == '&') ||
                            (strchr(vs->type_str, '[') != NULL &&
                             toks[next_nz].kind != CDD_TOKEN_LBRACKET))) {
            continue;
          }
          *out_is_const = 0;
          return CDD_C_SUCCESS;
        }
        /* Function name used as function-pointer constant (not called) */
        rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, nm,
                                    CDD_CST_SYMBOL_FUNCTION, &fs);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (fs != NULL && toks[next_nz].kind != CDD_TOKEN_LPAREN) {
          continue;
        }
        /* Non-call uppercase macro identifier (from header or `#define`) */
        if (toks[next_nz].kind != CDD_TOKEN_LPAREN) {
          size_t ui;
          int has_upper = 0, has_lower = 0;
          for (ui = 0; ui < tk->length; ui++) {
            if (isupper((unsigned char)tk->start[ui]))
              has_upper = 1;
            else if (islower((unsigned char)tk->start[ui]))
              has_lower = 1;
          }
          if (has_upper && !has_lower)
            continue;
        }
      }
      *out_is_const = 0;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Mutable cursor state for `c_low_eval_const_int_expr`.
 */
struct c_low_ci_state_t {
  const struct c_lowering_ctx_t *ctx;      /**< Lowering context */
  const struct c_low_macro_tab_t *mac_tab; /**< TU `#define` table */
  const cdd_cst_scope_t *scope;            /**< Active lexical scope */
  const cdd_token_t *toks;                 /**< Token array */
  size_t pos;                              /**< Current token cursor */
  size_t end;                              /**< Exclusive end index */
  int depth;                               /**< Macro recursion depth */
  int ok;                                  /**< 1 while constant-valid */
};

static NO_DISCARD cdd_c_error_t c_low_eval_ci_prec(struct c_low_ci_state_t *st,
                                                   int min_prec, long *out_val);

/**
 * @brief Classifies a binary or ternary operator at `st->pos` in a constant
 * integer expression, returning its precedence (`2..12`, or `0` if none) and
 * token width (`1` or `2`).
 *
 * @param[in] st Constant-expression parser state.
 * @param[out] out_prec Operator precedence (`0` if not a binary/ternary op).
 * @param[out] out_op Operator code character (`?`, `O`, `A`, `|`, `^`, `&`,
 * `E`, `N`, `l`, `g`, `<`, `>`, `L`, `R`, `+`, `-`, `*`, `/`, `%`).
 * @param[out] out_width Number of tokens consumed by the operator (`1` or `2`).
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
c_low_ci_peek_binop(const struct c_low_ci_state_t *st, int *out_prec,
                    char *out_op, size_t *out_width) {
  const cdd_token_t *t = &st->toks[st->pos];
  int adj = (st->pos + 1 < st->end &&
             t->offset + t->length == st->toks[st->pos + 1].offset)
                ? 1
                : 0;
  enum cdd_token_kind_t k = t->kind;
  char c = (char)t->start[0];
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_prec = 0;
  *out_op = '\0';
  *out_width = 1;
  if (k == CDD_TOKEN_STAR) {
    *out_prec = 12;
    *out_op = '*';
  } else if (k == CDD_TOKEN_SLASH) {
    *out_prec = 12;
    *out_op = '/';
  } else if (k == CDD_TOKEN_OTHER && c == '%') {
    *out_prec = 12;
    *out_op = '%';
  } else if (k == CDD_TOKEN_PLUS) {
    *out_prec = 11;
    *out_op = '+';
  } else if (k == CDD_TOKEN_MINUS) {
    *out_prec = 11;
    *out_op = '-';
  } else if (k == CDD_TOKEN_LT) {
    *out_prec = 9;
    *out_op = '<';
    if (adj) {
      if (st->toks[st->pos + 1].kind == CDD_TOKEN_LT) {
        *out_prec = 10;
        *out_op = 'L';
        *out_width = 2;
      } else if (st->toks[st->pos + 1].kind == CDD_TOKEN_ASSIGN) {
        *out_op = 'l';
        *out_width = 2;
      }
    }
  } else if (k == CDD_TOKEN_GT) {
    *out_prec = 9;
    *out_op = '>';
    if (adj) {
      if (st->toks[st->pos + 1].kind == CDD_TOKEN_GT) {
        *out_prec = 10;
        *out_op = 'R';
        *out_width = 2;
      } else if (st->toks[st->pos + 1].kind == CDD_TOKEN_ASSIGN) {
        *out_op = 'g';
        *out_width = 2;
      }
    }
  } else if (k == CDD_TOKEN_EQ) {
    *out_prec = 8;
    *out_op = 'E';
  } else if (k == CDD_TOKEN_NEQ) {
    *out_prec = 8;
    *out_op = 'N';
  } else if (c == '&') {
    if (adj && st->toks[st->pos + 1].start[0] == '&') {
      *out_prec = 4;
      *out_op = 'A';
      *out_width = 2;
    } else {
      *out_prec = 7;
      *out_op = '&';
    }
  } else if (c == '^') {
    *out_prec = 6;
    *out_op = '^';
  } else if (c == '|') {
    if (adj && st->toks[st->pos + 1].start[0] == '|') {
      *out_prec = 3;
      *out_op = 'O';
      *out_width = 2;
    } else {
      *out_prec = 5;
      *out_op = '|';
    }
  } else if (c == '?') {
    *out_prec = 2;
    *out_op = '?';
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Advances `st->pos` past an unevaluated short-circuited subexpression
 * (`1 || rhs`, `0 && rhs`, or ternary dead arm).
 *
 * @param[in,out] st Constant-expression parser state.
 * @param[in] min_prec Minimum binary operator precedence consumed by the arm.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_ci_skip_dead(struct c_low_ci_state_t *st,
                                                   int min_prec) {
  int pd = 0;
  int qd = 0;
  cdd_c_error_t rc;
  while (st->pos < st->end) {
    const cdd_token_t *t;
    rc = c_low_next_nz(st->toks, st->pos, st->end, &st->pos);
    if (rc != CDD_C_SUCCESS || st->pos >= st->end)
      return rc;
    t = &st->toks[st->pos];
    if (t->kind == CDD_TOKEN_LPAREN || t->kind == CDD_TOKEN_LBRACKET) {
      pd++;
      st->pos++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RPAREN || t->kind == CDD_TOKEN_RBRACKET) {
      if (pd == 0)
        break;
      pd--;
      st->pos++;
      continue;
    }
    if (pd == 0) {
      if (t->start[0] == '?') {
        if (min_prec > 2)
          break;
        qd++;
        st->pos++;
        continue;
      }
      if (t->kind == CDD_TOKEN_COLON) {
        if (qd > 0) {
          qd--;
          st->pos++;
          continue;
        }
        break;
      }
      if (qd == 0) {
        int prec = 0;
        char op = '\0';
        size_t w = 1;
        rc = c_low_ci_peek_binop(st, &prec, &op, &w);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (prec > 0) {
          if (prec < min_prec)
            break;
          st->pos += w;
          continue;
        }
      }
    }
    st->pos++;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Evaluates a unary or primary integer constant operand at `st->pos`.
 *
 * @param[in,out] st Constant-expression parser state.
 * @param[out] out_val Evaluated operand value.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_eval_ci_primary(struct c_low_ci_state_t *st, long *out_val) {
  const cdd_token_t *t;
  cdd_c_error_t rc;
  *out_val = 0;
  rc = c_low_next_nz(st->toks, st->pos, st->end, &st->pos);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (st->pos >= st->end) {
    st->ok = 0;
    return CDD_C_SUCCESS;
  }
  t = &st->toks[st->pos];
  if (t->kind == CDD_TOKEN_PLUS || t->kind == CDD_TOKEN_MINUS ||
      t->kind == CDD_TOKEN_TILDE || t->start[0] == '!') {
    enum cdd_token_kind_t uk = t->kind;
    char uc = (char)t->start[0];
    long sub = 0;
    st->pos++;
    rc = c_low_eval_ci_prec(st, 13, &sub);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (uk == CDD_TOKEN_MINUS)
      *out_val = -sub;
    else if (uk == CDD_TOKEN_TILDE)
      *out_val = ~sub;
    else if (uc == '!')
      *out_val = !sub;
    else
      *out_val = sub;
    return CDD_C_SUCCESS;
  }
  if (t->kind == CDD_TOKEN_LPAREN) {
    long sub = 0;
    st->pos++;
    rc = c_low_eval_ci_prec(st, 1, &sub);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_next_nz(st->toks, st->pos, st->end, &st->pos);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (st->pos >= st->end || st->toks[st->pos].kind != CDD_TOKEN_RPAREN) {
      st->ok = 0;
      return CDD_C_SUCCESS;
    }
    st->pos++;
    *out_val = sub;
    return CDD_C_SUCCESS;
  }
  if (t->kind == CDD_TOKEN_NUMBER) {
    char nbuf[64];
    char *endp = NULL;
    size_t k = 0;
    size_t cp_l = t->length < 63 ? t->length : 63;
    unsigned long uv = 0;
    if (memchr(t->start, '.', t->length) != NULL) {
      st->ok = 0;
      return CDD_C_SUCCESS;
    }
    memcpy(nbuf, t->start, cp_l);
    nbuf[cp_l] = '\0';
    if (cp_l > 2 && nbuf[0] == '0' && (nbuf[1] == 'b' || nbuf[1] == 'B')) {
      for (k = 2; k < cp_l && (nbuf[k] == '0' || nbuf[k] == '1'); k++) {
        uv = (uv << 1) | (unsigned long)(nbuf[k] - '0');
      }
    } else {
      uv = strtoul(nbuf, &endp, 0);
    }
    st->pos++;
    *out_val = (long)uv;
    return CDD_C_SUCCESS;
  }
  if (t->kind == CDD_TOKEN_CHAR) {
    const unsigned char *cs = t->start;
    size_t p = 1u;
    long cv = 0;
    if (cs[p] != '\\') {
      cv = (long)cs[p];
    } else {
      p++;
      if (cs[p] == 'n')
        cv = 10;
      else if (cs[p] == 'r')
        cv = 13;
      else if (cs[p] == 't')
        cv = 9;
      else if (cs[p] == 'x') {
        p++;
        while (isxdigit((int)cs[p])) {
          int d = isdigit((int)cs[p]) ? (int)(cs[p] - '0')
                                      : (int)(tolower((int)cs[p]) - 'a' + 10);
          cv = (cv << 4) | (long)d;
          p++;
        }
      } else if (cs[p] >= '0' && cs[p] <= '7') {
        int oc = 0;
        while (oc < 3 && cs[p] >= '0' && cs[p] <= '7') {
          cv = (cv << 3) | (long)(cs[p] - '0');
          p++;
          oc++;
        }
      } else {
        cv = (long)cs[p];
      }
    }
    st->pos++;
    *out_val = cv;
    return CDD_C_SUCCESS;
  }
  if (t->kind == CDD_TOKEN_IDENTIFIER) {
    char nm[128];
    size_t nl = t->length < 127 ? t->length : 127;
    cdd_cst_symbol_t *es = NULL;
    const struct c_low_tu_macro_t *mac = NULL;
    const cdd_cst_scope_t *lsc =
        st->scope ? st->scope : st->ctx->sem_env->global_scope;
    size_t nx_p = 0;
    memcpy(nm, t->start, nl);
    nm[nl] = '\0';
    st->pos++;
    if (strcmp(nm, "true") == 0) {
      *out_val = 1;
      return CDD_C_SUCCESS;
    }
    if (strcmp(nm, "false") == 0) {
      *out_val = 0;
      return CDD_C_SUCCESS;
    }
    rc = c_low_next_nz(st->toks, st->pos, st->end, &nx_p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (nx_p < st->end && st->toks[nx_p].kind == CDD_TOKEN_LPAREN) {
      st->ok = 0;
      return CDD_C_SUCCESS;
    }
    rc = c_low_opt_scope_lookup(lsc, nm, CDD_CST_SYMBOL_ENUM_CONSTANT, &es);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (es != NULL) {
      *out_val = es->enum_value;
      return CDD_C_SUCCESS;
    }
    if (st->mac_tab) {
      rc = c_low_find_macro(st->mac_tab, nm, nl, &mac);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (mac && !mac->is_func && mac->body[0] != '\0' && st->depth < 6) {
      cdd_token_list_t *mlist = NULL;
      long mv = 0;
      int mok = 0;
      rc = cdd_lexer_tokenize(az_span_create_from_str(mac->body), &mlist);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_eval_const_int_expr(st->ctx, st->mac_tab, st->scope,
                                     mlist->tokens, 0, mlist->size,
                                     st->depth + 1, &mv, &mok);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_lexer_free_token_list(mlist));
      }
      if (mok) {
        *out_val = mv;
        return cdd_lexer_free_token_list(mlist);
      }
      st->ok = 0;
      return cdd_lexer_free_token_list(mlist);
    }
  }
  st->ok = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Precedence-climbing evaluator for constant integer expressions.
 *
 * @param[in,out] st Constant-expression parser state.
 * @param[in] min_prec Minimum binary operator precedence (`1..13`).
 * @param[out] out_val Evaluated expression value.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_eval_ci_prec(struct c_low_ci_state_t *st,
                                                   int min_prec,
                                                   long *out_val) {
  long lhs = 0;
  cdd_c_error_t rc = c_low_eval_ci_primary(st, &lhs);
  if (rc != CDD_C_SUCCESS || !st->ok) {
    *out_val = 0;
    return rc;
  }
  while (st->ok) {
    int prec = 0;
    char op = '\0';
    size_t w = 1;
    long rhs = 0;
    rc = c_low_next_nz(st->toks, st->pos, st->end, &st->pos);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (st->pos >= st->end)
      break;
    rc = c_low_ci_peek_binop(st, &prec, &op, &w);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (prec == 0 || prec < min_prec)
      break;
    st->pos += w;
    if (op == '?') {
      if (lhs != 0) {
        rc = c_low_eval_ci_prec(st, 1, &lhs);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!st->ok)
          break;
        rc = c_low_next_nz(st->toks, st->pos, st->end, &st->pos);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (st->pos >= st->end || st->toks[st->pos].kind != CDD_TOKEN_COLON) {
          st->ok = 0;
          break;
        }
        st->pos++;
        rc = c_low_ci_skip_dead(st, 2);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        rc = c_low_ci_skip_dead(st, 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (st->pos >= st->end || st->toks[st->pos].kind != CDD_TOKEN_COLON) {
          st->ok = 0;
          break;
        }
        st->pos++;
        rc = c_low_eval_ci_prec(st, 2, &lhs);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      continue;
    }
    if (op == 'O' && lhs != 0) {
      lhs = 1;
      rc = c_low_ci_skip_dead(st, prec + 1);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    if (op == 'A' && lhs == 0) {
      lhs = 0;
      rc = c_low_ci_skip_dead(st, prec + 1);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    rc = c_low_eval_ci_prec(st, prec + 1, &rhs);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!st->ok)
      break;
    switch (op) {
    case '*':
      lhs = lhs * rhs;
      break;
    case '/':
      if (rhs == 0)
        st->ok = 0;
      else
        lhs = lhs / rhs;
      break;
    case '%':
      if (rhs == 0)
        st->ok = 0;
      else
        lhs = lhs % rhs;
      break;
    case '+':
      lhs = lhs + rhs;
      break;
    case '-':
      lhs = lhs - rhs;
      break;
    case 'L':
      lhs = (rhs >= 0 && rhs < 63) ? (long)((unsigned long)lhs << rhs) : 0;
      break;
    case 'R':
      lhs = (rhs >= 0 && rhs < 63) ? (lhs >> rhs) : 0;
      break;
    case '<':
      lhs = (lhs < rhs) ? 1 : 0;
      break;
    case 'l':
      lhs = (lhs <= rhs) ? 1 : 0;
      break;
    case '>':
      lhs = (lhs > rhs) ? 1 : 0;
      break;
    case 'g':
      lhs = (lhs >= rhs) ? 1 : 0;
      break;
    case 'E':
      lhs = (lhs == rhs) ? 1 : 0;
      break;
    case 'N':
      lhs = (lhs != rhs) ? 1 : 0;
      break;
    case '&':
      lhs = lhs & rhs;
      break;
    case '^':
      lhs = lhs ^ rhs;
      break;
    case '|':
      lhs = lhs | rhs;
      break;
    case 'A':
      lhs = (rhs != 0) ? 1 : 0;
      break;
    default:
      lhs = (rhs != 0) ? 1 : 0;
      break;
    }
  }
  *out_val = lhs;
  return CDD_C_SUCCESS;
}

/*
 * @brief Evaluates an integer constant expression slice `toks[s..e_excl)`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab Optional TU macro table.
 * @param[in] scope Optional lexical scope.
 * @param[in] toks Base token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[in] depth Macro recursion depth.
 * @param[out] out_val Evaluated signed integer value.
 * @param[out] out_ok Set to 1 if evaluated to a constant integer.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t c_low_eval_const_int_expr(const struct c_lowering_ctx_t *ctx,
                                        const struct c_low_macro_tab_t *mac_tab,
                                        const cdd_cst_scope_t *scope,
                                        const cdd_token_t *toks, size_t s,
                                        size_t e_excl, int depth, long *out_val,
                                        int *out_ok) {
  struct c_low_ci_state_t st;
  long val = 0;
  size_t rem = 0;
  cdd_c_error_t rc;
  *out_val = 0;
  *out_ok = 0;
  st.ctx = ctx;
  st.mac_tab = mac_tab;
  st.scope = scope;
  st.toks = toks;
  st.pos = s;
  st.end = e_excl;
  st.depth = depth;
  st.ok = 1;
  rc = c_low_eval_ci_prec(&st, 1, &val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_next_nz(toks, st.pos, e_excl, &rem);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (st.ok && rem == e_excl) {
    *out_val = val;
    *out_ok = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Locates a 3-dot GNU range designator ellipsis (`...`, lexed as three
 * consecutive `CDD_TOKEN_DOT` tokens) inside `toks[lo..hi)`.
 *
 * @param[in] toks Base token array.
 * @param[in] lo Inclusive start index (after `[`).
 * @param[in] hi Exclusive end index (`]` index).
 * @param[out] out_dot3 Index of the first `.` of `...` (or `hi` if absent).
 * @param[out] out_is_rng Set to 1 if `...` was found, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
c_low_find_range_ellipsis(const cdd_token_t *toks, size_t lo, size_t hi,
                          size_t *out_dot3, int *out_is_rng) {
  size_t d = lo;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_rng = 0;
  while (d + 2 < hi) {
    int nd = (toks[d].kind == CDD_TOKEN_DOT) +
             (toks[d + 1].kind == CDD_TOKEN_DOT) +
             (toks[d + 2].kind == CDD_TOKEN_DOT);
    if (nd == 3) {
      *out_dot3 = d;
      *out_is_rng = 1;
      return CDD_C_SUCCESS;
    }
    d++;
  }
  *out_dot3 = hi;
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends one anonymous-aggregate field mapping entry onto `*maps`.
 *
 * @param[in,out] maps Dynamic mapping array pointer.
 * @param[in,out] num_maps Current entry count.
 * @param[in,out] cap_maps Current allocated capacity.
 * @param[in] owner_tag Enclosing struct/union tag (or empty).
 * @param[in] owner_td Enclosing typedef name (or empty).
 * @param[in] prefix_path Lowered `__anon_N` prefix path.
 * @param[in] mstart Field identifier bytes.
 * @param[in] mlen Field identifier length (`< 95`).
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t c_low_push_anon_map(struct c_low_anon_map_t **maps,
                                         size_t *num_maps, size_t *cap_maps,
                                         const char *owner_tag,
                                         const char *owner_td,
                                         const char *prefix_path,
                                         const uint8_t *mstart, size_t mlen) {
  struct c_low_anon_map_t *ent;
  if (*num_maps == *cap_maps) {
    size_t ncap = (*cap_maps == 0) ? 16 : (*cap_maps * 2);
    struct c_low_anon_map_t *narr = NULL;
    cdd_c_error_t rc = gnu_malloc(ncap * sizeof(*narr), (void **)&narr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*num_maps > 0)
      memcpy(narr, *maps, *num_maps * sizeof(*narr));
    C_CDD_FREE(*maps);
    *maps = narr;
    *cap_maps = ncap;
  }
  ent = &(*maps)[(*num_maps)++];
  CDD_SNPRINTF(ent->owner_tag, sizeof(ent->owner_tag), "%s", owner_tag);
  CDD_SNPRINTF(ent->owner_td, sizeof(ent->owner_td), "%s", owner_td);
  memcpy(ent->member, mstart, mlen);
  ent->member[mlen] = '\0';
  CDD_SNPRINTF(ent->path, sizeof(ent->path), "%s.%s", prefix_path, ent->member);
  return CDD_C_SUCCESS;
}

/**
 * @brief Collects direct field names declared at depth 0 inside `[lb + 1 ..
 * rb)` of an anonymous `struct`/`union` and appends them to `maps`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] ctx Lowering context.
 * @param[in] lb Opening `{` token index of the aggregate body.
 * @param[in] rb Matching `}` token index of the aggregate body.
 * @param[in] owner_tag Enclosing outer struct/union tag (or empty).
 * @param[in] owner_td Enclosing outer typedef name (or empty).
 * @param[in] prefix_path Accumulated `__anon_K.` prefix for this body (empty at
 * top outer struct/union).
 * @param[in,out] maps Dynamic array of anonymous field mappings.
 * @param[in,out] num_maps Number of entries in `*maps`.
 * @param[in,out] cap_maps Capacity of `*maps`.
 * @param[in,out] io_changed Set to 1 if any anonymous member was lowered.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
c_low_scan_anon_body(cdd_cst_tree_t *tree, struct c_lowering_ctx_t *ctx,
                     size_t lb, size_t rb, const char *owner_tag,
                     const char *owner_td, const char *prefix_path,
                     struct c_low_anon_map_t **maps, size_t *num_maps,
                     size_t *cap_maps, int *io_changed) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t cur = lb + 1;
  cdd_c_error_t rc;

  while (cur < rb) {
    size_t st_s, st_e;
    int is_sub_agg = 0;
    size_t sub_kw = 0, sub_lb = 0, sub_rb = 0;

    rc = c_low_next_code_tok(toks, cur, rb, &cur);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (cur >= rb)
      break;
    st_s = cur;
    st_e = cur;

    for (;; st_e++) {
      int agg_k = 0;
      if (!is_sub_agg) {
        rc = c_low_tok_is_agg_kw(&toks[st_e], &agg_k);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (agg_k) {
          int eq_en = 0;
          rc = c_low_tok_eq(&toks[st_e], "enum", &eq_en);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!eq_en) {
            size_t lk = 0;
            int lk_id = 0;
            rc = c_low_next_nz(toks, st_e + 1, rb, &lk);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_is_ident_tok(&toks[lk], &lk_id);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (lk_id) {
              rc = c_low_next_nz(toks, lk + 1, rb, &lk);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (toks[lk].kind == CDD_TOKEN_LBRACE) {
              size_t mr = rb;
              rc = c_low_find_matching_rbrace(toks, lk, rb, &mr);
              if (rc != CDD_C_SUCCESS)
                return rc;
              is_sub_agg = 1;
              sub_kw = st_e;
              sub_lb = lk;
              sub_rb = mr;
              st_e = mr;
              continue;
            }
          }
        }
      }
      if (toks[st_e].kind == CDD_TOKEN_LBRACE) {
        rc = c_low_find_matching_rbrace(toks, st_e, rb, &st_e);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (toks[st_e].kind == CDD_TOKEN_SEMICOLON) {
        break;
      }
    }

    if (is_sub_agg) {
      /* Check if there is any member declarator between `sub_rb + 1` and `;` */
      size_t dk = sub_rb + 1;
      int has_decl = 0;
      while (dk < st_e) {
        int dk_id = 0;
        rc = c_low_is_ident_tok(&toks[dk], &dk_id);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (dk_id) {
          has_decl = 1;
          break;
        }
        dk++;
      }
      if (!has_decl) {
        /* Anonymous `struct`/`union` member! Name it `__cdd_anon_N`. */
        char anon_nm[32];
        char ins_s[40];
        char next_pfx[192];
        size_t tk_tag = 0;
        rc = c_low_next_nz(toks, sub_kw + 1, sub_lb, &tk_tag);
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(anon_nm, sizeof(anon_nm), "__cdd_anon_%d",
                     ctx->anon_fld_idx++);
        CDD_SNPRINTF(ins_s, sizeof(ins_s), " %s", anon_nm);
        /* Strip synthetic `_cdd_anon_K` tag if GNU pass inserted one */
        if (tk_tag < sub_lb) {
          int sw_an = 0;
          rc = c_low_tok_starts_with(&toks[tk_tag], "_cdd_anon_", &sw_an);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (sw_an) {
            rc = replace_token_with_text(tree, &toks[tk_tag], CDD_TOKEN_OTHER,
                                         "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        rc = c_low_append_tok(tree, &toks[sub_rb], ins_s);
        if (rc != CDD_C_SUCCESS)
          return rc;
        *io_changed = 1;
        if (prefix_path[0] != '\0') {
          CDD_SNPRINTF(next_pfx, sizeof(next_pfx), "%s.%s", prefix_path,
                       anon_nm);
        } else {
          CDD_SNPRINTF(next_pfx, sizeof(next_pfx), "%s", anon_nm);
        }
        rc = c_low_scan_anon_body(tree, ctx, sub_lb, sub_rb, owner_tag,
                                  owner_td, next_pfx, maps, num_maps, cap_maps,
                                  io_changed);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        /* Named nested struct/union member `struct { ... } str;`: recurse on
           its body as its own enclosing aggregate, and if `prefix_path != ""`
           also register `str` under `prefix_path.str`! */
        char sub_tag[96];
        size_t tk_tag = 0;
        int tag_id = 0;
        rc = c_low_next_nz(toks, sub_kw + 1, sub_lb, &tk_tag);
        if (rc != CDD_C_SUCCESS)
          return rc;
        sub_tag[0] = '\0';
        rc = c_low_is_ident_tok(&toks[tk_tag], &tag_id);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (tag_id) {
          rc = c_low_slice_text(toks, tk_tag, tk_tag + 1, sub_tag,
                                sizeof(sub_tag));
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        rc = c_low_scan_anon_body(tree, ctx, sub_lb, sub_rb, sub_tag, "", "",
                                  maps, num_maps, cap_maps, io_changed);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (prefix_path[0] != '\0') {
          size_t seg_s = sub_rb + 1;
          while (seg_s < st_e) {
            size_t seg_e = 0;
            size_t id_k = 0, sk;
            int found_id = 0, pd = 0;
            rc = c_low_scan_init_item_end(toks, seg_s, st_e, 0, &seg_e);
            if (rc != CDD_C_SUCCESS)
              return rc;
            for (sk = seg_s; sk < seg_e; sk++) {
              int dlt = C_LOW_TOK_NEST_DELTA(toks[sk].kind);
              if (dlt != 0)
                pd += dlt;
              else if (pd == 0) {
                int sk_id = 0;
                rc = c_low_is_ident_tok(&toks[sk], &sk_id);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (sk_id) {
                  id_k = sk;
                  found_id = 1;
                }
              }
            }
            if (found_id && toks[id_k].length < 95) {
              rc = c_low_push_anon_map(maps, num_maps, cap_maps, owner_tag,
                                       owner_td, prefix_path, toks[id_k].start,
                                       toks[id_k].length);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            seg_s = (seg_e < st_e) ? (seg_e + 1) : seg_e;
          }
        }
      }
    } else if (prefix_path[0] != '\0') {
      /* Direct scalar/pointer/array field inside an anonymous aggregate */
      size_t sp = st_s;
      for (;;) {
        int is_ts = 0;
        if (sp > st_s && toks[sp - 1].kind == CDD_TOKEN_KEYWORD_STRUCT) {
          sp++;
          continue;
        }
        rc = c_low_tok_is_type_starter(ctx, &toks[sp], &is_ts);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_ts)
          break;
        if (strchr(";,[:", (char)toks[sp + 1].start[0]) != NULL)
          break;
        sp++;
      }
      while (sp < st_e) {
        size_t se = 0;
        size_t id_k = 0, sk;
        int found_id = 0, pd = 0;
        rc = c_low_scan_init_item_end(toks, sp, st_e, 0, &se);
        if (rc != CDD_C_SUCCESS)
          return rc;
        for (sk = sp; sk < se; sk++) {
          int dlt = C_LOW_TOK_NEST_DELTA(toks[sk].kind);
          if (dlt != 0)
            pd += dlt;
          else if (pd == 0 && toks[sk].kind == CDD_TOKEN_COLON)
            break;
          else if (pd == 0) {
            int sk_id = 0;
            rc = c_low_is_ident_tok(&toks[sk], &sk_id);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (sk_id) {
              int sk_cvr = 0;
              rc = c_low_is_cvr_qual_tok(&toks[sk], &sk_cvr);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (!sk_cvr) {
                id_k = sk;
                found_id = 1;
              }
            }
          }
        }
        if (found_id && toks[id_k].length < 95) {
          rc = c_low_push_anon_map(maps, num_maps, cap_maps, owner_tag,
                                   owner_td, prefix_path, toks[id_k].start,
                                   toks[id_k].length);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        sp = (se < st_e) ? (se + 1) : se;
      }
    }
    cur = st_e + 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Releases `ctx->sem_env` and rebuilds semantic scope/symbol info for
 * `ctx->tree` after in-place anonymous aggregate lowering.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
/*
 * @brief Rebuilds `ctx->sem_env` after in-place CST token reparsing.
 */
cdd_c_error_t c_low_refresh_anon_sem_env(struct c_lowering_ctx_t *ctx) {
  cdd_c_error_t f_rc = cdd_cst_scope_env_free(ctx->sem_env);
  ctx->sem_env = NULL;
  return cdd_c_keep_err(
      f_rc, cdd_cst_build_semantic_info_ex(ctx->tree, ctx->config->include_dirs,
                                           ctx->config->num_include_dirs,
                                           &ctx->sem_env));
}

/**
 * @brief Lowers C11 anonymous `struct` / `union` members to named
 * `__cdd_anon_N` fields and rewrites `s.member`, `p->member`, `arr[j].member`,
 * and `.member` accesses when targeting pure ISO C89 or legacy MSVC C89
 * (`CDD_TARGET_PROFILE_ISO_C89`, `CDD_TARGET_PROFILE_MSVC_LEGACY`, or
 * `target_c89`). Leaves `iso-c99`, `iso-c11`, `modern`, and `watcom`
 * untouched as they support anonymous aggregates natively.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_lower_anon_aggregates(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  cdd_token_t *toks;
  size_t n;
  size_t i;
  struct c_low_anon_map_t *maps = NULL;
  size_t num_maps = 0, cap_maps = 0;
  int changed = 0;
  int is_pure_c89;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  is_pure_c89 = ((ctx->is_iso_c89 &&
                  ctx->config->target_profile != CDD_TARGET_PROFILE_WATCOM) ||
                 ctx->config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY);
  if (!is_pure_c89)
    return CDD_C_SUCCESS;

  toks = tree->base_tokens->tokens;
  n = tree->base_tokens->size;

  for (i = 0; i < n; i++) {
    int agg_k = 0;
    int eq_en = 0;
    size_t lk = 0, rb = 0, pk = 0;
    char o_tag[96];
    char o_td[96];
    int has_td = 0;
    if (toks[i].length == 0)
      continue;
    rc = c_low_tok_is_agg_kw(&toks[i], &agg_k);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (!agg_k)
      continue;
    rc = c_low_tok_eq(&toks[i], "enum", &eq_en);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (eq_en)
      continue;
    rc = c_low_prev_nz(toks, i, &pk);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (pk > 0) {
      int eq_td = 0;
      rc = c_low_tok_eq(&toks[pk - 1], "typedef", &eq_td);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (eq_td)
        has_td = 1;
    }
    o_tag[0] = '\0';
    o_td[0] = '\0';
    rc = c_low_next_nz(toks, i + 1, n, &lk);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (lk < n) {
      int lk_id = 0;
      rc = c_low_is_ident_tok(&toks[lk], &lk_id);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (lk_id) {
        rc = c_low_slice_text(toks, lk, lk + 1, o_tag, sizeof(o_tag));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = c_low_next_nz(toks, lk + 1, n, &lk);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }
    if (lk >= n || toks[lk].kind != CDD_TOKEN_LBRACE)
      continue;
    rc = c_low_find_matching_rbrace(toks, lk, n, &rb);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (rb >= n)
      continue;
    if (has_td) {
      size_t tk = 0;
      rc = c_low_next_nz(toks, rb + 1, n, &tk);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (tk < n) {
        int tk_id = 0;
        rc = c_low_is_ident_tok(&toks[tk], &tk_id);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (tk_id) {
          rc = c_low_slice_text(toks, tk, tk + 1, o_td, sizeof(o_td));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
    }
    rc = c_low_scan_anon_body(tree, ctx, lk, rb, o_tag, o_td, "", &maps,
                              &num_maps, &cap_maps, &changed);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    i = rb;
  }

  if (num_maps == 0)
    goto cleanup;

  /* Rewrite `p->member`, `s.member`, `arr[j].member`, and `.member` accesses */
  for (i = 0; i + 1 < n; i++) {
    size_t fld_idx = 0;
    int fld_id = 0;
    size_t mi;
    const struct c_low_anon_map_t *best = NULL;
    if (toks[i].kind != CDD_TOKEN_DOT && toks[i].kind != CDD_TOKEN_ARROW)
      continue;
    rc = c_low_next_nz(toks, i + 1, n, &fld_idx);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (fld_idx >= n)
      continue;
    rc = c_low_is_ident_tok(&toks[fld_idx], &fld_id);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (!fld_id)
      continue;

    for (mi = 0; mi < num_maps; mi++) {
      int eq_m = 0;
      rc = c_low_tok_eq(&toks[fld_idx], maps[mi].member, &eq_m);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (eq_m) {
        /* Extract postfix base expression `[bs .. i)` before `.` or `->` */
        size_t bs = i;
        for (;;) {
          size_t pk_nz = 0;
          size_t pk;
          int pk_id = 0;
          rc = c_low_prev_nz(toks, bs, &pk_nz);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          pk = pk_nz - 1;
          if (toks[pk].kind == CDD_TOKEN_RBRACKET ||
              toks[pk].kind == CDD_TOKEN_RPAREN) {
            int d = 1;
            while (d > 0) {
              pk--;
              d -= C_LOW_TOK_NEST_DELTA(toks[pk].kind);
            }
            bs = pk;
            continue;
          }
          rc = c_low_is_ident_tok(&toks[pk], &pk_id);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (pk_id || toks[pk].kind == CDD_TOKEN_DOT ||
              toks[pk].kind == CDD_TOKEN_ARROW) {
            bs = pk;
            continue;
          }
          break;
        }

        if (bs < i) {
          char bty[128];
          int is_tn = 0;
          const cdd_cst_scope_t *sc = NULL;
          int match_owner = 0;
          bty[0] = '\0';
          rc = c_low_scope_at_tok(ctx, ctx->sem_env->global_scope, bs, &sc);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_cst_eval_tokens_type(ctx->sem_env, sc, &toks[bs], i - bs,
                                        CDD_CST_TYPE_MODE_RVALUE, bty,
                                        sizeof(bty), &is_tn);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (maps[mi].owner_tag[0] != '\0' &&
              strstr(bty, maps[mi].owner_tag) != NULL)
            match_owner = 1;
          if (maps[mi].owner_td[0] != '\0' &&
              strstr(bty, maps[mi].owner_td) != NULL)
            match_owner = 1;
          if (match_owner) {
            best = &maps[mi];
            break;
          }
          /* Base expression resolved to a different struct/union type */
          if (strstr(bty, "struct ") != NULL || strstr(bty, "union ") != NULL) {
            continue;
          }
        }
        if (!best)
          best = &maps[mi];
      }
    }

    if (best) {
      const char *pre_pooled_p = NULL;
      rc = cdd_pool_string_safe(tree, best->path, &pre_pooled_p);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = replace_token_with_text(tree, &toks[fld_idx], CDD_TOKEN_IDENTIFIER,
                                   pre_pooled_p, strlen(pre_pooled_p));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      i = fld_idx;
    }
  }

  /* Refresh CST & semantic environment so downstream passes see `__anon_N` */
  rc = cdd_cst_reparse_in_place(tree);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = c_low_refresh_anon_sem_env(ctx);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(maps);
    return rc;
  }

cleanup:
  C_CDD_FREE(maps);
  return rc;
}

cdd_c_error_t
c_lower_anon_aggregates_standalone(cdd_cst_tree_t *tree,
                                   const cdd_transform_config_t *config,
                                   cdd_cst_scope_env_t **io_sem_env) {
  struct c_lowering_ctx_t ctx;
  int caller_owns_sem;
  int need_flat;
  cdd_c_error_t rc;

  need_flat = (config != NULL &&
               (config->target_profile == CDD_TARGET_PROFILE_ISO_C89 ||
                config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
                (config->target_profile == CDD_TARGET_PROFILE_DEFAULT &&
                 config->target_c89)));
  if (!need_flat)
    return CDD_C_SUCCESS;

  memset(&ctx, 0, sizeof(ctx));
  ctx.tree = tree;
  ctx.config = config;
  ctx.is_legacy_c89 = 1;
  ctx.is_iso_c89 = (config->target_profile != CDD_TARGET_PROFILE_MSVC_LEGACY);
  ctx.is_msvc = (config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY);

  caller_owns_sem = (*io_sem_env != NULL);
  if (caller_owns_sem) {
    ctx.sem_env = *io_sem_env;
  } else {
    rc = cdd_cst_build_semantic_info_ex(tree, config->include_dirs,
                                        config->num_include_dirs, &ctx.sem_env);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  rc = c_lower_anon_aggregates(&ctx);

  if (caller_owns_sem) {
    *io_sem_env = ctx.sem_env;
    return rc;
  }
  return cdd_c_keep_err(rc, cdd_cst_scope_env_free(ctx.sem_env));
}

/*
 * @brief Resolves a `struct` or `union` type specifier (following `typedef`
 * aliases and ignoring storage/CV qualifiers) to its `cdd_cst_symbol_t` tag
 * entry in `ctx->sem_env`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] raw_type Type specifier string (e.g. `"struct Pt"` or `"ctx_t"`).
 * @param[out] out_sym Resolved struct/union tag symbol, or NULL if not an
 * aggregate.
 * @param[out] out_is_union Set to 1 if resolved aggregate is a `union`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
cdd_c_error_t c_low_lookup_agg_sym(const struct c_lowering_ctx_t *ctx,
                                   const char *raw_type,
                                   cdd_cst_symbol_t **out_sym,
                                   int *out_is_union) {
  char resolved[160];
  const char *tag = NULL;
  const cdd_cst_scope_t *sc = ctx->sem_env->global_scope;
  cdd_cst_symbol_t *sym = NULL;
  int hops = 0;
  size_t rlen;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_sym = NULL;
  *out_is_union = 0;
  if (raw_type[0] == '\0')
    return CDD_C_SUCCESS;
  if (ctx->active_tok_idx > 0) {
    rc = c_low_scope_at_tok(ctx, sc, ctx->active_tok_idx, &sc);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  CDD_SNPRINTF(resolved, sizeof(resolved), "%s", raw_type);
  for (hops = 0; hops < 8; hops++) {
    static const char *const k_qpfx[] = {"static ",  "extern ",    "const ",
                                         "__const ", "__const__ ", "volatile ",
                                         " "};
    int stripped_q = 1;
    while (stripped_q) {
      size_t qi;
      stripped_q = 0;
      for (qi = 0; qi < sizeof(k_qpfx) / sizeof(k_qpfx[0]); qi++) {
        size_t ql = strlen(k_qpfx[qi]);
        if (strncmp(resolved, k_qpfx[qi], ql) == 0) {
          memmove(resolved, resolved + ql, strlen(resolved + ql) + 1);
          stripped_q = 1;
          break;
        }
      }
    }
    rlen = strlen(resolved);
    for (;;) {
      if (rlen >= 6 && strcmp(resolved + rlen - 6, " const") == 0) {
        rlen -= 6;
      } else if (rlen >= 8 && strcmp(resolved + rlen - 8, " __const") == 0) {
        rlen -= 8;
      } else if (rlen >= 10 &&
                 strcmp(resolved + rlen - 10, " __const__") == 0) {
        rlen -= 10;
      } else {
        break;
      }
      resolved[rlen] = '\0';
    }
    /* Pointer or array declarator is not a direct struct/union value */
    if (strchr(resolved, '*') != NULL || strchr(resolved, '[') != NULL)
      return CDD_C_SUCCESS;
    if (strncmp(resolved, "struct ", 7) == 0 ||
        strncmp(resolved, "union ", 6) == 0)
      break;
    {
      cdd_cst_symbol_t *td = NULL;
      rc = c_low_opt_scope_lookup(sc, resolved, CDD_CST_SYMBOL_TYPEDEF, &td);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!td) {
        const struct c_low_tu_macro_t *mm = NULL;
        size_t rl = strlen(resolved);
        rc = c_low_find_macro(ctx->active_tu_macros, resolved, rl, &mm);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!mm || mm->is_func || mm->body[0] == '\0')
          break;
        CDD_SNPRINTF(resolved, sizeof(resolved), "%s", mm->body);
        continue;
      }
      CDD_SNPRINTF(resolved, sizeof(resolved), "%s", td->type_str);
    }
  }

  if (strncmp(resolved, "struct ", 7) == 0) {
    tag = resolved + 7;
  } else if (strncmp(resolved, "union ", 6) == 0) {
    tag = resolved + 6;
    *out_is_union = 1;
  }
  if (!tag) {
    /* Register well-known external standard struct typedefs when unparsed */
    static const char *const k_ext_td[][5] = {
        {"ZSTD_outBuffer", "ZSTD_outBuffer_s", "dst", "size", "pos"},
        {"ZSTD_inBuffer", "ZSTD_inBuffer_s", "src", "size", "pos"}};
    size_t ei;
    for (ei = 0; ei < sizeof(k_ext_td) / sizeof(k_ext_td[0]); ei++) {
      if (strcmp(resolved, k_ext_td[ei][0]) == 0) {
        cdd_cst_scope_t *saved_sc = ctx->sem_env->current_scope;
        cdd_cst_symbol_t *nsym = NULL;
        size_t fi;
        ctx->sem_env->current_scope = ctx->sem_env->global_scope;
        rc = cdd_cst_scope_add_symbol(ctx->sem_env, k_ext_td[ei][1],
                                      CDD_CST_SYMBOL_STRUCT_TAG, NULL);
        if (rc != CDD_C_SUCCESS) {
          ctx->sem_env->current_scope = saved_sc;
          return rc;
        }
        ctx->sem_env->current_scope = saved_sc;
        nsym = ctx->sem_env->global_scope->symbols;
        for (fi = 2; fi < 5; fi++) {
          rc = cdd_cst_symbol_add_field(nsym, k_ext_td[ei][fi],
                                        fi == 2 ? "void *" : "unsigned long", 0,
                                        0);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        *out_sym = nsym;
        return CDD_C_SUCCESS;
      }
    }
    return CDD_C_SUCCESS;
  }

  rc = c_low_opt_scope_lookup(sc, tag,
                              *out_is_union ? CDD_CST_SYMBOL_UNION_TAG
                                            : CDD_CST_SYMBOL_STRUCT_TAG,
                              &sym);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (sym) {
    if (sym->fields == NULL && !(*out_is_union)) {
      /* Populate fields of `#ifdef ... #else ... #endif` conditional struct
         bodies (e.g. `dash/src/output.h` `struct output`) using active TU
         macros */
      const cdd_token_t *stoks = ctx->tree->base_tokens->tokens;
      size_t sn = ctx->tree->base_tokens->size;
      size_t si;
      for (si = 0; si + 3 < sn; si++) {
        int eq_t = 0;
        if (stoks[si].kind != CDD_TOKEN_KEYWORD_STRUCT)
          continue;
        rc = c_low_tok_eq(&stoks[si + 1], tag, &eq_t);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (eq_t && stoks[si + 2].kind == CDD_TOKEN_LBRACE) {
          size_t srb = 0;
          size_t sk = si + 3;
          int act_stack[16];
          int taken_stack[16];
          int ppd = 0;
          int cur_act = 1;
          size_t last_id = (size_t)-1;
          rc = c_low_find_matching_rbrace(stoks, si + 2, sn, &srb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          for (; sk < srb; sk++) {
            const cdd_token_t *tk = &stoks[sk];
            int tk_pp = 0;
            rc = c_low_is_pp_tok(tk, &tk_pp);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (tk_pp) {
              int par_act = (ppd == 0) ? 1 : act_stack[(ppd - 1) & 15];
              last_id = (size_t)-1;
              if (tk->kind == CDD_TOKEN_PREPROC_IFDEF ||
                  tk->kind == CDD_TOKEN_PREPROC_IFNDEF) {
                const char *ps = (const char *)tk->start;
                size_t pl = tk->length;
                size_t p = 0;
                int cond = 1;
                rc = c_low_skip_hspace(ps, 1, pl, &p);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (tk->kind == CDD_TOKEN_PREPROC_IFNDEF) {
                  const struct c_low_tu_macro_t *m = NULL;
                  size_t ns;
                  rc = c_low_skip_hspace(ps, p + 6, pl, &p);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  ns = p;
                  while (C_LOW_IS_ID_CHAR(ps[p]))
                    p++;
                  rc = c_low_find_macro(ctx->active_tu_macros, ps + ns, p - ns,
                                        &m);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  cond = (m == NULL) ? 1 : 0;
                } else if (memcmp(ps + p, "ifdef", 5) == 0) {
                  const struct c_low_tu_macro_t *m = NULL;
                  size_t ns;
                  rc = c_low_skip_hspace(ps, p + 5, pl, &p);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  ns = p;
                  while (C_LOW_IS_ID_CHAR(ps[p]))
                    p++;
                  rc = c_low_find_macro(ctx->active_tu_macros, ps + ns, p - ns,
                                        &m);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  cond = (m != NULL) ? 1 : 0;
                } else {
                  rc = c_low_skip_hspace(ps, p + 2, pl, &p);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (ps[p] == '0')
                    cond = 0;
                }
                act_stack[ppd & 15] = (par_act && cond) ? 1 : 0;
                taken_stack[ppd & 15] = act_stack[ppd & 15];
                ppd++;
              } else if (tk->kind == CDD_TOKEN_PREPROC_ELSE) {
                int par2 = (ppd == 1) ? 1 : act_stack[(ppd - 2) & 15];
                act_stack[(ppd - 1) & 15] =
                    (par2 && !taken_stack[(ppd - 1) & 15]) ? 1 : 0;
                taken_stack[(ppd - 1) & 15] = 1;
              } else if (tk->kind == CDD_TOKEN_PREPROC_ENDIF) {
                ppd--;
              }
              cur_act = (ppd == 0) ? 1 : act_stack[(ppd - 1) & 15];
              continue;
            }
            if (!cur_act)
              continue;
            if (tk->kind == CDD_TOKEN_LBRACKET) {
              rc = c_low_find_matching_delim(stoks, sk, srb, &sk);
              if (rc != CDD_C_SUCCESS)
                return rc;
              continue;
            }
            if (tk->kind == CDD_TOKEN_IDENTIFIER) {
              last_id = sk;
            } else if ((tk->kind == CDD_TOKEN_SEMICOLON ||
                        tk->kind == CDD_TOKEN_COMMA) &&
                       last_id != (size_t)-1) {
              char fnm[128];
              size_t fl =
                  stoks[last_id].length < 127 ? stoks[last_id].length : 127;
              memcpy(fnm, stoks[last_id].start, fl);
              fnm[fl] = '\0';
              rc = cdd_cst_symbol_add_field(sym, fnm, "int", 0, 0);
              if (rc != CDD_C_SUCCESS)
                return rc;
              last_id = (size_t)-1;
            }
          }
          break;
        }
      }
    }
    *out_sym = sym;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Inspects `agg_sym->decl_node` tokens to determine whether direct
 * member `field_name` has a top-level `const` qualifier (`T *const f` or
 * `const T f`) requiring a non-const pointer cast when assigned field-by-field.
 *
 * @param[in] ctx Lowering context.
 * @param[in] agg_sym Owning struct/union tag symbol.
 * @param[in] field_name Direct member name.
 * @param[in] fp Optional `cdd_cst_field_info_t` metadata for `field_name`.
 * @param[out] out_is_ptr_const Set to 1 for top-level `const` pointers
 * (`const void *const dfa`).
 * @param[out] out_is_val_const Set to 1 for top-level `const` non-pointer
 * scalars (`const int x`).
 * @param[out] unqual_ty Receives unqualified scalar type when
 * `*out_is_val_const == 1`.
 * @param[in] unqual_cap Capacity of `unqual_ty`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_check_field_top_const(
    const struct c_lowering_ctx_t *ctx, const cdd_cst_symbol_t *agg_sym,
    const char *field_name, const cdd_cst_field_info_t *fp,
    int *out_is_ptr_const, int *out_is_val_const, char *unqual_ty,
    size_t unqual_cap) {
  size_t f_idx = 0, l_idx = 0;
  int found = 0;
  const cdd_token_t *toks;
  size_t lb, k;
  int bd = 0;
  cdd_c_error_t rc;

  *out_is_ptr_const = 0;
  *out_is_val_const = 0;
  unqual_ty[0] = '\0';
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  rc = c_low_node_tok_bounds(ctx->tree, agg_sym->decl_node, &f_idx, &l_idx,
                             &found);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!found) {
    if (fp != NULL) {
      *out_is_ptr_const = fp->is_ptr_const;
      if (fp->is_val_const) {
        const char *ts = fp->type_str + 6;
        CDD_SNPRINTF(unqual_ty, unqual_cap, "%s", ts);
        *out_is_val_const = 1;
      }
    }
    return CDD_C_SUCCESS;
  }
  toks = ctx->tree->base_tokens->tokens;

  /* Find opening `{` of THIS aggregate (matching tag if named) */
  lb = f_idx;
  if (strncmp(agg_sym->name, "__cdd_anon_tag_", 15) != 0) {
    for (k = f_idx; k < l_idx; k++) {
      int eq_ag = 0;
      rc = c_low_tok_eq(&toks[k], agg_sym->name, &eq_ag);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (eq_ag && toks[k + 1].kind == CDD_TOKEN_LBRACE) {
        lb = k + 1;
        break;
      }
    }
  }
  while (toks[lb].kind != CDD_TOKEN_LBRACE)
    lb++;

  bd = 1;
  for (k = lb + 1; k <= l_idx && bd > 0; k++) {
    int eq_fn = 0;
    if (toks[k].kind == CDD_TOKEN_LBRACE) {
      bd++;
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_RBRACE) {
      bd--;
      continue;
    }
    if (bd != 1)
      continue;
    rc = c_low_tok_eq(&toks[k], field_name, &eq_fn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (eq_fn && (toks[k + 1].kind == CDD_TOKEN_SEMICOLON ||
                  toks[k + 1].kind == CDD_TOKEN_COMMA ||
                  toks[k + 1].kind == CDD_TOKEN_COLON)) {
      size_t decl_s = k;
      size_t seg_s = k;
      size_t last_star = 0;
      int has_star = 0;
      size_t m;
      while (decl_s > lb + 1 && toks[decl_s - 1].kind != CDD_TOKEN_SEMICOLON &&
             toks[decl_s - 1].kind != CDD_TOKEN_RBRACE) {
        decl_s--;
      }
      while (seg_s > decl_s && toks[seg_s - 1].kind != CDD_TOKEN_COMMA)
        seg_s--;
      for (m = seg_s; m < k; m++) {
        if (toks[m].kind == CDD_TOKEN_STAR) {
          has_star = 1;
          last_star = m;
        }
      }
      if (has_star) {
        for (m = last_star + 1; m < k; m++) {
          int eq_c = 0;
          rc = c_low_tok_eq(&toks[m], "const", &eq_c);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (eq_c) {
            *out_is_ptr_const = 1;
            return CDD_C_SUCCESS;
          }
        }
      } else {
        int base_const = 0;
        for (m = decl_s; m < k; m++) {
          int eq_c = 0;
          if (toks[m].kind == CDD_TOKEN_COMMA)
            break;
          rc = c_low_tok_eq(&toks[m], "const", &eq_c);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (eq_c) {
            base_const = 1;
            break;
          }
        }
        if (base_const && !fp->is_bitfield) {
          const char *ts = fp->type_str;
          if (strncmp(ts, "const ", 6) == 0)
            ts += 6;
          CDD_SNPRINTF(unqual_ty, unqual_cap, "%s", ts);
          *out_is_val_const = 1;
        }
      }
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a C89 leaf field assignment `<lhs> = <rhs>;` onto `sb`, using
 * a non-const pointer cast (`*(void **)&<lhs> = (void *)<rhs>;` or
 * `*(T *)&<lhs> = <rhs>;`) when the target struct member is top-level `const`.
 *
 * @param[in,out] sb Destination dynamic buffer.
 * @param[in] ctx Lowering context.
 * @param[in] agg_sym Optional owning struct/union symbol of the leaf field.
 * @param[in] fld_name Optional leaf field name.
 * @param[in] fp Optional field info for `fld_name`.
 * @param[in] lhs Full lvalue expression string (e.g. `"mctx.dfa"`).
 * @param[in] rhs Value expression string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t c_low_emit_const_safe_assign(
    struct c_low_strbuf_t *sb, const struct c_lowering_ctx_t *ctx,
    const cdd_cst_symbol_t *agg_sym, const char *fld_name,
    const cdd_cst_field_info_t *fp, const char *lhs, const char *rhs) {
  int is_ptr_const = 0;
  int is_val_const = 0;
  char unqual_ty[128];
  cdd_c_error_t rc;

  if (agg_sym != NULL) {
    rc = c_low_check_field_top_const(ctx, agg_sym, fld_name, fp, &is_ptr_const,
                                     &is_val_const, unqual_ty,
                                     sizeof(unqual_ty));
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (is_ptr_const) {
    int simple_rhs = 1;
    const char *p;
    for (p = rhs; *p != '\0'; p++) {
      if (!C_LOW_IS_ID_CHAR(*p)) {
        simple_rhs = 0;
        break;
      }
    }
    return c_low_sb_append_n(sb, 5, " *(void **)&", lhs,
                             simple_rhs ? " = (void *)" : " = (void *)(", rhs,
                             simple_rhs ? ";" : ");");
  }
  if (is_val_const) {
    return c_low_sb_append_n(sb, 7, " *(", unqual_ty, " *)&", lhs, " = ", rhs,
                             ";");
  }
  return c_low_sb_append_n(sb, 5, " ", lhs, " = ", rhs, ";");
}

/**
 * @brief Checks whether `toks[s..e_excl)` is a pure brace-enclosed zero
 * initializer (`{}`, `{ 0 }`, `{ { 0 } }`) whose assignment can be elided after
 * zero-initialization of the enclosing object.
 *
 * @param[in] toks Token array.
 * @param[in] s Inclusive start index (`toks[s]` must be `{`).
 * @param[in] e_excl Exclusive end index (`toks[e_excl - 1]` must be `}`).
 * @param[out] out_is_zero Set to 1 if pure zero brace initializer, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_is_zero_brace_init(const cdd_token_t *toks, size_t s,
                                              size_t e_excl, int *out_is_zero) {
  size_t k = 0;
  cdd_c_error_t rc;
  *out_is_zero = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_next_nz(toks, s + 1, e_excl - 1, &k);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (k + 1 < e_excl) {
    if (toks[k].kind != CDD_TOKEN_LBRACE && toks[k].kind != CDD_TOKEN_RBRACE &&
        toks[k].kind != CDD_TOKEN_COMMA &&
        !(toks[k].kind == CDD_TOKEN_NUMBER && toks[k].length == 1 &&
          toks[k].start[0] == '0')) {
      return CDD_C_SUCCESS;
    }
    rc = c_low_next_nz(toks, k + 1, e_excl - 1, &k);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  *out_is_zero = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `toks[vs..ve)` is a single balanced `{ ... }` brace list
 * (and NOT a compound expression like `{ 1 } + dyn`).
 *
 * @param[in] toks Token array.
 * @param[in] vs Start index (trimmed of empty tokens).
 * @param[in] ve Exclusive end index (trimmed of empty tokens).
 * @param[out] out_is_grp Set to 1 if `toks[vs]` is `{` and its matching `}` is
 * `ve - 1`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_is_single_brace_group(const cdd_token_t *toks,
                                                 size_t vs, size_t ve,
                                                 int *out_is_grp) {
  size_t k;
  int bd = 0;
  *out_is_grp = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (vs + 2 > ve || toks[vs].kind != CDD_TOKEN_LBRACE ||
      toks[ve - 1].kind != CDD_TOKEN_RBRACE)
    return CDD_C_SUCCESS;
  for (k = vs;; k++) {
    if (toks[k].kind == CDD_TOKEN_LBRACE)
      bd++;
    else if (toks[k].kind == CDD_TOKEN_RBRACE) {
      bd--;
      if (bd == 0) {
        *out_is_grp = (k + 1 == ve) ? 1 : 0;
        break;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Strips one array dimension suffix (`[N]` or `*` array decay marker)
 * from `type_str` into `out_elem_ty`.
 *
 * @param[in] type_str Aggregate field or array element type string.
 * @param[out] out_elem_ty Destination buffer for element type.
 * @param[in] cap Capacity of `out_elem_ty`.
 * @param[out] out_is_arr Set to 1 if `type_str` had an array `[` dimension.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_strip_one_arr_dim(const char *type_str,
                                             char *out_elem_ty, size_t cap,
                                             int *out_is_arr) {
  const char *lbr;
  *out_is_arr = 0;
  out_elem_ty[0] = '\0';
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  lbr = strchr(type_str, '[');
  if (lbr) {
    size_t pfx = (size_t)(lbr - type_str);
    const char *rbr = strchr(lbr, ']');
    *out_is_arr = 1;
    CDD_SNPRINTF(out_elem_ty, cap, "%.*s%s", (int)pfx, type_str, rbr + 1);
  } else {
    CDD_SNPRINTF(out_elem_ty, cap, "%s", type_str);
  }
  return CDD_C_SUCCESS;
}

static cdd_c_error_t c_low_emit_agg_leaf_assigns(
    struct c_low_strbuf_t *sb, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const cdd_cst_symbol_t *agg_sym,
    int is_uni, const char *arr_elem_ty, const char *lhs_prefix,
    const cdd_token_t *toks, size_t s, size_t e_excl, int base_is_zeroed);

/**
 * @brief Checks whether `toks[vs..ve)` is a single `{ ... }` brace group and
 * (when `base_is_zeroed != 0`) whether it is an elidable `{ 0 }` zero group.
 *
 * @param[in] toks Base token array.
 * @param[in] vs Inclusive item start index.
 * @param[in] ve Exclusive item end index.
 * @param[in] base_is_zeroed Non-zero if enclosing aggregate was zeroed.
 * @param[out] out_grp Receives 1 if `toks[vs..ve)` is a single `{ ... }` group.
 * @param[out] out_zb Receives 1 if elidable zero group (`base_is_zeroed != 0`).
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_check_grp_and_zero(const cdd_token_t *toks,
                                              size_t vs, size_t ve,
                                              int base_is_zeroed, int *out_grp,
                                              int *out_zb) {
  cdd_c_error_t rc;
  *out_grp = 0;
  *out_zb = 0;
  rc = c_low_is_single_brace_group(toks, vs, ve, out_grp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (*out_grp && base_is_zeroed) {
    return c_low_is_zero_brace_init(toks, vs, ve, out_zb);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Recursively emits leaf assignments for an array element `{ ... }`
 * brace interior `toks[inner_s..inner_e)`.
 *
 * @param[in,out] sb Destination dynamic string buffer.
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab TU macro table.
 * @param[in] arr_elem_ty Array element type string (or NULL for fallback).
 * @param[in] elem_lhs Element lvalue string (`arr[i]`).
 * @param[in] toks Token array containing `{ ... }` interior.
 * @param[in] inner_s Start token index inside `{`.
 * @param[in] inner_e Exclusive end token index (`}` index).
 * @param[in] base_is_zeroed 1 if base aggregate was zero-initialized.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_emit_elem_brace_group(
    struct c_low_strbuf_t *sb, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const char *arr_elem_ty,
    const char *elem_lhs, const cdd_token_t *toks, size_t inner_s,
    size_t inner_e, int base_is_zeroed) {
  cdd_cst_symbol_t *el_sym = NULL;
  int el_u = 0;
  char sub_arr_ty[160];
  int el_is_arr = 0;
  const char *ty = arr_elem_ty ? arr_elem_ty : "int";
  cdd_c_error_t rc;
  rc = c_low_strip_one_arr_dim(ty, sub_arr_ty, sizeof(sub_arr_ty), &el_is_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!el_is_arr) {
    rc = c_low_lookup_agg_sym(ctx, ty, &el_sym, &el_u);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return c_low_emit_agg_leaf_assigns(sb, ctx, mac_tab, el_sym, el_u,
                                     el_is_arr ? sub_arr_ty : NULL, elem_lhs,
                                     toks, inner_s, inner_e, base_is_zeroed);
}

/**
 * @brief Recursively emits leaf assignments for a struct/union field `{ ... }`
 * brace group `toks[grp_s..grp_e)`.
 *
 * @param[in,out] sb Destination dynamic string buffer.
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab TU macro table.
 * @param[in] fp Optional field metadata for the target member.
 * @param[in] fld_lhs Member lvalue string (`obj.field`).
 * @param[in] toks Token array containing `{ ... }`.
 * @param[in] grp_s Index of opening `{`.
 * @param[in] grp_e Exclusive end index after closing `}`.
 * @param[in] base_is_zeroed 1 if base aggregate was zero-initialized.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_emit_field_brace_group(
    struct c_low_strbuf_t *sb, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const cdd_cst_field_info_t *fp,
    const char *fld_lhs, const cdd_token_t *toks, size_t grp_s, size_t grp_e,
    int base_is_zeroed) {
  cdd_cst_symbol_t *sub_sym = NULL;
  int sub_u = 0;
  char el_ty[160];
  int f_is_arr = 0;
  cdd_c_error_t rc;
  el_ty[0] = '\0';
  if (fp != NULL) {
    rc = c_low_strip_one_arr_dim(fp->type_str, el_ty, sizeof(el_ty), &f_is_arr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (fp->array_len > 0)
      f_is_arr = 1;
    if (!f_is_arr) {
      rc = c_low_lookup_agg_sym(ctx, fp->type_str, &sub_sym, &sub_u);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  if (f_is_arr || (sub_sym == NULL && toks[grp_s + 1].kind != CDD_TOKEN_DOT)) {
    return c_low_emit_agg_leaf_assigns(
        sb, ctx, mac_tab, NULL, 0, el_ty[0] != '\0' ? el_ty : "int", fld_lhs,
        toks, grp_s + 1, grp_e - 1, base_is_zeroed);
  }
  return c_low_emit_agg_leaf_assigns(sb, ctx, mac_tab, sub_sym, sub_u, NULL,
                                     fld_lhs, toks, grp_s + 1, grp_e - 1,
                                     base_is_zeroed);
}

/**
 * @brief Parses expanded macro text `exp_s` and emits C89 leaf assignments for
 * macro-wrapped array elements (`BC_LEX_KW_ENTRY`) or multi-field struct
 * initializers (`MAKE_ARG` / `DES_M`).
 *
 * @param[in,out] sb Destination dynamic string buffer.
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab TU macro table.
 * @param[in] agg_sym Optional target struct/union tag symbol.
 * @param[in] is_uni 1 if `agg_sym` is a `union`.
 * @param[in] arr_elem_ty Array element type string (NULL when lowering struct).
 * @param[in] lhs_prefix Base lvalue prefix.
 * @param[in] base_is_zeroed 1 if base aggregate was zero-initialized.
 * @param[in] exp_s Expanded macro body text.
 * @param[in,out] io_cur_idx Current array element cursor.
 * @param[in,out] io_cur_f Current struct field cursor.
 * @param[out] out_handled Set to 1 if `exp_s` was lowered as an aggregate item.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_try_emit_macro_leaf_assigns(
    struct c_low_strbuf_t *sb, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const cdd_cst_symbol_t *agg_sym,
    int is_uni, const char *arr_elem_ty, const char *lhs_prefix,
    int base_is_zeroed, const char *exp_s, int *io_cur_idx,
    const cdd_cst_field_info_t **io_cur_f, int *out_handled) {
  cdd_cst_tree_t *tmp_t = NULL;
  const cdd_token_t *mt;
  size_t mn;
  int is_m_grp = 0;
  cdd_c_error_t rc;

  *out_handled = 0;
  rc = cdd_cst_parse(az_span_create_from_str(exp_s), &tmp_t);
  if (rc != CDD_C_SUCCESS)
    return rc;
  mt = tmp_t->base_tokens->tokens;
  mn = tmp_t->base_tokens->size;
  rc = c_low_is_single_brace_group(mt, 0, mn, &is_m_grp);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
  }
  if (arr_elem_ty != NULL && is_m_grp) {
    /* Macro-wrapped struct element inside an array */
    struct c_low_strbuf_t el_lhs;
    int elem_i = (*io_cur_idx)++;
    memset(&el_lhs, 0, sizeof(el_lhs));
    rc = c_low_sb_append_n(&el_lhs, 2, lhs_prefix, "[");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&el_lhs), cdd_cst_tree_free(tmp_t)));
    }
    rc = c_low_sb_append_int(&el_lhs, elem_i);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&el_lhs), cdd_cst_tree_free(tmp_t)));
    }
    rc = c_low_sb_append(&el_lhs, "]");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&el_lhs), cdd_cst_tree_free(tmp_t)));
    }
    rc = c_low_emit_elem_brace_group(sb, ctx, mac_tab, arr_elem_ty, el_lhs.data,
                                     mt, 1, mn - 1, base_is_zeroed);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&el_lhs), cdd_cst_tree_free(tmp_t)));
    }
    rc = c_low_sb_free(&el_lhs);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
    }
    *out_handled = 1;
  } else if (arr_elem_ty == NULL) {
    /* Multi-field positional macro `MAKE_ARG(...)` or `{ ... }` inside a struct
       initializer */
    size_t ms = is_m_grp ? 1 : 0;
    size_t me = is_m_grp ? (mn - 1) : mn;
    while (ms < me) {
      size_t mie = 0;
      rc = c_low_scan_init_item_end(mt, ms, me, 0, &mie);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
      }
      if (mt[ms].kind == CDD_TOKEN_DOT) {
        rc = c_low_emit_agg_leaf_assigns(sb, ctx, mac_tab, agg_sym, is_uni,
                                         NULL, lhs_prefix, mt, ms, mie,
                                         base_is_zeroed);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
        }
      } else if (*io_cur_f != NULL) {
        char *mval = NULL;
        struct c_low_strbuf_t flhs;
        memset(&flhs, 0, sizeof(flhs));
        rc = c_low_slice_text_dup(mt, ms, mie, &mval);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
        }
        rc = c_low_sb_append_n(&flhs, 3, lhs_prefix, ".", (*io_cur_f)->name);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(mval);
          return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&flhs),
                                                   cdd_cst_tree_free(tmp_t)));
        }
        rc = c_low_emit_const_safe_assign(sb, ctx, agg_sym, (*io_cur_f)->name,
                                          *io_cur_f, flhs.data, mval);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(mval);
          return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&flhs),
                                                   cdd_cst_tree_free(tmp_t)));
        }
        C_CDD_FREE(mval);
        rc = c_low_sb_free(&flhs);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
        }
        *io_cur_f = is_uni ? NULL : (*io_cur_f)->next;
      }
      ms = (mie < me) ? (mie + 1) : mie;
    }
    *out_handled = 1;
  }
  return cdd_cst_tree_free(tmp_t);
}

/**
 * @brief Recursively lowers an aggregate (`struct`, `union`, or array) brace
 * initializer interior `toks[s..e_excl)` into valid C89 leaf scalar assignments
 * (`<lhs>.<field> = <val>;` / `<lhs>[i].<field> = <val>;`).
 *
 * @param[in,out] sb Destination dynamic string buffer.
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab TU `#define` macro table for expanding initializer macros.
 * @param[in] agg_sym Target struct/union tag symbol (NULL if array or unknown
 * struct).
 * @param[in] is_uni 1 if `agg_sym` is a `union`.
 * @param[in] arr_elem_ty Element type string when lowering an array (`NULL`
 * when lowering a struct/union).
 * @param[in] lhs_prefix Base lvalue prefix (e.g. `"filters"` or
 * `"__cdd_ci_1"`).
 * @param[in] toks Token array.
 * @param[in] s Start token index inside `{`.
 * @param[in] e_excl Exclusive end token index (`}` index).
 * @param[in] base_is_zeroed 1 if the base object was already initialized with
 * `= { 0 }` (allowing `{ 0 }` sub-arrays to be elided).
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_emit_agg_leaf_assigns(
    struct c_low_strbuf_t *sb, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const cdd_cst_symbol_t *agg_sym,
    int is_uni, const char *arr_elem_ty, const char *lhs_prefix,
    const cdd_token_t *toks, size_t s, size_t e_excl, int base_is_zeroed) {
  const cdd_cst_field_info_t *fields = agg_sym ? agg_sym->fields : NULL;
  const cdd_cst_field_info_t *cur_f = fields;
  const cdd_cst_field_info_t *branch_f = fields;
  int cur_idx = 0;
  int branch_idx = 0;
  size_t ek = s;
  cdd_c_error_t rc;

  while (ek < e_excl) {
    size_t ee = 0;
    int ek_pp = 0;
    enum cdd_token_kind_t ek_kind = toks[ek].kind;

    if (toks[ek].length == 0 || ek_kind == CDD_TOKEN_COMMA) {
      ek++;
      continue;
    }
    rc = c_low_is_pp_tok(&toks[ek], &ek_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ek_pp) {
      if (ek_kind == CDD_TOKEN_PREPROC_IFDEF ||
          ek_kind == CDD_TOKEN_PREPROC_IFNDEF) {
        branch_f = cur_f;
        branch_idx = cur_idx;
      } else if (ek_kind == CDD_TOKEN_PREPROC_ELSE ||
                 ek_kind == CDD_TOKEN_PREPROC_ELIF) {
        cur_f = branch_f;
        cur_idx = branch_idx;
      }
      rc = c_low_sb_append(sb, "\n");
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_sb_append_len(sb, (const char *)toks[ek].start,
                               toks[ek].length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_sb_append(sb, "\n");
      if (rc != CDD_C_SUCCESS)
        return rc;
      ek++;
      continue;
    }

    rc = c_low_scan_init_item_end(toks, ek, e_excl, 1, &ee);
    if (rc != CDD_C_SUCCESS)
      return rc;

    {
      size_t vs = 0;
      size_t ve = 0;
      int is_call_it = 0;

      rc = c_low_next_nz(toks, ek, ee, &vs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_prev_nz(toks, ee, &ve);
      if (rc != CDD_C_SUCCESS)
        return rc;

      /* Check if item `toks[vs..ve)` is a function-like TU macro call
         (`BC_LEX_KW_ENTRY(...)` or `MAKE_ARG(...)`) whose body expands to `{`
         or multiple positional comma items */
      rc = c_low_is_whole_call_item(toks, vs, ve, &is_call_it);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_call_it) {
        const struct c_low_tu_macro_t *mac = NULL;
        rc = c_low_find_macro(mac_tab, (const char *)toks[vs].start,
                              toks[vs].length, &mac);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (mac && mac->is_func &&
            (mac->body[0] == '{' || strchr(mac->body, ',') != NULL)) {
          char *exp_s = NULL;
          rc = c_low_expand_func_macro_call(mac, toks, vs + 1, ve - 1, &exp_s);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (exp_s != NULL) {
            int handled_mac = 0;
            rc = c_low_try_emit_macro_leaf_assigns(
                sb, ctx, mac_tab, agg_sym, is_uni, arr_elem_ty, lhs_prefix,
                base_is_zeroed, exp_s, &cur_idx, &cur_f, &handled_mac);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(exp_s);
              return rc;
            }
            C_CDD_FREE(exp_s);
            if (handled_mac) {
              rc = c_low_step_past_comma(toks, ee, e_excl, &ek);
              if (rc != CDD_C_SUCCESS)
                return rc;
              continue;
            }
          }
        }
      }

      /* 1. Struct designator `.field... = val` */
      if (toks[vs].kind == CDD_TOKEN_DOT) {
        size_t eq_k = 0;
        rc = c_low_find_top_assign(toks, vs + 1, ve, &eq_k);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (eq_k < ve) {
          struct c_low_strbuf_t sub_lhs;
          const cdd_cst_symbol_t *step_owner = agg_sym;
          const cdd_cst_field_info_t *step_fp = NULL;
          char last_fn[96];
          size_t pk = vs;
          int first_dot = 1;
          size_t rvs = 0, rve = 0;

          memset(&sub_lhs, 0, sizeof(sub_lhs));
          last_fn[0] = '\0';
          rc = c_low_sb_append(&sub_lhs, lhs_prefix);
          if (rc != CDD_C_SUCCESS)
            return rc;

          rc = c_low_next_nz(toks, vs, eq_k, &pk);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
          }
          while (pk < eq_k) {
            int next_is_id = 0;
            if (toks[pk].kind == CDD_TOKEN_DOT) {
              rc = c_low_is_ident_tok(&toks[pk + 1], &next_is_id);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
            }
            if (next_is_id) {
              const cdd_token_t *ftok = &toks[pk + 1];
              const cdd_cst_field_info_t *fp_it;
              rc = c_low_slice_text(toks, pk + 1, pk + 2, last_fn,
                                    sizeof(last_fn));
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              rc = c_low_sb_append(&sub_lhs, ".");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              rc = c_low_sb_append_len(&sub_lhs, (const char *)ftok->start,
                                       ftok->length);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              if (step_fp != NULL) {
                cdd_cst_symbol_t *nsym = NULL;
                int nu = 0;
                rc = c_low_lookup_agg_sym(ctx, step_fp->type_str, &nsym, &nu);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                }
                step_owner = nsym;
              }
              step_fp = NULL;
              if (step_owner) {
                for (fp_it = step_owner->fields; fp_it; fp_it = fp_it->next) {
                  int eq_fp = 0;
                  rc = c_low_tok_eq(ftok, fp_it->name, &eq_fp);
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                  }
                  if (eq_fp) {
                    step_fp = fp_it;
                    if (first_dot) {
                      cur_f = is_uni ? NULL : fp_it->next;
                    }
                    break;
                  }
                }
              }
              first_dot = 0;
              pk += 2;
            } else {
              char *raw_p = NULL;
              size_t md_p = 0;
              size_t pe;
              rc = c_low_find_matching_delim(toks, pk, eq_k, &md_p);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              pe = md_p + 1;
              step_owner = NULL;
              last_fn[0] = '\0';
              rc = c_low_slice_text_dup(toks, pk, pe, &raw_p);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              rc = c_low_sb_append(&sub_lhs, raw_p);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(raw_p);
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              C_CDD_FREE(raw_p);
              pk = pe;
            }
            rc = c_low_next_nz(toks, pk, eq_k, &pk);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
          }

          rc = c_low_next_nz(toks, eq_k + 1, ve, &rvs);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
          }
          rc = c_low_prev_nz(toks, ve, &rve);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
          }
          {
            int is_grp = 0, is_zb = 0;
            rc = c_low_check_grp_and_zero(toks, rvs, rve, base_is_zeroed,
                                          &is_grp, &is_zb);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
            if (is_grp) {
              if (!is_zb) {
                rc = c_low_emit_field_brace_group(sb, ctx, mac_tab, step_fp,
                                                  sub_lhs.data, toks, rvs, rve,
                                                  base_is_zeroed);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                }
              }
            } else if (rvs < rve) {
              char *val_s = NULL;
              rc = c_low_slice_text_dup(toks, rvs, rve, &val_s);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              rc = c_low_emit_const_safe_assign(
                  sb, ctx, step_owner, last_fn[0] != '\0' ? last_fn : NULL,
                  step_fp, sub_lhs.data, val_s);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(val_s);
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              C_CDD_FREE(val_s);
            }
          }
          rc = c_low_sb_free(&sub_lhs);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else if (toks[vs].kind == CDD_TOKEN_LBRACKET) {
        /* 2. Array index `[idx] = val` or range `[lo ... hi] = val` */
        size_t rbk = 0;
        rc = c_low_find_matching_delim(toks, vs, ve, &rbk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rbk + 1 < ve) {
          size_t eq_k = rbk + 1;
          while (eq_k < ve && toks[eq_k].kind != CDD_TOKEN_ASSIGN)
            eq_k++;
          if (eq_k < ve) {
            size_t dot3 = 0;
            int is_rng = 0;
            long lo_v = 0, hi_v = 0;
            int lo_ok = 0, hi_ok = 0;
            size_t rvs = 0, rve = 0;
            int is_grp = 0, is_zb = 0;
            char *tail_p = NULL;
            rc = c_low_find_range_ellipsis(toks, vs + 1, rbk, &dot3, &is_rng);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_rng) {
              rc = c_low_eval_const_int_expr(ctx, mac_tab, NULL, toks, vs + 1,
                                             dot3, 0, &lo_v, &lo_ok);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = c_low_eval_const_int_expr(ctx, mac_tab, NULL, toks, dot3 + 3,
                                             rbk, 0, &hi_v, &hi_ok);
              if (rc != CDD_C_SUCCESS)
                return rc;
            } else {
              rc = c_low_eval_const_int_expr(ctx, mac_tab, NULL, toks, vs + 1,
                                             rbk, 0, &lo_v, &lo_ok);
              if (rc != CDD_C_SUCCESS)
                return rc;
              hi_v = lo_v;
              hi_ok = lo_ok;
            }
            if (rbk + 1 < eq_k) {
              rc = c_low_slice_text_dup(toks, rbk + 1, eq_k, &tail_p);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            rc = c_low_next_nz(toks, eq_k + 1, ve, &rvs);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(tail_p);
              return rc;
            }
            rc = c_low_prev_nz(toks, ve, &rve);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(tail_p);
              return rc;
            }
            rc = c_low_check_grp_and_zero(toks, rvs, rve, base_is_zeroed,
                                          &is_grp, &is_zb);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(tail_p);
              return rc;
            }
            if (is_rng && lo_ok && hi_ok && lo_v >= 0 && lo_v <= hi_v) {
              long ri;
              cur_idx = (int)hi_v + 1;
              for (ri = lo_v; ri <= hi_v; ri++) {
                struct c_low_strbuf_t sub_lhs;
                memset(&sub_lhs, 0, sizeof(sub_lhs));
                rc = c_low_sb_append_n(&sub_lhs, 2, lhs_prefix, "[");
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(tail_p);
                  return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                }
                rc = c_low_sb_append_int(&sub_lhs, (int)ri);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(tail_p);
                  return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                }
                rc = c_low_sb_append_n(&sub_lhs, 2, "]",
                                       tail_p != NULL ? tail_p : "");
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(tail_p);
                  return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                }
                if (is_grp) {
                  if (!is_zb) {
                    rc = c_low_emit_elem_brace_group(
                        sb, ctx, mac_tab, arr_elem_ty, sub_lhs.data, toks,
                        rvs + 1, rve - 1, base_is_zeroed);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(tail_p);
                      return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                    }
                  }
                } else {
                  char *val_s = NULL;
                  rc = c_low_slice_text_dup(toks, rvs, rve, &val_s);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(tail_p);
                    return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                  }
                  rc = c_low_emit_const_safe_assign(sb, ctx, NULL, NULL, NULL,
                                                    sub_lhs.data, val_s);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(val_s);
                    C_CDD_FREE(tail_p);
                    return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                  }
                  C_CDD_FREE(val_s);
                }
                rc = c_low_sb_free(&sub_lhs);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(tail_p);
                  return rc;
                }
              }
            } else {
              char *idx_s = NULL;
              struct c_low_strbuf_t sub_lhs;
              memset(&sub_lhs, 0, sizeof(sub_lhs));
              rc = c_low_slice_text_dup(toks, vs + 1, rbk, &idx_s);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(tail_p);
                return rc;
              }
              cur_idx = (lo_ok ? (int)lo_v : atoi(idx_s)) + 1;
              rc = c_low_sb_append_n(&sub_lhs, 5, lhs_prefix, "[", idx_s, "]",
                                     tail_p != NULL ? tail_p : "");
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(idx_s);
                C_CDD_FREE(tail_p);
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              C_CDD_FREE(idx_s);
              if (is_grp) {
                if (!is_zb) {
                  rc = c_low_emit_elem_brace_group(
                      sb, ctx, mac_tab, arr_elem_ty, sub_lhs.data, toks,
                      rvs + 1, rve - 1, base_is_zeroed);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(tail_p);
                    return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                  }
                }
              } else if (rvs < rve) {
                char *val_s = NULL;
                rc = c_low_slice_text_dup(toks, rvs, rve, &val_s);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(tail_p);
                  return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                }
                rc = c_low_emit_const_safe_assign(sb, ctx, NULL, NULL, NULL,
                                                  sub_lhs.data, val_s);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(val_s);
                  C_CDD_FREE(tail_p);
                  return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
                }
                C_CDD_FREE(val_s);
              }
              rc = c_low_sb_free(&sub_lhs);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(tail_p);
                return rc;
              }
            }
            C_CDD_FREE(tail_p);
          }
        }
      } else if (arr_elem_ty != NULL) {
        /* 3. Positional array element */
        int elem_i = cur_idx++;
        struct c_low_strbuf_t sub_lhs;
        int is_grp = 0, is_zb = 0;
        memset(&sub_lhs, 0, sizeof(sub_lhs));
        rc = c_low_sb_append_n(&sub_lhs, 2, lhs_prefix, "[");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
        }
        rc = c_low_sb_append_int(&sub_lhs, elem_i);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
        }
        rc = c_low_sb_append(&sub_lhs, "]");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
        }
        rc = c_low_check_grp_and_zero(toks, vs, ve, base_is_zeroed, &is_grp,
                                      &is_zb);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
        }
        if (is_grp) {
          if (!is_zb) {
            rc = c_low_emit_elem_brace_group(sb, ctx, mac_tab, arr_elem_ty,
                                             sub_lhs.data, toks, vs + 1, ve - 1,
                                             base_is_zeroed);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
          }
        } else {
          char *val_s = NULL;
          rc = c_low_slice_text_dup(toks, vs, ve, &val_s);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
          }
          rc = c_low_emit_const_safe_assign(sb, ctx, NULL, NULL, NULL,
                                            sub_lhs.data, val_s);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(val_s);
            return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
          }
          C_CDD_FREE(val_s);
        }
        rc = c_low_sb_free(&sub_lhs);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (cur_f != NULL) {
        /* 4. Positional struct/union field */
        struct c_low_strbuf_t sub_lhs;
        int is_grp = 0, is_zb = 0;
        memset(&sub_lhs, 0, sizeof(sub_lhs));
        rc = c_low_sb_append_n(&sub_lhs, 3, lhs_prefix,
                               cur_f->name[0] == '\0' ? "" : ".", cur_f->name);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
        }
        rc = c_low_check_grp_and_zero(toks, vs, ve, base_is_zeroed, &is_grp,
                                      &is_zb);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
        }
        if (is_grp) {
          if (!is_zb) {
            rc = c_low_emit_field_brace_group(sb, ctx, mac_tab, cur_f,
                                              sub_lhs.data, toks, vs, ve,
                                              base_is_zeroed);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
          }
        } else {
          char *val_s = NULL;
          const cdd_cst_symbol_t *leaf_owner = agg_sym;
          const cdd_cst_field_info_t *leaf_f = cur_f;
          while (leaf_f->name[0] == '\0') {
            cdd_cst_symbol_t *anon_s = NULL;
            int anon_u = 0;
            rc = c_low_lookup_agg_sym(ctx, leaf_f->type_str, &anon_s, &anon_u);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
            leaf_owner = anon_s;
            leaf_f = anon_s->fields;
            if (leaf_f->name[0] != '\0') {
              rc = c_low_sb_append_n(&sub_lhs, 2, ".", leaf_f->name);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
            }
          }
          rc = c_low_slice_text_dup(toks, vs, ve, &val_s);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
          }
          rc = c_low_emit_const_safe_assign(sb, ctx, leaf_owner, leaf_f->name,
                                            leaf_f, sub_lhs.data, val_s);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(val_s);
            return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
          }
          C_CDD_FREE(val_s);
        }
        rc = c_low_sb_free(&sub_lhs);
        if (rc != CDD_C_SUCCESS)
          return rc;
        cur_f = is_uni ? NULL : cur_f->next;
      }
    }
    rc = c_low_step_past_comma(toks, ee, e_excl, &ek);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

static cdd_c_error_t c_low_build_positional_struct_init(
    const struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    const cdd_cst_symbol_t *agg_sym, int is_uni, const cdd_token_t *toks,
    size_t s, size_t e_excl, char **out_pos);

/**
 * @brief Formats or recursively converts a struct field's initializer value
 * `toks[vs..ve)` into C89 positional form when `fp` is a nested struct/union.
 *
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab Optional TU macro table.
 * @param[in] fp Target struct/union field metadata.
 * @param[in] toks Token array.
 * @param[in] vs Value start index.
 * @param[in] ve Value exclusive end index.
 * @param[out] out_val Receives heap-allocated C89 initializer fragment.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_build_sub_field_init(
    const struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    const cdd_cst_field_info_t *fp, const cdd_token_t *toks, size_t vs,
    size_t ve, char **out_val) {
  int is_grp = 0;
  cdd_c_error_t rc;
  *out_val = NULL;
  rc = c_low_is_single_brace_group(toks, vs, ve, &is_grp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_grp && fp->array_len == 0) {
    cdd_cst_symbol_t *sub_sym = NULL;
    int sub_u = 0;
    int has_f = 0;
    rc = c_low_lookup_agg_sym(ctx, fp->type_str, &sub_sym, &sub_u);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_sym_has_fields(sub_sym, &has_f);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (has_f) {
      rc = c_low_build_positional_struct_init(ctx, mac_tab, sub_sym, sub_u,
                                              toks, vs + 1, ve - 1, out_val);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  if (*out_val == NULL) {
    return c_low_slice_text_dup(toks, vs, ve, out_val);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses expanded macro text `exp_s` and applies its positional items or
 * whole-brace initializer to `c_low_build_positional_struct_init`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab Optional TU macro table.
 * @param[in] agg_sym Target struct/union symbol.
 * @param[in] is_uni 1 if `agg_sym` is a `union`.
 * @param[in] s Outer initializer start index.
 * @param[in] e_excl Outer initializer exclusive end index.
 * @param[in] vs Macro call item start index.
 * @param[in] ve Macro call item exclusive end index.
 * @param[in] exp_s Expanded macro body text.
 * @param[in] nf Total positional slots in `fvals`.
 * @param[in,out] fvals Slot value array.
 * @param[in,out] io_cur_pos_f Current positional field slot cursor.
 * @param[out] out_pos Whole-initializer output pointer when delegated.
 * @param[out] out_delegated Set to 1 if `exp_s` was a whole-struct `{ ... }`
 * delegated directly into `*out_pos`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_apply_expanded_pos_macro(
    const struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    const cdd_cst_symbol_t *agg_sym, int is_uni, size_t s, size_t e_excl,
    size_t vs, size_t ve, const char *exp_s, size_t nf, char **fvals,
    size_t *io_cur_pos_f, char **out_pos, int *out_delegated) {
  cdd_cst_tree_t *tmp_t = NULL;
  const cdd_token_t *mt;
  size_t mn;
  int is_m_grp = 0;
  size_t ms, me;
  cdd_c_error_t rc;

  *out_delegated = 0;
  rc = cdd_cst_parse(az_span_create_from_str(exp_s), &tmp_t);
  if (rc != CDD_C_SUCCESS)
    return rc;
  mt = tmp_t->base_tokens->tokens;
  mn = tmp_t->base_tokens->size;
  rc = c_low_is_single_brace_group(mt, 0, mn, &is_m_grp);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
  }
  ms = is_m_grp ? 1 : 0;
  me = is_m_grp ? (mn - 1) : mn;
  if (is_m_grp && s == vs && ve == e_excl) {
    *out_delegated = 1;
    rc = c_low_build_positional_struct_init(ctx, mac_tab, agg_sym, is_uni, mt,
                                            ms, me, out_pos);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
    }
    return cdd_cst_tree_free(tmp_t);
  }
  while (ms < me) {
    size_t mie = 0;
    rc = c_low_scan_init_item_end(mt, ms, me, 0, &mie);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
    }
    if (*io_cur_pos_f < nf) {
      char *mval = NULL;
      rc = c_low_slice_text_dup(mt, ms, mie, &mval);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_cst_tree_free(tmp_t));
      }
      C_CDD_FREE(fvals[*io_cur_pos_f]);
      fvals[(*io_cur_pos_f)++] = mval;
    }
    ms = (mie < me) ? (mie + 1) : mie;
  }
  return cdd_cst_tree_free(tmp_t);
}

/**
 * @brief Parses accumulated chained designators (`nested_src`, e.g.
 * `".range.min = 2, .range.max = 9"`) and builds a C89 positional sub-struct
 * initializer string.
 *
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab Optional TU macro table.
 * @param[in] sub_sym Nested struct/union tag symbol.
 * @param[in] sub_u 1 if `sub_sym` is a `union`.
 * @param[in] nested_src Accumulated designator items text.
 * @param[out] out_sub_pos Receives heap-allocated positional `{ ... }` string.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
c_low_parse_nested_pos_init(const struct c_lowering_ctx_t *ctx,
                            const struct c_low_macro_tab_t *mac_tab,
                            const cdd_cst_symbol_t *sub_sym, int sub_u,
                            const char *nested_src, char **out_sub_pos) {
  cdd_cst_tree_t *ntree = NULL;
  cdd_c_error_t rc;
  *out_sub_pos = NULL;
  rc = cdd_cst_parse(az_span_create_from_str(nested_src), &ntree);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_build_positional_struct_init(
      ctx, mac_tab, sub_sym, sub_u, ntree->base_tokens->tokens, 0,
      ntree->base_tokens->size, out_sub_pos);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(ntree));
  }
  return cdd_cst_tree_free(ntree);
}

/**
 * @brief Recursively constructs a heap-allocated C89 positional `{ v0, v1 }`
 * initializer string for `agg_sym` from brace interior `toks[s..e_excl)`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab TU `#define` macro table.
 * @param[in] agg_sym Struct or union tag symbol (`agg_sym->fields != NULL`).
 * @param[in] is_uni 1 if `agg_sym` is a `union` (only valid in C89 positional
 * form when initializing the first union member).
 * @param[in] toks Token array.
 * @param[in] s Start token index inside `{`.
 * @param[in] e_excl Exclusive end token index (`}` index).
 * @param[out] out_pos Receives heap-allocated `{ ... }` string, or NULL if
 * union designator targets a non-first union member.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_build_positional_struct_init(
    const struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    const cdd_cst_symbol_t *agg_sym, int is_uni, const cdd_token_t *toks,
    size_t s, size_t e_excl, char **out_pos) {
  const cdd_cst_field_info_t **f_arr = NULL;
  char **fvals = NULL;
  int *fcovered = NULL;
  struct c_low_strbuf_t *fnested = NULL;
  size_t nf = 0, fi, cur_pos_f = 0;
  const cdd_cst_field_info_t *fp;
  size_t ek = s;
  int last_macro_slot = -1;
  size_t last_macro_nargs = 0;
  struct c_low_strbuf_t out_sb;
  cdd_c_error_t rc;

  *out_pos = NULL;
  memset(&out_sb, 0, sizeof(out_sb));

  for (fp = agg_sym->fields; fp; fp = fp->next) {
    nf++;
    if (is_uni)
      break;
  }

  rc = gnu_malloc(nf * sizeof(*f_arr), (void **)&f_arr);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = gnu_malloc(nf * sizeof(*fvals), (void **)&fvals);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  memset(fvals, 0, nf * sizeof(*fvals));
  rc = gnu_malloc(nf * sizeof(*fcovered), (void **)&fcovered);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  memset(fcovered, 0, nf * sizeof(*fcovered));
  rc = gnu_malloc(nf * sizeof(*fnested), (void **)&fnested);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  memset(fnested, 0, nf * sizeof(*fnested));
  fi = 0;
  for (fp = agg_sym->fields; fp && fi < nf; fp = fp->next)
    f_arr[fi++] = fp;

  while (ek < e_excl) {
    size_t ee = 0;
    size_t vs = 0, ve = 0;
    int is_sep = 0;
    int is_call_it = 0;
    int dot_id = 0;

    rc = c_low_is_init_sep_or_pp(&toks[ek], &is_sep);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (is_sep) {
      ek++;
      continue;
    }
    rc = c_low_scan_init_item_end(toks, ek, e_excl, 1, &ee);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_next_nz(toks, ek, ee, &vs);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_prev_nz(toks, ee, &ve);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    /* Expand multi-field / brace TU macro (`MAKE_ARG(...)` /
       `BC_LEX_KW_ENTRY(...)`) if defined in `mac_tab` */
    rc = c_low_is_whole_call_item(toks, vs, ve, &is_call_it);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (is_call_it) {
      size_t ak = vs + 2, nargs_est = 0;
      while (ak < ve - 1) {
        size_t a_end = 0;
        size_t a_nz = 0;
        rc = c_low_scan_init_item_end(toks, ak, ve - 1, 0, &a_end);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = c_low_next_nz(toks, ak, a_end, &a_nz);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (a_nz < a_end)
          nargs_est++;
        ak = (a_end < ve - 1) ? (a_end + 1) : a_end;
      }
      if (mac_tab) {
        const struct c_low_tu_macro_t *mac = NULL;
        rc = c_low_find_macro(mac_tab, (const char *)toks[vs].start,
                              toks[vs].length, &mac);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (mac && mac->is_func &&
            (mac->body[0] == '{' || strchr(mac->body, ',') != NULL)) {
          char *exp_s = NULL;
          rc = c_low_expand_func_macro_call(mac, toks, vs + 1, ve - 1, &exp_s);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (exp_s != NULL) {
            int delegated_whole = 0;
            rc = c_low_apply_expanded_pos_macro(
                ctx, mac_tab, agg_sym, is_uni, s, e_excl, vs, ve, exp_s, nf,
                fvals, &cur_pos_f, out_pos, &delegated_whole);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(exp_s);
              goto cleanup;
            }
            C_CDD_FREE(exp_s);
            if (delegated_whole) {
              goto cleanup;
            }
            last_macro_slot = -1;
            rc = c_low_step_past_comma(toks, ee, e_excl, &ek);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            continue;
          }
        }
      }
      /* Unknown uppercase function-like macro call in positional slot: record
         arity in case it expands to multiple fields before `.subargs = 0` */
      {
        size_t ui;
        int all_up = 1;
        for (ui = 0; ui < toks[vs].length; ui++) {
          if (islower((unsigned char)toks[vs].start[ui])) {
            all_up = 0;
            break;
          }
        }
        if (all_up && nargs_est > 1) {
          last_macro_slot = (int)cur_pos_f;
          last_macro_nargs = nargs_est;
        }
      }
    }

    if (vs + 2 < ve && toks[vs].kind == CDD_TOKEN_DOT) {
      rc = c_low_is_ident_tok(&toks[vs + 1], &dot_id);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (dot_id) {
      const cdd_token_t *fn_t = &toks[vs + 1];
      size_t eq_k = 0;
      int matched_fi = -1;
      rc = c_low_find_top_assign(toks, vs + 2, ve, &eq_k);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      for (fi = 0; fi < nf; fi++) {
        int eq_f = 0;
        rc = c_low_tok_eq(fn_t, f_arr[fi]->name, &eq_f);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (eq_f) {
          matched_fi = (int)fi;
          break;
        }
      }
      if (is_uni && matched_fi < 0) {
        /* Designated non-first union member cannot be expressed as C89
           positional `{ ... }` */
        goto cleanup;
      }
      if (matched_fi >= 0 && eq_k < ve) {
        size_t ufi = (size_t)matched_fi;
        if (last_macro_slot >= 0 &&
            (size_t)last_macro_slot + last_macro_nargs == ufi) {
          size_t ci;
          for (ci = (size_t)last_macro_slot + 1; ci < ufi; ci++)
            fcovered[ci] = 1;
        }
        last_macro_slot = -1;
        if (eq_k > vs + 2 && toks[vs + 2].kind == CDD_TOKEN_DOT) {
          /* Chained nested designator `.u.range.min = 1` */
          char *sub_txt = NULL;
          rc = c_low_slice_text_dup(toks, vs + 2, ve, &sub_txt);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (fnested[ufi].len > 0) {
            rc = c_low_sb_append(&fnested[ufi], ", ");
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(sub_txt);
              goto cleanup;
            }
          }
          rc = c_low_sb_append(&fnested[ufi], sub_txt);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(sub_txt);
            goto cleanup;
          }
          C_CDD_FREE(sub_txt);
        } else {
          size_t rvs = 0;
          size_t rve = 0;
          char *vdup = NULL;
          rc = c_low_next_nz(toks, eq_k + 1, ve, &rvs);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = c_low_prev_nz(toks, ve, &rve);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = c_low_build_sub_field_init(ctx, mac_tab, f_arr[ufi], toks, rvs,
                                          rve, &vdup);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          C_CDD_FREE(fvals[ufi]);
          fvals[ufi] = vdup;
          fnested[ufi].len = 0;
        }
        cur_pos_f = ufi + 1;
      }
    } else if (cur_pos_f < nf) {
      char *vdup = NULL;
      rc = c_low_build_sub_field_init(ctx, mac_tab, f_arr[cur_pos_f], toks, vs,
                                      ve, &vdup);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      C_CDD_FREE(fvals[cur_pos_f]);
      fvals[cur_pos_f] = vdup;
      cur_pos_f++;
    }
    rc = c_low_step_past_comma(toks, ee, e_excl, &ek);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  /* Materialize any accumulated chained nested designators (`.u.range.min`) */
  for (fi = 0; fi < nf; fi++) {
    if (fnested[fi].len > 0) {
      cdd_cst_symbol_t *sub_sym = NULL;
      int sub_u = 0;
      int has_f = 0;
      rc = c_low_lookup_agg_sym(ctx, f_arr[fi]->type_str, &sub_sym, &sub_u);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = c_low_sym_has_fields(sub_sym, &has_f);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (has_f) {
        char *sub_pos = NULL;
        rc = c_low_parse_nested_pos_init(ctx, mac_tab, sub_sym, sub_u,
                                         fnested[fi].data, &sub_pos);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (!sub_pos)
          goto cleanup;
        C_CDD_FREE(fvals[fi]);
        fvals[fi] = sub_pos;
      }
    }
  }

  rc = c_low_sb_append(&out_sb, "{ ");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  {
    int any_emitted = 0;
    for (fi = 0; fi < nf; fi++) {
      const char *fv;
      if (fcovered[fi])
        continue;
      if (any_emitted) {
        rc = c_low_sb_append(&out_sb, ", ");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      fv = (fvals[fi] && fvals[fi][0] != '\0') ? fvals[fi] : "0";
      if (!fvals[fi] && (f_arr[fi]->array_len > 0 ||
                         strncmp(f_arr[fi]->type_str, "struct ", 7) == 0 ||
                         strncmp(f_arr[fi]->type_str, "union ", 6) == 0)) {
        fv = "{ 0 }";
      }
      rc = c_low_sb_append(&out_sb, fv);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      any_emitted = 1;
    }
  }
  rc = c_low_sb_append(&out_sb, " }");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = c_low_sb_array_free(fnested, nf);
  fnested = NULL;
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  *out_pos = out_sb.data;
  out_sb.data = NULL;
  out_sb.len = 0;
  out_sb.cap = 0;

cleanup:
  if (fvals) {
    for (fi = 0; fi < nf; fi++)
      C_CDD_FREE(fvals[fi]);
    C_CDD_FREE(fvals);
  }
  C_CDD_FREE(fcovered);
  C_CDD_FREE(f_arr);
  rc = cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_array_free(fnested, nf),
                                         c_low_sb_free(&out_sb)));
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_pos);
    *out_pos = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if identifier `tok` is a C control/operator keyword that can
 * never be a macro-wrapped compound literal (`if`, `while`, `for`, `switch`,
 * `sizeof`, `typeof`, `_Alignof`, `__attribute__`, `__declspec`).
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_non_cl Set to 1 if reserved control/operator keyword.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_is_non_cl_prefix_ident(const cdd_token_t *tok,
                                                  int *out_is_non_cl) {
  static const char *const k_non_cl[] = {
      "if",         "while",       "for",      "switch",      "return",
      "sizeof",     "typeof",      "__typeof", "__typeof__",  "_Alignof",
      "__alignof",  "__alignof__", "_Alignas", "__attribute", "__attribute__",
      "__declspec", "_Atomic",     "defined"};
  size_t k;
  *out_is_non_cl = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (k = 0; k < sizeof(k_non_cl) / sizeof(k_non_cl[0]); k++) {
    size_t kl = strlen(k_non_cl[k]);
    if (tok->length == kl && memcmp(tok->start, k_non_cl[k], kl) == 0) {
      *out_is_non_cl = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Extracts a heap-allocated initializer string (`"{ 0 }"` when empty)
 * for compound literal brace span `toks[lb..rb]`.
 *
 * @param[in] toks Base token array.
 * @param[in] lb Opening `{` token index.
 * @param[in] rb Closing `}` token index.
 * @param[out] out_init Receives heap-allocated initializer string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t c_low_cl_init_text_dup(const cdd_token_t *toks, size_t lb,
                                            size_t rb, char **out_init) {
  if (lb + 1 >= rb) {
    return c_low_strndup_heap("{ 0 }", 5, out_init);
  }
  return c_low_slice_text_dup(toks, lb, rb + 1, out_init);
}

/**
 * @brief Emits a hoisted `static` file-scope temporary declaration and replaces
 * file-scope compound literal `toks[cl_start..rb]` with `cl_name`.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] mac_tab TU macro table.
 * @param[in] cl_start Start token index of the compound literal.
 * @param[in] lb Opening `{` token index.
 * @param[in] rb Closing `}` token index.
 * @param[in] ty_raw Raw type text inside `(Type)`.
 * @param[in] has_arr 1 if `ty_raw` has an array `[` suffix at `br_idx`.
 * @param[in] br_idx Offset of `[` in `ty_raw` when `has_arr != 0`.
 * @param[in] init_s Default `{ ... }` initializer text.
 * @param[in] cl_name Synthetic temporary variable name (`__cdd_cl_N`).
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_emit_file_scope_cl(
    struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    size_t cl_start, size_t lb, size_t rb, const char *ty_raw, int has_arr,
    size_t br_idx, const char *init_s, const char *cl_name) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t stmt_s = cl_start;
  cdd_cst_symbol_t *fs_sym = NULL;
  int fs_u = 0;
  char *pos_fs = NULL;
  struct c_low_strbuf_t decl_sb;
  cdd_c_error_t rc;

  memset(&decl_sb, 0, sizeof(decl_sb));
  while (stmt_s > 0 &&
         tree->base_tokens->tokens[stmt_s - 1].kind != CDD_TOKEN_SEMICOLON &&
         tree->base_tokens->tokens[stmt_s - 1].kind != CDD_TOKEN_RBRACE) {
    int prev_pp = 0;
    rc = c_low_is_pp_tok(&tree->base_tokens->tokens[stmt_s - 1], &prev_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (prev_pp)
      break;
    stmt_s--;
  }
  if (!has_arr) {
    int has_f = 0;
    rc = c_low_lookup_agg_sym(ctx, ty_raw, &fs_sym, &fs_u);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_sym_has_fields(fs_sym, &has_f);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (has_f) {
      rc = c_low_build_positional_struct_init(ctx, mac_tab, fs_sym, fs_u,
                                              tree->base_tokens->tokens, lb + 1,
                                              rb, &pos_fs);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  rc = c_low_sb_append(&decl_sb, "static ");
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(pos_fs);
    return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
  }
  rc = c_low_sb_append_len(&decl_sb, ty_raw, has_arr ? br_idx : strlen(ty_raw));
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(pos_fs);
    return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
  }
  rc = c_low_sb_append_n(&decl_sb, 6, " ", cl_name,
                         has_arr ? (ty_raw + br_idx) : "", " = ",
                         pos_fs ? pos_fs : init_s, ";\n");
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(pos_fs);
    return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
  }
  C_CDD_FREE(pos_fs);
  rc =
      c_low_prepend_tok(tree, &tree->base_tokens->tokens[stmt_s], decl_sb.data);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
  }
  rc = c_low_sb_free(&decl_sb);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return c_low_replace_span(tree, cl_start, rb, cl_name);
}

/**
 * @brief Hoists a block-scope temporary declaration, emits statement-prefix C89
 * assignments, and replaces compound literal `toks[cl_start..rb]` with
 * `cl_name`.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] mac_tab TU macro table.
 * @param[in] blk_lb Enclosing `{` block token index.
 * @param[in] cl_start Start token index of the compound literal.
 * @param[in] lb Opening `{` token index of the compound literal.
 * @param[in] rb Closing `}` token index of the compound literal.
 * @param[in] ty_raw Raw type text inside `(Type)`.
 * @param[in] has_arr 1 if `ty_raw` has an array `[` suffix at `br_idx`.
 * @param[in] br_idx Offset of `[` in `ty_raw` when `has_arr != 0`.
 * @param[in] cid Monotonic compound literal ID.
 * @param[in] cl_name Synthetic temporary variable name (`__cdd_cl_N`).
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_emit_block_scope_cl(
    struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    size_t blk_lb, size_t cl_start, size_t lb, size_t rb, const char *ty_raw,
    int has_arr, size_t br_idx, int cid, const char *cl_name) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t stmt_s = cl_start;
  int pd2 = 0;
  int stopped_at_pp = 0;
  int in_unbraced_branch = 0;
  size_t branch_hdr_end = 0;
  struct c_low_strbuf_t top_sb;
  struct c_low_strbuf_t decl_sb;
  cdd_c_error_t rc;

  memset(&top_sb, 0, sizeof(top_sb));
  memset(&decl_sb, 0, sizeof(decl_sb));
  while (stmt_s > blk_lb + 1) {
    const cdd_token_t *prev_t = &tree->base_tokens->tokens[stmt_s - 1];
    enum cdd_token_kind_t sk = prev_t->kind;
    if (sk == CDD_TOKEN_RPAREN || sk == CDD_TOKEN_RBRACKET)
      pd2++;
    else if (sk == CDD_TOKEN_LPAREN || sk == CDD_TOKEN_LBRACKET) {
      if (pd2 > 0)
        pd2--;
    } else if (pd2 == 0) {
      int prev_pp = 0;
      rc = c_low_is_pp_tok(prev_t, &prev_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (prev_pp) {
        stopped_at_pp = 1;
        break;
      }
      if (sk == CDD_TOKEN_SEMICOLON || sk == CDD_TOKEN_RBRACE) {
        break;
      }
      if (sk == CDD_TOKEN_COLON) {
        /* Stop at label / `case:` / `default:` colon (not ternary `? :`) */
        size_t qk;
        int has_q = 0;
        for (qk = blk_lb + 1; qk + 1 < stmt_s; qk++) {
          if (tree->base_tokens->tokens[qk].kind == CDD_TOKEN_SEMICOLON)
            has_q = 0;
          else if (tree->base_tokens->tokens[qk].length == 1 &&
                   tree->base_tokens->tokens[qk].start[0] == '?')
            has_q = 1;
        }
        if (!has_q)
          break;
      }
    }
    stmt_s--;
  }

  /* Detect unbraced `if (...) <stmt>`, `else <stmt>`, `else if (...) <stmt>`,
     `for (...) <stmt>`, `while (...) <stmt>`, `do <stmt>` so setup wraps
     `<stmt>` in `{ ... }` and never orphans `else`! */
  {
    size_t cs = stmt_s;
    for (;;) {
      const cdd_token_t *ct;
      int is_hdr_kw = 0;
      int eq_do = 0;
      rc = c_low_next_nz(tree->base_tokens->tokens, cs, cl_start, &cs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (cs >= cl_start)
        break;
      ct = &tree->base_tokens->tokens[cs];
      if (ct->kind == CDD_TOKEN_KEYWORD_ELSE) {
        in_unbraced_branch = 1;
        branch_hdr_end = cs;
        cs++;
        continue;
      }
      if (ct->kind == CDD_TOKEN_KEYWORD_IF) {
        is_hdr_kw = 1;
      } else {
        rc = c_low_tok_eq(ct, "while", &is_hdr_kw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_hdr_kw) {
          rc = c_low_tok_eq(ct, "for", &is_hdr_kw);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!is_hdr_kw) {
          rc = c_low_tok_eq(ct, "switch", &is_hdr_kw);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      if (is_hdr_kw) {
        size_t lp_h = 0;
        size_t rp_h = 0;
        rc = c_low_next_nz(tree->base_tokens->tokens, cs + 1, cl_start, &lp_h);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_find_matching_delim(tree->base_tokens->tokens, lp_h,
                                       tree->base_tokens->size, &rp_h);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (cl_start > rp_h) {
          in_unbraced_branch = 1;
          branch_hdr_end = rp_h;
          cs = rp_h + 1;
          continue;
        }
        break;
      }
      rc = c_low_tok_eq(ct, "do", &eq_do);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (eq_do) {
        in_unbraced_branch = 1;
        branch_hdr_end = cs;
        cs++;
        continue;
      }
      break;
    }
  }

  if (has_arr) {
    char elem_ty_buf[160];
    const char *arr_tail = ty_raw + br_idx;
    size_t pfx_len = br_idx;
    char *last_star;
    size_t elen;
    CDD_SNPRINTF(elem_ty_buf, sizeof(elem_ty_buf), "%.*s", (int)pfx_len,
                 ty_raw);
    elen = strlen(elem_ty_buf);
    while (elem_ty_buf[elen - 1] == ' ')
      elem_ty_buf[--elen] = '\0';
    last_star = strrchr(elem_ty_buf, '*');
    if (last_star != NULL) {
      /* Preserve pointee `const` (`const char *[]`); strip only post-`*`
         top-level pointer `const` (`const char *const[]`) */
      last_star[1] = '\0';
    } else {
      if (strncmp(elem_ty_buf, "const ", 6) == 0) {
        memmove(elem_ty_buf, elem_ty_buf + 6, strlen(elem_ty_buf + 6) + 1);
      }
      elen = strlen(elem_ty_buf);
      if (elen >= 6 && strcmp(elem_ty_buf + elen - 6, " const") == 0) {
        elem_ty_buf[elen - 6] = '\0';
      }
    }
    rc = c_low_sb_append_n(&top_sb, 4, " ", elem_ty_buf, " ", cl_name);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
    }
    if (strcmp(arr_tail, "[]") == 0 || strcmp(arr_tail, "[ ]") == 0) {
      int cnt = 0;
      int max_el = -1;
      size_t ck = lb + 1;
      while (ck < rb) {
        size_t ce = 0;
        size_t cnz = 0;
        rc =
            c_low_scan_init_item_end(tree->base_tokens->tokens, ck, rb, 0, &ce);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
        }
        rc = c_low_next_nz(tree->base_tokens->tokens, ck, ce, &cnz);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
        }
        if (cnz < ce) {
          if (tree->base_tokens->tokens[cnz].kind == CDD_TOKEN_LBRACKET) {
            size_t rbk = 0;
            size_t d3 = 0;
            int is_rng_c = 0;
            long lv = 0;
            int lok = 0;
            rc = c_low_find_matching_delim(tree->base_tokens->tokens, cnz, ce,
                                           &rbk);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
            }
            rc = c_low_find_range_ellipsis(tree->base_tokens->tokens, cnz + 1,
                                           rbk, &d3, &is_rng_c);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
            }
            rc = c_low_eval_const_int_expr(
                ctx, mac_tab, NULL, tree->base_tokens->tokens,
                is_rng_c ? (d3 + 3) : (cnz + 1), rbk, 0, &lv, &lok);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
            }
            if (lok && lv >= 0)
              cnt = (int)lv;
          }
          if (cnt > max_el)
            max_el = cnt;
          cnt++;
        }
        ck = (ce < rb) ? (ce + 1) : ce;
      }
      cnt = (max_el >= 0) ? (max_el + 1) : 1;
      rc = c_low_sb_append(&top_sb, "[");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
      }
      rc = c_low_sb_append_int(&top_sb, cnt);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
      }
      rc = c_low_sb_append(&top_sb, "];");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
      }
    } else {
      rc = c_low_sb_append_n(&top_sb, 2, arr_tail, ";");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
      }
    }
    rc = c_low_insert_after_lbrace(tree, &tree->base_tokens->tokens[blk_lb],
                                   top_sb.data);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
    }
    rc = c_low_sb_free(&top_sb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_emit_agg_leaf_assigns(&decl_sb, ctx, mac_tab, NULL, 0,
                                     elem_ty_buf, cl_name,
                                     tree->base_tokens->tokens, lb + 1, rb, 0);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
    }
  } else {
    char ty_buf[160];
    const char *ty_unqual;
    size_t tulen;
    cdd_cst_symbol_t *cl_sym = NULL;
    int cl_is_u = 0;
    int has_dot_cl = 0;
    int has_agg_shape = 0;
    int n_top_items = 0;
    size_t dk;
    CDD_SNPRINTF(ty_buf, sizeof(ty_buf), "%s", ty_raw);
    ty_unqual = ty_buf;
    if (strncmp(ty_unqual, "const ", 6) == 0)
      ty_unqual += 6;
    tulen = strlen(ty_unqual);
    if (tulen >= 6 && strcmp(ty_unqual + tulen - 6, " const") == 0 &&
        strchr(ty_unqual, '*') == NULL) {
      ty_buf[(size_t)(ty_unqual - ty_buf) + tulen - 6] = '\0';
    }
    {
      int bd_s = 0, pd_s = 0, at_st = 1;
      for (dk = lb + 1; dk < rb; dk++) {
        const cdd_token_t *dtk = &tree->base_tokens->tokens[dk];
        if (bd_s == 0 && pd_s == 0) {
          if (dtk->kind == CDD_TOKEN_COMMA) {
            at_st = 1;
            continue;
          }
          if (at_st) {
            n_top_items++;
            if (dtk->kind == CDD_TOKEN_DOT)
              has_dot_cl = 1;
            if (dtk->kind == CDD_TOKEN_LBRACKET ||
                dtk->kind == CDD_TOKEN_LBRACE)
              has_agg_shape = 1;
            at_st = 0;
          }
        }
        if (dtk->kind == CDD_TOKEN_LBRACE)
          bd_s++;
        else if (dtk->kind == CDD_TOKEN_RBRACE)
          bd_s--;
        else
          pd_s += C_LOW_TOK_NEST_DELTA(dtk->kind);
      }
      if (n_top_items >= 2)
        has_agg_shape = 1;
    }
    rc = c_low_sb_append_n(&top_sb, 5, " ", ty_unqual, " ", cl_name, ";");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
    }
    rc = c_low_insert_after_lbrace(tree, &tree->base_tokens->tokens[blk_lb],
                                   top_sb.data);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
    }
    rc = c_low_sb_free(&top_sb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_lookup_agg_sym(ctx, ty_unqual, &cl_sym, &cl_is_u);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (cl_sym == NULL && !has_dot_cl && !has_agg_shape &&
        strncmp(ty_unqual, "struct ", 7) != 0 &&
        strncmp(ty_unqual, "union ", 6) != 0) {
      /* Scalar compound literal `(int){ expr }` or `(int){}` */
      char *inner_b = NULL;
      const char *ev;
      rc =
          c_low_slice_text_dup(tree->base_tokens->tokens, lb + 1, rb, &inner_b);
      if (rc != CDD_C_SUCCESS)
        return rc;
      ev = (inner_b[0] != '\0') ? inner_b : "0";
      rc = c_low_sb_append_n(&decl_sb, 5, " ", cl_name, " = (", ev, ");");
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(inner_b);
        return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
      }
      C_CDD_FREE(inner_b);
    } else if (cl_sym == NULL && !has_dot_cl && has_agg_shape) {
      /* Unparsed external struct typedef with multi-item positional `{ ... }`
       */
      char ci_name[48];
      char *raw_init = NULL;
      CDD_SNPRINTF(ci_name, sizeof(ci_name), "__cdd_ci_%d", cid);
      rc = c_low_cl_init_text_dup(tree->base_tokens->tokens, lb, rb, &raw_init);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc =
          c_low_sb_append_n(&decl_sb, 11, " { ", ty_unqual, " ", ci_name, " = ",
                            raw_init, "; ", cl_name, " = ", ci_name, "; }");
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(raw_init);
        return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
      }
      C_CDD_FREE(raw_init);
    } else {
      char ci_name[48];
      int is_zb_cl = 0;
      CDD_SNPRINTF(ci_name, sizeof(ci_name), "__cdd_ci_%d", cid);
      rc = c_low_is_zero_brace_init(tree->base_tokens->tokens, lb, rb + 1,
                                    &is_zb_cl);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_sb_append_n(&decl_sb, 5, " { ", ty_unqual, " ", ci_name,
                             " = { 0 };");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
      }
      if (!is_zb_cl) {
        rc = c_low_emit_agg_leaf_assigns(
            &decl_sb, ctx, mac_tab, cl_sym, cl_is_u, NULL, ci_name,
            tree->base_tokens->tokens, lb + 1, rb, 1);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
        }
      }
      rc = c_low_sb_append_n(&decl_sb, 5, " ", cl_name, " = ", ci_name, "; }");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
      }
    }
  }

  if (decl_sb.len > 0) {
    if (in_unbraced_branch) {
      cdd_token_t *hdr_tok = &tree->base_tokens->tokens[branch_hdr_end];
      int already_wrapped =
          (memchr(hdr_tok->start, '{', hdr_tok->length) != NULL) ? 1 : 0;
      if (already_wrapped) {
        rc = c_low_append_tok(tree, hdr_tok, decl_sb.data);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
        }
      } else {
        size_t body_e = rb + 1;
        size_t close_nz = 0;
        size_t close_k;
        struct c_low_strbuf_t open_sb;
        memset(&open_sb, 0, sizeof(open_sb));
        rc = c_low_find_stmt_end(tree->base_tokens->tokens, branch_hdr_end + 1,
                                 tree->base_tokens->size, &body_e);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
        }
        rc = c_low_sb_append_n(&open_sb, 2, " {", decl_sb.data);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&open_sb),
                                                   c_low_sb_free(&decl_sb)));
        }
        rc = c_low_append_tok(tree, hdr_tok, open_sb.data);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&open_sb),
                                                   c_low_sb_free(&decl_sb)));
        }
        rc = c_low_sb_free(&open_sb);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
        }
        rc = c_low_prev_nz(tree->base_tokens->tokens, body_e, &close_nz);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
        }
        close_k = close_nz - 1;
        rc = c_low_replace_span(tree, cl_start, rb, cl_name);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
        }
        rc = c_low_append_tok(tree, &tree->base_tokens->tokens[close_k], " }");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
        }
        return c_low_sb_free(&decl_sb);
      }
    } else if (stopped_at_pp) {
      struct c_low_strbuf_t pp_sb;
      memset(&pp_sb, 0, sizeof(pp_sb));
      rc = c_low_sb_append_n(&pp_sb, 2, "\n", decl_sb.data);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            rc, cdd_c_keep_err(c_low_sb_free(&pp_sb), c_low_sb_free(&decl_sb)));
      }
      rc = c_low_append_tok(tree, &tree->base_tokens->tokens[stmt_s - 1],
                            pp_sb.data);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            rc, cdd_c_keep_err(c_low_sb_free(&pp_sb), c_low_sb_free(&decl_sb)));
      }
      rc = c_low_sb_free(&pp_sb);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
      }
    } else {
      rc = c_low_append_tok(tree, &tree->base_tokens->tokens[stmt_s - 1],
                            decl_sb.data);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&decl_sb));
      }
    }
  }
  rc = c_low_sb_free(&decl_sb);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return c_low_replace_span(tree, cl_start, rb, cl_name);
}

/**
 * @brief Validates whether `toks[ty_s..ty_e)` has the syntactic shape of a
 * typedef-based type-name (`[cvr]* IDENT ([*] | [cvr] | \[...\])*`, excluding
 * plain `void`) and returns the base identifier token in `*out_id_tok`.
 *
 * @param[in] toks Base token array.
 * @param[in] ty_s First token index inside `(`.
 * @param[in] ty_e Index of closing `)`.
 * @param[out] out_id_tok Base identifier token (or NULL if invalid shape).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_scan_unknown_typedef_tokens(const cdd_token_t *toks, size_t ty_s,
                                  size_t ty_e, const cdd_token_t **out_id_tok) {
  size_t k = ty_s;
  const cdd_token_t *id_tok = NULL;
  cdd_c_error_t rc;
  *out_id_tok = NULL;
  while (k < ty_e) {
    int is_cvr = 0;
    if (toks[k].length == 0) {
      k++;
      continue;
    }
    rc = c_low_is_cvr_qual_tok(&toks[k], &is_cvr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_cvr) {
      k++;
      continue;
    }
    break;
  }
  if (k >= ty_e || toks[k].kind != CDD_TOKEN_IDENTIFIER)
    return CDD_C_SUCCESS;
  id_tok = &toks[k++];
  if (id_tok->length == 4 && memcmp(id_tok->start, "void", 4) == 0 &&
      k == ty_e) {
    return CDD_C_SUCCESS;
  }
  while (k < ty_e) {
    int is_cvr = 0;
    if (toks[k].length == 0 || toks[k].kind == CDD_TOKEN_STAR) {
      k++;
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_LBRACKET) {
      size_t rbr = 0;
      rc = c_low_find_matching_delim(toks, k, ty_e, &rbr);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rbr >= ty_e)
        return CDD_C_SUCCESS;
      k = rbr + 1;
      continue;
    }
    rc = c_low_is_cvr_qual_tok(&toks[k], &is_cvr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_cvr) {
      k++;
      continue;
    }
    return CDD_C_SUCCESS;
  }
  *out_id_tok = id_tok;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `(toks[ty_s..ty_e)){ ... }` is a syntactic compound
 * literal using an external/unparsed typedef identifier (such as
 * `(ZSTD_outBuffer){ ... }`), verifying that the identifier is not a known
 * variable, enum constant, or function in the enclosing lexical scope.
 *
 * @param[in] cl_sc Enclosing lexical scope at `ty_s`.
 * @param[in] toks Base token array.
 * @param[in] total Total token count.
 * @param[in] ty_s First token index inside `(`.
 * @param[in] ty_e Index of closing `)`.
 * @param[out] out_is_cl_ty Set to 1 if syntactic typedef compound literal.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_is_syntactic_cl_typedef(
    const cdd_cst_scope_t *cl_sc, const cdd_token_t *toks, size_t total,
    size_t ty_s, size_t ty_e, int *out_is_cl_ty) {
  const cdd_token_t *id_tok = NULL;
  cdd_c_error_t rc;
  *out_is_cl_ty = 0;
  rc = c_low_scan_unknown_typedef_tokens(toks, ty_s, ty_e, &id_tok);
  if (rc != CDD_C_SUCCESS || id_tok == NULL)
    return rc;

  {
    char nm[128];
    size_t nl = id_tok->length < 127 ? id_tok->length : 127;
    cdd_cst_symbol_t *sym = NULL;
    memcpy(nm, id_tok->start, nl);
    nm[nl] = '\0';
    rc = c_low_opt_scope_lookup(cl_sc, nm, CDD_CST_SYMBOL_VARIABLE, &sym);
    if (rc != CDD_C_SUCCESS || sym != NULL)
      return rc;
    rc = c_low_opt_scope_lookup(cl_sc, nm, CDD_CST_SYMBOL_ENUM_CONSTANT, &sym);
    if (rc != CDD_C_SUCCESS || sym != NULL)
      return rc;
    rc = c_low_opt_scope_lookup(cl_sc, nm, CDD_CST_SYMBOL_FUNCTION, &sym);
    if (rc != CDD_C_SUCCESS || sym != NULL)
      return rc;
  }

  /* Verify token after matching `}` is a valid expression continuation or `;`
   */
  {
    size_t rb_c = 0;
    size_t nx_c = 0;
    rc = c_low_find_matching_rbrace(toks, ty_e + 1, total, &rb_c);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rb_c < total) {
      rc = c_low_next_nz(toks, rb_c + 1, total, &nx_c);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (nx_c < total) {
        enum cdd_token_kind_t nk = toks[nx_c].kind;
        if (nk == CDD_TOKEN_SEMICOLON || nk == CDD_TOKEN_COMMA ||
            nk == CDD_TOKEN_RPAREN || nk == CDD_TOKEN_RBRACKET ||
            nk == CDD_TOKEN_LBRACKET || nk == CDD_TOKEN_RBRACE ||
            nk == CDD_TOKEN_DOT || nk == CDD_TOKEN_ARROW ||
            nk == CDD_TOKEN_COLON || nk == CDD_TOKEN_ASSIGN ||
            (nk == CDD_TOKEN_OTHER && toks[nx_c].start[0] == '?')) {
          *out_is_cl_ty = 1;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether macro `mac`'s stripped replacement body is a C99
 * compound literal `(Type){ ... }` or `((Type){ ... })`, returning its parsed
 * CST and the indices of `(`, `)`, `{`, `}` inside that CST.
 *
 * @param[in] ctx Lowering context.
 * @param[in] mac Macro definition entry.
 * @param[out] out_is_cl Set to 1 if `mac->body` is a compound literal.
 * @param[out] out_mtree Parsed CST of `mac->body` (caller frees when
 * `*out_is_cl == 1`).
 * @param[out] out_lp Index of `(` of `(Type)` in `out_mtree`.
 * @param[out] out_rp Index of `)` of `(Type)` in `out_mtree`.
 * @param[out] out_lb Index of `{` in `out_mtree`.
 * @param[out] out_rb Index of `}` in `out_mtree`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_inspect_macro_cl_body(
    const struct c_lowering_ctx_t *ctx, const struct c_low_tu_macro_t *mac,
    int *out_is_cl, cdd_cst_tree_t **out_mtree, size_t *out_lp, size_t *out_rp,
    size_t *out_lb, size_t *out_rb) {
  cdd_cst_tree_t *mt = NULL;
  const cdd_token_t *mtoks;
  size_t mn, lo = 0, hi, rp = 0, rb = 0;
  int is_tn = 0;
  char eval_ty[128];
  cdd_c_error_t rc;
  *out_is_cl = 0;
  *out_mtree = NULL;
  if (mac->is_variadic || mac->body[0] != '(' || strchr(mac->body, '#') != NULL)
    return CDD_C_SUCCESS;
  rc = cdd_cst_parse(az_span_create_from_str(mac->body), &mt);
  if (rc != CDD_C_SUCCESS)
    return rc;
  mtoks = mt->base_tokens->tokens;
  mn = mt->base_tokens->size;
  hi = mn;
  while (lo + 3 < hi && mtoks[lo].kind == CDD_TOKEN_LPAREN &&
         mtoks[hi - 1].kind == CDD_TOKEN_RPAREN) {
    size_t mrp = 0;
    rc = c_low_find_matching_delim(mtoks, lo, hi, &mrp);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
    }
    if (mrp != hi - 1)
      break;
    lo++;
    hi--;
  }
  rc = c_low_find_matching_delim(mtoks, lo, hi, &rp);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
  }
  if (rp <= lo + 1 || rp + 2 >= hi || mtoks[rp + 1].kind != CDD_TOKEN_LBRACE)
    return cdd_cst_tree_free(mt);
  rc = c_low_find_matching_rbrace(mtoks, rp + 1, hi, &rb);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
  }
  if (rb != hi - 1)
    return cdd_cst_tree_free(mt);
  {
    size_t sk;
    for (sk = rp + 2; sk < rb; sk++) {
      if (mtoks[sk].kind == CDD_TOKEN_SEMICOLON)
        return cdd_cst_tree_free(mt);
    }
  }
  rc = cdd_cst_eval_tokens_type(
      ctx->sem_env, ctx->sem_env->global_scope, &mtoks[lo + 1], rp - (lo + 1),
      CDD_CST_TYPE_MODE_EXACT, eval_ty, sizeof(eval_ty), &is_tn);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
  }
  if (is_tn && strcmp(eval_ty, "void") == 0)
    is_tn = 0;
  if (!is_tn) {
    const cdd_token_t *uid_tok = NULL;
    rc = c_low_scan_unknown_typedef_tokens(mtoks, lo + 1, rp, &uid_tok);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
    }
    is_tn = (uid_tok != NULL) ? 1 : 0;
  }
  if (!is_tn)
    return cdd_cst_tree_free(mt);
  *out_is_cl = 1;
  *out_lp = lo;
  *out_rp = rp;
  *out_lb = rp + 1;
  *out_rb = rb;
  *out_mtree = mt;
  return CDD_C_SUCCESS;
}

/**
 * @brief Expands call/use sites of compound-literal `#define` macro `mac` in
 * `tree->base_tokens` (either all sites when `only_lval_or_static == 0`, or
 * only `&MACRO` and file-scope/`static` initializers otherwise).
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] mac Compound-literal macro entry.
 * @param[in] only_lval_or_static Non-zero to restrict expansion to `&` and
 * static/file-scope contexts.
 * @param[in,out] io_mutated Set to 1 if any call site was expanded.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_expand_cl_macro_sites(
    cdd_cst_tree_t *tree, const struct c_low_tu_macro_t *mac,
    int only_lval_or_static, int *io_mutated) {
  size_t ti;
  int bd_t = 0;
  int saw_st = 0;
  cdd_c_error_t rc;
  for (ti = 0; ti < tree->base_tokens->size; ti++) {
    const cdd_token_t *ttk = &tree->base_tokens->tokens[ti];
    int eq_mn = 0;
    int need_exp = 1;
    if (ttk->length == 0)
      continue;
    if (ttk->kind == CDD_TOKEN_LBRACE) {
      bd_t++;
      continue;
    }
    if (ttk->kind == CDD_TOKEN_RBRACE) {
      bd_t--;
      continue;
    }
    if (ttk->kind == CDD_TOKEN_SEMICOLON) {
      saw_st = 0;
      continue;
    }
    if (ttk->length == 6 && memcmp(ttk->start, "static", 6) == 0) {
      saw_st = 1;
      continue;
    }
    rc = c_low_tok_eq(ttk, mac->name, &eq_mn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!eq_mn)
      continue;
    if (only_lval_or_static && bd_t > 0 && !saw_st) {
      size_t p_nz = 0;
      rc = c_low_prev_nz(tree->base_tokens->tokens, ti, &p_nz);
      if (rc != CDD_C_SUCCESS)
        return rc;
      need_exp = (tree->base_tokens->tokens[p_nz - 1].start[0] == '&');
    }
    if (need_exp) {
      if (!mac->is_func) {
        rc = c_low_replace_span(tree, ti, ti, mac->body);
        if (rc != CDD_C_SUCCESS)
          return rc;
        *io_mutated = 1;
      } else if (tree->base_tokens->tokens[ti + 1].kind == CDD_TOKEN_LPAREN) {
        size_t crp = 0;
        char *exp_s = NULL;
        rc = c_low_find_matching_delim(tree->base_tokens->tokens, ti + 1,
                                       tree->base_tokens->size, &crp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_expand_func_macro_call(mac, tree->base_tokens->tokens,
                                          ti + 1, crp, &exp_s);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (exp_s != NULL) {
          rc = c_low_replace_span(tree, ti, crp, exp_s);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(exp_s);
            return rc;
          }
          C_CDD_FREE(exp_s);
          *io_mutated = 1;
          ti = crp;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites in-TU `#define` macros expanding to C99 struct/scalar
 * compound literals (such as `#define LZMA_NEXT_CODER_INIT`) into C89
 * `static __inline Type __cdd_cl_fn_<MACRO>(...)` helpers and expands lvalue,
 * file-scope, array, or untyped compound-literal macro call sites in place.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] mac_tab Active TU macro table.
 * @param[in,out] io_mutated Set to 1 if any token or `#define` was rewritten.
 * @return CDD_C_SUCCESS or error code.
 */
/**
 * @brief Rewrites one `#define` compound-literal macro entry `mac` into a C89
 * `static __inline Type __cdd_cl_fn_<MACRO>(...)` helper or expands its
 * call/use sites in place.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] mac_tab Active TU macro table.
 * @param[in] mac Macro definition entry.
 * @param[in,out] io_mutated Set to 1 if any token or `#define` was rewritten.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_lower_one_cl_macro(
    struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    const struct c_low_tu_macro_t *mac, int *io_mutated) {
  cdd_cst_tree_t *tree = ctx->tree;
  cdd_cst_tree_t *mt = NULL;
  size_t mlp = 0, mrp = 0, mlb = 0, mrb = 0;
  int is_cl = 0;
  int rewrote_def = 0;
  char *ty_raw = NULL;
  cdd_c_error_t rc;

  /* Skip `#define` already lowered to `__cdd_cl_fn_` */
  if (strstr(mac->body, "__cdd_cl_fn_") != NULL)
    return CDD_C_SUCCESS;
  rc = c_low_inspect_macro_cl_body(ctx, mac, &is_cl, &mt, &mlp, &mrp, &mlb,
                                   &mrb);
  if (rc != CDD_C_SUCCESS || !is_cl)
    return rc;

  rc = c_low_slice_text_dup(mt->base_tokens->tokens, mlp + 1, mrp, &ty_raw);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
  }

  /* Try to synthesize `static __inline Type __cdd_cl_fn_<NAME>(...)` on
     in-TU non-array compound-literal `#define`s whose type is already
     declared above `def_tok_idx` */
  if (mac->def_tok_idx != (size_t)-1 && strchr(ty_raw, '[') == NULL) {
    const char *ty_u =
        (strncmp(ty_raw, "const ", 6) == 0) ? (ty_raw + 6) : ty_raw;
    cdd_cst_symbol_t *cl_sym = NULL;
    cdd_cst_symbol_t *td_sym = NULL;
    int cl_u = 0;
    int type_ready = 0;
    int is_bt_ty = 0;
    rc = c_low_lookup_agg_sym(ctx, ty_u, &cl_sym, &cl_u);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(ty_raw);
      return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
    }
    rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, ty_u,
                                CDD_CST_SYMBOL_TYPEDEF, &td_sym);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(ty_raw);
      return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
    }
    rc = c_low_tok_is_type_starter(ctx, &mt->base_tokens->tokens[mlp + 1],
                                   &is_bt_ty);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(ty_raw);
      return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
    }
    if (cl_sym != NULL || td_sym != NULL || is_bt_ty) {
      size_t f_b = 0, l_b = 0;
      int fnd = 0;
      type_ready = 1;
      if (cl_sym) {
        rc = c_low_node_tok_bounds(tree, cl_sym->decl_node, &f_b, &l_b, &fnd);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(ty_raw);
          return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
        }
        if (l_b > mac->def_tok_idx)
          type_ready = 0;
      }
      if (td_sym) {
        rc = c_low_node_tok_bounds(tree, td_sym->decl_node, &f_b, &l_b, &fnd);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(ty_raw);
          return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
        }
        if (l_b > mac->def_tok_idx)
          type_ready = 0;
      }
    }

    if (type_ready && mac->num_params <= 16) {
      const char *param_tys[16];
      int params_ok = 1;
      size_t pi;
      for (pi = 0; pi < mac->num_params; pi++)
        param_tys[pi] = NULL;
      if (mac->num_params > 0) {
        if (!cl_sym || !cl_sym->fields) {
          params_ok = 0;
        } else {
          const cdd_token_t *mtk = mt->base_tokens->tokens;
          const cdd_cst_field_info_t *cur_fp = cl_sym->fields;
          size_t ek = mlb + 1;
          while (ek < mrb) {
            size_t ee = 0, vs = 0, ve = 0;
            const cdd_cst_field_info_t *use_fp = NULL;
            rc = c_low_scan_init_item_end(mtk, ek, mrb, 0, &ee);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(ty_raw);
              return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
            }
            rc = c_low_next_nz(mtk, ek, ee, &vs);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(ty_raw);
              return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
            }
            rc = c_low_prev_nz(mtk, ee, &ve);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(ty_raw);
              return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
            }
            if (mtk[vs].kind == CDD_TOKEN_DOT) {
              const cdd_cst_field_info_t *it;
              for (it = cl_sym->fields; it; it = it->next) {
                int eq_f = 0;
                rc = c_low_tok_eq(&mtk[vs + 1], it->name, &eq_f);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(ty_raw);
                  return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
                }
                if (eq_f) {
                  use_fp = it;
                  cur_fp = cl_u ? NULL : it->next;
                  break;
                }
              }
              vs += 3;
            } else {
              use_fp = cur_fp;
              if (cur_fp)
                cur_fp = cl_u ? NULL : cur_fp->next;
            }
            while (vs < ve && mtk[vs].kind == CDD_TOKEN_LPAREN &&
                   mtk[ve - 1].kind == CDD_TOKEN_RPAREN) {
              vs++;
              ve--;
            }
            if (use_fp && vs + 1 == ve &&
                mtk[vs].kind == CDD_TOKEN_IDENTIFIER) {
              for (pi = 0; pi < mac->num_params; pi++) {
                int eq_p = 0;
                rc = c_low_tok_eq(&mtk[vs], mac->params[pi], &eq_p);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(ty_raw);
                  return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
                }
                if (eq_p)
                  param_tys[pi] = use_fp->type_str;
              }
            }
            rc = c_low_step_past_comma(mtk, ee, mrb, &ek);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(ty_raw);
              return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
            }
          }
          for (pi = 0; pi < mac->num_params; pi++) {
            if (param_tys[pi] == NULL || strchr(param_tys[pi], '[') != NULL)
              params_ok = 0;
          }
        }
      }
      if (params_ok) {
        struct c_low_strbuf_t fn_sb;
        const char *p_fn = NULL;
        cdd_token_t *dtok;
        const char *inl_hdr =
            (ctx->is_msvc ||
             ctx->config->target_profile == CDD_TARGET_PROFILE_WATCOM)
                ? "static __inline "
                : "#if defined(__GNUC__) || defined(__clang__)\n"
                  "static __inline__\n"
                  "#elif defined(_MSC_VER) || defined(__WATCOMC__)\n"
                  "static __inline\n"
                  "#else\n"
                  "static\n"
                  "#endif\n";
        memset(&fn_sb, 0, sizeof(fn_sb));
        rc = c_low_sb_append_n(&fn_sb, 5, inl_hdr, ty_u, " __cdd_cl_fn_",
                               mac->name, "(");
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;
        if (mac->num_params == 0) {
          rc = c_low_sb_append(&fn_sb, "void");
          if (rc != CDD_C_SUCCESS)
            goto fn_fail;
        } else {
          for (pi = 0; pi < mac->num_params; pi++) {
            rc = c_low_sb_append_n(&fn_sb, 4, pi > 0 ? ", " : "", param_tys[pi],
                                   " ", mac->params[pi]);
            if (rc != CDD_C_SUCCESS)
              goto fn_fail;
          }
        }
        rc = c_low_sb_append(&fn_sb, ") { ");
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;
        if (cl_sym != NULL) {
          int is_zb_m = 0;
          rc = c_low_is_zero_brace_init(mt->base_tokens->tokens, mlb, mrb + 1,
                                        &is_zb_m);
          if (rc != CDD_C_SUCCESS)
            goto fn_fail;
          rc = c_low_sb_append_n(&fn_sb, 2, ty_u, " __cdd_r = { 0 };");
          if (rc != CDD_C_SUCCESS)
            goto fn_fail;
          if (!is_zb_m) {
            rc = c_low_emit_agg_leaf_assigns(
                &fn_sb, ctx, mac_tab, cl_sym, cl_u, NULL, "__cdd_r",
                mt->base_tokens->tokens, mlb + 1, mrb, 1);
            if (rc != CDD_C_SUCCESS)
              goto fn_fail;
          }
        } else {
          char *sc_v = NULL;
          rc = c_low_slice_text_dup(mt->base_tokens->tokens, mlb + 1, mrb,
                                    &sc_v);
          if (rc != CDD_C_SUCCESS)
            goto fn_fail;
          rc = c_low_sb_append_n(&fn_sb, 4, ty_u, " __cdd_r = (",
                                 sc_v[0] != '\0' ? sc_v : "0", ");");
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(sc_v);
            goto fn_fail;
          }
          C_CDD_FREE(sc_v);
        }
        rc = c_low_sb_append_n(&fn_sb, 3, " return __cdd_r; }\n#define ",
                               mac->name, mac->is_func ? "(" : " ");
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;
        if (mac->is_func) {
          for (pi = 0; pi < mac->num_params; pi++) {
            rc = c_low_sb_append_n(&fn_sb, 2, pi > 0 ? ", " : "",
                                   mac->params[pi]);
            if (rc != CDD_C_SUCCESS)
              goto fn_fail;
          }
          rc = c_low_sb_append(&fn_sb, ") ");
          if (rc != CDD_C_SUCCESS)
            goto fn_fail;
        }
        rc = c_low_sb_append_n(&fn_sb, 3, "(__cdd_cl_fn_", mac->name, "(");
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;
        for (pi = 0; pi < mac->num_params; pi++) {
          rc = c_low_sb_append_n(&fn_sb, 3, pi > 0 ? ", (" : "(",
                                 mac->params[pi], ")");
          if (rc != CDD_C_SUCCESS)
            goto fn_fail;
        }
        rc = c_low_sb_append(&fn_sb, "))");
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;

        rc = c_low_expand_cl_macro_sites(tree, mac, 1, io_mutated);
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;

        dtok = &tree->base_tokens->tokens[mac->def_tok_idx];
        rc = cdd_pool_string_safe(tree, fn_sb.data, &p_fn);
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;
        rc = replace_token_with_text(tree, dtok, dtok->kind, p_fn, fn_sb.len);
        if (rc != CDD_C_SUCCESS)
          goto fn_fail;
        rewrote_def = 1;
        *io_mutated = 1;
      fn_fail:;
        rc = CDD_C_FIRST_ERR(rc, c_low_sb_free(&fn_sb));
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(ty_raw);
          return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
        }
      }
    }
  }

  if (!rewrote_def) {
    rc = c_low_expand_cl_macro_sites(tree, mac, 0, io_mutated);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(ty_raw);
      return cdd_c_keep_err(rc, cdd_cst_tree_free(mt));
    }
  }
  C_CDD_FREE(ty_raw);
  return cdd_cst_tree_free(mt);
}

/**
 * @brief Rewrites in-TU `#define` macros expanding to C99 struct/scalar
 * compound literals (such as `#define LZMA_NEXT_CODER_INIT`) into C89
 * `static __inline Type __cdd_cl_fn_<MACRO>(...)` helpers and expands lvalue,
 * file-scope, array, or untyped compound-literal macro call sites in place.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] mac_tab Active TU macro table.
 * @param[in,out] io_mutated Set to 1 if any token or `#define` was rewritten.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_lower_cl_macros(
    struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    int *io_mutated) {
  size_t mi;
  for (mi = 0; mi < mac_tab->count; mi++) {
    cdd_c_error_t rc =
        c_low_lower_one_cl_macro(ctx, mac_tab, &mac_tab->items[mi], io_mutated);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers C99 compound literals `(Type){ init... }` (and macro-wrapped
 * `LITERAL(Type){ init... }`) by hoisting a synthetic temporary variable
 * (`static` at file scope, local at block scope) and replacing the compound
 * literal expression with `__cdd_cl_N`.
 *
 * @param[in,out] ctx Lowering context.
 * @param[out] out_mutated Optional flag set to 1 when any compound literal was
 * lowered.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_lower_compound_literals(struct c_lowering_ctx_t *ctx,
                                               int *out_mutated) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  int brace_d = 0;
  int init_bd = 0;
  size_t blk_lb_stack[64];
  int is_blk_stack[64];
  cdd_c_error_t rc;
  *out_mutated = 0;

  rc = c_low_collect_tu_macros_ctx(ctx, tree->base_tokens->tokens,
                                   tree->base_tokens->size,
                                   &ctx->tu_macro_store);
  if (rc != CDD_C_SUCCESS)
    return rc;
  ctx->active_tu_macros = &ctx->tu_macro_store;

  rc = c_low_lower_cl_macros(ctx, &ctx->tu_macro_store, out_mutated);
  if (rc != CDD_C_SUCCESS || *out_mutated)
    goto cleanup;

  for (i = 0; i + 3 < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    size_t cl_start = i;

    if (t->length == 0)
      continue;
    ctx->active_tok_idx = i;
    if (t->kind == CDD_TOKEN_LBRACE) {
      int is_blk = 1;
      if (init_bd > 0) {
        init_bd++;
        is_blk = 0;
      } else {
        size_t pk = i;
        size_t sk;
        while (pk > 0) {
          pk--;
          if (tree->base_tokens->tokens[pk].length > 0) {
            enum cdd_token_kind_t pkind = tree->base_tokens->tokens[pk].kind;
            if (pkind == CDD_TOKEN_ASSIGN || pkind == CDD_TOKEN_COMMA) {
              init_bd = 1;
              is_blk = 0;
            }
            break;
          }
        }
        /* Synthetic `{ Type __cdd_ci_N = { 0 }; ... }` sub-blocks must not
           trap hoisted `__cdd_cl_M` lifetimes of nested compound literals */
        for (sk = i + 1; is_blk && sk < tree->base_tokens->size && sk < i + 6;
             sk++) {
          const cdd_token_t *stk = &tree->base_tokens->tokens[sk];
          if (stk->kind == CDD_TOKEN_SEMICOLON || stk->kind == CDD_TOKEN_LBRACE)
            break;
          if (stk->length > 9 && memcmp(stk->start, "__cdd_ci_", 9) == 0) {
            is_blk = 0;
            break;
          }
        }
      }
      if (brace_d < 64) {
        blk_lb_stack[brace_d] = i;
        is_blk_stack[brace_d] = is_blk;
      }
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (init_bd > 0)
        init_bd--;
      if (brace_d > 0)
        brace_d--;
      continue;
    }
    if (t->kind != CDD_TOKEN_LPAREN)
      continue;

    /* Find previous non-empty token before `(` */
    {
      size_t prev_k = i;
      int has_prev = 0;
      while (prev_k > 0) {
        prev_k--;
        if (tree->base_tokens->tokens[prev_k].length > 0) {
          int prev_is_pp = 0;
          rc = c_low_is_pp_tok(&tree->base_tokens->tokens[prev_k], &prev_is_pp);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (!prev_is_pp) {
            has_prev = 1;
            break;
          }
        }
      }
      if (has_prev) {
        const cdd_token_t *pt = &tree->base_tokens->tokens[prev_k];
        int pt_is_id = 0;
        if (pt->kind == CDD_TOKEN_KEYWORD_IF)
          continue;
        /* Reject `BZ_API(fn)(void) { ... }` or `attr(x)(...) { ... }` at file
           scope: `(` preceded by `)` at `brace_d == 0` without `=` is a
           function declarator, never a compound literal! */
        if (brace_d == 0 && pt->kind == CDD_TOKEN_RPAREN) {
          size_t sc = prev_k;
          int seen_eq = 0;
          while (sc > 0 &&
                 tree->base_tokens->tokens[sc - 1].kind !=
                     CDD_TOKEN_SEMICOLON &&
                 tree->base_tokens->tokens[sc - 1].kind != CDD_TOKEN_RBRACE) {
            if (tree->base_tokens->tokens[sc - 1].kind == CDD_TOKEN_ASSIGN) {
              seen_eq = 1;
              break;
            }
            sc--;
          }
          if (!seen_eq)
            continue;
        }
        rc = c_low_is_ident_tok(pt, &pt_is_id);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (pt_is_id) {
          int eq_sz = 0;
          rc = c_low_tok_eq(pt, "sizeof", &eq_sz);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (!eq_sz) {
            int eq_cs = 0;
            rc = c_low_tok_eq(pt, "case", &eq_cs);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (eq_cs) {
              continue;
            } else {
              int non_cl = 0;
              const struct c_low_tu_macro_t *pm = NULL;
              int in_expr = (brace_d > 0);
              rc = c_low_is_non_cl_prefix_ident(pt, &non_cl);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (non_cl)
                continue;
              rc = c_low_find_macro(&ctx->tu_macro_store,
                                    (const char *)pt->start, pt->length, &pm);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (!in_expr) {
                size_t sc = prev_k;
                while (sc > 0 &&
                       tree->base_tokens->tokens[sc - 1].kind !=
                           CDD_TOKEN_SEMICOLON &&
                       tree->base_tokens->tokens[sc - 1].kind !=
                           CDD_TOKEN_RBRACE) {
                  if (tree->base_tokens->tokens[sc - 1].kind ==
                      CDD_TOKEN_ASSIGN) {
                    in_expr = 1;
                    break;
                  }
                  sc--;
                }
              }
              if ((pm && pm->is_func && pm->num_params == 1 &&
                   pm->body[0] == '(') ||
                  in_expr) {
                cl_start = prev_k;
              } else {
                continue;
              }
            }
          }
        }
      }
    }

    {
      size_t rp = 0;
      rc = c_low_find_matching_delim(tree->base_tokens->tokens, i,
                                     tree->base_tokens->size, &rp);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (rp > i + 1 && rp + 2 < tree->base_tokens->size &&
          tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_LBRACE) {
        char eval_ty[128];
        int is_tn = 0;
        const cdd_cst_scope_t *cl_sc = ctx->sem_env->global_scope;
        rc = c_low_scope_at_tok(ctx, cl_sc, i, &cl_sc);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_cst_eval_tokens_type(ctx->sem_env, cl_sc,
                                      &tree->base_tokens->tokens[i + 1],
                                      rp - (i + 1), CDD_CST_TYPE_MODE_EXACT,
                                      eval_ty, sizeof(eval_ty), &is_tn);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        /* `(void){ ... }` is NEVER a valid C compound literal */
        if (is_tn && strcmp(eval_ty, "void") == 0)
          is_tn = 0;
        if (!is_tn) {
          rc = c_low_is_syntactic_cl_typedef(cl_sc, tree->base_tokens->tokens,
                                             tree->base_tokens->size, i + 1, rp,
                                             &is_tn);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }

        if (is_tn) {
          size_t lb = rp + 1;
          size_t rb = lb + 1;
          int bd = 1;
          int has_top_semi = 0;
          while (rb < tree->base_tokens->size) {
            if (tree->base_tokens->tokens[rb].kind == CDD_TOKEN_LBRACE)
              bd++;
            else if (tree->base_tokens->tokens[rb].kind == CDD_TOKEN_RBRACE) {
              bd--;
              if (bd == 0)
                break;
            } else if (bd == 1 && tree->base_tokens->tokens[rb].kind ==
                                      CDD_TOKEN_SEMICOLON) {
              has_top_semi = 1;
            }
            rb++;
          }
          /* Function bodies `{ return ...; }` contain `;` at `bd == 1`, whereas
             initializer lists `{ ... }` never contain `;` at `bd == 1` */
          if (has_top_semi)
            continue;

          {
            int cid;
            char *ty_raw = NULL;
            char *init_s = NULL;
            char cl_name[48];
            size_t br_idx = 0;
            int has_arr = 0;
            char *lbr;

            rc = c_low_slice_text_dup(tree->base_tokens->tokens, i + 1, rp,
                                      &ty_raw);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            lbr = strchr(ty_raw, '[');
            if (lbr) {
              has_arr = 1;
              br_idx = (size_t)(lbr - ty_raw);
            }

            /* Unwrap file-scope / `static` by-value non-array, non-pointer
               `= (Type){ ... };` directly to `= { ... };` so C89 static
               constant initializers never reference a non-constant variable */
            if (!has_arr && strchr(ty_raw, '*') == NULL && cl_start == i) {
              int blk_chk = (brace_d <= 64 ? brace_d : 64) - 1;
              size_t wrap_l = cl_start;
              size_t wrap_r = rb;
              size_t p_eq = 0;
              size_t n_af = 0;
              while (blk_chk >= 0 && !is_blk_stack[blk_chk])
                blk_chk--;
              while (wrap_l > 0 &&
                     tree->base_tokens->tokens[wrap_l - 1].kind ==
                         CDD_TOKEN_LPAREN &&
                     tree->base_tokens->tokens[wrap_r + 1].kind ==
                         CDD_TOKEN_RPAREN) {
                wrap_l--;
                wrap_r++;
              }
              rc = c_low_prev_nz(tree->base_tokens->tokens, wrap_l, &p_eq);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(ty_raw);
                goto cleanup;
              }
              rc = c_low_next_nz(tree->base_tokens->tokens, wrap_r + 1,
                                 tree->base_tokens->size, &n_af);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(ty_raw);
                goto cleanup;
              }
              if (p_eq > 0 &&
                  tree->base_tokens->tokens[p_eq - 1].kind ==
                      CDD_TOKEN_ASSIGN &&
                  (tree->base_tokens->tokens[n_af].kind ==
                       CDD_TOKEN_SEMICOLON ||
                   tree->base_tokens->tokens[n_af].kind == CDD_TOKEN_COMMA)) {
                int is_st_init = (blk_chk < 0);
                if (!is_st_init) {
                  size_t sk = p_eq - 1;
                  while (sk > blk_lb_stack[blk_chk] &&
                         tree->base_tokens->tokens[sk - 1].kind !=
                             CDD_TOKEN_SEMICOLON) {
                    sk--;
                    if (tree->base_tokens->tokens[sk].length == 6 &&
                        memcmp(tree->base_tokens->tokens[sk].start, "static",
                               6) == 0) {
                      is_st_init = 1;
                      break;
                    }
                  }
                }
                if (is_st_init) {
                  C_CDD_FREE(ty_raw);
                  rc = c_low_replace_span(tree, wrap_l, rp, "");
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  if (wrap_r > rb) {
                    rc = c_low_replace_span(tree, rb + 1, wrap_r, "");
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                  }
                  *out_mutated = 1;
                  i = wrap_r;
                  continue;
                }
              }
            }

            cid = ++ctx->cl_idx;
            rc = c_low_cl_init_text_dup(tree->base_tokens->tokens, lb, rb,
                                        &init_s);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(ty_raw);
              goto cleanup;
            }
            CDD_SNPRINTF(cl_name, sizeof(cl_name), "__cdd_cl_%d", cid);

            {
              int blk_d = (brace_d <= 64 ? brace_d : 64) - 1;
              while (blk_d >= 0 && !is_blk_stack[blk_d])
                blk_d--;
              if (blk_d < 0) {
                rc = c_low_emit_file_scope_cl(ctx, &ctx->tu_macro_store,
                                              cl_start, lb, rb, ty_raw, has_arr,
                                              br_idx, init_s, cl_name);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(ty_raw);
                  C_CDD_FREE(init_s);
                  goto cleanup;
                }
              } else {
                rc = c_low_emit_block_scope_cl(
                    ctx, &ctx->tu_macro_store, blk_lb_stack[blk_d], cl_start,
                    lb, rb, ty_raw, has_arr, br_idx, cid, cl_name);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(ty_raw);
                  C_CDD_FREE(init_s);
                  goto cleanup;
                }
              }
            }
            C_CDD_FREE(ty_raw);
            C_CDD_FREE(init_s);
            *out_mutated = 1;
            i = rb;
          }
        }
      }
    }
  }

cleanup:;
  ctx->active_tu_macros = NULL;
  ctx->active_tok_idx = 0;
  return cdd_c_keep_err(rc, c_low_macro_tab_free(&ctx->tu_macro_store));
}

/**
 * @brief Checks if brace group `toks[lb..rb]` has BOTH positional and
 * `.field =` designated elements at its OWN top brace level (`bd == 1`).
 *
 * @param[in] toks Token array.
 * @param[in] lb Opening `{` index.
 * @param[in] rb Matching `}` index.
 * @param[out] out_has_pos Set to 1 if a positional element exists at `bd == 1`.
 * @param[out] out_has_dot Set to 1 if a `.field` designator exists at
 * `bd == 1`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_inspect_brace_level(const cdd_token_t *toks,
                                               size_t lb, size_t rb,
                                               int *out_has_pos,
                                               int *out_has_dot) {
  size_t k = 0;
  int bd = 1, pd = 0;
  int at_start = 1;
  cdd_c_error_t rc;
  *out_has_pos = 0;
  *out_has_dot = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_next_code_tok(toks, lb + 1, rb, &k);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (k < rb) {
    const cdd_token_t *tk = &toks[k];
    if (bd == 1 && pd == 0) {
      if (tk->kind == CDD_TOKEN_COMMA) {
        at_start = 1;
      } else if (at_start) {
        int next_id = 0;
        if (tk->kind == CDD_TOKEN_DOT) {
          rc = c_low_is_ident_tok(&toks[k + 1], &next_id);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (next_id && (toks[k + 2].kind == CDD_TOKEN_ASSIGN ||
                        toks[k + 2].kind == CDD_TOKEN_DOT ||
                        toks[k + 2].kind == CDD_TOKEN_LBRACKET)) {
          *out_has_dot = 1;
        } else if (tk->kind != CDD_TOKEN_LBRACKET) {
          *out_has_pos = 1;
        }
        at_start = 0;
      }
    }
    if (tk->kind == CDD_TOKEN_LBRACE)
      bd++;
    else if (tk->kind == CDD_TOKEN_RBRACE)
      bd--;
    else
      pd += C_LOW_TOK_NEST_DELTA(tk->kind);
    rc = c_low_next_code_tok(toks, k + 1, rb, &k);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Formats the element or struct type string `ty_s` for an initializer
 * declaration from base specifiers `toks[ds..spec_e)`, pointer `*` tokens in
 * `toks[scan_from..id_idx)`, and any 2nd+ array dimensions up to `eq_idx`.
 *
 * @param[in] toks Base token array.
 * @param[in] ds Declaration start index.
 * @param[in] spec_e End of declaration specifiers.
 * @param[in] scan_from Start of current declarator.
 * @param[in] id_idx Declared variable identifier index.
 * @param[in] eq_idx Assignment `=` token index.
 * @param[in] is_array_decl 1 if declarator has `[...]` dimensions.
 * @param[out] ty_s Destination type string buffer.
 * @param[in] ty_cap Capacity of `ty_s`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
c_low_build_decl_elem_type(const cdd_token_t *toks, size_t ds, size_t spec_e,
                           size_t scan_from, size_t id_idx, size_t eq_idx,
                           int is_array_decl, char *ty_s, size_t ty_cap) {
  struct c_low_strbuf_t tysb;
  char *bs = NULL;
  size_t k;
  cdd_c_error_t rc;

  memset(&tysb, 0, sizeof(tysb));
  rc = c_low_slice_text_dup(toks, ds, spec_e, &bs);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_sb_append(&tysb, bs);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(bs);
    return cdd_c_keep_err(rc, c_low_sb_free(&tysb));
  }
  C_CDD_FREE(bs);
  for (k = scan_from; k < id_idx; k++) {
    if (toks[k].kind == CDD_TOKEN_STAR) {
      rc = c_low_sb_append(&tysb, " *");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&tysb));
      }
    }
  }
  if (is_array_decl) {
    /* Append any 2nd+ array dimensions (`int m[][2]` -> `int[2]`) */
    size_t md = 0;
    size_t fk;
    rc = c_low_find_matching_delim(toks, id_idx + 1, eq_idx, &md);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&tysb));
    }
    fk = md + 1;
    if (fk < eq_idx) {
      char *rem_d = NULL;
      rc = c_low_slice_text_dup(toks, fk, eq_idx, &rem_d);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&tysb));
      }
      rc = c_low_sb_append(&tysb, rem_d);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(rem_d);
        return cdd_c_keep_err(rc, c_low_sb_free(&tysb));
      }
      C_CDD_FREE(rem_d);
    }
  }
  CDD_SNPRINTF(ty_s, ty_cap, "%s", tysb.data);
  return c_low_sb_free(&tysb);
}

/**
 * @brief Rewrites a `#define NAME(...) { .field = ... }` directive token in
 * place into C89 positional struct form `{ v0, v1, ... }` when `mac_body` is a
 * single designated struct brace group.
 *
 * @param[in,out] tree CST tree.
 * @param[in] ctx Lowering context.
 * @param[in] el_sym Struct/union tag symbol for the macro body.
 * @param[in] el_u 1 if `el_sym` is a `union`.
 * @param[in] mac_body Trimmed replacement body of the `#define`.
 * @param[in,out] dtok `#define` directive token in `tree->base_tokens`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
c_low_rewrite_desig_macro_def(cdd_cst_tree_t *tree,
                              const struct c_lowering_ctx_t *ctx,
                              const cdd_cst_symbol_t *el_sym, int el_u,
                              const char *mac_body, cdd_token_t *dtok) {
  cdd_cst_tree_t *dtree = NULL;
  int is_d_grp = 0;
  char *dpos = NULL;
  cdd_c_error_t rc;

  rc = cdd_cst_parse(az_span_create_from_str(mac_body), &dtree);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_is_single_brace_group(dtree->base_tokens->tokens, 0,
                                   dtree->base_tokens->size, &is_d_grp);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(dtree));
  }
  if (!is_d_grp)
    return cdd_cst_tree_free(dtree);

  rc = c_low_build_positional_struct_init(ctx, NULL, el_sym, el_u,
                                          dtree->base_tokens->tokens, 1,
                                          dtree->base_tokens->size - 1, &dpos);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(dtree));
  }
  if (dpos != NULL) {
    const char *ds_raw = (const char *)dtok->start;
    const char *ob = memchr(ds_raw, '{', dtok->length);
    size_t hlen = (size_t)(ob - ds_raw);
    struct c_low_strbuf_t nd_sb;
    const char *p_dstr = NULL;
    memset(&nd_sb, 0, sizeof(nd_sb));
    rc = c_low_sb_append_len(&nd_sb, ds_raw, hlen);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(dpos);
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&nd_sb), cdd_cst_tree_free(dtree)));
    }
    rc = c_low_sb_append(&nd_sb, dpos);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(dpos);
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&nd_sb), cdd_cst_tree_free(dtree)));
    }
    C_CDD_FREE(dpos);
    rc = cdd_pool_string_safe(tree, nd_sb.data, &p_dstr);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&nd_sb), cdd_cst_tree_free(dtree)));
    }
    rc = replace_token_with_text(tree, dtok, dtok->kind, p_dstr, nd_sb.len);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(c_low_sb_free(&nd_sb), cdd_cst_tree_free(dtree)));
    }
    rc = c_low_sb_free(&nd_sb);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cst_tree_free(dtree));
    }
  }
  return cdd_cst_tree_free(dtree);
}

/**
 * @brief Formats and splices a C89 positional `{ v0, v1, ... }` array
 * initializer over `toks[lb..rb]` for file-scope or `static` `[idx] = val`
 * arrays.
 *
 * @param[in,out] tree CST tree.
 * @param[in] lb Opening `{` token index.
 * @param[in] rb Closing `}` token index.
 * @param[in] vals Sparse element value strings (`0 .. max_idx`).
 * @param[in] max_idx Highest populated element index.
 * @param[in] has_el_sym Non-zero if elements are struct/union aggregates.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_emit_static_pos_array(cdd_cst_tree_t *tree,
                                                 size_t lb, size_t rb,
                                                 char *const *vals, int max_idx,
                                                 int has_el_sym) {
  struct c_low_strbuf_t pos_sb;
  int ai;
  cdd_c_error_t rc;

  memset(&pos_sb, 0, sizeof(pos_sb));
  rc = c_low_sb_append(&pos_sb, "{ ");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&pos_sb));
  }
  for (ai = 0; ai <= max_idx; ai++) {
    const char *ev = (vals[ai] && vals[ai][0] != '\0')
                         ? vals[ai]
                         : (has_el_sym ? "{ 0 }" : "0");
    rc = c_low_sb_append_n(&pos_sb, 2, ev, ai < max_idx ? ", " : " }");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&pos_sb));
    }
  }
  rc = c_low_replace_span(tree, lb, rb, "");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&pos_sb));
  }
  rc = c_low_prepend_tok(tree, &tree->base_tokens->tokens[lb], pos_sb.data);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&pos_sb));
  }
  return c_low_sb_free(&pos_sb);
}

/**
 * @brief Splices post-declaration leaf assignments `post_sb` either onto
 * `toks[semi_idx]` (single declarator) or across a trailing `,` at `rb + 1`
 * (`"; <post_sb> <orig_specs> "`) so subsequent declarators in the same
 * statement observe the initialized aggregate in C99 left-to-right order.
 *
 * @param[in,out] tree CST tree.
 * @param[in] rb Closing `}` token index of the aggregate initializer.
 * @param[in] semi_idx Terminating `;` token index of the declaration.
 * @param[in] orig_specs Original `[ds..spec_e)` declaration specifiers (or NULL
 * when `toks[rb + 1]` is `;`).
 * @param[in] post_sb Synthesized leaf assignment statements.
 * @param[in,out] out_split_comma Set to 1 if a trailing `,` was split.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_emit_post_or_split_comma(
    cdd_cst_tree_t *tree, size_t rb, size_t semi_idx, const char *orig_specs,
    const struct c_low_strbuf_t *post_sb, int *out_split_comma) {
  cdd_c_error_t rc;
  if (tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_COMMA) {
    struct c_low_strbuf_t sp_sb;
    const char *pooled = NULL;
    memset(&sp_sb, 0, sizeof(sp_sb));
    rc = c_low_sb_append_n(
        &sp_sb, 4, ";", post_sb->len > 0 ? post_sb->data : "", " ", orig_specs);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    rc = c_low_sb_append(&sp_sb, " ");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    rc = cdd_pool_string_safe(tree, sp_sb.data, &pooled);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    rc = replace_token_with_text(tree, &tree->base_tokens->tokens[rb + 1],
                                 CDD_TOKEN_SEMICOLON, pooled, sp_sb.len);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    *out_split_comma = 1;
    return c_low_sb_free(&sp_sb);
  }
  if (post_sb->len > 0) {
    return c_low_append_tok(tree, &tree->base_tokens->tokens[semi_idx],
                            post_sb->data);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers a block-scope local array initializer `toks[lb..rb]` to
 * `= { 0 }` (inferring `[max_idx + 1]` for unsized `[]`) plus post-declaration
 * C89 leaf assignments after `semi_idx` (or splitting at `,` at `rb + 1`).
 *
 * @param[in,out] tree CST tree.
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab TU macro table.
 * @param[in] elem_ty Array element type string.
 * @param[in] var_nm Target array variable identifier.
 * @param[in] id_idx Variable identifier token index.
 * @param[in] eq_idx Assignment `=` token index.
 * @param[in] lb Opening `{` token index.
 * @param[in] rb Closing `}` token index.
 * @param[in] semi_idx Terminating `;` token index of the declaration.
 * @param[in] max_idx Highest element index observed.
 * @param[in] orig_specs Original `[ds..spec_e)` specifiers when splitting `,`.
 * @param[in,out] out_split_comma Set to 1 if a trailing `,` was split.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_apply_local_array_assigns(
    cdd_cst_tree_t *tree, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const char *elem_ty,
    const char *var_nm, size_t id_idx, size_t eq_idx, size_t lb, size_t rb,
    size_t semi_idx, int max_idx, const char *orig_specs,
    int *out_split_comma) {
  struct c_low_strbuf_t post_sb;
  cdd_c_error_t rc;

  memset(&post_sb, 0, sizeof(post_sb));
  rc = c_low_emit_agg_leaf_assigns(&post_sb, ctx, mac_tab, NULL, 0, elem_ty,
                                   var_nm, tree->base_tokens->tokens, lb + 1,
                                   rb, 1);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
  }
  if (id_idx + 2 < eq_idx &&
      tree->base_tokens->tokens[id_idx + 1].kind == CDD_TOKEN_LBRACKET &&
      tree->base_tokens->tokens[id_idx + 2].kind == CDD_TOKEN_RBRACKET) {
    char dim_s[32];
    CDD_SNPRINTF(dim_s, sizeof(dim_s), "[%d]", max_idx + 1);
    rc = c_low_replace_span(tree, id_idx + 1, id_idx + 2, dim_s);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
    }
  }
  rc = c_low_replace_span(tree, lb, rb, "{ 0 }");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
  }
  rc = c_low_emit_post_or_split_comma(tree, rb, semi_idx, orig_specs, &post_sb,
                                      out_split_comma);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
  }
  return c_low_sb_free(&post_sb);
}

/**
 * @brief Lowers a block-scope local struct/union initializer `toks[lb..rb]` to
 * `= { 0 }` plus post-declaration C89 leaf assignments after `semi_idx` (or
 * splitting at `,` at `rb + 1`).
 *
 * @param[in,out] tree CST tree.
 * @param[in] ctx Lowering context.
 * @param[in] mac_tab TU macro table.
 * @param[in] agg_sym Optional struct/union tag symbol.
 * @param[in] is_uni 1 if `agg_sym` is a `union`.
 * @param[in] var_nm Target variable identifier.
 * @param[in] lb Opening `{` token index.
 * @param[in] rb Closing `}` token index.
 * @param[in] semi_idx Terminating `;` token index of the declaration.
 * @param[in] orig_specs Original `[ds..spec_e)` specifiers when splitting `,`.
 * @param[in,out] out_split_comma Set to 1 if a trailing `,` was split.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_apply_local_struct_assigns(
    cdd_cst_tree_t *tree, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const cdd_cst_symbol_t *agg_sym,
    int is_uni, const char *var_nm, size_t lb, size_t rb, size_t semi_idx,
    const char *orig_specs, int *out_split_comma) {
  struct c_low_strbuf_t post_sb;
  cdd_c_error_t rc;

  memset(&post_sb, 0, sizeof(post_sb));
  rc = c_low_emit_agg_leaf_assigns(&post_sb, ctx, mac_tab, agg_sym, is_uni,
                                   NULL, var_nm, tree->base_tokens->tokens,
                                   lb + 1, rb, 1);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
  }
  rc = c_low_replace_span(tree, lb, rb, "{ 0 }");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
  }
  rc = c_low_emit_post_or_split_comma(tree, rb, semi_idx, orig_specs, &post_sb,
                                      out_split_comma);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
  }
  return c_low_sb_free(&post_sb);
}

/**
 * @brief Strips top-level `const` qualifiers (west-const, east-const, and
 * post-`*` array-of-const-pointers) on a decomposed local aggregate declarator,
 * splitting a preceding `,` when `cur_decl_s > ds` so earlier declarators keep
 * their qualifiers intact.
 *
 * @param[in,out] tree CST tree.
 * @param[in] ds Declaration specifier start token index.
 * @param[in] spec_e Declaration specifier end token index.
 * @param[in] cur_decl_s Current declarator start token index (`> ds` after
 * `,`).
 * @param[in] id_idx Declarator identifier token index.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_strip_top_const_on_agg_decl(
    cdd_cst_tree_t *tree, size_t ds, size_t spec_e, size_t cur_decl_s,
    size_t id_idx) {
  size_t scan_from = (cur_decl_s > ds) ? cur_decl_s : spec_e;
  size_t k;
  int has_star = 0;
  size_t last_star = 0;
  size_t strip_s;
  cdd_c_error_t rc;

  for (k = scan_from; k < id_idx; k++) {
    if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_STAR) {
      has_star = 1;
      last_star = k;
    }
  }
  if (cur_decl_s > ds) {
    size_t p_nz = 0;
    struct c_low_strbuf_t sp_sb;
    const char *pooled = NULL;
    rc = c_low_prev_nz(tree->base_tokens->tokens, cur_decl_s, &p_nz);
    if (rc != CDD_C_SUCCESS)
      return rc;
    memset(&sp_sb, 0, sizeof(sp_sb));
    rc = c_low_sb_append(&sp_sb, ";");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    for (k = ds; k < spec_e; k++) {
      const cdd_token_t *kt = &tree->base_tokens->tokens[k];
      int is_c = 0;
      if (kt->length == 0)
        continue;
      if (!has_star) {
        rc = c_low_is_const_qual_tok(kt, &is_c);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
        }
        if (is_c)
          continue;
      }
      rc = c_low_sb_append(&sp_sb, " ");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
      }
      rc = c_low_sb_append_len(&sp_sb, (const char *)kt->start, kt->length);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
      }
    }
    rc = c_low_sb_append(&sp_sb, " ");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    rc = cdd_pool_string_safe(tree, sp_sb.data, &pooled);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    rc = replace_token_with_text(tree, &tree->base_tokens->tokens[p_nz - 1],
                                 CDD_TOKEN_SEMICOLON, pooled, sp_sb.len);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sp_sb));
    }
    rc = c_low_sb_free(&sp_sb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    strip_s = has_star ? (last_star + 1) : cur_decl_s;
  } else {
    strip_s = has_star ? (last_star + 1) : ds;
  }
  for (k = strip_s; k < id_idx; k++) {
    cdd_token_t *kt = &tree->base_tokens->tokens[k];
    int is_c = 0;
    rc = c_low_is_const_qual_tok(kt, &is_c);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_c) {
      rc = replace_token_with_text(tree, kt, kt->kind, "", 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers C99 designated initializers (`{ .y = 2, .x = 1 }`,
 * `{ [2] = 5 }`) and non-constant local aggregate initializers into C89
 * positional initializers and/or post-declaration leaf assignments without
 * fixed element or buffer caps.
 *
 * @param[in,out] ctx Lowering context.
 * @param[out] out_mutated Flag set to 1 when any local aggregate was decomposed
 * into post-declaration statements.
 * @param[out] out_split_comma Flag set to 1 when a multi-declarator `,` was
 * split into separate statements requiring re-parse for subsequent declarators.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_lower_designated_inits(struct c_lowering_ctx_t *ctx,
                                              int *out_mutated,
                                              int *out_split_comma) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  int brace_d = 0;
  int only_mixed = !ctx->is_legacy_c89;
  cdd_c_error_t rc;

  *out_mutated = 0;
  *out_split_comma = 0;

  rc = c_low_collect_tu_macros_ctx(ctx, tree->base_tokens->tokens,
                                   tree->base_tokens->size,
                                   &ctx->tu_macro_store);
  if (rc != CDD_C_SUCCESS)
    return rc;
  ctx->active_tu_macros = &ctx->tu_macro_store;

  for (i = 0; i + 3 < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;
    ctx->active_tok_idx = i;
    if (t->kind == CDD_TOKEN_LBRACE) {
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      continue;
    }

    /* Match `= { ... }` declaration initializer */
    if (t->kind == CDD_TOKEN_ASSIGN &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LBRACE) {
      size_t lb = i + 1;
      size_t rb = lb + 1;
      int bd = 1;
      int pd = 0;
      int brd = 0;
      int has_dot_desig = 0;
      int has_arr_desig = 0;
      int has_macro_desig = 0;
      int has_top_pp = 0;
      int all_const = 1;
      int elem_start_stack[32];
      size_t semi_idx;

      elem_start_stack[1] = 1;
      for (; rb < tree->base_tokens->size; rb++) {
        cdd_token_t *rk = &tree->base_tokens->tokens[rb];
        int rk_pp = 0;
        if (rk->length == 0)
          continue;
        rc = c_low_is_pp_tok(rk, &rk_pp);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (rk_pp) {
          if (bd == 1)
            has_top_pp = 1;
          continue;
        }
        if (rk->kind == CDD_TOKEN_LBRACE) {
          elem_start_stack[bd & 31] = 0;
          bd++;
          elem_start_stack[bd & 31] = 1;
        } else if (rk->kind == CDD_TOKEN_RBRACE) {
          bd--;
          if (bd == 0)
            break;
        } else if (rk->kind == CDD_TOKEN_LPAREN) {
          if (pd == 0 && brd == 0)
            elem_start_stack[bd & 31] = 0;
          pd++;
        } else if (rk->kind == CDD_TOKEN_RPAREN) {
          pd--;
        } else if (rk->kind == CDD_TOKEN_LBRACKET) {
          if (bd == 1 && pd == 0 && brd == 0 && elem_start_stack[1]) {
            has_arr_desig = 1;
            elem_start_stack[1] = 0;
          }
          brd++;
        } else if (rk->kind == CDD_TOKEN_RBRACKET) {
          brd--;
        } else if (pd == 0 && brd == 0) {
          if (rk->kind == CDD_TOKEN_COMMA) {
            elem_start_stack[bd & 31] = 1;
          } else if (elem_start_stack[bd & 31]) {
            /* ONLY recognize `.field =` / `.field.sub =` / `.field[i] =` when
               `.` occurs at element start (`pd == 0 && brd == 0`), NEVER inside
               `createBoolConfig("x", server.always_show_logo)`! */
            int dot_des = 0;
            if (rk->kind == CDD_TOKEN_DOT && rb + 2 < tree->base_tokens->size) {
              int rb1_id = 0;
              rc = c_low_is_ident_tok(&tree->base_tokens->tokens[rb + 1],
                                      &rb1_id);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (rb1_id &&
                  (tree->base_tokens->tokens[rb + 2].kind == CDD_TOKEN_ASSIGN ||
                   tree->base_tokens->tokens[rb + 2].kind == CDD_TOKEN_DOT ||
                   tree->base_tokens->tokens[rb + 2].kind ==
                       CDD_TOKEN_LBRACKET)) {
                dot_des = 1;
              }
            }
            if (dot_des) {
              has_dot_desig = 1;
            } else if (!only_mixed) {
              int rk_id = 0;
              rc = c_low_is_ident_tok(rk, &rk_id);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (rk_id &&
                  tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_LPAREN) {
                const struct c_low_tu_macro_t *em = NULL;
                rc = c_low_find_macro(&ctx->tu_macro_store,
                                      (const char *)rk->start, rk->length, &em);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                if (em && em->is_func && em->body[0] == '{' &&
                    strstr(em->body, ".") != NULL &&
                    strstr(em->body, "=") != NULL) {
                  has_macro_desig = 1;
                }
              }
            }
            elem_start_stack[bd & 31] = 0;
          }
        }
      }

      if (rb + 1 >= tree->base_tokens->size)
        continue;
      if (tree->base_tokens->tokens[rb + 1].kind != CDD_TOKEN_SEMICOLON &&
          tree->base_tokens->tokens[rb + 1].kind != CDD_TOKEN_COMMA) {
        continue;
      }
      semi_idx = rb + 1;
      if (tree->base_tokens->tokens[semi_idx].kind == CDD_TOKEN_COMMA) {
        int spd = 0;
        while (semi_idx < tree->base_tokens->size) {
          int dlt =
              C_LOW_TOK_NEST_DELTA(tree->base_tokens->tokens[semi_idx].kind);
          if (dlt != 0)
            spd += dlt;
          else if (spd == 0 && tree->base_tokens->tokens[semi_idx].kind ==
                                   CDD_TOKEN_SEMICOLON)
            break;
          semi_idx++;
        }
        if (semi_idx >= tree->base_tokens->size)
          continue;
      }

      /* Locate declaration start, current declarator start (after `,`),
         variable name, array status, and element/struct type string */
      {
        size_t ds = i;
        size_t cur_decl_s = i;
        size_t spec_e;
        size_t id_idx = 0;
        int found_id = 0;
        int is_static_decl = 0;
        int is_array_decl = 0;
        int bpd = 0;
        char var_nm[128];
        char ty_s[160];

        while (ds > 0) {
          const cdd_token_t *dt = &tree->base_tokens->tokens[ds - 1];
          enum cdd_token_kind_t dk = dt->kind;
          if (dk == CDD_TOKEN_RPAREN || dk == CDD_TOKEN_RBRACKET)
            bpd++;
          else if (dk == CDD_TOKEN_RBRACE) {
            if (bpd > 0 || cur_decl_s < i) {
              bpd++;
            } else {
              size_t mlb = ds - 1;
              int mbd = 1;
              int mlb_agg = 0;
              while (mbd > 0) {
                mlb--;
                if (tree->base_tokens->tokens[mlb].kind == CDD_TOKEN_RBRACE)
                  mbd++;
                else if (tree->base_tokens->tokens[mlb].kind ==
                         CDD_TOKEN_LBRACE)
                  mbd--;
              }
              rc = c_low_lbrace_is_agg(tree->base_tokens->tokens, mlb, 1, NULL,
                                       &mlb_agg);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (!mlb_agg)
                break;
              bpd++;
            }
          } else if (dk == CDD_TOKEN_LPAREN || dk == CDD_TOKEN_LBRACE ||
                     dk == CDD_TOKEN_LBRACKET) {
            if (bpd == 0 && dk == CDD_TOKEN_LBRACE)
              break;
            if (bpd > 0)
              bpd--;
          } else if (bpd == 0) {
            int dt_pp = 0;
            if (dk == CDD_TOKEN_SEMICOLON)
              break;
            rc = c_low_is_pp_tok(dt, &dt_pp);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (dt_pp)
              break;
            if (dk == CDD_TOKEN_COMMA && cur_decl_s == i)
              cur_decl_s = ds;
          }
          ds--;
        }
        if (cur_decl_s == i)
          cur_decl_s = ds;

        /* Advance `spec_e` across declaration specifiers `[ds .. spec_e)` */
        spec_e = ds;
        for (;;) {
          const cdd_token_t *kt = &tree->base_tokens->tokens[spec_e];
          int stm = 0;
          if (kt->length == 0) {
            spec_e++;
            continue;
          }
          if (kt->length == 6 && memcmp(kt->start, "static", 6) == 0) {
            is_static_decl = 1;
            spec_e++;
            continue;
          }
          if (spec_e > ds) {
            int prev_tag = 0;
            rc = c_low_is_tag_kw(&tree->base_tokens->tokens[spec_e - 1],
                                 &prev_tag);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (prev_tag) {
              spec_e++;
              continue;
            }
          }
          rc = c_low_tok_is_type_starter(ctx, kt, &stm);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (!stm)
            break;
          if (tree->base_tokens->tokens[spec_e + 1].kind == CDD_TOKEN_ASSIGN ||
              tree->base_tokens->tokens[spec_e + 1].kind ==
                  CDD_TOKEN_LBRACKET) {
            break;
          }
          spec_e++;
        }

        {
          size_t k;
          size_t scan_from = (cur_decl_s > ds) ? cur_decl_s : spec_e;
          for (k = ds; k < spec_e; k++) {
            int eq_st = 0;
            rc = c_low_tok_eq(&tree->base_tokens->tokens[k], "static", &eq_st);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (eq_st)
              is_static_decl = 1;
          }
          for (k = scan_from; k < i; k++) {
            cdd_token_t *kt = &tree->base_tokens->tokens[k];
            int kt_id = 0;
            if (kt->kind == CDD_TOKEN_LBRACKET) {
              is_array_decl = 1;
              break;
            }
            rc = c_low_is_ident_tok(kt, &kt_id);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (kt_id) {
              int kt_cvr = 0;
              rc = c_low_is_cvr_qual_tok(kt, &kt_cvr);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (!kt_cvr) {
                id_idx = k;
                found_id = 1;
              }
            }
          }
        }
        if (!found_id ||
            tree->base_tokens->tokens[id_idx].length >= sizeof(var_nm) - 1) {
          i = rb + 1;
          continue;
        }
        memcpy(var_nm, tree->base_tokens->tokens[id_idx].start,
               tree->base_tokens->tokens[id_idx].length);
        var_nm[tree->base_tokens->tokens[id_idx].length] = '\0';

        rc = c_low_build_decl_elem_type(tree->base_tokens->tokens, ds, spec_e,
                                        (cur_decl_s > ds) ? cur_decl_s : spec_e,
                                        id_idx, i, is_array_decl, ty_s,
                                        sizeof(ty_s));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        /* Modern MSVC (`only_mixed == 1`): NEVER run Case A array-to-assignment
           lowering! Only lower struct `{ ... }` blocks that have BOTH
           positional and `.field =` designated items at the SAME struct brace
           level! */
        if (only_mixed) {
          if (is_array_decl) {
            cdd_cst_symbol_t *el_sym = NULL;
            int el_u = 0;
            int el_has_f = 0;
            rc = c_low_lookup_agg_sym(ctx, ty_s, &el_sym, &el_u);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = c_low_sym_has_fields(el_sym, &el_has_f);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (el_has_f && !el_u) {
              size_t ek = lb + 1;
              while (ek < rb) {
                size_t ee = 0;
                int is_sep = 0;
                int is_ek_grp = 0;
                rc = c_low_is_init_sep_or_pp(&tree->base_tokens->tokens[ek],
                                             &is_sep);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                if (is_sep) {
                  ek++;
                  continue;
                }
                rc = c_low_scan_init_item_end(tree->base_tokens->tokens, ek, rb,
                                              1, &ee);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = c_low_is_single_brace_group(tree->base_tokens->tokens, ek,
                                                 ee, &is_ek_grp);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                if (is_ek_grp) {
                  int sub_pos = 0, sub_dot = 0;
                  rc = c_low_inspect_brace_level(tree->base_tokens->tokens, ek,
                                                 ee - 1, &sub_pos, &sub_dot);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  if (sub_pos && sub_dot) {
                    char *pos_el = NULL;
                    rc = c_low_build_positional_struct_init(
                        ctx, &ctx->tu_macro_store, el_sym, el_u,
                        tree->base_tokens->tokens, ek + 1, ee - 1, &pos_el);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                    rc = c_low_replace_span(tree, ek, ee - 1, pos_el);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(pos_el);
                      goto cleanup;
                    }
                    C_CDD_FREE(pos_el);
                  }
                }
                rc = c_low_step_past_comma(tree->base_tokens->tokens, ee, rb,
                                           &ek);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
              }
            }
            i = rb + 1;
            continue;
          } else {
            int top_pos = 0, top_dot = 0;
            rc = c_low_inspect_brace_level(tree->base_tokens->tokens, lb, rb,
                                           &top_pos, &top_dot);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (!(top_pos && top_dot)) {
              i = rb + 1;
              continue;
            }
          }
        }

        rc = c_low_is_const_init_expr(ctx, tree->base_tokens->tokens, lb + 1,
                                      rb, &all_const);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        /* Leave plain valid C89 positional initializers (all file-scope, all
           `static` declarations, and all constant local aggregates without
           designators) 100% UNTOUCHED! */
        if (!has_dot_desig && !has_arr_desig && !has_macro_desig &&
            (brace_d == 0 || is_static_decl || all_const)) {
          i = rb + 1;
          continue;
        }

        /* Case A: Array designated or non-constant local array initializer */
        if (has_arr_desig || is_array_decl) {
          if (brace_d == 0 || is_static_decl ||
              (has_top_pp && all_const && !has_arr_desig)) {
            cdd_cst_symbol_t *el_sym = NULL;
            int el_u = 0;
            int el_has_f = 0;
            rc = c_low_lookup_agg_sym(ctx, ty_s, &el_sym, &el_u);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = c_low_sym_has_fields(el_sym, &el_has_f);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;

            if (!has_arr_desig) {
              /* File/static array of designated struct elements (or macro
                 elements like `BC_LEX_KW_ENTRY(...)`): lower each designated
                 struct element IN PLACE so `#if`/`#ifdef`/`#endif`, comments,
                 and large tables (`commands.def`) are preserved verbatim! */
              if (el_has_f) {
                size_t ek = lb + 1;
                while (ek < rb) {
                  size_t ee = 0;
                  size_t vs = 0, ve = 0;
                  int is_sep = 0;
                  int is_vs_grp = 0;
                  rc = c_low_is_init_sep_or_pp(&tree->base_tokens->tokens[ek],
                                               &is_sep);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  if (is_sep) {
                    ek++;
                    continue;
                  }
                  rc = c_low_scan_init_item_end(tree->base_tokens->tokens, ek,
                                                rb, 1, &ee);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  rc = c_low_next_nz(tree->base_tokens->tokens, ek, ee, &vs);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  rc = c_low_prev_nz(tree->base_tokens->tokens, ee, &ve);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  rc = c_low_is_single_brace_group(tree->base_tokens->tokens,
                                                   vs, ve, &is_vs_grp);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  if (is_vs_grp) {
                    char *pos_el = NULL;
                    rc = c_low_build_positional_struct_init(
                        ctx, &ctx->tu_macro_store, el_sym, el_u,
                        tree->base_tokens->tokens, vs + 1, ve - 1, &pos_el);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                    if (pos_el) {
                      rc = c_low_replace_span(tree, vs, ve - 1, pos_el);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(pos_el);
                        goto cleanup;
                      }
                      C_CDD_FREE(pos_el);
                    }
                  } else {
                    int is_call_it = 0;
                    rc = c_low_is_whole_call_item(tree->base_tokens->tokens, vs,
                                                  ve, &is_call_it);
                    if (rc != CDD_C_SUCCESS)
                      goto cleanup;
                    if (is_call_it) {
                      const struct c_low_tu_macro_t *em = NULL;
                      rc = c_low_find_macro(
                          &ctx->tu_macro_store,
                          (const char *)tree->base_tokens->tokens[vs].start,
                          tree->base_tokens->tokens[vs].length, &em);
                      if (rc != CDD_C_SUCCESS)
                        goto cleanup;
                      if (em && em->is_func && em->body[0] == '{' &&
                          strstr(em->body, ".") != NULL) {
                        char *pos_el = NULL;
                        rc = c_low_build_positional_struct_init(
                            ctx, &ctx->tu_macro_store, el_sym, el_u,
                            tree->base_tokens->tokens, vs, ve, &pos_el);
                        if (rc != CDD_C_SUCCESS)
                          goto cleanup;
                        if (pos_el) {
                          rc = c_low_replace_span(tree, vs, ve - 1, pos_el);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(pos_el);
                            goto cleanup;
                          }
                          C_CDD_FREE(pos_el);
                        }
                        if (em->def_tok_idx != (size_t)-1) {
                          cdd_token_t *dtok =
                              &tree->base_tokens->tokens[em->def_tok_idx];
                          if (memchr(dtok->start, '.', dtok->length) != NULL) {
                            rc = c_low_rewrite_desig_macro_def(
                                tree, ctx, el_sym, el_u, em->body, dtok);
                            if (rc != CDD_C_SUCCESS)
                              goto cleanup;
                          }
                        }
                      }
                    }
                  }
                  rc = c_low_step_past_comma(tree->base_tokens->tokens, ee, rb,
                                             &ek);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                }
              }
            } else {
              /* File/static `[idx] = val` array designators -> dynamic heap
                 positional array `{ v0, v1, ... }` (no fixed element cap!) */
              char **vals = NULL;
              size_t vcap = 0;
              int max_idx = -1;
              long cur_idx = 0;
              int valid_pos = 1;
              size_t ek = lb + 1;

              while (ek < rb) {
                size_t ee = 0;
                size_t val_s;
                int is_sep = 0;
                long lo_idx = cur_idx;
                long hi_idx = cur_idx;
                rc = c_low_is_init_sep_or_pp(&tree->base_tokens->tokens[ek],
                                             &is_sep);
                if (rc != CDD_C_SUCCESS)
                  goto val_arr_cleanup;
                if (is_sep) {
                  ek++;
                  continue;
                }
                rc = c_low_scan_init_item_end(tree->base_tokens->tokens, ek, rb,
                                              1, &ee);
                if (rc != CDD_C_SUCCESS)
                  goto val_arr_cleanup;
                val_s = ek;
                if (tree->base_tokens->tokens[ek].kind == CDD_TOKEN_LBRACKET) {
                  size_t rbk = 0;
                  size_t nx_eq = 0;
                  rc = c_low_find_matching_delim(tree->base_tokens->tokens, ek,
                                                 ee, &rbk);
                  if (rc != CDD_C_SUCCESS)
                    goto val_arr_cleanup;
                  rc = c_low_next_nz(tree->base_tokens->tokens, rbk + 1, ee,
                                     &nx_eq);
                  if (rc != CDD_C_SUCCESS)
                    goto val_arr_cleanup;
                  if (nx_eq < ee && tree->base_tokens->tokens[nx_eq].kind ==
                                        CDD_TOKEN_ASSIGN) {
                    const cdd_cst_scope_t *dsc = ctx->sem_env->global_scope;
                    size_t d3 = ek + 1;
                    int is_rng = 0;
                    int lo_ok = 0, hi_ok = 0;
                    rc = c_low_scope_at_tok(ctx, dsc, ek, &dsc);
                    if (rc != CDD_C_SUCCESS)
                      goto val_arr_cleanup;
                    rc = c_low_find_range_ellipsis(tree->base_tokens->tokens,
                                                   ek + 1, rbk, &d3, &is_rng);
                    if (rc != CDD_C_SUCCESS)
                      goto val_arr_cleanup;
                    if (is_rng) {
                      rc = c_low_eval_const_int_expr(
                          ctx, &ctx->tu_macro_store, dsc,
                          tree->base_tokens->tokens, ek + 1, d3, 0, &lo_idx,
                          &lo_ok);
                      if (rc != CDD_C_SUCCESS)
                        goto val_arr_cleanup;
                      rc = c_low_eval_const_int_expr(
                          ctx, &ctx->tu_macro_store, dsc,
                          tree->base_tokens->tokens, d3 + 3, rbk, 0, &hi_idx,
                          &hi_ok);
                      if (rc != CDD_C_SUCCESS)
                        goto val_arr_cleanup;
                    } else {
                      rc = c_low_eval_const_int_expr(
                          ctx, &ctx->tu_macro_store, dsc,
                          tree->base_tokens->tokens, ek + 1, rbk, 0, &lo_idx,
                          &lo_ok);
                      if (rc != CDD_C_SUCCESS)
                        goto val_arr_cleanup;
                      hi_idx = lo_idx;
                      hi_ok = lo_ok;
                    }
                    if (lo_ok && hi_ok && lo_idx >= 0 && lo_idx <= hi_idx) {
                      val_s = nx_eq + 1;
                    } else {
                      valid_pos = 0;
                    }
                  } else {
                    valid_pos = 0;
                  }
                }
                if (valid_pos && hi_idx <= 65536L) {
                  char *vdup = NULL;
                  long fill_i;
                  if ((size_t)hi_idx >= vcap) {
                    size_t ncap = vcap == 0 ? 32 : vcap * 2;
                    char **narr = NULL;
                    while (ncap <= (size_t)hi_idx)
                      ncap *= 2;
                    rc = gnu_malloc(ncap * sizeof(char *), (void **)&narr);
                    if (rc != CDD_C_SUCCESS)
                      goto val_arr_cleanup;
                    memset(narr, 0, ncap * sizeof(char *));
                    if (vcap > 0)
                      memcpy(narr, vals, vcap * sizeof(char *));
                    C_CDD_FREE(vals);
                    vals = narr;
                    vcap = ncap;
                  }
                  if (el_has_f) {
                    int is_val_grp = 0;
                    rc = c_low_is_single_brace_group(tree->base_tokens->tokens,
                                                     val_s, ee, &is_val_grp);
                    if (rc != CDD_C_SUCCESS)
                      goto val_arr_cleanup;
                    if (is_val_grp) {
                      rc = c_low_build_positional_struct_init(
                          ctx, &ctx->tu_macro_store, el_sym, el_u,
                          tree->base_tokens->tokens, val_s + 1, ee - 1, &vdup);
                      if (rc != CDD_C_SUCCESS)
                        goto val_arr_cleanup;
                    }
                  }
                  if (!vdup) {
                    rc = c_low_slice_text_dup(tree->base_tokens->tokens, val_s,
                                              ee, &vdup);
                    if (rc != CDD_C_SUCCESS)
                      goto val_arr_cleanup;
                  }
                  for (fill_i = lo_idx; fill_i <= hi_idx; fill_i++) {
                    char *ecopy = vdup;
                    if (fill_i < hi_idx) {
                      rc = c_low_strndup_heap(vdup, strlen(vdup), &ecopy);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(vdup);
                        goto val_arr_cleanup;
                      }
                    }
                    C_CDD_FREE(vals[fill_i]);
                    vals[fill_i] = ecopy;
                  }
                  if ((int)hi_idx > max_idx)
                    max_idx = (int)hi_idx;
                  cur_idx = hi_idx + 1;
                } else {
                  valid_pos = 0;
                }
                rc = c_low_step_past_comma(tree->base_tokens->tokens, ee, rb,
                                           &ek);
                if (rc != CDD_C_SUCCESS)
                  goto val_arr_cleanup;
              }
              if (valid_pos) {
                rc = c_low_emit_static_pos_array(tree, lb, rb, vals, max_idx,
                                                 el_sym != NULL);
                if (rc != CDD_C_SUCCESS)
                  goto val_arr_cleanup;
              }
            val_arr_cleanup: {
              size_t vi;
              for (vi = 0; vi < vcap; vi++)
                C_CDD_FREE(vals[vi]);
              C_CDD_FREE(vals);
            }
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
          } else {
            /* Block-scope local array with designators or non-constant items:
               emit `= { 0 };` + C89 leaf assignments `arr[i].field = val;`! */
            int cur_idx = 0, max_idx = -1, branch_idx = 0;
            size_t ek = lb + 1;

            /* Count `max_idx` for unsized `arr[]` bound inference */
            while (ek < rb) {
              size_t ee = 0;
              int ek_pp = 0;
              if (tree->base_tokens->tokens[ek].length == 0 ||
                  tree->base_tokens->tokens[ek].kind == CDD_TOKEN_COMMA) {
                ek++;
                continue;
              }
              rc = c_low_is_pp_tok(&tree->base_tokens->tokens[ek], &ek_pp);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (ek_pp) {
                enum cdd_token_kind_t pk = tree->base_tokens->tokens[ek].kind;
                if (pk == CDD_TOKEN_PREPROC_IFDEF ||
                    pk == CDD_TOKEN_PREPROC_IFNDEF)
                  branch_idx = cur_idx;
                else if (pk == CDD_TOKEN_PREPROC_ELSE ||
                         pk == CDD_TOKEN_PREPROC_ELIF)
                  cur_idx = branch_idx;
                ek++;
                continue;
              }
              rc = c_low_scan_init_item_end(tree->base_tokens->tokens, ek, rb,
                                            1, &ee);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (tree->base_tokens->tokens[ek].kind == CDD_TOKEN_LBRACKET) {
                size_t rbk = 0;
                const cdd_cst_scope_t *dsc = ctx->sem_env->global_scope;
                size_t d3 = 0;
                int is_rng_l = 0;
                long hi_v = 0;
                int hi_ok = 0;
                rc = c_low_find_matching_delim(tree->base_tokens->tokens, ek,
                                               ee, &rbk);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = c_low_scope_at_tok(ctx, dsc, ek, &dsc);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = c_low_find_range_ellipsis(tree->base_tokens->tokens,
                                               ek + 1, rbk, &d3, &is_rng_l);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = c_low_eval_const_int_expr(
                    ctx, &ctx->tu_macro_store, dsc, tree->base_tokens->tokens,
                    is_rng_l ? (d3 + 3) : (ek + 1), rbk, 0, &hi_v, &hi_ok);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                if (hi_ok && hi_v >= 0)
                  cur_idx = (int)hi_v;
              }
              if (cur_idx > max_idx)
                max_idx = cur_idx;
              cur_idx++;
              rc =
                  c_low_step_past_comma(tree->base_tokens->tokens, ee, rb, &ek);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }

            {
              char *orig_sp = NULL;
              if (tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_COMMA) {
                rc = c_low_slice_text_dup(tree->base_tokens->tokens, ds, spec_e,
                                          &orig_sp);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
              }
              rc = c_low_strip_top_const_on_agg_decl(tree, ds, spec_e,
                                                     cur_decl_s, id_idx);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(orig_sp);
                goto cleanup;
              }
              rc = c_low_apply_local_array_assigns(
                  tree, ctx, &ctx->tu_macro_store, is_array_decl ? ty_s : "int",
                  var_nm, id_idx, i, lb, rb, semi_idx, max_idx, orig_sp,
                  out_split_comma);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(orig_sp);
                goto cleanup;
              }
              C_CDD_FREE(orig_sp);
            }
            *out_mutated = 1;
          }
          i = rb + 1;
          continue;
        }

        /* Case B: Struct / Union designated or non-constant local initializer
         */
        {
          cdd_cst_symbol_t *agg_sym = NULL;
          int is_uni = 0;
          int agg_has_f = 0;
          rc = c_low_lookup_agg_sym(ctx, ty_s, &agg_sym, &is_uni);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = c_low_sym_has_fields(agg_sym, &agg_has_f);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;

          if (!only_mixed && brace_d > 0 && !is_static_decl &&
              (!all_const || is_uni || !agg_has_f || has_top_pp)) {
            char *orig_sp = NULL;
            if (tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_COMMA) {
              rc = c_low_slice_text_dup(tree->base_tokens->tokens, ds, spec_e,
                                        &orig_sp);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
            rc = c_low_strip_top_const_on_agg_decl(tree, ds, spec_e, cur_decl_s,
                                                   id_idx);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(orig_sp);
              goto cleanup;
            }
            rc = c_low_apply_local_struct_assigns(
                tree, ctx, &ctx->tu_macro_store, agg_sym, is_uni, var_nm, lb,
                rb, semi_idx, orig_sp, out_split_comma);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(orig_sp);
              goto cleanup;
            }
            C_CDD_FREE(orig_sp);
            *out_mutated = 1;
          } else if (agg_has_f) {
            char *pos_init = NULL;
            rc = c_low_build_positional_struct_init(
                ctx, &ctx->tu_macro_store, agg_sym, is_uni,
                tree->base_tokens->tokens, lb + 1, rb, &pos_init);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (pos_init) {
              rc = c_low_replace_span(tree, lb, rb, pos_init);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(pos_init);
                goto cleanup;
              }
              C_CDD_FREE(pos_init);
            }
          }
        }
      }
      i = rb + 1;
    }
  }

cleanup:;
  ctx->active_tu_macros = NULL;
  ctx->active_tok_idx = 0;
  return cdd_c_keep_err(rc, c_low_macro_tab_free(&ctx->tu_macro_store));
}

#if defined(__DOS__) || defined(__WATCOMC__)
/** @brief Maximum nested block depth tracked during DOS for-init hoisting. */
#define CDD_FOR_BLK_DEPTH 16
/** @brief Maximum hoisted variables per block on DOS targets. */
#define CDD_FOR_BLK_VARS 8
/** @brief Maximum hoisted variable name buffer size on DOS targets. */
#define CDD_FOR_VAR_NAME_CAP 32
#else
/** @brief Maximum nested block depth tracked during for-init hoisting. */
#define CDD_FOR_BLK_DEPTH 64
/** @brief Maximum hoisted variables per block. */
#define CDD_FOR_BLK_VARS 32
/** @brief Maximum hoisted variable name buffer size. */
#define CDD_FOR_VAR_NAME_CAP 64
#endif

/**
 * @brief Formats `toks[s..e_excl)` into a heap-allocated declaration snippet
 * while substituting active block-local `#define` macros (`local_defs`),
 * stripping top-level `const` qualifiers when requested, and replacing an
 * unsized `[]` array dimension with `[inferred_arr_len]`.
 *
 * @param[in] toks Token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[in] local_defs Optional block-local `#define` table for mid-block
 * macro substitution.
 * @param[in] strip_all_const If 1, omit all `const` tokens in `[s..e_excl)`.
 * @param[in] strip_const_from If `< strip_const_to`, omit `const` tokens in
 * `[strip_const_from..strip_const_to)`.
 * @param[in] strip_const_to Upper bound for selective `const` stripping.
 * @param[in] unsized_lbr Token index of `[` in an unsized `[]` declarator (or
 * `(size_t)-1` if none).
 * @param[in] inferred_arr_len Inferred positive element count for `[]`.
 * @param[out] out_str Receives heap-allocated formatted string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t c_low_format_hoisted_decl_slice(
    const cdd_token_t *toks, size_t s, size_t e_excl,
    const struct c_low_macro_tab_t *local_defs, int strip_all_const,
    size_t strip_const_from, size_t strip_const_to, size_t unsized_lbr,
    int inferred_arr_len, char **out_str) {
  struct c_low_strbuf_t sb;
  size_t k;
  int first = 1;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  *out_str = NULL;
  memset(&sb, 0, sizeof(sb));
  for (k = s; k < e_excl; k++) {
    const cdd_token_t *tk = &toks[k];
    int eq_c = 0;
    int tk_pp = 0;
    if (tk->length == 0)
      continue;
    rc = c_low_is_pp_tok(tk, &tk_pp);
    if (rc != CDD_C_SUCCESS)
      goto fail;
    if (tk_pp) {
      rc = c_low_sb_append(&sb, "\n");
      if (rc != CDD_C_SUCCESS)
        goto fail;
      rc = c_low_sb_append_len(&sb, (const char *)tk->start, tk->length);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      rc = c_low_sb_append(&sb, "\n");
      if (rc != CDD_C_SUCCESS)
        goto fail;
      first = 1;
      continue;
    }
    rc = c_low_is_const_qual_tok(tk, &eq_c);
    if (rc != CDD_C_SUCCESS)
      goto fail;
    if (eq_c) {
      if (strip_all_const)
        continue;
      if (k >= strip_const_from && k < strip_const_to)
        continue;
    }
    if (k == unsized_lbr && inferred_arr_len > 0) {
      rc = c_low_sb_append(&sb, "[");
      if (rc != CDD_C_SUCCESS)
        goto fail;
      rc = c_low_sb_append_int(&sb, inferred_arr_len);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      rc = c_low_sb_append(&sb, "]");
      if (rc != CDD_C_SUCCESS)
        goto fail;
      first = 0;
      k++;
      continue;
    }
    if (!first && tk->kind != CDD_TOKEN_LBRACKET &&
        tk->kind != CDD_TOKEN_RBRACKET && tk->kind != CDD_TOKEN_RPAREN &&
        tk->kind != CDD_TOKEN_COMMA && tk->kind != CDD_TOKEN_SEMICOLON &&
        strchr("[(*", sb.data[sb.len - 1]) == NULL &&
        !(tk->offset == (tk - 1)->offset + (tk - 1)->length &&
          !C_LOW_IS_ID_CHAR(sb.data[sb.len - 1]) &&
          !C_LOW_IS_ID_CHAR(tk->start[0]))) {
      rc = c_low_sb_append(&sb, " ");
      if (rc != CDD_C_SUCCESS)
        goto fail;
    }
    if (local_defs != NULL) {
      int tk_id = 0;
      rc = c_low_is_ident_tok(tk, &tk_id);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      if (tk_id) {
        const struct c_low_tu_macro_t *lm = NULL;
        rc = c_low_find_macro(local_defs, (const char *)tk->start, tk->length,
                              &lm);
        if (rc != CDD_C_SUCCESS)
          goto fail;
        if (lm && !lm->is_func && lm->body[0] != '\0') {
          rc = c_low_sb_append(&sb, lm->body);
          if (rc != CDD_C_SUCCESS)
            goto fail;
          first = 0;
          continue;
        }
        if (lm && lm->is_func && k + 2 < e_excl &&
            toks[k + 1].kind == CDD_TOKEN_LPAREN) {
          size_t mrp = 0;
          char *exp_m = NULL;
          rc = c_low_find_matching_delim(toks, k + 1, e_excl, &mrp);
          if (rc != CDD_C_SUCCESS)
            goto fail;
          rc = c_low_expand_func_macro_call(lm, toks, k + 1, mrp, &exp_m);
          if (rc != CDD_C_SUCCESS)
            goto fail;
          if (exp_m) {
            rc = c_low_sb_append(&sb, exp_m);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(exp_m);
              goto fail;
            }
            C_CDD_FREE(exp_m);
            first = 0;
            k = mrp;
            continue;
          }
        }
      }
    }
    rc = c_low_sb_append_len(&sb, (const char *)tk->start, tk->length);
    if (rc != CDD_C_SUCCESS)
      goto fail;
    first = 0;
  }
  if (!sb.data) {
    return c_low_strndup_heap("", 0, out_str);
  }
  if (local_defs && local_defs->count > 0) {
    int pass;
    for (pass = 0; pass < 4; pass++) {
      struct c_low_strbuf_t rsb;
      size_t p = 0;
      int sub_any = 0;
      memset(&rsb, 0, sizeof(rsb));
      while (p < sb.len) {
        if (C_LOW_IS_ID_START(sb.data[p])) {
          size_t is = p++;
          const struct c_low_tu_macro_t *lm = NULL;
          const char *rep_s;
          size_t rep_len;
          while (p < sb.len && C_LOW_IS_ID_CHAR(sb.data[p]))
            p++;
          rc = c_low_find_macro(local_defs, sb.data + is, p - is, &lm);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(c_low_sb_free(&rsb), c_low_sb_free(&sb)));
          }
          rep_s = sb.data + is;
          rep_len = p - is;
          if (lm && !lm->is_func && lm->body[0] != '\0') {
            rep_s = lm->body;
            rep_len = strlen(lm->body);
            sub_any = 1;
          }
          rc = c_low_sb_append_len(&rsb, rep_s, rep_len);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(c_low_sb_free(&rsb), c_low_sb_free(&sb)));
          }
        } else {
          rc = c_low_sb_append_len(&rsb, sb.data + p, 1);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(c_low_sb_free(&rsb), c_low_sb_free(&sb)));
          }
          p++;
        }
      }
      rc = c_low_sb_free(&sb);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
      }
      sb = rsb;
      if (!sub_any)
        break;
    }
  }
  *out_str = sb.data;
  return CDD_C_SUCCESS;

fail:;
  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
}

/**
 * @brief Pairs a continuation `{` token in an `#elif`/`#else` split header with
 * its preceding `{` token in the same conditional group.
 */
struct c_low_alt_pair_t {
  size_t lb_else; /**< Continuation `{` token index in `#elif`/`#else` */
  size_t lb_if;   /**< Preceding `{` token index in `#if*`/`#elif` */
};

#if defined(__DOS__) || defined(__WATCOMC__)
/** @brief Maximum tracked per-block preprocessor conditional nesting depth on
 * DOS. */
#define CDD_PP_STACK_CAP 4
/** @brief Maximum `#if`/`#elif`/`#else` branches tracked per conditional on
 * DOS. */
#define CDD_PP_BRANCH_CAP 4
/** @brief Maximum trimmed directive header length on DOS targets. */
#define CDD_PP_DIR_CAP 64
#else
/** @brief Maximum tracked per-block preprocessor conditional nesting depth. */
#define CDD_PP_STACK_CAP 16
/** @brief Maximum `#if`/`#elif`/`#else` branches tracked per conditional. */
#define CDD_PP_BRANCH_CAP 8
/** @brief Maximum trimmed directive header length. */
#define CDD_PP_DIR_CAP 256
#endif

/**
 * @brief Tracks one active `#if`/`#ifdef`/`#ifndef`/`#elif`/`#else` conditional
 * group inside a scanned compound block.
 */
struct c_low_pp_frame_t {
  unsigned int group_id; /**< Unique monotonic conditional group identifier */
  size_t open_tok_idx;   /**< CST token index of opening `#if*` directive */
  int branch_idx;        /**< Zero-based branch index (`#if*`=0, `#elif`..) */
  char branch_dirs[CDD_PP_BRANCH_CAP]
                  [CDD_PP_DIR_CAP]; /**< Trimmed directive headers */
};

/**
 * @brief Tracks currently open preprocessor guards emitted into a hoisted
 * declaration buffer for adjacent guard coalescing.
 */
struct c_low_pp_emit_t {
  struct c_low_pp_frame_t stack[CDD_PP_STACK_CAP]; /**< Open guard frames */
  int depth;                                       /**< Number of open frames */
};

/**
 * @brief Records a hoisted `for`-init variable and its enclosing block-level
 * preprocessor conditional branch so mutually exclusive `#if`/`#else` branches
 * do not trigger false collision renaming.
 */
struct c_low_for_var_t {
  char name[CDD_FOR_VAR_NAME_CAP]; /**< Original loop variable identifier */
  size_t pp_open_tok; /**< Enclosing `#if*` token index (0 if unguarded) */
  int pp_branch;      /**< Branch index within `pp_open_tok` */
};

/**
 * @brief Resolves the root opening `{` token index of a split-brace
 * `#if`/`#elif`/`#else` header group.
 *
 * @param[in] alt_pairs Recorded split-brace continuation pairs.
 * @param[in] num_pairs Number of entries in `alt_pairs` (clamped to 16).
 * @param[in] lb_idx Candidate `{` token index.
 * @param[out] out_root Receives root `{` token index of the group.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
c_low_alt_root_lb(const struct c_low_alt_pair_t *alt_pairs, size_t num_pairs,
                  size_t lb_idx, size_t *out_root) {
  size_t cur = lb_idx;
  size_t guard;
  size_t cap = num_pairs < 16 ? num_pairs : 16;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (guard = 0; guard < cap; guard++) {
    size_t k;
    int stepped = 0;
    for (k = 0; k < cap; k++) {
      if (alt_pairs[k].lb_else == cur) {
        cur = alt_pairs[k].lb_if;
        stepped = 1;
        break;
      }
    }
    if (!stepped)
      break;
  }
  *out_root = cur;
  return CDD_C_SUCCESS;
}

/**
 * @brief Inserts hoisted declaration string `ins` after the root `{` and every
 * continuation `{` in a split `#if`/`#elif`/`#else` header group.
 *
 * @param[in,out] tree CST tree.
 * @param[in] alt_pairs Recorded split-brace continuation pairs.
 * @param[in] num_pairs Number of entries in `alt_pairs`.
 * @param[in] lb_idx Any `{` token index belonging to the target block group.
 * @param[in] ins Text to insert immediately after each `{` in the group.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_insert_hoisted_group(
    cdd_cst_tree_t *tree, const struct c_low_alt_pair_t *alt_pairs,
    size_t num_pairs, size_t lb_idx, const char *ins) {
  size_t root_lb = lb_idx;
  size_t cap = num_pairs < 16 ? num_pairs : 16;
  size_t k;
  cdd_c_error_t rc = c_low_alt_root_lb(alt_pairs, cap, lb_idx, &root_lb);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc =
      c_low_insert_after_lbrace(tree, &tree->base_tokens->tokens[root_lb], ins);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (k = 0; k < cap; k++) {
    size_t cand = alt_pairs[k].lb_else;
    size_t c_root = 0;
    rc = c_low_alt_root_lb(alt_pairs, cap, cand, &c_root);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (c_root == root_lb) {
      rc = c_low_insert_after_lbrace(tree, &tree->base_tokens->tokens[cand],
                                     ins);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Extracts a single-trimmed preprocessor directive text (without
 * trailing `\r`/`\n`) into `buf`.
 *
 * @param[in] tok Preprocessor directive token.
 * @param[out] buf Destination character buffer.
 * @param[in] cap Capacity of `buf` in bytes.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_extract_pp_line(const cdd_token_t *tok,
                                                      char *buf, size_t cap) {
  size_t len = tok->length;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (len >= cap)
    len = cap - 1;
  memcpy(buf, tok->start, len);
  buf[len] = '\0';
  return CDD_C_SUCCESS;
}

/**
 * @brief Advances a structured preprocessor conditional stack and optional
 * block-local macro table across directive token `tok`.
 *
 * @param[in] tok Preprocessor directive token.
 * @param[in] tok_idx Index of `tok` in `base_tokens`.
 * @param[in,out] stack Conditional frame stack (`CDD_PP_STACK_CAP` entries).
 * @param[in,out] io_depth Current conditional nesting depth (clamped `>= 0`).
 * @param[in,out] io_next_gid Monotonic conditional group ID counter.
 * @param[in,out] local_defs Optional block-local `#define`/`#undef` table.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_step_pp_stack(
    const cdd_token_t *tok, size_t tok_idx, struct c_low_pp_frame_t *stack,
    int *io_depth, unsigned int *io_next_gid,
    struct c_low_macro_tab_t *local_defs) {
  enum cdd_token_kind_t pk = tok->kind;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (pk == CDD_TOKEN_PREPROC_IFDEF || pk == CDD_TOKEN_PREPROC_IFNDEF) {
    int d = *io_depth;
    if (d < CDD_PP_STACK_CAP) {
      memset(&stack[d], 0, sizeof(stack[d]));
      stack[d].group_id = ++(*io_next_gid);
      stack[d].open_tok_idx = tok_idx;
      stack[d].branch_idx = 0;
      rc = c_low_extract_pp_line(tok, stack[d].branch_dirs[0],
                                 sizeof(stack[d].branch_dirs[0]));
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    *io_depth = d + 1;
    return CDD_C_SUCCESS;
  }
  if (pk == CDD_TOKEN_PREPROC_ELIF || pk == CDD_TOKEN_PREPROC_ELSE) {
    if (*io_depth > 0 && (*io_depth - 1) < CDD_PP_STACK_CAP) {
      struct c_low_pp_frame_t *fr = &stack[*io_depth - 1];
      if (fr->branch_idx + 1 < CDD_PP_BRANCH_CAP)
        fr->branch_idx++;
      rc = c_low_extract_pp_line(tok, fr->branch_dirs[fr->branch_idx],
                                 sizeof(fr->branch_dirs[0]));
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    return CDD_C_SUCCESS;
  }
  if (pk == CDD_TOKEN_PREPROC_ENDIF) {
    if (*io_depth > 0)
      (*io_depth)--;
    return CDD_C_SUCCESS;
  }
  if (local_defs != NULL) {
    if (pk == CDD_TOKEN_PREPROC_DEFINE) {
      return c_low_add_define_tok(local_defs, tok, tok_idx);
    }
    return c_low_remove_undef_tok(local_defs, tok);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Replays any preprocessor directives inside `toks[from_idx..to_excl)`
 * against `stack` and `local_defs` when statement scanning jumps across a
 * compound block or multi-line statement.
 *
 * @param[in] toks Base token array.
 * @param[in] from_idx Inclusive start token index.
 * @param[in] to_excl Exclusive end token index.
 * @param[in,out] stack Conditional frame stack.
 * @param[in,out] io_depth Current conditional nesting depth.
 * @param[in,out] io_next_gid Monotonic conditional group ID counter.
 * @param[in,out] local_defs Optional block-local `#define`/`#undef` table.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_replay_pp_range(
    const cdd_token_t *toks, size_t from_idx, size_t to_excl,
    struct c_low_pp_frame_t *stack, int *io_depth, unsigned int *io_next_gid,
    struct c_low_macro_tab_t *local_defs) {
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (k = from_idx; k < to_excl; k++) {
    int is_pp = 0;
    if (toks[k].length == 0)
      continue;
    rc = c_low_is_pp_tok(&toks[k], &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp) {
      rc = c_low_step_pp_stack(&toks[k], k, stack, io_depth, io_next_gid,
                               local_defs);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends `decl_text` to `sb`, coalescing and transitioning active
 * `#if`/`#ifdef`/`#ifndef`/`#elif`/`#else` guard frames in `em`.
 *
 * @param[in,out] sb Target hoisted declaration string buffer.
 * @param[in,out] em Currently open guard emitter state for `sb`.
 * @param[in] active Active conditional frame stack.
 * @param[in] active_depth Active conditional nesting depth.
 * @param[in] decl_text Formatted declaration text to emit.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t
c_low_emit_pp_decl(struct c_low_strbuf_t *sb, struct c_low_pp_emit_t *em,
                   const struct c_low_pp_frame_t *active, int active_depth,
                   const char *decl_text) {
  int eff_d = active_depth < CDD_PP_STACK_CAP ? active_depth : CDD_PP_STACK_CAP;
  int common = 0;
  int same_grp;
  int close_to;
  int open_from;
  int lv;
  cdd_c_error_t rc;

  while (common < em->depth && common < eff_d &&
         em->stack[common].group_id == active[common].group_id &&
         em->stack[common].branch_idx == active[common].branch_idx) {
    common++;
  }
  same_grp = (common < em->depth && common < eff_d &&
              em->stack[common].group_id == active[common].group_id)
                 ? 1
                 : 0;
  close_to = same_grp ? (common + 1) : common;
  while (em->depth > close_to) {
    rc = c_low_sb_append(sb, "\n#endif\n");
    if (rc != CDD_C_SUCCESS)
      return rc;
    em->depth--;
  }
  if (same_grp) {
    int b;
    for (b = em->stack[common].branch_idx + 1; b <= active[common].branch_idx;
         b++) {
      rc = c_low_sb_append_n(sb, 3, "\n", active[common].branch_dirs[b], "\n");
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    em->stack[common] = active[common];
    open_from = common + 1;
  } else {
    open_from = common;
  }
  for (lv = open_from; lv < eff_d; lv++) {
    int b;
    for (b = 0; b <= active[lv].branch_idx; b++) {
      rc = c_low_sb_append_n(sb, 3, "\n", active[lv].branch_dirs[b], "\n");
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    em->stack[lv] = active[lv];
    em->depth = lv + 1;
  }
  return c_low_sb_append(sb, decl_text);
}

/**
 * @brief Closes all remaining open `#if*` guard frames in `em` on `sb`.
 *
 * @param[in,out] sb Target hoisted declaration string buffer.
 * @param[in,out] em Guard emitter state to flush to depth 0.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t
c_low_flush_pp_emit(struct c_low_strbuf_t *sb, struct c_low_pp_emit_t *em) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (em->depth > 0) {
    rc = c_low_sb_append(sb, "\n#endif\n");
    if (rc != CDD_C_SUCCESS)
      return rc;
    em->depth--;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether stripped base type string `bty` is an ISO C narrow or
 * wide character element type eligible for `{ "literal" }` brace-wrapped string
 * array initialization.
 *
 * @param[in] bty Non-const base type string.
 * @param[out] out_is_ch Set to 1 if `bty` is a character or wide-char type.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_is_char_base_type(const char *bty,
                                                        int *out_is_ch) {
  static const char *const k_ch_tys[] = {
      "char",    "signed char", "unsigned char", "char signed", "char unsigned",
      "wchar_t", "char8_t",     "char16_t",      "char32_t"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ch = 0;
  for (k = 0; k < sizeof(k_ch_tys) / sizeof(k_ch_tys[0]); k++) {
    if (strcmp(bty, k_ch_tys[k]) == 0) {
      *out_is_ch = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a 1D character or wide-character array initializer
 * `toks[s..e_excl)` (supporting plain `"..."`, wide/UTF prefixes
 * `L`/`u`/`U`/`u8`, adjacent concatenated string literals, parenthesized
 * `("...")`, and `{ "..." }`), computing exact unescaped element length + 1
 * (for NUL) and unwrapped C89 literal text.
 *
 * @param[in] toks Base token array.
 * @param[in] s Inclusive initializer start token index (after `=`).
 * @param[in] e_excl Exclusive initializer end token index.
 * @param[in] bty_nonconst Stripped element base type string.
 * @param[out] out_unesc_len Receives total unescaped element count including
 * trailing NUL terminator.
 * @param[out] out_clean_lit Receives heap-allocated unwrapped string literal
 * sequence (or NULL when `*out_is_str_init == 0`).
 * @param[out] out_wrapped Set to 1 if outer `(...)` or `{ ... }` were present.
 * @param[out] out_is_str_init Set to 1 if `toks[s..e_excl)` is a string literal
 * array initializer.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_parse_str_array_init(
    const cdd_token_t *toks, size_t s, size_t e_excl, const char *bty_nonconst,
    size_t *out_unesc_len, char **out_clean_lit, int *out_wrapped,
    int *out_is_str_init) {
  size_t lo = s;
  size_t hi = e_excl;
  size_t elems = 0;
  size_t k;
  int saw_str = 0;
  struct c_low_strbuf_t lit_sb;
  cdd_c_error_t rc;

  *out_unesc_len = 0;
  *out_clean_lit = NULL;
  *out_wrapped = 0;
  *out_is_str_init = 0;

  rc = c_low_next_nz(toks, lo, hi, &lo);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_prev_nz(toks, hi, &hi);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (lo + 1 < hi && toks[lo].kind == CDD_TOKEN_LBRACE) {
    int is_ch = 0;
    rc = c_low_is_char_base_type(bty_nonconst, &is_ch);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_ch)
      return CDD_C_SUCCESS;
    *out_wrapped = 1;
    rc = c_low_next_nz(toks, lo + 1, hi - 1, &lo);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_prev_nz(toks, hi - 1, &hi);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (lo < hi && toks[hi - 1].kind == CDD_TOKEN_COMMA) {
      rc = c_low_prev_nz(toks, hi - 1, &hi);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  while (lo < hi && toks[lo].kind == CDD_TOKEN_LPAREN &&
         toks[hi - 1].kind == CDD_TOKEN_RPAREN) {
    size_t m_rp = 0;
    rc = c_low_find_matching_delim(toks, lo, hi, &m_rp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (m_rp != hi - 1)
      break;
    *out_wrapped = 1;
    rc = c_low_next_nz(toks, lo + 1, hi - 1, &lo);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_prev_nz(toks, hi - 1, &hi);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  if (lo >= hi)
    return CDD_C_SUCCESS;

  memset(&lit_sb, 0, sizeof(lit_sb));
  for (k = lo; k < hi; k++) {
    int had_pfx = 0;
    const char *raw;
    size_t rlen;
    size_t p;
    size_t end_q;
    if (toks[k].length == 0)
      continue;
    if (toks[k].kind == CDD_TOKEN_IDENTIFIER && k + 1 < hi &&
        toks[k + 1].kind == CDD_TOKEN_STRING &&
        toks[k].offset + toks[k].length == toks[k + 1].offset &&
        ((toks[k].length == 1 &&
          (toks[k].start[0] == 'L' || toks[k].start[0] == 'u' ||
           toks[k].start[0] == 'U')) ||
         (toks[k].length == 2 && memcmp(toks[k].start, "u8", 2) == 0))) {
      if (saw_str) {
        rc = c_low_sb_append(&lit_sb, " ");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&lit_sb));
        }
      }
      rc = c_low_sb_append_len(&lit_sb, (const char *)toks[k].start,
                               toks[k].length);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&lit_sb));
      }
      had_pfx = 1;
      k++;
    }
    if (toks[k].kind != CDD_TOKEN_STRING) {
      return c_low_sb_free(&lit_sb);
    }
    if (!had_pfx && saw_str) {
      rc = c_low_sb_append(&lit_sb, " ");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&lit_sb));
      }
    }
    raw = (const char *)toks[k].start;
    rlen = toks[k].length;
    rc = c_low_sb_append_len(&lit_sb, raw, rlen);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&lit_sb));
    }
    p = 1;
    end_q = rlen - 1;
    while (p < end_q) {
      if (raw[p] != '\\') {
        elems++;
        p++;
      } else {
        p++;
        if (raw[p] == '\n') {
          p++;
        } else if (raw[p] == '\r') {
          p++;
          if (p < end_q && raw[p] == '\n')
            p++;
        } else if (raw[p] >= '0' && raw[p] <= '7') {
          int oc = 0;
          while (oc < 3 && p < end_q && raw[p] >= '0' && raw[p] <= '7') {
            p++;
            oc++;
          }
          elems++;
        } else if (raw[p] == 'x') {
          p++;
          while (p < end_q && isxdigit((unsigned char)raw[p]))
            p++;
          elems++;
        } else if (raw[p] == 'u' || raw[p] == 'U') {
          int max_h = (raw[p] == 'U') ? 8 : 4;
          int hc = 0;
          p++;
          while (hc < max_h && p < end_q && isxdigit((unsigned char)raw[p])) {
            p++;
            hc++;
          }
          elems++;
        } else {
          p++;
          elems++;
        }
      }
    }
    saw_str = 1;
  }

  *out_unesc_len = elems + 1;
  *out_clean_lit = lit_sb.data;
  *out_is_str_init = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Heap-allocated scratch tables for `c_lower_mixed_decls_and_for` so
 * Windows 1 MB PE stacks (including MSVC `/Od /RTCs`) never overflow.
 */
struct c_low_mix_scratch_t {
  struct c_low_pp_frame_t for_pp_stack[CDD_PP_STACK_CAP]; /**< `for` PP stack */
  struct c_low_for_var_t blk_vars[CDD_FOR_BLK_DEPTH]
                                 [CDD_FOR_BLK_VARS]; /**< Hoisted `for` vars */
  struct c_low_pp_emit_t g_em; /**< Guarded `for` declaration emitter */
  struct c_low_pp_frame_t pp_stack[CDD_PP_STACK_CAP]; /**< Block PP stack */
  struct c_low_pp_emit_t hty_em;  /**< Hoisted typedef/struct PP emitter */
  struct c_low_pp_emit_t hall_em; /**< Hoisted variable PP emitter */
};

/**
 * @brief Hoists C99 `for (T i = 0; ...)` loop declarations and mid-block mixed
 * declarations & code to the top of their enclosing `{ ... }` block.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_lower_mixed_decls_and_for(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  size_t blk_stack[CDD_FOR_BLK_DEPTH];
  int blk_base_pp[CDD_FOR_BLK_DEPTH];
  struct c_low_alt_pair_t alt_pairs[16];
  size_t num_alt_pairs = 0;
  int pp_save_d[16];
  struct c_low_mix_scratch_t *ms = NULL;
  struct c_low_pp_frame_t *for_pp_stack;
  unsigned int for_next_gid = 0;
  int pp_d = 0;
  size_t next_alt_lb = 0;
  struct c_low_for_var_t(*blk_vars)[CDD_FOR_BLK_VARS];
  size_t blk_var_cnt[CDD_FOR_BLK_DEPTH];
  int depth = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  memset(blk_base_pp, 0, sizeof(blk_base_pp));
  memset(alt_pairs, 0, sizeof(alt_pairs));
  memset(blk_var_cnt, 0, sizeof(blk_var_cnt));

  rc = gnu_malloc(sizeof(*ms), (void **)&ms);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memset(ms, 0, sizeof(*ms));
  for_pp_stack = ms->for_pp_stack;
  blk_vars = ms->blk_vars;

  rc = c_low_collect_tu_macros_ctx(ctx, tree->base_tokens->tokens,
                                   tree->base_tokens->size,
                                   &ctx->tu_macro_store);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(ms);
    return rc;
  }
  ctx->active_tu_macros = &ctx->tu_macro_store;
  ctx->active_local_macros = NULL;

  /* Pass 1: Hoist `for (T i = init, j = init2; ...)` loop declarations */
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    int eq_for = 0;
    int t_is_pp = 0;
    if (t->length == 0)
      continue;
    rc = c_low_is_pp_tok(t, &t_is_pp);
    if (rc != CDD_C_SUCCESS)
      goto out_cleanup;
    if (t_is_pp) {
      if (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
          t->kind == CDD_TOKEN_PREPROC_IFNDEF) {
        pp_save_d[pp_d & 15] = depth;
      } else if (t->kind == CDD_TOKEN_PREPROC_ELSE ||
                 t->kind == CDD_TOKEN_PREPROC_ELIF) {
        if (pp_d > 0 && depth > pp_save_d[(pp_d - 1) & 15]) {
          int base_d = pp_save_d[(pp_d - 1) & 15];
          next_alt_lb = blk_stack[(size_t)base_d % CDD_FOR_BLK_DEPTH];
          depth = base_d;
        }
      } else if (t->kind == CDD_TOKEN_PREPROC_ENDIF) {
        next_alt_lb = 0;
      }
      rc = c_low_step_pp_stack(t, i, for_pp_stack, &pp_d, &for_next_gid, NULL);
      if (rc != CDD_C_SUCCESS)
        goto out_cleanup;
      continue;
    }
    if (t->kind == CDD_TOKEN_LBRACE) {
      if (i > 0 && tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_STRING)
        continue;
      if (depth < CDD_FOR_BLK_DEPTH) {
        blk_stack[depth] = i;
        blk_base_pp[depth] = pp_d;
        blk_var_cnt[depth] = 0;
        if (next_alt_lb > 0) {
          alt_pairs[num_alt_pairs & 15].lb_else = i;
          alt_pairs[num_alt_pairs & 15].lb_if = next_alt_lb;
          num_alt_pairs++;
        }
      }
      next_alt_lb = 0;
      depth++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (depth > 0)
        depth--;
      continue;
    }
    if (depth == 0 || depth > CDD_FOR_BLK_DEPTH)
      continue;

    rc = c_low_tok_eq(t, "for", &eq_for);
    if (rc != CDD_C_SUCCESS)
      goto out_cleanup;
    if (eq_for && i + 3 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      size_t init_s = 0;
      size_t rp_for = 0;
      size_t semi;
      int is_ty = 0;
      rc = c_low_next_nz(tree->base_tokens->tokens, i + 2,
                         tree->base_tokens->size, &init_s);
      if (rc != CDD_C_SUCCESS)
        goto out_cleanup;
      rc = c_low_find_matching_delim(tree->base_tokens->tokens, i + 1,
                                     tree->base_tokens->size, &rp_for);
      if (rc != CDD_C_SUCCESS)
        goto out_cleanup;
      semi = init_s;
      while (semi < rp_for &&
             tree->base_tokens->tokens[semi].kind != CDD_TOKEN_SEMICOLON)
        semi++;
      if (semi >= rp_for || rp_for >= tree->base_tokens->size)
        continue;
      ctx->active_tok_idx = init_s;
      rc = c_low_tok_is_type_starter(ctx, &tree->base_tokens->tokens[init_s],
                                     &is_ty);
      if (rc != CDD_C_SUCCESS)
        goto out_cleanup;
      if (!is_ty) {
        rc = c_low_is_syntactic_decl_head(ctx, tree->base_tokens->tokens,
                                          init_s, semi + 1, &is_ty);
        if (rc != CDD_C_SUCCESS)
          goto out_cleanup;
      }
      if (is_ty) {
        size_t spec_e = init_s;
        char *base_ty_ptr = NULL;
        char *base_ty_nonconst = NULL;
        struct c_low_strbuf_t hoist_sb;
        struct c_low_strbuf_t asgn_sb;
        struct c_low_strbuf_t g_sb;
        int first_a = 1;
        int base_pp = blk_base_pp[depth - 1];
        size_t cur_pp_open = (pp_d > base_pp && base_pp < CDD_PP_STACK_CAP)
                                 ? for_pp_stack[base_pp].open_tok_idx
                                 : 0;
        int cur_pp_br = (pp_d > base_pp && base_pp < CDD_PP_STACK_CAP)
                            ? for_pp_stack[base_pp].branch_idx
                            : 0;

        memset(&hoist_sb, 0, sizeof(hoist_sb));
        memset(&asgn_sb, 0, sizeof(asgn_sb));
        memset(&g_sb, 0, sizeof(g_sb));

        /* Advance `spec_e` across all leading type specifiers */
        rc = c_low_next_nz(tree->base_tokens->tokens, init_s, semi, &spec_e);
        if (rc != CDD_C_SUCCESS)
          goto out_cleanup;
        while (spec_e < semi) {
          int prev_tag = 0;
          if (spec_e > init_s) {
            rc = c_low_is_tag_kw(&tree->base_tokens->tokens[spec_e - 1],
                                 &prev_tag);
            if (rc != CDD_C_SUCCESS)
              goto out_cleanup;
          }
          if (!prev_tag) {
            int st_m = 0;
            rc = c_low_tok_is_type_starter(
                ctx, &tree->base_tokens->tokens[spec_e], &st_m);
            if (rc != CDD_C_SUCCESS)
              goto out_cleanup;
            if (!st_m && spec_e + 1 < semi) {
              int sp_id = 0;
              rc = c_low_is_ident_tok(&tree->base_tokens->tokens[spec_e],
                                      &sp_id);
              if (rc != CDD_C_SUCCESS)
                goto out_cleanup;
              if (sp_id) {
                if (tree->base_tokens->tokens[spec_e + 1].kind ==
                    CDD_TOKEN_STAR) {
                  st_m = 1;
                } else {
                  rc = c_low_is_ident_tok(
                      &tree->base_tokens->tokens[spec_e + 1], &st_m);
                  if (rc != CDD_C_SUCCESS)
                    goto out_cleanup;
                }
              }
            }
            if (!st_m)
              break;
            if (spec_e + 1 < semi &&
                (tree->base_tokens->tokens[spec_e + 1].kind ==
                     CDD_TOKEN_ASSIGN ||
                 tree->base_tokens->tokens[spec_e + 1].kind ==
                     CDD_TOKEN_COMMA)) {
              break;
            }
          }
          rc = c_low_next_nz(tree->base_tokens->tokens, spec_e + 1, semi,
                             &spec_e);
          if (rc != CDD_C_SUCCESS)
            goto out_cleanup;
        }
        if (spec_e >= semi)
          continue;

        rc = c_low_format_hoisted_decl_slice(tree->base_tokens->tokens, init_s,
                                             spec_e, NULL, 0, 0, 0, (size_t)-1,
                                             0, &base_ty_ptr);
        if (rc != CDD_C_SUCCESS)
          goto out_cleanup;
        rc = c_low_format_hoisted_decl_slice(tree->base_tokens->tokens, init_s,
                                             spec_e, NULL, 1, 0, 0, (size_t)-1,
                                             0, &base_ty_nonconst);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(base_ty_ptr);
          goto out_cleanup;
        }

        /* Parse comma-separated declarators `[*]* [const] name [= expr]` */
        {
          size_t ds = spec_e;
          while (ds < semi) {
            size_t de = ds;
            int dpd = 0;
            size_t eq_k = 0;
            size_t nm_k = 0;
            int found_nm = 0;
            char stars[16];
            size_t st_l = 0;
            size_t k;

            while (de < semi) {
              if (tree->base_tokens->tokens[de].kind == CDD_TOKEN_LPAREN ||
                  tree->base_tokens->tokens[de].kind == CDD_TOKEN_LBRACKET)
                dpd++;
              else if (tree->base_tokens->tokens[de].kind == CDD_TOKEN_RPAREN ||
                       tree->base_tokens->tokens[de].kind == CDD_TOKEN_RBRACKET)
                dpd--;
              else if (dpd == 0 &&
                       tree->base_tokens->tokens[de].kind == CDD_TOKEN_COMMA)
                break;
              else if (dpd == 0 && eq_k == 0 &&
                       tree->base_tokens->tokens[de].kind == CDD_TOKEN_ASSIGN)
                eq_k = de;
              de++;
            }
            for (k = ds; k < (eq_k ? eq_k : de); k++) {
              if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_STAR &&
                  st_l + 1 < sizeof(stars)) {
                stars[st_l++] = '*';
              } else {
                int k_id = 0;
                rc = c_low_is_ident_tok(&tree->base_tokens->tokens[k], &k_id);
                if (rc != CDD_C_SUCCESS)
                  goto for_cleanup;
                if (k_id) {
                  int k_cvr = 0;
                  rc = c_low_is_cvr_qual_tok(&tree->base_tokens->tokens[k],
                                             &k_cvr);
                  if (rc != CDD_C_SUCCESS)
                    goto for_cleanup;
                  if (!k_cvr) {
                    nm_k = k;
                    found_nm = 1;
                  }
                }
              }
            }
            stars[st_l] = '\0';
            if (found_nm && tree->base_tokens->tokens[nm_k].length < 56) {
              char orig_nm[64];
              char eff_nm[96];
              size_t vi;
              int collide = 0;
              size_t body_end = rp_for + 1;
              size_t rk;
              const char *use_bty =
                  (st_l == 0 && eq_k > 0) ? base_ty_nonconst : base_ty_ptr;

              memcpy(orig_nm, tree->base_tokens->tokens[nm_k].start,
                     tree->base_tokens->tokens[nm_k].length);
              orig_nm[tree->base_tokens->tokens[nm_k].length] = '\0';
              for (vi = 0; vi < blk_var_cnt[depth - 1]; vi++) {
                const struct c_low_for_var_t *fv = &blk_vars[depth - 1][vi];
                if (strcmp(fv->name, orig_nm) == 0) {
                  if (cur_pp_open != 0 && fv->pp_open_tok == cur_pp_open &&
                      fv->pp_branch != cur_pp_br) {
                    continue;
                  }
                  collide = 1;
                  break;
                }
              }

              rc = c_low_find_stmt_end(tree->base_tokens->tokens, rp_for + 1,
                                       tree->base_tokens->size, &body_end);
              if (rc != CDD_C_SUCCESS)
                goto for_cleanup;

              if (!collide) {
                size_t blk_lb = blk_stack[depth - 1];
                size_t blk_rb = 0;
                size_t scan_s = blk_lb + 1;
                size_t ck;
                size_t ck_open_tok[16];
                int ck_br[16];
                int ck_d = 0;
                memset(ck_open_tok, 0, sizeof(ck_open_tok));
                memset(ck_br, 0, sizeof(ck_br));
                rc = c_low_find_matching_rbrace(tree->base_tokens->tokens,
                                                blk_lb, tree->base_tokens->size,
                                                &blk_rb);
                if (rc != CDD_C_SUCCESS)
                  goto for_cleanup;
                if (blk_lb > 0 && tree->base_tokens->tokens[blk_lb - 1].kind ==
                                      CDD_TOKEN_RPAREN) {
                  size_t pk = blk_lb - 1;
                  int ppd = 1;
                  while (pk > 0 && ppd > 0) {
                    pk--;
                    if (tree->base_tokens->tokens[pk].kind == CDD_TOKEN_RPAREN)
                      ppd++;
                    else if (tree->base_tokens->tokens[pk].kind ==
                             CDD_TOKEN_LPAREN)
                      ppd--;
                  }
                  scan_s = pk + 1;
                }
                for (ck = scan_s; ck < blk_rb; ck++) {
                  const cdd_token_t *ctk;
                  int eq_f = 0;
                  int ctk_id = 0;
                  int ctk_pp = 0;
                  if (ck == blk_lb || tree->base_tokens->tokens[ck].length == 0)
                    continue;
                  ctk = &tree->base_tokens->tokens[ck];
                  rc = c_low_is_pp_tok(ctk, &ctk_pp);
                  if (rc != CDD_C_SUCCESS)
                    goto for_cleanup;
                  if (ctk_pp) {
                    if (ctk->kind == CDD_TOKEN_PREPROC_IFDEF ||
                        ctk->kind == CDD_TOKEN_PREPROC_IFNDEF) {
                      ck_open_tok[ck_d & 15] = ck;
                      ck_br[ck_d & 15] = 0;
                      ck_d++;
                    } else if (ctk->kind == CDD_TOKEN_PREPROC_ELIF ||
                               ctk->kind == CDD_TOKEN_PREPROC_ELSE) {
                      if (ck_d > 0)
                        ck_br[(ck_d - 1) & 15]++;
                    } else if (ctk->kind == CDD_TOKEN_PREPROC_ENDIF &&
                               ck_d > 0) {
                      ck_d--;
                    }
                    continue;
                  }
                  if (cur_pp_open != 0 && ck_d > 0 &&
                      ck_open_tok[0] == cur_pp_open && ck_br[0] != cur_pp_br) {
                    continue;
                  }
                  if (ck == i) {
                    ck = body_end - 1;
                    continue;
                  }
                  rc = c_low_tok_eq(ctk, "for", &eq_f);
                  if (rc != CDD_C_SUCCESS)
                    goto for_cleanup;
                  if (eq_f && ck + 2 < blk_rb &&
                      tree->base_tokens->tokens[ck + 1].kind ==
                          CDD_TOKEN_LPAREN) {
                    size_t sib_end = ck + 1;
                    rc = c_low_find_stmt_end(tree->base_tokens->tokens, ck,
                                             blk_rb, &sib_end);
                    if (rc != CDD_C_SUCCESS)
                      goto for_cleanup;
                    ck = sib_end - 1;
                    continue;
                  }
                  rc = c_low_is_ident_tok(ctk, &ctk_id);
                  if (rc != CDD_C_SUCCESS)
                    goto for_cleanup;
                  if (ctk_id) {
                    int eq_on = 0;
                    rc = c_low_tok_eq(ctk, orig_nm, &eq_on);
                    if (rc != CDD_C_SUCCESS)
                      goto for_cleanup;
                    if (eq_on &&
                        tree->base_tokens->tokens[ck - 1].kind !=
                            CDD_TOKEN_DOT &&
                        tree->base_tokens->tokens[ck - 1].kind !=
                            CDD_TOKEN_ARROW) {
                      collide = 1;
                      break;
                    }
                  }
                }
              }

              if (collide) {
                CDD_SNPRINTF(eff_nm, sizeof(eff_nm), "__cdd_for_%s_%d", orig_nm,
                             ++ctx->for_idx);
                for (rk = de + 1; rk < body_end; rk++) {
                  cdd_token_t *rtk = &tree->base_tokens->tokens[rk];
                  int eq_rf = 0;
                  int rtk_id = 0;
                  if (rk > rp_for) {
                    rc = c_low_tok_eq(rtk, "for", &eq_rf);
                    if (rc != CDD_C_SUCCESS)
                      goto for_cleanup;
                  }
                  if (eq_rf && tree->base_tokens->tokens[rk + 1].kind ==
                                   CDD_TOKEN_LPAREN) {
                    size_t isemi = rk + 2;
                    int redecl = 0;
                    int in_ty = 0;
                    while (isemi < body_end &&
                           tree->base_tokens->tokens[isemi].kind !=
                               CDD_TOKEN_SEMICOLON)
                      isemi++;
                    ctx->active_tok_idx = rk + 2;
                    rc = c_low_tok_is_type_starter(
                        ctx, &tree->base_tokens->tokens[rk + 2], &in_ty);
                    if (rc != CDD_C_SUCCESS)
                      goto for_cleanup;
                    if (!in_ty && isemi < body_end) {
                      rc = c_low_is_syntactic_decl_head(
                          ctx, tree->base_tokens->tokens, rk + 2, isemi + 1,
                          &in_ty);
                      if (rc != CDD_C_SUCCESS)
                        goto for_cleanup;
                    }
                    if (in_ty && isemi < body_end) {
                      size_t sk2;
                      for (sk2 = rk + 2; sk2 < isemi; sk2++) {
                        int eq_sk = 0;
                        rc = c_low_tok_eq(&tree->base_tokens->tokens[sk2],
                                          orig_nm, &eq_sk);
                        if (rc != CDD_C_SUCCESS)
                          goto for_cleanup;
                        if (eq_sk && (tree->base_tokens->tokens[sk2 + 1].kind ==
                                          CDD_TOKEN_ASSIGN ||
                                      tree->base_tokens->tokens[sk2 + 1].kind ==
                                          CDD_TOKEN_COMMA ||
                                      tree->base_tokens->tokens[sk2 + 1].kind ==
                                          CDD_TOKEN_SEMICOLON)) {
                          redecl = 1;
                          break;
                        }
                      }
                    }
                    if (redecl) {
                      size_t inner_end = rk + 1;
                      rc = c_low_find_stmt_end(tree->base_tokens->tokens, rk,
                                               body_end, &inner_end);
                      if (rc != CDD_C_SUCCESS)
                        goto for_cleanup;
                      rk = inner_end - 1;
                      continue;
                    }
                  }
                  rc = c_low_is_ident_tok(rtk, &rtk_id);
                  if (rc != CDD_C_SUCCESS)
                    goto for_cleanup;
                  if (rtk_id) {
                    int eq_rn = 0;
                    rc = c_low_tok_eq(rtk, orig_nm, &eq_rn);
                    if (rc != CDD_C_SUCCESS)
                      goto for_cleanup;
                    if (eq_rn && !(tree->base_tokens->tokens[rk - 1].kind ==
                                       CDD_TOKEN_DOT ||
                                   tree->base_tokens->tokens[rk - 1].kind ==
                                       CDD_TOKEN_ARROW)) {
                      const char *pr = NULL;
                      rc = cdd_pool_string_safe(tree, eff_nm, &pr);
                      if (rc != CDD_C_SUCCESS)
                        goto for_cleanup;
                      rc = replace_token_with_text(
                          tree, rtk, CDD_TOKEN_IDENTIFIER, pr, strlen(pr));
                      if (rc != CDD_C_SUCCESS)
                        goto for_cleanup;
                    }
                  }
                }
              } else {
                CDD_SNPRINTF(eff_nm, sizeof(eff_nm), "%s", orig_nm);
                if (blk_var_cnt[depth - 1] < CDD_FOR_BLK_VARS) {
                  struct c_low_for_var_t *dst_fv =
                      &blk_vars[depth - 1][blk_var_cnt[depth - 1]++];
                  CDD_SNPRINTF(dst_fv->name, CDD_FOR_VAR_NAME_CAP, "%s",
                               orig_nm);
                  dst_fv->pp_open_tok = cur_pp_open;
                  dst_fv->pp_branch = cur_pp_br;
                }
              }

              rc = c_low_sb_append_n(&hoist_sb, 6, " ", use_bty, " ", stars,
                                     eff_nm, ";");
              if (rc != CDD_C_SUCCESS)
                goto for_cleanup;
              if (eq_k > 0 && eq_k + 1 < de) {
                char *rhs_b = NULL;
                rc = c_low_slice_text_dup(tree->base_tokens->tokens, eq_k + 1,
                                          de, &rhs_b);
                if (rc != CDD_C_SUCCESS)
                  goto for_cleanup;
                rc = c_low_sb_append_n(&asgn_sb, 4, first_a ? "" : ", ", eff_nm,
                                       " = ", rhs_b);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(rhs_b);
                  goto for_cleanup;
                }
                C_CDD_FREE(rhs_b);
                first_a = 0;
              }
            }
            ds = (de < semi) ? (de + 1) : de;
          }
        }

        if (hoist_sb.len > 0) {
          if (pp_d > base_pp && base_pp < CDD_PP_STACK_CAP) {
            memset(&ms->g_em, 0, sizeof(ms->g_em));
            rc = c_low_emit_pp_decl(&g_sb, &ms->g_em, &for_pp_stack[base_pp],
                                    pp_d - base_pp, hoist_sb.data);
            if (rc != CDD_C_SUCCESS)
              goto for_cleanup;
            rc = c_low_flush_pp_emit(&g_sb, &ms->g_em);
            if (rc != CDD_C_SUCCESS)
              goto for_cleanup;
            rc = c_low_insert_hoisted_group(tree, alt_pairs, num_alt_pairs,
                                            blk_stack[depth - 1], g_sb.data);
            if (rc != CDD_C_SUCCESS)
              goto for_cleanup;
          } else {
            rc =
                c_low_insert_hoisted_group(tree, alt_pairs, num_alt_pairs,
                                           blk_stack[depth - 1], hoist_sb.data);
            if (rc != CDD_C_SUCCESS)
              goto for_cleanup;
          }
          rc = c_low_replace_span(tree, init_s, semi - 1,
                                  asgn_sb.data ? asgn_sb.data : "");
          if (rc != CDD_C_SUCCESS)
            goto for_cleanup;
        }
      for_cleanup:
        C_CDD_FREE(base_ty_ptr);
        C_CDD_FREE(base_ty_nonconst);
        rc = cdd_c_keep_err(
            rc, cdd_c_keep_err(c_low_sb_free(&g_sb),
                               cdd_c_keep_err(c_low_sb_free(&hoist_sb),
                                              c_low_sb_free(&asgn_sb))));
        if (rc != CDD_C_SUCCESS)
          goto out_cleanup;
      }
    }
  }

  /* Pass 2: Hoist mid-block variable declarations inside `{ ... }` blocks */
  {
    size_t bi;
    size_t alt_cap = num_alt_pairs < 16 ? num_alt_pairs : 16;
    for (bi = 0; bi < tree->base_tokens->size; bi++) {
      if (tree->base_tokens->tokens[bi].length > 0 &&
          tree->base_tokens->tokens[bi].kind == CDD_TOKEN_LBRACE && bi > 0) {
        enum cdd_token_kind_t prev_k = tree->base_tokens->tokens[bi - 1].kind;
        size_t br_end = 0;
        size_t grp_lbs[16];
        size_t grp_cnt = 1;
        size_t grp_idx = 0;
        int any_hdr_exec = 0;
        int split_hdr_closed = 0;
        int is_cont_brace = 0;
        size_t ap;
        size_t cur;
        int pp_depth = 0;
        unsigned int next_pp_gid = 0;
        struct c_low_pp_frame_t *pp_stack = ms->pp_stack;
        int after_label = 0;
        int seen_exec = (memchr(tree->base_tokens->tokens[bi].start, '=',
                                tree->base_tokens->tokens[bi].length) != NULL)
                            ? 1
                            : 0;
        struct c_low_strbuf_t hty_sb;
        struct c_low_strbuf_t hall_sb;
        struct c_low_strbuf_t tmp_d;

        for (ap = 0; ap < alt_cap; ap++) {
          if (alt_pairs[ap].lb_else == bi) {
            is_cont_brace = 1;
            break;
          }
        }
        if (is_cont_brace)
          continue;

        if (prev_k == CDD_TOKEN_ASSIGN || prev_k == CDD_TOKEN_COMMA ||
            prev_k == CDD_TOKEN_STRING)
          continue;
        if (prev_k == CDD_TOKEN_RPAREN) {
          size_t rb_cl = 0;
          rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, bi,
                                          tree->base_tokens->size, &rb_cl);
          if (rc != CDD_C_SUCCESS)
            goto out_cleanup;
          if (rb_cl < tree->base_tokens->size) {
            size_t ck_cl;
            int bd_cl = 1;
            int has_semi_cl = 0;
            size_t nx_cl = 0;
            for (ck_cl = bi + 1; ck_cl < rb_cl; ck_cl++) {
              if (tree->base_tokens->tokens[ck_cl].kind == CDD_TOKEN_LBRACE)
                bd_cl++;
              else if (tree->base_tokens->tokens[ck_cl].kind ==
                       CDD_TOKEN_RBRACE)
                bd_cl--;
              else if (bd_cl == 1 && tree->base_tokens->tokens[ck_cl].kind ==
                                         CDD_TOKEN_SEMICOLON) {
                has_semi_cl = 1;
                break;
              }
            }
            rc = c_low_next_nz(tree->base_tokens->tokens, rb_cl + 1,
                               tree->base_tokens->size, &nx_cl);
            if (rc != CDD_C_SUCCESS)
              goto out_cleanup;
            if (!has_semi_cl && nx_cl < tree->base_tokens->size &&
                (tree->base_tokens->tokens[nx_cl].kind == CDD_TOKEN_SEMICOLON ||
                 tree->base_tokens->tokens[nx_cl].kind == CDD_TOKEN_COMMA ||
                 tree->base_tokens->tokens[nx_cl].kind == CDD_TOKEN_DOT ||
                 tree->base_tokens->tokens[nx_cl].kind == CDD_TOKEN_ARROW)) {
              continue;
            }
          }
        }
        if (prev_k == CDD_TOKEN_IDENTIFIER ||
            prev_k == CDD_TOKEN_KEYWORD_STRUCT) {
          int is_agg = 0;
          rc = c_low_tok_is_agg_kw(&tree->base_tokens->tokens[bi - 1], &is_agg);
          if (rc != CDD_C_SUCCESS)
            goto out_cleanup;
          if (!is_agg && bi >= 2) {
            rc = c_low_tok_is_agg_kw(&tree->base_tokens->tokens[bi - 2],
                                     &is_agg);
            if (rc != CDD_C_SUCCESS)
              goto out_cleanup;
          }
          if (is_agg)
            continue;
        }

        rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, bi,
                                        tree->base_tokens->size, &br_end);
        if (rc != CDD_C_SUCCESS)
          goto out_cleanup;
        if (br_end >= tree->base_tokens->size || br_end <= bi + 1)
          continue;

        grp_lbs[0] = bi;
        for (ap = 0; ap < alt_cap; ap++) {
          size_t cand = alt_pairs[ap].lb_else;
          size_t c_root = 0;
          rc = c_low_alt_root_lb(alt_pairs, alt_cap, cand, &c_root);
          if (rc != CDD_C_SUCCESS)
            goto out_cleanup;
          if (c_root == bi)
            grp_lbs[grp_cnt++] = cand;
        }

        memset(ms->pp_stack, 0, sizeof(ms->pp_stack));
        memset(&ms->hty_em, 0, sizeof(ms->hty_em));
        memset(&ms->hall_em, 0, sizeof(ms->hall_em));
        memset(&hty_sb, 0, sizeof(hty_sb));
        memset(&hall_sb, 0, sizeof(hall_sb));
        memset(&tmp_d, 0, sizeof(tmp_d));
        memset(&ctx->local_macro_store, 0, sizeof(ctx->local_macro_store));
        ctx->active_local_macros = &ctx->local_macro_store;
        cur = bi + 1;
        while (cur < br_end) {
          /* Skip empty wiped tokens and standalone preprocessor directives,
             maintaining per-block conditional frames and mid-block `#define` /
             `#undef` tables. */
          while (cur < br_end) {
            if (tree->base_tokens->tokens[cur].length > 0) {
              int cur_pp = 0;
              enum cdd_token_kind_t pk = tree->base_tokens->tokens[cur].kind;
              rc = c_low_is_pp_tok(&tree->base_tokens->tokens[cur], &cur_pp);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;
              if (!cur_pp)
                break;
              if (pp_depth == 0 && !split_hdr_closed && grp_cnt > 1) {
                if (pk == CDD_TOKEN_PREPROC_ELIF ||
                    pk == CDD_TOKEN_PREPROC_ELSE) {
                  size_t nxt_lb;
                  if (seen_exec)
                    any_hdr_exec = 1;
                  grp_idx++;
                  nxt_lb = grp_lbs[grp_idx];
                  seen_exec =
                      (memchr(tree->base_tokens->tokens[nxt_lb].start, '=',
                              tree->base_tokens->tokens[nxt_lb].length) != NULL)
                          ? 1
                          : 0;
                  after_label = 0;
                  cur = nxt_lb + 1;
                  continue;
                }
                if (pk == CDD_TOKEN_PREPROC_ENDIF) {
                  split_hdr_closed = 1;
                  if (any_hdr_exec)
                    seen_exec = 1;
                  cur++;
                  continue;
                }
              }
              rc = c_low_step_pp_stack(&tree->base_tokens->tokens[cur], cur,
                                       pp_stack, &pp_depth, &next_pp_gid,
                                       &ctx->local_macro_store);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;
            }
            cur++;
          }
          if (cur >= br_end)
            break;

          /* Step past `default:`, `case <expr>:`, and `<ident>:` labels */
          {
            const cdd_token_t *lt = &tree->base_tokens->tokens[cur];
            int eq_def = 0;
            int eq_case = 0;
            rc = c_low_tok_eq(lt, "default", &eq_def);
            if (rc != CDD_C_SUCCESS)
              goto blk_cleanup;
            if (eq_def) {
              size_t nx_c = 0;
              rc = c_low_next_nz(tree->base_tokens->tokens, cur + 1, br_end,
                                 &nx_c);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;
              if (nx_c < br_end &&
                  tree->base_tokens->tokens[nx_c].kind == CDD_TOKEN_COLON) {
                seen_exec = 1;
                after_label = 1;
                cur = nx_c + 1;
                continue;
              }
            }
            rc = c_low_tok_eq(lt, "case", &eq_case);
            if (rc != CDD_C_SUCCESS)
              goto blk_cleanup;
            if (eq_case) {
              size_t ck_c = cur + 1;
              int cpd = 0;
              int qd = 0;
              while (ck_c < br_end) {
                enum cdd_token_kind_t ckk =
                    tree->base_tokens->tokens[ck_c].kind;
                if (ckk == CDD_TOKEN_LPAREN || ckk == CDD_TOKEN_LBRACKET)
                  cpd++;
                else if (ckk == CDD_TOKEN_RPAREN || ckk == CDD_TOKEN_RBRACKET) {
                  if (cpd > 0)
                    cpd--;
                } else if (cpd == 0 &&
                           tree->base_tokens->tokens[ck_c].length == 1 &&
                           tree->base_tokens->tokens[ck_c].start[0] == '?') {
                  qd++;
                } else if (cpd == 0 && ckk == CDD_TOKEN_COLON) {
                  if (qd > 0)
                    qd--;
                  else
                    break;
                }
                ck_c++;
              }
              if (ck_c < br_end) {
                rc = c_low_replay_pp_range(
                    tree->base_tokens->tokens, cur + 1, ck_c, pp_stack,
                    &pp_depth, &next_pp_gid, &ctx->local_macro_store);
                if (rc != CDD_C_SUCCESS)
                  goto blk_cleanup;
                seen_exec = 1;
                after_label = 1;
                cur = ck_c + 1;
                continue;
              }
            }
            {
              int lt_id = 0;
              rc = c_low_is_ident_tok(lt, &lt_id);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;
              if (lt_id) {
                size_t nx_l = 0;
                rc = c_low_next_nz(tree->base_tokens->tokens, cur + 1, br_end,
                                   &nx_l);
                if (rc != CDD_C_SUCCESS)
                  goto blk_cleanup;
                if (nx_l < br_end &&
                    tree->base_tokens->tokens[nx_l].kind == CDD_TOKEN_COLON) {
                  seen_exec = 1;
                  after_label = 1;
                  cur = nx_l + 1;
                  continue;
                }
              }
            }
          }

          if (tree->base_tokens->tokens[cur].kind == CDD_TOKEN_LBRACE) {
            size_t rb_sub = cur;
            size_t next_cur;
            rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, cur,
                                            br_end, &rb_sub);
            if (rc != CDD_C_SUCCESS)
              goto blk_cleanup;
            next_cur = rb_sub + 1;
            rc = c_low_replay_pp_range(tree->base_tokens->tokens, cur + 1,
                                       next_cur, pp_stack, &pp_depth,
                                       &next_pp_gid, &ctx->local_macro_store);
            if (rc != CDD_C_SUCCESS)
              goto blk_cleanup;
            seen_exec = 1;
            after_label = 0;
            cur = next_cur;
            continue;
          }

          {
            size_t st_s = cur;
            size_t st_e = cur;
            int spd = 0;
            int has_blk_stmt = 0;
            while (st_e < br_end) {
              enum cdd_token_kind_t sk = tree->base_tokens->tokens[st_e].kind;
              if (sk == CDD_TOKEN_LPAREN || sk == CDD_TOKEN_LBRACKET)
                spd++;
              else if (sk == CDD_TOKEN_RPAREN || sk == CDD_TOKEN_RBRACKET) {
                if (spd > 0)
                  spd--;
              } else if (spd == 0 && sk == CDD_TOKEN_LBRACE) {
                size_t p_eq = 0;
                rc = c_low_prev_nz(tree->base_tokens->tokens, st_e, &p_eq);
                if (rc != CDD_C_SUCCESS)
                  goto blk_cleanup;
                if (tree->base_tokens->tokens[p_eq - 1].kind ==
                    CDD_TOKEN_ASSIGN) {
                  rc = c_low_find_matching_rbrace(tree->base_tokens->tokens,
                                                  st_e, br_end, &st_e);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                } else if (tree->base_tokens->tokens[p_eq - 1].kind ==
                           CDD_TOKEN_RPAREN) {
                  size_t rb_cl2 = 0;
                  int is_cl_br = 0;
                  size_t nx_cl2 = 0;
                  rc = c_low_find_matching_rbrace(tree->base_tokens->tokens,
                                                  st_e, br_end, &rb_cl2);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  rc = c_low_next_nz(tree->base_tokens->tokens, rb_cl2 + 1,
                                     br_end, &nx_cl2);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  if (nx_cl2 < br_end &&
                      (tree->base_tokens->tokens[nx_cl2].kind ==
                           CDD_TOKEN_SEMICOLON ||
                       tree->base_tokens->tokens[nx_cl2].kind ==
                           CDD_TOKEN_COMMA ||
                       tree->base_tokens->tokens[nx_cl2].kind ==
                           CDD_TOKEN_DOT ||
                       tree->base_tokens->tokens[nx_cl2].kind ==
                           CDD_TOKEN_ARROW)) {
                    is_cl_br = 1;
                  }
                  if (is_cl_br) {
                    st_e = rb_cl2;
                  } else {
                    st_e = rb_cl2 + 1;
                    has_blk_stmt = 1;
                    break;
                  }
                } else {
                  const cdd_token_t *s0 = &tree->base_tokens->tokens[st_s];
                  int is_agg0 = 0;
                  int is_td0 = 0;
                  rc = c_low_tok_is_agg_kw(s0, &is_agg0);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  rc = c_low_tok_eq(s0, "typedef", &is_td0);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  rc = c_low_find_matching_rbrace(tree->base_tokens->tokens,
                                                  st_e, br_end, &st_e);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  st_e++;
                  if (!(is_agg0 || is_td0)) {
                    has_blk_stmt = 1;
                    break;
                  }
                  continue;
                }
              } else if (spd == 0 && sk == CDD_TOKEN_SEMICOLON) {
                break;
              }
              st_e++;
            }

            if (has_blk_stmt || st_e >= br_end) {
              size_t next_cur = has_blk_stmt ? st_e : (st_e + 1);
              if (next_cur > br_end)
                next_cur = br_end;
              rc = c_low_replay_pp_range(tree->base_tokens->tokens, st_s + 1,
                                         next_cur, pp_stack, &pp_depth,
                                         &next_pp_gid, &ctx->local_macro_store);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;
              seen_exec = 1;
              after_label = 0;
              cur = next_cur;
              continue;
            }

            {
              const cdd_token_t *ft = &tree->base_tokens->tokens[st_s];
              int is_decl = 0;
              int is_static_or_td = 0;
              int is_type_def = 0;
              int ft_is_agg = 0;
              ctx->active_tok_idx = st_s;
              rc = c_low_tok_is_agg_kw(ft, &ft_is_agg);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;

              if (ft->kind == CDD_TOKEN_IDENTIFIER &&
                  ((ft->length == 7 && memcmp(ft->start, "typedef", 7) == 0) ||
                   (ft->length == 6 && memcmp(ft->start, "static", 6) == 0) ||
                   (ft->length == 6 && memcmp(ft->start, "extern", 6) == 0))) {
                is_decl = 1;
                is_static_or_td = 1;
                if (ft->length == 7)
                  is_type_def = 1;
              } else if (ft_is_agg &&
                         tree->base_tokens->tokens[st_e - 1].kind ==
                             CDD_TOKEN_RBRACE &&
                         (tree->base_tokens->tokens[st_s + 1].kind ==
                              CDD_TOKEN_LBRACE ||
                          tree->base_tokens->tokens[st_s + 2].kind ==
                              CDD_TOKEN_LBRACE)) {
                is_decl = 1;
                is_static_or_td = 1;
                is_type_def = 1;
              } else {
                rc = c_low_tok_is_type_starter(ctx, ft, &is_decl);
                if (rc != CDD_C_SUCCESS)
                  goto blk_cleanup;
                if (!is_decl) {
                  rc = c_low_is_syntactic_decl_head(
                      ctx, tree->base_tokens->tokens, st_s, st_e + 1, &is_decl);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                }
              }

              if (is_decl && !is_static_or_td &&
                  !(ft->length >= 10 &&
                    memcmp(ft->start, "__declspec", 10) == 0) &&
                  !(ft->length == 8 && memcmp(ft->start, "_Alignas", 8) == 0)) {
                enum cdd_token_kind_t nk =
                    tree->base_tokens->tokens[st_s + 1].kind;
                if (nk == CDD_TOKEN_ASSIGN || nk == CDD_TOKEN_LPAREN ||
                    nk == CDD_TOKEN_SEMICOLON || nk == CDD_TOKEN_PLUS ||
                    nk == CDD_TOKEN_MINUS || nk == CDD_TOKEN_DOT ||
                    nk == CDD_TOKEN_ARROW || nk == CDD_TOKEN_COLON) {
                  is_decl = 0;
                }
              }

              if (!is_decl) {
                seen_exec = 1;
                after_label = 0;
              } else {
                int nonconst_c89_agg = 0;
                if (!seen_exec && !is_static_or_td) {
                  size_t ak;
                  int in_agg_b = 0;
                  for (ak = st_s; ak < st_e; ak++) {
                    if (ctx->is_iso_c89 &&
                        tree->base_tokens->tokens[ak].kind ==
                            CDD_TOKEN_ASSIGN &&
                        tree->base_tokens->tokens[ak + 1].kind ==
                            CDD_TOKEN_LBRACE) {
                      in_agg_b = 1;
                    } else if (in_agg_b &&
                               (tree->base_tokens->tokens[ak].kind ==
                                    CDD_TOKEN_DOT ||
                                tree->base_tokens->tokens[ak].kind ==
                                    CDD_TOKEN_ARROW)) {
                      nonconst_c89_agg = 1;
                      break;
                    }
                    if (ak + 2 < st_e &&
                        tree->base_tokens->tokens[ak].kind ==
                            CDD_TOKEN_RBRACKET &&
                        tree->base_tokens->tokens[ak + 1].kind ==
                            CDD_TOKEN_ASSIGN &&
                        tree->base_tokens->tokens[ak + 2].kind ==
                            CDD_TOKEN_LPAREN) {
                      size_t pend = ak + 2;
                      int ppd2 = 0;
                      size_t slen = 0;
                      char *clit = NULL;
                      int swrap = 0;
                      int sinit = 0;
                      while (pend < st_e) {
                        enum cdd_token_kind_t pk2 =
                            tree->base_tokens->tokens[pend].kind;
                        if (pk2 == CDD_TOKEN_LPAREN ||
                            pk2 == CDD_TOKEN_LBRACKET)
                          ppd2++;
                        else if (pk2 == CDD_TOKEN_RPAREN ||
                                 pk2 == CDD_TOKEN_RBRACKET)
                          ppd2--;
                        else if (ppd2 == 0 && pk2 == CDD_TOKEN_COMMA)
                          break;
                        pend++;
                      }
                      rc = c_low_parse_str_array_init(
                          tree->base_tokens->tokens, ak + 2, pend, "char",
                          &slen, &clit, &swrap, &sinit);
                      if (rc != CDD_C_SUCCESS)
                        goto blk_cleanup;
                      if (sinit) {
                        rc = c_low_replace_span(tree, ak + 2, pend - 1, clit);
                        if (rc != CDD_C_SUCCESS) {
                          C_CDD_FREE(clit);
                          goto blk_cleanup;
                        }
                        C_CDD_FREE(clit);
                      }
                    }
                  }
                }
                if (!seen_exec && !nonconst_c89_agg) {
                  rc = c_low_replay_pp_range(
                      tree->base_tokens->tokens, st_s + 1, st_e + 1, pp_stack,
                      &pp_depth, &next_pp_gid, &ctx->local_macro_store);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  cur = st_e + 1;
                  continue;
                }
                if (is_static_or_td) {
                  char *full_d = NULL;
                  struct c_low_strbuf_t *dst_sb =
                      is_type_def ? &hty_sb : &hall_sb;
                  struct c_low_pp_emit_t *dst_em =
                      is_type_def ? &ms->hty_em : &ms->hall_em;
                  const char *in_repl = after_label ? ";" : "";
                  rc = c_low_format_hoisted_decl_slice(
                      tree->base_tokens->tokens, st_s, st_e + 1,
                      &ctx->local_macro_store, 0, 0, 0, (size_t)-1, 0, &full_d);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  rc = c_low_sb_append_n(&tmp_d, 2, " ", full_d);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(full_d);
                    goto blk_cleanup;
                  }
                  C_CDD_FREE(full_d);
                  rc = c_low_emit_pp_decl(dst_sb, dst_em, pp_stack, pp_depth,
                                          tmp_d.data);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  rc = c_low_sb_free(&tmp_d);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  rc = c_low_replace_span(tree, st_s, st_e, in_repl);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  after_label = 0;
                } else {
                  /* Split `BaseType [*]* v1 [= e1], [*]* v2[N] [= e2];` */
                  size_t sp_e = st_s;
                  while (sp_e < st_e) {
                    int stm = 0;
                    if (tree->base_tokens->tokens[sp_e].length == 0) {
                      sp_e++;
                      continue;
                    }
                    if (sp_e > st_s) {
                      int prev_tag = 0;
                      rc = c_low_is_tag_kw(&tree->base_tokens->tokens[sp_e - 1],
                                           &prev_tag);
                      if (rc != CDD_C_SUCCESS)
                        goto blk_cleanup;
                      if (prev_tag) {
                        sp_e++;
                        continue;
                      }
                    }
                    rc = c_low_tok_is_type_starter(
                        ctx, &tree->base_tokens->tokens[sp_e], &stm);
                    if (rc != CDD_C_SUCCESS)
                      goto blk_cleanup;
                    if (!stm && sp_e + 1 < st_e) {
                      int sp_id = 0;
                      rc = c_low_is_ident_tok(&tree->base_tokens->tokens[sp_e],
                                              &sp_id);
                      if (rc != CDD_C_SUCCESS)
                        goto blk_cleanup;
                      if (sp_id) {
                        if (tree->base_tokens->tokens[sp_e + 1].kind ==
                            CDD_TOKEN_STAR) {
                          stm = 1;
                        } else {
                          rc = c_low_is_ident_tok(
                              &tree->base_tokens->tokens[sp_e + 1], &stm);
                          if (rc != CDD_C_SUCCESS)
                            goto blk_cleanup;
                        }
                      }
                    }
                    if (!stm)
                      break;
                    if (sp_e + 1 < st_e &&
                        tree->base_tokens->tokens[sp_e + 1].kind ==
                            CDD_TOKEN_LPAREN) {
                      int eq_ds = 0;
                      rc = c_low_tok_eq(&tree->base_tokens->tokens[sp_e],
                                        "__declspec", &eq_ds);
                      if (rc != CDD_C_SUCCESS)
                        goto blk_cleanup;
                      if (eq_ds) {
                        size_t md_ds = 0;
                        rc = c_low_find_matching_delim(
                            tree->base_tokens->tokens, sp_e + 1, st_e, &md_ds);
                        if (rc != CDD_C_SUCCESS)
                          goto blk_cleanup;
                        sp_e = md_ds + 1;
                        continue;
                      }
                    }
                    if (tree->base_tokens->tokens[sp_e + 1].kind ==
                            CDD_TOKEN_ASSIGN ||
                        tree->base_tokens->tokens[sp_e + 1].kind ==
                            CDD_TOKEN_COMMA ||
                        tree->base_tokens->tokens[sp_e + 1].kind ==
                            CDD_TOKEN_SEMICOLON ||
                        tree->base_tokens->tokens[sp_e + 1].start[0] == '[') {
                      break;
                    }
                    sp_e++;
                  }

                  if (sp_e > st_s && sp_e < st_e) {
                    size_t ds2 = sp_e;
                    int in_place_wiped = 0;
                    char *bty_orig = NULL;
                    char *bty_nonconst = NULL;
                    struct c_low_strbuf_t asgn_sb;
                    struct c_low_strbuf_t h_one;

                    memset(&asgn_sb, 0, sizeof(asgn_sb));
                    memset(&h_one, 0, sizeof(h_one));
                    rc = c_low_format_hoisted_decl_slice(
                        tree->base_tokens->tokens, st_s, sp_e,
                        &ctx->local_macro_store, 0, 0, 0, (size_t)-1, 0,
                        &bty_orig);
                    if (rc != CDD_C_SUCCESS)
                      goto decl_loop_fail;
                    rc = c_low_format_hoisted_decl_slice(
                        tree->base_tokens->tokens, st_s, sp_e,
                        &ctx->local_macro_store, 1, 0, 0, (size_t)-1, 0,
                        &bty_nonconst);
                    if (rc != CDD_C_SUCCESS)
                      goto decl_loop_fail;

                    while (ds2 < st_e) {
                      size_t de2 = ds2;
                      int dpd = 0;
                      size_t eq2 = 0;
                      size_t decl_end2;
                      size_t nm2 = 0;
                      int fnm2 = 0;
                      int has_star2 = 0;
                      size_t last_star2 = 0;
                      size_t first_lbr2 = (size_t)-1;
                      int is_unsized_arr = 0;
                      int has_second_lbr = 0;
                      int inferred_arr_n = 0;
                      int is_str_arr_init = 0;
                      size_t str_arr_len = 0;
                      char *str_clean_lit = NULL;
                      int str_wrapped = 0;
                      size_t strip_c_from = 0;
                      size_t strip_c_to = 0;
                      char *decl_part = NULL;
                      size_t k2;

                      while (de2 < st_e) {
                        if (tree->base_tokens->tokens[de2].kind ==
                                CDD_TOKEN_LPAREN ||
                            tree->base_tokens->tokens[de2].kind ==
                                CDD_TOKEN_LBRACE ||
                            tree->base_tokens->tokens[de2].kind ==
                                CDD_TOKEN_LBRACKET)
                          dpd++;
                        else if (tree->base_tokens->tokens[de2].kind ==
                                     CDD_TOKEN_RPAREN ||
                                 tree->base_tokens->tokens[de2].kind ==
                                     CDD_TOKEN_RBRACE ||
                                 tree->base_tokens->tokens[de2].kind ==
                                     CDD_TOKEN_RBRACKET)
                          dpd--;
                        else if (dpd == 0 &&
                                 tree->base_tokens->tokens[de2].kind ==
                                     CDD_TOKEN_COMMA)
                          break;
                        else if (dpd == 0 && eq2 == 0 &&
                                 tree->base_tokens->tokens[de2].kind ==
                                     CDD_TOKEN_ASSIGN)
                          eq2 = de2;
                        de2++;
                      }
                      decl_end2 = eq2 ? eq2 : de2;
                      for (k2 = ds2; k2 < decl_end2; k2++) {
                        const cdd_token_t *tk2 = &tree->base_tokens->tokens[k2];
                        if (tk2->length == 0)
                          continue;
                        if (tk2->start[0] == '[') {
                          size_t bk;
                          first_lbr2 = k2;
                          if (tree->base_tokens->tokens[k2 + 1].kind ==
                              CDD_TOKEN_RBRACKET) {
                            is_unsized_arr = 1;
                          }
                          for (bk = k2 + 1; bk < decl_end2; bk++) {
                            if (tree->base_tokens->tokens[bk].start[0] == '[') {
                              has_second_lbr = 1;
                              break;
                            }
                          }
                          break;
                        }
                        if (tk2->kind == CDD_TOKEN_STAR) {
                          has_star2 = 1;
                          last_star2 = k2;
                        } else {
                          int tk2_id = 0;
                          rc = c_low_is_ident_tok(tk2, &tk2_id);
                          if (rc != CDD_C_SUCCESS)
                            goto decl_loop_fail;
                          if (tk2_id) {
                            int tk2_cvr = 0;
                            rc = c_low_is_cvr_qual_tok(tk2, &tk2_cvr);
                            if (rc != CDD_C_SUCCESS)
                              goto decl_loop_fail;
                            if (!tk2_cvr) {
                              nm2 = k2;
                              fnm2 = 1;
                            }
                          }
                        }
                      }

                      if (first_lbr2 != (size_t)-1 && !has_second_lbr &&
                          !has_star2 && eq2 > 0 && eq2 + 1 < de2) {
                        rc = c_low_parse_str_array_init(
                            tree->base_tokens->tokens, eq2 + 1, de2,
                            bty_nonconst, &str_arr_len, &str_clean_lit,
                            &str_wrapped, &is_str_arr_init);
                        if (rc != CDD_C_SUCCESS)
                          goto decl_loop_fail;
                        if (is_str_arr_init && is_unsized_arr) {
                          inferred_arr_n = (int)str_arr_len;
                        }
                      }

                      /* Infer explicit `[N]` array bound for mid-block unsized
                         `arr[] = { ... }` declarations! */
                      if (is_unsized_arr && !is_str_arr_init && eq2 > 0 &&
                          tree->base_tokens->tokens[eq2 + 1].kind ==
                              CDD_TOKEN_LBRACE) {
                        size_t ck = eq2 + 2;
                        size_t rbk_nz = 0;
                        size_t rbk;
                        int cnt = 0;
                        rc = c_low_prev_nz(tree->base_tokens->tokens, de2,
                                           &rbk_nz);
                        if (rc != CDD_C_SUCCESS) {
                          C_CDD_FREE(str_clean_lit);
                          goto decl_loop_fail;
                        }
                        rbk = rbk_nz - 1;
                        while (ck < rbk) {
                          size_t ce = 0;
                          int is_sep = 0;
                          rc = c_low_is_init_sep_or_pp(
                              &tree->base_tokens->tokens[ck], &is_sep);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            goto decl_loop_fail;
                          }
                          if (is_sep) {
                            ck++;
                            continue;
                          }
                          rc = c_low_scan_init_item_end(
                              tree->base_tokens->tokens, ck, rbk, 1, &ce);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            goto decl_loop_fail;
                          }
                          cnt++;
                          rc = c_low_step_past_comma(tree->base_tokens->tokens,
                                                     ce, rbk, &ck);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            goto decl_loop_fail;
                          }
                        }
                        inferred_arr_n = (cnt > 0) ? cnt : 1;
                      }

                      if (eq2 > 0 && fnm2) {
                        strip_c_from = has_star2 ? (last_star2 + 1) : ds2;
                        strip_c_to = nm2;
                      }
                      rc = c_low_format_hoisted_decl_slice(
                          tree->base_tokens->tokens, ds2, decl_end2,
                          &ctx->local_macro_store, 0, strip_c_from, strip_c_to,
                          is_unsized_arr ? first_lbr2 : (size_t)-1,
                          inferred_arr_n, &decl_part);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(str_clean_lit);
                        goto decl_loop_fail;
                      }

                      if (decl_part[0] != '\0') {
                        const char *eff_bty =
                            (eq2 > 0 && !has_star2) ? bty_nonconst : bty_orig;
                        rc = c_low_sb_append_n(&h_one, 5, " ", eff_bty, " ",
                                               decl_part, ";");
                        if (rc != CDD_C_SUCCESS) {
                          C_CDD_FREE(str_clean_lit);
                          C_CDD_FREE(decl_part);
                          goto decl_loop_fail;
                        }
                        rc = c_low_emit_pp_decl(&hall_sb, &ms->hall_em,
                                                pp_stack, pp_depth, h_one.data);
                        if (rc != CDD_C_SUCCESS) {
                          C_CDD_FREE(str_clean_lit);
                          C_CDD_FREE(decl_part);
                          goto decl_loop_fail;
                        }
                        rc = c_low_sb_free(&h_one);
                        if (rc != CDD_C_SUCCESS) {
                          C_CDD_FREE(str_clean_lit);
                          C_CDD_FREE(decl_part);
                          goto decl_loop_fail;
                        }
                      }

                      if (eq2 > 0 && fnm2 && eq2 + 1 < de2) {
                        if (is_str_arr_init) {
                          char vnm[96];
                          int st_id = ++ctx->cl_idx;
                          char st_nm[48];
                          char k_nm[48];
                          CDD_SNPRINTF(st_nm, sizeof(st_nm), "__cdd_str_%d",
                                       st_id);
                          CDD_SNPRINTF(k_nm, sizeof(k_nm), "__cdd_k_%d", st_id);
                          rc = c_low_slice_text(tree->base_tokens->tokens, nm2,
                                                nm2 + 1, vnm, sizeof(vnm));
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          rc = c_low_sb_append_n(
                              &asgn_sb, 34, asgn_sb.len > 0 ? " " : "",
                              "{ static const ", bty_nonconst, " ", st_nm,
                              "[] = ", str_clean_lit, "; unsigned int ", k_nm,
                              "; for (", k_nm, " = 0; ", k_nm,
                              " < (unsigned int)(sizeof(", vnm, ") / sizeof(",
                              vnm, "[0])); ", k_nm, "++) ", vnm, "[", k_nm,
                              "] = (", k_nm, " < (unsigned int)(sizeof(", st_nm,
                              ") / sizeof(", st_nm, "[0]))) ? ", st_nm, "[",
                              k_nm, "] : (", bty_nonconst);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          rc = c_low_sb_append(&asgn_sb, ")0; }");
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                        } else if (tree->base_tokens->tokens[eq2 + 1].kind ==
                                       CDD_TOKEN_LBRACE ||
                                   (tree->base_tokens->tokens[eq2 + 1].length >
                                        0 &&
                                    tree->base_tokens->tokens[eq2 + 1]
                                            .start[0] == '{')) {
                          char vnm[96];
                          const char *arr_d = strchr(decl_part, '[');
                          rc = c_low_slice_text(tree->base_tokens->tokens, nm2,
                                                nm2 + 1, vnm, sizeof(vnm));
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }

                          /* Check if 1D array of scalar/pointer expressions
                             (`formats[] = {"a", "b"}`, `a[] = {1, 2, 3}`):
                             emit direct element assignments `vnm[k] = val;`! */
                          if (arr_d && !has_second_lbr) {
                            size_t rbk_nz = 0;
                            size_t rbk;
                            size_t ck;
                            int has_sub_brace = 0, epd = 0;
                            rc = c_low_prev_nz(tree->base_tokens->tokens, de2,
                                               &rbk_nz);
                            if (rc != CDD_C_SUCCESS) {
                              C_CDD_FREE(str_clean_lit);
                              C_CDD_FREE(decl_part);
                              goto decl_loop_fail;
                            }
                            rbk = rbk_nz - 1;
                            for (ck = eq2 + 2; ck < rbk; ck++) {
                              if (tree->base_tokens->tokens[ck].kind ==
                                  CDD_TOKEN_LPAREN)
                                epd++;
                              else if (tree->base_tokens->tokens[ck].kind ==
                                       CDD_TOKEN_RPAREN)
                                epd--;
                              else if (epd == 0) {
                                int ck_pp = 0;
                                if (tree->base_tokens->tokens[ck].kind ==
                                    CDD_TOKEN_LBRACE) {
                                  has_sub_brace = 1;
                                  break;
                                }
                                rc = c_low_is_pp_tok(
                                    &tree->base_tokens->tokens[ck], &ck_pp);
                                if (rc != CDD_C_SUCCESS) {
                                  C_CDD_FREE(str_clean_lit);
                                  C_CDD_FREE(decl_part);
                                  goto decl_loop_fail;
                                }
                                if (ck_pp) {
                                  has_sub_brace = 1;
                                  break;
                                }
                              }
                            }
                            if (!has_sub_brace) {
                              size_t ek = eq2 + 2;
                              int eidx = 0;
                              while (ek < rbk) {
                                size_t ee = 0;
                                char *iv = NULL;
                                rc = c_low_scan_init_item_end(
                                    tree->base_tokens->tokens, ek, rbk, 0, &ee);
                                if (rc != CDD_C_SUCCESS) {
                                  C_CDD_FREE(str_clean_lit);
                                  C_CDD_FREE(decl_part);
                                  goto decl_loop_fail;
                                }
                                rc = c_low_slice_text_dup(
                                    tree->base_tokens->tokens, ek, ee, &iv);
                                if (rc != CDD_C_SUCCESS) {
                                  C_CDD_FREE(str_clean_lit);
                                  C_CDD_FREE(decl_part);
                                  goto decl_loop_fail;
                                }
                                if (iv[0] != '\0') {
                                  rc = c_low_sb_append_n(
                                      &asgn_sb, 3, asgn_sb.len > 0 ? " " : "",
                                      vnm, "[");
                                  if (rc != CDD_C_SUCCESS) {
                                    C_CDD_FREE(iv);
                                    C_CDD_FREE(str_clean_lit);
                                    C_CDD_FREE(decl_part);
                                    goto decl_loop_fail;
                                  }
                                  rc = c_low_sb_append_int(&asgn_sb, eidx++);
                                  if (rc != CDD_C_SUCCESS) {
                                    C_CDD_FREE(iv);
                                    C_CDD_FREE(str_clean_lit);
                                    C_CDD_FREE(decl_part);
                                    goto decl_loop_fail;
                                  }
                                  rc = c_low_sb_append_n(&asgn_sb, 3,
                                                         "] = ", iv, ";");
                                  if (rc != CDD_C_SUCCESS) {
                                    C_CDD_FREE(iv);
                                    C_CDD_FREE(str_clean_lit);
                                    C_CDD_FREE(decl_part);
                                    goto decl_loop_fail;
                                  }
                                }
                                C_CDD_FREE(iv);
                                ek = (ee < rbk) ? (ee + 1) : ee;
                              }
                              C_CDD_FREE(str_clean_lit);
                              C_CDD_FREE(decl_part);
                              ds2 = (de2 < st_e) ? (de2 + 1) : de2;
                              continue;
                            }
                          }

                          {
                            char *rhs2 = NULL;
                            int ag_id = ++ctx->cl_idx;
                            char ag_nm[48], k_nm[48];
                            CDD_SNPRINTF(ag_nm, sizeof(ag_nm), "__cdd_ag_%d",
                                         ag_id);
                            CDD_SNPRINTF(k_nm, sizeof(k_nm), "__cdd_k_%d",
                                         ag_id);
                            rc = c_low_slice_text_dup(tree->base_tokens->tokens,
                                                      eq2 + 1, de2, &rhs2);
                            if (rc != CDD_C_SUCCESS) {
                              C_CDD_FREE(str_clean_lit);
                              C_CDD_FREE(decl_part);
                              goto decl_loop_fail;
                            }
                            if (arr_d) {
                              size_t pfx_l = 0;
                              while (decl_part[pfx_l] == '*')
                                pfx_l++;
                              rc = c_low_sb_append_n(&asgn_sb, 4,
                                                     asgn_sb.len > 0 ? " " : "",
                                                     "{ ", bty_orig, " ");
                              if (rc != CDD_C_SUCCESS) {
                                C_CDD_FREE(rhs2);
                                C_CDD_FREE(str_clean_lit);
                                C_CDD_FREE(decl_part);
                                goto decl_loop_fail;
                              }
                              if (pfx_l > 0) {
                                rc = c_low_sb_append_len(&asgn_sb, decl_part,
                                                         pfx_l);
                                if (rc != CDD_C_SUCCESS) {
                                  C_CDD_FREE(rhs2);
                                  C_CDD_FREE(str_clean_lit);
                                  C_CDD_FREE(decl_part);
                                  goto decl_loop_fail;
                                }
                              }
                              rc = c_low_sb_append_n(
                                  &asgn_sb, 19, ag_nm, arr_d, " = ", rhs2,
                                  "; unsigned int ", k_nm, "; for (", k_nm,
                                  " = 0; ", k_nm, " < (unsigned int)sizeof(",
                                  vnm, "); ", k_nm,
                                  "++) ((unsigned char *)(void *)(", vnm, "))[",
                                  k_nm,
                                  "] = ((const unsigned char *)(const void *)(",
                                  ag_nm, "))[", k_nm, "]; }");
                              if (rc != CDD_C_SUCCESS) {
                                C_CDD_FREE(rhs2);
                                C_CDD_FREE(str_clean_lit);
                                C_CDD_FREE(decl_part);
                                goto decl_loop_fail;
                              }
                            } else {
                              rc = c_low_sb_append_n(
                                  &asgn_sb, 12, asgn_sb.len > 0 ? " " : "",
                                  "{ ", bty_nonconst, " ", ag_nm, " = ", rhs2,
                                  "; ", vnm, " = ", ag_nm, "; }");
                              if (rc != CDD_C_SUCCESS) {
                                C_CDD_FREE(rhs2);
                                C_CDD_FREE(str_clean_lit);
                                C_CDD_FREE(decl_part);
                                goto decl_loop_fail;
                              }
                            }
                            C_CDD_FREE(rhs2);
                          }
                        } else if (ds2 == sp_e && de2 == st_e &&
                                   eq2 == nm2 + 1) {
                          rc = c_low_replace_span(tree, st_s, nm2 - 1, "");
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          in_place_wiped = 1;
                          after_label = 0;
                        } else {
                          char *rhs2 = NULL;
                          rc = c_low_slice_text_dup(tree->base_tokens->tokens,
                                                    eq2 + 1, de2, &rhs2);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          if (asgn_sb.len > 0) {
                            rc = c_low_sb_append(&asgn_sb, " ");
                            if (rc != CDD_C_SUCCESS) {
                              C_CDD_FREE(rhs2);
                              C_CDD_FREE(str_clean_lit);
                              C_CDD_FREE(decl_part);
                              goto decl_loop_fail;
                            }
                          }
                          rc = c_low_sb_append_len(
                              &asgn_sb,
                              (const char *)tree->base_tokens->tokens[nm2]
                                  .start,
                              tree->base_tokens->tokens[nm2].length);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(rhs2);
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          rc = c_low_sb_append_n(&asgn_sb, 3, " = ", rhs2, ";");
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(rhs2);
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          C_CDD_FREE(rhs2);
                        }
                      }
                      C_CDD_FREE(str_clean_lit);
                      C_CDD_FREE(decl_part);
                      ds2 = (de2 < st_e) ? (de2 + 1) : de2;
                    }

                    if (!in_place_wiped) {
                      const char *repl_s;
                      if (tree->base_tokens->tokens[st_e].length > 1) {
                        rc = c_low_sb_append_len(
                            &asgn_sb,
                            (const char *)tree->base_tokens->tokens[st_e]
                                    .start +
                                1,
                            tree->base_tokens->tokens[st_e].length - 1);
                        if (rc != CDD_C_SUCCESS)
                          goto decl_loop_fail;
                      }
                      repl_s = (asgn_sb.len > 0) ? asgn_sb.data
                                                 : (after_label ? ";" : "");
                      rc = c_low_replace_span(tree, st_s, st_e, repl_s);
                      if (rc != CDD_C_SUCCESS)
                        goto decl_loop_fail;
                      after_label = 0;
                    }
                  decl_loop_fail:
                    C_CDD_FREE(bty_orig);
                    C_CDD_FREE(bty_nonconst);
                    rc = cdd_c_keep_err(
                        rc, cdd_c_keep_err(c_low_sb_free(&h_one),
                                           c_low_sb_free(&asgn_sb)));
                    if (rc != CDD_C_SUCCESS)
                      goto blk_cleanup;
                  }
                }
              }
              rc = c_low_replay_pp_range(tree->base_tokens->tokens, st_s + 1,
                                         st_e + 1, pp_stack, &pp_depth,
                                         &next_pp_gid, &ctx->local_macro_store);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;
            }
            cur = st_e + 1;
          }
        }

        rc = c_low_flush_pp_emit(&hall_sb, &ms->hall_em);
        if (rc != CDD_C_SUCCESS)
          goto blk_cleanup;
        rc = c_low_flush_pp_emit(&hty_sb, &ms->hty_em);
        if (rc != CDD_C_SUCCESS)
          goto blk_cleanup;
        if (hall_sb.len > 0) {
          rc = c_low_insert_hoisted_group(tree, alt_pairs, alt_cap, bi,
                                          hall_sb.data);
          if (rc != CDD_C_SUCCESS)
            goto blk_cleanup;
        }
        if (hty_sb.len > 0) {
          rc = c_low_insert_hoisted_group(tree, alt_pairs, alt_cap, bi,
                                          hty_sb.data);
          if (rc != CDD_C_SUCCESS)
            goto blk_cleanup;
        }
      blk_cleanup:
        ctx->active_local_macros = NULL;
        rc = cdd_c_keep_err(
            rc, cdd_c_keep_err(
                    c_low_macro_tab_free(&ctx->local_macro_store),
                    cdd_c_keep_err(c_low_sb_free(&tmp_d),
                                   cdd_c_keep_err(c_low_sb_free(&hty_sb),
                                                  c_low_sb_free(&hall_sb)))));
        if (rc != CDD_C_SUCCESS)
          goto out_cleanup;
      }
    }
  }
out_cleanup:
  C_CDD_FREE(ms);
  ctx->active_local_macros = NULL;
  ctx->active_tu_macros = NULL;
  return cdd_c_keep_err(rc, c_low_macro_tab_free(&ctx->tu_macro_store));
}

/**
 * @brief Converts `// ...` `TRIVIA_LINE_COMMENT` nodes attached to `tok` into
 * C89 `TRIVIA_BLOCK_COMMENT` nodes for strict `-Za` / ISO C89 mode.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tr_head Head of trivia list.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_convert_line_comments_list(cdd_cst_tree_t *tree,
                                                      cdd_trivia_t *tr_head) {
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
static cdd_c_error_t c_low_convert_node_comments(cdd_cst_tree_t *tree,
                                                 cdd_cst_node_t *node) {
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
static cdd_c_error_t c_low_rewrite_msvc_format_str(cdd_cst_tree_t *tree,
                                                   cdd_token_t *tok) {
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
static cdd_c_error_t c_lower_legacy_dialect(struct c_lowering_ctx_t *ctx,
                                            int *out_mutated) {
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
    const cdd_token_t *fn_tok, int *out_zero) {
  const cdd_cst_symbol_t *fsym;
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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
              ((brace_d == 0 && (stmt_has_spec || is_main_id)) ||
               (brace_d > 0 && stmt_has_extern)) &&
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
