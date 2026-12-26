/**
 * @file c_lowering_inline_restrict.c
 * @brief C99/C11 inline, restrict array parameter, _Noreturn, duplicate
 * typedef, and const integer specifier lowering.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_modern_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_inline_restrict.c`. */
#define C_LOW_FILE_SALT 0x15000
#endif

/*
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
cdd_c_error_t(c_low_apply_noreturn_span)(struct c_lowering_ctx_t *ctx,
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
  if (CDD_STEP_FAIL_TRIGGERED())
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
 * @brief Lowers C99 array parameter qualifiers (`f(T a[static 16])`,
 * `f(T a[restrict 16])`, `f(T a[const N])`) and VLA parameters (`f(int n, T
 * a[n])`, `f(T a[*])`) to pointer parameters (`T *a` / `T * __restrict a`).
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_lower_array_params(struct c_lowering_ctx_t *ctx) {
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

#if defined(_M_I86) || defined(__DOS__) || defined(MSDOS)
/** @brief Maximum folded `const` scalar integers per TU (MS-DOS). */
#define CDD_MAX_FOLD_CINTS 8
/** @brief Maximum tracked C11 duplicate typedefs per TU (MS-DOS). */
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
static cdd_c_error_t c_low_scan_define_spec_body(const char *txt,
                                                 size_t txt_len,
                                                 const char *mname, size_t mlen,
                                                 int *io_is_st, int *io_is_inl);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_scan_define_spec_body`. */
#define c_low_scan_define_spec_body(txt, tl, mn, ml, st, inl)                  \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_scan_define_spec_body((txt), (tl), (mn), (ml), (st), (inl)))
#endif

/* Scans `#define` bodies in `txt[0..txt_len)` for storage/inline specifiers. */
static cdd_c_error_t(c_low_scan_define_spec_body)(const char *txt,
                                                  size_t txt_len,
                                                  const char *mname,
                                                  size_t mlen, int *io_is_st,
                                                  int *io_is_inl) {
  size_t pos = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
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

/*
 * @brief Checks if `tok` is `static`, `extern`, an uppercase storage-class
 * macro (`STATIC`, `PRIVATE`, `LOCAL`, `EXTERN`, `INTERNAL`, `HIDDEN`), or a
 * TU / `-I` header `#define` expanding to `static`/`extern`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] tok Token to inspect.
 * @param[out] out_is_st Set to 1 if storage-class specifier/macro.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t(c_low_is_storage_spec_tok)(
    struct c_lowering_ctx_t *ctx, const cdd_token_t *tok, int *out_is_st) {
  int dummy_inl = 0;
  return (c_low_classify_decl_spec_tok)(ctx, tok, out_is_st, &dummy_inl);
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

/*
 * @brief Lowers scalar `const` integer constant expressions into array bounds,
 * `case` labels, and file-scope static initializers; normalizes C99 external
 * `inline` definitions to `static __inline` without duplicating storage-class
 * macros; elides C11 duplicate identical `typedef` declarations; and lowers
 * MSVC C2124 floating-point `/ 0.0` literal divisions.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t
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
                    it->decl_node == NULL &&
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
