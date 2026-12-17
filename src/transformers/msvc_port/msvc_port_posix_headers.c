/**
 * @file msvc_port_posix_headers.c
 * @brief Preprocessor `#define` redefinition hygiene (`C4005`), PE/COFF DLL
 * `extern` data and `C4273` linkage lowering, GNU string shim injection, and
 * `auto-win-msvc` preamble synthesis.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/msvc_port_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `msvc_port_posix_headers.c`. */
#define C_LOW_FILE_SALT 0x36000
#endif

/**
 * @brief Checks if `tok` is an `#undef <ident>` directive token, optionally
 * extracting the `[out_us..out_ue)` identifier bounds inside `tok->start`.
 *
 * @param[in] tok Candidate `#undef` token.
 * @param[out] out_is_undef Set to 1 if `tok` is `#undef <ident>`, else 0.
 * @param[out] out_us Receives start byte offset of identifier in `tok->start`.
 * @param[out] out_ue Receives end byte offset of identifier in `tok->start`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_parse_undef_tok(const cdd_token_t *tok,
                                                     int *out_is_undef,
                                                     size_t *out_us,
                                                     size_t *out_ue) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 0;
  int has_u = 0;
  cdd_c_error_t rc;
  *out_is_undef = 0;
  *out_us = 0;
  *out_ue = 0;
  if (len < 7 || s[0] != '#')
    return CDD_C_SUCCESS;
  rc = c_low_skip_hspace(s, 1, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_has_word_at(s, len, p, "undef", &has_u);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!has_u)
    return CDD_C_SUCCESS;
  rc = c_low_skip_hspace(s, p + 5, len, out_us);
  if (rc != CDD_C_SUCCESS)
    return rc;
  *out_ue = *out_us;
  while (*out_ue < len && C_LOW_IS_ID_CHAR(s[*out_ue]))
    (*out_ue)++;
  if (*out_ue > *out_us)
    *out_is_undef = 1;
  return CDD_C_SUCCESS;
}

/*
 * @brief Sanitizes `#define` redefinitions (`C4005`) across CRT suppression
 * macros, `_USE_MATH_DEFINES`/`WIN32_LEAN_AND_MEAN`/`NOMINMAX`, fallback
 * `static_assert` shims, Winsock compatibility `#define`s (preserving vtable
 * `(*close)` and `.close`/`s->close` members), stdio redirection `#define`s,
 * and duplicate project `#define`s (`GLOB_ALTDIRFUNC`).
 */
NO_DISCARD cdd_c_error_t
msvc_sanitize_preproc_defines(cdd_cst_tree_t *tree, int *out_has_compat_macro) {
  static const struct {
    const char *name;
    int arity;
  } k_ws_defs[17] = {{"socket", 3},      {"bind", 3},        {"connect", 3},
                     {"accept", 3},      {"listen", 2},      {"recv", 4},
                     {"send", 4},        {"sendto", 6},      {"recvfrom", 6},
                     {"getsockopt", 5},  {"setsockopt", 5},  {"closesocket", 1},
                     {"close", 1},       {"ioctl", 3},       {"poll", 3},
                     {"getaddrinfo", 4}, {"freeaddrinfo", 1}};
  static const char *const k_stdio_defs[9] = {"FILE",   "printf",  "fprintf",
                                              "putc",   "putchar", "fflush",
                                              "ferror", "getc",    "clearerr"};
  static const char *const k_arity_params[6] = {"_a1",
                                                "_a1, _a2",
                                                "_a1, _a2, _a3",
                                                "_a1, _a2, _a3, _a4",
                                                "_a1, _a2, _a3, _a4, _a5",
                                                "_a1, _a2, _a3, _a4, _a5, _a6"};
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  char top_names[32][64];
  char top_vals[32][96];
  size_t num_top = 0;
  int pp_d = 0;
  size_t i;
  cdd_c_error_t rc;

  *out_has_compat_macro = 0;
  for (i = 0; i < n; i++) {
    cdd_token_t *t = &toks[i];
    const char *s = (const char *)t->start;
    size_t len = t->length;
    if (len == 0)
      continue;
    if (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
        t->kind == CDD_TOKEN_PREPROC_IFNDEF) {
      pp_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_PREPROC_ENDIF) {
      if (pp_d > 0)
        pp_d--;
      continue;
    }
    if (t->kind == CDD_TOKEN_OTHER && pp_d == 0) {
      int is_u = 0;
      size_t us = 0;
      size_t ue = 0;
      rc = msvc_parse_undef_tok(t, &is_u, &us, &ue);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_u && ue - us < 64) {
        size_t ti;
        for (ti = 0; ti < num_top; ti++) {
          if (strlen(top_names[ti]) == ue - us &&
              memcmp(top_names[ti], s + us, ue - us) == 0) {
            top_names[ti][0] = '\0';
          }
        }
      }
      continue;
    }
    if (t->kind != CDD_TOKEN_PREPROC_DEFINE)
      continue;

    {
      size_t p = 0;
      size_t nm_s = 0;
      size_t nm_e;
      size_t id_l;
      char nm[64];
      size_t pk = 0;

      if (s[0] != '#')
        continue;
      rc = c_low_skip_hspace(s, 1, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (p + 6 > len || memcmp(s + p, "define", 6) != 0)
        continue;
      rc = c_low_skip_hspace(s, p + 6, len, &nm_s);
      if (rc != CDD_C_SUCCESS)
        return rc;
      nm_e = nm_s;
      while (nm_e < len && C_LOW_IS_ID_CHAR(s[nm_e]))
        nm_e++;
      id_l = nm_e - nm_s;
      if (id_l == 0 || id_l >= 64)
        continue;
      memcpy(nm, s + nm_s, id_l);
      nm[id_l] = '\0';

      rc = c_low_prev_nz(toks, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;

      /* 1. Strip upstream CRT / Winsock deprecation-suppression `#define`s */
      if ((strncmp(nm, "_CRT_", 5) == 0 || strncmp(nm, "_WINSOCK_", 9) == 0) &&
          ((id_l > 12 && strcmp(nm + id_l - 12, "_NO_WARNINGS") == 0) ||
           (id_l > 13 && strcmp(nm + id_l - 13, "_NO_DEPRECATE") == 0))) {
        rc = replace_token_with_text(tree, t, CDD_TOKEN_OTHER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }

      /* 2. Wrap bare `_USE_MATH_DEFINES`, `WIN32_LEAN_AND_MEAN`, `NOMINMAX` */
      if (strcmp(nm, "_USE_MATH_DEFINES") == 0 ||
          strcmp(nm, "WIN32_LEAN_AND_MEAN") == 0 ||
          strcmp(nm, "NOMINMAX") == 0) {
        int already_g = 0;
        if (pk > 0 && (toks[pk - 1].kind == CDD_TOKEN_PREPROC_IFNDEF ||
                       toks[pk - 1].kind == CDD_TOKEN_PREPROC_IFDEF)) {
          rc = msvc_tok_contains_str(&toks[pk - 1], nm, &already_g);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!already_g) {
          struct c_low_strbuf_t sb;
          const char *pooled = NULL;
          size_t olen;
          memset(&sb, 0, sizeof(sb));
          rc = c_low_sb_append_n(&sb, 3, "#ifndef ", nm, "\n");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          rc = c_low_sb_append_len(&sb, s, len);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          rc = c_low_sb_append(&sb, "\n#endif");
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
        continue;
      }

      /* 3. Guard fallback `#define static_assert(...)` against UCRT C11 */
      if (strcmp(nm, "static_assert") == 0) {
        int already_sa = 0;
        if (pk > 0 && (toks[pk - 1].kind == CDD_TOKEN_PREPROC_IFDEF ||
                       toks[pk - 1].kind == CDD_TOKEN_PREPROC_IFNDEF ||
                       toks[pk - 1].kind == CDD_TOKEN_PREPROC_ELIF)) {
          rc = msvc_tok_contains_str(&toks[pk - 1], "static_assert",
                                     &already_sa);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!already_sa) {
          struct c_low_strbuf_t sb;
          const char *pooled = NULL;
          size_t olen;
          memset(&sb, 0, sizeof(sb));
          rc = c_low_sb_append(
              &sb, "#if defined(_MSC_VER) && defined(__STDC_VERSION__) && "
                   "__STDC_VERSION__ >= 201112L\n#ifndef static_assert\n"
                   "#define static_assert _Static_assert\n#endif\n"
                   "#elif !defined(static_assert)\n");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          rc = c_low_sb_append_len(&sb, s, len);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          rc = c_low_sb_append(&sb, "\n#endif");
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
        continue;
      }

      /* 4. Winsock, stdio redirection, `GLOB_ALTDIRFUNC`, & duplicate top-level
            `#define`s */
      {
        int ws_arity = 0;
        int in_stdio = 0;
        int is_glob_alt = (strcmp(nm, "GLOB_ALTDIRFUNC") == 0);
        int is_dup_top = 0;
        size_t wi;

        for (wi = 0; wi < 17; wi++) {
          if (strcmp(nm, k_ws_defs[wi].name) == 0) {
            ws_arity = k_ws_defs[wi].arity;
            break;
          }
        }
        if (ws_arity == 0) {
          for (wi = 0; wi < 9; wi++) {
            if (strcmp(nm, k_stdio_defs[wi]) == 0) {
              in_stdio = 1;
              break;
            }
          }
        }
        if (ws_arity > 0 || in_stdio)
          *out_has_compat_macro = 1;

        if (pp_d == 0) {
          size_t vs = 0;
          size_t ve = len;
          char vbuf[96];
          size_t vl;
          size_t ti;
          int found_top = 0;
          rc = c_low_skip_hspace(s, nm_e, len, &vs);
          if (rc != CDD_C_SUCCESS)
            return rc;
          while (ve > vs && isspace((unsigned char)s[ve - 1])) {
            ve--;
          }
          vl = (ve - vs < 95) ? (ve - vs) : 95;
          memcpy(vbuf, s + vs, vl);
          vbuf[vl] = '\0';
          for (ti = 0; ti < num_top; ti++) {
            if (strcmp(top_names[ti], nm) == 0) {
              found_top = 1;
              if (strcmp(top_vals[ti], vbuf) != 0)
                is_dup_top = 1;
              CDD_SNPRINTF(top_vals[ti], sizeof(top_vals[0]), "%s", vbuf);
              break;
            }
          }
          if (!found_top && num_top < 32) {
            CDD_SNPRINTF(top_names[num_top], sizeof(top_names[0]), "%s", nm);
            CDD_SNPRINTF(top_vals[num_top], sizeof(top_vals[0]), "%s", vbuf);
            num_top++;
          }
        }

        if (ws_arity > 0 || in_stdio || is_glob_alt || is_dup_top) {
          int already_u = 0;
          size_t chk_i = 0;
          if (pk >= 1 && toks[pk - 1].kind == CDD_TOKEN_OTHER) {
            chk_i = pk;
          } else if (pk >= 2 && toks[pk - 1].kind == CDD_TOKEN_PREPROC_ENDIF &&
                     toks[pk - 2].kind == CDD_TOKEN_OTHER) {
            chk_i = pk - 1;
          }
          if (chk_i > 0) {
            int is_u = 0;
            size_t us = 0;
            size_t ue = 0;
            rc = msvc_parse_undef_tok(&toks[chk_i - 1], &is_u, &us, &ue);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_u && ue - us == id_l &&
                memcmp(toks[chk_i - 1].start + us, nm, id_l) == 0) {
              already_u = 1;
            }
          }
          if (!already_u) {
            struct c_low_strbuf_t sb;
            const char *pooled = NULL;
            size_t olen;
            int upgraded_ws = 0;
            memset(&sb, 0, sizeof(sb));
            rc = c_low_sb_append_n(&sb, 5, "#ifdef ", nm, "\n#undef ", nm,
                                   "\n#endif\n");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            if (ws_arity > 0 && !(nm_e < len && s[nm_e] == '(')) {
              size_t bs = 0;
              size_t be = len;
              rc = c_low_skip_hspace(s, nm_e, len, &bs);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              while (be > bs && isspace((unsigned char)s[be - 1])) {
                be--;
              }
              if (be > bs && be - bs < 64 && C_LOW_IS_ID_START(s[bs])) {
                size_t bk = bs + 1;
                while (bk < be && C_LOW_IS_ID_CHAR(s[bk]))
                  bk++;
                if (bk == be &&
                    !(be - bs == id_l && memcmp(s + bs, nm, id_l) == 0)) {
                  char tgt[64];
                  const char *pstr = k_arity_params[ws_arity - 1];
                  memcpy(tgt, s + bs, be - bs);
                  tgt[be - bs] = '\0';
                  rc = c_low_sb_append_n(&sb, 9, "#define ", nm, "(", pstr,
                                         ") ", tgt, "(", pstr, ")");
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                  }
                  upgraded_ws = 1;
                }
              }
            }
            if (!upgraded_ws) {
              rc = c_low_sb_append_len(&sb, s, len);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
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
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if identifier token `nm_tok` matches the configured DLL data
 * symbol filter (`config->dll_data_symbols`, or all non-CRT data symbols when
 * `config->num_dll_data_symbols == 0`).
 *
 * @param[in] nm_tok Candidate identifier token.
 * @param[in] config Active transformation configuration.
 * @param[out] out_match Set to 1 if `nm_tok` should be annotated, else 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
msvc_dll_sym_matches(const cdd_token_t *nm_tok,
                     const cdd_transform_config_t *config, int *out_match) {
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_match = 0;
  if (config->num_dll_data_symbols == 0) {
    *out_match = 1;
    return CDD_C_SUCCESS;
  }
  for (k = 0; k < config->num_dll_data_symbols; k++) {
    const char *s = config->dll_data_symbols[k];
    size_t sl = strlen(s);
    if (nm_tok->length == sl && memcmp(nm_tok->start, s, sl) == 0) {
      *out_match = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Classifies a single `extern` declarator token slice `toks[ds..de)` as
 * either a global data variable (`*out_is_data = 1`, setting `*out_nm_tok`) or
 * a function prototype / empty declarator (`*out_is_data = 0`).
 *
 * @param[in] toks Base token array.
 * @param[in] ds Inclusive start index of declarator.
 * @param[in] de Exclusive end index of declarator.
 * @param[out] out_is_data Set to 1 for global data declarations, 0 for
 * functions.
 * @param[out] out_nm_tok Receives declared identifier token when
 * `*out_is_data == 1`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_parse_dll_data_declarator(
    const cdd_token_t *toks, size_t ds, size_t de, int *out_is_data,
    const cdd_token_t **out_nm_tok) {
  size_t p = ds;
  cdd_c_error_t rc;

  *out_is_data = 0;
  *out_nm_tok = NULL;
  while (p < de) {
    int is_cvr = 0;
    if (toks[p].length == 0 || toks[p].kind == CDD_TOKEN_STAR) {
      p++;
      continue;
    }
    rc = c_low_is_cvr_qual_tok(&toks[p], &is_cvr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_cvr) {
      p++;
      continue;
    }
    break;
  }
  if (p >= de)
    return CDD_C_SUCCESS;

  if (toks[p].kind == CDD_TOKEN_IDENTIFIER) {
    size_t nk = 0;
    rc = c_low_next_nz(toks, p + 1, de, &nk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (nk < de && toks[nk].kind == CDD_TOKEN_LPAREN)
      return CDD_C_SUCCESS;
    *out_is_data = 1;
    *out_nm_tok = &toks[p];
    return CDD_C_SUCCESS;
  }

  if (toks[p].kind == CDD_TOKEN_LPAREN) {
    size_t rp = p + 1;
    int pd = 1;
    int has_inner_star = 0;
    int found_id = 0;
    size_t inner_id = 0;
    size_t in_nk = 0;
    size_t after_rp = 0;

    while (rp < de) {
      if (toks[rp].kind == CDD_TOKEN_LPAREN) {
        pd++;
      } else if (toks[rp].kind == CDD_TOKEN_RPAREN) {
        pd--;
        if (pd == 0)
          break;
      } else if (pd == 1 && !found_id) {
        if (toks[rp].kind == CDD_TOKEN_STAR) {
          has_inner_star = 1;
        } else if (toks[rp].kind == CDD_TOKEN_IDENTIFIER) {
          int is_cvr = 0;
          rc = c_low_is_cvr_qual_tok(&toks[rp], &is_cvr);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_cvr) {
            found_id = 1;
            inner_id = rp;
          }
        }
      }
      rp++;
    }
    if (pd != 0 || !found_id)
      return CDD_C_SUCCESS;
    rc = c_low_next_nz(toks, inner_id + 1, rp, &in_nk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (in_nk < rp && toks[in_nk].kind == CDD_TOKEN_LPAREN)
      return CDD_C_SUCCESS;
    rc = c_low_next_nz(toks, rp + 1, de, &after_rp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!has_inner_star && after_rp < de &&
        toks[after_rp].kind == CDD_TOKEN_LPAREN) {
      return CDD_C_SUCCESS;
    }
    *out_is_data = 1;
    *out_nm_tok = &toks[inner_id];
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Injects an idempotent PE/COFF `#ifndef <DATA_MACRO> ... #endif`
 * `__declspec(dllexport)` / `__declspec(dllimport)` / `extern` guard block
 * after the header include guard (if any) and replaces leading `extern` on
 * matching global data declarations (splitting multi-declarator `extern` data
 * statements while leaving function prototypes untouched).
 */
NO_DISCARD cdd_c_error_t msvc_annotate_dll_extern_data(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  const char *macro;
  size_t mlen;
  cdd_token_t *toks;
  size_t n;
  int already_def = 0;
  size_t i;
  struct msvc_pp_bd_t pp;
  int ext_c_bd = 0;
  int pend_ext_c = 0;
  int pd = 0;
  cdd_c_error_t rc;

  if (!config || !config->dll_export_macro ||
      config->dll_export_macro[0] == '\0' || !tree->base_tokens) {
    return CDD_C_SUCCESS;
  }

  macro = config->dll_export_macro;
  mlen = strlen(macro);
  toks = tree->base_tokens->tokens;
  n = tree->base_tokens->size;

  for (i = 0; i < n; i++) {
    if (toks[i].kind == CDD_TOKEN_PREPROC_DEFINE ||
        toks[i].kind == CDD_TOKEN_PREPROC_IFNDEF) {
      int has_m = 0;
      rc = msvc_tok_contains_str(&toks[i], macro, &has_m);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (has_m) {
        already_def = 1;
        break;
      }
    }
  }

  /* 1. Replace/split top-level `extern` global data declarations first so
        token indices and header-guard `toks[f0]`/`toks[f1]` slices remain
        clean before guard injection */
  memset(&pp, 0, sizeof(pp));
  for (i = 0; i < n; i++) {
    cdd_token_t *t = &toks[i];
    int prev_bd = pp.bd;
    if (t->length == 0)
      continue;
    rc = msvc_pp_brace_step(&pp, t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (t->kind == CDD_TOKEN_LBRACE && pend_ext_c) {
      ext_c_bd++;
      pend_ext_c = 0;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE && ext_c_bd > 0 && pp.bd < ext_c_bd) {
      ext_c_bd--;
      continue;
    }
    if (prev_bd != ext_c_bd)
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
    if (pd == 0 && t->kind == CDD_TOKEN_IDENTIFIER && t->length == 6 &&
        memcmp(t->start, "extern", 6) == 0) {
      size_t nk = 0;
      size_t sk;
      int spd = 0;
      int sbd = 0;
      int pend_agg = 0;
      size_t semi_i = 0;
      size_t d_ends[16];
      size_t n_decls = 0;

      rc = c_low_next_nz(toks, i + 1, n, &nk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (nk < n && toks[nk].kind == CDD_TOKEN_STRING) {
        size_t after_str = 0;
        rc = c_low_next_nz(toks, nk + 1, n, &after_str);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (after_str < n && toks[after_str].kind == CDD_TOKEN_LBRACE)
          pend_ext_c = 1;
        i = nk;
        continue;
      }

      for (sk = nk; sk < n; sk++) {
        enum cdd_token_kind_t kk = toks[sk].kind;
        if (toks[sk].length == 0)
          continue;
        if (sbd == 0 && spd == 0 &&
            (kk == CDD_TOKEN_KEYWORD_STRUCT ||
             (toks[sk].length == 5 &&
              memcmp(toks[sk].start, "union", 5) == 0) ||
             (toks[sk].length == 4 &&
              memcmp(toks[sk].start, "enum", 4) == 0))) {
          pend_agg = 1;
        } else if (kk == CDD_TOKEN_LBRACE) {
          if (sbd == 0 && !pend_agg)
            break;
          sbd++;
          pend_agg = 0;
        } else if (kk == CDD_TOKEN_RBRACE) {
          if (sbd > 0)
            sbd--;
        } else if (kk == CDD_TOKEN_LPAREN || kk == CDD_TOKEN_LBRACKET) {
          pend_agg = 0;
          spd++;
        } else if (kk == CDD_TOKEN_RPAREN || kk == CDD_TOKEN_RBRACKET) {
          if (spd > 0)
            spd--;
        } else if (sbd == 0 && spd == 0 && kk == CDD_TOKEN_COMMA) {
          pend_agg = 0;
          if (n_decls < 15)
            d_ends[n_decls++] = sk;
        } else if (sbd == 0 && spd == 0 && kk == CDD_TOKEN_SEMICOLON) {
          d_ends[n_decls++] = sk;
          semi_i = sk;
          break;
        } else if (kk == CDD_TOKEN_STAR || kk == CDD_TOKEN_ASSIGN) {
          pend_agg = 0;
        }
      }

      if (semi_i > nk) {
        size_t base_end = nk;
        size_t decl0_s = d_ends[0];
        int b_bd = 0;
        size_t bk;
        int d_match[16];
        size_t match_cnt = 0;
        int any_non_data = 0;
        size_t dm;

        for (bk = nk; bk < d_ends[0]; bk++) {
          if (toks[bk].length == 0)
            continue;
          if (toks[bk].kind == CDD_TOKEN_LBRACE) {
            b_bd++;
            base_end = bk + 1;
          } else if (toks[bk].kind == CDD_TOKEN_RBRACE && b_bd > 0) {
            b_bd--;
            base_end = bk + 1;
          } else if (b_bd == 0) {
            if ((toks[bk].length == 10 &&
                 memcmp(toks[bk].start, "__declspec", 10) == 0) ||
                (toks[bk].length == 13 &&
                 memcmp(toks[bk].start, "__attribute__", 13) == 0)) {
              size_t ap = bk + 1;
              int apd = 0;
              while (ap < d_ends[0]) {
                if (toks[ap].kind == CDD_TOKEN_LPAREN)
                  apd++;
                else if (toks[ap].kind == CDD_TOKEN_RPAREN) {
                  apd--;
                  if (apd == 0) {
                    bk = ap;
                    base_end = ap + 1;
                    break;
                  }
                }
                ap++;
              }
            } else if (toks[bk].kind == CDD_TOKEN_STAR) {
              decl0_s = bk;
              break;
            } else if (toks[bk].kind == CDD_TOKEN_LPAREN) {
              size_t pk0 = 0;
              rc = c_low_prev_nz(toks, bk, &pk0);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (pk0 > nk && toks[pk0 - 1].kind == CDD_TOKEN_IDENTIFIER)
                decl0_s = pk0 - 1;
              else
                decl0_s = bk;
              break;
            }
          }
        }
        if (decl0_s == d_ends[0]) {
          size_t tail_s = d_ends[0];
          size_t pk_id = 0;
          for (bk = base_end; bk < d_ends[0]; bk++) {
            if (toks[bk].kind == CDD_TOKEN_LBRACKET ||
                toks[bk].kind == CDD_TOKEN_ASSIGN) {
              tail_s = bk;
              break;
            }
          }
          rc = c_low_prev_nz(toks, tail_s, &pk_id);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (pk_id > nk)
            decl0_s = pk_id - 1;
        }

        for (dm = 0; dm < n_decls; dm++) {
          size_t ds = (dm == 0) ? decl0_s : (d_ends[dm - 1] + 1);
          size_t de = d_ends[dm];
          int is_data = 0;
          const cdd_token_t *nm_tok = NULL;
          d_match[dm] = 0;
          rc = msvc_parse_dll_data_declarator(toks, ds, de, &is_data, &nm_tok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_data) {
            any_non_data = 1;
          } else {
            int m_ok = 0;
            rc = msvc_dll_sym_matches(nm_tok, config, &m_ok);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (m_ok) {
              d_match[dm] = 1;
              match_cnt++;
            }
          }
        }

        if (match_cnt > 0 && !any_non_data && decl0_s > nk) {
          if (n_decls == 1) {
            const char *pm = NULL;
            rc = cdd_pool_string_safe(tree, macro, &pm);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pm,
                                         mlen);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            char *base_ty = NULL;
            struct c_low_strbuf_t dsb;
            rc = c_low_slice_text_dup(toks, nk, decl0_s, &base_ty);
            if (rc != CDD_C_SUCCESS)
              return rc;
            memset(&dsb, 0, sizeof(dsb));
            for (dm = 0; dm < n_decls; dm++) {
              size_t ds = (dm == 0) ? decl0_s : (d_ends[dm - 1] + 1);
              size_t de = d_ends[dm];
              char *dpart = NULL;
              rc = c_low_slice_text_dup(toks, ds, de, &dpart);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(base_ty);
                return cdd_c_keep_err(rc, c_low_sb_free(&dsb));
              }
              rc = c_low_sb_append_n(&dsb, 6, dm > 0 ? "\n" : "",
                                     d_match[dm] ? macro : "extern", " ",
                                     base_ty, " ", dpart);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(dpart);
                C_CDD_FREE(base_ty);
                return cdd_c_keep_err(rc, c_low_sb_free(&dsb));
              }
              C_CDD_FREE(dpart);
              rc = c_low_sb_append(&dsb, ";");
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(base_ty);
                return cdd_c_keep_err(rc, c_low_sb_free(&dsb));
              }
            }
            C_CDD_FREE(base_ty);
            rc = msvc_replace_token_span(tree, i, semi_i, dsb.data);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&dsb));
            }
            rc = c_low_sb_free(&dsb);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        i = semi_i;
      }
    }
  }

  /* 2. Inject idempotent `#ifndef <DATA_MACRO> ... #endif` PE/COFF guard block
        after the header include guard (or at top of TU if unguarded) */
  if (!already_def) {
    size_t f0 = 0;
    rc = c_low_next_nz(toks, 0, n, &f0);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (f0 < n) {
      char def_eg[128];
      const char *eg =
          (config->dll_exports_guard && config->dll_exports_guard[0] != '\0')
              ? config->dll_exports_guard
              : NULL;
      const char *sg =
          (config->dll_static_guard && config->dll_static_guard[0] != '\0')
              ? config->dll_static_guard
              : NULL;
      size_t anchor_i = f0;
      int inject_after = 0;
      struct c_low_strbuf_t gsb;
      const char *pooled = NULL;
      size_t olen;

      if (!eg) {
        CDD_SNPRINTF(def_eg, sizeof(def_eg), "%s_EXPORTS", macro);
        eg = def_eg;
      }

      if (toks[f0].kind == CDD_TOKEN_PREPROC_PRAGMA) {
        int has_once = 0;
        rc = msvc_tok_contains_str(&toks[f0], "once", &has_once);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (has_once) {
          anchor_i = f0;
          inject_after = 1;
        }
      } else if (toks[f0].kind == CDD_TOKEN_PREPROC_IFNDEF ||
                 toks[f0].kind == CDD_TOKEN_PREPROC_IFDEF) {
        size_t f1 = 0;
        rc = c_low_next_nz(toks, f0 + 1, n, &f1);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (f1 < n && toks[f1].kind == CDD_TOKEN_PREPROC_DEFINE) {
          const char *ds = (const char *)toks[f1].start;
          size_t dp = 0;
          size_t ns = 0;
          size_t ne;
          rc = c_low_skip_hspace(ds, 1, toks[f1].length, &dp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_skip_hspace(ds, dp + 6, toks[f1].length, &ns);
          if (rc != CDD_C_SUCCESS)
            return rc;
          ne = ns;
          while (ne < toks[f1].length && C_LOW_IS_ID_CHAR(ds[ne]))
            ne++;
          if (ne > ns && ne - ns < 96) {
            char gnm[96];
            int match_g = 0;
            memcpy(gnm, ds + ns, ne - ns);
            gnm[ne - ns] = '\0';
            rc = msvc_tok_contains_str(&toks[f0], gnm, &match_g);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (match_g) {
              anchor_i = f1;
              inject_after = 1;
            }
          }
        }
      }

      memset(&gsb, 0, sizeof(gsb));
      if (inject_after) {
        rc = c_low_sb_append_len(&gsb, (const char *)toks[anchor_i].start,
                                 toks[anchor_i].length);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
        }
        rc = c_low_sb_append(&gsb, "\n");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
        }
      }
      rc = c_low_sb_append_n(&gsb, 3, "#ifndef ", macro, "\n");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
      }
      rc = c_low_sb_append_n(
          &gsb, 3,
          sg ? "#if (defined(_WIN32) || defined(__CYGWIN__)) && !defined("
             : "#if defined(_WIN32) || defined(__CYGWIN__)",
          sg ? sg : "", sg ? ")\n" : "\n");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
      }
      rc = c_low_sb_append_n(&gsb, 9, "#ifdef ", eg, "\n#define ", macro,
                             " extern __declspec(dllexport)\n#else\n#define ",
                             macro,
                             " extern __declspec(dllimport)\n#endif\n#else\n"
                             "#define ",
                             macro, " extern\n#endif\n#endif");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
      }
      if (!inject_after) {
        rc = c_low_sb_append(&gsb, "\n");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
        }
        rc = c_low_sb_append_len(&gsb, (const char *)toks[anchor_i].start,
                                 toks[anchor_i].length);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
        }
      }
      olen = gsb.len;
      rc = cdd_pool_string_safe(tree, gsb.data, &pooled);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
      }
      rc = c_low_sb_free(&gsb);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, &toks[anchor_i], toks[anchor_i].kind,
                                   pooled, olen);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  return CDD_C_SUCCESS;
}

/*
 * @brief Prepends `<stdint.h>`, `__AWM_FMT64`, `__awm_iptr_abs`,
 * `__awm_tv_timep`, and `__awm_bsd_tm_*` helper preambles onto token 0.
 */
NO_DISCARD cdd_c_error_t
msvc_ext_inject_awm_preamble(cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx) {
  cdd_c_error_t rc = CDD_C_SUCCESS;
  const char *ps = NULL;
  size_t hcap = tree->base_tokens->tokens[0].length + 2800;
  void *raw_hdr = NULL;
  char *hdr_b = NULL;
  size_t hpos = 0;
  rc = gnu_malloc(hcap, &raw_hdr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  hdr_b = (char *)raw_hdr;
  if (ctx->needs_stdint) {
    hpos += (size_t)CDD_SNPRINTF(hdr_b + hpos, hcap - hpos,
                                 "#include <stdint.h>\n");
  }
  if (ctx->needs_fmt64) {
    hpos += (size_t)CDD_SNPRINTF(
        hdr_b + hpos, hcap - hpos,
        "#ifndef __AWM_FMT64_DEFINED\n#define __AWM_FMT64_DEFINED\n"
        "#if defined(_MSC_VER) || defined(__WATCOMC__)\n"
        "typedef __int64 __awm_i64_t;\n"
        "typedef unsigned __int64 __awm_u64_t;\n"
        "#define __AWM_PRId64 \"I64d\"\n#define __AWM_PRIi64 \"I64i\"\n"
        "#define __AWM_PRIu64 \"I64u\"\n#define __AWM_PRIx64 \"I64x\"\n"
        "#define __AWM_PRIX64 \"I64X\"\n");
    hpos += (size_t)CDD_SNPRINTF(
        hdr_b + hpos, hcap - hpos,
        "#elif defined(__GNUC__)\n"
        "__extension__ typedef long long __awm_i64_t;\n"
        "__extension__ typedef unsigned long long __awm_u64_t;\n"
        "#define __AWM_PRId64 \"lld\"\n#define __AWM_PRIi64 \"lli\"\n"
        "#define __AWM_PRIu64 \"llu\"\n#define __AWM_PRIx64 \"llx\"\n"
        "#define __AWM_PRIX64 \"llX\"\n#else\n"
        "typedef long long __awm_i64_t;\n"
        "typedef unsigned long long __awm_u64_t;\n");
    hpos += (size_t)CDD_SNPRINTF(
        hdr_b + hpos, hcap - hpos,
        "#define __AWM_PRId64 \"lld\"\n#define __AWM_PRIi64 \"lli\"\n"
        "#define __AWM_PRIu64 \"llu\"\n#define __AWM_PRIx64 \"llx\"\n"
        "#define __AWM_PRIX64 \"llX\"\n#endif\n#endif\n");
  }
  if (ctx->needs_iptr_abs) {
    hpos += (size_t)CDD_SNPRINTF(
        hdr_b + hpos, hcap - hpos,
        "#ifndef __AWM_IPTR_ABS_DEFINED\n#define __AWM_IPTR_ABS_DEFINED\n"
        "static __inline intptr_t __awm_iptr_abs(intptr_t v) { "
        "return v < 0 ? -v : v; }\n#endif\n");
  }
  if (ctx->needs_tv_timep) {
    hpos += (size_t)CDD_SNPRINTF(
        hdr_b + hpos, hcap - hpos,
        "#include <time.h>\n#ifndef __AWM_TV_TIMEP_DEFINED\n"
        "#define __AWM_TV_TIMEP_DEFINED\n"
        "static __inline const time_t *__awm_tv_timep(long long s) {\n"
        "#if defined(_MSC_VER)\n  static __declspec(thread) time_t t;\n"
        "#else\n  static time_t t;\n#endif\n  t = (time_t)s; return &t;\n"
        "}\n#endif\n");
  }
  if (ctx->needs_bsd_tm) {
    hpos += (size_t)CDD_SNPRINTF(
        hdr_b + hpos, hcap - hpos,
        "#include <time.h>\n#ifndef __AWM_BSD_TM_DEFINED\n"
        "#define __AWM_BSD_TM_DEFINED\n"
        "static __inline long __awm_bsd_tm_gmtoff(const struct tm *tp) {\n"
        "#if defined(_MSC_VER)\n  long tz = 0; _get_timezone(&tz); "
        "return -tz + ((tp && tp->tm_isdst > 0) ? 3600L : 0L);\n"
        "#elif defined(__WATCOMC__)\n  (void)tp; return -(long)timezone;\n"
        "#else\n  return tp ? (long)tp->tm_gmtoff : 0L;\n#endif\n}\n");
    hpos += (size_t)CDD_SNPRINTF(
        hdr_b + hpos, hcap - hpos,
        "static __inline const char *__awm_bsd_tm_zone(const struct tm *tp) "
        "{\n#if defined(_MSC_VER)\n  return _tzname[(tp && tp->tm_isdst > 0) "
        "? 1 : 0];\n#elif defined(__WATCOMC__)\n  return tzname[(tp && "
        "tp->tm_isdst > 0) ? 1 : 0];\n#else\n  return tp ? tp->tm_zone : "
        "\"UTC\";\n#endif\n}\n#endif\n");
  }
  CDD_SNPRINTF(hdr_b + hpos, hcap - hpos, "%.*s",
               (int)tree->base_tokens->tokens[0].length,
               (const char *)tree->base_tokens->tokens[0].start);
  rc = cdd_pool_string_safe(tree, hdr_b, &ps);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(hdr_b);
    return rc;
  }
  C_CDD_FREE(hdr_b);
  rc = replace_token_with_text(tree, &tree->base_tokens->tokens[0],
                               tree->base_tokens->tokens[0].kind, ps,
                               strlen(ps));
  if (rc != CDD_C_SUCCESS)
    return rc;
  return CDD_C_SUCCESS;
}
