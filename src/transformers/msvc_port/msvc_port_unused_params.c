/**
 * @file msvc_port_unused_params.c
 * @brief Unreferenced formal parameter (`C4100` / `-Wunused-parameter`)
 * lowering pass and project-header function-macro scanner.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/msvc_port_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `msvc_port_unused_params.c`. */
#define C_LOW_FILE_SALT 0x3B000
#endif

/**
 * @brief Extracts the included header path and delimiter style (`"..."` vs
 * `<...>`) from an `#include` directive slice `raw[0..len)`.
 *
 * @param[in] raw Raw `#include` directive characters.
 * @param[in] len Length of `raw` in bytes.
 * @param[out] out_rel Receives start of header path inside delimiters, or NULL
 * if malformed or empty.
 * @param[out] out_rlen Receives byte length of `*out_rel`.
 * @param[out] out_angled Set to 1 for `<...>`, 0 for `"..."`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_extract_inc_rel_path(const char *raw,
                                                          size_t len,
                                                          const char **out_rel,
                                                          size_t *out_rlen,
                                                          int *out_angled) {
  const char *q1 = (const char *)memchr(raw, '"', len);
  const char *a1 = (const char *)memchr(raw, '<', len);
  const char *open_p = (q1 != NULL) ? q1 : a1;
  char close_c = (q1 != NULL) ? '"' : '>';
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_rel = NULL;
  *out_rlen = 0;
  *out_angled = ((int)(q1 == NULL) & (int)(a1 != NULL));
  if (open_p != NULL) {
    size_t rem = len - (size_t)(open_p - raw) - 1u;
    const char *close_p = (const char *)memchr(open_p + 1, close_c, rem);
    if (((int)(close_p != NULL) & (int)(close_p != open_p + 1)) != 0) {
      *out_rel = open_p + 1;
      *out_rlen = (size_t)(close_p - (open_p + 1));
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if header line `s[0..len)` defines function-like macro
 * `#define <fn_name>(...)`.
 *
 * @param[in] s Header source line text.
 * @param[in] len Length of `s` in bytes.
 * @param[in] fn_name Target function identifier bytes.
 * @param[in] fn_len Length of `fn_name` in bytes.
 * @param[out] out_match Set to 1 if `s` defines `#define <fn_name>(...)`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_line_defines_fn_macro(const char *s,
                                                           size_t len,
                                                           const char *fn_name,
                                                           size_t fn_len,
                                                           int *out_match) {
  size_t p = 0;
  cdd_c_error_t rc;
  *out_match = 0;
  rc = c_low_skip_hspace(s, 0, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (p >= len || s[p] != '#')
    return CDD_C_SUCCESS;
  rc = c_low_skip_hspace(s, p + 1, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (p + 6 >= len || memcmp(s + p, "define", 6) != 0 ||
      C_LOW_IS_ID_CHAR(s[p + 6])) {
    return CDD_C_SUCCESS;
  }
  rc = c_low_skip_hspace(s, p + 6, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (p + fn_len < len && memcmp(s + p, fn_name, fn_len) == 0 &&
      s[p + fn_len] == '(') {
    *out_match = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans a local or `-I` project header (and 1 nested hop of included
 * project headers) for `#define <fn_name>(...)`.
 *
 * @param[in] rel_inc Included relative header path (without quotes/brackets).
 * @param[in] rel_len Length of `rel_inc` in bytes.
 * @param[in] cur_dir Directory of including file for `"..."`, or NULL for
 * `<...>`.
 * @param[in] inc_dirs Optional `-I` include directories, or NULL.
 * @param[in] n_inc Number of entries in `inc_dirs`.
 * @param[in] depth Current nesting depth (`0` = direct TU include).
 * @param[in] fn_name Target function identifier bytes.
 * @param[in] fn_len Length of `fn_name` in bytes.
 * @param[in,out] io_found Set to 1 and stops scanning once matched.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_scan_hdr_for_fn_macro(
    const char *rel_inc, size_t rel_len, const char *cur_dir,
    const char *const *inc_dirs, size_t n_inc, int depth, const char *fn_name,
    size_t fn_len, int *io_found) {
  size_t use_cur = (cur_dir != NULL) ? 1u : 0u;
  size_t di;
  cdd_c_error_t rc;

  for (di = 0; di < use_cur + n_inc && !*io_found; di++) {
    const char *dir = (use_cur && di == 0) ? cur_dir : inc_dirs[di - use_cur];
    if (dir[0] != '\0') {
      struct c_low_strbuf_t pb;
      FILE *fp = NULL;
      char hdr_dir[512];
      const char *last_sep;
      size_t dcap = sizeof(hdr_dir) - 1u;
      size_t dlen;
      memset(&pb, 0, sizeof(pb));
      rc = c_low_sb_append_n(&pb, 2, dir, "/");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&pb));
      }
      rc = c_low_sb_append_len(&pb, rel_inc, rel_len);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&pb));
      }
      last_sep = strrchr(pb.data, '/');
#if defined(_WIN32)
      {
        const char *bs_sep = strrchr(pb.data, '\\');
        if (bs_sep != NULL && bs_sep > last_sep)
          last_sep = bs_sep;
      }
#endif
      dlen = (size_t)(last_sep - pb.data);
      dlen -= (dlen > dcap) * (dlen - dcap);
      memcpy(hdr_dir, pb.data, dlen);
      hdr_dir[dlen] = '\0';
#if defined(_MSC_VER)
      if (fopen_s(&fp, pb.data, "rb") != 0)
        fp = NULL;
#else
      fp = fopen(pb.data, "rb");
#endif
      rc = c_low_sb_free(&pb);
      if (rc != CDD_C_SUCCESS) {
        if (fp != NULL)
          fclose(fp);
        return rc;
      }
      if (fp != NULL) {
        char lbuf[512];
        while (!*io_found && fgets(lbuf, (int)sizeof(lbuf), fp) != NULL) {
          size_t llen = strlen(lbuf);
          rc =
              msvc_line_defines_fn_macro(lbuf, llen, fn_name, fn_len, io_found);
          if (rc != CDD_C_SUCCESS) {
            fclose(fp);
            return rc;
          }
          if (!*io_found && depth < 1) {
            size_t hp = 0;
            rc = c_low_skip_hspace(lbuf, 0, llen, &hp);
            if (rc != CDD_C_SUCCESS) {
              fclose(fp);
              return rc;
            }
            if (hp < llen && lbuf[hp] == '#') {
              rc = c_low_skip_hspace(lbuf, hp + 1, llen, &hp);
              if (rc != CDD_C_SUCCESS) {
                fclose(fp);
                return rc;
              }
              if (hp + 7 <= llen && memcmp(lbuf + hp, "include", 7) == 0) {
                const char *nrel = NULL;
                size_t nrlen = 0;
                int nangled = 0;
                rc = msvc_extract_inc_rel_path(lbuf + hp + 7, llen - (hp + 7),
                                               &nrel, &nrlen, &nangled);
                if (rc != CDD_C_SUCCESS) {
                  fclose(fp);
                  return rc;
                }
                if (nrel != NULL) {
                  rc = msvc_scan_hdr_for_fn_macro(
                      nrel, nrlen, nangled ? NULL : hdr_dir, inc_dirs, n_inc,
                      depth + 1, fn_name, fn_len, io_found);
                  if (rc != CDD_C_SUCCESS) {
                    fclose(fp);
                    return rc;
                  }
                }
              }
            }
          }
        }
        fclose(fp);
        break;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether any `#include "..."` or `#include <...>` project header
 * preceding `limit_tok` in `tree` defines function-like macro
 * `#define <fn_name>(...)`.
 *
 * @param[in] tree Owning CST tree.
 * @param[in] config Optional transformation configuration (providing `-I`
 * `include_dirs`), or NULL.
 * @param[in] limit_tok Token index of the target function definition start.
 * @param[in] fn_name Target function identifier bytes.
 * @param[in] fn_len Length of `fn_name` in bytes.
 * @param[out] out_found Set to 1 if `#define <fn_name>(...)` is found.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_tu_hdrs_define_fn_macro(
    const cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    size_t limit_tok, const char *fn_name, size_t fn_len, int *out_found) {
  const char *cur_dir =
      (tree->source_dir != NULL && tree->source_dir[0] != '\0')
          ? tree->source_dir
          : NULL;
  const char *const *inc_dirs = (config != NULL) ? config->include_dirs : NULL;
  size_t n_inc = (inc_dirs != NULL) ? config->num_include_dirs : 0u;
  size_t di;
  cdd_c_error_t rc;
  *out_found = 0;
  if (cur_dir == NULL && n_inc == 0u)
    return CDD_C_SUCCESS;
  for (di = 0; di < limit_tok && !*out_found; di++) {
    const cdd_token_t *tk = &tree->base_tokens->tokens[di];
    if (tk->kind == CDD_TOKEN_PREPROC_INCLUDE) {
      const char *rel = NULL;
      size_t rlen = 0;
      int angled = 0;
      rc = msvc_extract_inc_rel_path((const char *)tk->start, tk->length, &rel,
                                     &rlen, &angled);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rel != NULL) {
        rc = msvc_scan_hdr_for_fn_macro(rel, rlen, angled ? NULL : cur_dir,
                                        inc_dirs, n_inc, 0, fn_name, fn_len,
                                        out_found);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Silences unreferenced named formal parameters in transformed function
 * definitions (`C4100` / `-Wunused-parameter`, `7.6.1`) without ever using
 * `(void)` discards or altering function prototypes.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] config Optional transformation configuration, or NULL.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] minfo Optional collected `#define` macro metadata (or NULL).
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t msvc_silence_unused_params(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns,
    const cdd_cst_scope_env_t *sem_env,
    const struct msvc_tu_macro_info_t *minfo) {
  static const char k_unused_helper[] =
      "#ifndef __CDD_UNUSED_PARAM_DEFINED\n"
      "#define __CDD_UNUSED_PARAM_DEFINED\n"
      "#if defined(_MSC_VER) || defined(__WATCOMC__)\n"
      "static __inline void __cdd_unused_param(const volatile void *p) { "
      "if (p != 0) {} }\n"
      "#elif defined(__GNUC__) || defined(__clang__)\n"
      "static __inline__ void __cdd_unused_param(const volatile void *p) { "
      "if (p != 0) {} }\n"
      "#else\n"
      "static void __cdd_unused_param(const volatile void *p) { "
      "if (p != 0) {} }\n"
      "#endif\n"
      "#endif\n";
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  int already_has_helper = 0;
  int need_helper = 0;
  size_t fi;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (num_fns == 0)
    return CDD_C_SUCCESS;

  for (i = 0; i < total && !already_has_helper; i++) {
    if (toks[i].length >= 18) {
      rc = msvc_tok_contains_str(&toks[i], "__CDD_UNUSED_PARAM_DEFINED",
                                 &already_has_helper);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  for (fi = 0; fi < num_fns; fi++) {
    const struct msvc_fn_range_t *fn = &fn_ranges[fi];
    const cdd_token_t *fn_id_tok = NULL;
    struct msvc_fn_param_decl_t params[32];
    size_t num_params = 0;
    struct c_low_strbuf_t sb;
    int fn_need_helper = 0;
    size_t pi;

    toks = tree->base_tokens->tokens;
    {
      size_t hrp = 0;
      int has_fn_macro = 0;
      rc = c_low_prev_nz(toks, fn->body_lb_tok, &hrp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (hrp > fn->start_tok + 1 && toks[hrp - 1].kind == CDD_TOKEN_RPAREN) {
        size_t hlp = hrp - 1;
        int hpd = 1;
        size_t fn_id_nx = 0;
        while (((int)(hpd > 0) & (int)(hlp > fn->start_tok)) != 0) {
          rc = c_low_prev_nz(toks, hlp, &hlp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          hlp--;
          if (toks[hlp].kind == CDD_TOKEN_RPAREN)
            hpd++;
          else if (toks[hlp].kind == CDD_TOKEN_LPAREN)
            hpd--;
        }
        rc = c_low_prev_nz(toks, hlp, &fn_id_nx);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (toks[fn_id_nx - 1].kind == CDD_TOKEN_IDENTIFIER) {
          const cdd_token_t *ft = &toks[fn_id_nx - 1];
          size_t di;
          fn_id_tok = ft;
          for (di = 0; di < fn->start_tok; di++) {
            if (toks[di].kind == CDD_TOKEN_PREPROC_DEFINE) {
              const char *ds = (const char *)toks[di].start;
              size_t dlen = toks[di].length;
              size_t dp = 0;
              rc = c_low_skip_hspace(ds, 1, dlen, &dp);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = c_low_skip_hspace(ds, dp + 6, dlen, &dp);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (dp + ft->length < dlen &&
                  memcmp(ds + dp, ft->start, ft->length) == 0 &&
                  ds[dp + ft->length] == '(') {
                has_fn_macro = 1;
                break;
              }
            }
          }
        }
      }
      if (has_fn_macro)
        continue;
    }
    rc =
        msvc_extract_fn_param_decls(toks, sem_env, fn, params, 32, &num_params);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (num_params == 0)
      continue;

    memset(&sb, 0, sizeof(sb));
    for (pi = 0; pi < num_params; pi++) {
      const cdd_token_t *pt = &toks[params[pi].name_tok];
      char pnm[96];
      size_t plen = pt->length;
      int used = 0;
      size_t k;
      if (plen >= sizeof(pnm))
        continue;
      {
        int p_pp_d = 0;
        size_t pk_i;
        for (pk_i = fn->start_tok; pk_i < params[pi].name_tok; pk_i++) {
          enum cdd_token_kind_t pkk = toks[pk_i].kind;
          p_pp_d += (pkk == CDD_TOKEN_PREPROC_IFDEF) +
                    (pkk == CDD_TOKEN_PREPROC_IFNDEF);
          p_pp_d -= (pkk == CDD_TOKEN_PREPROC_ENDIF) * (p_pp_d > 0);
        }
        if (p_pp_d > 0)
          continue;
      }
      memcpy(pnm, pt->start, plen);
      pnm[plen] = '\0';

      {
        int u_pp_d = 0;
        int dead_tern_d = 0;
        int dead_tern_pd[9];
        int cur_pd = 0;
        for (k = fn->body_lb_tok + 1; k < fn->end_tok && !used; k++) {
          if (toks[k].length == 0)
            continue;
          if (toks[k].kind == CDD_TOKEN_PREPROC_ENDIF) {
            u_pp_d -= (u_pp_d > 0);
            continue;
          }
          if (toks[k].kind == CDD_TOKEN_PREPROC_IFDEF ||
              toks[k].kind == CDD_TOKEN_PREPROC_IFNDEF) {
            u_pp_d++;
          } else if (u_pp_d > 0) {
            continue;
          }
          if (C_LOW_TOK_NEST_DELTA(toks[k].kind) > 0) {
            cur_pd++;
            continue;
          }
          if (C_LOW_TOK_NEST_DELTA(toks[k].kind) < 0) {
            cur_pd -= (cur_pd > 0);
            continue;
          }
          if (toks[k].length == 1 && toks[k].start[0] == '?') {
            size_t pk_q = 0;
            int cond_zero = 0;
            const cdd_token_t *ct;
            rc = c_low_prev_nz(toks, k, &pk_q);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            ct = &toks[pk_q - 1];
            if (ct->kind == CDD_TOKEN_NUMBER && ct->length == 1 &&
                ct->start[0] == '0') {
              cond_zero = 1;
            } else if (ct->kind == CDD_TOKEN_IDENTIFIER) {
              size_t zi;
              for (zi = 0; zi < minfo->num_zero_macros; zi++) {
                if (strlen(minfo->zero_macros[zi]) == ct->length &&
                    memcmp(minfo->zero_macros[zi], ct->start, ct->length) ==
                        0) {
                  cond_zero = 1;
                  break;
                }
              }
            }
            if (cond_zero) {
              dead_tern_pd[dead_tern_d] = cur_pd;
              dead_tern_d += (dead_tern_d < 8);
            }
            continue;
          }
          if (toks[k].kind == CDD_TOKEN_COLON && dead_tern_d > 0 &&
              cur_pd == dead_tern_pd[dead_tern_d - 1]) {
            dead_tern_d--;
            continue;
          }
          if (dead_tern_d > 0)
            continue;
          if (toks[k].kind == CDD_TOKEN_IDENTIFIER && toks[k].length == plen &&
              memcmp(toks[k].start, pnm, plen) == 0) {
            size_t pk = 0;
            rc = c_low_prev_nz(toks, k, &pk);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            if (toks[pk - 1].kind != CDD_TOKEN_DOT &&
                toks[pk - 1].kind != CDD_TOKEN_ARROW) {
              used = 1;
            }
          } else if (toks[k].kind != CDD_TOKEN_STRING &&
                     toks[k].kind != CDD_TOKEN_CHAR && toks[k].length > plen) {
            const char *ts = (const char *)toks[k].start;
            size_t tlen = toks[k].length;
            size_t sp;
            for (sp = 0; sp + plen <= tlen && !used; sp++) {
              int hw = 0;
              rc = c_low_has_word_at(ts, tlen, sp, pnm, &hw);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              if (hw &&
                  (((int)(sp > 0 && ts[sp - 1] == '.') |
                    (int)(sp > 1 && memcmp(ts + sp - 2, "->", 2) == 0)) == 0)) {
                used = 1;
              }
            }
          }
        }
      }

      if (!used) {
        int by_val = (params[pi].is_reg || params[pi].is_decayed_fn);
        const char *pfx =
            by_val ? "if ("
                   : (params[pi].is_restrict
                          ? "__cdd_unused_param((const volatile void *)&"
                          : "__cdd_unused_param(&");
        if (!by_val)
          fn_need_helper = 1;
        rc = c_low_sb_append_n(&sb, 3, pfx, pnm, by_val ? " != 0) {} " : "); ");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
      }
    }

    if (sb.len > 0) {
      size_t cur = fn->body_lb_tok + 1;
      size_t ins_tok = fn->end_tok;
      size_t first_outer_pp_tok = 0;
      int ins_before_pp = 0;
      int hdr_fn_mac = 0;
      int pp_d = 0;

      if (fn_id_tok != NULL) {
        rc = msvc_tu_hdrs_define_fn_macro(tree, config, fn->start_tok,
                                          (const char *)fn_id_tok->start,
                                          fn_id_tok->length, &hdr_fn_mac);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        if (hdr_fn_mac) {
          rc = c_low_sb_free(&sb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          continue;
        }
      }
      need_helper |= fn_need_helper;

      rc = c_low_next_nz(toks, cur, fn->end_tok, &cur);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      while (cur < fn->end_tok) {
        size_t s0 = cur;
        size_t semi;
        int lpd = 0;
        int lbd = 0;
        int is_pp = 0;
        cdd_cst_scope_t *csc = sem_env->global_scope;
        struct msvc_local_var_decl_t dmy_d[1];
        size_t dmy_n = 0;
        int is_decl = 0;
        int is_ext = 0;
        char bty[64];

        if (toks[s0].kind == CDD_TOKEN_PREPROC_IFDEF ||
            toks[s0].kind == CDD_TOKEN_PREPROC_IFNDEF) {
          if (pp_d == 0) {
            first_outer_pp_tok = s0;
          }
          pp_d++;
          rc = c_low_next_nz(toks, s0 + 1, fn->end_tok, &cur);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          continue;
        }
        if (toks[s0].kind == CDD_TOKEN_PREPROC_ENDIF) {
          pp_d -= (pp_d > 0);
          rc = c_low_next_nz(toks, s0 + 1, fn->end_tok, &cur);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          continue;
        }
        rc = c_low_is_pp_tok(&toks[s0], &is_pp);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        if (is_pp) {
          rc = c_low_next_nz(toks, s0 + 1, fn->end_tok, &cur);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          continue;
        }

        semi = s0;
        while (semi < fn->end_tok) {
          if (toks[semi].length == 0) {
            semi++;
            continue;
          }
          if (toks[semi].kind == CDD_TOKEN_LBRACE) {
            if (semi == s0)
              break;
            lbd++;
          } else if (toks[semi].kind == CDD_TOKEN_RBRACE) {
            lbd -= (lbd > 0);
          } else if (C_LOW_TOK_NEST_DELTA(toks[semi].kind) > 0) {
            lpd++;
          } else if (C_LOW_TOK_NEST_DELTA(toks[semi].kind) < 0) {
            lpd -= (lpd > 0);
          } else if (lpd == 0 && lbd == 0 &&
                     toks[semi].kind == CDD_TOKEN_SEMICOLON) {
            break;
          }
          semi++;
        }
        if (semi >= fn->end_tok || toks[semi].kind != CDD_TOKEN_SEMICOLON) {
          ins_tok = s0;
          break;
        }
        rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[s0], &csc);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        rc = msvc_parse_stmt_var_decls(toks, sem_env, csc, s0, semi, &is_decl,
                                       &is_ext, bty, sizeof(bty), dmy_d, 1,
                                       &dmy_n);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        if (!is_decl) {
          ins_tok = s0;
          break;
        }
        rc = c_low_next_nz(toks, semi + 1, fn->end_tok, &cur);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        while (pp_d > 0 && toks[cur].kind == CDD_TOKEN_PREPROC_ENDIF) {
          pp_d--;
          rc = c_low_next_nz(toks, cur + 1, fn->end_tok, &cur);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
        }
      }
      if (pp_d > 0) {
        ins_tok = first_outer_pp_tok;
      }
      rc = c_low_is_pp_tok(&toks[ins_tok], &ins_before_pp);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (ins_before_pp) {
        rc = c_low_sb_append(&sb, "\n");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
      }

      rc = c_low_prepend_tok(tree, &toks[ins_tok], sb.data);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
    }
    rc = c_low_sb_free(&sb);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  if (need_helper && !already_has_helper) {
    size_t t0 = 0;
    size_t t1 = 0;
    toks = tree->base_tokens->tokens;
    total = tree->base_tokens->size;
    rc = c_low_next_nz(toks, 0, total, &t0);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_next_nz(toks, t0 + 1, total, &t1);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (toks[t0].kind == CDD_TOKEN_PREPROC_PRAGMA) {
      int is_once = 0;
      rc = msvc_tok_contains_str(&toks[t0], "once", &is_once);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_once) {
        char hbuf[640];
        CDD_SNPRINTF(hbuf, sizeof(hbuf), "\n%s", k_unused_helper);
        return c_low_append_tok(tree, &toks[t0], hbuf);
      }
    }
    if ((toks[t0].kind == CDD_TOKEN_PREPROC_IFNDEF ||
         toks[t0].kind == CDD_TOKEN_PREPROC_IFDEF) &&
        toks[t1].kind == CDD_TOKEN_PREPROC_DEFINE) {
      int gd = 1;
      int wraps_tu = 0;
      size_t gk;
      for (gk = t1 + 1; gk < total; gk++) {
        if (gd == 0) {
          wraps_tu = 0;
          break;
        } else if (toks[gk].kind == CDD_TOKEN_PREPROC_IFNDEF ||
                   toks[gk].kind == CDD_TOKEN_PREPROC_IFDEF) {
          gd++;
        } else if (toks[gk].kind == CDD_TOKEN_PREPROC_ENDIF) {
          gd--;
          if (gd == 0)
            wraps_tu = 1;
        }
      }
      if (wraps_tu) {
        char hbuf[640];
        CDD_SNPRINTF(hbuf, sizeof(hbuf), "\n%s", k_unused_helper);
        return c_low_append_tok(tree, &toks[t1], hbuf);
      }
    }
    return c_low_prepend_tok(tree, &toks[t0], k_unused_helper);
  }
  return CDD_C_SUCCESS;
}
