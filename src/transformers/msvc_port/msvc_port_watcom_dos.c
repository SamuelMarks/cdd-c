/**
 * @file msvc_port_watcom_dos.c
 * @brief OpenWatcom, MS-DOS, and legacy MSVC `/W4 /WX` & `-w4 -wx -we`
 * portability passes (`do ... while (0)` `C4127`, bitwise precedence `C4554`,
 * conditional assignment `C4706`, unused parameter `C4100`).
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/msvc_port_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `msvc_port_watcom_dos.c`. */
#define C_LOW_FILE_SALT 0x3A000
#endif

/**
 * @brief Checks whether `toks[id_idx]` is an un-semicoloned object-like
 * statement/pragma prefix macro (such as Bison's
 * `YY_IGNORE_MAYBE_UNINITIALIZED_END`) defined earlier in `toks[0..id_idx)`
 * with an empty, `_Pragma`/`__pragma`, or `__attribute__` body rather than a
 * type alias.
 *
 * @param[in] toks Base token array of the translation unit.
 * @param[in] sem_env Active semantic scope environment.
 * @param[in] cur_sc Active lexical scope for typedef lookup.
 * @param[in] id_idx Candidate identifier token index.
 * @param[out] out_is_pfx Set to 1 if `toks[id_idx]` is a prefix macro.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_stmt_prefix_obj_macro(
    const cdd_token_t *toks, const cdd_cst_scope_env_t *sem_env,
    const cdd_cst_scope_t *cur_sc, size_t id_idx, int *out_is_pfx) {
  const cdd_token_t *id_tok = &toks[id_idx];
  size_t nl = id_tok->length;
  char tnm[96];
  cdd_cst_symbol_t *tsym = NULL;
  int saw_pfx = 0;
  int saw_other = 0;
  size_t i;
  cdd_c_error_t rc;
  *out_is_pfx = 0;
  if (nl >= 96 || !C_LOW_IS_ID_START(id_tok->start[0]))
    return CDD_C_SUCCESS;
  memcpy(tnm, id_tok->start, nl);
  tnm[nl] = '\0';
  rc = msvc_lookup_exact_sym(cur_sc, tnm, CDD_CST_SYMBOL_TYPEDEF, &tsym);
  if (rc != CDD_C_SUCCESS || tsym != NULL)
    return rc;
  for (i = 0; i < id_idx; i++) {
    const char *s;
    size_t len, ls = 0;
    if (toks[i].kind != CDD_TOKEN_PREPROC_DEFINE)
      continue;
    s = (const char *)toks[i].start;
    len = toks[i].length;
    while (ls < len) {
      size_t le = ls, p = 0, mn_s = 0, bp;
      int prev_bs = 0;
      while (le < len) {
        char ch = s[le];
        if (ch == '\n' && !prev_bs) {
          break;
        }
        if (ch != '\r') {
          prev_bs = (ch == '\\');
        }
        le++;
      }
      rc = c_low_skip_hspace(s, ls, le, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (p < le && s[p] == '#') {
        rc = c_low_skip_hspace(s, p + 1, le, &p);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (p + 6 < le && memcmp(s + p, "define", 6) == 0 &&
            isspace((unsigned char)s[p + 6])) {
          rc = c_low_skip_hspace(s, p + 6, le, &mn_s);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (mn_s + nl <= le && memcmp(s + mn_s, id_tok->start, nl) == 0 &&
              !(mn_s + nl < le &&
                (C_LOW_IS_ID_CHAR(s[mn_s + nl]) || s[mn_s + nl] == '('))) {
            bp = mn_s + nl;
            while (bp < le && (s[bp] == ' ' || s[bp] == '\t' || s[bp] == '\\' ||
                               s[bp] == '\r' || s[bp] == '\n')) {
              bp++;
            }
            if (bp >= le || s[bp] == '{' || s[bp] == ';' ||
                (le - bp >= 7 && memcmp(s + bp, "_Pragma", 7) == 0) ||
                (le - bp >= 8 && memcmp(s + bp, "__pragma", 8) == 0) ||
                (le - bp >= 11 && memcmp(s + bp, "__attribute", 11) == 0)) {
              saw_pfx = 1;
            } else {
              saw_other = 1;
            }
          }
        }
      }
      ls = (le < len) ? (le + 1) : le;
    }
  }
  if (saw_pfx && !saw_other) {
    *out_is_pfx = 1;
  } else if (!saw_other) {
    for (i = 0; i < sem_env->num_qual_macros; i++) {
      if (sem_env->qual_macro_empty[i] >= 1 &&
          strcmp(sem_env->qual_macros[i], tnm) == 0) {
        *out_is_pfx = 1;
        break;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Parses candidate C statement `toks[st_s..st_semi]` (`toks[st_semi]` is
 * `;`) to determine if it is a declaration statement and extracts any declared
 * variable identifiers and scalar initializers.
 */
NO_DISCARD cdd_c_error_t msvc_parse_stmt_var_decls(
    const cdd_token_t *toks, const cdd_cst_scope_env_t *sem_env,
    const cdd_cst_scope_t *cur_sc, size_t st_s, size_t st_semi,
    int *out_is_decl, int *out_is_ext_or_td, char *out_base_ty,
    size_t base_ty_cap, struct msvc_local_var_decl_t *out_decls,
    size_t max_decls, size_t *out_num_decls) {
  static const char *const k_storage_quals[] = {
      "const",        "volatile", "restrict",   "__restrict",
      "__restrict__", "static",   "register",   "auto",
      "inline",       "__inline", "__inline__", "_Atomic"};
  static const char *const k_builtin_specs[] = {
      "void",     "char",     "short",     "int",      "long",      "float",
      "double",   "signed",   "unsigned",  "_Bool",    "bool",      "size_t",
      "ssize_t",  "SSIZE_T",  "ptrdiff_t", "intptr_t", "uintptr_t", "int8_t",
      "uint8_t",  "int16_t",  "uint16_t",  "int32_t",  "uint32_t",  "int64_t",
      "uint64_t", "wchar_t",  "wint_t",    "char16_t", "char32_t",  "__int64",
      "intmax_t", "uintmax_t"};
  static const char *const k_asm_kws[] = {"asm", "__asm", "__asm__"};
  static const char *const k_agg_kws[] = {"struct", "union", "enum"};
  size_t s0 = 0;
  size_t s1 = 0;
  int is_td = 0;
  int is_ctrl = 0;
  int is_asm = 0;
  int is_ds = 0;
  int is_sq = 0;
  int is_dspec = 0;
  int looks_decl = 0;
  size_t spec_end;
  size_t bpos = 0;
  int got_user_ty = 0;
  int saw_builtin_ty = 0;
  size_t seg_s;
  size_t k;
  int nd;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_decl = 0;
  *out_is_ext_or_td = 0;
  out_base_ty[0] = '\0';
  *out_num_decls = 0;

  rc = c_low_next_nz(toks, st_s, st_semi + 1, &s0);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (;;) {
    int is_pfx = 0;
    is_td = 0;
    is_ctrl = 0;
    is_asm = 0;
    is_ds = 0;
    is_sq = 0;
    is_dspec = 0;
    if (toks[s0].kind > CDD_TOKEN_IDENTIFIER) {
      return CDD_C_SUCCESS;
    }
    rc = c_low_tok_eq(&toks[s0], "typedef", &is_td);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_td) {
      *out_is_decl = 1;
      *out_is_ext_or_td = 1;
      return CDD_C_SUCCESS;
    }
    rc = msvc_is_non_decl_stmt_kw(&toks[s0], &is_ctrl);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = msvc_tok_in_words(&toks[s0], k_asm_kws, 3, &is_asm);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_ctrl || is_asm)
      return CDD_C_SUCCESS;

    rc = c_low_next_nz(toks, s0 + 1, st_semi + 1, &s1);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (s1 < st_semi && toks[s1].kind == CDD_TOKEN_COLON)
      return CDD_C_SUCCESS;

    rc = msvc_is_decl_starter_kw(&toks[s0], &is_ds);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_ds) {
      rc = msvc_tok_in_words(
          &toks[s0], k_storage_quals,
          sizeof(k_storage_quals) / sizeof(k_storage_quals[0]), &is_sq);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    rc = c_low_tok_eq(&toks[s0], "__declspec", &is_dspec);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!(is_ds || is_sq || is_dspec) && s1 < st_semi &&
        (toks[s1].kind <= CDD_TOKEN_IDENTIFIER ||
         toks[s1].kind == CDD_TOKEN_STAR)) {
      rc = msvc_is_stmt_prefix_obj_macro(toks, sem_env, cur_sc, s0, &is_pfx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pfx) {
        s0 = s1;
        continue;
      }
    }
    break;
  }
  if (is_ds || is_sq || is_dspec) {
    looks_decl = 1;
  } else if (s1 < st_semi) {
    if (toks[s1].kind == CDD_TOKEN_IDENTIFIER) {
      int s1_ctrl = 0;
      rc = msvc_is_non_decl_stmt_kw(&toks[s1], &s1_ctrl);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!s1_ctrl) {
        size_t s2 = 0;
        rc = c_low_next_nz(toks, s1 + 1, st_semi + 1, &s2);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (((int)(toks[s2].kind == CDD_TOKEN_SEMICOLON) |
             (int)(toks[s2].kind == CDD_TOKEN_ASSIGN) |
             (int)(toks[s2].kind == CDD_TOKEN_COMMA) |
             (int)(toks[s2].kind == CDD_TOKEN_LBRACKET) |
             (int)(toks[s2].kind == CDD_TOKEN_STAR) |
             ((int)(toks[s2].kind >= CDD_TOKEN_KEYWORD_INT) &
              (int)(toks[s2].kind <= CDD_TOKEN_IDENTIFIER))) != 0) {
          looks_decl = 1;
        }
      }
    } else if (toks[s1].kind == CDD_TOKEN_STAR) {
      size_t after_star = s1 + 1;
      for (;;) {
        int is_cvr = 0;
        rc = c_low_next_nz(toks, after_star, st_semi + 1, &after_star);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (toks[after_star].kind == CDD_TOKEN_STAR) {
          after_star++;
          continue;
        }
        rc = c_low_is_cvr_qual_tok(&toks[after_star], &is_cvr);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_cvr)
          break;
        after_star++;
      }
      if (toks[after_star].kind == CDD_TOKEN_IDENTIFIER) {
        size_t after_id = 0;
        rc = c_low_next_nz(toks, after_star + 1, st_semi + 1, &after_id);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (toks[after_id].kind == CDD_TOKEN_ASSIGN ||
            toks[after_id].kind == CDD_TOKEN_LBRACKET) {
          looks_decl = 1;
        } else if ((toks[after_id].kind == CDD_TOKEN_SEMICOLON ||
                    toks[after_id].kind == CDD_TOKEN_COMMA) &&
                   toks[s0].length < 96) {
          char tnm[96];
          cdd_cst_symbol_t *vsym = NULL;
          memcpy(tnm, toks[s0].start, toks[s0].length);
          tnm[toks[s0].length] = '\0';
          rc = msvc_lookup_exact_sym(cur_sc, tnm, CDD_CST_SYMBOL_VARIABLE,
                                     &vsym);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (vsym == NULL) {
            looks_decl = 1;
          }
        }
      }
    }
  }
  if (!looks_decl)
    return CDD_C_SUCCESS;

  *out_is_decl = 1;

  /* Scan declaration specifiers up to first declarator */
  spec_end = s0;
  while (spec_end < st_semi) {
    const cdd_token_t *tk = &toks[spec_end];
    int is_ext_kw = 0;
    int is_td_kw = 0;
    int is_dsp = 0;
    int is_at = 0;
    int is_q = 0;
    int is_agg_kw = 0;
    int is_bi = 0;
    if (tk->length == 0) {
      spec_end++;
      continue;
    }
    rc = c_low_tok_eq(tk, "extern", &is_ext_kw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_ext_kw) {
      *out_is_ext_or_td = 1;
      spec_end++;
      continue;
    }
    rc = c_low_tok_eq(tk, "typedef", &is_td_kw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_td_kw) {
      *out_is_ext_or_td = 1;
      return CDD_C_SUCCESS;
    }
    rc = c_low_tok_eq(tk, "__declspec", &is_dsp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_tok_eq(tk, "_Atomic", &is_at);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_dsp || is_at ||
        (tk->length > 3 && memcmp(tk->start, "IF_", 3) == 0)) {
      size_t nx = 0;
      int is_if_m = !is_dsp && !is_at;
      rc = c_low_next_nz(toks, spec_end + 1, st_semi + 1, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (toks[nx].kind == CDD_TOKEN_LPAREN) {
        size_t drp = nx;
        size_t ik;
        rc = c_low_find_matching_delim(toks, nx, st_semi, &drp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_if_m) {
          for (ik = nx + 1; ik < drp; ik++) {
            int in_bi = 0;
            rc = msvc_tok_in_words(
                &toks[ik], k_builtin_specs,
                sizeof(k_builtin_specs) / sizeof(k_builtin_specs[0]), &in_bi);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (in_bi) {
              rc = msvc_append_word_buf(out_base_ty, base_ty_cap, &bpos,
                                        toks[ik].start, toks[ik].length);
              if (rc != CDD_C_SUCCESS)
                return rc;
              saw_builtin_ty = 1;
            }
          }
        }
        spec_end = drp + 1;
        continue;
      }
      if (!is_if_m) {
        spec_end = nx;
        continue;
      }
    }
    rc = msvc_tok_in_words(tk, k_storage_quals,
                           sizeof(k_storage_quals) / sizeof(k_storage_quals[0]),
                           &is_q);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_q) {
      spec_end++;
      continue;
    }
    if (got_user_ty)
      break;
    rc = msvc_tok_in_words(tk, k_agg_kws, 3, &is_agg_kw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_agg_kw) {
      rc = msvc_append_word_buf(out_base_ty, base_ty_cap, &bpos, tk->start,
                                tk->length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      got_user_ty = 1;
      rc = c_low_next_nz(toks, spec_end + 1, st_semi + 1, &spec_end);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (toks[spec_end].kind == CDD_TOKEN_IDENTIFIER) {
        rc = msvc_append_word_buf(out_base_ty, base_ty_cap, &bpos,
                                  toks[spec_end].start, toks[spec_end].length);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_next_nz(toks, spec_end + 1, st_semi + 1, &spec_end);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (toks[spec_end].kind == CDD_TOKEN_LBRACE) {
        size_t arb = spec_end;
        rc = c_low_find_matching_rbrace(toks, spec_end, st_semi, &arb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        spec_end = arb + 1;
      }
      continue;
    }
    rc = msvc_tok_in_words(tk, k_builtin_specs,
                           sizeof(k_builtin_specs) / sizeof(k_builtin_specs[0]),
                           &is_bi);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_bi) {
      rc = msvc_append_word_buf(out_base_ty, base_ty_cap, &bpos, tk->start,
                                tk->length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      saw_builtin_ty = 1;
      spec_end++;
      continue;
    }
    if (!saw_builtin_ty && tk->kind == CDD_TOKEN_IDENTIFIER) {
      size_t nx = 0;
      int nx_bi = 0;
      rc = c_low_next_nz(toks, spec_end + 1, st_semi + 1, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = msvc_tok_in_words(
          &toks[nx], k_builtin_specs,
          sizeof(k_builtin_specs) / sizeof(k_builtin_specs[0]), &nx_bi);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!nx_bi) {
        rc = msvc_tok_in_words(&toks[nx], k_agg_kws, 3, &nx_bi);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (nx_bi) {
        spec_end++;
        continue;
      }
      rc = msvc_append_word_buf(out_base_ty, base_ty_cap, &bpos, tk->start,
                                tk->length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      got_user_ty = 1;
      spec_end++;
      continue;
    }
    break;
  }

  if (out_base_ty[0] == '\0') {
    CDD_SNPRINTF(out_base_ty, base_ty_cap, "int");
  }
  if (spec_end >= st_semi)
    return CDD_C_SUCCESS;

  /* Parse comma-separated declarators in `[spec_end .. st_semi]` */
  seg_s = spec_end;
  nd = 0;
  for (k = spec_end; k <= st_semi; k++) {
    if (k < st_semi) {
      int delta;
      if (toks[k].length == 0)
        continue;
      delta = C_LOW_TOK_NEST_DELTA(toks[k].kind);
      if (delta > 0) {
        nd++;
        continue;
      }
      if (delta < 0) {
        nd -= (nd > 0);
        continue;
      }
    }
    if (k == st_semi || (nd == 0 && toks[k].kind == CDD_TOKEN_COMMA)) {
      size_t ds = seg_s;
      size_t de = k;
      size_t eq_i = 0;
      size_t decl_end = k;
      int stars = 0;
      int is_arr_fn = 0;
      int is_fn_proto = 0;
      size_t id_i = 0;
      int dpd = 0;
      size_t dk;
      seg_s = k + 1;

      for (dk = ds; dk < de; dk++) {
        int delta;
        if (toks[dk].length == 0)
          continue;
        delta = C_LOW_TOK_NEST_DELTA(toks[dk].kind);
        if (delta > 0) {
          dpd++;
        } else if (delta < 0) {
          dpd -= (dpd > 0);
        } else if (dpd == 0 && toks[dk].kind == CDD_TOKEN_ASSIGN) {
          eq_i = dk;
          decl_end = dk;
          break;
        }
      }

      dpd = 0;
      for (dk = ds; dk < decl_end; dk++) {
        if (toks[dk].length == 0)
          continue;
        if (dpd == 0 && toks[dk].kind == CDD_TOKEN_STAR) {
          stars++;
        } else if (toks[dk].kind == CDD_TOKEN_LPAREN) {
          if (dpd == 0 && id_i != 0) {
            is_fn_proto = 1;
            break;
          }
          if (dpd == 0) {
            size_t fk = 0;
            rc = c_low_next_nz(toks, dk + 1, decl_end + 1, &fk);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (toks[fk].kind == CDD_TOKEN_STAR) {
              is_arr_fn = 1;
              fk++;
              for (;;) {
                int is_cvr = 0;
                rc = c_low_next_nz(toks, fk, decl_end + 1, &fk);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (toks[fk].kind == CDD_TOKEN_STAR) {
                  fk++;
                  continue;
                }
                rc = c_low_is_cvr_qual_tok(&toks[fk], &is_cvr);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (!is_cvr)
                  break;
                fk++;
              }
              if (toks[fk].kind == CDD_TOKEN_IDENTIFIER)
                id_i = fk;
            }
          }
          dpd++;
        } else if (toks[dk].kind == CDD_TOKEN_LBRACKET) {
          is_arr_fn = 1;
          dpd++;
        } else if (C_LOW_TOK_NEST_DELTA(toks[dk].kind) < 0) {
          dpd -= (dpd > 0);
        } else if ((dpd == 0 || (dpd == 1 && !is_arr_fn)) &&
                   toks[dk].kind == CDD_TOKEN_IDENTIFIER) {
          int is_q = 0;
          rc = msvc_tok_in_words(
              &toks[dk], k_storage_quals,
              sizeof(k_storage_quals) / sizeof(k_storage_quals[0]), &is_q);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_q && id_i == 0)
            id_i = dk;
        }
      }

      if (!is_fn_proto && id_i != 0 && *out_num_decls < max_decls) {
        out_decls[*out_num_decls].id_tok = id_i;
        out_decls[*out_num_decls].eq_tok = eq_i;
        out_decls[*out_num_decls].init_end_tok = de;
        out_decls[*out_num_decls].ptr_stars = stars;
        out_decls[*out_num_decls].is_arr_or_fn = is_arr_fn;
        (*out_num_decls)++;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers `do <stmt> while (0)` in both C tokens and `#define` macro
 * bodies to `C4127`-clean `while ((0, 0))` on `--target-msvc=legacy`
 * (`_MSC_VER < 1910`, `7.6.7`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] config Active transformation configuration.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_lower_legacy_do_while_zero(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  int is_legacy = (config != NULL &&
                   (config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
                    (config->msvc_ver > 0 && config->msvc_ver < 1910)));
  cdd_token_t *toks;
  size_t total;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!is_legacy)
    return CDD_C_SUCCESS;

  toks = tree->base_tokens->tokens;
  total = tree->base_tokens->size;
  for (i = 0; i < total; i++) {
    int is_do = 0;
    if (toks[i].length == 0)
      continue;
    if (toks[i].kind == CDD_TOKEN_PREPROC_DEFINE) {
      const char *s = (const char *)toks[i].start;
      size_t len = toks[i].length;
      int saw_do = 0;
      int changed = 0;
      size_t k = 0;
      struct c_low_strbuf_t sb;
      memset(&sb, 0, sizeof(sb));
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
          while (ie < len && C_LOW_IS_ID_CHAR(s[ie]))
            ie++;
          if (ie - k == 2 && memcmp(s + k, "do", 2) == 0) {
            saw_do = 1;
          } else if (saw_do && ie - k == 5 && memcmp(s + k, "while", 5) == 0) {
            size_t p = ie;
            rc = c_low_skip_hspace(s, ie, len, &p);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            if (p < len && s[p] == '(') {
              size_t zp = p + 1;
              rc = c_low_skip_hspace(s, p + 1, len, &zp);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              if (zp < len && s[zp] == '0') {
                size_t rp = zp + 1;
                rc = c_low_skip_hspace(s, zp + 1, len, &rp);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                if (rp < len && s[rp] == ')') {
                  rc = c_low_sb_append(&sb, "while ((0, 0))");
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                  }
                  changed = 1;
                  k = rp + 1;
                  continue;
                }
              }
            }
          }
          rc = c_low_sb_append_len(&sb, s + k, ie - k);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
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
        rc =
            replace_token_with_text(tree, &toks[i], toks[i].kind, pooled, olen);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        rc = c_low_sb_free(&sb);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      continue;
    }

    rc = c_low_tok_eq(&toks[i], "do", &is_do);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_do) {
      size_t bs = 0;
      size_t be = total;
      size_t w_i = total;
      rc = c_low_next_nz(toks, i + 1, total, &bs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (bs < total && toks[bs].kind == CDD_TOKEN_LBRACE) {
        size_t rb = total;
        rc = c_low_find_matching_rbrace(toks, bs, total, &rb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rb < total)
          be = rb + 1;
      } else if (bs < total) {
        rc = c_low_find_stmt_end(toks, bs, total, &be);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = c_low_next_nz(toks, be, total, &w_i);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (w_i < total) {
        int is_w = 0;
        rc = c_low_tok_eq(&toks[w_i], "while", &is_w);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_w) {
          size_t lp = 0;
          size_t zt = 0;
          size_t rp = 0;
          int is_z = 0;
          rc = c_low_next_nz(toks, w_i + 1, total, &lp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_next_nz(toks, lp + 1, total, &zt);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_next_nz(toks, zt + 1, total, &rp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (rp < total) {
            rc = c_low_tok_eq(&toks[zt], "0", &is_z);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (is_z && toks[lp].kind == CDD_TOKEN_LPAREN &&
              toks[rp].kind == CDD_TOKEN_RPAREN) {
            rc = replace_token_with_text(tree, &toks[zt], CDD_TOKEN_OTHER,
                                         "(0, 0)", 6);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `toks[idx]` terminates a bitwise (`&`, `|`, `^`) or
 * relational operand at depth 0.
 */
NO_DISCARD cdd_c_error_t msvc_is_expr_prec_bound(const cdd_token_t *toks,
                                                 size_t total, size_t idx,
                                                 int stop_rel, int *out_bnd) {
  static const char *const k_stmt_kws[] = {"return", "case", "else", "do",
                                           "goto"};
  const cdd_token_t *tk = &toks[idx];
  char ch = (tk->length == 1) ? (char)tk->start[0] : '\0';
  int is_pp = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  *out_bnd = 0;
  rc = c_low_is_pp_tok(tk, &is_pp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_pp || tk->kind == CDD_TOKEN_SEMICOLON || tk->kind == CDD_TOKEN_COMMA ||
      tk->kind == CDD_TOKEN_ASSIGN || tk->kind == CDD_TOKEN_COLON ||
      ch == '?') {
    *out_bnd = 1;
    return CDD_C_SUCCESS;
  }
  if (tk->kind <= CDD_TOKEN_IDENTIFIER) {
    return msvc_tok_in_words(tk, k_stmt_kws, 5, out_bnd);
  }
  if (ch == '|' || ch == '^') {
    *out_bnd = 1;
    return CDD_C_SUCCESS;
  }
  if (ch == '&') {
    int is_d_amp = ((idx + 1 < total && toks[idx + 1].length == 1 &&
                     toks[idx + 1].start[0] == '&' &&
                     tk->offset + 1 == toks[idx + 1].offset) ||
                    (idx > 0 && toks[idx - 1].length == 1 &&
                     toks[idx - 1].start[0] == '&' &&
                     toks[idx - 1].offset + 1 == tk->offset));
    if (is_d_amp) {
      *out_bnd = 1;
      return CDD_C_SUCCESS;
    }
    {
      int is_u = 0;
      rc = msvc_is_unary_amp(toks, idx, NULL, &is_u);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_u)
        *out_bnd = 1;
      return CDD_C_SUCCESS;
    }
  }
  if (tk->kind == CDD_TOKEN_LT || tk->kind == CDD_TOKEN_GT) {
    int is_shift = ((idx + 1 < total && toks[idx + 1].kind == tk->kind) ||
                    (idx > 0 && toks[idx - 1].kind == tk->kind));
    if (stop_rel && !is_shift)
      *out_bnd = 1;
    return CDD_C_SUCCESS;
  }
  if (stop_rel && (tk->kind == CDD_TOKEN_EQ || tk->kind == CDD_TOKEN_NEQ)) {
    *out_bnd = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parenthesizes `C4554` / `-Wparentheses` operator-precedence hazards
 * (`<lhs> & <mask> == 0` -> `((<lhs> & <mask>) == 0)`, `0 == <lhs> & <mask>` ->
 * `0 == (<lhs> & <mask>)`, bitwise `|`/`^` with unparenthesized `==`/`!=`,
 * and shift `<<`/`>>` with unparenthesized `+`/`-`, `7.6.4`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_fix_bitwise_eq_precedence(
    cdd_cst_tree_t *tree, cdd_cst_scope_env_t *sem_env) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (i = 1; i + 2 < total; i++) {
    char ch;
    int is_pp = 0;
    if (toks[i].length == 0)
      continue;
    rc = c_low_is_pp_tok(&toks[i], &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp)
      continue;

    /* 1. Shift `<<` / `>>` with unparenthesized RHS `+` / `-` (`v << 1 + 2`) */
    if ((toks[i].kind == CDD_TOKEN_LT || toks[i].kind == CDD_TOKEN_GT) &&
        toks[i + 1].kind == toks[i].kind &&
        toks[i + 1].leading_trivia == NULL &&
        !(toks[i + 2].kind == CDD_TOKEN_ASSIGN &&
          toks[i + 2].leading_trivia == NULL)) {
      size_t rs = i + 2;
      size_t re = rs;
      int pd = 0;
      int has_add = 0;
      int seen_atom = 0;
      for (;;) {
        int delta;
        rc = c_low_next_nz(toks, re, total, &re);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (re >= total)
          break;
        delta = C_LOW_TOK_NEST_DELTA(toks[re].kind);
        if (delta > 0) {
          pd++;
          seen_atom = 1;
        } else if (delta < 0) {
          if (pd == 0)
            break;
          pd--;
        } else if (pd == 0) {
          int bnd = 0;
          rc = msvc_is_expr_prec_bound(toks, total, re, 1, &bnd);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (bnd || toks[re].kind == CDD_TOKEN_LT ||
              toks[re].kind == CDD_TOKEN_GT) {
            break;
          }
          if ((toks[re].kind == CDD_TOKEN_PLUS ||
               toks[re].kind == CDD_TOKEN_MINUS) &&
              seen_atom &&
              !(re + 1 < total && toks[re + 1].kind == toks[re].kind &&
                toks[re].offset + 1 == toks[re + 1].offset)) {
            has_add = 1;
            seen_atom = 0;
          } else if (toks[re].kind == CDD_TOKEN_IDENTIFIER ||
                     toks[re].kind == CDD_TOKEN_NUMBER ||
                     toks[re].kind == CDD_TOKEN_CHAR) {
            seen_atom = 1;
          }
        }
        re++;
      }
      if (has_add) {
        rc = msvc_wrap_nz_span(tree, rs, re, "(", ")");
        if (rc != CDD_C_SUCCESS)
          return rc;
        i = re - 1;
        continue;
      }
    }

    /* 2. Binary `&`, `|`, `^` vs `==` / `!=` (`value & 1 == 0`) */
    ch = (toks[i].length == 1) ? (char)toks[i].start[0] : '\0';
    if (ch == '&' || ch == '|' || ch == '^') {
      size_t lhs_s = i;
      size_t rhs_e = i + 1;
      size_t lhs_eq_i = 0;
      size_t rhs_eq_i = 0;
      int pd = 0;
      if (toks[i + 1].kind == CDD_TOKEN_ASSIGN &&
          toks[i].offset + 1 == toks[i + 1].offset) {
        continue;
      }
      if ((ch == '&' || ch == '|') &&
          ((toks[i + 1].length == 1 && toks[i + 1].start[0] == ch &&
            toks[i].offset + 1 == toks[i + 1].offset) ||
           (toks[i - 1].length == 1 && toks[i - 1].start[0] == ch &&
            toks[i - 1].offset + 1 == toks[i].offset))) {
        continue;
      }
      if (ch == '&') {
        int is_u = 0;
        rc = msvc_is_unary_amp(toks, i, sem_env, &is_u);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_u)
          continue;
      }

      while (lhs_s > 0) {
        size_t p = lhs_s - 1;
        int delta;
        if (toks[p].length == 0) {
          lhs_s--;
          continue;
        }
        delta = C_LOW_TOK_NEST_DELTA(toks[p].kind);
        if (delta < 0) {
          pd++;
        } else if (delta > 0) {
          if (pd == 0)
            break;
          pd--;
        } else if (pd == 0) {
          int bnd = 0;
          rc = msvc_is_expr_prec_bound(toks, total, p, 0, &bnd);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (bnd)
            break;
          if ((toks[p].kind == CDD_TOKEN_EQ || toks[p].kind == CDD_TOKEN_NEQ) &&
              lhs_eq_i == 0) {
            lhs_eq_i = p;
          }
        }
        lhs_s--;
      }

      pd = 0;
      while (rhs_e < total) {
        int delta;
        if (toks[rhs_e].length == 0) {
          rhs_e++;
          continue;
        }
        delta = C_LOW_TOK_NEST_DELTA(toks[rhs_e].kind);
        if (delta > 0) {
          pd++;
        } else if (delta < 0) {
          if (pd == 0)
            break;
          pd--;
        } else if (pd == 0) {
          int bnd = 0;
          rc = msvc_is_expr_prec_bound(toks, total, rhs_e, 0, &bnd);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (bnd)
            break;
          if ((toks[rhs_e].kind == CDD_TOKEN_EQ ||
               toks[rhs_e].kind == CDD_TOKEN_NEQ) &&
              rhs_eq_i == 0) {
            rhs_eq_i = rhs_e;
          }
        }
        rhs_e++;
      }

      if (lhs_s < i && rhs_e > i + 1) {
        if (lhs_eq_i == 0 && rhs_eq_i > i + 1 && rhs_eq_i + 1 < rhs_e) {
          size_t pk = 0;
          size_t nk = 0;
          int has_outer_p = 0;
          rc = c_low_prev_nz(toks, lhs_s, &pk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_next_nz(toks, rhs_e, total, &nk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (pk > 0 && nk < total && toks[pk - 1].kind == CDD_TOKEN_LPAREN &&
              toks[nk].kind == CDD_TOKEN_RPAREN) {
            has_outer_p = 1;
          }
          if (has_outer_p) {
            rc = msvc_wrap_nz_span(tree, lhs_s, rhs_eq_i, "(", ")");
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            rc = msvc_wrap_nz_span(tree, lhs_s, rhs_eq_i, "((", ")");
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = msvc_wrap_nz_span(tree, rhs_eq_i + 1, rhs_e, "", ")");
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          i = rhs_e - 1;
        } else if (lhs_eq_i > lhs_s && rhs_eq_i == 0) {
          rc = msvc_wrap_nz_span(tree, lhs_eq_i + 1, rhs_e, "(", ")");
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rhs_e - 1;
        } else if (lhs_eq_i > lhs_s) {
          rc = msvc_wrap_nz_span(tree, lhs_s, i, "(", ")");
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = msvc_wrap_nz_span(tree, i + 1, rhs_e, "(", ")");
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rhs_e - 1;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites assignment-in-conditional clauses inside `[cond_s..cond_e)`
 * (`(x = expr)` or `x = expr`) to `((x = expr) != 0)` or `!= NULL` (`C4706`,
 * `7.6.3`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] has_null_in_tu 1 if `NULL` is declared/included in the TU.
 * @param[in] cond_s Inclusive start token index of condition expression.
 * @param[in] cond_e Exclusive end token index of condition expression.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_rewrite_cond_assign_clauses(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env, int has_null_in_tu,
    size_t cond_s, size_t cond_e) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t cl_s = cond_s;
  int pd = 0;
  size_t k;
  cdd_c_error_t rc;

  for (k = cond_s; k <= cond_e; k++) {
    int is_split = (k == cond_e);
    size_t next_cl = k;
    if (k < cond_e) {
      int delta;
      if (toks[k].length == 0)
        continue;
      delta = C_LOW_TOK_NEST_DELTA(toks[k].kind);
      if (delta > 0) {
        pd++;
        continue;
      }
      if (delta < 0) {
        pd -= (pd > 0);
        continue;
      }
      if (pd == 0 && k + 1 < cond_e && toks[k].length == 1 &&
          (toks[k].start[0] == '&' || toks[k].start[0] == '|') &&
          toks[k + 1].length == 1 && toks[k + 1].start[0] == toks[k].start[0] &&
          toks[k].offset + 1 == toks[k + 1].offset) {
        is_split = 1;
        next_cl = k + 2;
      }
    }
    if (is_split) {
      size_t cs = 0;
      size_t ce = 0;
      rc = c_low_next_nz(toks, cl_s, k, &cs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_prev_nz(toks, k, &ce);
      if (rc != CDD_C_SUCCESS)
        return rc;
      cl_s = next_cl;
      if (cs < ce) {
        size_t eq_i = 0;
        int disqualify = 0;
        int cpd = 0;
        size_t ck;
        size_t us = cs;
        size_t ue = ce;
        rc = msvc_unwrap_outer_parens(toks, &us, &ue);
        if (rc != CDD_C_SUCCESS)
          return rc;
        for (ck = us; ck < ue; ck++) {
          char cch;
          int delta;
          if (toks[ck].length == 0)
            continue;
          cch = (toks[ck].length == 1) ? (char)toks[ck].start[0] : '\0';
          delta = C_LOW_TOK_NEST_DELTA(toks[ck].kind);
          if (delta > 0) {
            cpd++;
          } else if (delta < 0) {
            cpd -= (cpd > 0);
          } else if (cpd == 0) {
            if (toks[ck].kind == CDD_TOKEN_COMMA ||
                toks[ck].kind == CDD_TOKEN_EQ ||
                toks[ck].kind == CDD_TOKEN_NEQ || cch == '?') {
              disqualify = 1;
              break;
            }
            if (toks[ck].kind == CDD_TOKEN_LT ||
                toks[ck].kind == CDD_TOKEN_GT) {
              int is_sh =
                  ((ck + 1 < ue && toks[ck + 1].kind == toks[ck].kind) ||
                   (ck > us && toks[ck - 1].kind == toks[ck].kind));
              if (!is_sh) {
                disqualify = 1;
                break;
              }
            }
            if ((cch == '&' || cch == '|') && ck + 1 < ue &&
                toks[ck + 1].length == 1 && toks[ck + 1].start[0] == cch &&
                toks[ck].offset + 1 == toks[ck + 1].offset) {
              disqualify = 1;
              break;
            }
            if (toks[ck].kind == CDD_TOKEN_ASSIGN) {
              if (ck > us && toks[ck - 1].offset + 1 == toks[ck].offset &&
                  strchr("+-*/%&|^<>!=", (char)toks[ck - 1].start[0]) != NULL) {
                disqualify = 1;
                break;
              }
              if (cs == us && ck >= us + 2 &&
                  toks[ck - 1].kind == CDD_TOKEN_IDENTIFIER &&
                  toks[us].kind != CDD_TOKEN_STAR &&
                  toks[ck - 2].kind != CDD_TOKEN_DOT &&
                  toks[ck - 2].kind != CDD_TOKEN_ARROW) {
                disqualify = 1;
                break;
              }
              if (eq_i == 0)
                eq_i = ck;
            }
          }
        }
        if (!disqualify && eq_i > us && eq_i + 1 < ue) {
          struct msvc_scalar_type_t lhs_ty;
          int lnn = 0;
          int lneg = 0;
          const char *cmp_sfx;
          char sfx_b[24];
          rc = msvc_eval_span_scalar_type(toks, fn_ranges, num_fns, sem_env, us,
                                          eq_i, &lhs_ty, &lnn, &lneg);
          if (rc != CDD_C_SUCCESS)
            return rc;
          cmp_sfx = (lhs_ty.kind == 3 && has_null_in_tu) ? " != NULL" : " != 0";
          CDD_SNPRINTF(sfx_b, sizeof(sfx_b), "%s%s", (cs < us) ? "" : ")",
                       cmp_sfx);
          rc = msvc_wrap_nz_span(tree, cs, ce, (cs < us) ? "" : "(", sfx_b);
          if (rc != CDD_C_SUCCESS)
            return rc;
          toks = tree->base_tokens->tokens;
        }
      }
      if (next_cl > k)
        k = next_cl - 1;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites `if ((x = expr))`, `while ((x = expr))`, and
 * `for (...; (x = expr); ...)` assignment conditionals to `!= 0` / `!= NULL`
 * (`C4706`, `7.6.3`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_fix_assignment_in_conditional(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, const cdd_cst_scope_env_t *sem_env) {
  static const char *const k_null_hdrs[] = {
      "stddef.h", "stdlib.h", "stdio.h", "string.h",     "time.h",
      "wchar.h",  "locale.h", "posix-",  "auto-win-msvc"};
  static const char *const k_iw_kws[] = {"if", "while"};
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  int has_null_in_tu = 0;
  struct msvc_pp_bd_t pp;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  for (i = 0; i < total && !has_null_in_tu; i++) {
    int eq_null = 0;
    if (toks[i].length == 0)
      continue;
    rc = c_low_tok_eq(&toks[i], "NULL", &eq_null);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (eq_null) {
      has_null_in_tu = 1;
    } else if (toks[i].kind == CDD_TOKEN_PREPROC_INCLUDE) {
      size_t hi;
      for (hi = 0; hi < sizeof(k_null_hdrs) / sizeof(k_null_hdrs[0]); hi++) {
        rc = msvc_tok_contains_str(&toks[i], k_null_hdrs[hi], &has_null_in_tu);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (has_null_in_tu)
          break;
      }
    } else if (toks[i].kind == CDD_TOKEN_PREPROC_DEFINE) {
      rc = msvc_tok_contains_str(&toks[i], "NULL", &has_null_in_tu);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  memset(&pp, 0, sizeof(pp));
  for (i = 0; i + 3 < total; i++) {
    int is_if_while = 0;
    int is_for = 0;
    toks = tree->base_tokens->tokens;
    if (toks[i].length == 0)
      continue;
    rc = msvc_pp_brace_step(&pp, &toks[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pp.bd <= 0)
      continue;

    rc = msvc_tok_in_words(&toks[i], k_iw_kws, 2, &is_if_while);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_if_while) {
      size_t lp = 0;
      size_t rp = total;
      rc = c_low_next_nz(toks, i + 1, total, &lp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (lp < total && toks[lp].kind == CDD_TOKEN_LPAREN) {
        rc = c_low_find_matching_delim(toks, lp, total, &rp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rp < total) {
          rc = msvc_rewrite_cond_assign_clauses(
              tree, fn_ranges, num_fns, sem_env, has_null_in_tu, lp + 1, rp);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      continue;
    }

    rc = c_low_tok_eq(&toks[i], "for", &is_for);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_for) {
      size_t lp = 0;
      size_t rp = total;
      size_t semi1 = 0;
      size_t semi2 = 0;
      rc = msvc_find_for_header_semis(toks, i, total, &lp, &rp, &semi1, &semi2);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (semi1 > 0 && semi2 > semi1 + 1) {
        rc = msvc_rewrite_cond_assign_clauses(tree, fn_ranges, num_fns, sem_env,
                                              has_null_in_tu, semi1 + 1, semi2);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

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
static NO_DISCARD cdd_c_error_t msvc_silence_unused_params(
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

/*
 * @brief Executes Section 7.6 `/W4 /WX` & `-w4 -wx -we` warning-clean lowering
 * passes (`C4456`/`C4457`/`C4459` shadow alpha-renaming, `C4127` legacy
 * `do ... while (0)`, `C4554` bitwise-vs-equality precedence, `C4146` unsigned
 * unary negation, `C4018`/`C4389` signed/unsigned comparisons,
 * `C4244`/`C4267`/`C4245` narrowing casts, `C4706` assignment-in-conditional,
 * and `C4100` unreferenced formal parameters).
 */
NO_DISCARD cdd_c_error_t msvc_run_w4_clean_passes(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config, int do_llp64,
    cdd_cst_scope_env_t *sem_env, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns) {
  struct msvc_tu_macro_info_t minfo;
  cdd_c_error_t rc;

  rc = msvc_collect_tu_macro_defs(tree, config, &minfo);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = msvc_alpha_rename_shadowed_vars(tree, fn_ranges, num_fns, sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = msvc_lower_legacy_do_while_zero(tree, config);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = msvc_rewrite_unsigned_unary_neg(tree, fn_ranges, num_fns, sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = msvc_fix_signed_unsigned_comparisons(tree, fn_ranges, num_fns, sem_env,
                                            &minfo);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = msvc_fix_bitwise_eq_precedence(tree, sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (do_llp64) {
    rc = msvc_cast_narrowing_conversions(tree, fn_ranges, num_fns, sem_env,
                                         &minfo);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  rc = msvc_fix_assignment_in_conditional(tree, fn_ranges, num_fns, sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;

  return msvc_silence_unused_params(tree, config, fn_ranges, num_fns, sem_env,
                                    &minfo);
}
