/**
 * @file gnu_standardizer_types_noreturn.c
 * @brief `_Noreturn` / `noreturn` placement normalization, terminal noreturn
 * caller fallback synthesis, and `weak`/`ifunc`/`vector_size` lowering.
 */

/* clang-format off */
#include "gnu_standardizer_types_internal.h"
/* clang-format on */

/*
 * @brief Registers or updates a `noreturn` function in `tbl`.
 */
NO_DISCARD cdd_c_error_t gnu_nr_add(struct gnu_nr_table_t *tbl,
                                    const char *name, size_t nlen,
                                    int is_void_ret, int has_active_attr) {
  size_t i;
  size_t max_cl = sizeof(tbl->items[0].name) - 1u;
  size_t clen =
      (size_t)(nlen < max_cl) * nlen + (size_t)(nlen >= max_cl) * max_cl;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (i = 0; i < tbl->count; i++) {
    if (strlen(tbl->items[i].name) == clen &&
        memcmp(tbl->items[i].name, name, clen) == 0) {
      if (is_void_ret)
        tbl->items[i].is_void_ret = 1;
      if (has_active_attr)
        tbl->items[i].has_active_attr = 1;
      return CDD_C_SUCCESS;
    }
  }
  if (tbl->count == tbl->cap) {
    size_t ncap = (tbl->cap == 0) ? 8u : (tbl->cap * 2u);
    struct gnu_nr_fn_t *narr = (struct gnu_nr_fn_t *)C_CDD_REALLOC(
        tbl->items, ncap * sizeof(struct gnu_nr_fn_t));
    if (!narr)
      return CDD_C_ERROR_MEMORY;
    tbl->items = narr;
    tbl->cap = ncap;
  }
  memcpy(tbl->items[tbl->count].name, name, clen);
  tbl->items[tbl->count].name[clen] = '\0';
  tbl->items[tbl->count].is_void_ret = is_void_ret;
  tbl->items[tbl->count].has_active_attr = has_active_attr;
  tbl->count++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up `name[0..nlen)` in `tbl`.
 *
 * @param[in] tbl Dynamic noreturn symbol table.
 * @param[in] name Function identifier bytes.
 * @param[in] nlen Byte length of `name`.
 * @param[out] out_found Receives 1 if tracked as `noreturn`, 0 otherwise.
 * @param[out] out_active Receives 1 if active `noreturn` attribute is present.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t gnu_nr_lookup(const struct gnu_nr_table_t *tbl,
                                              const char *name, size_t nlen,
                                              int *out_found, int *out_active) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_found = 0;
  *out_active = 0;
  for (i = 0; i < tbl->count; i++) {
    if (strlen(tbl->items[i].name) == nlen &&
        memcmp(tbl->items[i].name, name, nlen) == 0) {
      *out_found = 1;
      *out_active = tbl->items[i].has_active_attr;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans included header source text for `noreturn` / `_Noreturn` /
 * `__dead2` function declarations and records them in `tbl`.
 *
 * @param[in] src Header text buffer.
 * @param[in] is_msvc Non-zero when targeting MSVC.
 * @param[in] active_void Non-zero if void noreturn is active on target.
 * @param[in] active_nonvoid Non-zero if non-void noreturn is active on target.
 * @param[in,out] tbl Noreturn table to populate.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
gnu_scan_hdr_noreturn_text(const char *src, int is_msvc, int active_void,
                           int active_nonvoid, struct gnu_nr_table_t *tbl) {
  static const char *const k_markers[] = {"noreturn", "_Noreturn", "__dead2"};
  size_t mi;
  cdd_c_error_t rc;
  for (mi = 0; mi < sizeof(k_markers) / sizeof(k_markers[0]); mi++) {
    const char *hit = src;
    size_t mlen = strlen(k_markers[mi]);
    while ((hit = strstr(hit, k_markers[mi])) != NULL) {
      const char *stmt_s = hit;
      const char *stmt_e = hit + mlen;
      while (stmt_s > src && stmt_s[-1] != ';' && stmt_s[-1] != '}' &&
             stmt_s[-1] != '{') {
        if (stmt_s[-1] == '\n') {
          const char *ls = stmt_s - 1;
          while (ls > src && ls[-1] != '\n')
            ls--;
          while (*ls == ' ' || *ls == '\t')
            ls++;
          if (*ls == '#')
            break;
        }
        stmt_s--;
      }
      while (*stmt_e != '\0' && *stmt_e != ';' && *stmt_e != '{')
        stmt_e++;
      if (*stmt_e == ';' || *stmt_e == '{') {
        /* Locate `<fn_name> (` outside `__attribute__` / `__declspec` */
        const char *q = stmt_s;
        const char *fn_s = NULL;
        size_t fn_l = 0;
        int saw_void = 0;
        int saw_star = 0;
        int is_td = 0;
        while (q < stmt_e) {
          if (*q == '*') {
            if (fn_s == NULL)
              saw_star = 1;
            q++;
            continue;
          }
          if (isalpha((unsigned char)*q) || *q == '_') {
            const char *ws = q;
            size_t wl;
            const char *nx;
            while (q < stmt_e && (isalnum((unsigned char)*q) || *q == '_'))
              q++;
            wl = (size_t)(q - ws);
            if (wl == 7 && memcmp(ws, "typedef", 7) == 0)
              is_td = 1;
            else if (fn_s == NULL && wl == 4 && memcmp(ws, "void", 4) == 0)
              saw_void = 1;
            nx = q;
            while (nx < stmt_e && isspace((unsigned char)*nx))
              nx++;
            if (*nx == '(') {
              int pd = 1;
              const char *in_p = nx + 1;
              int par_void = 0;
              int par_star = 0;
              q = nx + 1;
              while (q < stmt_e && pd > 0) {
                if (*q == '(')
                  pd++;
                else if (*q == ')')
                  pd--;
                else if (*q == '*')
                  par_star = 1;
                q++;
              }
              if ((wl == 13 && memcmp(ws, "__attribute__", 13) == 0) ||
                  (wl == 11 && memcmp(ws, "__attribute", 11) == 0) ||
                  (wl == 10 && memcmp(ws, "__declspec", 10) == 0)) {
                continue;
              }
              while (in_p + 4 <= q) {
                if (memcmp(in_p, "void", 4) == 0 &&
                    !(in_p > nx + 1 &&
                      (isalnum((unsigned char)in_p[-1]) || in_p[-1] == '_')) &&
                    !(isalnum((unsigned char)in_p[4]) || in_p[4] == '_')) {
                  par_void = 1;
                  break;
                }
                in_p++;
              }
              fn_s = ws;
              fn_l = wl;
              if (par_void && *q != ';') {
                const char *af = q;
                while (af < stmt_e && isspace((unsigned char)*af))
                  af++;
                if (isalpha((unsigned char)*af) || *af == '_' || *af == '*') {
                  saw_void = 1;
                  if (par_star)
                    saw_star = 1;
                }
              }
              continue;
            }
            continue;
          }
          q++;
        }
        if (!is_td && fn_s != NULL) {
          int is_v = (saw_void && !saw_star) ? 1 : 0;
          int act = is_msvc ? (is_v ? active_void : 0)
                            : (is_v ? active_void : active_nonvoid);
          rc = gnu_nr_add(tbl, fn_s, fn_l, is_v, act);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      hit += mlen;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Collects `noreturn` prototypes from headers included by `tree` across
 * `tree->source_dir` and `cfg->include_dirs` (up to 2 hops).
 */
NO_DISCARD cdd_c_error_t gnu_collect_included_noreturns(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *cfg, int is_msvc,
    int active_void, int active_nonvoid, struct gnu_nr_table_t *tbl) {
  static const char *const k_std_nr[] = {
      "exit",    "_exit",      "_Exit",     "abort",   "quick_exit",
      "longjmp", "siglongjmp", "thrd_exit", "_assert", "__assert_fail"};
  size_t i;
  cdd_c_error_t rc;

  for (i = 0; i < sizeof(k_std_nr) / sizeof(k_std_nr[0]); i++) {
    rc = gnu_nr_add(tbl, k_std_nr[i], strlen(k_std_nr[i]), 1, 1);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (!tree->source_dir && !(cfg->include_dirs && cfg->num_include_dirs > 0)) {
    return CDD_C_SUCCESS;
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    const cdd_token_t *tk = &tree->base_tokens->tokens[i];
    const char *raw;
    size_t p;
    if (tk->kind != CDD_TOKEN_PREPROC_INCLUDE)
      continue;
    raw = (const char *)tk->start;
    for (p = 0; p < tk->length; p++) {
      if (raw[p] == '"' || raw[p] == '<') {
        int is_q = (raw[p] == '"');
        char end_c = is_q ? '"' : '>';
        const char *q2 =
            (const char *)memchr(raw + p + 1, end_c, tk->length - (p + 1));
        if (q2 != NULL && q2 > raw + p + 1) {
          char rel[128];
          size_t rl = (size_t)(q2 - (raw + p + 1));
          size_t use_cur = (is_q && tree->source_dir != NULL) ? 1u : 0u;
          size_t n_inc = cfg->include_dirs ? cfg->num_include_dirs : 0u;
          size_t di;
          if (rl >= sizeof(rel))
            rl = sizeof(rel) - 1;
          memcpy(rel, raw + p + 1, rl);
          rel[rl] = '\0';
          for (di = 0; di < use_cur + n_inc; di++) {
            const char *dp = (use_cur && di == 0)
                                 ? tree->source_dir
                                 : cfg->include_dirs[di - use_cur];
            char *joined = NULL;
            char *hsrc = NULL;
            size_t hsz = 0;
            if (!dp || dp[0] == '\0')
              continue;
            rc = fs_path_join(dp, rel, &joined);
            if (rc != CDD_C_SUCCESS)
              return rc;
#if defined(_MSC_VER)
            if (_access(joined, 0) == 0) {
#else
            if (access(joined, F_OK) == 0) {
#endif
              rc = read_to_file(joined, "rb", &hsrc, &hsz);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(joined);
                return rc;
              }
              C_CDD_FREE(joined);
              rc = gnu_scan_hdr_noreturn_text(hsrc, is_msvc, active_void,
                                              active_nonvoid, tbl);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(hsrc);
                return rc;
              }
              C_CDD_FREE(hsrc);
              break;
            }
            C_CDD_FREE(joined);
          }
        }
        break;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Normalizes standalone `_Noreturn` tokens (ensuring postfix `_Noreturn`
 * is always moved to leading declaration-specifier position and `C4646` is
 * avoided on non-`void` MSVC functions) and synthesizes guarded fallback
 * `__assume(0);` / `return (T)0;` after terminal calls to tracked `noreturn`
 * functions inside non-`void` callers.
 */
NO_DISCARD cdd_c_error_t gnu_normalize_noreturn_and_callers(
    cdd_cst_tree_t *tree, int is_msvc, int is_iso_c89, int is_iso_c99,
    int with_awm, struct gnu_nr_table_t *tbl) {
  size_t i;
  size_t total = tree->base_tokens->size;
  int active_void = (!is_iso_c89 && (!is_iso_c99 || with_awm)) ? 1 : 0;
  int active_nonvoid =
      (!is_msvc && !is_iso_c89 && (!is_iso_c99 || with_awm)) ? 1 : 0;
  cdd_c_error_t rc;

  /* Pass 1: Normalize standalone `_Noreturn` keyword tokens */
  for (i = 0; i < total; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    size_t decl_idx;
    struct gnu_decl_attr_info_t dinfo;
    const char *lead_str = "";

    if (t->kind != CDD_TOKEN_IDENTIFIER || t->length != 9 ||
        memcmp(t->start, "_Noreturn", 9) != 0) {
      continue;
    }
    decl_idx = i;
    rc = gnu_find_decl_start(tree->base_tokens->tokens, i, &decl_idx);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = gnu_inspect_decl_context(tree->base_tokens->tokens, total, decl_idx,
                                  &dinfo);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (dinfo.is_fn_decl && !dinfo.is_typedef) {
      const cdd_token_t *fnt = &tree->base_tokens->tokens[dinfo.fn_name_idx];
      rc = gnu_nr_add(tbl, (const char *)fnt->start, fnt->length,
                      dinfo.is_void_fn,
                      dinfo.is_void_fn ? active_void : active_nonvoid);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }

    if (dinfo.is_typedef) {
      lead_str = "";
    } else if (is_msvc) {
      lead_str =
          (!dinfo.is_fn_decl || dinfo.is_void_fn) ? "__declspec(noreturn)" : "";
    } else if (is_iso_c89) {
      lead_str = "";
    } else if (is_iso_c99) {
      if (with_awm) {
        lead_str = dinfo.is_void_fn
                       ? "\n#if defined(__GNUC__) || defined(__clang__)\n"
                         "__attribute__((__noreturn__))\n"
                         "#elif defined(_MSC_VER)\n__declspec(noreturn)\n"
                         "#elif defined(__STDC_VERSION__) && "
                         "__STDC_VERSION__ >= 201112L\n_Noreturn\n#endif\n"
                       : "\n#if defined(__GNUC__) || defined(__clang__)\n"
                         "__attribute__((__noreturn__))\n"
                         "#elif defined(__STDC_VERSION__) && "
                         "__STDC_VERSION__ >= 201112L\n_Noreturn\n#endif\n";
      } else {
        lead_str = "";
      }
    } else {
      lead_str = "_Noreturn";
    }

    if (dinfo.is_fn_decl && i > dinfo.fn_lparen_idx) {
      /* Postfix `_Noreturn` (`void exraise(int) _Noreturn;`) -> move leading */
      rc = replace_token_with_text(tree, t, t->kind, "", 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (lead_str[0] != '\0') {
        char pbuf[320];
        CDD_SNPRINTF(pbuf, sizeof(pbuf), "%s ", lead_str);
        rc = gnu_prepend_tok(tree, &tree->base_tokens->tokens[decl_idx], pbuf);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    } else if (strcmp(lead_str, "_Noreturn") != 0) {
      rc =
          replace_token_with_text(tree, t, t->kind, lead_str, strlen(lead_str));
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  /* Pass 2: Synthesize fallback `__assume(0);` / `return (T)0;` after terminal
     calls to tracked `noreturn` functions inside non-`void` callers */
  for (i = 0; i < total; i++) {
    struct gnu_decl_attr_info_t fn_info;
    size_t body_lb;
    size_t body_rb;
    int bd;
    char ret_ty[128];
    int ret_is_agg = 0;
    size_t k;

    if (tree->base_tokens->tokens[i].kind != CDD_TOKEN_LBRACE || i < 3)
      continue;
    /* Check if `{` opens a function definition body */
    {
      size_t decl_s = i;
      rc = gnu_find_decl_start(tree->base_tokens->tokens, i, &decl_s);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = gnu_inspect_decl_context(tree->base_tokens->tokens, total, decl_s,
                                    &fn_info);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!fn_info.is_fn_decl || !fn_info.has_fn_body || fn_info.end_idx != i) {
        continue;
      }
    }

    body_lb = i;
    bd = 1;
    body_rb = body_lb + 1;
    while (body_rb < total) {
      if (tree->base_tokens->tokens[body_rb].kind == CDD_TOKEN_LBRACE)
        bd++;
      else if (tree->base_tokens->tokens[body_rb].kind == CDD_TOKEN_RBRACE)
        bd--;
      if (bd == 0)
        break;
      body_rb++;
    }
    if (body_rb >= total) {
      i = body_rb;
      continue;
    }

    /* Elide unreachable `va_end(ap);` or `return ...;` statements immediately
       following a standalone call to a tracked `noreturn` function before `}`
       (`C4702`) */
    for (k = body_lb + 1; k + 3 < body_rb; k++) {
      cdd_token_t *ct = &tree->base_tokens->tokens[k];
      int nr_found = 0;
      int nr_active = 0;
      size_t prev_k;
      size_t crp;
      int cpd;
      size_t semi_k;
      size_t va_k;

      if (ct->kind != CDD_TOKEN_IDENTIFIER || ct->length == 0 ||
          tree->base_tokens->tokens[k + 1].kind != CDD_TOKEN_LPAREN) {
        continue;
      }
      rc = gnu_nr_lookup(tbl, (const char *)ct->start, ct->length, &nr_found,
                         &nr_active);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!nr_found)
        continue;

      prev_k = k;
      for (;;) {
        int is_pp = 0;
        prev_k--;
        if (tree->base_tokens->tokens[prev_k].length == 0)
          continue;
        rc = gnu_is_preproc_tok(&tree->base_tokens->tokens[prev_k], &is_pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_pp)
          break;
      }
      if (tree->base_tokens->tokens[prev_k].kind != CDD_TOKEN_SEMICOLON &&
          tree->base_tokens->tokens[prev_k].kind != CDD_TOKEN_LBRACE &&
          tree->base_tokens->tokens[prev_k].kind != CDD_TOKEN_RBRACE &&
          tree->base_tokens->tokens[prev_k].kind != CDD_TOKEN_COLON) {
        continue;
      }

      cpd = 1;
      crp = k + 2;
      while (crp < body_rb) {
        if (tree->base_tokens->tokens[crp].kind == CDD_TOKEN_LPAREN)
          cpd++;
        else if (tree->base_tokens->tokens[crp].kind == CDD_TOKEN_RPAREN)
          cpd--;
        if (cpd == 0)
          break;
        crp++;
      }
      if (crp + 4 > body_rb ||
          tree->base_tokens->tokens[crp + 1].kind != CDD_TOKEN_SEMICOLON) {
        continue;
      }
      semi_k = crp + 1;
      va_k = semi_k + 1;
      while (tree->base_tokens->tokens[va_k].length == 0)
        va_k++;
      if (va_k + 4 < body_rb &&
          tree->base_tokens->tokens[va_k].kind == CDD_TOKEN_IDENTIFIER &&
          tree->base_tokens->tokens[va_k].length == 6 &&
          memcmp(tree->base_tokens->tokens[va_k].start, "va_end", 6) == 0 &&
          tree->base_tokens->tokens[va_k + 1].kind == CDD_TOKEN_LPAREN &&
          tree->base_tokens->tokens[va_k + 2].kind == CDD_TOKEN_IDENTIFIER &&
          tree->base_tokens->tokens[va_k + 3].kind == CDD_TOKEN_RPAREN &&
          tree->base_tokens->tokens[va_k + 4].kind == CDD_TOKEN_SEMICOLON) {
        size_t aft_k = va_k + 5;
        if (tree->base_tokens->tokens[aft_k].kind == CDD_TOKEN_RBRACE) {
          size_t ek;
          for (ek = va_k; ek <= va_k + 4; ek++) {
            rc = replace_token_with_text(tree, &tree->base_tokens->tokens[ek],
                                         CDD_TOKEN_OTHER, "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          k = va_k + 4;
        }
      } else if (nr_active && tree->base_tokens->tokens[va_k].kind ==
                                  CDD_TOKEN_KEYWORD_RETURN) {
        size_t rk = va_k + 1;
        int ok_ret = 0;
        while (rk < body_rb) {
          const cdd_token_t *rtk = &tree->base_tokens->tokens[rk];
          int is_pp = 0;
          if (rtk->length == 0) {
            rk++;
            continue;
          }
          rc = gnu_is_preproc_tok(rtk, &is_pp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_pp || rtk->kind == CDD_TOKEN_LBRACE ||
              rtk->kind == CDD_TOKEN_RBRACE) {
            break;
          }
          if (rtk->kind == CDD_TOKEN_SEMICOLON) {
            ok_ret = 1;
            break;
          }
          rk++;
        }
        if (ok_ret) {
          size_t aft_k = rk + 1;
          if (tree->base_tokens->tokens[aft_k].kind == CDD_TOKEN_RBRACE) {
            size_t ek;
            for (ek = va_k; ek <= rk; ek++) {
              rc = replace_token_with_text(tree, &tree->base_tokens->tokens[ek],
                                           CDD_TOKEN_OTHER, "", 0);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            k = rk;
          }
        }
      }
    }

    if (fn_info.is_void_fn) {
      i = body_rb;
      continue;
    }

    /* Extract clean return type string of this non-`void` caller */
    {
      static const char *const k_skip_specs[] = {
          "static",   "extern",     "inline",        "STATIC",
          "__inline", "__inline__", "__forceinline", "_Noreturn"};
      size_t rp_w = 0;
      size_t rk;
      ret_ty[0] = '\0';
      for (rk = fn_info.full_decl_idx; rk < fn_info.fn_name_idx; rk++) {
        const cdd_token_t *rtk = &tree->base_tokens->tokens[rk];
        int is_pp = 0;
        int skip_sp = 0;
        size_t si;
        if (rtk->length == 0)
          continue;
        rc = gnu_is_preproc_tok(rtk, &is_pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_pp)
          continue;
        for (si = 0; si < sizeof(k_skip_specs) / sizeof(k_skip_specs[0]);
             si++) {
          size_t kl = strlen(k_skip_specs[si]);
          if (rtk->length == kl &&
              memcmp(rtk->start, k_skip_specs[si], kl) == 0) {
            skip_sp = 1;
            break;
          }
        }
        if (skip_sp ||
            (rtk->length >= 10 && memcmp(rtk->start, "__declspec", 10) == 0)) {
          if (rtk->length == 10 && rk + 1 < fn_info.fn_name_idx &&
              tree->base_tokens->tokens[rk + 1].kind == CDD_TOKEN_LPAREN) {
            int dpd = 0;
            rk++;
            for (;;) {
              if (tree->base_tokens->tokens[rk].kind == CDD_TOKEN_LPAREN)
                dpd++;
              else if (tree->base_tokens->tokens[rk].kind == CDD_TOKEN_RPAREN) {
                dpd--;
                if (dpd == 0)
                  break;
              }
              rk++;
            }
          }
          continue;
        }
        if ((rtk->kind == CDD_TOKEN_KEYWORD_STRUCT ||
             (rtk->length == 5 && memcmp(rtk->start, "union", 5) == 0))) {
          ret_is_agg = 1;
        }
        if (rtk->kind == CDD_TOKEN_STAR)
          ret_is_agg = 0;
        rc = gnu_buf_cat_len(ret_ty, sizeof(ret_ty), &rp_w,
                             rtk->kind != CDD_TOKEN_STAR,
                             (const char *)rtk->start, rtk->length);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (ret_ty[0] == '\0') {
        CDD_SNPRINTF(ret_ty, sizeof(ret_ty), "int");
      }
      if (!is_msvc) {
        size_t di;
        int ret_may_be_void = 0;
        for (di = 0; di < fn_info.full_decl_idx; di++) {
          const cdd_token_t *dt = &tree->base_tokens->tokens[di];
          if (dt->kind == CDD_TOKEN_PREPROC_DEFINE) {
            char dbuf[160];
            char mnm[64];
            char mval[64];
            char mrem[4];
            int nscan = 0;
            CDD_SNPRINTF(dbuf, sizeof(dbuf), "%.*s", (int)dt->length,
                         (const char *)dt->start);
#if defined(_MSC_VER)
            nscan = sscanf_s(dbuf, " # define %63s %63s %2s", mnm,
                             (unsigned int)sizeof(mnm), mval,
                             (unsigned int)sizeof(mval), mrem,
                             (unsigned int)sizeof(mrem));
#else
            nscan = sscanf(dbuf, " # define %63s %63s %2s", mnm, mval, mrem);
#endif
            if (nscan == 2 && strcmp(mnm, ret_ty) == 0 &&
                strcmp(mval, "void") == 0) {
              ret_may_be_void = 1;
              break;
            }
          }
        }
        if (ret_may_be_void) {
          i = body_rb;
          continue;
        }
      }
    }

    for (k = body_lb + 1; k + 2 < body_rb; k++) {
      cdd_token_t *ct = &tree->base_tokens->tokens[k];
      int nr_found = 0;
      int nr_active = 0;
      size_t crp;
      int cpd;
      size_t semi_k;
      size_t prev_k;
      size_t next_k;
      int unbraced_branch = 0;

      if (ct->kind != CDD_TOKEN_IDENTIFIER || ct->length == 0 ||
          tree->base_tokens->tokens[k + 1].kind != CDD_TOKEN_LPAREN) {
        continue;
      }
      rc = gnu_nr_lookup(tbl, (const char *)ct->start, ct->length, &nr_found,
                         &nr_active);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!nr_found || nr_active)
        continue;

      /* Verify `ct(args...);` is a standalone call statement */
      prev_k = k;
      for (;;) {
        int is_pp = 0;
        prev_k--;
        if (tree->base_tokens->tokens[prev_k].length == 0)
          continue;
        rc = gnu_is_preproc_tok(&tree->base_tokens->tokens[prev_k], &is_pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_pp)
          break;
      }
      {
        const cdd_token_t *ptk = &tree->base_tokens->tokens[prev_k];
        if (ptk->kind == CDD_TOKEN_RPAREN ||
            ptk->kind == CDD_TOKEN_KEYWORD_ELSE) {
          unbraced_branch = 1;
        } else if (ptk->kind != CDD_TOKEN_SEMICOLON &&
                   ptk->kind != CDD_TOKEN_LBRACE &&
                   ptk->kind != CDD_TOKEN_RBRACE &&
                   ptk->kind != CDD_TOKEN_COLON) {
          continue;
        }
      }

      cpd = 1;
      crp = k + 2;
      while (crp < body_rb) {
        if (tree->base_tokens->tokens[crp].kind == CDD_TOKEN_LPAREN)
          cpd++;
        else if (tree->base_tokens->tokens[crp].kind == CDD_TOKEN_RPAREN)
          cpd--;
        if (cpd == 0)
          break;
        crp++;
      }
      if (crp + 1 >= body_rb ||
          tree->base_tokens->tokens[crp + 1].kind != CDD_TOKEN_SEMICOLON) {
        continue;
      }
      semi_k = crp + 1;

      next_k = semi_k + 1;
      while (next_k < body_rb) {
        int is_pp = 0;
        if (tree->base_tokens->tokens[next_k].length != 0) {
          rc = gnu_is_preproc_tok(&tree->base_tokens->tokens[next_k], &is_pp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_pp)
            break;
        }
        next_k++;
      }
      {
        const cdd_token_t *ntk = &tree->base_tokens->tokens[next_k];
        if (ntk->kind == CDD_TOKEN_KEYWORD_RETURN ||
            (ntk->length == 8 && memcmp(ntk->start, "__assume", 8) == 0)) {
          k = semi_k;
          continue;
        }
        /* Only emit fallback on terminal control-flow exits (`}`, `else`,
           `case`, `default`) so subsequent reachable statements never trigger
           unreachable-code diagnostics */
        if (ntk->kind != CDD_TOKEN_RBRACE &&
            ntk->kind != CDD_TOKEN_KEYWORD_ELSE &&
            !(ntk->length == 4 && memcmp(ntk->start, "case", 4) == 0) &&
            !(ntk->length == 7 && memcmp(ntk->start, "default", 7) == 0)) {
          k = semi_k;
          continue;
        }
      }

      {
        char fb[320];
        const char *pooled_fb = NULL;
        if (is_msvc) {
          CDD_SNPRINTF(fb, sizeof(fb), "; __assume(0);%s",
                       unbraced_branch ? " }" : "");
        } else if (ret_is_agg) {
          CDD_SNPRINTF(fb, sizeof(fb),
                       "; { %s __cdd_nr_z; memset(&__cdd_nr_z, 0, "
                       "sizeof(__cdd_nr_z)); return __cdd_nr_z; }%s",
                       ret_ty, unbraced_branch ? " }" : "");
        } else {
          CDD_SNPRINTF(fb, sizeof(fb), "; return (%s)0;%s", ret_ty,
                       unbraced_branch ? " }" : "");
        }
        if (unbraced_branch) {
          rc = gnu_prepend_tok(tree, ct, "{ ");
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        rc = cdd_pool_string_safe(tree, fb, &pooled_fb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, &tree->base_tokens->tokens[semi_k],
                                     CDD_TOKEN_SEMICOLON, pooled_fb,
                                     strlen(pooled_fb));
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      k = semi_k;
    }

    i = body_rb;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if a function or global definition of `sym[0..slen)` exists in
 * `tree` outside the attribute prototype ending at `proto_end_idx`.
 *
 * @param[in] tree CST tree.
 * @param[in] sym Symbol identifier bytes.
 * @param[in] slen Byte length of `sym`.
 * @param[in] proto_start_idx Start token index of current prototype.
 * @param[in] proto_end_idx End `;` token index of current prototype.
 * @param[out] out_has_def Receives 1 if defined elsewhere in TU, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t gnu_tu_has_symbol_def(
    const cdd_cst_tree_t *tree, const char *sym, size_t slen,
    size_t proto_start_idx, size_t proto_end_idx, int *out_has_def) {
  size_t i;
  int bd = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has_def = 0;
  for (i = 0; i < tree->base_tokens->size; i++) {
    const cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->kind == CDD_TOKEN_LBRACE) {
      bd++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (bd > 0)
        bd--;
      continue;
    }
    if (bd != 0 || (i >= proto_start_idx && i <= proto_end_idx))
      continue;
    if (t->kind == CDD_TOKEN_IDENTIFIER && t->length == slen &&
        memcmp(t->start, sym, slen) == 0) {
      if (i + 1 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t rp = i + 2;
        int pd = 1;
        while (rp < tree->base_tokens->size && pd > 0) {
          if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_RPAREN)
            pd--;
          rp++;
        }
        while (rp < tree->base_tokens->size &&
               tree->base_tokens->tokens[rp].length == 0) {
          rp++;
        }
        if (rp < tree->base_tokens->size &&
            tree->base_tokens->tokens[rp].kind == CDD_TOKEN_LBRACE) {
          *out_has_def = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Lowers `__attribute__((weak))` and `__attribute__((weak, alias(...)))`
 * across PE/COFF MSVC (`/alternatename:` + `__cdd_weak_default_*` /
 * `__declspec(selectany)` sentinel), `iso-c99`/`iso-c11` (`#if
 * defined(__GNUC__)` guards), and `iso-c89` / `watcom`.
 */
NO_DISCARD cdd_c_error_t gnu_apply_weak_or_alias(
    cdd_cst_tree_t *tree, const struct gnu_decl_attr_info_t *dinfo,
    size_t decl_idx, size_t attr_s, size_t attr_e, int is_msvc, int is_iso_c89,
    int has_weak, int has_noinline, const char *alias_target,
    int *io_emitted_weak_helper, char *out_inline_repl, size_t repl_cap) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  cdd_c_error_t rc;

  out_inline_repl[0] = '\0';

  if (!is_msvc) {
    if (!is_iso_c89) {
      if (alias_target[0] != '\0' && has_weak) {
        CDD_SNPRINTF(out_inline_repl, repl_cap,
                     "\n#if defined(__GNUC__) || defined(__clang__)\n"
                     "__attribute__((%s__weak__, __alias__(\"%s\")))\n#endif\n",
                     has_noinline ? "__noinline__, " : "", alias_target);
      } else if (alias_target[0] != '\0') {
        CDD_SNPRINTF(out_inline_repl, repl_cap,
                     "\n#if defined(__GNUC__) || defined(__clang__)\n"
                     "__attribute__((%s__alias__(\"%s\")))\n#endif\n",
                     has_noinline ? "__noinline__, " : "", alias_target);
      } else {
        CDD_SNPRINTF(out_inline_repl, repl_cap,
                     "\n#if defined(__GNUC__) || defined(__clang__)\n"
                     "__attribute__((%s__weak__))\n#endif\n",
                     has_noinline ? "__noinline__, " : "");
      }
    } else {
      CDD_SNPRINTF(out_inline_repl, repl_cap, "/* weak */");
    }
    return CDD_C_SUCCESS;
  }

  /* MSVC PE/COFF lowering */
  if (dinfo->is_fn_decl) {
    char sym[128];
    size_t raw_sl = toks[dinfo->fn_name_idx].length;
    size_t max_sl = sizeof(sym) - 1u;
    size_t slen = (size_t)(raw_sl < max_sl) * raw_sl +
                  (size_t)(raw_sl >= max_sl) * max_sl;
    memcpy(sym, toks[dinfo->fn_name_idx].start, slen);
    sym[slen] = '\0';

    /* Case 1: `alias("target")` (with or without `weak`) */
    if (alias_target[0] != '\0' && !dinfo->has_fn_body &&
        dinfo->end_idx < total) {
      char pragma_b[512];
      size_t tk_i;
      size_t tlen = strlen(alias_target);
      /* Un-staticize TU-local `target` so COFF `/alternatename` resolves it */
      for (tk_i = 0; tk_i + 1 < total; tk_i++) {
        if (toks[tk_i].kind == CDD_TOKEN_IDENTIFIER &&
            toks[tk_i].length == tlen &&
            memcmp(toks[tk_i].start, alias_target, tlen) == 0 &&
            toks[tk_i + 1].kind == CDD_TOKEN_LPAREN) {
          size_t sk = tk_i;
          while (sk > 0) {
            sk--;
            if (toks[sk].kind == CDD_TOKEN_SEMICOLON ||
                toks[sk].kind == CDD_TOKEN_RBRACE ||
                toks[sk].kind == CDD_TOKEN_LBRACE) {
              break;
            }
            if (toks[sk].length == 6 &&
                memcmp(toks[sk].start, "static", 6) == 0) {
              rc = replace_token_with_text(tree, &toks[sk], toks[sk].kind, "",
                                           0);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
      CDD_SNPRINTF(pragma_b, sizeof(pragma_b),
                   "\n#if defined(_M_IX86)\n"
                   "#pragma comment(linker, \"/alternatename:_%s=_%s\")\n"
                   "#else\n"
                   "#pragma comment(linker, \"/alternatename:%s=%s\")\n"
                   "#endif\n",
                   sym, alias_target, sym, alias_target);
      return gnu_append_tok(tree, &toks[dinfo->end_idx], pragma_b);
    }

    /* Case 2: Weak function definition `Ret sym(Params) { Body }` */
    if (dinfo->has_fn_body) {
      char proto[1024];
      size_t pw = 0;
      size_t pk;
      char def_nm[160];
      const char *pooled_nm = NULL;
      size_t body_rb = dinfo->end_idx + 1;
      int bd = 1;
      char pragma_b[1280];
      int is_main_fn = (strcmp(sym, "main") == 0 || strcmp(sym, "wmain") == 0);

      proto[0] = '\0';
      for (pk = decl_idx; pk <= dinfo->fn_rparen_idx; pk++) {
        const cdd_token_t *pt;
        int is_pp = 0;
        if (pk >= attr_s && pk <= attr_e)
          continue;
        pt = &toks[pk];
        if (pt->length == 0)
          continue;
        rc = gnu_is_preproc_tok(pt, &is_pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_pp)
          continue;
        if (pt->length == 6 && memcmp(pt->start, "static", 6) == 0)
          continue;
        rc = gnu_buf_cat_len(proto, sizeof(proto), &pw,
                             (pw > 0 && pt->kind != CDD_TOKEN_LPAREN &&
                              pt->kind != CDD_TOKEN_RPAREN &&
                              pt->kind != CDD_TOKEN_COMMA &&
                              proto[pw - 1] != '(' && proto[pw - 1] != '*'),
                             (const char *)pt->start, pt->length);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }

      CDD_SNPRINTF(pragma_b, sizeof(pragma_b), "%s;%s\n", proto,
                   is_main_fn
                       ? "\n#pragma comment(linker, \"/SUBSYSTEM:CONSOLE\")"
                       : "");
      rc = gnu_prepend_tok(tree, &toks[decl_idx], pragma_b);
      if (rc != CDD_C_SUCCESS)
        return rc;

      CDD_SNPRINTF(def_nm, sizeof(def_nm), "__cdd_weak_default_%s", sym);
      rc = cdd_pool_string_safe(tree, def_nm, &pooled_nm);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, &toks[dinfo->fn_name_idx],
                                   CDD_TOKEN_IDENTIFIER, pooled_nm,
                                   strlen(pooled_nm));
      if (rc != CDD_C_SUCCESS)
        return rc;

      while (body_rb < total) {
        if (toks[body_rb].kind == CDD_TOKEN_LBRACE)
          bd++;
        else if (toks[body_rb].kind == CDD_TOKEN_RBRACE)
          bd--;
        if (bd == 0)
          break;
        body_rb++;
      }
      if (body_rb < total) {
        CDD_SNPRINTF(pragma_b, sizeof(pragma_b),
                     "\n#if defined(_M_IX86)\n"
                     "#pragma comment(linker, "
                     "\"/alternatename:_%s=___cdd_weak_default_%s\")\n"
                     "#else\n"
                     "#pragma comment(linker, "
                     "\"/alternatename:%s=__cdd_weak_default_%s\")\n"
                     "#endif\n",
                     sym, sym, sym, sym);
        rc = gnu_append_tok(tree, &toks[body_rb], pragma_b);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      return CDD_C_SUCCESS;
    }

    /* Case 3: Weak extern function prototype `void optional_hook(...)` */
    if (dinfo->end_idx < total) {
      int has_tu_def = 0;
      char sentinel_b[1024];
      size_t uk;
      rc = gnu_tu_has_symbol_def(tree, sym, slen, decl_idx, dinfo->end_idx,
                                 &has_tu_def);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (has_tu_def)
        return CDD_C_SUCCESS;

      if (!*io_emitted_weak_helper) {
        rc = gnu_prepend_tok(
            tree, &toks[decl_idx],
            "#ifndef CDD_WEAK_PRESENT_DEFINED\n"
            "#define CDD_WEAK_PRESENT_DEFINED\n"
            "static __inline int __cdd_weak_present(const void *s, "
            "const void *n) {\n"
            "  const void * volatile p = s;\n"
            "  return p != n;\n}\n#endif\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
        *io_emitted_weak_helper = 1;
      }

      CDD_SNPRINTF(
          sentinel_b, sizeof(sentinel_b),
          "\n__declspec(selectany) unsigned char __cdd_weak_nil_%s = 0;\n"
          "#if defined(_M_IX86)\n"
          "#pragma comment(linker, "
          "\"/alternatename:_%s=___cdd_weak_nil_%s\")\n"
          "#else\n"
          "#pragma comment(linker, \"/alternatename:%s=__cdd_weak_nil_%s\")\n"
          "#endif\n",
          sym, sym, sym, sym, sym);
      rc = gnu_append_tok(tree, &toks[dinfo->end_idx], sentinel_b);
      if (rc != CDD_C_SUCCESS)
        return rc;

      /* Rewrite non-call value checks (`if (optional_hook)`, `optional_hook !=
         NULL`, `!optional_hook`) to `__cdd_weak_present(...)` */
      for (uk = dinfo->end_idx + 1; uk < total; uk++) {
        cdd_token_t *ut = &toks[uk];
        size_t nx = uk + 1;
        size_t pv = uk;
        char chk_b[512];
        const char *pooled_c = NULL;
        if (ut->kind != CDD_TOKEN_IDENTIFIER || ut->length != slen ||
            memcmp(ut->start, sym, slen) != 0) {
          continue;
        }
        if (nx < total && toks[nx].kind == CDD_TOKEN_LPAREN)
          continue;
        if (toks[pv - 1].kind == CDD_TOKEN_DOT ||
            toks[pv - 1].kind == CDD_TOKEN_ARROW ||
            (toks[pv - 1].length == 1 && toks[pv - 1].start[0] == '&')) {
          continue;
        }
        if (nx + 1 < total &&
            (toks[nx].kind == CDD_TOKEN_NEQ || toks[nx].kind == CDD_TOKEN_EQ) &&
            ((toks[nx + 1].length == 1 && toks[nx + 1].start[0] == '0') ||
             (toks[nx + 1].length == 4 &&
              memcmp(toks[nx + 1].start, "NULL", 4) == 0))) {
          int is_eq0 = (toks[nx].kind == CDD_TOKEN_EQ);
          CDD_SNPRINTF(chk_b, sizeof(chk_b),
                       "(%s__cdd_weak_present((const void *)(size_t)&%s, "
                       "(const void *)&__cdd_weak_nil_%s))",
                       is_eq0 ? "!" : "", sym, sym);
          rc = cdd_pool_string_safe(tree, chk_b, &pooled_c);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, ut, CDD_TOKEN_IDENTIFIER, pooled_c,
                                       strlen(pooled_c));
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, &toks[nx], toks[nx].kind, "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, &toks[nx + 1], toks[nx + 1].kind,
                                       "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
          uk = nx + 1;
          continue;
        }
        CDD_SNPRINTF(chk_b, sizeof(chk_b),
                     "(__cdd_weak_present((const void *)(size_t)&%s, "
                     "(const void *)&__cdd_weak_nil_%s))",
                     sym, sym);
        rc = cdd_pool_string_safe(tree, chk_b, &pooled_c);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, ut, CDD_TOKEN_IDENTIFIER, pooled_c,
                                     strlen(pooled_c));
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      return CDD_C_SUCCESS;
    }
  }

  /* Case 4: Weak global variable definition (`int g_wk __attribute__((weak)) =
     2;`) */
  if (!dinfo->is_fn_decl && !dinfo->is_typedef && dinfo->end_idx < total) {
    size_t var_idx = (size_t)-1;
    int has_extern = 0;
    size_t vk;
    for (vk = decl_idx; vk < dinfo->end_idx; vk++) {
      if (vk >= attr_s && vk <= attr_e)
        continue;
      if (toks[vk].kind == CDD_TOKEN_ASSIGN ||
          toks[vk].kind == CDD_TOKEN_LBRACKET) {
        break;
      }
      if (toks[vk].length == 6 && memcmp(toks[vk].start, "extern", 6) == 0) {
        has_extern = 1;
      } else if (toks[vk].kind == CDD_TOKEN_IDENTIFIER) {
        int is_tkw = 0;
        rc = gnu_is_type_kw_tok(&toks[vk], &is_tkw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_tkw)
          var_idx = vk;
      }
    }
    if (!has_extern && var_idx != (size_t)-1 && toks[var_idx].length < 96) {
      char sym[96];
      char ty_pre[256];
      size_t tw = 0;
      char ext_pre[384];
      char def_nm[140];
      const char *pooled_nm = NULL;
      char pragma_b[640];
      memcpy(sym, toks[var_idx].start, toks[var_idx].length);
      sym[toks[var_idx].length] = '\0';
      ty_pre[0] = '\0';
      for (vk = decl_idx; vk < var_idx; vk++) {
        if (vk >= attr_s && vk <= attr_e)
          continue;
        if (toks[vk].length == 0)
          continue;
        rc = gnu_buf_cat_len(ty_pre, sizeof(ty_pre), &tw,
                             toks[vk].kind != CDD_TOKEN_STAR,
                             (const char *)toks[vk].start, toks[vk].length);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (ty_pre[0] != '\0') {
        CDD_SNPRINTF(ext_pre, sizeof(ext_pre), "extern %s %s;\n", ty_pre, sym);
        rc = gnu_prepend_tok(tree, &toks[decl_idx], ext_pre);
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(def_nm, sizeof(def_nm), "__cdd_weak_default_%s", sym);
        rc = cdd_pool_string_safe(tree, def_nm, &pooled_nm);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, &toks[var_idx], CDD_TOKEN_IDENTIFIER,
                                     pooled_nm, strlen(pooled_nm));
        if (rc != CDD_C_SUCCESS)
          return rc;
        CDD_SNPRINTF(pragma_b, sizeof(pragma_b),
                     "\n#if defined(_M_IX86)\n"
                     "#pragma comment(linker, "
                     "\"/alternatename:_%s=___cdd_weak_default_%s\")\n"
                     "#else\n"
                     "#pragma comment(linker, "
                     "\"/alternatename:%s=__cdd_weak_default_%s\")\n"
                     "#endif\n",
                     sym, sym, sym, sym);
        rc = gnu_append_tok(tree, &toks[dinfo->end_idx], pragma_b);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Lowers `__attribute__((ifunc("resolver_fn")))` (`valkey/src/util.c`
 * `string2ll`) into a lazy caching C89 dispatch wrapper calling `resolver_fn()`
 * on non-ELF targets (`is_msvc`, Watcom, Mach-O, C89) and `#if
 * defined(__ELF__)` guarded fallback on `iso-c99` / `iso-c11`.
 */
NO_DISCARD cdd_c_error_t gnu_apply_ifunc_wrapper(
    cdd_cst_tree_t *tree, const struct gnu_decl_attr_info_t *dinfo,
    size_t decl_idx, size_t attr_s, size_t attr_e, const char *resolver_fn,
    int is_msvc, int is_iso_c89) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  char ret_ty[256];
  char fn_nm[128];
  char param_sig[512];
  char call_args[256];
  char *full_def = NULL;
  size_t full_cap = 5120;
  size_t rw = 0;
  size_t pw = 0;
  size_t aw = 0;
  size_t pk;
  int arg_idx = 0;
  cdd_c_error_t rc;

  if (!dinfo->is_fn_decl || dinfo->has_fn_body || dinfo->end_idx >= total) {
    return CDD_C_SUCCESS;
  }

  {
    size_t raw_nl = toks[dinfo->fn_name_idx].length;
    size_t max_nl = sizeof(fn_nm) - 1u;
    size_t nl = (size_t)(raw_nl < max_nl) * raw_nl +
                (size_t)(raw_nl >= max_nl) * max_nl;
    memcpy(fn_nm, toks[dinfo->fn_name_idx].start, nl);
    fn_nm[nl] = '\0';
  }

  ret_ty[0] = '\0';
  for (pk = decl_idx; pk < dinfo->fn_name_idx; pk++) {
    if (pk >= attr_s && pk <= attr_e)
      continue;
    if (toks[pk].length == 0)
      continue;
    if (toks[pk].length == 6 && memcmp(toks[pk].start, "extern", 6) == 0)
      continue;
    rc = gnu_buf_cat_len(ret_ty, sizeof(ret_ty), &rw,
                         toks[pk].kind != CDD_TOKEN_STAR,
                         (const char *)toks[pk].start, toks[pk].length);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (ret_ty[0] == '\0')
    CDD_SNPRINTF(ret_ty, sizeof(ret_ty), "int");

  param_sig[0] = '\0';
  call_args[0] = '\0';

  /* Parse comma-separated parameter declarations inside `( ... )` */
  if (dinfo->fn_rparen_idx == dinfo->fn_lparen_idx + 1 ||
      (dinfo->fn_rparen_idx == dinfo->fn_lparen_idx + 2 &&
       toks[dinfo->fn_lparen_idx + 1].length == 4 &&
       memcmp(toks[dinfo->fn_lparen_idx + 1].start, "void", 4) == 0)) {
    CDD_SNPRINTF(param_sig, sizeof(param_sig), "void");
  } else {
    size_t seg_s = dinfo->fn_lparen_idx + 1;
    int pd = 0;
    for (pk = seg_s; pk <= dinfo->fn_rparen_idx; pk++) {
      int at_sep = 0;
      if (pk == dinfo->fn_rparen_idx) {
        at_sep = 1;
      } else if (toks[pk].kind == CDD_TOKEN_LPAREN) {
        pd++;
      } else if (toks[pk].kind == CDD_TOKEN_RPAREN) {
        pd--;
      } else if (pd == 0 && toks[pk].kind == CDD_TOKEN_COMMA) {
        at_sep = 1;
      }
      if (at_sep) {
        size_t last_id = (size_t)-1;
        size_t tk_k;
        int has_name = 0;
        char pname[64];
        for (tk_k = seg_s; tk_k < pk; tk_k++) {
          if (toks[tk_k].kind == CDD_TOKEN_IDENTIFIER &&
              toks[tk_k].length > 0) {
            last_id = tk_k;
          }
        }
        if (last_id != (size_t)-1 && last_id > seg_s) {
          int is_tkw = 0;
          rc = gnu_is_type_kw_tok(&toks[last_id], &is_tkw);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_tkw && !(toks[last_id - 1].kind == CDD_TOKEN_KEYWORD_STRUCT ||
                           (toks[last_id - 1].length == 5 &&
                            memcmp(toks[last_id - 1].start, "union", 5) == 0) ||
                           (toks[last_id - 1].length == 4 &&
                            memcmp(toks[last_id - 1].start, "enum", 4) == 0))) {
            has_name = 1;
          }
        }
        if (arg_idx > 0) {
          rc = gnu_buf_cat_len(param_sig, sizeof(param_sig), &pw, 0, ", ", 2);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = gnu_buf_cat_len(call_args, sizeof(call_args), &aw, 0, ", ", 2);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        for (tk_k = seg_s; tk_k < pk; tk_k++) {
          int need_sp =
              (tk_k > seg_s && toks[tk_k].kind != CDD_TOKEN_RBRACKET &&
               toks[tk_k].kind != CDD_TOKEN_LBRACKET &&
               toks[tk_k - 1].kind != CDD_TOKEN_STAR);
          if (toks[tk_k].length == 0)
            continue;
          rc = gnu_buf_cat_len(param_sig, sizeof(param_sig), &pw, need_sp,
                               (const char *)toks[tk_k].start,
                               toks[tk_k].length);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (has_name) {
          size_t raw_pl = toks[last_id].length;
          size_t max_pl = sizeof(pname) - 1u;
          size_t pnl = (size_t)(raw_pl < max_pl) * raw_pl +
                       (size_t)(raw_pl >= max_pl) * max_pl;
          memcpy(pname, toks[last_id].start, pnl);
          pname[pnl] = '\0';
        } else {
          CDD_SNPRINTF(pname, sizeof(pname), "__cdd_ifp_%d", arg_idx);
          rc = gnu_buf_cat_len(param_sig, sizeof(param_sig), &pw, 1, pname,
                               strlen(pname));
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        rc = gnu_buf_cat_len(call_args, sizeof(call_args), &aw, 0, pname,
                             strlen(pname));
        if (rc != CDD_C_SUCCESS)
          return rc;
        arg_idx++;
        seg_s = pk + 1;
      }
    }
  }

  rc = gnu_malloc(full_cap, (void **)&full_def);
  if (rc != CDD_C_SUCCESS)
    return rc;

  {
    char body_def[3584];
    const char *tail_rb = "}";
    CDD_SNPRINTF(body_def, sizeof(body_def),
                 "%s %s(%s) {\n"
                 "  typedef %s (*__cdd_ifunc_%s_t)(%s);\n"
                 "  static __cdd_ifunc_%s_t __cdd_ifunc_cache_%s = "
                 "(__cdd_ifunc_%s_t)0;\n"
                 "  __cdd_ifunc_%s_t __cdd_fn = __cdd_ifunc_cache_%s;\n"
                 "  if (__cdd_fn == (__cdd_ifunc_%s_t)0) {\n"
                 "    __cdd_fn = (__cdd_ifunc_%s_t)%s();\n"
                 "    __cdd_ifunc_cache_%s = __cdd_fn;\n"
                 "  }\n"
                 "  %s__cdd_fn(%s);\n",
                 ret_ty, fn_nm, param_sig, ret_ty, fn_nm, param_sig, fn_nm,
                 fn_nm, fn_nm, fn_nm, fn_nm, fn_nm, fn_nm, resolver_fn, fn_nm,
                 dinfo->is_void_fn ? "" : "return ", call_args);
    if (is_msvc || is_iso_c89) {
      CDD_SNPRINTF(full_def, full_cap, "%s", body_def);
    } else {
      CDD_SNPRINTF(
          full_def, full_cap,
          "\n#if defined(__ELF__) && (defined(__GNUC__) || "
          "defined(__clang__)) && !defined(_WIN32) && !defined(__APPLE__)\n"
          "%s %s(%s) __attribute__((__ifunc__(\"%s\")));\n"
          "#else\n%s",
          ret_ty, fn_nm, param_sig, resolver_fn, body_def);
      tail_rb = "}\n#endif\n";
    }
    {
      const char *pooled = NULL;
      size_t wk;
      rc = cdd_pool_string_safe(tree, full_def, &pooled);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(full_def);
        return rc;
      }
      C_CDD_FREE(full_def);
      rc = replace_token_with_text(tree, &toks[decl_idx], CDD_TOKEN_IDENTIFIER,
                                   pooled, strlen(pooled));
      if (rc != CDD_C_SUCCESS)
        return rc;
      for (wk = decl_idx + 1; wk < dinfo->end_idx; wk++) {
        rc = replace_token_with_text(tree, &toks[wk], CDD_TOKEN_OTHER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = replace_token_with_text(tree, &toks[dinfo->end_idx],
                                   CDD_TOKEN_RBRACE, tail_rb, strlen(tail_rb));
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Lowers `__attribute__((vector_size(N)))` (`valkey/src/crccombine.h:6`
 * `typedef unsigned long long v2uq`) on MSVC / C89 to an `N`-byte aligned array
 * or union SIMD type instead of stripping to an 8-byte scalar.
 */
NO_DISCARD cdd_c_error_t gnu_apply_vector_size(
    cdd_cst_tree_t *tree, const struct gnu_decl_attr_info_t *dinfo,
    size_t decl_idx, size_t attr_s, size_t attr_e, const char *sz_expr,
    int is_msvc, int is_iso_c89, int is_iso_c11, int *out_handled) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  size_t name_idx = (size_t)-1;
  char elem_ty[192];
  size_t ew = 0;
  size_t k;
  int used_as_ret = 0;
  char repl[512];
  const char *pooled = NULL;
  cdd_c_error_t rc;

  *out_handled = 0;
  if (dinfo->end_idx >= total || !(is_msvc || is_iso_c89 || is_iso_c11)) {
    return CDD_C_SUCCESS;
  }

  if (is_iso_c11) {
    CDD_SNPRINTF(repl, sizeof(repl), "__attribute__((__vector_size__(%s)))",
                 sz_expr);
    rc = cdd_pool_string_safe(tree, repl, &pooled);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = replace_token_with_text(tree, &toks[attr_s], toks[attr_s].kind, pooled,
                                 strlen(pooled));
    if (rc != CDD_C_SUCCESS)
      return rc;
    for (k = attr_s + 1; k <= attr_e; k++) {
      rc = replace_token_with_text(tree, &toks[k], CDD_TOKEN_OTHER, "", 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    *out_handled = 1;
    return CDD_C_SUCCESS;
  }

  for (k = decl_idx; k < dinfo->end_idx; k++) {
    if (k >= attr_s && k <= attr_e)
      continue;
    if (toks[k].kind == CDD_TOKEN_ASSIGN || toks[k].kind == CDD_TOKEN_LBRACKET)
      break;
    if (toks[k].kind == CDD_TOKEN_IDENTIFIER && toks[k].length > 0 &&
        !(toks[k].length == 7 && memcmp(toks[k].start, "typedef", 7) == 0)) {
      name_idx = k;
    }
  }
  if (name_idx == (size_t)-1 || name_idx == decl_idx)
    return CDD_C_SUCCESS;

  elem_ty[0] = '\0';
  for (k = decl_idx; k < name_idx; k++) {
    if (k >= attr_s && k <= attr_e)
      continue;
    if (toks[k].length == 0)
      continue;
    if (toks[k].length == 7 && memcmp(toks[k].start, "typedef", 7) == 0)
      continue;
    rc = gnu_buf_cat_len(elem_ty, sizeof(elem_ty), &ew, 1,
                         (const char *)toks[k].start, toks[k].length);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (elem_ty[0] == '\0')
    return CDD_C_SUCCESS;

  /* Check if typedef name is returned by value (`TypeName fn(`) in this TU */
  if (dinfo->is_typedef) {
    size_t uk;
    for (uk = dinfo->end_idx + 1; uk + 2 < total; uk++) {
      if (toks[uk].kind == CDD_TOKEN_IDENTIFIER &&
          toks[uk].length == toks[name_idx].length &&
          memcmp(toks[uk].start, toks[name_idx].start, toks[uk].length) == 0 &&
          toks[uk + 1].kind == CDD_TOKEN_IDENTIFIER &&
          toks[uk + 2].kind == CDD_TOKEN_LPAREN) {
        used_as_ret = 1;
        break;
      }
    }
  }

  if (dinfo->is_typedef && used_as_ret) {
    if (is_msvc) {
      CDD_SNPRINTF(
          repl, sizeof(repl),
          "typedef __declspec(align(%s)) union { %s __cdd_v[(%s) / sizeof(%s)];"
          " } %.*s;",
          sz_expr, elem_ty, sz_expr, elem_ty, (int)toks[name_idx].length,
          (const char *)toks[name_idx].start);
    } else {
      CDD_SNPRINTF(repl, sizeof(repl),
                   "typedef union { %s __cdd_v[(%s) / sizeof(%s)]; } %.*s;",
                   elem_ty, sz_expr, elem_ty, (int)toks[name_idx].length,
                   (const char *)toks[name_idx].start);
    }
    rc = cdd_pool_string_safe(tree, repl, &pooled);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = replace_token_with_text(tree, &toks[decl_idx], CDD_TOKEN_IDENTIFIER,
                                 pooled, strlen(pooled));
    if (rc != CDD_C_SUCCESS)
      return rc;
    for (k = decl_idx + 1; k <= dinfo->end_idx; k++) {
      rc = replace_token_with_text(tree, &toks[k], CDD_TOKEN_OTHER, "", 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    *out_handled = 1;
    return CDD_C_SUCCESS;
  }

  if (is_msvc) {
    char al_pre[96];
    size_t tgt_i = decl_idx;
    if (dinfo->is_typedef) {
      for (k = decl_idx;; k++) {
        if (k >= attr_s && k <= attr_e)
          continue;
        if (toks[k].length == 7 && memcmp(toks[k].start, "typedef", 7) == 0)
          continue;
        if (toks[k].length > 0) {
          tgt_i = k;
          break;
        }
      }
    }
    CDD_SNPRINTF(al_pre, sizeof(al_pre), "__declspec(align(%s)) ", sz_expr);
    rc = gnu_prepend_tok(tree, &toks[tgt_i], al_pre);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  CDD_SNPRINTF(repl, sizeof(repl), "[(%s) / sizeof(%s)]", sz_expr, elem_ty);
  rc = gnu_append_tok(tree, &toks[name_idx], repl);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (k = attr_s; k <= attr_e; k++) {
    rc = replace_token_with_text(tree, &toks[k], CDD_TOKEN_OTHER, "", 0);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  *out_handled = 1;
  return CDD_C_SUCCESS;
}
