/**
 * @file c_lowering_pp_branches.c
 * @brief Preprocessor conditional branch stack tracking, macro table
 * management, and guarded declaration emission.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_legacy_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_pp_branches.c`. */
#define C_LOW_FILE_SALT 0x27000
#endif

/* See c_lowering_legacy_internal.h for `c_low_strndup_heap` documentation. */
NO_DISCARD cdd_c_error_t c_low_strndup_heap(const char *src, size_t len,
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

/* See c_lowering_legacy_internal.h for `c_low_sb_array_free` documentation. */
NO_DISCARD cdd_c_error_t c_low_sb_array_free(struct c_low_strbuf_t *arr,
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
static NO_DISCARD cdd_c_error_t c_low_add_define_tok(
    struct c_low_macro_tab_t *tab, const cdd_token_t *tok, size_t tok_idx) {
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
 * @brief Removes a macro entry matching `#undef NAME` or conditional
 * `#define NAME ...` from `tab`.
 *
 * @param[in,out] tab Target macro table.
 * @param[in] tok Preprocessor `#undef` or `#define` token.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
c_low_remove_undef_tok(struct c_low_macro_tab_t *tab, const cdd_token_t *tok) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 0, ns, ne, i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_skip_hspace(s, 1, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (p < len && C_LOW_IS_ID_CHAR(s[p]))
    p++;
  rc = c_low_skip_hspace(s, p, len, &p);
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
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_remove_undef_tok`. */
#define c_low_remove_undef_tok(tab, tok)                                       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_remove_undef_tok((tab), (tok)))
#endif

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
  if (CDD_STEP_FAIL_TRIGGERED())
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
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_parse_include_tok`. */
#define c_low_parse_include_tok(tok, out_hdr, hdr_cap, out_quoted, out_ok)     \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_parse_include_tok((tok), (out_hdr), (hdr_cap),           \
                                        (out_quoted), (out_ok)))
#endif

/**
 * @brief Detects whether `toks[0..limit)` is wrapped in a single top-level
 * `#ifndef`/`#ifdef` + `#define` header include guard.
 *
 * @param[in] toks Token array to inspect.
 * @param[in] limit Exclusive end index in `toks`.
 * @param[out] out_guard_base Set to 1 if wrapped in a full-file include guard,
 * otherwise 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_detect_wrap_guard(const cdd_token_t *toks,
                                                        size_t limit,
                                                        int *out_guard_base) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_guard_base = 0;
  if (limit >= 3 &&
      (toks[0].kind == CDD_TOKEN_PREPROC_IFNDEF ||
       toks[0].kind == CDD_TOKEN_PREPROC_IFDEF) &&
      toks[1].kind == CDD_TOKEN_PREPROC_DEFINE) {
    int gd = 1;
    int wraps_hdr = 0;
    size_t gk;
    for (gk = 2; gk < limit; gk++) {
      enum cdd_token_kind_t gkind = toks[gk].kind;
      if (gd == 0) {
        wraps_hdr = 0;
        break;
      }
      if (gkind == CDD_TOKEN_PREPROC_IFDEF ||
          gkind == CDD_TOKEN_PREPROC_IFNDEF) {
        gd++;
      } else if ((gkind == CDD_TOKEN_PREPROC_ELSE ||
                  gkind == CDD_TOKEN_PREPROC_ELIF) &&
                 gd == 1) {
        wraps_hdr = 0;
        break;
      } else if (gkind == CDD_TOKEN_PREPROC_ENDIF) {
        gd--;
        if (gd == 0)
          wraps_hdr = 1;
      }
    }
    if (wraps_hdr)
      *out_guard_base = 1;
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_detect_wrap_guard`. */
#define c_low_detect_wrap_guard(toks, limit, out_guard_base)                   \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_detect_wrap_guard((toks), (limit), (out_guard_base)))
#endif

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
      {
        int guard_base = 0;
        int pp_d = 0;
        rc = c_low_detect_wrap_guard(hlist->tokens, hlist->size, &guard_base);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(sub_dir);
          C_CDD_FREE(hsrc);
          return cdd_c_keep_err(rc, cdd_lexer_free_token_list(hlist));
        }
        for (hi = 0; hi < hlist->size; hi++) {
          const cdd_token_t *ht = &hlist->tokens[hi];
          if (ht->kind == CDD_TOKEN_PREPROC_IFDEF ||
              ht->kind == CDD_TOKEN_PREPROC_IFNDEF) {
            pp_d++;
          } else if (ht->kind == CDD_TOKEN_PREPROC_ENDIF) {
            pp_d -= (pp_d > 0);
          } else if (ht->kind == CDD_TOKEN_PREPROC_INCLUDE && hop < 6) {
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
            rc = (pp_d <= guard_base)
                     ? c_low_add_define_tok(tab, ht, (size_t)-1)
                     : c_low_remove_undef_tok(tab, ht);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(sub_dir);
              C_CDD_FREE(hsrc);
              return cdd_c_keep_err(rc, cdd_lexer_free_token_list(hlist));
            }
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
  int has_inc_dirs =
      (int)(cfg->include_dirs != NULL) & (int)(cfg->num_include_dirs > 0);
  int can_scan_hdrs = (sdir != NULL && sdir[0] != '\0') || has_inc_dirs;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  memset(tab, 0, sizeof(*tab));
  if (can_scan_hdrs) {
    if (has_inc_dirs) {
      rc = c_low_collect_hdr_macros_rec("autoconf.h", 0, NULL, cfg, 0, &visited,
                                        &num_visited, &cap_visited, tab);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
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
  {
    int tu_guard_base = 0;
    int tu_pp_d = 0;
    rc = c_low_detect_wrap_guard(toks, limit, &tu_guard_base);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    for (i = 0; i < limit; i++) {
      if (toks[i].length == 0)
        continue;
      if (toks[i].kind == CDD_TOKEN_PREPROC_IFDEF ||
          toks[i].kind == CDD_TOKEN_PREPROC_IFNDEF) {
        tu_pp_d++;
      } else if (toks[i].kind == CDD_TOKEN_PREPROC_ENDIF) {
        tu_pp_d -= (tu_pp_d > 0);
      } else if (toks[i].kind == CDD_TOKEN_PREPROC_DEFINE) {
        rc = (tu_pp_d <= tu_guard_base) ? c_low_add_define_tok(tab, &toks[i], i)
                                        : c_low_remove_undef_tok(tab, &toks[i]);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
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

/* See c_lowering_legacy_internal.h for `c_low_find_macro` documentation. */
NO_DISCARD
cdd_c_error_t(c_low_find_macro)(const struct c_low_macro_tab_t *tab,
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

/* See c_lowering_legacy_internal.h for `c_low_expand_func_macro_call`
 * documentation. */
NO_DISCARD cdd_c_error_t c_low_expand_func_macro_call(
    const struct c_low_tu_macro_t *mac, const cdd_token_t *toks, size_t lp_idx,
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
    if (bp + 1 < blen && b[bp] == '#' && b[bp + 1] == '#') {
      while (sb.len > 0 &&
             (sb.data[sb.len - 1] == ' ' || sb.data[sb.len - 1] == '\t')) {
        sb.len--;
        sb.data[sb.len] = '\0';
      }
      bp += 2;
      while (bp < blen && (b[bp] == ' ' || b[bp] == '\t'))
        bp++;
      continue;
    }
    if (b[bp] == '#') {
      size_t sp = bp + 1;
      int smatched = 0;
      while (sp < blen && (b[sp] == ' ' || b[sp] == '\t'))
        sp++;
      if (sp < blen && C_LOW_IS_ID_START(b[sp])) {
        size_t sis = sp++;
        size_t sie, spi;
        while (sp < blen && C_LOW_IS_ID_CHAR(b[sp]))
          sp++;
        sie = sp;
        for (spi = 0; spi < mac->num_params; spi++) {
          if (strlen(mac->params[spi]) == sie - sis &&
              memcmp(mac->params[spi], b + sis, sie - sis) == 0) {
            const char *ap;
            rc = c_low_sb_append_len(&sb, "\"", 1);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            for (ap = args[spi]; *ap != '\0'; ap++) {
              char esc[2];
              size_t elen = 0;
              if (*ap == '"' || *ap == '\\')
                esc[elen++] = '\\';
              esc[elen++] = *ap;
              rc = c_low_sb_append_len(&sb, esc, elen);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
            rc = c_low_sb_append_len(&sb, "\"", 1);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            bp = sie;
            smatched = 1;
            break;
          }
        }
      }
      if (!smatched)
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

/* See c_lowering_legacy_internal.h for `c_low_format_hoisted_decl_slice`
 * documentation. */
NO_DISCARD cdd_c_error_t c_low_format_hoisted_decl_slice(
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

/* See c_lowering_legacy_internal.h for `c_low_alt_root_lb` documentation. */
NO_DISCARD
cdd_c_error_t(c_low_alt_root_lb)(const struct c_low_alt_pair_t *alt_pairs,
                                 size_t num_pairs, size_t lb_idx,
                                 size_t *out_root) {
  size_t cur = lb_idx;
  size_t guard;
  size_t max_p = 16u;
  size_t cap = (size_t)(num_pairs < max_p) * num_pairs +
               (size_t)(num_pairs >= max_p) * max_p;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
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

/* See c_lowering_legacy_internal.h for `c_low_insert_hoisted_group`
 * documentation. */
NO_DISCARD cdd_c_error_t c_low_insert_hoisted_group(
    cdd_cst_tree_t *tree, const struct c_low_alt_pair_t *alt_pairs,
    size_t num_pairs, size_t lb_idx, const char *ins) {
  size_t root_lb = lb_idx;
  size_t max_p = 16u;
  size_t cap = (size_t)(num_pairs < max_p) * num_pairs +
               (size_t)(num_pairs >= max_p) * max_p;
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
  size_t off = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (off < len && tok->start[off] != '#')
    off++;
  len -= off;
  if (len >= cap)
    len = cap - 1;
  memcpy(buf, tok->start + off, len);
  buf[len] = '\0';
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_extract_pp_line`. */
#define c_low_extract_pp_line(tok, buf, cap)                                   \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_extract_pp_line((tok), (buf), (cap)))
#endif

/* See c_lowering_legacy_internal.h for `c_low_step_pp_stack` documentation. */
NO_DISCARD
cdd_c_error_t(c_low_step_pp_stack)(const cdd_token_t *tok, size_t tok_idx,
                                   struct c_low_pp_frame_t *stack,
                                   int *io_depth, unsigned int *io_next_gid,
                                   struct c_low_macro_tab_t *local_defs) {
  enum cdd_token_kind_t pk = tok->kind;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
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

/* See c_lowering_legacy_internal.h for `c_low_replay_pp_range` documentation.
 */
NO_DISCARD cdd_c_error_t(c_low_replay_pp_range)(
    const cdd_token_t *toks, size_t from_idx, size_t to_excl,
    struct c_low_pp_frame_t *stack, int *io_depth, unsigned int *io_next_gid,
    struct c_low_macro_tab_t *local_defs) {
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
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

/* See c_lowering_legacy_internal.h for `c_low_emit_pp_decl` documentation. */
NO_DISCARD cdd_c_error_t
c_low_emit_pp_decl(struct c_low_strbuf_t *sb, struct c_low_pp_emit_t *em,
                   const struct c_low_pp_frame_t *active, int active_depth,
                   const char *decl_text) {
  int max_d = CDD_PP_STACK_CAP;
  int eff_d =
      (active_depth < max_d) * active_depth + (active_depth >= max_d) * max_d;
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

/* See c_lowering_legacy_internal.h for `c_low_flush_pp_emit` documentation. */
NO_DISCARD cdd_c_error_t(c_low_flush_pp_emit)(struct c_low_strbuf_t *sb,
                                              struct c_low_pp_emit_t *em) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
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
  if (CDD_STEP_FAIL_TRIGGERED())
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
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_char_base_type`. */
#define c_low_is_char_base_type(bty, out_is_ch)                                \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_char_base_type((bty), (out_is_ch)))
#endif

/* See c_lowering_legacy_internal.h for `c_low_parse_str_array_init`
 * documentation. */
NO_DISCARD cdd_c_error_t c_low_parse_str_array_init(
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
