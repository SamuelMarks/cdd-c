/**
 * @file c_lowering_legacy.c
 * @brief Legacy MSVC (2005-2017) and strict ISO C89 CST lowering passes.
 */

/* clang-format off */
#include "c_lowering_internal.h"
/* clang-format on */

/**
 * @brief Parsed translation-unit or block-local `#define` macro entry used to
 * expand initializer helper macros (`BC_LEX_KW_ENTRY`, `MAKE_ARG`, `LITERAL`)
 * and mid-block `#define` dependencies during C89 hoisting.
 */
struct c_low_tu_macro_t {
  char *name;         /**< Macro identifier name */
  int is_func;        /**< 1 if function-like `NAME(...)`, 0 if object-like */
  int is_variadic;    /**< 1 if parameter list ends with `...` */
  char **params;      /**< Formal parameter names (`num_params` entries) */
  size_t num_params;  /**< Number of formal parameters */
  char *body;         /**< Trimmed replacement body text */
  size_t def_tok_idx; /**< Token index of the `#define` directive */
};

/**
 * @brief Dynamic collection of `#define` macros active in a TU or block.
 */
struct c_low_macro_tab_t {
  struct c_low_tu_macro_t *items; /**< Heap array of parsed macro entries */
  size_t count;                   /**< Number of active entries */
  size_t cap;                     /**< Allocated capacity */
};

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
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_next = (ee < limit && toks[ee].kind == CDD_TOKEN_COMMA) ? (ee + 1) : ee;
  return CDD_C_SUCCESS;
}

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
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_tag = (tok->kind == CDD_TOKEN_KEYWORD_STRUCT) ||
                (tok->length == 5 && memcmp(tok->start, "union", 5) == 0) ||
                (tok->length == 4 && memcmp(tok->start, "enum", 4) == 0);
  return CDD_C_SUCCESS;
}

/*
 * @brief Looks up the `cdd_cst_symbol_t` tag symbol for a `struct` or `union`
 * type string (resolving typedefs if needed).
 *
 * @param[in] ctx Lowering context.
 * @param[in] raw_type Type specifier text (e.g. `"struct Pt"` or `"pt_t"`).
 * @param[out] out_sym Resolved tag symbol (or NULL if unknown).
 * @param[out] out_is_union Set to 1 if `union`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_lookup_agg_sym(const struct c_lowering_ctx_t *ctx,
                                          const char *raw_type,
                                          cdd_cst_symbol_t **out_sym,
                                          int *out_is_union);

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

/**
 * @brief Frees all heap allocations inside a `c_low_macro_tab_t`.
 *
 * @param[in,out] tab Macro table to release.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_macro_tab_free(struct c_low_macro_tab_t *tab) {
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
    rc = (cdd_c_error_t)((int)rc | (int)c_low_sb_free(&arr[i]));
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
  while (body_sb.len > 0 && (body_sb.data[body_sb.len - 1] == ' ' ||
                             body_sb.data[body_sb.len - 1] == '\t')) {
    body_sb.data[--body_sb.len] = '\0';
  }

  rc = c_low_strndup_heap(s + nm_s, nm_e - nm_s, &nm_dup);
  if (rc != CDD_C_SUCCESS)
    goto fail;
  rc = c_low_strndup_heap(body_sb.data ? body_sb.data : "", body_sb.len,
                          &body_dup);
  if (rc != CDD_C_SUCCESS)
    goto fail;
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
 * @brief Collects all `#define` directives in `toks[0..limit)` into `tab`.
 *
 * @param[in] toks Token array.
 * @param[in] limit Exclusive end index.
 * @param[out] tab Initialized macro table.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t c_low_collect_tu_macros(const cdd_token_t *toks,
                                             size_t limit,
                                             struct c_low_macro_tab_t *tab) {
  size_t i;
  cdd_c_error_t rc;
  memset(tab, 0, sizeof(*tab));
  for (i = 0; i < limit; i++) {
    if (toks[i].length > 0 && toks[i].kind == CDD_TOKEN_PREPROC_DEFINE) {
      rc = c_low_add_define_tok(tab, &toks[i], i);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_macro_tab_free(tab));
      }
    }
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
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (i = 0; i < tab->count; i++) {
    if (strlen(tab->items[i].name) == nlen &&
        memcmp(tab->items[i].name, name, nlen) == 0) {
      *out_mac = &tab->items[i];
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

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
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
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

/**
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
static cdd_c_error_t c_low_scope_at_tok(const struct c_lowering_ctx_t *ctx,
                                        const cdd_cst_scope_t *scope,
                                        size_t tok_idx,
                                        const cdd_cst_scope_t **out_scope) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_agg = (tok->kind == CDD_TOKEN_KEYWORD_STRUCT) ||
                (tok->length == 5 && memcmp(tok->start, "union", 5) == 0) ||
                (tok->length == 4 && memcmp(tok->start, "enum", 4) == 0);
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` begins a C type specifier (primitive keyword,
 * qualifier, `struct`/`union`/`enum`, or scoped typedef in `ctx->sem_env`).
 *
 * @param[in] ctx Lowering context.
 * @param[in] tok Token to inspect.
 * @param[out] out_is_type Set to 1 if `tok` is a declaration type starter.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t
c_low_tok_is_type_starter(const struct c_lowering_ctx_t *ctx,
                          const cdd_token_t *tok, int *out_is_type) {
  static const char *const k_starters[] = {
      "void",      "char",         "short",         "int",       "long",
      "float",     "double",       "signed",        "unsigned",  "_Bool",
      "bool",      "const",        "volatile",      "register",  "auto",
      "size_t",    "ssize_t",      "ptrdiff_t",     "intptr_t",  "uintptr_t",
      "int8_t",    "int16_t",      "int32_t",       "int64_t",   "uint8_t",
      "uint16_t",  "uint32_t",     "uint64_t",      "_Fcomplex", "_Dcomplex",
      "_Lcomplex", "cdd_int128_t", "cdd_uint128_t", "union",     "enum",
      "_Alignas"};
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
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
    cdd_cst_symbol_t *tsym = NULL;
    memcpy(nm, tok->start, tok->length);
    nm[tok->length] = '\0';
    rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, nm,
                                CDD_CST_SYMBOL_TYPEDEF, &tsym);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (tsym != NULL) {
      *out_is_type = 1;
    }
  }
  return CDD_C_SUCCESS;
}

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
        rc = c_low_opt_scope_lookup(cur_sc, nm, CDD_CST_SYMBOL_TYPEDEF, &es);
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
        /* Anonymous `struct`/`union` member! Name it `__anon_N`. */
        char anon_nm[32];
        char ins_s[40];
        char next_pfx[192];
        size_t tk_tag = 0;
        rc = c_low_next_nz(toks, sub_kw + 1, sub_lb, &tk_tag);
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(anon_nm, sizeof(anon_nm), "__anon_%d",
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
static cdd_c_error_t c_low_refresh_anon_sem_env(struct c_lowering_ctx_t *ctx) {
  cdd_c_error_t f_rc = cdd_cst_scope_env_free(ctx->sem_env);
  cdd_c_error_t rc;
  ctx->sem_env = NULL;
  rc = cdd_cst_build_semantic_info_ex(ctx->tree, ctx->config->include_dirs,
                                      ctx->config->num_include_dirs,
                                      &ctx->sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return f_rc;
}

/**
 * @brief Lowers C11 anonymous `struct` / `union` members to named `__anon_N`
 * fields and rewrites `s.member`, `p->member`, `arr[j].member`, and `.member`
 * accesses when targeting pure ISO C89 (`CDD_TARGET_PROFILE_ISO_C89` or
 * non-MSVC `target_c89`). Leaves `iso-c99`, `modern`, `legacy`, and `watcom`
 * untouched as all four support anonymous aggregates natively.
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

  is_pure_c89 = (ctx->is_iso_c89 &&
                 ctx->config->target_profile != CDD_TARGET_PROFILE_WATCOM);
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

/**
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
static cdd_c_error_t c_low_lookup_agg_sym(const struct c_lowering_ctx_t *ctx,
                                          const char *raw_type,
                                          cdd_cst_symbol_t **out_sym,
                                          int *out_is_union) {
  char resolved[160];
  const char *tag = NULL;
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

  CDD_SNPRINTF(resolved, sizeof(resolved), "%s", raw_type);
  for (hops = 0; hops < 8; hops++) {
    static const char *const k_qpfx[] = {"static ", "extern ", "const ",
                                         "volatile ", " "};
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
    while (rlen >= 6 && strcmp(resolved + rlen - 6, " const") == 0) {
      rlen -= 6;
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
      rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, resolved,
                                  CDD_CST_SYMBOL_TYPEDEF, &td);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!td)
        break;
      CDD_SNPRINTF(resolved, sizeof(resolved), "%s", td->type_str);
    }
  }

  if (strncmp(resolved, "struct ", 7) == 0) {
    tag = resolved + 7;
  } else if (strncmp(resolved, "union ", 6) == 0) {
    tag = resolved + 6;
    *out_is_union = 1;
  }
  if (!tag)
    return CDD_C_SUCCESS;

  rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, tag,
                              *out_is_union ? CDD_CST_SYMBOL_UNION_TAG
                                            : CDD_CST_SYMBOL_STRUCT_TAG,
                              &sym);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (sym)
    *out_sym = sym;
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
        /* 2. Array index designator `[idx] = val` (possibly `[idx].f = val`) */
        size_t rbk = 0;
        rc = c_low_find_matching_delim(toks, vs, ve, &rbk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rbk + 1 < ve) {
          size_t eq_k = rbk + 1;
          while (eq_k < ve && toks[eq_k].kind != CDD_TOKEN_ASSIGN)
            eq_k++;
          if (eq_k < ve) {
            char *idx_s = NULL;
            char *tail_p = NULL;
            struct c_low_strbuf_t sub_lhs;
            size_t rvs = 0, rve = 0;
            int is_grp = 0, is_zb = 0;
            memset(&sub_lhs, 0, sizeof(sub_lhs));
            rc = c_low_slice_text_dup(toks, vs + 1, rbk, &idx_s);
            if (rc != CDD_C_SUCCESS)
              return rc;
            cur_idx = atoi(idx_s) + 1;
            if (rbk + 1 < eq_k) {
              rc = c_low_slice_text_dup(toks, rbk + 1, eq_k, &tail_p);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(idx_s);
                return rc;
              }
            }
            rc = c_low_sb_append_n(&sub_lhs, 4, lhs_prefix, "[", idx_s, "]");
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(idx_s);
              C_CDD_FREE(tail_p);
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
            C_CDD_FREE(idx_s);
            if (tail_p) {
              rc = c_low_sb_append(&sub_lhs, tail_p);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(tail_p);
                return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
              }
              C_CDD_FREE(tail_p);
            }
            rc = c_low_next_nz(toks, eq_k + 1, ve, &rvs);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
            rc = c_low_prev_nz(toks, ve, &rve);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
            rc = c_low_check_grp_and_zero(toks, rvs, rve, base_is_zeroed,
                                          &is_grp, &is_zb);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sub_lhs));
            }
            if (is_grp) {
              if (!is_zb) {
                rc = c_low_emit_elem_brace_group(sb, ctx, mac_tab, arr_elem_ty,
                                                 sub_lhs.data, toks, rvs + 1,
                                                 rve - 1, base_is_zeroed);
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
              rc = c_low_sb_array_free(fnested, nf);
              fnested = NULL;
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(*out_pos);
                *out_pos = NULL;
              }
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
  rc = (cdd_c_error_t)((int)rc | (int)c_low_sb_array_free(fnested, nf));
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&out_sb));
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
    CDD_SNPRINTF(elem_ty_buf, sizeof(elem_ty_buf), "%.*s", (int)pfx_len,
                 ty_raw);
    if (strncmp(elem_ty_buf, "const ", 6) == 0) {
      memmove(elem_ty_buf, elem_ty_buf + 6, strlen(elem_ty_buf + 6) + 1);
    }
    rc = c_low_sb_append_n(&top_sb, 4, " ", elem_ty_buf, " ", cl_name);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&top_sb));
    }
    if (strcmp(arr_tail, "[]") == 0 || strcmp(arr_tail, "[ ]") == 0) {
      int cnt = 0;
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
        if (cnz < ce)
          cnt++;
        ck = (ce < rb) ? (ce + 1) : ce;
      }
      if (cnt < 1)
        cnt = 1;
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
    const char *ty_unqual = ty_raw;
    cdd_cst_symbol_t *cl_sym = NULL;
    int cl_is_u = 0;
    int has_dot_cl = 0;
    size_t dk;
    if (strncmp(ty_unqual, "const ", 6) == 0)
      ty_unqual += 6;
    for (dk = lb + 1; dk < rb; dk++) {
      if (tree->base_tokens->tokens[dk].kind == CDD_TOKEN_DOT) {
        has_dot_cl = 1;
        break;
      }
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
    if (cl_sym == NULL && !has_dot_cl &&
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
 * @brief Lowers C99 compound literals `(Type){ init... }` (and macro-wrapped
 * `LITERAL(Type){ init... }`) by hoisting a synthetic temporary variable
 * (`static` at file scope, local at block scope) and replacing the compound
 * literal expression with `__cdd_cl_N`.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_lower_compound_literals(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  struct c_low_macro_tab_t mac_tab;
  size_t i;
  int brace_d = 0;
  int init_bd = 0;
  size_t blk_lb_stack[64];
  int is_blk_stack[64];
  cdd_c_error_t rc;

  rc = c_low_collect_tu_macros(tree->base_tokens->tokens,
                               tree->base_tokens->size, &mac_tab);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i + 3 < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    size_t cl_start = i;

    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_LBRACE) {
      int is_blk = 1;
      if (init_bd > 0) {
        init_bd++;
        is_blk = 0;
      } else {
        size_t pk = i;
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
              rc = c_low_find_macro(&mac_tab, (const char *)pt->start,
                                    pt->length, &pm);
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
        rc = cdd_cst_eval_tokens_type(ctx->sem_env, ctx->sem_env->global_scope,
                                      &tree->base_tokens->tokens[i + 1],
                                      rp - (i + 1), CDD_CST_TYPE_MODE_EXACT,
                                      eval_ty, sizeof(eval_ty), &is_tn);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        /* `(void){ ... }` is NEVER a valid C compound literal */
        if (is_tn && strcmp(eval_ty, "void") == 0)
          is_tn = 0;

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
            int cid = ++ctx->cl_idx;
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
            rc = c_low_cl_init_text_dup(tree->base_tokens->tokens, lb, rb,
                                        &init_s);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(ty_raw);
              goto cleanup;
            }
            CDD_SNPRINTF(cl_name, sizeof(cl_name), "__cdd_cl_%d", cid);
            lbr = strchr(ty_raw, '[');
            if (lbr) {
              has_arr = 1;
              br_idx = (size_t)(lbr - ty_raw);
            }

            {
              int blk_d = (brace_d <= 64 ? brace_d : 64) - 1;
              while (blk_d >= 0 && !is_blk_stack[blk_d])
                blk_d--;
              if (blk_d < 0) {
                rc = c_low_emit_file_scope_cl(ctx, &mac_tab, cl_start, lb, rb,
                                              ty_raw, has_arr, br_idx, init_s,
                                              cl_name);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(ty_raw);
                  C_CDD_FREE(init_s);
                  goto cleanup;
                }
              } else {
                rc = c_low_emit_block_scope_cl(
                    ctx, &mac_tab, blk_lb_stack[blk_d], cl_start, lb, rb,
                    ty_raw, has_arr, br_idx, cid, cl_name);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(ty_raw);
                  C_CDD_FREE(init_s);
                  goto cleanup;
                }
              }
            }
            C_CDD_FREE(ty_raw);
            C_CDD_FREE(init_s);
            i = rb;
          }
        }
      }
    }
  }

cleanup:;
  return cdd_c_keep_err(rc, c_low_macro_tab_free(&mac_tab));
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
 * @brief Lowers a block-scope local array initializer `toks[lb..rb]` to
 * `= { 0 }` (inferring `[max_idx + 1]` for unsized `[]`) plus post-declaration
 * C89 leaf assignments after `semi_idx`.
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
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_apply_local_array_assigns(
    cdd_cst_tree_t *tree, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const char *elem_ty,
    const char *var_nm, size_t id_idx, size_t eq_idx, size_t lb, size_t rb,
    size_t semi_idx, int max_idx) {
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
  if (post_sb.len > 0) {
    rc = c_low_append_tok(tree, &tree->base_tokens->tokens[semi_idx],
                          post_sb.data);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
    }
  }
  return c_low_sb_free(&post_sb);
}

/**
 * @brief Lowers a block-scope local struct/union initializer `toks[lb..rb]` to
 * `= { 0 }` plus post-declaration C89 leaf assignments after `semi_idx`.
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
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_apply_local_struct_assigns(
    cdd_cst_tree_t *tree, const struct c_lowering_ctx_t *ctx,
    const struct c_low_macro_tab_t *mac_tab, const cdd_cst_symbol_t *agg_sym,
    int is_uni, const char *var_nm, size_t lb, size_t rb, size_t semi_idx) {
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
  if (post_sb.len > 0) {
    rc = c_low_append_tok(tree, &tree->base_tokens->tokens[semi_idx],
                          post_sb.data);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&post_sb));
    }
  }
  return c_low_sb_free(&post_sb);
}

/**
 * @brief Lowers C99 designated initializers (`{ .y = 2, .x = 1 }`,
 * `{ [2] = 5 }`) and non-constant local aggregate initializers into C89
 * positional initializers and/or post-declaration leaf assignments without
 * fixed element or buffer caps.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_lower_designated_inits(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  struct c_low_macro_tab_t mac_tab;
  size_t i;
  int brace_d = 0;
  int only_mixed = !ctx->is_legacy_c89;
  cdd_c_error_t rc;

  rc = c_low_collect_tu_macros(tree->base_tokens->tokens,
                               tree->base_tokens->size, &mac_tab);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i + 3 < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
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
                rc = c_low_find_macro(&mac_tab, (const char *)rk->start,
                                      rk->length, &em);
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
                        ctx, &mac_tab, el_sym, el_u, tree->base_tokens->tokens,
                        ek + 1, ee - 1, &pos_el);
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
                        ctx, &mac_tab, el_sym, el_u, tree->base_tokens->tokens,
                        vs + 1, ve - 1, &pos_el);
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
                          &mac_tab,
                          (const char *)tree->base_tokens->tokens[vs].start,
                          tree->base_tokens->tokens[vs].length, &em);
                      if (rc != CDD_C_SUCCESS)
                        goto cleanup;
                      if (em && em->is_func && em->body[0] == '{' &&
                          strstr(em->body, ".") != NULL) {
                        char *pos_el = NULL;
                        cdd_token_t *dtok =
                            &tree->base_tokens->tokens[em->def_tok_idx];
                        rc = c_low_build_positional_struct_init(
                            ctx, &mac_tab, el_sym, el_u,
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
                        if (memchr(dtok->start, '.', dtok->length) != NULL) {
                          rc = c_low_rewrite_desig_macro_def(
                              tree, ctx, el_sym, el_u, em->body, dtok);
                          if (rc != CDD_C_SUCCESS)
                            goto cleanup;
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
                rc = c_low_is_init_sep_or_pp(&tree->base_tokens->tokens[ek],
                                             &is_sep);
                if (rc != CDD_C_SUCCESS) {
                  size_t vi;
                  for (vi = 0; vi < vcap; vi++)
                    C_CDD_FREE(vals[vi]);
                  C_CDD_FREE(vals);
                  goto cleanup;
                }
                if (is_sep) {
                  ek++;
                  continue;
                }
                rc = c_low_scan_init_item_end(tree->base_tokens->tokens, ek, rb,
                                              1, &ee);
                if (rc != CDD_C_SUCCESS) {
                  size_t vi;
                  for (vi = 0; vi < vcap; vi++)
                    C_CDD_FREE(vals[vi]);
                  C_CDD_FREE(vals);
                  goto cleanup;
                }
                val_s = ek;
                if (tree->base_tokens->tokens[ek].kind == CDD_TOKEN_LBRACKET &&
                    ek + 3 < ee &&
                    tree->base_tokens->tokens[ek + 1].kind ==
                        CDD_TOKEN_NUMBER &&
                    tree->base_tokens->tokens[ek + 2].kind ==
                        CDD_TOKEN_RBRACKET &&
                    tree->base_tokens->tokens[ek + 3].kind ==
                        CDD_TOKEN_ASSIGN) {
                  char ib[32];
                  rc = c_low_slice_text(tree->base_tokens->tokens, ek + 1,
                                        ek + 2, ib, sizeof(ib));
                  if (rc != CDD_C_SUCCESS) {
                    size_t vi;
                    for (vi = 0; vi < vcap; vi++)
                      C_CDD_FREE(vals[vi]);
                    C_CDD_FREE(vals);
                    goto cleanup;
                  }
                  cur_idx = atol(ib);
                  val_s = ek + 4;
                } else if (tree->base_tokens->tokens[ek].kind ==
                           CDD_TOKEN_LBRACKET) {
                  valid_pos = 0;
                }
                if (valid_pos && cur_idx <= 65536L) {
                  char *vdup = NULL;
                  if ((size_t)cur_idx >= vcap) {
                    size_t ncap = vcap == 0 ? 32 : vcap * 2;
                    char **narr = NULL;
                    while (ncap <= (size_t)cur_idx)
                      ncap *= 2;
                    rc = gnu_malloc(ncap * sizeof(char *), (void **)&narr);
                    if (rc != CDD_C_SUCCESS) {
                      size_t vi;
                      for (vi = 0; vi < vcap; vi++)
                        C_CDD_FREE(vals[vi]);
                      C_CDD_FREE(vals);
                      goto cleanup;
                    }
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
                    if (rc != CDD_C_SUCCESS) {
                      size_t vi;
                      for (vi = 0; vi < vcap; vi++)
                        C_CDD_FREE(vals[vi]);
                      C_CDD_FREE(vals);
                      goto cleanup;
                    }
                    if (is_val_grp) {
                      rc = c_low_build_positional_struct_init(
                          ctx, &mac_tab, el_sym, el_u,
                          tree->base_tokens->tokens, val_s + 1, ee - 1, &vdup);
                      if (rc != CDD_C_SUCCESS) {
                        size_t vi;
                        for (vi = 0; vi < vcap; vi++)
                          C_CDD_FREE(vals[vi]);
                        C_CDD_FREE(vals);
                        goto cleanup;
                      }
                    }
                  }
                  if (!vdup) {
                    rc = c_low_slice_text_dup(tree->base_tokens->tokens, val_s,
                                              ee, &vdup);
                    if (rc != CDD_C_SUCCESS) {
                      size_t vi;
                      for (vi = 0; vi < vcap; vi++)
                        C_CDD_FREE(vals[vi]);
                      C_CDD_FREE(vals);
                      goto cleanup;
                    }
                  }
                  C_CDD_FREE(vals[cur_idx]);
                  vals[cur_idx] = vdup;
                  if ((int)cur_idx > max_idx)
                    max_idx = (int)cur_idx;
                  cur_idx++;
                } else {
                  valid_pos = 0;
                }
                rc = c_low_step_past_comma(tree->base_tokens->tokens, ee, rb,
                                           &ek);
                if (rc != CDD_C_SUCCESS) {
                  size_t vi;
                  for (vi = 0; vi < vcap; vi++)
                    C_CDD_FREE(vals[vi]);
                  C_CDD_FREE(vals);
                  goto cleanup;
                }
              }
              if (valid_pos) {
                rc = c_low_emit_static_pos_array(tree, lb, rb, vals, max_idx,
                                                 el_sym != NULL);
                if (rc != CDD_C_SUCCESS) {
                  size_t vi;
                  for (vi = 0; vi < vcap; vi++)
                    C_CDD_FREE(vals[vi]);
                  C_CDD_FREE(vals);
                  goto cleanup;
                }
              }
              {
                size_t vi;
                for (vi = 0; vi < vcap; vi++)
                  C_CDD_FREE(vals[vi]);
                C_CDD_FREE(vals);
              }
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
              if (tree->base_tokens->tokens[ek].kind == CDD_TOKEN_LBRACKET &&
                  tree->base_tokens->tokens[ek + 1].kind == CDD_TOKEN_NUMBER &&
                  tree->base_tokens->tokens[ek + 2].kind ==
                      CDD_TOKEN_RBRACKET) {
                char ib[32];
                rc = c_low_slice_text(tree->base_tokens->tokens, ek + 1, ek + 2,
                                      ib, sizeof(ib));
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                cur_idx = atoi(ib);
              }
              if (cur_idx > max_idx)
                max_idx = cur_idx;
              cur_idx++;
              rc =
                  c_low_step_past_comma(tree->base_tokens->tokens, ee, rb, &ek);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }

            rc = c_low_apply_local_array_assigns(
                tree, ctx, &mac_tab, is_array_decl ? ty_s : "int", var_nm,
                id_idx, i, lb, rb, semi_idx, max_idx);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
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
            rc = c_low_apply_local_struct_assigns(
                tree, ctx, &mac_tab, agg_sym, is_uni, var_nm, lb, rb, semi_idx);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          } else if (agg_has_f) {
            char *pos_init = NULL;
            rc = c_low_build_positional_struct_init(
                ctx, &mac_tab, agg_sym, is_uni, tree->base_tokens->tokens,
                lb + 1, rb, &pos_init);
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
  return cdd_c_keep_err(rc, c_low_macro_tab_free(&mac_tab));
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
    rc = c_low_tok_eq(tk, "const", &eq_c);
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
 * @brief Inserts hoisted declaration string `ins` after `toks[lb_idx]` and,
 * when `alt_idx > 0`, also after `toks[alt_idx]` (split `#if`/`#else` header).
 *
 * @param[in,out] tree CST tree.
 * @param[in] lb_idx Primary opening `{` token index.
 * @param[in] alt_idx Optional alternate `#if`-branch `{` token index (0 if
 * none).
 * @param[in] ins Text to insert immediately after `{`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_insert_hoisted_pair(cdd_cst_tree_t *tree,
                                               size_t lb_idx, size_t alt_idx,
                                               const char *ins) {
  cdd_c_error_t rc =
      c_low_insert_after_lbrace(tree, &tree->base_tokens->tokens[lb_idx], ins);
  if (rc != CDD_C_SUCCESS || alt_idx == 0)
    return rc;
  return c_low_insert_after_lbrace(tree, &tree->base_tokens->tokens[alt_idx],
                                   ins);
}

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
  size_t blk_alt_stack[CDD_FOR_BLK_DEPTH];
  struct {
    size_t lb_else;
    size_t lb_if;
  } alt_pairs[16];
  size_t num_alt_pairs = 0;
  int pp_save_d[16];
  int pp_d = 0;
  size_t next_alt_lb = 0;
  char blk_vars[CDD_FOR_BLK_DEPTH][CDD_FOR_BLK_VARS][CDD_FOR_VAR_NAME_CAP];
  size_t blk_var_cnt[CDD_FOR_BLK_DEPTH];
  int depth = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  memset(blk_alt_stack, 0, sizeof(blk_alt_stack));
  memset(alt_pairs, 0, sizeof(alt_pairs));
  memset(blk_var_cnt, 0, sizeof(blk_var_cnt));

  /* Pass 1: Hoist `for (T i = init, j = init2; ...)` loop declarations */
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    int eq_for = 0;
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
        t->kind == CDD_TOKEN_PREPROC_IFNDEF) {
      pp_save_d[pp_d & 15] = depth;
      pp_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_PREPROC_ELSE ||
        t->kind == CDD_TOKEN_PREPROC_ELIF) {
      if (pp_d > 0 && depth > pp_save_d[(pp_d - 1) & 15]) {
        int base_d = pp_save_d[(pp_d - 1) & 15];
        next_alt_lb = blk_stack[(size_t)base_d % CDD_FOR_BLK_DEPTH];
        depth = base_d;
      }
      continue;
    }
    if (t->kind == CDD_TOKEN_PREPROC_ENDIF) {
      if (pp_d > 0)
        pp_d--;
      next_alt_lb = 0;
      continue;
    }
    if (t->kind == CDD_TOKEN_LBRACE) {
      if (i > 0 && tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_STRING)
        continue;
      if (depth < CDD_FOR_BLK_DEPTH) {
        blk_stack[depth] = i;
        blk_alt_stack[depth] = next_alt_lb;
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
      return rc;
    if (eq_for && i + 3 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      size_t init_s = 0;
      int is_ty = 0;
      rc = c_low_next_nz(tree->base_tokens->tokens, i + 2,
                         tree->base_tokens->size, &init_s);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_tok_is_type_starter(ctx, &tree->base_tokens->tokens[init_s],
                                     &is_ty);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_ty) {
        size_t semi = init_s;
        size_t rp_for = 0;
        size_t spec_e = init_s;
        char *base_ty_ptr = NULL;
        char *base_ty_nonconst = NULL;
        struct c_low_strbuf_t hoist_sb;
        struct c_low_strbuf_t asgn_sb;
        int first_a = 1;

        memset(&hoist_sb, 0, sizeof(hoist_sb));
        memset(&asgn_sb, 0, sizeof(asgn_sb));

        rc = c_low_find_matching_delim(tree->base_tokens->tokens, i + 1,
                                       tree->base_tokens->size, &rp_for);
        if (rc != CDD_C_SUCCESS)
          return rc;
        while (semi < rp_for &&
               tree->base_tokens->tokens[semi].kind != CDD_TOKEN_SEMICOLON)
          semi++;
        if (semi >= rp_for || rp_for >= tree->base_tokens->size)
          continue;

        /* Advance `spec_e` across all leading type specifiers */
        rc = c_low_next_nz(tree->base_tokens->tokens, init_s, semi, &spec_e);
        if (rc != CDD_C_SUCCESS)
          return rc;
        while (spec_e < semi) {
          int prev_tag = 0;
          if (spec_e > init_s) {
            rc = c_low_is_tag_kw(&tree->base_tokens->tokens[spec_e - 1],
                                 &prev_tag);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (!prev_tag) {
            int st_m = 0;
            rc = c_low_tok_is_type_starter(
                ctx, &tree->base_tokens->tokens[spec_e], &st_m);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!st_m && spec_e + 1 < semi) {
              int sp_id = 0;
              rc = c_low_is_ident_tok(&tree->base_tokens->tokens[spec_e],
                                      &sp_id);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (sp_id) {
                if (tree->base_tokens->tokens[spec_e + 1].kind ==
                    CDD_TOKEN_STAR) {
                  st_m = 1;
                } else {
                  rc = c_low_is_ident_tok(
                      &tree->base_tokens->tokens[spec_e + 1], &st_m);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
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
            return rc;
        }
        if (spec_e >= semi)
          continue;

        rc = c_low_format_hoisted_decl_slice(tree->base_tokens->tokens, init_s,
                                             spec_e, NULL, 0, 0, 0, (size_t)-1,
                                             0, &base_ty_ptr);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_format_hoisted_decl_slice(tree->base_tokens->tokens, init_s,
                                             spec_e, NULL, 1, 0, 0, (size_t)-1,
                                             0, &base_ty_nonconst);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(base_ty_ptr);
          return rc;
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
                if (strcmp(blk_vars[depth - 1][vi], orig_nm) == 0) {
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
                  if (ck == blk_lb)
                    continue;
                  if (ck == i) {
                    ck = body_end - 1;
                    continue;
                  }
                  ctk = &tree->base_tokens->tokens[ck];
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
                    rc = c_low_tok_is_type_starter(
                        ctx, &tree->base_tokens->tokens[rk + 2], &in_ty);
                    if (rc != CDD_C_SUCCESS)
                      goto for_cleanup;
                    if (in_ty) {
                      size_t sk2;
                      while (tree->base_tokens->tokens[isemi].kind !=
                             CDD_TOKEN_SEMICOLON)
                        isemi++;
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
                  CDD_SNPRINTF(blk_vars[depth - 1][blk_var_cnt[depth - 1]++],
                               CDD_FOR_VAR_NAME_CAP, "%s", orig_nm);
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
          rc = c_low_insert_hoisted_pair(tree, blk_stack[depth - 1],
                                         blk_alt_stack[depth - 1],
                                         hoist_sb.data);
          if (rc != CDD_C_SUCCESS)
            goto for_cleanup;
          rc = c_low_replace_span(tree, init_s, semi - 1,
                                  asgn_sb.data ? asgn_sb.data : "");
          if (rc != CDD_C_SUCCESS)
            goto for_cleanup;
        }
      for_cleanup:
        C_CDD_FREE(base_ty_ptr);
        C_CDD_FREE(base_ty_nonconst);
        rc = (cdd_c_error_t)((int)rc | (int)c_low_sb_free(&hoist_sb));
        rc = (cdd_c_error_t)((int)rc | (int)c_low_sb_free(&asgn_sb));
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }

  /* Pass 2: Hoist mid-block variable declarations inside `{ ... }` blocks */
  {
    size_t bi;
    for (bi = 0; bi < tree->base_tokens->size; bi++) {
      if (tree->base_tokens->tokens[bi].length > 0 &&
          tree->base_tokens->tokens[bi].kind == CDD_TOKEN_LBRACE && bi > 0) {
        enum cdd_token_kind_t prev_k = tree->base_tokens->tokens[bi - 1].kind;
        size_t br_end = 0;
        size_t alt_bi = 0;
        size_t ap;
        size_t cur;
        int blk_pp = 0;
        int seen_exec = (memchr(tree->base_tokens->tokens[bi].start, '=',
                                tree->base_tokens->tokens[bi].length) != NULL)
                            ? 1
                            : 0;
        struct c_low_strbuf_t hty_sb;
        struct c_low_strbuf_t hall_sb;
        struct c_low_macro_tab_t local_defs;

        if (prev_k == CDD_TOKEN_ASSIGN || prev_k == CDD_TOKEN_COMMA ||
            prev_k == CDD_TOKEN_STRING)
          continue;
        if (prev_k == CDD_TOKEN_IDENTIFIER ||
            prev_k == CDD_TOKEN_KEYWORD_STRUCT) {
          int is_agg = 0;
          rc = c_low_tok_is_agg_kw(&tree->base_tokens->tokens[bi - 1], &is_agg);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_agg && bi >= 2) {
            rc = c_low_tok_is_agg_kw(&tree->base_tokens->tokens[bi - 2],
                                     &is_agg);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (is_agg)
            continue;
        }

        rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, bi,
                                        tree->base_tokens->size, &br_end);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (br_end >= tree->base_tokens->size || br_end <= bi + 1)
          continue;
        for (ap = 0; ap < 16; ap++) {
          if (alt_pairs[ap].lb_else == bi)
            alt_bi = alt_pairs[ap].lb_if;
        }

        memset(&hty_sb, 0, sizeof(hty_sb));
        memset(&hall_sb, 0, sizeof(hall_sb));
        memset(&local_defs, 0, sizeof(local_defs));
        cur = bi + 1;
        while (cur < br_end) {
          /* Skip empty wiped tokens and standalone preprocessor directives,
             recording mid-block `#define` / `#undef` so hoisted declarations
             never reference a `#define` above its definition! */
          while (cur < br_end) {
            if (tree->base_tokens->tokens[cur].length > 0) {
              int cur_pp = 0;
              enum cdd_token_kind_t pk = tree->base_tokens->tokens[cur].kind;
              rc = c_low_is_pp_tok(&tree->base_tokens->tokens[cur], &cur_pp);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;
              if (!cur_pp)
                break;
              if (pk == CDD_TOKEN_PREPROC_IFDEF ||
                  pk == CDD_TOKEN_PREPROC_IFNDEF) {
                blk_pp++;
              } else if (pk == CDD_TOKEN_PREPROC_ENDIF && blk_pp > 0) {
                blk_pp--;
              } else if (pk == CDD_TOKEN_PREPROC_DEFINE) {
                rc = c_low_add_define_tok(&local_defs,
                                          &tree->base_tokens->tokens[cur], cur);
                if (rc != CDD_C_SUCCESS)
                  goto blk_cleanup;
              } else {
                rc = c_low_remove_undef_tok(&local_defs,
                                            &tree->base_tokens->tokens[cur]);
                if (rc != CDD_C_SUCCESS)
                  goto blk_cleanup;
              }
            }
            cur++;
          }
          if (cur >= br_end)
            break;

          if (tree->base_tokens->tokens[cur].kind == CDD_TOKEN_LBRACE) {
            seen_exec = 1;
            rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, cur,
                                            br_end, &cur);
            if (rc != CDD_C_SUCCESS)
              goto blk_cleanup;
            cur++;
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
                } else {
                  const cdd_token_t *s0 = &tree->base_tokens->tokens[st_s];
                  int is_agg0 = 0;
                  rc = c_low_tok_is_agg_kw(s0, &is_agg0);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  rc = c_low_find_matching_rbrace(tree->base_tokens->tokens,
                                                  st_e, br_end, &st_e);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  if (st_e < br_end)
                    st_e++;
                  if (!(is_agg0 || (s0->length == 7 &&
                                    memcmp(s0->start, "typedef", 7) == 0))) {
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
              seen_exec = 1;
              cur = has_blk_stmt ? st_e : (st_e + 1);
              continue;
            }

            {
              const cdd_token_t *ft = &tree->base_tokens->tokens[st_s];
              int is_decl = 0;
              int is_static_or_td = 0;
              int is_type_def = 0;
              int ft_is_agg = 0;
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
              } else if (blk_pp == 0) {
                int nonconst_c89_agg = 0;
                if (!seen_exec && ctx->is_iso_c89 && !is_static_or_td) {
                  size_t ak;
                  int in_agg_b = 0;
                  for (ak = st_s; ak < st_e; ak++) {
                    if (tree->base_tokens->tokens[ak].kind ==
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
                  }
                }
                if (!seen_exec && !nonconst_c89_agg) {
                  cur = st_e + 1;
                  continue;
                }
                if (is_static_or_td) {
                  char *full_d = NULL;
                  struct c_low_strbuf_t *dst_sb =
                      is_type_def ? &hty_sb : &hall_sb;
                  rc = c_low_format_hoisted_decl_slice(
                      tree->base_tokens->tokens, st_s, st_e + 1, &local_defs, 0,
                      0, 0, (size_t)-1, 0, &full_d);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  rc = c_low_sb_append_n(dst_sb, 2, " ", full_d);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(full_d);
                    goto blk_cleanup;
                  }
                  C_CDD_FREE(full_d);
                  rc = c_low_replace_span(tree, st_s, st_e, "");
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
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

                    memset(&asgn_sb, 0, sizeof(asgn_sb));
                    rc = c_low_format_hoisted_decl_slice(
                        tree->base_tokens->tokens, st_s, sp_e, &local_defs, 0,
                        0, 0, (size_t)-1, 0, &bty_orig);
                    if (rc != CDD_C_SUCCESS)
                      goto decl_loop_fail;
                    rc = c_low_format_hoisted_decl_slice(
                        tree->base_tokens->tokens, st_s, sp_e, &local_defs, 1,
                        0, 0, (size_t)-1, 0, &bty_nonconst);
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
                          if (tk2->kind == CDD_TOKEN_LBRACKET &&
                              tree->base_tokens->tokens[k2 + 1].kind ==
                                  CDD_TOKEN_RBRACKET) {
                            is_unsized_arr = 1;
                          }
                          for (bk = k2 + 1; bk < decl_end2; bk++) {
                            if (tree->base_tokens->tokens[bk].length > 0 &&
                                tree->base_tokens->tokens[bk].start[0] == '[') {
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

                      /* Infer explicit `[N]` array bound for mid-block unsized
                         `arr[] = { ... }` declarations! */
                      if (is_unsized_arr && eq2 > 0 &&
                          tree->base_tokens->tokens[eq2 + 1].kind ==
                              CDD_TOKEN_LBRACE) {
                        size_t ck = eq2 + 2;
                        size_t rbk_nz = 0;
                        size_t rbk;
                        int cnt = 0;
                        rc = c_low_prev_nz(tree->base_tokens->tokens, de2,
                                           &rbk_nz);
                        if (rc != CDD_C_SUCCESS)
                          goto decl_loop_fail;
                        rbk = rbk_nz - 1;
                        while (ck < rbk) {
                          size_t ce = 0;
                          int is_sep = 0;
                          rc = c_low_is_init_sep_or_pp(
                              &tree->base_tokens->tokens[ck], &is_sep);
                          if (rc != CDD_C_SUCCESS)
                            goto decl_loop_fail;
                          if (is_sep) {
                            ck++;
                            continue;
                          }
                          rc = c_low_scan_init_item_end(
                              tree->base_tokens->tokens, ck, rbk, 1, &ce);
                          if (rc != CDD_C_SUCCESS)
                            goto decl_loop_fail;
                          cnt++;
                          rc = c_low_step_past_comma(tree->base_tokens->tokens,
                                                     ce, rbk, &ck);
                          if (rc != CDD_C_SUCCESS)
                            goto decl_loop_fail;
                        }
                        inferred_arr_n = (cnt > 0) ? cnt : 1;
                      }

                      rc = c_low_format_hoisted_decl_slice(
                          tree->base_tokens->tokens, ds2, decl_end2,
                          &local_defs, 0,
                          (eq2 > 0 && has_star2 && fnm2) ? (last_star2 + 1) : 0,
                          (eq2 > 0 && has_star2 && fnm2) ? nm2 : 0,
                          is_unsized_arr ? first_lbr2 : (size_t)-1,
                          inferred_arr_n, &decl_part);
                      if (rc != CDD_C_SUCCESS)
                        goto decl_loop_fail;

                      /* `char s[] = "literal";` -> hoist with string init */
                      if (is_unsized_arr && !has_second_lbr && eq2 > 0 &&
                          tree->base_tokens->tokens[eq2 + 1].kind ==
                              CDD_TOKEN_STRING) {
                        char *rhs2 = NULL;
                        rc = c_low_slice_text_dup(tree->base_tokens->tokens,
                                                  eq2 + 1, de2, &rhs2);
                        if (rc != CDD_C_SUCCESS) {
                          C_CDD_FREE(decl_part);
                          goto decl_loop_fail;
                        }
                        rc = c_low_sb_append_n(&hall_sb, 7, " ", bty_orig, " ",
                                               decl_part, " = ", rhs2, ";");
                        if (rc != CDD_C_SUCCESS) {
                          C_CDD_FREE(rhs2);
                          C_CDD_FREE(decl_part);
                          goto decl_loop_fail;
                        }
                        C_CDD_FREE(rhs2);
                        C_CDD_FREE(decl_part);
                        ds2 = (de2 < st_e) ? (de2 + 1) : de2;
                        continue;
                      }

                      if (decl_part[0] != '\0') {
                        const char *eff_bty =
                            (eq2 > 0 && !has_star2 && first_lbr2 == (size_t)-1)
                                ? bty_nonconst
                                : bty_orig;
                        rc = c_low_sb_append_n(&hall_sb, 5, " ", eff_bty, " ",
                                               decl_part, ";");
                        if (rc != CDD_C_SUCCESS) {
                          C_CDD_FREE(decl_part);
                          goto decl_loop_fail;
                        }
                      }

                      if (eq2 > 0 && fnm2 && eq2 + 1 < de2) {
                        if (tree->base_tokens->tokens[eq2 + 1].kind ==
                                CDD_TOKEN_LBRACE ||
                            (tree->base_tokens->tokens[eq2 + 1].length > 0 &&
                             tree->base_tokens->tokens[eq2 + 1].start[0] ==
                                 '{')) {
                          char vnm[96];
                          const char *arr_d = strchr(decl_part, '[');
                          rc = c_low_slice_text(tree->base_tokens->tokens, nm2,
                                                nm2 + 1, vnm, sizeof(vnm));
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }

                          /* Check if 1D array of scalar/pointer expressions
                             (`formats[] = {"a", "b"}`, `a[] = {1, 2, 3}`):
                             emit direct element assignments `vnm[k] = val;`! */
                          if (arr_d && !has_second_lbr &&
                              tree->base_tokens->tokens[eq2 + 1].kind ==
                                  CDD_TOKEN_LBRACE) {
                            size_t rbk_nz = 0;
                            size_t rbk;
                            size_t ck;
                            int has_sub_brace = 0, epd = 0;
                            rc = c_low_prev_nz(tree->base_tokens->tokens, de2,
                                               &rbk_nz);
                            if (rc != CDD_C_SUCCESS) {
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
                                  C_CDD_FREE(decl_part);
                                  goto decl_loop_fail;
                                }
                                rc = c_low_slice_text_dup(
                                    tree->base_tokens->tokens, ek, ee, &iv);
                                if (rc != CDD_C_SUCCESS) {
                                  C_CDD_FREE(decl_part);
                                  goto decl_loop_fail;
                                }
                                if (iv[0] != '\0') {
                                  rc = c_low_sb_append_n(
                                      &asgn_sb, 3, asgn_sb.len > 0 ? " " : "",
                                      vnm, "[");
                                  if (rc != CDD_C_SUCCESS) {
                                    C_CDD_FREE(iv);
                                    C_CDD_FREE(decl_part);
                                    goto decl_loop_fail;
                                  }
                                  rc = c_low_sb_append_int(&asgn_sb, eidx++);
                                  if (rc != CDD_C_SUCCESS) {
                                    C_CDD_FREE(iv);
                                    C_CDD_FREE(decl_part);
                                    goto decl_loop_fail;
                                  }
                                  rc = c_low_sb_append_n(&asgn_sb, 3,
                                                         "] = ", iv, ";");
                                  if (rc != CDD_C_SUCCESS) {
                                    C_CDD_FREE(iv);
                                    C_CDD_FREE(decl_part);
                                    goto decl_loop_fail;
                                  }
                                }
                                C_CDD_FREE(iv);
                                ek = (ee < rbk) ? (ee + 1) : ee;
                              }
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
                                C_CDD_FREE(decl_part);
                                goto decl_loop_fail;
                              }
                              if (pfx_l > 0) {
                                rc = c_low_sb_append_len(&asgn_sb, decl_part,
                                                         pfx_l);
                                if (rc != CDD_C_SUCCESS) {
                                  C_CDD_FREE(rhs2);
                                  C_CDD_FREE(decl_part);
                                  goto decl_loop_fail;
                                }
                              }
                              rc = c_low_sb_append_n(
                                  &asgn_sb, 25, ag_nm, arr_d, " = ", rhs2,
                                  "; unsigned int ", k_nm, "; for (", k_nm,
                                  " = 0; ", k_nm, " < (unsigned int)(sizeof(",
                                  vnm, ") / sizeof(", vnm, "[0])); ", k_nm,
                                  "++) ", vnm, "[", k_nm, "] = ", ag_nm, "[",
                                  k_nm, "]; }");
                              if (rc != CDD_C_SUCCESS) {
                                C_CDD_FREE(rhs2);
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
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          in_place_wiped = 1;
                        } else {
                          char *rhs2 = NULL;
                          rc = c_low_slice_text_dup(tree->base_tokens->tokens,
                                                    eq2 + 1, de2, &rhs2);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          if (asgn_sb.len > 0) {
                            rc = c_low_sb_append(&asgn_sb, " ");
                            if (rc != CDD_C_SUCCESS) {
                              C_CDD_FREE(rhs2);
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
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          rc = c_low_sb_append_n(&asgn_sb, 3, " = ", rhs2, ";");
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(rhs2);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          C_CDD_FREE(rhs2);
                        }
                      }
                      C_CDD_FREE(decl_part);
                      ds2 = (de2 < st_e) ? (de2 + 1) : de2;
                    }

                    if (!in_place_wiped) {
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
                      rc = c_low_replace_span(tree, st_s, st_e,
                                              asgn_sb.data ? asgn_sb.data : "");
                      if (rc != CDD_C_SUCCESS)
                        goto decl_loop_fail;
                    }
                  decl_loop_fail:
                    C_CDD_FREE(bty_orig);
                    C_CDD_FREE(bty_nonconst);
                    rc =
                        (cdd_c_error_t)((int)rc | (int)c_low_sb_free(&asgn_sb));
                    if (rc != CDD_C_SUCCESS)
                      goto blk_cleanup;
                  }
                }
              }
            }
            cur = st_e + 1;
          }
        }

        if (hall_sb.len > 0) {
          rc = c_low_insert_hoisted_pair(tree, bi, alt_bi, hall_sb.data);
          if (rc != CDD_C_SUCCESS)
            goto blk_cleanup;
        }
        if (hty_sb.len > 0) {
          rc = c_low_insert_hoisted_pair(tree, bi, alt_bi, hty_sb.data);
          if (rc != CDD_C_SUCCESS)
            goto blk_cleanup;
        }
      blk_cleanup:
        rc = (cdd_c_error_t)((int)rc | (int)c_low_macro_tab_free(&local_defs));
        rc = (cdd_c_error_t)((int)rc | (int)c_low_sb_free(&hty_sb));
        rc = (cdd_c_error_t)((int)rc | (int)c_low_sb_free(&hall_sb));
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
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
 * @brief Lowers Legacy MSVC / C89 keywords (`inline`, `__func__`, `_Alignas`,
 * `_Alignof`, `_Noreturn`, `_Static_assert`), `< 1400` `UI64`/`I64` suffixes,
 * `//` comments, and `%zu`/`%lld` format specifiers.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_lower_legacy_dialect(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  int brace_d = 0;
  char cur_fn[128];
  int legacy_fmt =
      (ctx->config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY &&
       (ctx->config->msvc_ver == 0 || ctx->config->msvc_ver < 1900));
  int legacy_i64_sfx =
      (ctx->config->msvc_ver > 0 && ctx->config->msvc_ver < 1400);
  cdd_c_error_t rc;

  cur_fn[0] = '\0';

  rc = c_low_convert_node_comments(tree, tree->root);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    if (t->kind == CDD_TOKEN_LBRACE) {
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
      if (t->length == 6 && memcmp(t->start, "inline", 6) == 0) {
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
      } else if (t->length == 9 && memcmp(t->start, "_Noreturn", 9) == 0) {
        const char *nr = ctx->is_msvc ? "__declspec(noreturn)" : "";
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, nr,
                                     strlen(nr));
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
          char cond_s[256], sa_repl[384];
          size_t c_end = comma0 ? comma0 : rp;
          rc = c_low_slice_text(tree->base_tokens->tokens, i + 2, c_end, cond_s,
                                sizeof(cond_s));
          if (rc != CDD_C_SUCCESS)
            return rc;
          CDD_SNPRINTF(sa_repl, sizeof(sa_repl),
                       "typedef char __cdd_sa_%d[(%s) ? 1 : -1]", ++ctx->sa_idx,
                       cond_s);
          rc = c_low_replace_span(tree, i, rp, sa_repl);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rp;
        }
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
  cdd_c_error_t rc;
  rc = c_lower_anon_aggregates(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_lower_compound_literals(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_lower_designated_inits(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_lower_legacy_dialect(ctx);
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
    rc = c_lower_designated_inits(&ctx);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

cleanup:;
  return cdd_c_keep_err(rc, cdd_cst_scope_env_free(ctx.sem_env));
}
