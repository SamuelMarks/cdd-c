/**
 * @file msvc_port.c
 * @brief Top-level `cdd_transform_msvc` and `msvc_port_extended_passes` CST
 * porting pass orchestration.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/msvc_port_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `msvc_port.c`. */
#define C_LOW_FILE_SALT 0x30000
#endif

/**
 * @brief Checks if `tok` names a CRT routine that Safe CRT lowers using an
 * auxiliary scratch-buffer `{ ... }` compound block (`strerror`, `strtok`,
 * `getenv`, etc.).
 *
 * @param[in] tok Identifier token preceding `(`.
 * @param[out] out_match Set to 1 if block-wrapping Safe CRT target.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
msvc_is_block_safe_crt_fn(const cdd_token_t *tok, int *out_match) {
  static const char *const k_sc_fns[] = {
      "strerror", "_strerror", "_wcserror", "__wcserror", "strtok",  "wcstok",
      "_mbstok",  "_ecvt",     "_fcvt",     "getenv",     "_wgetenv"};
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_match = 0;
  if (tok->kind != CDD_TOKEN_IDENTIFIER)
    return CDD_C_SUCCESS;
  return msvc_tok_in_words(tok, k_sc_fns,
                           sizeof(k_sc_fns) / sizeof(k_sc_fns[0]), out_match);
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_is_block_safe_crt_fn`. */
#define msvc_is_block_safe_crt_fn(tok, out_match)                              \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_is_block_safe_crt_fn((tok), (out_match)))
#endif

/**
 * @brief Wraps unbraced `if`/`else`/`while`/`for`/`do` single-statement
 * branches containing block-wrapped Safe CRT calls (`strerror`, etc.) in
 * `{ ... }` without a trailing `;` after `}`, preventing MSVC `C2181: illegal
 * else without matching if`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[out] out_braced Set to 1 if any unbraced branch was wrapped.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_brace_unbraced_safe_crt_branches(cdd_cst_tree_t *tree, int *out_braced) {
  static const char *const k_cond_kws[] = {"while", "for"};
  static const char *const k_ctrl_kws[] = {"for", "while", "switch", "do"};
  size_t i;
  size_t total;
  cdd_token_t *toks;
  cdd_c_error_t rc;

  *out_braced = 0;
  if (!tree->base_tokens)
    return CDD_C_SUCCESS;

  toks = tree->base_tokens->tokens;
  total = tree->base_tokens->size;

  for (i = 0; i < total; i++) {
    const cdd_token_t *t = &toks[i];
    int is_cond_hdr = 0;
    int is_bare_hdr = 0;
    size_t hdr_tok = 0;
    size_t check_s = 0;
    size_t body_s = 0;

    if (t->kind == CDD_TOKEN_KEYWORD_IF) {
      is_cond_hdr = 1;
    } else if (t->kind == CDD_TOKEN_KEYWORD_ELSE) {
      is_bare_hdr = 1;
    } else if (t->kind == CDD_TOKEN_IDENTIFIER) {
      rc = msvc_tok_in_words(t, k_cond_kws, 2, &is_cond_hdr);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_cond_hdr && t->length == 2 && memcmp(t->start, "do", 2) == 0)
        is_bare_hdr = 1;
    }

    if (is_cond_hdr && i + 1 < total && toks[i + 1].kind == CDD_TOKEN_LPAREN) {
      size_t rp = i + 2;
      int pd = 1;
      while (rp < total) {
        if (toks[rp].kind == CDD_TOKEN_LPAREN)
          pd++;
        else if (toks[rp].kind == CDD_TOKEN_RPAREN) {
          pd--;
          if (pd == 0)
            break;
        }
        rp++;
      }
      if (pd == 0 && rp + 1 < total) {
        hdr_tok = rp;
        check_s = i + 1;
        body_s = rp + 1;
      }
    } else if (is_bare_hdr && i + 1 < total) {
      hdr_tok = i;
      check_s = i + 1;
      body_s = i + 1;
    }

    if (body_s > 0) {
      const cdd_token_t *bt = &toks[body_s];
      int is_nested_ctrl = 0;
      if (bt->kind == CDD_TOKEN_IDENTIFIER) {
        rc = msvc_tok_in_words(bt, k_ctrl_kws, 4, &is_nested_ctrl);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (!is_nested_ctrl && bt->kind != CDD_TOKEN_LBRACE &&
          bt->kind != CDD_TOKEN_SEMICOLON && bt->kind != CDD_TOKEN_RBRACE &&
          bt->kind != CDD_TOKEN_KEYWORD_IF &&
          bt->kind != CDD_TOKEN_KEYWORD_ELSE &&
          !(bt->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
            bt->kind <= CDD_TOKEN_PREPROC_PRAGMA)) {
        size_t k = body_s;
        size_t semi_idx = 0;
        int spd = 0;
        int found_semi = 0;
        while (k < total) {
          enum cdd_token_kind_t kk = toks[k].kind;
          if (kk == CDD_TOKEN_LPAREN || kk == CDD_TOKEN_LBRACKET) {
            spd++;
          } else if (kk == CDD_TOKEN_RPAREN || kk == CDD_TOKEN_RBRACKET) {
            if (spd == 0)
              break;
            spd--;
          } else if (kk == CDD_TOKEN_LBRACE || kk == CDD_TOKEN_RBRACE ||
                     (kk >= CDD_TOKEN_PREPROC_INCLUDE &&
                      kk <= CDD_TOKEN_PREPROC_PRAGMA)) {
            break;
          } else if (spd == 0 && kk == CDD_TOKEN_SEMICOLON) {
            semi_idx = k;
            found_semi = 1;
            break;
          }
          k++;
        }
        if (found_semi) {
          size_t m;
          int has_sc = 0;
          for (m = check_s; m < semi_idx; m++) {
            if (toks[m + 1].kind == CDD_TOKEN_LPAREN &&
                toks[m - 1].kind != CDD_TOKEN_DOT &&
                toks[m - 1].kind != CDD_TOKEN_ARROW) {
              rc = msvc_is_block_safe_crt_fn(&toks[m], &has_sc);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (has_sc)
                break;
            }
          }
          if (has_sc) {
            char hbuf[48];
            char sbuf_b[32];
            const char *ph = NULL;
            const char *ps = NULL;
            CDD_SNPRINTF(hbuf, sizeof(hbuf), "%.*s {",
                         (int)toks[hdr_tok].length,
                         (const char *)toks[hdr_tok].start);
            CDD_SNPRINTF(sbuf_b, sizeof(sbuf_b), "%.*s }",
                         (int)toks[semi_idx].length,
                         (const char *)toks[semi_idx].start);
            rc = cdd_pool_string_safe(tree, hbuf, &ph);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, &toks[hdr_tok],
                                         toks[hdr_tok].kind, ph, strlen(ph));
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_pool_string_safe(tree, sbuf_b, &ps);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, &toks[semi_idx],
                                         toks[semi_idx].kind, ps, strlen(ps));
            if (rc != CDD_C_SUCCESS)
              return rc;
            *out_braced = 1;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Eliminates `C4273` (`inconsistent dll linkage`) without `/wd4273`
 * across bare `extern int errno;`, `extern` `<time.h>` globals (`tzname`,
 * `timezone`, `daylight`), intra-TU `__declspec(dllimport)` declarations of
 * symbols defined in the same TU, and non-`static` custom fallback definitions
 * of UCRT
 * `_ACRTIMP` POSIX functions (`strdup`, `putenv`, `isatty`, etc.).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions in `tree`.
 * @param[in] num_fns Number of entries in `fn_ranges`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_fix_c4273_dll_linkage(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns) {
  static const char *const k_ucrt_fns[] = {
      "strdup", "_strdup", "putenv",  "_putenv",  "tzset",    "_tzset",
      "isatty", "_isatty", "fileno",  "_fileno",  "fdopen",   "_fdopen",
      "popen",  "_popen",  "pclose",  "_pclose",  "getcwd",   "_getcwd",
      "chdir",  "_chdir",  "mkdir",   "_mkdir",   "rmdir",    "_rmdir",
      "unlink", "_unlink", "chmod",   "_chmod",   "umask",    "_umask",
      "access", "_access", "lseek",   "_lseek",   "dup",      "_dup",
      "dup2",   "_dup2",   "stricmp", "_stricmp", "strnicmp", "_strnicmp"};
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  char init_vars[32][64];
  size_t num_init_vars = 0;
  struct msvc_pp_bd_t pp;
  int pd = 0;
  size_t i;
  size_t fi;
  cdd_c_error_t rc;

  memset(&pp, 0, sizeof(pp));
  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    if (t->length == 0)
      continue;
    rc = msvc_pp_brace_step(&pp, t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pp.bd != 0)
      continue;
    if (t->kind == CDD_TOKEN_LPAREN || t->kind == CDD_TOKEN_LBRACKET) {
      pd++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RPAREN || t->kind == CDD_TOKEN_RBRACKET) {
      if (pd > 0)
        pd--;
      continue;
    }
    if (pd == 0 && i > 0 && t->kind == CDD_TOKEN_ASSIGN &&
        toks[i - 1].kind == CDD_TOKEN_IDENTIFIER && toks[i - 1].length < 64 &&
        num_init_vars < 32) {
      memcpy(init_vars[num_init_vars], toks[i - 1].start, toks[i - 1].length);
      init_vars[num_init_vars][toks[i - 1].length] = '\0';
      num_init_vars++;
    }
    if (pd == 0 && t->kind == CDD_TOKEN_IDENTIFIER && t->length == 6 &&
        memcmp(t->start, "extern", 6) == 0) {
      if (i + 3 < n && toks[i + 1].kind == CDD_TOKEN_KEYWORD_INT &&
          toks[i + 2].length == 5 &&
          memcmp(toks[i + 2].start, "errno", 5) == 0 &&
          toks[i + 3].kind == CDD_TOKEN_SEMICOLON) {
        rc = msvc_replace_token_span(
            tree, i, i + 3,
            "\n#if !defined(_MSC_VER) && !defined(errno)\nextern int "
            "errno;\n#endif\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
        i += 3;
        continue;
      }
      {
        size_t sk = i + 1;
        int has_par = 0;
        int has_time_g = 0;
        while (sk < n && toks[sk].kind != CDD_TOKEN_SEMICOLON) {
          if (toks[sk].kind == CDD_TOKEN_LPAREN ||
              toks[sk].kind == CDD_TOKEN_LBRACE) {
            has_par = 1;
            if (toks[sk].kind == CDD_TOKEN_LBRACE)
              break;
          } else if (toks[sk].kind == CDD_TOKEN_IDENTIFIER &&
                     ((toks[sk].length == 6 &&
                       memcmp(toks[sk].start, "tzname", 6) == 0) ||
                      (toks[sk].length == 8 &&
                       memcmp(toks[sk].start, "timezone", 8) == 0) ||
                      (toks[sk].length == 8 &&
                       memcmp(toks[sk].start, "daylight", 8) == 0))) {
            has_time_g = 1;
          }
          sk++;
        }
        if (has_time_g && !has_par && sk < n) {
          char st_s[192];
          char repl[288];
          rc = c_low_slice_text(toks, i, sk + 1, st_s, sizeof(st_s));
          if (rc != CDD_C_SUCCESS)
            return rc;
          CDD_SNPRINTF(repl, sizeof(repl),
                       "\n#if !defined(_MSC_VER)\n%s\n#else\n"
                       "#include <time.h>\n#endif\n",
                       st_s);
          rc = msvc_replace_token_span(tree, i, sk, repl);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = sk;
          continue;
        }
      }
    }
  }

  /* Intra-TU `__declspec(dllimport)` on a symbol defined in this TU */
  for (i = 0; i + 4 < n; i++) {
    if (toks[i].length == 10 && memcmp(toks[i].start, "__declspec", 10) == 0 &&
        toks[i + 1].kind == CDD_TOKEN_LPAREN && toks[i + 2].length == 9 &&
        memcmp(toks[i + 2].start, "dllimport", 9) == 0 &&
        toks[i + 3].kind == CDD_TOKEN_RPAREN) {
      size_t k = i + 4;
      int dpd = 0;
      size_t fn_lp = 0;
      size_t var_id = 0;
      int saw_eq = 0;
      int is_def = 0;
      while (k < n) {
        enum cdd_token_kind_t kk = toks[k].kind;
        if (kk == CDD_TOKEN_LPAREN) {
          if (dpd == 0 && fn_lp == 0 && !saw_eq)
            fn_lp = k;
          dpd++;
        } else if (kk == CDD_TOKEN_RPAREN) {
          if (dpd > 0)
            dpd--;
        } else if (dpd == 0) {
          if (kk == CDD_TOKEN_IDENTIFIER && !saw_eq)
            var_id = k;
          else if (kk == CDD_TOKEN_ASSIGN)
            saw_eq = 1;
          else if (kk == CDD_TOKEN_LBRACE) {
            is_def = 1;
            break;
          } else if (kk == CDD_TOKEN_SEMICOLON) {
            if (saw_eq)
              is_def = 1;
            break;
          }
        }
        k++;
      }
      if (!is_def) {
        size_t sym_i = (fn_lp > i + 4) ? (fn_lp - 1) : var_id;
        if (sym_i > 0 && toks[sym_i].kind == CDD_TOKEN_IDENTIFIER &&
            toks[sym_i].length < 64) {
          size_t vi;
          for (fi = 0; fi < num_fns; fi++) {
            if (strlen(fn_ranges[fi].name) == toks[sym_i].length &&
                memcmp(fn_ranges[fi].name, toks[sym_i].start,
                       toks[sym_i].length) == 0) {
              is_def = 1;
              break;
            }
          }
          for (vi = 0; !is_def && vi < num_init_vars; vi++) {
            if (strlen(init_vars[vi]) == toks[sym_i].length &&
                memcmp(init_vars[vi], toks[sym_i].start, toks[sym_i].length) ==
                    0) {
              is_def = 1;
            }
          }
        }
      }
      if (is_def) {
        rc = replace_token_with_text(tree, &toks[i + 2], CDD_TOKEN_IDENTIFIER,
                                     "dllexport", 9);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }

  /* Non-`static` top-level function definitions colliding with UCRT dllimport
   */
  for (fi = 0; fi < num_fns; fi++) {
    size_t uk;
    int matched_u = 0;
    if (fn_ranges[fi].is_static)
      continue;
    for (uk = 0; uk < sizeof(k_ucrt_fns) / sizeof(k_ucrt_fns[0]); uk++) {
      if (strcmp(fn_ranges[fi].name, k_ucrt_fns[uk]) == 0) {
        matched_u = 1;
        break;
      }
    }
    if (matched_u) {
      const char *fnm = fn_ranges[fi].name;
      size_t flen = strlen(fnm);
      size_t anchor = fn_ranges[fi].start_tok;
      size_t st_s = 0;
      size_t k;
      memset(&pp, 0, sizeof(pp));
      pd = 0;
      for (k = 0; k < fn_ranges[fi].start_tok; k++) {
        rc = msvc_pp_brace_step(&pp, &toks[k]);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (pp.bd != 0)
          continue;
        if (toks[k].kind >= CDD_TOKEN_PREPROC_INCLUDE &&
            toks[k].kind <= CDD_TOKEN_PREPROC_PRAGMA) {
          if (pd == 0)
            st_s = k + 1;
          continue;
        }
        if (toks[k].kind == CDD_TOKEN_LPAREN) {
          if (pd == 0 && k > st_s && toks[k - 1].length == flen &&
              memcmp(toks[k - 1].start, fnm, flen) == 0) {
            anchor = st_s;
            break;
          }
          pd++;
        } else if (toks[k].kind == CDD_TOKEN_RPAREN && pd > 0) {
          pd--;
        } else if (pd == 0 && (toks[k].kind == CDD_TOKEN_SEMICOLON ||
                               toks[k].kind == CDD_TOKEN_RBRACE)) {
          st_s = k + 1;
        }
      }
      {
        int has_awm_tu = 0;
        rc = msvc_tok_contains_str(&toks[anchor], "__awm_tu_", &has_awm_tu);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!has_awm_tu && anchor > 0) {
          rc = msvc_tok_contains_str(&toks[anchor - 1], "__awm_tu_",
                                     &has_awm_tu);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!has_awm_tu) {
          struct c_low_strbuf_t sb;
          const char *pooled = NULL;
          size_t olen;
          memset(&sb, 0, sizeof(sb));
          rc = c_low_sb_append_n(&sb, 7, "\n#undef ", fnm, "\n#define ", fnm,
                                 " __awm_tu_", fnm, "\n");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          if (fnm[0] != '_') {
            rc = c_low_sb_append_n(&sb, 7, "#undef _", fnm, "\n#define _", fnm,
                                   " __awm_tu_", fnm, "\n");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
          }
          rc = c_low_sb_append_len(&sb, (const char *)toks[anchor].start,
                                   toks[anchor].length);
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
          rc = replace_token_with_text(tree, &toks[anchor], toks[anchor].kind,
                                       pooled, olen);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Recognizes undeclared GNU/POSIX string functions (`mempcpy`,
 * `memrchr`, `strchrnul`, `stpcpy`, `stpncpy`, `strsignal` — fixing MSVC
 * `C4013` / `C2113` across `dash`), injecting `#include "posix-strings.h"`
 * under
 * `--with-auto-win-msvc` or portable ISO C helpers otherwise.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] with_awm Non-zero when `--with-auto-win-msvc` is active.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_inject_gnu_string_helpers(cdd_cst_tree_t *tree, int with_awm) {
  static const char *const k_gnu_strs[6] = {"mempcpy", "memrchr", "strchrnul",
                                            "stpcpy",  "stpncpy", "strsignal"};
  static const char *const k_gnu_shims[6] = {
      ("#ifndef __CDD_MEMPCPY_DEFINED\n#define __CDD_MEMPCPY_DEFINED\n"
       "__CDD_STR_INL void *__cdd_mempcpy(void *d, const void *s, size_t n) {\n"
       "  return (void *)((char *)memcpy(d, s, n) + n);\n}\n"
       "#undef mempcpy\n#define mempcpy __cdd_mempcpy\n#endif\n"),
      ("#ifndef __CDD_MEMRCHR_DEFINED\n#define __CDD_MEMRCHR_DEFINED\n"
       "__CDD_STR_INL void *__cdd_memrchr(const void *s, int c, size_t n) {\n"
       "  const unsigned char *p = (const unsigned char *)s + n;\n"
       "  unsigned char uc = (unsigned char)c;\n"
       "  while (n-- > 0) { if (*--p == uc) return (void *)p; }\n"
       "  return (void *)0;\n}\n"
       "#undef memrchr\n#define memrchr __cdd_memrchr\n#endif\n"),
      ("#ifndef __CDD_STRCHRNUL_DEFINED\n#define __CDD_STRCHRNUL_DEFINED\n"
       "__CDD_STR_INL char *__cdd_strchrnul(const char *s, int c) {\n"
       "  char ch = (char)c;\n"
       "  while (*s != '\\0' && *s != ch) s++;\n"
       "  return (char *)s;\n}\n"
       "#undef strchrnul\n#define strchrnul __cdd_strchrnul\n#endif\n"),
      ("#ifndef __CDD_STPCPY_DEFINED\n#define __CDD_STPCPY_DEFINED\n"
       "__CDD_STR_INL char *__cdd_stpcpy(char *d, const char *s) {\n"
       "  size_t n = strlen(s);\n  memcpy(d, s, n + 1);\n  return d + n;\n}\n"
       "#undef stpcpy\n#define stpcpy __cdd_stpcpy\n#endif\n"),
      ("#ifndef __CDD_STPNCPY_DEFINED\n#define __CDD_STPNCPY_DEFINED\n"
       "__CDD_STR_INL char *__cdd_stpncpy(char *d, const char *s, size_t n) {\n"
       "  size_t l = strlen(s);\n"
       "  if (l > n) { memcpy(d, s, n); return d + n; }\n"
       "  memcpy(d, s, l);\n  memset(d + l, 0, n - l);\n  return d + l;\n}\n"
       "#undef stpncpy\n#define stpncpy __cdd_stpncpy\n#endif\n"),
      ("#ifndef __CDD_STRSIGNAL_DEFINED\n#define __CDD_STRSIGNAL_DEFINED\n"
       "__CDD_STR_INL char *__cdd_strsignal(int sig) {\n"
       "  return sig > 0 ? (char *)\"Signal\" : (char *)\"Unknown signal\";\n"
       "}\n#undef strsignal\n#define strsignal __cdd_strsignal\n#endif\n")};
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  int has_pstr_inc = 0;
  uint32_t decl_mask = 0;
  uint32_t used_mask = 0;
  size_t i;
  size_t gi;
  cdd_c_error_t rc;

  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_PREPROC_INCLUDE) {
      int has_inc = 0;
      rc = msvc_tok_contains_str(t, "posix-strings.h", &has_inc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (has_inc)
        has_pstr_inc = 1;
      continue;
    }
    if (t->kind == CDD_TOKEN_PREPROC_DEFINE) {
      const char *dp = (const char *)t->start;
      size_t p = 0;
      size_t ns = 0;
      size_t ne;
      rc = c_low_skip_hspace(dp, 1, t->length, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_skip_hspace(dp, p + 6, t->length, &ns);
      if (rc != CDD_C_SUCCESS)
        return rc;
      ne = ns;
      while (ne < t->length && C_LOW_IS_ID_CHAR(dp[ne]))
        ne++;
      for (gi = 0; gi < 6; gi++) {
        size_t gl = strlen(k_gnu_strs[gi]);
        if (ne - ns == gl && memcmp(dp + ns, k_gnu_strs[gi], gl) == 0) {
          decl_mask |= ((uint32_t)1u << (unsigned int)gi);
        }
      }
      continue;
    }
    if (t->kind != CDD_TOKEN_IDENTIFIER)
      continue;
    for (gi = 0; gi < 6; gi++) {
      size_t gl = strlen(k_gnu_strs[gi]);
      if (t->length == gl && memcmp(t->start, k_gnu_strs[gi], gl) == 0) {
        size_t pk = 0;
        size_t nk = 0;
        size_t bp;
        int is_member = 0;
        int has_ty_pfx = 0;
        rc = c_low_prev_nz(toks, i, &pk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_next_nz(toks, i + 1, n, &nk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (pk > 0) {
          const cdd_token_t *pt = &toks[pk - 1];
          is_member =
              (pt->kind == CDD_TOKEN_DOT || pt->kind == CDD_TOKEN_ARROW ||
               pt->kind == CDD_TOKEN_KEYWORD_STRUCT ||
               (pt->length == 5 && memcmp(pt->start, "union", 5) == 0) ||
               (pt->length == 4 && memcmp(pt->start, "enum", 4) == 0));
        }
        if (is_member)
          break;
        bp = pk;
        while (bp > 0) {
          int is_cvr = 0;
          if (toks[bp - 1].length == 0 || toks[bp - 1].kind == CDD_TOKEN_STAR) {
            bp--;
            continue;
          }
          rc = c_low_is_cvr_qual_tok(&toks[bp - 1], &is_cvr);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_cvr) {
            bp--;
            continue;
          }
          break;
        }
        if (bp > 0) {
          const cdd_token_t *bt = &toks[bp - 1];
          int is_ctrl = 0;
          int is_ty = 0;
          rc = msvc_is_non_decl_stmt_kw(bt, &is_ctrl);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_ctrl) {
            rc = msvc_is_c_type_kw(bt, &is_ty);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_ty || bt->kind == CDD_TOKEN_IDENTIFIER)
              has_ty_pfx = 1;
          }
        }
        if (has_ty_pfx && nk < n &&
            (toks[nk].kind == CDD_TOKEN_LPAREN ||
             toks[nk].kind == CDD_TOKEN_SEMICOLON ||
             toks[nk].kind == CDD_TOKEN_ASSIGN ||
             toks[nk].kind == CDD_TOKEN_COMMA ||
             toks[nk].kind == CDD_TOKEN_RPAREN ||
             toks[nk].kind == CDD_TOKEN_LBRACKET)) {
          decl_mask |= ((uint32_t)1u << (unsigned int)gi);
        } else {
          used_mask |= ((uint32_t)1u << (unsigned int)gi);
        }
        break;
      }
    }
  }

  used_mask &= ~decl_mask;
  if (used_mask == 0 || (with_awm && has_pstr_inc))
    return CDD_C_SUCCESS;

  {
    struct c_low_strbuf_t sb;
    const char *pooled = NULL;
    size_t olen;
    memset(&sb, 0, sizeof(sb));
    if (with_awm) {
      rc = c_low_sb_append(&sb, "#include \"posix-strings.h\"\n");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
    } else {
      rc = c_low_sb_append(
          &sb,
          "#include <stddef.h>\n#include <string.h>\n"
          "#ifndef __CDD_STR_INL\n"
          "#if defined(_MSC_VER) || defined(__WATCOMC__)\n"
          "#define __CDD_STR_INL static __inline\n"
          "#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L\n"
          "#define __CDD_STR_INL static inline\n"
          "#elif defined(__GNUC__)\n"
          "#define __CDD_STR_INL static __inline__\n"
          "#else\n"
          "#define __CDD_STR_INL static\n"
          "#endif\n#endif\n");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      for (gi = 0; gi < 6; gi++) {
        if ((used_mask & ((uint32_t)1u << (unsigned int)gi)) != 0) {
          rc = c_low_sb_append(&sb, k_gnu_shims[gi]);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
        }
      }
    }
    rc = c_low_sb_append_len(&sb, (const char *)toks[0].start, toks[0].length);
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
    return replace_token_with_text(tree, &toks[0], toks[0].kind, pooled, olen);
  }
}

/**
 * @brief Indexes top-level function definitions `[start_tok, body_lb_tok,
 * end_tok]` across `tree->base_tokens` with preprocessor-conditional brace
 * balancing.
 *
 * @param[in] tree Owning CST tree.
 * @param[in,out] io_fns Dynamic array of indexed function spans.
 * @param[in,out] io_num Number of indexed functions.
 * @param[in,out] io_cap Allocated capacity of `*io_fns`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_index_top_level_fns(
    const cdd_cst_tree_t *tree, struct msvc_fn_range_t **io_fns, size_t *io_num,
    size_t *io_cap) {
  const cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  struct msvc_pp_bd_t fn_pp;
  int fpd = 0;
  size_t fstmt_s = 0;
  size_t cur_fn_s = 0;
  size_t cur_body_lb = 0;
  size_t cur_lp_idx = 0;
  int saw_lp = 0;
  int in_fn = 0;
  size_t i;
  cdd_c_error_t rc;

  *io_num = 0;
  memset(&fn_pp, 0, sizeof(fn_pp));
  for (i = 0; i < total; i++) {
    enum cdd_token_kind_t fk = toks[i].kind;
    int prev_fbd = fn_pp.bd;
    if (toks[i].length == 0)
      continue;
    rc = msvc_pp_brace_step(&fn_pp, &toks[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (fk >= CDD_TOKEN_PREPROC_INCLUDE && fk <= CDD_TOKEN_PREPROC_PRAGMA) {
      if (fn_pp.bd == 0 && fpd == 0 && !saw_lp)
        fstmt_s = i + 1;
    } else if (fk == CDD_TOKEN_LPAREN) {
      if (fn_pp.bd == 0 && fpd == 0 && !saw_lp) {
        saw_lp = 1;
        cur_lp_idx = i;
      }
      fpd++;
    } else if (fk == CDD_TOKEN_RPAREN && fpd > 0) {
      fpd--;
    } else if (fk == CDD_TOKEN_SEMICOLON && fn_pp.bd == 0 && fpd == 0) {
      fstmt_s = i + 1;
      saw_lp = 0;
    } else if (fk == CDD_TOKEN_LBRACE && prev_fbd == 0) {
      if (saw_lp &&
          !(cur_lp_idx > fstmt_s && toks[cur_lp_idx - 1].length == 7 &&
            memcmp(toks[cur_lp_idx - 1].start, "GLOBALS", 7) == 0)) {
        cur_fn_s = fstmt_s;
        cur_body_lb = i;
        in_fn = 1;
      }
    } else if (fk == CDD_TOKEN_RBRACE && prev_fbd > 0 && fn_pp.bd == 0) {
      if (in_fn) {
        size_t hk;
        int fn_is_static = 0;
        size_t n_idx = *io_num;
        rc = msvc_vec_ensure_cap((void **)io_fns, n_idx, io_cap,
                                 sizeof(**io_fns));
        if (rc != CDD_C_SUCCESS)
          return rc;
        (*io_fns)[n_idx].start_tok = cur_fn_s;
        (*io_fns)[n_idx].body_lb_tok = cur_body_lb;
        (*io_fns)[n_idx].end_tok = i;
        (*io_fns)[n_idx].name[0] = '\0';
        for (hk = cur_fn_s; hk < cur_body_lb; hk++) {
          if (toks[hk].length == 6 &&
              memcmp(toks[hk].start, "static", 6) == 0) {
            fn_is_static = 1;
            break;
          }
        }
        (*io_fns)[n_idx].is_static = fn_is_static;
        if (cur_lp_idx > cur_fn_s &&
            toks[cur_lp_idx - 1].kind == CDD_TOKEN_IDENTIFIER &&
            toks[cur_lp_idx - 1].length < 64) {
          const cdd_token_t *nt = &toks[cur_lp_idx - 1];
          memcpy((*io_fns)[n_idx].name, nt->start, nt->length);
          (*io_fns)[n_idx].name[nt->length] = '\0';
        }
        *io_num = n_idx + 1;
        in_fn = 0;
      }
      fstmt_s = i + 1;
      saw_lp = 0;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if preprocessor directive text `s` already mentions a Windows
 * or OpenWatcom platform macro (`_WIN32`, `_MSC_VER`, `__WATCOMC__`).
 *
 * @param[in] s Null-terminated directive text.
 * @param[out] out_has Receives 1 if Windows/Watcom guard is present, else 0.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_has_win_dos_guard(const char *s,
                                                       int *out_has) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has = (strstr(s, "_WIN32") != NULL || strstr(s, "_MSC_VER") != NULL ||
              strstr(s, "__WATCOMC__") != NULL)
                 ? 1
                 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if preprocessor directive text `s` tests positively for
 * `__linux__` or `__GNUC__`.
 *
 * @param[in] s Null-terminated directive text.
 * @param[out] out_has Receives 1 if positive Linux/GNUC guard is present, else
 * 0.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_has_linux_gnuc_guard(const char *s,
                                                          int *out_has) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has = ((strstr(s, "__linux__") != NULL &&
               strstr(s, "!defined(__linux__)") == NULL) ||
              (strstr(s, "__GNUC__") != NULL &&
               strstr(s, "!defined(__GNUC__)") == NULL))
                 ? 1
                 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Applies LLP64 pointer-cast widening, Windows SDK typedef/macro
 * collision scoping, `stdout = fdopen(...)` lowering, and BSD `sockaddr.*_len`
 * / `dirent.d_namlen` / `tm_gmtoff` / `tm_zone` / `&tv.tv_sec` lowering on
 * `tree->base_tokens`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] config Active transformation configuration.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_port_extended_passes(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  struct msvc_ext_ctx_t ctx;
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  memset(&ctx, 0, sizeof(ctx));
  ctx.with_awm =
      (config && (config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) != 0);
  ctx.do_llp64 =
      (config && (config->with_auto_win_msvc &
                  (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE)) != 0);
  ctx.do_bsd =
      (config && (config->with_auto_win_msvc &
                  (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_BSD_COMPAT)) != 0);
  ctx.do_sdk_hygiene =
      (ctx.with_awm ||
       (config && (config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
                   config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN ||
                   config->target_profile == CDD_TARGET_PROFILE_WATCOM)));

  if (!tree->base_tokens)
    return CDD_C_SUCCESS;

  rc = msvc_rename_tu_local_safe_crt_syms(tree);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (!ctx.do_sdk_hygiene) {
    static const char *const k_sdk_hdrs[] = {"windows.h", "windef.h", "winnt.h",
                                             "io.h"};
    for (i = 0; i < tree->base_tokens->size && !ctx.do_sdk_hygiene; i++) {
      const cdd_token_t *itk = &tree->base_tokens->tokens[i];
      if (itk->kind == CDD_TOKEN_PREPROC_INCLUDE && itk->length < 128) {
        char ibuf[132];
        size_t hi;
        memcpy(ibuf, itk->start, itk->length);
        ibuf[itk->length] = '\0';
        for (hi = 0; hi < 4; hi++) {
          if (strstr(ibuf, k_sdk_hdrs[hi]) != NULL) {
            ctx.do_sdk_hygiene = 1;
            break;
          }
        }
      }
    }
  }

  if (!ctx.do_llp64 && !ctx.do_bsd && !ctx.do_sdk_hygiene)
    goto inject_gnu_strs;

  if (ctx.do_llp64 || ctx.do_sdk_hygiene) {
    rc = cdd_cst_build_semantic_info_ex(
        tree, config ? config->include_dirs : NULL,
        config ? config->num_include_dirs : 0, &ctx.sem_env);
    if (rc != CDD_C_SUCCESS)
      return rc;

    rc = msvc_index_top_level_fns(tree, &ctx.fn_ranges, &ctx.num_fns,
                                  &ctx.cap_fns);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (ctx.do_llp64) {
    rc = msvc_ext_prescan_llp64_globals_and_structs(tree, &ctx);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  rc = msvc_ext_apply_win_sdk_collisions(tree, &ctx);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  if (ctx.do_sdk_hygiene) {
    rc = msvc_sanitize_preproc_defines(tree, &ctx.has_compat_macro);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  rc = msvc_ext_rewrite_casts_bsd_and_timep(tree, &ctx);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  if (ctx.do_llp64) {
    rc = msvc_ext_collect_void_ptr_and_field_taint(tree, &ctx);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = msvc_ext_rewrite_llp64_formats(tree, &ctx);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = msvc_ext_promote_tainted_decls(tree, &ctx);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = msvc_widen_c4319_c4312_c4334(tree, ctx.fn_ranges, ctx.num_fns,
                                      ctx.sem_env, &ctx.needs_stdint);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (ctx.do_sdk_hygiene) {
    rc = msvc_ext_apply_array_and_struct_hygiene(tree, &ctx);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (ctx.with_awm && config->target_profile != CDD_TARGET_PROFILE_ISO_C89 &&
        config->target_profile != CDD_TARGET_PROFILE_ISO_C99 &&
        config->target_profile != CDD_TARGET_PROFILE_ISO_C11) {
      rc = msvc_rewrite_posix_stat_fn_ptrs(tree, ctx.sem_env);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    rc = msvc_fix_c4273_dll_linkage(tree, ctx.fn_ranges, ctx.num_fns);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_sanitize_msvc_preproc_c4067_c5106(tree);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (ctx.do_sdk_hygiene || ctx.do_llp64) {
    rc = msvc_run_w4_clean_passes(tree, config, ctx.do_llp64, ctx.sem_env,
                                  ctx.fn_ranges, ctx.num_fns);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (ctx.with_awm) {
    rc = msvc_hoist_assert_side_effects(tree);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (ctx.needs_stdint || ctx.needs_bsd_tm || ctx.needs_tv_timep ||
      ctx.needs_fmt64) {
    rc = msvc_ext_inject_awm_preamble(tree, &ctx);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

inject_gnu_strs:;
  rc = msvc_inject_gnu_string_helpers(tree, ctx.with_awm);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

cleanup:
  C_CDD_FREE(ctx.tt_fields);
  C_CDD_FREE(ctx.arr_or_ptr_fields);
  C_CDD_FREE(ctx.fn_ranges);
  C_CDD_FREE(ctx.tainted_vars);
  C_CDD_FREE(ctx.tainted_flds);
  C_CDD_FREE(ctx.static_ptr_params);
  if (ctx.sem_env) {
    return cdd_c_keep_err(rc, cdd_cst_scope_env_free(ctx.sem_env));
  }
  return rc;
}

/*
 * @brief Ports POSIX/GNU specific syntax to MSVC equivalents.
 */
cdd_c_error_t cdd_transform_msvc(cdd_cst_tree_t *tree,
                                 const cdd_transform_config_t *config) {
  cdd_cst_query_result_t res;
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  int added_compat = (int)(config == NULL) & 0;

  if (!tree || !tree->root)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  /* 1. Wrap unistd.h and sys/time.h (skipped when --with-auto-win-msvc) */
  if (!config || (config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) == 0) {
    rc =
        cdd_cst_find_nodes_by_type(tree->root, CDD_CST_PREPROC_DIRECTIVE, &res);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    for (i = 0; i < res.size; i++) {
      cdd_cst_node_t *dir = res.nodes[i];
      {
        cdd_token_t *tok = dir->children[0].val.token;
        if (tok->kind == CDD_TOKEN_PREPROC_INCLUDE) {
          const char *inc_str = NULL;
          size_t t_i;
          int has_unistd = 0;
          int has_sys_time = 0;

          for (t_i = 0; t_i + 10 <= tok->length; ++t_i) {
            if (memcmp(tok->start + t_i, "<unistd.h>", 10) == 0) {
              has_unistd = 1;
              break;
            }
          }
          for (t_i = 0; t_i + 12 <= tok->length; ++t_i) {
            if (memcmp(tok->start + t_i, "<sys/time.h>", 12) == 0) {
              has_sys_time = 1;
              break;
            }
          }

          if (has_unistd) {
            inc_str = "unistd.h";
          } else if (has_sys_time) {
            inc_str = "sys/time.h";
          }

          if (inc_str) {
            cdd_cst_builder_t bld;
            cdd_cst_node_t *wrap_node =
                (cdd_cst_node_t *)C_CDD_CALLOC(1, sizeof(cdd_cst_node_t));
            if (!wrap_node) {
              C_CDD_FREE(res.nodes);
              return cdd_c_keep_err(CDD_C_ERROR_MEMORY, rc_free);
            }
            wrap_node->kind = CDD_CST_UNKNOWN;
            rc = cdd_cst_builder_init(&bld, tree, wrap_node);
            if (rc != CDD_C_SUCCESS) {
              cdd_c_error_t rc_f = cdd_cst_node_free(wrap_node);
              C_CDD_FREE(res.nodes);
              return cdd_c_keep_err(rc, cdd_c_keep_err(rc_free, rc_f));
            }
            rc = cdd_cst_bld_ifndef(&bld, "_MSC_VER");
            if (rc != CDD_C_SUCCESS) {
              goto wrap_fail;
            }
            rc = cdd_cst_bld_include(&bld, inc_str, 1);
            if (rc != CDD_C_SUCCESS) {
              goto wrap_fail;
            }
            if (!added_compat) {
              rc = cdd_cst_bld_else(&bld);
              if (rc != CDD_C_SUCCESS) {
                goto wrap_fail;
              }
              rc = cdd_cst_bld_include(&bld, "win_compat_sym.h", 0);
              if (rc != CDD_C_SUCCESS) {
                goto wrap_fail;
              }
              added_compat = 1;
            }
            rc = cdd_cst_bld_endif(&bld);
            if (rc != CDD_C_SUCCESS) {
              goto wrap_fail;
            }
            rc = cdd_cst_replace_node(tree, dir, wrap_node);
            if (rc != CDD_C_SUCCESS) {
              goto wrap_fail;
            }
            rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_node_free(dir));
            rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_builder_free(&bld));
            continue;

          wrap_fail: {
            cdd_c_error_t rc_f1 = cdd_cst_node_free(wrap_node);
            cdd_c_error_t rc_f2 = cdd_cst_builder_free(&bld);
            C_CDD_FREE(res.nodes);
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(rc_free, cdd_c_keep_err(rc_f1, rc_f2)));
          }
          }
        }
      }
    }
    C_CDD_FREE(res.nodes);
  }

  /* 2. Traverse tokens and replace POSIX identifiers directly */
  {
    cdd_token_t *prev = NULL, *prev_prev = NULL;
    int needs_basetsd = 0;
    int needs_expect = 0;
    int has_local_getmode = 0;
    int has_var_hexdump = 0;
    int has_var_s_addr = 0;
    uint32_t tu_macro_posix_mask = 0;
    if (tree->base_tokens) {
      size_t ti;
      int bd = 0;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        const cdd_token_t *bt = &tree->base_tokens->tokens[ti];
        if (bt->kind == CDD_TOKEN_LBRACE)
          bd++;
        else if (bt->kind == CDD_TOKEN_RBRACE)
          bd--;
        else if (bt->kind == CDD_TOKEN_PREPROC_DEFINE) {
          const char *dp = (const char *)bt->start;
          size_t p = 0;
          size_t ns = 0;
          size_t ne;
          int pidx = -1;
          rc = c_low_skip_hspace(dp, 1, bt->length, &p);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_free);
          }
          rc = c_low_skip_hspace(dp, p + 6, bt->length, &ns);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_free);
          }
          ne = ns;
          while (ne < bt->length && C_LOW_IS_ID_CHAR(dp[ne]))
            ne++;
          rc = msvc_match_raw_posix_sym(dp + ns, ne - ns, &pidx);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_free);
          }
          if (pidx >= 0)
            tu_macro_posix_mask |= ((uint32_t)1u << (unsigned int)pidx);
        } else if (bt->kind == CDD_TOKEN_IDENTIFIER) {
          if (bd == 0 && bt->length == 7 &&
              memcmp(bt->start, "getmode", 7) == 0 &&
              tree->base_tokens->tokens[ti + 1].kind == CDD_TOKEN_LPAREN) {
            size_t bk = ti;
            while (bk > 0 &&
                   tree->base_tokens->tokens[bk - 1].kind !=
                       CDD_TOKEN_SEMICOLON &&
                   tree->base_tokens->tokens[bk - 1].kind != CDD_TOKEN_RBRACE) {
              bk--;
              if (tree->base_tokens->tokens[bk].length == 6 &&
                  memcmp(tree->base_tokens->tokens[bk].start, "static", 6) ==
                      0) {
                has_local_getmode = 1;
                break;
              }
            }
          } else if (bd == 0 && bt->length == 7 &&
                     memcmp(bt->start, "hexdump", 7) == 0 &&
                     (tree->base_tokens->tokens[ti + 1].kind ==
                          CDD_TOKEN_ASSIGN ||
                      tree->base_tokens->tokens[ti + 1].kind ==
                          CDD_TOKEN_SEMICOLON)) {
            has_var_hexdump = 1;
          } else if (bt->length == 6 && memcmp(bt->start, "s_addr", 6) == 0 &&
                     ti > 0 &&
                     tree->base_tokens->tokens[ti - 1].kind != CDD_TOKEN_DOT &&
                     tree->base_tokens->tokens[ti - 1].kind !=
                         CDD_TOKEN_ARROW &&
                     (tree->base_tokens->tokens[ti - 1].kind ==
                          CDD_TOKEN_STAR ||
                      tree->base_tokens->tokens[ti - 1].kind ==
                          CDD_TOKEN_IDENTIFIER ||
                      tree->base_tokens->tokens[ti - 1].kind <=
                          CDD_TOKEN_KEYWORD__ACCUM)) {
            has_var_s_addr = 1;
          }
        }
      }
    }
    rc = replace_msvc_identifiers(tree, tree->root, config, has_local_getmode,
                                  has_var_hexdump, has_var_s_addr,
                                  tu_macro_posix_mask, &prev, &prev_prev,
                                  &needs_basetsd, &needs_expect);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, rc_free);
    }

    if (needs_basetsd || needs_expect) {
      /* Inject dependencies at the top of the translation unit */
      cdd_cst_builder_t bld;
      cdd_cst_node_t *deps_node =
          (cdd_cst_node_t *)C_CDD_CALLOC(1, sizeof(cdd_cst_node_t));
      if (!deps_node) {
        return cdd_c_keep_err(CDD_C_ERROR_MEMORY, rc_free);
      }
      deps_node->kind = CDD_CST_UNKNOWN;
      rc = cdd_cst_builder_init(&bld, tree, deps_node);
      if (rc != CDD_C_SUCCESS) {
        cdd_c_error_t rc_f = cdd_cst_node_free(deps_node);
        return cdd_c_keep_err(rc, cdd_c_keep_err(rc_free, rc_f));
      }
      rc = cdd_cst_bld_ifndef(&bld, "_MSC_VER");
      if (rc != CDD_C_SUCCESS) {
        goto deps_fail;
      }
      rc = cdd_cst_bld_else(&bld);
      if (rc != CDD_C_SUCCESS) {
        goto deps_fail;
      }
      if (needs_basetsd) {
        rc = cdd_cst_bld_include(&bld, "BaseTsd.h", 1);
        if (rc != CDD_C_SUCCESS) {
          goto deps_fail;
        }
      }
      if (needs_expect) {
        rc = cdd_cst_bld_snippet(&bld,
                                 "#define cdd_builtin_expect(exp, c) (exp)\n");
        if (rc != CDD_C_SUCCESS) {
          goto deps_fail;
        }
      }
      rc = cdd_cst_bld_endif(&bld);
      if (rc != CDD_C_SUCCESS) {
        goto deps_fail;
      }
      rc = cdd_cst_insert_child_node_at(tree->root, 0, deps_node);
      if (rc != CDD_C_SUCCESS) {
        goto deps_fail;
      }
      rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_builder_free(&bld));
      goto after_deps;

    deps_fail: {
      cdd_c_error_t rc_f1 = cdd_cst_node_free(deps_node);
      cdd_c_error_t rc_f2 = cdd_cst_builder_free(&bld);
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(rc_free, cdd_c_keep_err(rc_f1, rc_f2)));
    }
    }
  after_deps:;
  }

  /* 2b. Protect `restrict` in macro arguments & lower qualifier `restrict` */
  rc = msvc_port_handle_restrict(tree, config);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, rc_free);
  }

  /* 2b-pre. Widen `#if`/`#elif` `__linux__` platform guards whose `#else`
         branch immediately triggers `#error` when `auto-win-msvc` polyfills are
         active (before `msvc_port_extended_passes` prepends `<stdint.h>` onto
         `tokens[0]`). */
  if (config && (config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) != 0) {
    struct {
      size_t linux_idx;
      int has_linux;
      int has_win_dos;
    } pp_st[64];
    size_t pp_d = 0;
    int brace_d = 0;
    size_t fn_lbrace = 0;
    size_t ti;
    for (ti = 0; ti < tree->base_tokens->size; ti++) {
      cdd_token_t *ptk = &tree->base_tokens->tokens[ti];
      if (ptk->kind == CDD_TOKEN_LBRACE) {
        if (brace_d == 0)
          fn_lbrace = ti;
        brace_d++;
        continue;
      }
      if (ptk->kind == CDD_TOKEN_RBRACE) {
        if (brace_d > 0)
          brace_d--;
        continue;
      }
      if (ptk->kind == CDD_TOKEN_PREPROC_IFDEF ||
          ptk->kind == CDD_TOKEN_PREPROC_IFNDEF) {
        if (pp_d < 64) {
          char pbuf[512];
          int has_lg = 0;
          size_t clen = ptk->length < 511 ? ptk->length : 511;
          memcpy(pbuf, ptk->start, clen);
          pbuf[clen] = '\0';
          pp_st[pp_d].linux_idx = ti;
          rc = msvc_has_win_dos_guard(pbuf, &pp_st[pp_d].has_win_dos);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_free);
          }
          rc = msvc_has_linux_gnuc_guard(pbuf, &has_lg);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_free);
          }
          pp_st[pp_d].has_linux = (ptk->kind == CDD_TOKEN_PREPROC_IFDEF &&
                                   !pp_st[pp_d].has_win_dos && has_lg)
                                      ? 1
                                      : 0;
        }
        pp_d++;
      } else if (ptk->kind == CDD_TOKEN_PREPROC_ELIF && pp_d > 0 &&
                 pp_d <= 64) {
        char pbuf[512];
        int has_wd = 0;
        int has_lg = 0;
        size_t clen = ptk->length < 511 ? ptk->length : 511;
        memcpy(pbuf, ptk->start, clen);
        pbuf[clen] = '\0';
        rc = msvc_has_win_dos_guard(pbuf, &has_wd);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, rc_free);
        }
        rc = msvc_has_linux_gnuc_guard(pbuf, &has_lg);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, rc_free);
        }
        if (has_wd) {
          pp_st[pp_d - 1].has_win_dos = 1;
        } else if (!pp_st[pp_d - 1].has_linux && has_lg) {
          pp_st[pp_d - 1].has_linux = 1;
          pp_st[pp_d - 1].linux_idx = ti;
        }
      } else if (ptk->kind == CDD_TOKEN_PREPROC_ELSE && pp_d > 0 &&
                 pp_d <= 64) {
        if (pp_st[pp_d - 1].has_linux && !pp_st[pp_d - 1].has_win_dos &&
            ti + 1 < tree->base_tokens->size) {
          const cdd_token_t *ntk = &tree->base_tokens->tokens[ti + 1];
          if (ntk->kind == CDD_TOKEN_OTHER && ntk->start[0] == '#' &&
              ntk->length >= 6) {
            size_t ep = 1;
            while (ep < ntk->length &&
                   (ntk->start[ep] == ' ' || ntk->start[ep] == '\t'))
              ep++;
            if (ep + 5 <= ntk->length &&
                memcmp(ntk->start + ep, "error", 5) == 0 &&
                (ep + 5 == ntk->length ||
                 (!isalnum((unsigned char)ntk->start[ep + 5]) &&
                  ntk->start[ep + 5] != '_'))) {
              cdd_token_t *ltk =
                  &tree->base_tokens->tokens[pp_st[pp_d - 1].linux_idx];
              if (ltk->length < 400) {
                char lbuf[640];
                char nbuf[768];
                const char *pooled_pp = NULL;
                size_t llen = ltk->length;
                size_t kw_p = 1;
                while (ltk->start[llen - 1] == ' ' ||
                       ltk->start[llen - 1] == '\t' ||
                       ltk->start[llen - 1] == '\r')
                  llen--;
                memcpy(lbuf, ltk->start, llen);
                lbuf[llen] = '\0';
                while (lbuf[kw_p] == ' ' || lbuf[kw_p] == '\t')
                  kw_p++;
                if (strncmp(lbuf + kw_p, "ifdef", 5) == 0 &&
                    (lbuf[kw_p + 5] == ' ' || lbuf[kw_p + 5] == '\t')) {
                  const char *sym_s = lbuf + kw_p + 5;
                  while (*sym_s == ' ' || *sym_s == '\t')
                    sym_s++;
                  CDD_SNPRINTF(
                      nbuf, sizeof(nbuf),
                      "#if defined(%s) || defined(_WIN32) || defined(_MSC_VER)"
                      " || defined(__WATCOMC__) || defined(__DOS__) || "
                      "defined(__MSDOS__)",
                      sym_s);
                } else {
                  CDD_SNPRINTF(nbuf, sizeof(nbuf),
                               "%s || defined(_WIN32) || defined(_MSC_VER) || "
                               "defined(__WATCOMC__) || defined(__DOS__) || "
                               "defined(__MSDOS__)",
                               lbuf);
                }
                rc = cdd_pool_string_safe(tree, nbuf, &pooled_pp);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, rc_free);
                }
                ltk->start = (const uint8_t *)pooled_pp;
                ltk->length = strlen(pooled_pp);
                pp_st[pp_d - 1].has_win_dos = 1;
                if (brace_d > 0) {
                  size_t l_idx = pp_st[pp_d - 1].linux_idx;
                  size_t hk;
                  for (hk = fn_lbrace + 1; hk < l_idx; hk++) {
                    cdd_token_t *htk = &tree->base_tokens->tokens[hk];
                    if (htk->kind == ltk->kind && htk->length >= llen) {
                      size_t hlen = htk->length;
                      while (htk->start[hlen - 1] == ' ' ||
                             htk->start[hlen - 1] == '\t' ||
                             htk->start[hlen - 1] == '\r')
                        hlen--;
                      if (hlen == llen && memcmp(htk->start, lbuf, llen) == 0) {
                        size_t ek;
                        int hd = 0;
                        int has_own_else = 0;
                        for (ek = hk + 1; ek < l_idx; ek++) {
                          enum cdd_token_kind_t ekd =
                              tree->base_tokens->tokens[ek].kind;
                          if (ekd == CDD_TOKEN_PREPROC_IFDEF ||
                              ekd == CDD_TOKEN_PREPROC_IFNDEF) {
                            hd++;
                          } else if (ekd == CDD_TOKEN_PREPROC_ENDIF) {
                            if (hd == 0)
                              break;
                            hd--;
                          } else if (ekd == CDD_TOKEN_PREPROC_ELSE && hd == 0) {
                            has_own_else = 1;
                            break;
                          }
                        }
                        if (!has_own_else) {
                          htk->start = (const uint8_t *)pooled_pp;
                          htk->length = ltk->length;
                        }
                      }
                    }
                  }
                }
              }
            }
          }
        }
      } else if (ptk->kind == CDD_TOKEN_PREPROC_ENDIF && pp_d > 0) {
        pp_d--;
      }
    }
  }

  /* 2c. Multicall applet symbol prefixing & `main(...)` normalization */
  rc = cdd_multicall_apply(tree, config);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, rc_free);
  }

  /* 2d. LLP64 pointer-cast widening, SDK collision hygiene, & BSD shims */
  rc = msvc_port_extended_passes(tree, config);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, rc_free);
  }

  /* 2e. Windows PE/COFF DLL extern data import/export CST annotation */
  rc = msvc_annotate_dll_extern_data(tree, config);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, rc_free);
  }

  /* 2f. Win32 & DOS caller-frame vfork / in-process fork() wrapper lowering */
  rc = cdd_vfork_lowering_apply(tree, config);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, rc_free);
  }

  /* 4. Inject `typedef int __awm_nonempty_tu;` on empty translation units */
  if (config && (config->with_auto_win_msvc ||
                 config->target_profile != CDD_TARGET_PROFILE_DEFAULT)) {
    int has_c_decl = 0;
    for (i = 0; i < tree->root->num_children; i++) {
      if (tree->root->children[i].kind == CDD_CST_CHILD_NODE) {
        cdd_cst_node_t *top = tree->root->children[i].val.node;
        if (top->kind != CDD_CST_PREPROC_DIRECTIVE) {
          size_t k;
          for (k = 0; k < top->num_children; k++) {
            if (top->children[k].kind == CDD_CST_CHILD_NODE) {
              has_c_decl = 1;
              break;
            }
            if (top->children[k].val.token->length > 0) {
              has_c_decl = 1;
              break;
            }
          }
        }
      }
      if (has_c_decl)
        break;
    }
    if (!has_c_decl) {
      cdd_cst_node_t *tu_node = NULL;
      cdd_cst_builder_t bld;
      rc = cdd_cst_alloc_node(CDD_CST_UNKNOWN, &tu_node);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
      rc = cdd_cst_builder_init(&bld, tree, tu_node);
      if (rc != CDD_C_SUCCESS) {
        cdd_c_error_t rc_f = cdd_cst_node_free(tu_node);
        return cdd_c_keep_err(rc, cdd_c_keep_err(rc_free, rc_f));
      }
      rc = cdd_cst_bld_snippet(&bld, "typedef int __awm_nonempty_tu;\n");
      if (rc != CDD_C_SUCCESS) {
        cdd_c_error_t rc_f1 = cdd_cst_node_free(tu_node);
        cdd_c_error_t rc_f2 = cdd_cst_builder_free(&bld);
        return cdd_c_keep_err(
            rc, cdd_c_keep_err(rc_free, cdd_c_keep_err(rc_f1, rc_f2)));
      }
      rc = cdd_cst_insert_child_node_at(tree->root, tree->root->num_children,
                                        tu_node);
      if (rc != CDD_C_SUCCESS) {
        cdd_c_error_t rc_f1 = cdd_cst_node_free(tu_node);
        cdd_c_error_t rc_f2 = cdd_cst_builder_free(&bld);
        return cdd_c_keep_err(
            rc, cdd_c_keep_err(rc_free, cdd_c_keep_err(rc_f1, rc_f2)));
      }
      rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_builder_free(&bld));
    }
  }

  /* 5. Brace unbraced `if`/`else` single-statement branches containing
        block-wrapped Safe CRT calls (`strerror`, etc.) so Safe CRT never emits
        an orphaned `else` (`C2181`). */
  {
    int braced_sc = 0;
    rc = msvc_brace_unbraced_safe_crt_branches(tree, &braced_sc);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, rc_free);
    }
    if (braced_sc) {
      rc = cdd_cst_reparse_in_place(tree);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
    }
  }

  return rc_free;
}
