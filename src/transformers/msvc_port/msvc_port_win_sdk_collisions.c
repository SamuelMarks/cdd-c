/**
 * @file msvc_port_win_sdk_collisions.c
 * @brief Windows SDK macro/typedef/enum collision hygiene (`WORD`, `DWORD`,
 * `BOOL`, `CHAR`, `SHORT`, `LONG`, `min`/`max`, `eof`), Safe-CRT `_s` TU-local
 * renaming, and lexical shadow alpha-renaming.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/msvc_port_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `msvc_port_win_sdk_collisions.c`. */
#define C_LOW_FILE_SALT 0x38000
#endif

/**
 * @brief Determines whether `toks[idx]` is a C declaration of that identifier
 * (enumerator, variable, field, parameter, function, or typedef) rather than a
 * value/call reference or type-specifier usage.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] idx Index of candidate identifier token.
 * @param[in] in_enum_body Non-zero when inside `enum { ... }`.
 * @param[in] enum_bd Brace depth immediately outside `enum`.
 * @param[in] top_bd Current brace depth.
 * @param[in] top_pd Current paren depth.
 * @param[in] in_decl_stmt Non-zero if current statement started with a type
 * declaration.
 * @param[out] out_is_decl Set to 1 if `toks[idx]` declares that identifier.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_is_user_c_decl(
    const cdd_token_t *toks, size_t total, size_t idx, int in_enum_body,
    int enum_bd, int top_bd, int top_pd, int in_decl_stmt, int *out_is_decl) {
  static const char *const k_agg_kws[] = {"enum", "union"};
  static const char *const k_cvr_kws[] = {"const", "volatile", "restrict",
                                          "__restrict"};
  static const char *const k_non_ty_kws[] = {"sizeof",  "case",   "do",
                                             "while",   "for",    "switch",
                                             "typedef", "extern", "static"};
  static const char *const k_decl_pfx[] = {"union",  "enum",   "const",
                                           "static", "extern", "typedef"};
  enum cdd_token_kind_t nk;
  size_t p;
  int saw_star = 0;
  int is_ty_kw = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_decl = 0;
  if (idx == 0 || idx + 1 >= total)
    return CDD_C_SUCCESS;
  if (toks[idx - 1].kind == CDD_TOKEN_DOT ||
      toks[idx - 1].kind == CDD_TOKEN_ARROW) {
    return CDD_C_SUCCESS;
  }

  /* 1. Enumerator inside `enum { A = 1, B, ... }` */
  if (in_enum_body && top_bd == enum_bd + 1) {
    if (top_pd == 0 && (toks[idx - 1].kind == CDD_TOKEN_LBRACE ||
                        toks[idx - 1].kind == CDD_TOKEN_COMMA)) {
      *out_is_decl = 1;
    }
    return CDD_C_SUCCESS;
  }

  /* 2. Tag declaration/reference `enum IDENT` / `struct IDENT` / `union IDENT`
   */
  {
    int is_agg = (toks[idx - 1].kind == CDD_TOKEN_KEYWORD_STRUCT);
    if (!is_agg) {
      rc = msvc_tok_in_words(&toks[idx - 1], k_agg_kws, 2, &is_agg);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (is_agg) {
      *out_is_decl = 1;
      return CDD_C_SUCCESS;
    }
  }

  /* 3. Lookahead: a declared identifier must be followed by `;`, `=`, `,`, `[`,
        `)`, `(`, or `:` (never by `*` or another declarator name). */
  nk = toks[idx + 1].kind;
  if (!(nk == CDD_TOKEN_SEMICOLON || nk == CDD_TOKEN_ASSIGN ||
        nk == CDD_TOKEN_COMMA || nk == CDD_TOKEN_LBRACKET ||
        nk == CDD_TOKEN_RPAREN || nk == CDD_TOKEN_LPAREN ||
        nk == CDD_TOKEN_COLON)) {
    return CDD_C_SUCCESS;
  }

  /* Walk backwards across pointer `*` and cvr qualifiers (and `(*IDENT)`). */
  p = idx;
  if (nk == CDD_TOKEN_RPAREN && p >= 2 && toks[p - 1].kind == CDD_TOKEN_STAR &&
      toks[p - 2].kind == CDD_TOKEN_LPAREN) {
    saw_star = 1;
    p -= 2;
  } else if (nk == CDD_TOKEN_RPAREN && toks[p - 1].kind == CDD_TOKEN_LPAREN) {
    p -= 1;
  }
  while (p > 0) {
    const cdd_token_t *bt = &toks[p - 1];
    int is_cvr = 0;
    if (bt->kind == CDD_TOKEN_STAR) {
      saw_star = 1;
      p--;
      continue;
    }
    if (bt->kind == CDD_TOKEN_IDENTIFIER) {
      rc = msvc_tok_in_words(bt, k_cvr_kws, 4, &is_cvr);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_cvr) {
        p--;
        continue;
      }
    }
    break;
  }
  if (p == 0)
    return CDD_C_SUCCESS;

  /* Multi-declarator `int IN = 1, OUT = 2, OPTIONAL = 3;` */
  if (toks[p - 1].kind == CDD_TOKEN_COMMA && top_pd == 0 && in_decl_stmt &&
      nk != CDD_TOKEN_LPAREN) {
    *out_is_decl = 1;
    return CDD_C_SUCCESS;
  }

  /* Preceded by C type keyword (`int CHAR;`, `void LoadString(void)`, etc.) */
  rc = msvc_is_c_type_kw(&toks[p - 1], &is_ty_kw);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_ty_kw) {
    *out_is_decl = 1;
    return CDD_C_SUCCESS;
  }

  /* Preceded by `struct/union/enum { ... } IDENT` */
  if (toks[p - 1].kind == CDD_TOKEN_RBRACE && nk != CDD_TOKEN_LPAREN) {
    *out_is_decl = 1;
    return CDD_C_SUCCESS;
  }

  /* Preceded by `TypeName IDENT` (or `struct Tag *IDENT`) */
  if (toks[p - 1].kind == CDD_TOKEN_IDENTIFIER) {
    int is_non_ty = 0;
    rc = msvc_tok_in_words(&toks[p - 1], k_non_ty_kws,
                           sizeof(k_non_ty_kws) / sizeof(k_non_ty_kws[0]),
                           &is_non_ty);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_non_ty) {
      if (!saw_star) {
        *out_is_decl = 1;
      } else {
        int ok_pfx = (p == 1);
        if (!ok_pfx) {
          enum cdd_token_kind_t pk2 = toks[p - 2].kind;
          ok_pfx = (pk2 == CDD_TOKEN_SEMICOLON || pk2 == CDD_TOKEN_LBRACE ||
                    pk2 == CDD_TOKEN_RBRACE || pk2 == CDD_TOKEN_LPAREN ||
                    pk2 == CDD_TOKEN_COMMA || pk2 == CDD_TOKEN_KEYWORD_STRUCT ||
                    (pk2 >= CDD_TOKEN_PREPROC_INCLUDE &&
                     pk2 <= CDD_TOKEN_PREPROC_PRAGMA));
          if (!ok_pfx) {
            rc = msvc_tok_in_words(&toks[p - 2], k_decl_pfx, 6, &ok_pfx);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        if (ok_pfx) {
          *out_is_decl = 1;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_is_user_c_decl`. */
#define msvc_is_user_c_decl(toks, tot, idx, ie, eb, tb, tp, ids, out_d)        \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_is_user_c_decl((toks), (tot), (idx), (ie), (eb), (tb),    \
                                    (tp), (ids), (out_d)))
#endif

/**
 * @brief Matches `s[0..len)` against the 25 C11 Annex K / MSVC Safe-CRT `*_s`
 * function identifiers (`printf_s` .. `bsearch_s`).
 *
 * @param[in] s Identifier character slice.
 * @param[in] len Slice length in bytes.
 * @param[out] out_idx Receives index `0..24` on match, or `-1` otherwise.
 * @param[out] out_name Receives matched NUL-terminated identifier, or NULL.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t msvc_match_crt_s_name(const char *s, size_t len,
                                                      int *out_idx,
                                                      const char **out_name) {
  static const char *const k_crt_s[25] = {
      "printf_s",   "fprintf_s",  "sprintf_s",   "snprintf_s", "vprintf_s",
      "vfprintf_s", "vsprintf_s", "vsnprintf_s", "scanf_s",    "fscanf_s",
      "sscanf_s",   "fopen_s",    "freopen_s",   "getenv_s",   "strcpy_s",
      "strncpy_s",  "strcat_s",   "strncat_s",   "strtok_s",   "memcpy_s",
      "memmove_s",  "memset_s",   "strerror_s",  "qsort_s",    "bsearch_s"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_idx = -1;
  *out_name = NULL;
  if (len < 7 || s[len - 2] != '_' || s[len - 1] != 's')
    return CDD_C_SUCCESS;
  for (k = 0; k < 25; k++) {
    size_t kl = strlen(k_crt_s[k]);
    if (len == kl && memcmp(s, k_crt_s[k], kl) == 0) {
      *out_idx = (int)k;
      *out_name = k_crt_s[k];
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_match_crt_s_name`. */
#define msvc_match_crt_s_name(s, len, out_idx, out_name)                       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_match_crt_s_name((s), (len), (out_idx), (out_name)))
#endif

/*
 * @brief Renames TU-local (`static`) functions and variables colliding with
 * MSVC / Annex K `*_s` identifiers (`busybox/coreutils/stat.c`
 * `static void printf_s(...)`) to `__awm_tu_<name>`.
 */
NO_DISCARD cdd_c_error_t
msvc_rename_tu_local_safe_crt_syms(cdd_cst_tree_t *tree) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  struct msvc_pp_bd_t pp;
  int pd = 0;
  int saw_static = 0;
  int saw_typedef = 0;
  int in_init = 0;
  uint32_t local_mask = 0;
  uint32_t macro_mask = 0;
  size_t i;
  cdd_c_error_t rc;

  memset(&pp, 0, sizeof(pp));
  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    int prev_bd = pp.bd;
    if (t->length == 0)
      continue;
    rc = msvc_pp_brace_step(&pp, t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (t->kind == CDD_TOKEN_PREPROC_DEFINE) {
      const char *dp = (const char *)t->start;
      size_t p = 0;
      size_t nm_s = 0;
      size_t nm_e;
      int midx = -1;
      const char *mnm = NULL;
      rc = c_low_skip_hspace(dp, 1, t->length, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_skip_hspace(dp, p + 6, t->length, &nm_s);
      if (rc != CDD_C_SUCCESS)
        return rc;
      nm_e = nm_s;
      while (nm_e < t->length && C_LOW_IS_ID_CHAR(dp[nm_e]))
        nm_e++;
      rc = msvc_match_crt_s_name(dp + nm_s, nm_e - nm_s, &midx, &mnm);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (midx >= 0)
        macro_mask |= ((uint32_t)1u << (unsigned int)midx);
      continue;
    }
    if (t->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
        t->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
      continue;
    }
    if (prev_bd == 0) {
      if (pd == 0 && !in_init && t->kind == CDD_TOKEN_IDENTIFIER) {
        if (t->length == 6 && memcmp(t->start, "static", 6) == 0) {
          saw_static = 1;
          continue;
        }
        if (t->length == 7 && memcmp(t->start, "typedef", 7) == 0) {
          saw_typedef = 1;
          continue;
        }
      }
      if (saw_static && !saw_typedef && !in_init &&
          t->kind == CDD_TOKEN_IDENTIFIER) {
        size_t nk = 0;
        int is_decl_id = 0;
        rc = c_low_next_nz(toks, i + 1, n, &nk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (nk < n) {
          enum cdd_token_kind_t nkind = toks[nk].kind;
          if (pd == 0 &&
              (nkind == CDD_TOKEN_LPAREN || nkind == CDD_TOKEN_ASSIGN ||
               nkind == CDD_TOKEN_COMMA || nkind == CDD_TOKEN_SEMICOLON ||
               nkind == CDD_TOKEN_LBRACKET)) {
            is_decl_id = 1;
          } else if (pd == 1 && nkind == CDD_TOKEN_RPAREN &&
                     toks[i - 1].kind == CDD_TOKEN_STAR &&
                     toks[i - 2].kind == CDD_TOKEN_LPAREN) {
            is_decl_id = 1;
          }
        }
        if (is_decl_id) {
          int cidx = -1;
          const char *cnm = NULL;
          rc = msvc_match_crt_s_name((const char *)t->start, t->length, &cidx,
                                     &cnm);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (cidx >= 0)
            local_mask |= ((uint32_t)1u << (unsigned int)cidx);
        }
      }
      if (t->kind == CDD_TOKEN_LPAREN || t->kind == CDD_TOKEN_LBRACKET) {
        pd++;
      } else if (t->kind == CDD_TOKEN_RPAREN || t->kind == CDD_TOKEN_RBRACKET) {
        if (pd > 0)
          pd--;
      } else if (pd == 0) {
        if (t->kind == CDD_TOKEN_ASSIGN) {
          in_init = 1;
        } else if (t->kind == CDD_TOKEN_COMMA) {
          in_init = 0;
        } else if (t->kind == CDD_TOKEN_SEMICOLON) {
          saw_static = 0;
          saw_typedef = 0;
          in_init = 0;
        }
      }
    }
    if (!in_init && ((prev_bd == 0) != (pp.bd == 0))) {
      saw_static = 0;
      saw_typedef = 0;
    }
  }

  local_mask &= ~macro_mask;
  if (local_mask == 0)
    return CDD_C_SUCCESS;

  {
    struct msvc_pp_bd_t pp2;
    int pend_agg = 0;
    int agg_bd_base = -1;
    memset(&pp2, 0, sizeof(pp2));
    for (i = 0; i < n; i++) {
      cdd_token_t *t = &toks[i];
      int prev_bd2 = pp2.bd;
      if (t->length == 0)
        continue;
      rc = msvc_pp_brace_step(&pp2, t);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (t->kind == CDD_TOKEN_KEYWORD_STRUCT ||
          (t->length == 5 && memcmp(t->start, "union", 5) == 0)) {
        if (agg_bd_base < 0)
          pend_agg = 1;
      } else if (t->kind == CDD_TOKEN_LBRACE) {
        if (pend_agg) {
          agg_bd_base = prev_bd2;
          pend_agg = 0;
        }
      } else if (t->kind == CDD_TOKEN_RBRACE) {
        pend_agg = 0;
        if (agg_bd_base >= 0 && pp2.bd <= agg_bd_base)
          agg_bd_base = -1;
      } else if (t->kind == CDD_TOKEN_SEMICOLON || t->kind == CDD_TOKEN_STAR ||
                 t->kind == CDD_TOKEN_LPAREN || t->kind == CDD_TOKEN_RPAREN ||
                 t->kind == CDD_TOKEN_ASSIGN || t->kind == CDD_TOKEN_COMMA) {
        pend_agg = 0;
      }
      if (t->kind == CDD_TOKEN_IDENTIFIER) {
        int cidx = -1;
        const char *cnm = NULL;
        rc = msvc_match_crt_s_name((const char *)t->start, t->length, &cidx,
                                   &cnm);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (cidx >= 0 &&
            (local_mask & ((uint32_t)1u << (unsigned int)cidx)) != 0) {
          size_t pk = 0;
          int skip = (agg_bd_base >= 0);
          rc = c_low_prev_nz(toks, i, &pk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!skip && pk > 0) {
            const cdd_token_t *pt = &toks[pk - 1];
            skip = (pt->kind == CDD_TOKEN_DOT || pt->kind == CDD_TOKEN_ARROW ||
                    pt->kind == CDD_TOKEN_KEYWORD_STRUCT ||
                    (pt->length == 5 && memcmp(pt->start, "union", 5) == 0) ||
                    (pt->length == 4 && memcmp(pt->start, "enum", 4) == 0));
          }
          if (!skip) {
            char rbuf[48];
            const char *pr = NULL;
            CDD_SNPRINTF(rbuf, sizeof(rbuf), "__awm_tu_%s", cnm);
            rc = cdd_pool_string_safe(tree, rbuf, &pr);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pr,
                                         strlen(pr));
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      } else if (t->kind == CDD_TOKEN_PREPROC_DEFINE) {
        const char *s = (const char *)t->start;
        size_t len = t->length;
        size_t p = 0;
        size_t body_s = 0;
        size_t k;
        int changed = 0;
        struct c_low_strbuf_t sb;
        rc = c_low_skip_hspace(s, 1, len, &p);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (p + 6 > len)
          continue;
        rc = c_low_skip_hspace(s, p + 6, len, &body_s);
        if (rc != CDD_C_SUCCESS)
          return rc;
        while (body_s < len && C_LOW_IS_ID_CHAR(s[body_s]))
          body_s++;
        if (body_s < len && s[body_s] == '(') {
          while (body_s < len && s[body_s] != ')')
            body_s++;
          if (body_s < len)
            body_s++;
        }
        memset(&sb, 0, sizeof(sb));
        rc = c_low_sb_append_len(&sb, s, body_s);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        k = body_s;
        while (k < len) {
          if (s[k] == '"' || s[k] == '\'') {
            size_t qe = k;
            rc = c_low_scan_quoted(s, k, len, &qe);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            rc = c_low_sb_append_len(&sb, s + k, qe - k);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            k = qe;
            continue;
          }
          if (C_LOW_IS_ID_START(s[k])) {
            size_t ie = k + 1;
            int cidx = -1;
            const char *cnm = NULL;
            while (ie < len && C_LOW_IS_ID_CHAR(s[ie]))
              ie++;
            rc = msvc_match_crt_s_name(s + k, ie - k, &cidx, &cnm);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            if (cidx >= 0 &&
                (local_mask & ((uint32_t)1u << (unsigned int)cidx)) != 0) {
              rc = c_low_sb_append_n(&sb, 2, "__awm_tu_", cnm);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              changed = 1;
            } else {
              rc = c_low_sb_append_len(&sb, s + k, ie - k);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
            }
            k = ie;
            continue;
          }
          rc = c_low_sb_append_len(&sb, s + k, 1);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          k++;
        }
        if (changed) {
          const char *pooled = NULL;
          size_t olen = sb.len;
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
        } else {
          rc = c_low_sb_free(&sb);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Renames identifier token `toks[decl_tok]` and all lexical variable
 * references to `old_nm` within `(decl_tok .. scope_end)` to `new_nm`, and
 * updates the corresponding `cdd_cst_symbol_t` name in `sem_env`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] sem_env Active semantic scope environment.
 * @param[in] decl_tok Declaration identifier token index.
 * @param[in] scope_end Exclusive end token index of the variable's scope.
 * @param[in] old_nm Previous NUL-terminated variable identifier.
 * @param[in] new_nm Replacement NUL-terminated variable identifier.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_apply_shadow_rename(
    cdd_cst_tree_t *tree, cdd_cst_scope_env_t *sem_env, size_t decl_tok,
    size_t scope_end, const char *old_nm, const char *new_nm) {
  static const char *const k_agg_two[] = {"struct", "union"};
  static const char *const k_skip_prev[] = {"struct", "union", "enum", "goto"};
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t old_l = strlen(old_nm);
  size_t new_l = strlen(new_nm);
  const char *pooled = NULL;
  cdd_cst_scope_t *dsc = sem_env->global_scope;
  cdd_cst_symbol_t *sym;
  size_t k;
  int pend_agg = 0;
  int agg_bd = -1;
  int cur_bd = 0;
  int tern_d = 0;
  cdd_c_error_t rc;

  rc = cdd_pool_string_safe(tree, new_nm, &pooled);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[decl_tok], &dsc);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (sym = dsc->symbols; sym != NULL; sym = sym->next) {
    if (sym->kind == CDD_CST_SYMBOL_VARIABLE &&
        strcmp(sym->name, old_nm) == 0) {
      void *raw_s = NULL;
      rc = gnu_malloc(new_l + 1, &raw_s);
      if (rc != CDD_C_SUCCESS)
        return rc;
      memcpy(raw_s, new_nm, new_l + 1);
      C_CDD_FREE(sym->name);
      sym->name = (char *)raw_s;
      break;
    }
  }

  rc = replace_token_with_text(tree, &toks[decl_tok], CDD_TOKEN_IDENTIFIER,
                               pooled, new_l);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (k = decl_tok + 1; k < scope_end; k++) {
    cdd_token_t *tk = &toks[k];
    int is_su = 0;
    if (tk->length == 0)
      continue;
    rc = msvc_tok_in_words(tk, k_agg_two, 2, &is_su);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_su) {
      if (agg_bd < 0)
        pend_agg = 1;
      continue;
    }
    if (tk->kind == CDD_TOKEN_LBRACE) {
      if (pend_agg) {
        agg_bd = cur_bd;
        pend_agg = 0;
      }
      cur_bd++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_RBRACE) {
      pend_agg = 0;
      cur_bd -= (cur_bd > 0);
      if (agg_bd >= 0 && cur_bd <= agg_bd)
        agg_bd = -1;
      continue;
    }
    if (tk->length == 1 && tk->start[0] == '?') {
      tern_d++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_COLON && tern_d > 0) {
      tern_d--;
      continue;
    }
    if (tk->kind == CDD_TOKEN_SEMICOLON || tk->kind == CDD_TOKEN_STAR ||
        tk->kind == CDD_TOKEN_LPAREN || tk->kind == CDD_TOKEN_RPAREN ||
        tk->kind == CDD_TOKEN_ASSIGN || tk->kind == CDD_TOKEN_COMMA) {
      pend_agg = 0;
    }
    if (agg_bd < 0 && tk->kind == CDD_TOKEN_PREPROC_DEFINE) {
      const char *s = (const char *)tk->start;
      size_t len = tk->length;
      size_t p = 0;
      size_t mn_s = 0;
      size_t body_s = 0;
      int shadows_mparam = 0;
      rc = c_low_skip_hspace(s, 1, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      {
        rc = c_low_skip_hspace(s, p + 6, len, &mn_s);
        if (rc != CDD_C_SUCCESS)
          return rc;
        body_s = mn_s;
        while (body_s < len && C_LOW_IS_ID_CHAR(s[body_s]))
          body_s++;
        if (body_s - mn_s == old_l && memcmp(s + mn_s, old_nm, old_l) == 0) {
          shadows_mparam = 1;
        }
        if (body_s < len && s[body_s] == '(') {
          size_t mp = body_s + 1;
          while (mp < len && s[mp] != ')') {
            if (C_LOW_IS_ID_START(s[mp])) {
              size_t me = mp + 1;
              while (me < len && C_LOW_IS_ID_CHAR(s[me]))
                me++;
              if (me - mp == old_l && memcmp(s + mp, old_nm, old_l) == 0)
                shadows_mparam = 1;
              mp = me;
            } else {
              mp++;
            }
          }
          body_s = (mp < len) ? (mp + 1) : mp;
        }
        if (!shadows_mparam && body_s < len) {
          struct c_low_strbuf_t sb;
          size_t dk = body_s;
          int def_chg = 0;
          memset(&sb, 0, sizeof(sb));
          rc = c_low_sb_append_len(&sb, s, body_s);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          while (dk < len) {
            if (s[dk] == '"' || s[dk] == '\'') {
              size_t qe = dk;
              rc = c_low_scan_quoted(s, dk, len, &qe);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              rc = c_low_sb_append_len(&sb, s + dk, qe - dk);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              dk = qe;
              continue;
            }
            if (C_LOW_IS_ID_START(s[dk])) {
              size_t ie = dk + 1;
              int do_ren = 0;
              while (ie < len && C_LOW_IS_ID_CHAR(s[ie]))
                ie++;
              if (ie - dk == old_l && memcmp(s + dk, old_nm, old_l) == 0) {
                size_t bk = dk;
                size_t fk = ie;
                int bad_adj = 0;
                while (bk > body_s && strchr(" \t\\\r\n", s[bk - 1]) != NULL) {
                  bk--;
                }
                if (bk > body_s && (s[bk - 1] == '.' || s[bk - 1] == '#' ||
                                    (bk > body_s + 1 && s[bk - 2] == '-' &&
                                     s[bk - 1] == '>'))) {
                  bad_adj = 1;
                } else if (bk > body_s && C_LOW_IS_ID_CHAR(s[bk - 1])) {
                  static const char *const k_tag_kws[4] = {"struct", "union",
                                                           "enum", "goto"};
                  size_t ws = bk - 1;
                  size_t ki;
                  while (ws > body_s && C_LOW_IS_ID_CHAR(s[ws - 1]))
                    ws--;
                  for (ki = 0; ki < 4; ki++) {
                    size_t kwl = strlen(k_tag_kws[ki]);
                    if (bk - ws == kwl &&
                        memcmp(s + ws, k_tag_kws[ki], kwl) == 0) {
                      bad_adj = 1;
                      break;
                    }
                  }
                }
                while (fk < len && strchr(" \t", s[fk]) != NULL)
                  fk++;
                if (fk + 1 < len && s[fk] == '#' && s[fk + 1] == '#')
                  bad_adj = 1;
                do_ren = !bad_adj;
              }
              if (do_ren) {
                rc = c_low_sb_append_len(&sb, new_nm, new_l);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                def_chg = 1;
              } else {
                rc = c_low_sb_append_len(&sb, s + dk, ie - dk);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
              }
              dk = ie;
              continue;
            }
            rc = c_low_sb_append_len(&sb, s + dk, 1);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            dk++;
          }
          if (def_chg) {
            const char *def_p = NULL;
            size_t olen = sb.len;
            rc = cdd_pool_string_safe(tree, sb.data, &def_p);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            rc = c_low_sb_free(&sb);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, tk, tk->kind, def_p, olen);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            rc = c_low_sb_free(&sb);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
      continue;
    }
    if (agg_bd >= 0 || tk->kind != CDD_TOKEN_IDENTIFIER ||
        tk->length != old_l || memcmp(tk->start, old_nm, old_l) != 0) {
      continue;
    }
    {
      size_t pk = 0;
      size_t nk = 0;
      const cdd_token_t *pt;
      int skip_p = 0;
      rc = c_low_prev_nz(toks, k, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_next_nz(toks, k + 1, scope_end + 1, &nk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      pt = &toks[pk - 1];
      if (pt->kind == CDD_TOKEN_DOT || pt->kind == CDD_TOKEN_ARROW)
        continue;
      rc = msvc_tok_in_words(pt, k_skip_prev, 4, &skip_p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (skip_p)
        continue;
      if (tern_d == 0 && toks[nk].kind == CDD_TOKEN_COLON) {
        continue;
      }
      rc = replace_token_with_text(tree, tk, CDD_TOKEN_IDENTIFIER, pooled,
                                   new_l);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if file-scope variable `gname` is visible at `fn_start_tok`
 * (either from an included header or declared at file scope before
 * `fn_start_tok`).
 *
 * @param[in] toks Base token array.
 * @param[in] fn_start_tok Start token index of the function.
 * @param[in] gname Global variable name.
 * @param[in] from_hdr 1 if `gname` was imported from an included header.
 * @param[out] out_vis Set to 1 if `gname` is in scope at `fn_start_tok`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_global_var_visible_before(
    const cdd_token_t *toks, size_t fn_start_tok, const char *gname,
    int from_hdr, int *out_vis) {
  static const char *const k_crt_stream_syms[] = {"stdin", "stdout", "stderr",
                                                  "errno", "environ"};
  static const char *const k_agg_kws[] = {"struct", "union", "enum"};
  size_t gl = strlen(gname);
  struct msvc_pp_bd_t pp;
  size_t i;
  cdd_c_error_t rc;

  *out_vis = 0;
  for (i = 0; i < 5; i++) {
    if (strcmp(gname, k_crt_stream_syms[i]) == 0)
      return CDD_C_SUCCESS;
  }
  if (from_hdr) {
    for (i = 0; i < fn_start_tok; i++) {
      if (toks[i].kind == CDD_TOKEN_PREPROC_INCLUDE) {
        *out_vis = 1;
        return CDD_C_SUCCESS;
      }
    }
    return CDD_C_SUCCESS;
  }
  memset(&pp, 0, sizeof(pp));
  {
    int pd = 0;
    int in_fn_params = 0;
    for (i = 0; i < fn_start_tok; i++) {
      int pbd = pp.bd;
      if (toks[i].length == 0)
        continue;
      rc = msvc_pp_brace_step(&pp, &toks[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (pbd != 0) {
        pd = 0;
        in_fn_params = 0;
        continue;
      }
      if (toks[i].kind == CDD_TOKEN_SEMICOLON ||
          toks[i].kind == CDD_TOKEN_LBRACE) {
        pd = 0;
        in_fn_params = 0;
        continue;
      }
      if (toks[i].kind == CDD_TOKEN_LPAREN) {
        if (pd == 0) {
          size_t pk = 0;
          rc = c_low_prev_nz(toks, i, &pk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (pk > 0 && toks[pk - 1].kind == CDD_TOKEN_IDENTIFIER)
            in_fn_params = 1;
        }
        pd++;
        continue;
      }
      if (toks[i].kind == CDD_TOKEN_RPAREN) {
        pd -= (pd > 0);
        if (pd == 0)
          in_fn_params = 0;
        continue;
      }
      if (!in_fn_params && toks[i].kind == CDD_TOKEN_IDENTIFIER &&
          toks[i].length == gl && memcmp(toks[i].start, gname, gl) == 0) {
        size_t pk = 0;
        size_t nk = 0;
        int prev_agg = 0;
        rc = c_low_prev_nz(toks, i, &pk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (pk > 0) {
          rc = msvc_tok_in_words(&toks[pk - 1], k_agg_kws, 3, &prev_agg);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (prev_agg)
            continue;
        }
        rc = c_low_next_nz(toks, i + 1, fn_start_tok + 1, &nk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (pd == 0 && toks[nk].kind == CDD_TOKEN_LPAREN) {
          continue;
        }
        *out_vis = 1;
        return CDD_C_SUCCESS;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Active local variable entry tracked during lexical shadow renaming.
 */
struct msvc_active_local_t {
  char name[96];    /**< Effective identifier in scope */
  int depth;        /**< Block nesting depth (`0` = function top level) */
  size_t scope_end; /**< Exclusive end token index of enclosing scope */
};

/**
 * @brief Checks if local or `for`-init declaration `decl_tok` shadows an active
 * outer local/parameter or visible file-scope global variable, alpha-renames it
 * to `<base>__cdd_shadow_<N>` if so, and records it in `*io_locals`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] sem_env Semantic scope environment.
 * @param[in] fn_start_tok Start token index of enclosing function.
 * @param[in] decl_tok Declared variable identifier token index.
 * @param[in] cur_depth Active block depth.
 * @param[in] sc_end Exclusive end token index of the variable's scope.
 * @param[in,out] io_seq Monotonic shadow rename sequence counter.
 * @param[in,out] io_locals Dynamic active-local stack.
 * @param[in,out] io_num Number of active locals.
 * @param[in,out] io_cap Capacity of `*io_locals`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_register_or_rename_local(
    cdd_cst_tree_t *tree, cdd_cst_scope_env_t *sem_env, size_t fn_start_tok,
    size_t decl_tok, int cur_depth, size_t sc_end, size_t *io_seq,
    struct msvc_active_local_t **io_locals, size_t *io_num, size_t *io_cap) {
  const cdd_token_t *toks = tree->base_tokens->tokens;
  const cdd_token_t *vt = &toks[decl_tok];
  char vnm[96];
  int hides = 0;
  size_t li;
  const cdd_cst_symbol_t *gsym;
  cdd_c_error_t rc;

  if (vt->length >= 64)
    return CDD_C_SUCCESS;
  memcpy(vnm, vt->start, vt->length);
  vnm[vt->length] = '\0';

  for (li = 0; li < *io_num; li++) {
    if ((*io_locals)[li].depth < cur_depth &&
        strcmp((*io_locals)[li].name, vnm) == 0) {
      hides = 1;
      break;
    }
  }
  if (!hides && strstr(vnm, "__cdd_shadow_") == NULL) {
    for (gsym = sem_env->global_scope->symbols; gsym != NULL;
         gsym = gsym->next) {
      if (gsym->kind == CDD_CST_SYMBOL_VARIABLE &&
          strcmp(gsym->name, vnm) == 0) {
        rc = msvc_is_global_var_visible_before(toks, fn_start_tok, vnm,
                                               gsym->decl_node == NULL, &hides);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (hides)
          break;
      }
    }
  }
  if (hides) {
    char base_nm[64];
    char new_nm[128];
    const char *sh_p = strstr(vnm, "__cdd_shadow_");
    size_t bl = sh_p ? (size_t)(sh_p - vnm) : strlen(vnm);
    memcpy(base_nm, vnm, bl);
    base_nm[bl] = '\0';
    (*io_seq)++;
    CDD_SNPRINTF(new_nm, sizeof(new_nm), "%s__cdd_shadow_%lu", base_nm,
                 (unsigned long)(*io_seq));
    rc = msvc_apply_shadow_rename(tree, sem_env, decl_tok, sc_end, vnm, new_nm);
    if (rc != CDD_C_SUCCESS)
      return rc;
    CDD_SNPRINTF(vnm, sizeof(vnm), "%.95s", new_nm);
  }
  rc = msvc_vec_ensure_cap((void **)io_locals, *io_num, io_cap,
                           sizeof(**io_locals));
  if (rc != CDD_C_SUCCESS)
    return rc;
  CDD_SNPRINTF((*io_locals)[*io_num].name, sizeof((*io_locals)[0].name), "%s",
               vnm);
  (*io_locals)[*io_num].depth = cur_depth;
  (*io_locals)[*io_num].scope_end = sc_end;
  (*io_num)++;
  return CDD_C_SUCCESS;
}

/*
 * @brief Alpha-renames inner local variables and parameters shadowing outer
 * locals (`C4456`), formal parameters (`C4457`), or file-scope variables
 * (`C4459`) to `<name>__cdd_shadow_<N>` (`7.6.7`).
 */
NO_DISCARD cdd_c_error_t msvc_alpha_rename_shadowed_vars(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, cdd_cst_scope_env_t *sem_env) {
  size_t shadow_seq = 0;
  size_t fi;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (num_fns == 0)
    return CDD_C_SUCCESS;

  for (fi = 0; fi < num_fns; fi++) {
    const struct msvc_fn_range_t *fn = &fn_ranges[fi];
    const cdd_token_t *toks = tree->base_tokens->tokens;
    struct msvc_fn_param_decl_t params[32];
    size_t num_params = 0;
    struct msvc_active_local_t *locals = NULL;
    size_t num_locals = 0;
    size_t cap_locals = 0;
    size_t scope_ends[64];
    int scope_pp_d[64];
    int cur_depth = 0;
    int agg_depth = -1;
    int pd = 0;
    int pp_d = 0;
    int qmark_d = 0;
    size_t st_s;
    size_t pi;
    size_t i;

    scope_ends[0] = fn->end_tok;
    scope_pp_d[0] = 0;
    rc =
        msvc_extract_fn_param_decls(toks, sem_env, fn, params, 32, &num_params);
    if (rc != CDD_C_SUCCESS)
      return rc;

    for (pi = 0; pi < num_params; pi++) {
      rc = msvc_register_or_rename_local(
          tree, sem_env, fn->start_tok, params[pi].name_tok, 0, fn->end_tok,
          &shadow_seq, &locals, &num_locals, &cap_locals);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(locals);
        return rc;
      }
    }

    st_s = fn->body_lb_tok + 1;
    for (i = fn->body_lb_tok + 1; i < fn->end_tok; i++) {
      const cdd_token_t *t;
      int is_pp = 0;
      int is_for_kw = 0;
      int is_do_kw = 0;
      toks = tree->base_tokens->tokens;
      t = &toks[i];
      if (t->length == 0)
        continue;

      /* Expire any `for`-header scopes whose statement range ended at `i` */
      while (cur_depth > 0 && i >= scope_ends[cur_depth]) {
        while (num_locals > 0 && locals[num_locals - 1].depth == cur_depth)
          num_locals--;
        if (agg_depth == cur_depth)
          agg_depth = -1;
        cur_depth--;
      }

      rc = c_low_is_pp_tok(t, &is_pp);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(locals);
        return rc;
      }
      if (is_pp) {
        if (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
            t->kind == CDD_TOKEN_PREPROC_IFNDEF) {
          pp_d++;
        } else if (t->kind == CDD_TOKEN_PREPROC_ENDIF) {
          pp_d -= (pp_d > 0);
        }
        if (pd == 0) {
          st_s = i + 1;
          qmark_d = 0;
        }
        continue;
      }

      if (pd == 0 && agg_depth < 0) {
        rc = c_low_tok_eq(t, "for", &is_for_kw);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(locals);
          return rc;
        }
      }
      if (is_for_kw) {
        size_t flp = 0;
        size_t frp = fn->end_tok;
        size_t semi1 = 0;
        size_t semi2 = 0;
        rc = msvc_find_for_header_semis(toks, i, fn->end_tok, &flp, &frp,
                                        &semi1, &semi2);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(locals);
          return rc;
        }
        if (semi1 > flp + 1 && cur_depth + 1 < 64) {
          cdd_cst_scope_t *fsc = sem_env->global_scope;
          struct msvc_local_var_decl_t fdecls[16];
          size_t nfdecls = 0;
          int fis_decl = 0;
          int fis_ext = 0;
          char fbty[128];
          size_t body_end = frp + 1;
          rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[flp + 1],
                                         &fsc);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(locals);
            return rc;
          }
          rc = msvc_parse_stmt_var_decls(toks, sem_env, fsc, flp + 1, semi1,
                                         &fis_decl, &fis_ext, fbty,
                                         sizeof(fbty), fdecls, 16, &nfdecls);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(locals);
            return rc;
          }
          if (nfdecls > 0) {
            size_t di;
            rc = c_low_find_stmt_end(toks, frp + 1, fn->end_tok, &body_end);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(locals);
              return rc;
            }
            cur_depth++;
            scope_ends[cur_depth] = body_end;
            scope_pp_d[cur_depth] = pp_d;
            for (di = 0; di < nfdecls; di++) {
              rc = msvc_register_or_rename_local(
                  tree, sem_env, fn->start_tok, fdecls[di].id_tok, cur_depth,
                  body_end, &shadow_seq, &locals, &num_locals, &cap_locals);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(locals);
                return rc;
              }
            }
          }
          i = frp;
          st_s = frp + 1;
          qmark_d = 0;
          continue;
        }
      }

      if (t->kind == CDD_TOKEN_LBRACE && pd == 0) {
        int is_enum = 0;
        int is_agg = 0;
        size_t rb = fn->end_tok;
        rc = c_low_lbrace_is_agg(toks, i, 1, &is_enum, &is_agg);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(locals);
          return rc;
        }
        rc = c_low_find_matching_rbrace(toks, i, fn->end_tok + 1, &rb);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(locals);
          return rc;
        }
        if (cur_depth + 1 < 64) {
          cur_depth++;
          scope_ends[cur_depth] = rb;
          scope_pp_d[cur_depth] = pp_d;
          if (is_agg && agg_depth < 0)
            agg_depth = cur_depth;
        }
        st_s = i + 1;
        qmark_d = 0;
        continue;
      }
      if (t->kind == CDD_TOKEN_RBRACE && pd == 0) {
        st_s = i + 1;
        qmark_d = 0;
        continue;
      }
      if (C_LOW_TOK_NEST_DELTA(t->kind) > 0) {
        pd++;
        continue;
      }
      if (C_LOW_TOK_NEST_DELTA(t->kind) < 0) {
        if (pd > 0) {
          pd--;
          if (pd == 0) {
            int is_hdr = 0;
            rc = msvc_is_paren_ctrl_hdr(toks, st_s, i, &is_hdr);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(locals);
              return rc;
            }
            if (is_hdr) {
              st_s = i + 1;
              qmark_d = 0;
            }
          }
        }
        continue;
      }
      if (pd == 0) {
        if (agg_depth < 0 && t->length == 1 && t->start[0] == '?') {
          qmark_d++;
          continue;
        }
        if (agg_depth < 0 && t->kind == CDD_TOKEN_COLON) {
          if (qmark_d > 0) {
            qmark_d--;
          } else {
            st_s = i + 1;
          }
          continue;
        }
        rc = c_low_tok_eq(t, "do", &is_do_kw);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(locals);
          return rc;
        }
        if (t->kind == CDD_TOKEN_KEYWORD_ELSE || is_do_kw) {
          st_s = i + 1;
          qmark_d = 0;
          continue;
        }
      }
      if (t->kind != CDD_TOKEN_SEMICOLON || pd != 0)
        continue;

      if (agg_depth < 0 && i > st_s) {
        cdd_cst_scope_t *cur_sc = sem_env->global_scope;
        struct msvc_local_var_decl_t decls[16];
        size_t ndecls = 0;
        int is_decl = 0;
        int is_ext = 0;
        char bty[128];
        rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[st_s],
                                       &cur_sc);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(locals);
          return rc;
        }
        rc = msvc_parse_stmt_var_decls(toks, sem_env, cur_sc, st_s, i, &is_decl,
                                       &is_ext, bty, sizeof(bty), decls, 16,
                                       &ndecls);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(locals);
          return rc;
        }
        if (is_decl && !is_ext && pp_d == scope_pp_d[cur_depth]) {
          size_t di;
          size_t sc_end = scope_ends[cur_depth];
          for (di = 0; di < ndecls; di++) {
            rc = msvc_register_or_rename_local(
                tree, sem_env, fn->start_tok, decls[di].id_tok, cur_depth,
                sc_end, &shadow_seq, &locals, &num_locals, &cap_locals);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(locals);
              return rc;
            }
          }
        }
      }
      st_s = i + 1;
      qmark_d = 0;
    }
    C_CDD_FREE(locals);
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Applies Windows SDK macro/typedef collision `#undef` and `__awm_tu_*`
 * scoping plus `typedef void *Name;` function-pointer lowering.
 */
NO_DISCARD cdd_c_error_t msvc_ext_apply_win_sdk_collisions(
    cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  static const char *const k_sdk_macros[26] = {
      "ERROR",       "DELETE",   "IN",     "OUT",       "OPTIONAL",
      "LoadString",  "VOID",     "IGNORE", "STRICT",    "DIFFERENCE",
      "TRANSPARENT", "small",    "near",   "far",       "interface",
      "OBJ_BITMAP",  "min",      "max",    "SSIZE_MAX", "TRUE",
      "FALSE",       "PIPE_BUF", "ALIGN1", "ALIGN2",    "ALIGN4",
      "fork"};
  static const char *const k_sdk_renames[17] = {
      "WORD", "HFILE", "DWORD", "BOOL",   "BOOLEAN", "BYTE",
      "CHAR", "UCHAR", "SHORT", "USHORT", "INT",     "UINT",
      "LONG", "ULONG", "FLOAT", "INPUT",  "eof"};
  uint64_t guarded_td_mask = 0;
  uint64_t guarded_macro_mask = 0;
  uint64_t tu_defined_macro_mask = 0;
  uint64_t tu_defined_td_mask = 0;
  size_t top_stmt_tok = 0;
  int top_bd = 0;
  int top_pd = 0;
  int in_enum_body = 0;
  int enum_bd = 0;
  int in_decl_stmt = 0;
  char(*fn_td_names)[64] = NULL;
  size_t num_fn_tds = 0;
  size_t cap_fn_tds = 0;
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    if (ctx->do_sdk_hygiene) {
      if (t->kind == CDD_TOKEN_PREPROC_INCLUDE) {
        guarded_macro_mask = tu_defined_macro_mask;
        top_stmt_tok = i + 1;
      } else if (t->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
                 t->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
        if (t->kind == CDD_TOKEN_PREPROC_DEFINE && t->length >= 10) {
          const char *dp = (const char *)t->start;
          size_t dk = 1;
          size_t id_s;
          size_t id_l;
          size_t mi;
          while (dp[dk] == ' ' || dp[dk] == '\t')
            dk++;
          dk += 6;
          while (dk < t->length && (dp[dk] == ' ' || dp[dk] == '\t'))
            dk++;
          id_s = dk;
          while (dk < t->length &&
                 (isalnum((unsigned char)dp[dk]) || dp[dk] == '_')) {
            dk++;
          }
          id_l = dk - id_s;
          for (mi = 0; mi < 26; mi++) {
            size_t ml = strlen(k_sdk_macros[mi]);
            if (id_l == ml && memcmp(dp + id_s, k_sdk_macros[mi], ml) == 0) {
              tu_defined_macro_mask |= ((uint64_t)1 << mi);
              if ((guarded_macro_mask & ((uint64_t)1 << mi)) == 0) {
                char pbuf[1536];
                const char *pp = NULL;
                if (t->length < sizeof(pbuf) - 32) {
                  guarded_macro_mask |= ((uint64_t)1 << mi);
                  CDD_SNPRINTF(pbuf, sizeof(pbuf), "#undef %s\n%.*s",
                               k_sdk_macros[mi], (int)t->length, dp);
                  rc = cdd_pool_string_safe(tree, pbuf, &pp);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  rc =
                      replace_token_with_text(tree, t, t->kind, pp, strlen(pp));
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                }
              }
              break;
            }
          }
          for (mi = 0; mi < 17; mi++) {
            size_t rl = strlen(k_sdk_renames[mi]);
            if (id_l == rl && memcmp(dp + id_s, k_sdk_renames[mi], rl) == 0) {
              tu_defined_td_mask |= ((uint64_t)1 << mi);
              break;
            }
          }
        }
        if (top_bd == 0 && top_pd == 0)
          top_stmt_tok = i + 1;
      } else {
        if (ctx->with_awm && t->kind == CDD_TOKEN_IDENTIFIER &&
            t->length == 6 && memcmp(t->start, "extern", 6) == 0 &&
            i + 5 < tree->base_tokens->size &&
            tree->base_tokens->tokens[i + 1].length == 4 &&
            memcmp(tree->base_tokens->tokens[i + 1].start, "char", 4) == 0 &&
            tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_STAR &&
            tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_STAR &&
            tree->base_tokens->tokens[i + 4].length == 7 &&
            memcmp(tree->base_tokens->tokens[i + 4].start, "environ", 7) == 0 &&
            tree->base_tokens->tokens[i + 5].kind == CDD_TOKEN_SEMICOLON) {
          rc = msvc_replace_token_span(
              tree, i, i + 5,
              "\n#if !defined(_MSC_VER) && !defined(environ)\nextern char "
              "**environ;\n#endif\n");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          i += 5;
          continue;
        }
        if (t->kind == CDD_TOKEN_IDENTIFIER) {
          size_t mi;
          int is_ty_kw_s = 0;
          if (t->length == 4 && memcmp(t->start, "enum", 4) == 0) {
            in_enum_body = 1;
            enum_bd = top_bd;
          }
          if (top_pd == 0 && !in_decl_stmt) {
            rc = msvc_is_c_type_kw(t, &is_ty_kw_s);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (is_ty_kw_s ||
                (t->length == 7 && memcmp(t->start, "typedef", 7) == 0) ||
                (t->length == 6 && memcmp(t->start, "static", 6) == 0) ||
                (t->length == 6 && memcmp(t->start, "extern", 6) == 0)) {
              in_decl_stmt = 1;
            }
          }
          for (mi = 0; mi < 22; mi++) {
            size_t ml = strlen(k_sdk_macros[mi]);
            if (mi >= 19 && !(in_enum_body && top_bd == enum_bd + 1))
              continue;
            if ((guarded_macro_mask & ((uint64_t)1 << mi)) == 0 &&
                t->length == ml &&
                memcmp(t->start, k_sdk_macros[mi], ml) == 0) {
              int is_decl = 0;
              if (mi == 16 || mi == 17) {
                size_t nx_m = 0;
                rc = c_low_next_nz(tree->base_tokens->tokens, i + 1,
                                   tree->base_tokens->size, &nx_m);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                if (nx_m >= tree->base_tokens->size ||
                    tree->base_tokens->tokens[nx_m].kind != CDD_TOKEN_LPAREN) {
                  break;
                }
              }
              rc = msvc_is_user_c_decl(tree->base_tokens->tokens,
                                       tree->base_tokens->size, i, in_enum_body,
                                       enum_bd, top_bd, top_pd, in_decl_stmt,
                                       &is_decl);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (is_decl) {
                size_t anchor =
                    (top_stmt_tok < i &&
                     tree->base_tokens->tokens[top_stmt_tok].length > 0)
                        ? top_stmt_tok
                        : i;
                cdd_token_t *at = &tree->base_tokens->tokens[anchor];
                char ubuf[512];
                const char *pu = NULL;
                in_decl_stmt = 1;
                if (at->length < sizeof(ubuf) - 40) {
                  guarded_macro_mask |= ((uint64_t)1 << mi);
                  CDD_SNPRINTF(ubuf, sizeof(ubuf), "\n#undef %s\n%.*s",
                               k_sdk_macros[mi], (int)at->length,
                               (const char *)at->start);
                  rc = cdd_pool_string_safe(tree, ubuf, &pu);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  rc = replace_token_with_text(tree, at, at->kind, pu,
                                               strlen(pu));
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                }
              }
              break;
            }
          }
          /* `<winnt.h>`/`<windef.h>` typedef & `<io.h>` `eof` collisions on
             non-`typedef` user C declarations (`enum`, variables, functions) */
          for (mi = 0; mi < 17; mi++) {
            size_t rl = strlen(k_sdk_renames[mi]);
            if (mi == 16 &&
                !(top_pd == 0 &&
                  (top_bd == 0 || (in_enum_body && top_bd == enum_bd + 1))))
              continue;
            if ((guarded_td_mask & ((uint64_t)1 << mi)) == 0 &&
                (tu_defined_td_mask & ((uint64_t)1 << mi)) == 0 &&
                t->length == rl &&
                memcmp(t->start, k_sdk_renames[mi], rl) == 0) {
              int is_decl = 0;
              rc = msvc_is_user_c_decl(tree->base_tokens->tokens,
                                       tree->base_tokens->size, i, in_enum_body,
                                       enum_bd, top_bd, top_pd, in_decl_stmt,
                                       &is_decl);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (is_decl) {
                size_t anchor =
                    (top_stmt_tok < i &&
                     tree->base_tokens->tokens[top_stmt_tok].length > 0)
                        ? top_stmt_tok
                        : i;
                cdd_token_t *at = &tree->base_tokens->tokens[anchor];
                char tdbuf[512];
                const char *ptd = NULL;
                in_decl_stmt = 1;
                if (at->length < sizeof(tdbuf) - 64) {
                  guarded_td_mask |= ((uint64_t)1 << mi);
                  CDD_SNPRINTF(tdbuf, sizeof(tdbuf),
                               "\n#undef %s\n#define %s __awm_tu_%s\n%.*s",
                               k_sdk_renames[mi], k_sdk_renames[mi],
                               k_sdk_renames[mi], (int)at->length,
                               (const char *)at->start);
                  rc = cdd_pool_string_safe(tree, tdbuf, &ptd);
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                  rc = replace_token_with_text(tree, at, at->kind, ptd,
                                               strlen(ptd));
                  if (rc != CDD_C_SUCCESS)
                    goto cleanup;
                }
              }
              break;
            }
          }
        } else if (t->kind == CDD_TOKEN_KEYWORD_INT ||
                   t->kind == CDD_TOKEN_KEYWORD_STRUCT) {
          if (top_pd == 0)
            in_decl_stmt = 1;
        }
        if (t->kind == CDD_TOKEN_LPAREN) {
          top_pd++;
        } else if (t->kind == CDD_TOKEN_RPAREN && top_pd > 0) {
          top_pd--;
        } else if (t->kind == CDD_TOKEN_LBRACE) {
          top_bd++;
          if (!in_enum_body)
            in_decl_stmt = 0;
        } else if (t->kind == CDD_TOKEN_RBRACE) {
          top_bd--;
          if (in_enum_body && top_bd <= enum_bd)
            in_enum_body = 0;
          if (top_pd == 0)
            in_decl_stmt = 0;
          if (top_bd == 0 && top_pd == 0)
            top_stmt_tok = i + 1;
        } else if (t->kind == CDD_TOKEN_SEMICOLON && top_pd == 0) {
          in_decl_stmt = 0;
          if (top_bd == 0) {
            in_enum_body = 0;
            top_stmt_tok = i + 1;
          }
        }
      }
    }

    /* 1. Windows SDK typedef/macro collision scoping (`WORD`, `HFILE`, `DWORD`,
          `BOOL`, `BOOLEAN`, `BYTE`, `CHAR`, `SHORT`, `INT`, `LONG`, `eof`)
          and function-pointer `typedef void *Name;` lowering */
    if (ctx->do_sdk_hygiene && t->length == 7 &&
        memcmp(t->start, "typedef", 7) == 0) {
      size_t k = i + 1;
      int bd = 0;
      while (k < tree->base_tokens->size) {
        if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_LBRACE)
          bd++;
        else if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_RBRACE &&
                 bd > 0)
          bd--;
        else if (bd == 0 &&
                 tree->base_tokens->tokens[k].kind == CDD_TOKEN_SEMICOLON)
          break;
        k++;
      }
      if (k > i + 1 && k < tree->base_tokens->size) {
        const cdd_token_t *alias_t = &tree->base_tokens->tokens[k - 1];
        /* Track `typedef Ret (*Name)(Params);` across `#if` branches and lower
           alternate `#else typedef void *Name;` shims (`wepoll.c`) to ISO C
           function-pointer `typedef void (*Name)(void);` (avoids MSVC C4152).
         */
        if (ctx->with_awm && k >= i + 8 &&
            tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_LPAREN &&
            tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_STAR &&
            tree->base_tokens->tokens[i + 4].kind == CDD_TOKEN_IDENTIFIER &&
            tree->base_tokens->tokens[i + 4].length < 64 &&
            tree->base_tokens->tokens[i + 5].kind == CDD_TOKEN_RPAREN &&
            tree->base_tokens->tokens[i + 6].kind == CDD_TOKEN_LPAREN) {
          rc = msvc_vec_ensure_cap((void **)&fn_td_names, num_fn_tds,
                                   &cap_fn_tds, sizeof(*fn_td_names));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          memcpy(fn_td_names[num_fn_tds],
                 tree->base_tokens->tokens[i + 4].start,
                 tree->base_tokens->tokens[i + 4].length);
          fn_td_names[num_fn_tds][tree->base_tokens->tokens[i + 4].length] =
              '\0';
          num_fn_tds++;
        } else if (ctx->with_awm && k == i + 4 &&
                   tree->base_tokens->tokens[i + 1].length == 4 &&
                   memcmp(tree->base_tokens->tokens[i + 1].start, "void", 4) ==
                       0 &&
                   tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_STAR &&
                   alias_t->kind == CDD_TOKEN_IDENTIFIER &&
                   alias_t->length < 64) {
          char cand_td[64];
          size_t fi;
          memcpy(cand_td, alias_t->start, alias_t->length);
          cand_td[alias_t->length] = '\0';
          for (fi = 0; fi < num_fn_tds; fi++) {
            if (strcmp(fn_td_names[fi], cand_td) == 0) {
              char fn_repl[128];
              CDD_SNPRINTF(fn_repl, sizeof(fn_repl),
                           "typedef void (*%s)(void);", cand_td);
              rc = msvc_replace_token_span(tree, i, k, fn_repl);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              i = k;
              in_decl_stmt = 0;
              if (top_bd == 0)
                top_stmt_tok = k + 1;
              break;
            }
          }
          if (i == k)
            continue;
        }
        {
          size_t ti_s;
          for (ti_s = 0; ti_s < 17; ti_s++) {
            size_t sl = strlen(k_sdk_renames[ti_s]);
            if ((guarded_td_mask & ((uint64_t)1 << ti_s)) == 0 &&
                (tu_defined_td_mask & ((uint64_t)1 << ti_s)) == 0 &&
                alias_t->length == sl &&
                memcmp(alias_t->start, k_sdk_renames[ti_s], sl) == 0) {
              char tdbuf[512];
              const char *ptd = NULL;
              guarded_td_mask |= ((uint64_t)1 << ti_s);
              CDD_SNPRINTF(tdbuf, sizeof(tdbuf),
                           "\n#undef %s\n#define %s __awm_tu_%s\n%.*s",
                           k_sdk_renames[ti_s], k_sdk_renames[ti_s],
                           k_sdk_renames[ti_s], (int)t->length,
                           (const char *)t->start);
              rc = cdd_pool_string_safe(tree, tdbuf, &ptd);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              rc = replace_token_with_text(tree, t, t->kind, ptd, strlen(ptd));
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              break;
            }
          }
        }
      }
    }
  }

cleanup:
  C_CDD_FREE(fn_td_names);
  return rc;
}
