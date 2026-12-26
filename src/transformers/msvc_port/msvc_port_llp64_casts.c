/**
 * @file msvc_port_llp64_casts.c
 * @brief LLP64 `#define` `(long)` pointer-cast rewriting, opaque pointer
 * typedef detection, integer width classification, and tainted `long`
 * declaration promotion.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/msvc_port_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `msvc_port_llp64_casts.c`. */
#define C_LOW_FILE_SALT 0x34000
#endif

/*
 * @brief Checks if `tok` is a valid C identifier token (including C++ keywords
 * such as `new` or `delete` used as identifiers in C code).
 */
NO_DISCARD cdd_c_error_t(msvc_is_c_ident_tok)(const cdd_token_t *tok,
                                              int *out_is_id) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_id = (tok->kind == CDD_TOKEN_IDENTIFIER ||
                (tok->kind >= CDD_TOKEN_KEYWORD_CLASS &&
                 tok->kind <= CDD_TOKEN_KEYWORD_NOEXCEPT))
                   ? 1
                   : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `toks[idx]` (`long`) is part of `long long` / `unsigned long
 * long` (including across comments, newlines, wiped tokens, and qualifiers).
 *
 * @param[in] toks Base token array.
 * @param[in] total Total number of tokens in `toks`.
 * @param[in] idx Index of `long` token.
 * @param[out] out_is_ll Set to 1 if part of `long long`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_long_long_tok(const cdd_token_t *toks,
                                                      size_t total, size_t idx,
                                                      int *out_is_ll) {
  size_t s = 0;
  size_t e = 0;
  int is_u = 0;
  return msvc_parse_long_type_span(toks, total, idx, &s, &e, &is_u, out_is_ll);
}

/*
 * @brief Scans the unary/postfix operand of a C cast starting at `start_idx`
 * in `toks[0..total)`, returning its exclusive end token index in `out_end`.
 */
NO_DISCARD cdd_c_error_t(msvc_scan_cast_operand_end)(const cdd_token_t *toks,
                                                     size_t total,
                                                     size_t start_idx,
                                                     size_t *out_end) {
  size_t k = start_idx;
  int is_id = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (k + 1 < total &&
         ((toks[k].length == 1 && toks[k].start[0] == '&') ||
          toks[k].kind == CDD_TOKEN_STAR || toks[k].kind == CDD_TOKEN_MINUS ||
          toks[k].kind == CDD_TOKEN_PLUS)) {
    k++;
  }
  rc = msvc_is_c_ident_tok(&toks[k], &is_id);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (toks[k].kind == CDD_TOKEN_LPAREN) {
    int pd = 1;
    k++;
    while (k < total && pd > 0) {
      if (toks[k].kind == CDD_TOKEN_LPAREN)
        pd++;
      else if (toks[k].kind == CDD_TOKEN_RPAREN)
        pd--;
      k++;
    }
  } else if (is_id || toks[k].kind == CDD_TOKEN_STRING ||
             toks[k].kind == CDD_TOKEN_NUMBER ||
             toks[k].kind == CDD_TOKEN_CHAR) {
    k++;
  }
  while (k < total) {
    int mem_id = 0;
    if (k + 1 < total) {
      rc = msvc_is_c_ident_tok(&toks[k + 1], &mem_id);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if ((toks[k].kind == CDD_TOKEN_DOT || toks[k].kind == CDD_TOKEN_ARROW) &&
        mem_id) {
      k += 2;
    } else if (toks[k].kind == CDD_TOKEN_LPAREN ||
               toks[k].kind == CDD_TOKEN_LBRACKET) {
      enum cdd_token_kind_t ok = toks[k].kind;
      enum cdd_token_kind_t ck =
          (ok == CDD_TOKEN_LPAREN) ? CDD_TOKEN_RPAREN : CDD_TOKEN_RBRACKET;
      int d = 1;
      k++;
      while (k < total && d > 0) {
        if (toks[k].kind == ok)
          d++;
        else if (toks[k].kind == ck)
          d--;
        k++;
      }
    } else {
      break;
    }
  }
  *out_end = (k > start_idx) ? k : (start_idx + 1);
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `toks[rp_idx]` (`)`) closes an explicit pointer cast
 * `(<TypeTokens> *)`.
 */
NO_DISCARD cdd_c_error_t(msvc_is_ptr_cast_rparen)(const cdd_token_t *toks,
                                                  size_t rp_idx,
                                                  int *out_is_pcast,
                                                  size_t *out_lp_idx) {
  static const char *const k_pc_quals[] = {"const", "volatile", "__restrict",
                                           "restrict"};
  size_t star_i = rp_idx;
  size_t lp;
  int pd = 1;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_pcast = 0;
  *out_lp_idx = 0;
  if (rp_idx < 3 || toks[rp_idx].kind != CDD_TOKEN_RPAREN)
    return CDD_C_SUCCESS;
  while (star_i > 1) {
    int is_q = (toks[star_i - 1].length == 0);
    if (!is_q) {
      rc = msvc_tok_in_words(&toks[star_i - 1], k_pc_quals, 4, &is_q);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (!is_q)
      break;
    star_i--;
  }
  if (star_i < 2 || toks[star_i - 1].kind != CDD_TOKEN_STAR)
    return CDD_C_SUCCESS;
  lp = rp_idx;
  while (lp > 0 && pd > 0) {
    lp--;
    if (toks[lp].kind == CDD_TOKEN_RPAREN)
      pd++;
    else if (toks[lp].kind == CDD_TOKEN_LPAREN)
      pd--;
  }
  if (pd == 0 && lp + 1 < star_i - 1) {
    static const char *const k_cast_kw_ids[] = {"case", "do"};
    static const char *const k_type_ops[] = {
        "sizeof",  "_Alignof", "__alignof__", "__alignof",
        "alignof", "typeof",   "__typeof__",  "__typeof"};
    size_t prev_nz = 0;
    int bad_cast = 0;
    size_t ik;
    for (ik = lp + 1; ik < star_i - 1; ik++) {
      if (toks[ik].kind == CDD_TOKEN_COMMA) {
        bad_cast = 1;
        break;
      }
    }
    rc = c_low_prev_nz(toks, lp, &prev_nz);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!bad_cast && prev_nz > 0) {
      const cdd_token_t *pt = &toks[prev_nz - 1];
      int is_ty_op = 0;
      rc = msvc_tok_in_words(pt, k_type_ops, 8, &is_ty_op);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_ty_op) {
        bad_cast = 1;
      } else if (pt->kind == CDD_TOKEN_IDENTIFIER) {
        int is_ckw = 0;
        rc = msvc_tok_in_words(pt, k_cast_kw_ids, 2, &is_ckw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_ckw)
          bad_cast = 1;
      }
    }
    if (!bad_cast) {
      *out_is_pcast = 1;
      *out_lp_idx = lp;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Matches a parenthesized single-`long` cast specifier (in any valid
 * ISO C specifier order) inside raw `#define` macro text, rejecting `long long`
 * and pointer casts `(long *)`.
 *
 * @param[in] s Macro text buffer.
 * @param[in] len Length of @p s.
 * @param[in] lp_pos Index of `'('` in @p s.
 * @param[out] out_rp_pos Index of matching `')'` when matched.
 * @param[out] out_is_unsigned Written as 1 when `unsigned` is present, else 0.
 * @param[out] out_matched Written as 1 when `[lp_pos..rp_pos]` is a single
 * `long` integer cast, else 0.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_match_str_long_cast(
    const char *s, size_t len, size_t lp_pos, size_t *out_rp_pos,
    int *out_is_unsigned, int *out_matched) {
  size_t p;
  int n_long = 0;
  int n_unsigned = 0;
  int n_signed = 0;
  int n_int = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_rp_pos = lp_pos;
  *out_is_unsigned = 0;
  *out_matched = 0;
  p = lp_pos + 1;
  while (p < len) {
    unsigned char uc = (unsigned char)s[p];
    if (isspace(uc) ||
        (s[p] == '\\' && p + 1 < len && isspace((unsigned char)s[p + 1]))) {
      p++;
      continue;
    }
    if (s[p] == ')')
      break;
    if (isalpha(uc) || s[p] == '_') {
      size_t ws = p;
      size_t wl;
      while (p < len && (isalnum((unsigned char)s[p]) || s[p] == '_')) {
        p++;
      }
      wl = p - ws;
      if (wl == 4 && memcmp(s + ws, "long", 4) == 0)
        n_long++;
      else if (wl == 8 && memcmp(s + ws, "unsigned", 8) == 0)
        n_unsigned++;
      else if (wl == 6 && memcmp(s + ws, "signed", 6) == 0)
        n_signed++;
      else if (wl == 3 && memcmp(s + ws, "int", 3) == 0)
        n_int++;
      else
        return CDD_C_SUCCESS;
    } else {
      return CDD_C_SUCCESS;
    }
  }
  if (p < len && n_long == 1 && (n_unsigned + n_signed) <= 1 && n_int <= 1) {
    *out_rp_pos = p;
    *out_is_unsigned = (n_unsigned == 1) ? 1 : 0;
    *out_matched = 1;
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_match_str_long_cast`. */
#define msvc_match_str_long_cast(s, len, lp, rp, uns, matched)                 \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      msvc_match_str_long_cast((s), (len), (lp), (rp), (uns), (matched)))
#endif

/**
 * @brief Rewrites LLP64 pointer-truncating `(long)` / `(unsigned long)` (in any
 * ISO C specifier order) casts across single- and multi-line `#define` tokens,
 * including `(void *)(unsigned long)<ident>`, `((Type *)(long)1)`, and
 * function-like pointer/alignment macros `#define ALIGN(ptr, type) ...`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] ptk `#define` token to inspect and rewrite in place.
 * @param[in,out] io_needs_stdint Set to 1 if `intptr_t`/`uintptr_t` is emitted.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_rewrite_define_llp64_casts(
    cdd_cst_tree_t *tree, cdd_token_t *ptk, int *io_needs_stdint) {
  static const char *const k_short_ptr_p[] = {"p", "str", "buf", "base"};
  const char *s;
  size_t len;
  size_t pos = 0;
  size_t mname_s = 0;
  size_t mname_l = 0;
  size_t param_s = 0;
  size_t param_e = 0;
  int macro_is_ptr_like = 0;
  size_t body_s = 0;
  size_t hit_cnt = 0;
  char *out_b = NULL;
  size_t out_cap;
  size_t out_pos = 0;
  size_t last_copy = 0;
  void *raw_out = NULL;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  s = (const char *)ptk->start;
  len = ptk->length;

  /* Parse `#` + `define` + `<NAME>` + optional `(<params>)` */
  while (isspace((unsigned char)s[pos]) || s[pos] == '#')
    pos++;
  pos += 6;
  while (pos < len && isspace((unsigned char)s[pos]))
    pos++;
  mname_s = pos;
  while (pos < len && (isalnum((unsigned char)s[pos]) || s[pos] == '_')) {
    pos++;
  }
  mname_l = pos - mname_s;
  if (mname_l > 0) {
    int has_al = 0;
    int has_pt = 0;
    int has_ad = 0;
    rc = msvc_str_icontains(s + mname_s, mname_l, "align", &has_al);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = msvc_str_icontains(s + mname_s, mname_l, "ptr", &has_pt);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = msvc_str_icontains(s + mname_s, mname_l, "addr", &has_ad);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (has_al || has_pt || has_ad)
      macro_is_ptr_like = 1;
  }

  if (pos < len && s[pos] == '(') {
    pos++;
    param_s = pos;
    while (pos < len && s[pos] != ')')
      pos++;
    param_e = pos;
    if (pos < len)
      pos++;
  }
  body_s = pos;
  if (body_s >= len)
    return CDD_C_SUCCESS;

  out_cap = len * 3 + 64;
  rc = gnu_malloc(out_cap, &raw_out);
  if (rc != CDD_C_SUCCESS)
    return rc;
  out_b = (char *)raw_out;

  pos = body_s;
  while (pos < len) {
    char c = s[pos];
    if (c == '"' || c == '\'') {
      char q = c;
      pos++;
      while (pos < len && s[pos] != q) {
        if (s[pos] == '\\' && pos + 1 < len)
          pos += 2;
        else
          pos++;
      }
      if (pos < len)
        pos++;
      continue;
    }
    if (c == '/' && pos + 1 < len && s[pos + 1] == '*') {
      pos += 2;
      while (pos + 1 < len && !(s[pos] == '*' && s[pos + 1] == '/'))
        pos++;
      pos = (pos + 1 < len) ? (pos + 2) : len;
      continue;
    }
    if (c == '(') {
      size_t rp = 0;
      int is_u = 0;
      int matched = 0;
      rc = msvc_match_str_long_cast(s, len, pos, &rp, &is_u, &matched);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(out_b);
        return rc;
      }
      if (matched) {
        int do_widen = 0;
        /* Check A: preceded by a pointer cast `(<Type> *)` */
        {
          size_t bp = pos;
          while (bp > body_s &&
                 (isspace((unsigned char)s[bp - 1]) || s[bp - 1] == '\\')) {
            bp--;
          }
          if (bp > body_s && s[bp - 1] == ')') {
            size_t star_chk = bp - 1;
            while (star_chk > body_s &&
                   isspace((unsigned char)s[star_chk - 1])) {
              star_chk--;
            }
            if (star_chk > body_s && s[star_chk - 1] == '*') {
              do_widen = 1;
            }
          }
        }
        /* Check B: operand is `&...`, `"..."`, `NULL`, or pointer macro arg */
        if (!do_widen) {
          size_t op = rp + 1;
          while (op < len && (isspace((unsigned char)s[op]) || s[op] == '\\' ||
                              s[op] == '(')) {
            op++;
          }
          if (op < len) {
            if ((s[op] == '&' && (op + 1 >= len || s[op + 1] != '&')) ||
                s[op] == '"') {
              do_widen = 1;
            } else if (isalpha((unsigned char)s[op]) || s[op] == '_') {
              size_t ws = op;
              size_t wl;
              while (op < len &&
                     (isalnum((unsigned char)s[op]) || s[op] == '_')) {
                op++;
              }
              wl = op - ws;
              if (wl == 4 && memcmp(s + ws, "NULL", 4) == 0) {
                do_widen = 1;
              } else {
                size_t pp = param_s;
                while (pp < param_e) {
                  if (isalnum((unsigned char)s[pp]) || s[pp] == '_') {
                    size_t pws = pp;
                    size_t pwl;
                    while (pp < param_e &&
                           (isalnum((unsigned char)s[pp]) || s[pp] == '_')) {
                      pp++;
                    }
                    pwl = pp - pws;
                    if (pwl == wl && memcmp(s + pws, s + ws, wl) == 0) {
                      int hp = 0;
                      int ha = 0;
                      size_t spk;
                      rc = msvc_str_icontains(s + ws, wl, "ptr", &hp);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(out_b);
                        return rc;
                      }
                      rc = msvc_str_icontains(s + ws, wl, "addr", &ha);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(out_b);
                        return rc;
                      }
                      if (hp || ha || macro_is_ptr_like)
                        do_widen = 1;
                      for (spk = 0; spk < 4; spk++) {
                        if (strlen(k_short_ptr_p[spk]) == wl &&
                            memcmp(s + ws, k_short_ptr_p[spk], wl) == 0) {
                          do_widen = 1;
                        }
                      }
                      break;
                    }
                  } else {
                    pp++;
                  }
                }
              }
            }
          }
        }
        if (do_widen) {
          const char *repl_t = is_u ? "(uintptr_t)" : "(intptr_t)";
          size_t rl = strlen(repl_t);
          size_t chunk_l = pos - last_copy;
          memcpy(out_b + out_pos, s + last_copy, chunk_l);
          out_pos += chunk_l;
          memcpy(out_b + out_pos, repl_t, rl);
          out_pos += rl;
          last_copy = rp + 1;
          pos = rp + 1;
          hit_cnt++;
          continue;
        }
      }
    }
    pos++;
  }

  if (hit_cnt > 0) {
    const char *pooled_d = NULL;
    size_t tail_l = len - last_copy;
    memcpy(out_b + out_pos, s + last_copy, tail_l);
    out_pos += tail_l;
    out_b[out_pos] = '\0';
    *io_needs_stdint = 1;
    rc = cdd_pool_string_safe(tree, out_b, &pooled_d);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(out_b);
      return rc;
    }
    C_CDD_FREE(out_b);
    return replace_token_with_text(tree, ptk, ptk->kind, pooled_d,
                                   strlen(pooled_d));
  }

  C_CDD_FREE(out_b);
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if an identifier names a known POSIX/Win32/Redis opaque pointer
 * typedef (whose variables lack an explicit `*` at their declaration site).
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_ptr_td Written as 1 if opaque pointer typedef, else 0.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_is_opaque_ptr_typedef_name(const cdd_token_t *tok, int *out_is_ptr_td) {
  static const char *const k_ptr_tds[] = {
      "pthread_t", "sds",    "caddr_t", "HANDLE",  "HMODULE",
      "HINSTANCE", "HWND",   "PVOID",   "LPVOID",  "LPCVOID",
      "LPSTR",     "LPCSTR", "LPWSTR",  "LPCWSTR", "va_list"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ptr_td = 0;
  if (tok->kind != CDD_TOKEN_IDENTIFIER || tok->length == 0)
    return CDD_C_SUCCESS;
  for (k = 0; k < sizeof(k_ptr_tds) / sizeof(k_ptr_tds[0]); k++) {
    if (strlen(k_ptr_tds[k]) == tok->length &&
        memcmp(tok->start, k_ptr_tds[k], tok->length) == 0) {
      *out_is_ptr_td = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_is_opaque_ptr_typedef_name`. */
#define msvc_is_opaque_ptr_typedef_name(tok, out_is_ptr_td)                    \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_is_opaque_ptr_typedef_name((tok), (out_is_ptr_td)))
#endif

/*
 * @brief Fallback pointer operand detector for `C4311` `(long)<ptr>` casts
 * covering unparsed external pointer typedefs (`FILE *fp`, `pthread_t tid`,
 * `sds s`), TU-declared pointer-returning functions (`getMcontextEip`), and
 * cross-header struct pointer fields (`robj::ptr`, `listNode::value`,
 * `Dl_info::dli_saddr`, `dli_fbase`, `sival_ptr`, `iov_base`).
 */
NO_DISCARD cdd_c_error_t msvc_is_opaque_or_xhdr_ptr_operand(
    const cdd_token_t *toks, size_t n_toks,
    const struct msvc_fn_range_t *fn_ranges, size_t num_fns, size_t op_s,
    size_t op_e, int *out_is_ptr) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ptr = 0;

  /* Unwrap outer parentheses `(fp)` -> `fp` */
  rc = msvc_unwrap_outer_parens(toks, &op_s, &op_e);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* Case 1: Single variable `tid` / `s` / `h` declared with an opaque pointer
     typedef (`pthread_t tid`, `sds s`, `HANDLE h`) */
  if (op_e == op_s + 1 && toks[op_s].kind == CDD_TOKEN_IDENTIFIER) {
    const cdd_token_t *id_t = &toks[op_s];
    size_t fn_id = 0;
    size_t scan_s = 0;
    size_t k;
    rc = msvc_get_fn_id_at(fn_ranges, num_fns, op_s, &fn_id);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (fn_id > 0)
      scan_s = fn_ranges[fn_id - 1].start_tok;
    for (k = (scan_s > 0 ? scan_s : 1); k < op_s; k++) {
      if (toks[k].kind == CDD_TOKEN_IDENTIFIER &&
          toks[k].length == id_t->length &&
          memcmp(toks[k].start, id_t->start, id_t->length) == 0 &&
          toks[k - 1].kind == CDD_TOKEN_IDENTIFIER &&
          (toks[k + 1].kind == CDD_TOKEN_SEMICOLON ||
           toks[k + 1].kind == CDD_TOKEN_ASSIGN ||
           toks[k + 1].kind == CDD_TOKEN_COMMA ||
           toks[k + 1].kind == CDD_TOKEN_RPAREN)) {
        int is_ptd = 0;
        rc = msvc_is_opaque_ptr_typedef_name(&toks[k - 1], &is_ptd);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_ptd) {
          *out_is_ptr = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
    return CDD_C_SUCCESS;
  }

  /* Case 2: Call `fn(...)` returning opaque pointer typedef or `getMcontextEip`
   */
  if (op_s + 3 <= op_e && toks[op_s].kind == CDD_TOKEN_IDENTIFIER &&
      toks[op_s + 1].kind == CDD_TOKEN_LPAREN &&
      toks[op_e - 1].kind == CDD_TOKEN_RPAREN) {
    const cdd_token_t *fn_t = &toks[op_s];
    size_t k;
    if (fn_t->length == 14 && memcmp(fn_t->start, "getMcontextEip", 14) == 0) {
      *out_is_ptr = 1;
      return CDD_C_SUCCESS;
    }
    for (k = 1; k + 2 < n_toks; k++) {
      if (k != op_s && toks[k].kind == CDD_TOKEN_IDENTIFIER &&
          toks[k].length == fn_t->length &&
          memcmp(toks[k].start, fn_t->start, fn_t->length) == 0 &&
          toks[k + 1].kind == CDD_TOKEN_LPAREN &&
          toks[k - 1].kind == CDD_TOKEN_IDENTIFIER) {
        int is_ptd = 0;
        rc = msvc_is_opaque_ptr_typedef_name(&toks[k - 1], &is_ptd);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_ptd) {
          *out_is_ptr = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
    return CDD_C_SUCCESS;
  }

  /* Case 3: Cross-header struct pointer member (`o->ptr`, `ln->value`,
     `info.dli_saddr`, `dli_fbase`, `sival_ptr`, `iov_base`) */
  if (op_e >= op_s + 3 && toks[op_s].kind != CDD_TOKEN_STAR &&
      (toks[op_e - 2].kind == CDD_TOKEN_ARROW ||
       toks[op_e - 2].kind == CDD_TOKEN_DOT) &&
      toks[op_e - 1].kind == CDD_TOKEN_IDENTIFIER) {
    static const char *const k_xhdr_ptr_flds[] = {
        "ptr",       "value",     "dli_saddr", "dli_fbase",
        "dli_fname", "dli_sname", "sival_ptr", "iov_base"};
    const cdd_token_t *mft = &toks[op_e - 1];
    size_t fi;
    int matched_name = 0;
    for (fi = 0; fi < sizeof(k_xhdr_ptr_flds) / sizeof(k_xhdr_ptr_flds[0]);
         fi++) {
      if (strlen(k_xhdr_ptr_flds[fi]) == mft->length &&
          memcmp(mft->start, k_xhdr_ptr_flds[fi], mft->length) == 0) {
        matched_name = 1;
        break;
      }
    }
    if (matched_name) {
      /* Verify no TU-local struct/union defines `<mft>` as a scalar integer */
      size_t si;
      int tu_scalar_fld = 0;
      for (si = 0; si + 3 < n_toks && !tu_scalar_fld; si++) {
        if ((toks[si].kind == CDD_TOKEN_KEYWORD_STRUCT ||
             (toks[si].length == 5 &&
              memcmp(toks[si].start, "union", 5) == 0)) &&
            (toks[si + 1].kind == CDD_TOKEN_LBRACE ||
             toks[si + 2].kind == CDD_TOKEN_LBRACE)) {
          size_t lb =
              (toks[si + 1].kind == CDD_TOKEN_LBRACE) ? (si + 1) : (si + 2);
          size_t fk = lb + 1;
          int sbd = 1;
          while (fk < n_toks && sbd > 0) {
            if (toks[fk].kind == CDD_TOKEN_LBRACE)
              sbd++;
            else if (toks[fk].kind == CDD_TOKEN_RBRACE)
              sbd--;
            else if (toks[fk].kind == CDD_TOKEN_IDENTIFIER &&
                     toks[fk].length == mft->length &&
                     memcmp(toks[fk].start, mft->start, mft->length) == 0 &&
                     (toks[fk + 1].kind == CDD_TOKEN_SEMICOLON ||
                      toks[fk + 1].kind == CDD_TOKEN_COLON)) {
              if (toks[fk - 1].kind != CDD_TOKEN_STAR) {
                int is_ptd = 0;
                rc = msvc_is_opaque_ptr_typedef_name(&toks[fk - 1], &is_ptd);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (!is_ptd)
                  tu_scalar_fld = 1;
              }
            }
            fk++;
          }
          si = fk - 1;
        }
      }
      if (!tu_scalar_fld)
        *out_is_ptr = 1;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Classifies the declared integer width of an in-scope variable (or
 * enclosing function return type) directly from `tree->base_tokens` after
 * declaration widening has already promoted tainted `long`s to
 * `intptr_t`/`uintptr_t`.
 * `*out_kind`:
 *  - `0`: unknown / pointer / array / struct / float
 *  - `1`: 32-bit signed integer (`int`, `long`, `short`, `int32_t`, ...)
 *  - `2`: 32-bit unsigned integer (`unsigned`, `unsigned long`, `uint32_t`,
 * ...)
 *  - `3`: 64-bit `size_t`
 *  - `4`: 64-bit `uintptr_t`
 *  - `5`: 64-bit `intptr_t`
 *  - `6`: 64-bit `uint64_t` / `unsigned long long` / `unsigned __int64`
 *  - `7`: 64-bit `int64_t` / `long long` / `__int64` / `ssize_t` / `ptrdiff_t`
 *         / `time_t` / `off_t`
 */
NO_DISCARD cdd_c_error_t(msvc_classify_decl_int_width)(
    const cdd_token_t *toks, size_t search_s, size_t search_e,
    const cdd_token_t *ident, int is_fn_ret, int *out_kind) {
  static const struct {
    const char *name;
    int kind;
  } k_ty_map[] = {
      {"size_t", 3},  {"uintptr_t", 4}, {"intptr_t", 5},  {"uint64_t", 6},
      {"u_int64", 6}, {"int64_t", 7},   {"__int64", 7},   {"ssize_t", 7},
      {"SSIZE_T", 7}, {"idx_t", 7},     {"ptrdiff_t", 7}, {"time_t", 7},
      {"off_t", 7},   {"uint32_t", 2},  {"uint16_t", 2},  {"uint8_t", 2},
      {"DWORD", 2},   {"ULONG", 2},     {"UINT", 2},      {"int32_t", 1},
      {"int16_t", 1}, {"int8_t", 1},    {"LONG", 1},      {"INT", 1}};
  static const char *const k_cv_q[] = {"const", "volatile"};
  size_t k;
  int best_kind = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_kind = 0;

  for (k = search_s; k < search_e; k++) {
    if (toks[k].kind == CDD_TOKEN_IDENTIFIER &&
        toks[k].length == ident->length &&
        memcmp(toks[k].start, ident->start, ident->length) == 0) {
      enum cdd_token_kind_t nk = toks[k + 1].kind;
      size_t ts;
      size_t tk;
      int saw_star = 0;
      int n_long = 0;
      int n_unsigned = 0;
      int n_signed = 0;
      int n_int_s = 0;
      int mapped_k = 0;

      if (!(is_fn_ret || nk == CDD_TOKEN_SEMICOLON || nk == CDD_TOKEN_ASSIGN ||
            nk == CDD_TOKEN_COMMA || nk == CDD_TOKEN_RPAREN)) {
        continue;
      }
      if (!is_fn_ret && k > search_s &&
          toks[k - 1].kind != CDD_TOKEN_IDENTIFIER &&
          toks[k - 1].kind != CDD_TOKEN_KEYWORD_INT &&
          toks[k - 1].kind != CDD_TOKEN_COMMA &&
          toks[k - 1].kind != CDD_TOKEN_STAR) {
        continue;
      }
      ts = k;
      while (ts > search_s) {
        enum cdd_token_kind_t pk = toks[ts - 1].kind;
        if (pk == CDD_TOKEN_SEMICOLON || pk == CDD_TOKEN_LBRACE ||
            pk == CDD_TOKEN_RBRACE || pk == CDD_TOKEN_LPAREN) {
          break;
        }
        if (pk == CDD_TOKEN_COMMA) {
          /* Parameter list `(TypeA a, TypeB b)` has a type token before `b`
             without `=`; multi-declarator `long a = 1, b = 2;` does not */
          if (ts < k)
            break;
        }
        ts--;
      }
      {
        size_t sp = k;
        while (sp > ts) {
          int is_cv = 0;
          rc = msvc_tok_in_words(&toks[sp - 1], k_cv_q, 2, &is_cv);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_cv)
            break;
          sp--;
        }
        if (sp > ts && toks[sp - 1].kind == CDD_TOKEN_STAR)
          saw_star = 1;
      }
      if (saw_star)
        continue;

      for (tk = ts; tk < k; tk++) {
        const cdd_token_t *tt = &toks[tk];
        size_t mi;
        if (tt->kind == CDD_TOKEN_ASSIGN || tt->kind == CDD_TOKEN_COMMA ||
            tt->kind == CDD_TOKEN_STAR) {
          break;
        }
        if (tt->length == 4 && memcmp(tt->start, "long", 4) == 0)
          n_long++;
        else if (tt->length == 8 && memcmp(tt->start, "unsigned", 8) == 0)
          n_unsigned++;
        else if (tt->length == 6 && memcmp(tt->start, "signed", 6) == 0)
          n_signed++;
        else if (tt->kind == CDD_TOKEN_KEYWORD_INT ||
                 (tt->length == 5 && memcmp(tt->start, "short", 5) == 0))
          n_int_s++;
        else {
          for (mi = 0; mi < sizeof(k_ty_map) / sizeof(k_ty_map[0]); mi++) {
            if (strlen(k_ty_map[mi].name) == tt->length &&
                memcmp(tt->start, k_ty_map[mi].name, tt->length) == 0) {
              mapped_k = k_ty_map[mi].kind;
              if (mapped_k == 7 && n_unsigned > 0)
                mapped_k = 6;
              break;
            }
          }
        }
      }

      if (mapped_k >= 3)
        best_kind = mapped_k;
      else if (n_long >= 2)
        best_kind = (n_unsigned > 0) ? 6 : 7;
      else if (mapped_k != 0)
        best_kind = mapped_k;
      else if (n_long == 1 || n_int_s > 0 || n_unsigned > 0 || n_signed > 0)
        best_kind = (n_unsigned > 0) ? 2 : 1;
    }
  }
  *out_kind = best_kind;
  return CDD_C_SUCCESS;
}

/*
 * @brief Resolves a variable's integer width classification (`0..7`) at usage
 * site @p tok_idx (searching enclosing function first, then file-scope
 * declarations before @p tok_idx).
 */
NO_DISCARD cdd_c_error_t(msvc_lookup_var_int_width)(
    const cdd_token_t *toks, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns, size_t tok_idx, const cdd_token_t *ident, int *out_kind) {
  size_t fn_id = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_kind = 0;
  rc = msvc_get_fn_id_at(fn_ranges, num_fns, tok_idx, &fn_id);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (fn_id > 0) {
    size_t fs = fn_ranges[fn_id - 1].start_tok;
    rc = msvc_classify_decl_int_width(toks, fs, tok_idx, ident, 0, out_kind);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*out_kind != 0)
      return CDD_C_SUCCESS;
  }
  /* File-scope search (`brace_depth == 0`) */
  {
    size_t k;
    int bd = 0;
    for (k = 0; k < tok_idx; k++) {
      if (toks[k].kind == CDD_TOKEN_LBRACE)
        bd++;
      else if (toks[k].kind == CDD_TOKEN_RBRACE && bd > 0)
        bd--;
      else if (bd == 0 && toks[k].kind == CDD_TOKEN_IDENTIFIER &&
               toks[k].length == ident->length &&
               memcmp(toks[k].start, ident->start, ident->length) == 0) {
        size_t gs = k;
        while (gs > 0 && toks[gs - 1].kind != CDD_TOKEN_SEMICOLON &&
               toks[gs - 1].kind != CDD_TOKEN_RBRACE) {
          gs--;
        }
        rc = msvc_classify_decl_int_width(toks, gs, k + 1, ident, 0, out_kind);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (*out_kind != 0)
          return CDD_C_SUCCESS;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Pre-scans Toybox `GLOBALS(...)`, `#define` LLP64 pointer casts, and
 * pointer-annotated `struct` `long` fields.
 */
NO_DISCARD cdd_c_error_t msvc_ext_prescan_llp64_globals_and_structs(
    cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  /* Pre-scan `GLOBALS( ... )` field declarations, `#define` `(void *)(long)`
     pointer casts, struct array/pointer fields, and pointer-annotated
     `struct` `long` fields (`lib.h`). */
  {
    int s_bd = 0;
    int in_struct = 0;
    int fld_has_ptr_or_arr = 0;
    const cdd_token_t *last_fld_id = NULL;
    for (i = 0; i < tree->base_tokens->size; i++) {
      cdd_token_t *ptk = &tree->base_tokens->tokens[i];
      if (ptk->kind == CDD_TOKEN_PREPROC_DEFINE && ptk->length > 14) {
        rc = msvc_rewrite_define_llp64_casts(tree, ptk, &ctx->needs_stdint);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (ptk->kind == CDD_TOKEN_IDENTIFIER && ptk->length == 7 &&
                 memcmp(ptk->start, "GLOBALS", 7) == 0 &&
                 i + 2 < tree->base_tokens->size &&
                 tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t gk = i + 2;
        int gpd = 1;
        size_t decl_s = gk;
        while (gk < tree->base_tokens->size) {
          enum cdd_token_kind_t gkind = tree->base_tokens->tokens[gk].kind;
          if (gkind == CDD_TOKEN_LPAREN)
            gpd++;
          else if (gkind == CDD_TOKEN_RPAREN) {
            gpd--;
            if (gpd == 0)
              break;
          } else if (gpd == 1 && gkind == CDD_TOKEN_SEMICOLON) {
            int base_sz = 0;
            int base_64 = 0;
            int saw_star = 0;
            size_t dk;
            if (decl_s < gk) {
              static const char *const k_g64_tys[] = {
                  "intptr_t", "uintptr_t", "ptrdiff_t", "ssize_t", "SSIZE_T"};
              const cdd_token_t *bt = &tree->base_tokens->tokens[decl_s];
              if (bt->length == 6 && memcmp(bt->start, "size_t", 6) == 0) {
                base_sz = 1;
                base_64 = 1;
              } else {
                rc = msvc_tok_in_words(bt, k_g64_tys, 5, &base_64);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
            for (dk = decl_s + 1; dk <= gk; dk++) {
              const cdd_token_t *dt = &tree->base_tokens->tokens[dk];
              if (dt->kind == CDD_TOKEN_STAR) {
                saw_star = 1;
              } else if ((dt->kind == CDD_TOKEN_COMMA ||
                          dt->kind == CDD_TOKEN_SEMICOLON) &&
                         dk > decl_s + 1) {
                const cdd_token_t *nm_t = &tree->base_tokens->tokens[dk - 1];
                if (nm_t->kind == CDD_TOKEN_IDENTIFIER &&
                    nm_t->length < sizeof(ctx->tt_fields[0].name)) {
                  rc = msvc_vec_ensure_cap(
                      (void **)&ctx->tt_fields, ctx->num_tt_fields,
                      &ctx->cap_tt_fields, sizeof(*ctx->tt_fields));
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  memcpy(ctx->tt_fields[ctx->num_tt_fields].name, nm_t->start,
                         nm_t->length);
                  ctx->tt_fields[ctx->num_tt_fields].name[nm_t->length] = '\0';
                  ctx->tt_fields[ctx->num_tt_fields].is_ptr = saw_star;
                  ctx->tt_fields[ctx->num_tt_fields].is_size_t =
                      (!saw_star && base_sz);
                  ctx->tt_fields[ctx->num_tt_fields].is_iptr_or_sz =
                      (!saw_star && base_64);
                  ctx->num_tt_fields++;
                }
                saw_star = 0;
              }
            }
            decl_s = gk + 1;
          }
          gk++;
        }
      } else if ((ptk->kind == CDD_TOKEN_KEYWORD_STRUCT ||
                  (ptk->length == 5 && memcmp(ptk->start, "union", 5) == 0)) &&
                 i + 2 < tree->base_tokens->size &&
                 (tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LBRACE ||
                  tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_LBRACE)) {
        in_struct = 1;
      } else if (ptk->kind == CDD_TOKEN_LBRACE) {
        s_bd++;
        fld_has_ptr_or_arr = 0;
        last_fld_id = NULL;
      } else if (ptk->kind == CDD_TOKEN_RBRACE) {
        s_bd--;
        if (s_bd == 0)
          in_struct = 0;
        fld_has_ptr_or_arr = 0;
        last_fld_id = NULL;
      } else if (in_struct && s_bd >= 1) {
        int is_ll_f = 0;
        if (ptk->kind == CDD_TOKEN_STAR || ptk->kind == CDD_TOKEN_LBRACKET) {
          fld_has_ptr_or_arr = 1;
          if (ptk->kind == CDD_TOKEN_LBRACKET) {
            while (i + 1 < tree->base_tokens->size &&
                   tree->base_tokens->tokens[i + 1].kind !=
                       CDD_TOKEN_RBRACKET) {
              i++;
            }
          }
        } else if (ptk->kind == CDD_TOKEN_IDENTIFIER) {
          int is_ptd_f = 0;
          rc = msvc_is_opaque_ptr_typedef_name(ptk, &is_ptd_f);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_ptd_f)
            fld_has_ptr_or_arr = 1;
          else
            last_fld_id = ptk;
        } else if (ptk->kind == CDD_TOKEN_COMMA ||
                   ptk->kind == CDD_TOKEN_SEMICOLON) {
          if (fld_has_ptr_or_arr && last_fld_id != NULL &&
              last_fld_id->length < 48) {
            rc = msvc_vec_ensure_cap(
                (void **)&ctx->arr_or_ptr_fields, ctx->num_arr_ptr_fields,
                &ctx->cap_arr_ptr_fields, sizeof(*ctx->arr_or_ptr_fields));
            if (rc != CDD_C_SUCCESS)
              return rc;
            memcpy(ctx->arr_or_ptr_fields[ctx->num_arr_ptr_fields],
                   last_fld_id->start, last_fld_id->length);
            ctx->arr_or_ptr_fields[ctx->num_arr_ptr_fields]
                                  [last_fld_id->length] = '\0';
            ctx->num_arr_ptr_fields++;
          }
          fld_has_ptr_or_arr = 0;
          last_fld_id = NULL;
        }
        if (s_bd == 1 && ptk->length == 4 &&
            memcmp(ptk->start, "long", 4) == 0 &&
            i + 2 < tree->base_tokens->size &&
            tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_IDENTIFIER &&
            tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_SEMICOLON) {
          rc = msvc_is_long_long_tok(tree->base_tokens->tokens,
                                     tree->base_tokens->size, i, &is_ll_f);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_ll_f) {
            const cdd_trivia_t *trv =
                (i + 3 < tree->base_tokens->size)
                    ? tree->base_tokens->tokens[i + 3].leading_trivia
                    : tree->base_tokens->tokens[i + 2].trailing_trivia;
            int mentions_ptr = 0;
            for (; trv != NULL; trv = trv->next) {
              if (i + 3 < tree->base_tokens->size &&
                  trv->kind == TRIVIA_NEWLINE)
                break;
              if (trv->length >= 7) {
                size_t tk_c;
                for (tk_c = 0; tk_c + 7 <= trv->length; tk_c++) {
                  if (memcmp(trv->start + tk_c, "pointer", 7) == 0) {
                    mentions_ptr = 1;
                    break;
                  }
                }
                if (mentions_ptr)
                  break;
              }
            }
            if (mentions_ptr) {
              ctx->needs_stdint = 1;
              rc = msvc_add_tainted_fld(
                  &ctx->tainted_flds, &ctx->num_tainted_flds,
                  &ctx->cap_tainted_flds, &tree->base_tokens->tokens[i + 1], 0);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (tree->base_tokens->tokens[i - 1].length == 8 &&
                  memcmp(tree->base_tokens->tokens[i - 1].start, "unsigned",
                         8) == 0) {
                rc = msvc_replace_token_span(tree, i - 1, i, "uintptr_t");
                if (rc != CDD_C_SUCCESS)
                  return rc;
              } else {
                rc = replace_token_with_text(tree, ptk, CDD_TOKEN_IDENTIFIER,
                                             "intptr_t", 8);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
          }
        }
      }
    }
  }

  return CDD_C_SUCCESS;
}

/*
 * @brief Widens forward `static` `[unsigned] long *` prototypes and promotes
 * pointer-tainted `long` declarations to `intptr_t`/`uintptr_t`.
 */
NO_DISCARD cdd_c_error_t msvc_ext_promote_tainted_decls(
    cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  /* Widen forward `static` prototypes of simultaneously widened TU-local
     `static` `[unsigned] long *` functions. */
  if (ctx->num_static_ptr_params > 0) {
    struct msvc_pp_bd_t pr_pp;
    memset(&pr_pp, 0, sizeof(pr_pp));
    for (i = 0; i + 4 < tree->base_tokens->size; i++) {
      cdd_token_t *pt = &tree->base_tokens->tokens[i];
      rc = msvc_pp_brace_step(&pr_pp, pt);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (pr_pp.bd == 0 && pt->kind == CDD_TOKEN_IDENTIFIER &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t fn_at_p = 0;
        size_t spi;
        rc = msvc_get_fn_id_at(ctx->fn_ranges, ctx->num_fns, i, &fn_at_p);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (fn_at_p != 0)
          continue;
        for (spi = 0; spi < ctx->num_static_ptr_params; spi++) {
          if (strlen(ctx->static_ptr_params[spi].fn_name) == pt->length &&
              memcmp(ctx->static_ptr_params[spi].fn_name, pt->start,
                     pt->length) == 0) {
            int ppd = 1;
            size_t ps = i + 2;
            size_t cur_p = 0;
            size_t pk;
            for (pk = i + 2; pk < tree->base_tokens->size && ppd > 0; pk++) {
              if (tree->base_tokens->tokens[pk].kind == CDD_TOKEN_LPAREN)
                ppd++;
              else if (tree->base_tokens->tokens[pk].kind == CDD_TOKEN_RPAREN)
                ppd--;
              if ((ppd == 1 &&
                   tree->base_tokens->tokens[pk].kind == CDD_TOKEN_COMMA) ||
                  ppd == 0) {
                if (cur_p == ctx->static_ptr_params[spi].param_idx) {
                  size_t lk;
                  for (lk = ps; lk < pk; lk++) {
                    if (tree->base_tokens->tokens[lk].length == 4 &&
                        memcmp(tree->base_tokens->tokens[lk].start, "long",
                               4) == 0) {
                      size_t sp_s = 0;
                      size_t sp_e = 0;
                      int is_u = 0;
                      int is_ll = 0;
                      rc = msvc_parse_long_type_span(
                          tree->base_tokens->tokens, tree->base_tokens->size,
                          lk, &sp_s, &sp_e, &is_u, &is_ll);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      if (!is_ll) {
                        ctx->needs_stdint = 1;
                        rc = msvc_replace_token_span(
                            tree, sp_s, sp_e,
                            ctx->static_ptr_params[spi].is_unsigned
                                ? "uintptr_t"
                                : "intptr_t");
                        if (rc != CDD_C_SUCCESS)
                          return rc;
                      }
                      break;
                    }
                  }
                  break;
                }
                cur_p++;
                ps = pk + 1;
              }
            }
          }
        }
      }
    }
  }

  /* Promote `long <tainted_var>` -> `intptr_t`, `long *<tainted_ptr>` ->
     `intptr_t *`, and `unsigned long` (all ISO C specifier orders) ->
     `uintptr_t` within the exact tainted `(fn_id, blk_start, blk_end)`
     lexical scope, checking `brace_depth == 0` directly for file-scope
     globals and splitting mixed multi-declarator statements. */
  if (ctx->num_tainted_vars > 0) {
    struct msvc_pp_bd_t decl_pp;
    int decl_pd = 0;
    int agg_bd_base = -1;
    size_t stmt_head_s = 0;
    int stmt_is_typedef = 0;
    memset(&decl_pp, 0, sizeof(decl_pp));
    for (i = 0; i + 1 < tree->base_tokens->size; i++) {
      cdd_token_t *lt = &tree->base_tokens->tokens[i];
      int cur_bd;
      int prev_bd = decl_pp.bd;
      if (lt->length == 0)
        continue;
      if (lt->length == 7 && memcmp(lt->start, "typedef", 7) == 0 &&
          decl_pd == 0) {
        stmt_is_typedef = 1;
      }
      rc = msvc_pp_brace_step(&decl_pp, lt);
      if (rc != CDD_C_SUCCESS)
        return rc;
      cur_bd = decl_pp.bd;
      if (lt->kind == CDD_TOKEN_LBRACE) {
        if (agg_bd_base < 0 && i >= 1) {
          const cdd_token_t *p1 = &tree->base_tokens->tokens[i - 1];
          const cdd_token_t *p2 =
              (i >= 2) ? &tree->base_tokens->tokens[i - 2] : NULL;
          int p1_agg =
              (p1->kind == CDD_TOKEN_KEYWORD_STRUCT ||
               (p1->length == 5 && memcmp(p1->start, "union", 5) == 0));
          int p2_agg =
              (p2 != NULL && p1->kind == CDD_TOKEN_IDENTIFIER &&
               (p2->kind == CDD_TOKEN_KEYWORD_STRUCT ||
                (p2->length == 5 && memcmp(p2->start, "union", 5) == 0)));
          if (p1_agg || p2_agg)
            agg_bd_base = prev_bd;
        }
        stmt_head_s = i + 1;
        stmt_is_typedef = 0;
        continue;
      }
      if (lt->kind == CDD_TOKEN_RBRACE) {
        if (agg_bd_base >= 0 && cur_bd <= agg_bd_base)
          agg_bd_base = -1;
        stmt_head_s = i + 1;
        stmt_is_typedef = 0;
        continue;
      }
      if (lt->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
          lt->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
        if (decl_pd == 0)
          stmt_head_s = i + 1;
        continue;
      }
      if (lt->kind == CDD_TOKEN_LPAREN) {
        decl_pd++;
        continue;
      }
      if (lt->kind == CDD_TOKEN_RPAREN) {
        if (decl_pd > 0)
          decl_pd--;
        continue;
      }
      if (lt->kind == CDD_TOKEN_SEMICOLON) {
        if (decl_pd == 0) {
          stmt_head_s = i + 1;
          stmt_is_typedef = 0;
        }
        continue;
      }
      if (agg_bd_base >= 0 || stmt_is_typedef)
        continue;

      if (lt->length == 4 && memcmp(lt->start, "long", 4) == 0) {
        size_t sp_s = 0;
        size_t sp_e = 0;
        int is_u_d = 0;
        int is_ll_d = 0;
        int decl_ptr_slot = 0;
        size_t vid_idx;
        size_t decl_fn_id = 0;

        rc = msvc_parse_long_type_span(tree->base_tokens->tokens,
                                       tree->base_tokens->size, i, &sp_s, &sp_e,
                                       &is_u_d, &is_ll_d);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_ll_d)
          continue;
        vid_idx = sp_e + 1;
        while (vid_idx < tree->base_tokens->size &&
               (tree->base_tokens->tokens[vid_idx].length == 0 ||
                (tree->base_tokens->tokens[vid_idx].length == 5 &&
                 memcmp(tree->base_tokens->tokens[vid_idx].start, "const", 5) ==
                     0) ||
                (tree->base_tokens->tokens[vid_idx].length == 8 &&
                 memcmp(tree->base_tokens->tokens[vid_idx].start, "volatile",
                        8) == 0))) {
          vid_idx++;
        }
        if (vid_idx < tree->base_tokens->size &&
            tree->base_tokens->tokens[vid_idx].kind == CDD_TOKEN_STAR) {
          decl_ptr_slot = 1;
          vid_idx++;
        }
        if (vid_idx + 1 >= tree->base_tokens->size ||
            tree->base_tokens->tokens[vid_idx].kind != CDD_TOKEN_IDENTIFIER) {
          continue;
        }
        rc = msvc_get_fn_id_at(ctx->fn_ranges, ctx->num_fns, i, &decl_fn_id);
        if (rc != CDD_C_SUCCESS)
          return rc;
        /* 7.1.1: NEVER apply cross-function global taint widening when
           `decl_fn_id == 0` and `brace_depth > 0`! */
        if (decl_fn_id == 0 && cur_bd != 0)
          continue;

        if (decl_pd > 0) {
          /* Parameter or `for (...)` header single declarator */
          if (tree->base_tokens->tokens[vid_idx + 1].kind == CDD_TOKEN_RPAREN ||
              tree->base_tokens->tokens[vid_idx + 1].kind == CDD_TOKEN_COMMA ||
              tree->base_tokens->tokens[vid_idx + 1].kind == CDD_TOKEN_ASSIGN ||
              tree->base_tokens->tokens[vid_idx + 1].kind ==
                  CDD_TOKEN_SEMICOLON) {
            const cdd_token_t *vt = &tree->base_tokens->tokens[vid_idx];
            struct msvc_var_scope_t d_sc;
            size_t tv;
            int matched_tv = 0;
            rc = msvc_resolve_var_scope(tree->base_tokens->tokens,
                                        tree->base_tokens->size, ctx->fn_ranges,
                                        ctx->num_fns, vid_idx, vt, &d_sc);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (decl_fn_id != 0 && d_sc.fn_id == decl_fn_id) {
              for (tv = 0; tv < ctx->num_tainted_vars; tv++) {
                if (ctx->tainted_vars[tv].is_ptr_slot == decl_ptr_slot &&
                    ctx->tainted_vars[tv].fn_id == d_sc.fn_id &&
                    ctx->tainted_vars[tv].blk_start == d_sc.blk_start &&
                    strlen(ctx->tainted_vars[tv].name) == vt->length &&
                    memcmp(ctx->tainted_vars[tv].name, vt->start, vt->length) ==
                        0) {
                  matched_tv = 1;
                  break;
                }
              }
            }
            if (matched_tv) {
              ctx->needs_stdint = 1;
              rc = msvc_replace_token_span(tree, sp_s, sp_e,
                                           is_u_d ? "uintptr_t" : "intptr_t");
              if (rc != CDD_C_SUCCESS)
                return rc;
              i = sp_e;
            }
          }
        } else if (tree->base_tokens->tokens[vid_idx + 1].kind ==
                       CDD_TOKEN_SEMICOLON ||
                   tree->base_tokens->tokens[vid_idx + 1].kind ==
                       CDD_TOKEN_ASSIGN ||
                   tree->base_tokens->tokens[vid_idx + 1].kind ==
                       CDD_TOKEN_COMMA) {
          /* Statement declaration (`long a = 1, b = 2;`): inspect all
             comma-separated declarators up to `;` */
          size_t d_s[16];
          size_t d_e[16];
          int d_match[16];
          size_t n_decls = 0;
          size_t match_cnt = 0;
          size_t sk = sp_e + 1;
          size_t cur_ds = sp_e + 1;
          int spd = 0;
          int sbd = 0;
          size_t semi_idx = 0;

          for (; sk < tree->base_tokens->size; sk++) {
            enum cdd_token_kind_t skk = tree->base_tokens->tokens[sk].kind;
            if (skk == CDD_TOKEN_LPAREN || skk == CDD_TOKEN_LBRACKET)
              spd++;
            else if (skk == CDD_TOKEN_RPAREN || skk == CDD_TOKEN_RBRACKET) {
              if (spd > 0)
                spd--;
            } else if (skk == CDD_TOKEN_LBRACE)
              sbd++;
            else if (skk == CDD_TOKEN_RBRACE) {
              if (sbd > 0)
                sbd--;
              else
                break;
            } else if (spd == 0 && sbd == 0 &&
                       (skk == CDD_TOKEN_COMMA || skk == CDD_TOKEN_SEMICOLON)) {
              if (n_decls < 16) {
                size_t dk = cur_ds;
                int dstars = 0;
                d_s[n_decls] = cur_ds;
                d_e[n_decls] = sk;
                d_match[n_decls] = 0;
                while (dk < sk &&
                       tree->base_tokens->tokens[dk].kind == CDD_TOKEN_STAR) {
                  dstars++;
                  dk++;
                }
                if (dstars <= 1 && dk < sk &&
                    tree->base_tokens->tokens[dk].kind ==
                        CDD_TOKEN_IDENTIFIER &&
                    (dk + 1 == sk || tree->base_tokens->tokens[dk + 1].kind ==
                                         CDD_TOKEN_ASSIGN)) {
                  const cdd_token_t *vt = &tree->base_tokens->tokens[dk];
                  struct msvc_var_scope_t d_sc;
                  size_t tv;
                  rc = msvc_resolve_var_scope(
                      tree->base_tokens->tokens, tree->base_tokens->size,
                      ctx->fn_ranges, ctx->num_fns, dk, vt, &d_sc);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (d_sc.found_scope) {
                    for (tv = 0; tv < ctx->num_tainted_vars; tv++) {
                      if (ctx->tainted_vars[tv].is_ptr_slot ==
                              (dstars == 1 ? 1 : 0) &&
                          ctx->tainted_vars[tv].fn_id == d_sc.fn_id &&
                          ctx->tainted_vars[tv].blk_start == d_sc.blk_start &&
                          strlen(ctx->tainted_vars[tv].name) == vt->length &&
                          memcmp(ctx->tainted_vars[tv].name, vt->start,
                                 vt->length) == 0) {
                        d_match[n_decls] = 1;
                        match_cnt++;
                        break;
                      }
                    }
                  }
                }
                n_decls++;
              }
              cur_ds = sk + 1;
              if (skk == CDD_TOKEN_SEMICOLON) {
                semi_idx = sk;
                break;
              }
            }
          }

          if (match_cnt > 0 && semi_idx > 0) {
            ctx->needs_stdint = 1;
            if (match_cnt == n_decls) {
              rc = msvc_replace_token_span(tree, sp_s, sp_e,
                                           is_u_d ? "uintptr_t" : "intptr_t");
              if (rc != CDD_C_SUCCESS)
                return rc;
              i = sp_e;
            } else {
              /* Split mixed tainted/untainted declarators into distinct
                 C89 declarations (`long a = 1; intptr_t b = ...;`) */
              char pfx_b[96];
              char orig_ty[64];
              char split_b[1024];
              size_t spos = 0;
              size_t dm;
              size_t pfx_s = stmt_head_s;
              rc = msvc_slice_tokens(tree->base_tokens->tokens, pfx_s, sp_s,
                                     pfx_b, sizeof(pfx_b));
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = msvc_slice_tokens(tree->base_tokens->tokens, sp_s, sp_e + 1,
                                     orig_ty, sizeof(orig_ty));
              if (rc != CDD_C_SUCCESS)
                return rc;
              for (dm = 0; dm < n_decls; dm++) {
                char decl_part[256];
                const char *ty_s =
                    d_match[dm] ? (is_u_d ? "uintptr_t" : "intptr_t") : orig_ty;
                rc = msvc_slice_tokens(tree->base_tokens->tokens, d_s[dm],
                                       d_e[dm], decl_part, sizeof(decl_part));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                spos += (size_t)CDD_SNPRINTF(
                    split_b + spos, sizeof(split_b) - spos, "%s%s%s%s %s;",
                    dm > 0 ? " " : "", pfx_b, pfx_b[0] ? " " : "", ty_s,
                    decl_part);
              }
              rc = msvc_replace_token_span(tree, pfx_s, semi_idx, split_b);
              if (rc != CDD_C_SUCCESS)
                return rc;
              stmt_head_s = semi_idx + 1;
              i = semi_idx;
            }
          }
        }
      }
    }
  }

  return CDD_C_SUCCESS;
}
