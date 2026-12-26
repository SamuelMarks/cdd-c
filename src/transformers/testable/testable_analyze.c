/**
 * @file testable_analyze.c
 * @brief Keyword classification, preprocessor `#if`/`#ifdef` guard expression
 * construction, declaration/top-level item analysis, and local-`static`
 * hoisting for `CDD_PASS_TESTABLE`.
 */

/* clang-format off */
#include "transformers/testable/testable_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `testable_analyze.c`. */
#define C_LOW_FILE_SALT 0x510000
#endif

/** @brief Unified C89/GNU/MSVC specifier and keyword table. */
static const struct tst_kw_entry_t k_tst_kw_table[] = {
    {"typedef", 7u, TST_KW_TYPEDEF},
    {"extern", 6u, TST_KW_EXTERN | TST_KW_MOD},
    {"static", 6u, TST_KW_STATIC | TST_KW_MOD},
    {"STATIC", 6u, TST_KW_STATIC | TST_KW_MOD},
    {"auto", 4u, TST_KW_MOD},
    {"register", 8u, TST_KW_MOD},
    {"inline", 6u, TST_KW_MOD},
    {"__inline", 8u, TST_KW_MOD},
    {"__inline__", 10u, TST_KW_MOD},
    {"__forceinline", 13u, TST_KW_MOD},
    {"volatile", 8u, TST_KW_MOD},
    {"__volatile__", 12u, TST_KW_MOD},
    {"restrict", 8u, TST_KW_MOD},
    {"__restrict", 10u, TST_KW_MOD},
    {"__restrict__", 12u, TST_KW_MOD},
    {"const", 5u, TST_KW_CONST | TST_KW_MOD},
    {"__const", 7u, TST_KW_CONST | TST_KW_MOD},
    {"__const__", 9u, TST_KW_CONST | TST_KW_MOD},
    {"__attribute__", 13u, TST_KW_ATTR | TST_KW_MOD},
    {"__attribute", 11u, TST_KW_ATTR | TST_KW_MOD},
    {"__declspec", 10u, TST_KW_ATTR | TST_KW_MOD},
    {"struct", 6u, TST_KW_STRUCT_UNION},
    {"union", 5u, TST_KW_STRUCT_UNION},
    {"enum", 4u, TST_KW_ENUM},
    {"void", 4u, TST_KW_VOID},
    {"char", 4u, TST_KW_ARITH},
    {"short", 5u, TST_KW_ARITH},
    {"int", 3u, TST_KW_ARITH},
    {"long", 4u, TST_KW_ARITH},
    {"float", 5u, TST_KW_ARITH},
    {"double", 6u, TST_KW_ARITH},
    {"signed", 6u, TST_KW_ARITH},
    {"unsigned", 8u, TST_KW_ARITH},
    {"_Bool", 5u, TST_KW_ARITH},
    {"bool", 4u, TST_KW_ARITH},
    {"__int64", 7u, TST_KW_ARITH},
    {"__int128", 8u, TST_KW_ARITH},
    {"if", 2u, TST_KW_CTRL},
    {"else", 4u, TST_KW_CTRL},
    {"for", 3u, TST_KW_CTRL},
    {"while", 5u, TST_KW_CTRL},
    {"do", 2u, TST_KW_CTRL},
    {"switch", 6u, TST_KW_CTRL},
    {"case", 4u, TST_KW_CTRL},
    {"default", 7u, TST_KW_CTRL},
    {"return", 6u, TST_KW_CTRL},
    {"goto", 4u, TST_KW_CTRL},
    {"break", 5u, TST_KW_CTRL},
    {"continue", 8u, TST_KW_CTRL},
    {"sizeof", 6u, TST_KW_CTRL}};

/* Lexicographically compares slice `s[0..len)` against NUL-terminated `lit`. */
int cdd_tst_slice_cmp(const char *s, size_t len, const char *lit) {
  size_t n = strlen(lit);
  if (len != n) {
    return (len < n) ? -1 : 1;
  }
  return memcmp(s, lit, n);
}

/* Lexicographically compares token `tk` against NUL-terminated `lit`. */
int cdd_tst_tok_cmp(const cdd_token_t *tk, const char *lit) {
  return cdd_tst_slice_cmp((const char *)tk->start, tk->length, lit);
}

/* Lexicographically compares two tokens `a` and `b`. */
int cdd_tst_tok_tok_cmp(const cdd_token_t *a, const cdd_token_t *b) {
  if (a->length != b->length) {
    return (a->length < b->length) ? -1 : 1;
  }
  return memcmp(a->start, b->start, a->length);
}

/* Duplicates `src[0..len)` into a NUL-terminated heap string. */
cdd_c_error_t(cdd_tst_strndup)(const char *src, size_t len, char **out_str) {
  char *buf;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  buf = (char *)C_CDD_MALLOC(len + 1u);
  if (!buf) {
    return CDD_C_ERROR_MEMORY;
  }
  memcpy(buf, src, len);
  buf[len] = '\0';
  *out_str = buf;
  return CDD_C_SUCCESS;
}

/* Classifies token `tk` into `TST_KW_*` flags via `k_tst_kw_table`. */
cdd_c_error_t(cdd_tst_tok_kw_flags)(const cdd_token_t *tk,
                                    unsigned int *out_flags) {
  size_t i;
  unsigned int fl = 0u;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  for (i = 0u; i < sizeof(k_tst_kw_table) / sizeof(k_tst_kw_table[0]); i++) {
    if (tk->length == k_tst_kw_table[i].len &&
        memcmp(tk->start, k_tst_kw_table[i].name, tk->length) == 0) {
      fl = k_tst_kw_table[i].flags;
      break;
    }
  }
  *out_flags = fl;
  return CDD_C_SUCCESS;
}

/* Checks whether token `tk` is a valid user C identifier. */
cdd_c_error_t(cdd_tst_is_user_ident)(const cdd_token_t *tk, int *out_ok) {
  int is_id = 0;
  unsigned int fl = 0u;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  rc = c_low_is_ident_tok(tk, &is_id);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (!is_id) {
    *out_ok = 0;
    return CDD_C_SUCCESS;
  }
  rc = cdd_tst_tok_kw_flags(tk, &fl);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  *out_ok = (fl == 0u) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Frees a single preprocessor frame's heap strings.
 *
 * @param[in,out] f Preprocessor frame to clear.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t tst_pp_frame_free(struct tst_pp_frame_t *f) {
  C_CDD_FREE(f->cur_cond);
  C_CDD_FREE(f->prior_arms);
  C_CDD_FREE(f->guard_sym);
  memset(f, 0, sizeof(*f));
  return CDD_C_SUCCESS;
}

/* Releases all heap memory owned by preprocessor stack `st`. */
cdd_c_error_t cdd_tst_pp_stack_free(struct tst_pp_stack_t *st) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  for (i = 0u; i < st->count; i++) {
    rc = CDD_C_FIRST_ERR(rc, tst_pp_frame_free(&st->items[i]));
  }
  C_CDD_FREE(st->items);
  memset(st, 0, sizeof(*st));
  return rc;
}

/**
 * @brief Extracts a single-line normalized preprocessor expression after
 * directive keyword `kw_end` from directive text `raw[0..raw_len)` (stripping
 * comments and collapsing backslash-newlines to spaces).
 *
 * @param[in] raw Directive text starting at `'#'`.
 * @param[in] raw_len Length of `raw` in bytes.
 * @param[in] kw_end Offset immediately after directive keyword (`if`, `ifdef`).
 * @param[out] out_expr Receives trimmed heap string expression.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t tst_extract_pp_tail(const char *raw,
                                                    size_t raw_len,
                                                    size_t kw_end,
                                                    char **out_expr) {
  struct c_low_strbuf_t sb;
  size_t i = kw_end;
  size_t trim_len;
  cdd_c_error_t rc;

  *out_expr = NULL;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  memset(&sb, 0, sizeof(sb));
  rc = c_low_sb_append(&sb, "");
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  while (i < raw_len && TST_IS_WS(raw[i])) {
    i++;
  }
  while (i < raw_len) {
    if (raw[i] == '\\' && i + 1u < raw_len &&
        ((raw[i + 1u] == '\n') | (raw[i + 1u] == '\r'))) {
      i += (raw[i + 1u] == '\r' && i + 2u < raw_len && raw[i + 2u] == '\n')
               ? 3u
               : 2u;
      rc = c_low_sb_append(&sb, " ");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      continue;
    }
    if (raw[i] == '/' && i + 1u < raw_len && raw[i + 1u] == '*') {
      i += 2u;
      while (i + 1u < raw_len && !((raw[i] == '*') & (raw[i + 1u] == '/'))) {
        i++;
      }
      i = (i + 1u < raw_len) ? (i + 2u) : raw_len;
      rc = c_low_sb_append(&sb, " ");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      continue;
    }
    if (raw[i] == '/' && i + 1u < raw_len && raw[i + 1u] == '/') {
      break;
    }
    if ((raw[i] == '\r') | (raw[i] == '\n')) {
      break;
    }
    rc = c_low_sb_append_len(&sb, raw + i, 1u);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    i++;
  }
  trim_len = sb.len;
  while (trim_len > 0u && TST_IS_WS(sb.data[trim_len - 1u])) {
    trim_len--;
  }
  rc = cdd_tst_strndup(sb.data, trim_len, out_expr);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_expr);
    *out_expr = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `tst_extract_pp_tail`. */
#define tst_extract_pp_tail(raw, raw_len, kw_end, out_expr)                    \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                tst_extract_pp_tail((raw), (raw_len), (kw_end), (out_expr)))
#endif

/* Updates preprocessor conditional stack `st` on directive token `tk`. */
cdd_c_error_t(cdd_tst_pp_stack_step)(struct tst_pp_stack_t *st,
                                     const cdd_token_t *tk, int saw_code_tok) {
  const char *s = (const char *)tk->start;
  size_t len = tk->length;
  size_t p = 1u;
  size_t kw_s;
  size_t kw_len;
  char *tail = NULL;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  while (p < len && ((s[p] == ' ') | (s[p] == '\t'))) {
    p++;
  }
  kw_s = p;
  while (p < len && C_LOW_IS_ID_CHAR(s[p])) {
    p++;
  }
  kw_len = p - kw_s;

  if (cdd_tst_slice_cmp(s + kw_s, kw_len, "define") == 0) {
    if ((!saw_code_tok) & (st->count > 0u)) {
      struct tst_pp_frame_t *top = &st->items[st->count - 1u];
      if (top->guard_sym) {
        size_t g_len = strlen(top->guard_sym);
        while (p < len && ((s[p] == ' ') | (s[p] == '\t'))) {
          p++;
        }
        if (p + g_len <= len && memcmp(s + p, top->guard_sym, g_len) == 0 &&
            ((p + g_len == len) || !C_LOW_IS_ID_CHAR(s[p + g_len]))) {
          top->is_inc_guard = 1;
        }
        C_CDD_FREE(top->guard_sym);
        top->guard_sym = NULL;
      }
    }
    return CDD_C_SUCCESS;
  }

  if (((int)(cdd_tst_slice_cmp(s + kw_s, kw_len, "if") == 0) |
       (int)(cdd_tst_slice_cmp(s + kw_s, kw_len, "ifdef") == 0) |
       (int)(cdd_tst_slice_cmp(s + kw_s, kw_len, "ifndef") == 0)) != 0) {
    struct c_low_strbuf_t csb;
    struct tst_pp_frame_t *f;
    const char *lp_pfx =
        (kw_len == 2u) ? "(" : ((kw_len == 5u) ? "defined(" : "(!defined(");
    const char *rp_sfx = (kw_len == 6u) ? "))" : ")";

    if (st->count == st->cap) {
      size_t ncap = (st->cap == 0u) ? 2u : (st->cap * 2u);
      struct tst_pp_frame_t *nitems = (struct tst_pp_frame_t *)C_CDD_REALLOC(
          st->items, ncap * sizeof(struct tst_pp_frame_t));
      if (!nitems) {
        return CDD_C_ERROR_MEMORY;
      }
      st->items = nitems;
      st->cap = ncap;
    }
    rc = tst_extract_pp_tail(s, len, p, &tail);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }

    memset(&csb, 0, sizeof(csb));
    rc = c_low_sb_append_n(&csb, 3u, lp_pfx, tail, rp_sfx);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(tail);
      return cdd_c_keep_err(rc, c_low_sb_free(&csb));
    }

    f = &st->items[st->count];
    memset(f, 0, sizeof(*f));
    rc = cdd_tst_strndup(csb.data, csb.len, &f->cur_cond);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(tail);
      return cdd_c_keep_err(rc, c_low_sb_free(&csb));
    }
    rc = c_low_sb_free(&csb);
    if (kw_len == 6u && !saw_code_tok) {
      f->guard_sym = tail;
    } else {
      C_CDD_FREE(tail);
    }
    st->count++;
    return rc;
  }

  if (((int)(cdd_tst_slice_cmp(s + kw_s, kw_len, "elif") == 0) |
       (int)(cdd_tst_slice_cmp(s + kw_s, kw_len, "else") == 0)) != 0) {
    if (st->count > 0u) {
      struct tst_pp_frame_t *top = &st->items[st->count - 1u];
      struct c_low_strbuf_t psb;
      struct c_low_strbuf_t nsb;
      char *new_prior = NULL;
      char *new_cur = NULL;
      top->is_inc_guard = 0;
      C_CDD_FREE(top->guard_sym);
      top->guard_sym = NULL;

      memset(&psb, 0, sizeof(psb));
      if (top->prior_arms) {
        rc = c_low_sb_append_n(&psb, 5u, "(", top->prior_arms, ") || (",
                               top->cur_cond, ")");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&psb));
        }
      } else {
        rc = c_low_sb_append_n(&psb, 3u, "(", top->cur_cond, ")");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&psb));
        }
      }
      rc = cdd_tst_strndup(psb.data, psb.len, &new_prior);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&psb));
      }
      rc = c_low_sb_free(&psb);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(new_prior);
        return rc;
      }

      memset(&nsb, 0, sizeof(nsb));
      if (s[kw_s + 2u] == 'i') {
        rc = tst_extract_pp_tail(s, len, p, &tail);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(new_prior);
          return rc;
        }
        rc =
            c_low_sb_append_n(&nsb, 5u, "(!(", new_prior, ")) && (", tail, ")");
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(tail);
          C_CDD_FREE(new_prior);
          return cdd_c_keep_err(rc, c_low_sb_free(&nsb));
        }
        C_CDD_FREE(tail);
      } else {
        rc = c_low_sb_append_n(&nsb, 3u, "(!(", new_prior, "))");
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(new_prior);
          return cdd_c_keep_err(rc, c_low_sb_free(&nsb));
        }
      }
      rc = cdd_tst_strndup(nsb.data, nsb.len, &new_cur);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(new_prior);
        return cdd_c_keep_err(rc, c_low_sb_free(&nsb));
      }
      rc = c_low_sb_free(&nsb);
      C_CDD_FREE(top->prior_arms);
      C_CDD_FREE(top->cur_cond);
      top->prior_arms = new_prior;
      top->cur_cond = new_cur;
      return rc;
    }
    return CDD_C_SUCCESS;
  }

  if (cdd_tst_slice_cmp(s + kw_s, kw_len, "endif") == 0) {
    if (st->count > 0u) {
      st->count--;
      return tst_pp_frame_free(&st->items[st->count]);
    }
  }
  return CDD_C_SUCCESS;
}

/* Combines active non-include-guard `#if` conditions in `st[base..count)`. */
cdd_c_error_t(cdd_tst_pp_build_guard)(const struct tst_pp_stack_t *st,
                                      size_t base, char **out_guard) {
  struct c_low_strbuf_t sb;
  size_t i;
  int any = 0;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  *out_guard = NULL;
  memset(&sb, 0, sizeof(sb));
  for (i = base; i < st->count; i++) {
    if (st->items[i].is_inc_guard) {
      continue;
    }
    if (any) {
      rc = c_low_sb_append(&sb, " && ");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
    }
    rc = c_low_sb_append(&sb, st->items[i].cur_cond);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    any = 1;
  }
  if (!any) {
    return c_low_sb_free(&sb);
  }
  rc = cdd_tst_strndup(sb.data, sb.len, out_guard);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_guard);
    *out_guard = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/* Scans declaration specifiers starting at `start` up to `limit`. */
cdd_c_error_t(cdd_tst_scan_decl_specs)(const cdd_token_t *toks, size_t start,
                                       size_t limit, unsigned int *out_flags,
                                       int *out_has_td_noun,
                                       size_t *out_untagged_agg_idx,
                                       size_t *out_specs_end) {
  size_t k = start;
  unsigned int flags = 0u;
  int have_type_noun = 0;
  int has_td_noun = 0;
  size_t untagged_idx = (size_t)-1;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  while (k < limit) {
    unsigned int fl = 0u;
    int is_id = 0;
    rc = c_low_next_code_tok(toks, k, limit, &k);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (k >= limit) {
      break;
    }

    rc = cdd_tst_tok_kw_flags(&toks[k], &fl);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }

    if (fl & TST_KW_ATTR) {
      size_t nx;
      rc = c_low_next_code_tok(toks, k + 1u, limit, &nx);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (toks[nx].kind == CDD_TOKEN_LPAREN) {
        size_t rp;
        rc = c_low_find_matching_delim(toks, nx, limit, &rp);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        k = rp + 1u;
        continue;
      }
    }

    if (fl & (TST_KW_STRUCT_UNION | TST_KW_ENUM)) {
      size_t nx;
      size_t agg_kw = k;
      int has_tag = 0;
      flags |= fl;
      have_type_noun = 1;
      rc = c_low_next_code_tok(toks, k + 1u, limit, &nx);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = c_low_is_ident_tok(&toks[nx], &has_tag);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (has_tag) {
        rc = c_low_next_code_tok(toks, nx + 1u, limit, &nx);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
      }
      if (toks[nx].kind == CDD_TOKEN_LBRACE) {
        size_t rb;
        if (!has_tag && (fl & TST_KW_STRUCT_UNION)) {
          untagged_idx = agg_kw;
        }
        rc = c_low_find_matching_rbrace(toks, nx, limit, &rb);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        k = rb + 1u;
        continue;
      }
      k = nx;
      continue;
    }

    if (fl & (TST_KW_VOID | TST_KW_ARITH)) {
      flags |= fl;
      have_type_noun = 1;
      k++;
      continue;
    }

    if (fl & (TST_KW_TYPEDEF | TST_KW_MOD)) {
      flags |= fl;
      k++;
      continue;
    }

    rc = cdd_tst_is_user_ident(&toks[k], &is_id);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (is_id && !have_type_noun) {
      size_t nx;
      rc = c_low_next_code_tok(toks, k + 1u, limit, &nx);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (((toks[nx].kind == CDD_TOKEN_STAR) |
           (toks[nx].kind == CDD_TOKEN_LPAREN) |
           C_LOW_IS_ID_START(toks[nx].start[0])) != 0) {
        have_type_noun = 1;
        has_td_noun = 1;
        k++;
        continue;
      }
    }
    break;
  }

  *out_flags = flags;
  *out_has_td_noun = has_td_noun;
  *out_untagged_agg_idx = untagged_idx;
  *out_specs_end = k;
  return CDD_C_SUCCESS;
}

/* Analyzes a single declarator slice `toks[d_start..d_end)`. */
cdd_c_error_t(cdd_tst_analyze_declarator)(const cdd_token_t *toks,
                                          size_t d_start, size_t d_end,
                                          int specs_has_const,
                                          size_t *out_var_idx, int *out_is_fn,
                                          int *out_is_arr, size_t *out_ptr_cnt,
                                          int *out_top_const) {
  size_t k;
  int pd = 0;
  int bd = 0;
  size_t depth0_id = (size_t)-1;
  size_t depth1_id = (size_t)-1;
  size_t depth1_lp = (size_t)-1;
  size_t var_idx = (size_t)-1;
  int var_in_paren = 0;
  size_t ptr_cnt = 0u;
  int const_after_last_star = 0;
  size_t nx;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  *out_var_idx = (size_t)-1;
  *out_is_fn = 0;
  *out_is_arr = 0;
  *out_ptr_cnt = 0u;
  *out_top_const = 0;

  for (k = d_start; k < d_end; k++) {
    int is_id = 0;
    if (TST_IS_SKIP_TOK(&toks[k])) {
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_LPAREN) {
      pd++;
      if (pd == 1 && depth0_id == (size_t)-1 && depth1_lp == (size_t)-1) {
        depth1_lp = k;
      }
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_RPAREN) {
      pd -= (pd > 0);
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_LBRACKET) {
      bd++;
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_RBRACKET) {
      bd -= (bd > 0);
      continue;
    }
    if (bd == 0) {
      rc = cdd_tst_is_user_ident(&toks[k], &is_id);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (is_id) {
        if (pd == 0 && depth0_id == (size_t)-1) {
          depth0_id = k;
        } else if (pd == 1 && depth0_id == (size_t)-1 &&
                   depth1_id == (size_t)-1) {
          depth1_id = k;
        }
      }
    }
  }

  if (depth0_id != (size_t)-1) {
    var_idx = depth0_id;
    var_in_paren = 0;
  } else if (depth1_id != (size_t)-1) {
    var_idx = depth1_id;
    var_in_paren = 1;
  } else {
    return CDD_C_SUCCESS;
  }

  rc = c_low_next_code_tok(toks, var_idx + 1u, d_end, &nx);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }

  if (!var_in_paren && nx < d_end && toks[nx].kind == CDD_TOKEN_LPAREN) {
    *out_var_idx = var_idx;
    *out_is_fn = 1;
    return CDD_C_SUCCESS;
  }
  if (nx < d_end && toks[nx].kind == CDD_TOKEN_LBRACKET) {
    *out_is_arr = 1;
  }

  {
    size_t scan_s = var_in_paren ? (depth1_lp + 1u) : d_start;
    for (k = scan_s; k < var_idx; k++) {
      unsigned int fl = 0u;
      if (TST_IS_SKIP_TOK(&toks[k])) {
        continue;
      }
      if (toks[k].kind == CDD_TOKEN_STAR) {
        ptr_cnt++;
        const_after_last_star = 0;
        continue;
      }
      rc = cdd_tst_tok_kw_flags(&toks[k], &fl);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (fl & TST_KW_CONST) {
        const_after_last_star = 1;
      }
    }
  }

  *out_var_idx = var_idx;
  *out_ptr_cnt = ptr_cnt;
  *out_top_const =
      (ptr_cnt == 0u) ? (specs_has_const ? 1 : 0) : const_after_last_star;
  return CDD_C_SUCCESS;
}

/* Checks if `toks[init_s..init_e)` is a brace-enclosed zero initializer. */
cdd_c_error_t cdd_tst_is_zero_brace_init(const cdd_token_t *toks, size_t init_s,
                                         size_t init_e, int *out_is_zero) {
  size_t k;
  cdd_c_error_t rc;
  *out_is_zero = 0;
  rc = c_low_next_code_tok(toks, init_s, init_e, &k);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (toks[k].kind != CDD_TOKEN_LBRACE) {
    return CDD_C_SUCCESS;
  }
  rc = c_low_next_code_tok(toks, k + 1u, init_e, &k);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (TST_TOK_EQ(&toks[k], "0")) {
    rc = c_low_next_code_tok(toks, k + 1u, init_e, &k);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (toks[k].kind == CDD_TOKEN_COMMA) {
      rc = c_low_next_code_tok(toks, k + 1u, init_e, &k);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
    }
  }
  if (toks[k].kind == CDD_TOKEN_RBRACE) {
    rc = c_low_next_code_tok(toks, k + 1u, init_e, &k);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    *out_is_zero = (k == init_e) ? 1 : 0;
  }
  return CDD_C_SUCCESS;
}

/* Checks whether `sym_name` appears at `brace_depth == 0` in `toks`. */
cdd_c_error_t(cdd_tst_has_top_level_ident)(const cdd_token_t *toks,
                                           size_t ntoks, const char *sym_name,
                                           int *out_has) {
  size_t i;
  int bd = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  *out_has = 0;
  for (i = 0u; i < ntoks; i++) {
    if (TST_IS_SKIP_TOK(&toks[i])) {
      continue;
    }
    if (toks[i].kind == CDD_TOKEN_LBRACE) {
      bd++;
    } else if (toks[i].kind == CDD_TOKEN_RBRACE) {
      bd -= (bd > 0);
    } else if (bd == 0 && TST_TOK_EQ(&toks[i], sym_name)) {
      *out_has = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/* Scans a single top-level declaration or function definition at `item_s`. */
cdd_c_error_t(cdd_tst_scan_top_item)(const cdd_token_t *toks, size_t ntoks,
                                     size_t item_s, int *out_is_fn_def,
                                     size_t *out_fn_name_idx,
                                     size_t *out_param_lp, size_t *out_param_rp,
                                     size_t *out_body_lb,
                                     size_t *out_end_incl) {
  size_t k = item_s;
  int pd = 0;
  int saw_eq = 0;
  size_t cand_name = (size_t)-1;
  size_t cand_lp = (size_t)-1;
  size_t cand_rp = (size_t)-1;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED()) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  *out_is_fn_def = 0;
  *out_fn_name_idx = (size_t)-1;
  *out_param_lp = (size_t)-1;
  *out_param_rp = (size_t)-1;
  *out_body_lb = (size_t)-1;
  *out_end_incl = item_s;

  while (k < ntoks) {
    if (TST_IS_SKIP_TOK(&toks[k])) {
      k++;
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_LPAREN) {
      if (pd == 0 && !saw_eq) {
        size_t prev_i;
        rc = c_low_prev_nz(toks, k, &prev_i);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        if (prev_i > item_s) {
          int is_uid = 0;
          rc = cdd_tst_is_user_ident(&toks[prev_i - 1u], &is_uid);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          if (is_uid) {
            size_t rp;
            rc = c_low_find_matching_delim(toks, k, ntoks, &rp);
            if (rc != CDD_C_SUCCESS) {
              return rc;
            }
            cand_name = prev_i - 1u;
            cand_lp = k;
            cand_rp = rp;
            k = rp + 1u;
            continue;
          }
        }
      }
      pd++;
      k++;
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_RPAREN) {
      pd -= (pd > 0);
      k++;
      continue;
    }
    if (pd == 0 && toks[k].kind == CDD_TOKEN_ASSIGN) {
      saw_eq = 1;
      k++;
      continue;
    }
    if (pd == 0 && toks[k].kind == CDD_TOKEN_COMMA) {
      saw_eq = 0;
      k++;
      continue;
    }
    if (pd == 0 && toks[k].kind == CDD_TOKEN_LBRACE) {
      int is_agg = 0;
      size_t rb;
      if (!saw_eq) {
        rc = c_low_lbrace_is_agg(toks, k, 1, NULL, &is_agg);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
      }
      rc = c_low_find_matching_rbrace(toks, k, ntoks, &rb);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (saw_eq || is_agg) {
        k = rb + 1u;
        continue;
      }
      if (cand_name == (size_t)-1) {
        *out_end_incl = rb;
        return CDD_C_SUCCESS;
      }
      *out_is_fn_def = 1;
      *out_fn_name_idx = cand_name;
      *out_param_lp = cand_lp;
      *out_param_rp = cand_rp;
      *out_body_lb = k;
      *out_end_incl = rb;
      return CDD_C_SUCCESS;
    }
    if (pd == 0 && toks[k].kind == CDD_TOKEN_SEMICOLON) {
      if (cand_rp != (size_t)-1) {
        size_t after_rp;
        rc = c_low_next_code_tok(toks, cand_rp + 1u, ntoks, &after_rp);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        if (after_rp < k) {
          unsigned int kfl = 0u;
          rc = cdd_tst_tok_kw_flags(&toks[after_rp], &kfl);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          if ((kfl & (TST_KW_ARITH | TST_KW_STRUCT_UNION | TST_KW_ENUM |
                      TST_KW_CONST | TST_KW_MOD)) != 0u) {
            k++;
            continue;
          }
        }
      }
      *out_end_incl = k;
      return CDD_C_SUCCESS;
    }
    k++;
  }
  *out_end_incl = ntoks - 1u;
  return CDD_C_SUCCESS;
}

/**
 * @brief Formats a unique file-scope hoisted identifier
 * `__cdd_static_<fn>_<var>[_<seq>]`.
 *
 * @param[in] fn_tk Enclosing function identifier token.
 * @param[in] var_tk Local `static` variable identifier token.
 * @param[in] seq 1-based hoist sequence number.
 * @param[out] out_name Receives heap-allocated identifier string.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t tst_format_hoisted_static_name(
    const cdd_token_t *fn_tk, const cdd_token_t *var_tk, int seq,
    char **out_name) {
  struct c_low_strbuf_t sb;
  cdd_c_error_t rc;
  *out_name = NULL;
  memset(&sb, 0, sizeof(sb));
  rc = c_low_sb_append(&sb, "__cdd_static_");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_append_len(&sb, (const char *)fn_tk->start, fn_tk->length);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_append(&sb, "_");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_append_len(&sb, (const char *)var_tk->start, var_tk->length);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  if (seq > 1) {
    rc = c_low_sb_append(&sb, "_");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    rc = c_low_sb_append_int(&sb, seq);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
  }
  rc = cdd_tst_strndup(sb.data, sb.len, out_name);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_name);
    *out_name = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/* Hoists single-declarator mutable function-local `static` variables. */
cdd_c_error_t cdd_testable_hoist_local_statics(cdd_cst_tree_t *tree) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t ntoks = tree->base_tokens->size;
  size_t i = 0u;
  int hoist_seq = 0;
  int changed = 0;
  cdd_c_error_t rc;

  while (i < ntoks) {
    int is_fn = 0;
    size_t fn_name_idx = (size_t)-1;
    size_t lp = (size_t)-1;
    size_t rp = (size_t)-1;
    size_t body_lb = (size_t)-1;
    size_t end_incl = i;

    rc = c_low_next_code_tok(toks, i, ntoks, &i);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (i >= ntoks) {
      break;
    }

    rc = cdd_tst_scan_top_item(toks, ntoks, i, &is_fn, &fn_name_idx, &lp, &rp,
                               &body_lb, &end_incl);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }

    if (is_fn) {
      struct c_low_strbuf_t hoisted_sb;
      struct tst_pp_stack_t fn_pp;
      size_t k = body_lb + 1u;
      int at_stmt = 1;
      cdd_c_error_t pp_rc;

      memset(&hoisted_sb, 0, sizeof(hoisted_sb));
      memset(&fn_pp, 0, sizeof(fn_pp));

      while (k < end_incl) {
        if (toks[k].start[0] == '#') {
          rc = cdd_tst_pp_stack_step(&fn_pp, &toks[k], 1);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                                 c_low_sb_free(&hoisted_sb)));
          }
          k++;
          continue;
        }

        if (at_stmt) {
          unsigned int kw_fl = 0u;
          rc = cdd_tst_tok_kw_flags(&toks[k], &kw_fl);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                                 c_low_sb_free(&hoisted_sb)));
          }
          if (kw_fl & TST_KW_STATIC) {
            size_t semi_excl = k;
            rc = c_low_find_stmt_end(toks, k, end_incl, &semi_excl);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                     c_low_sb_free(&hoisted_sb)));
            }
            if (toks[semi_excl - 1u].kind == CDD_TOKEN_SEMICOLON) {
              size_t semi = semi_excl - 1u;
              unsigned int sp_flags = 0u;
              int has_td = 0;
              size_t untagged = (size_t)-1;
              size_t specs_end = k;
              size_t item_end = semi;

              rc = cdd_tst_scan_decl_specs(toks, k, semi, &sp_flags, &has_td,
                                           &untagged, &specs_end);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                       c_low_sb_free(&hoisted_sb)));
              }
              rc =
                  c_low_scan_init_item_end(toks, specs_end, semi, 0, &item_end);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                       c_low_sb_free(&hoisted_sb)));
              }

              if (untagged == (size_t)-1 && specs_end < semi &&
                  item_end == semi) {
                size_t eq_idx = semi;
                size_t m;
                int mpd = 0;
                size_t var_idx = (size_t)-1;
                int is_decl_fn = 0;
                int is_arr = 0;
                size_t ptr_cnt = 0u;
                int top_const = 0;

                for (m = specs_end; m < semi; m++) {
                  if (TST_IS_SKIP_TOK(&toks[m])) {
                    continue;
                  }
                  mpd += C_LOW_TOK_NEST_DELTA(toks[m].kind);
                  if (mpd == 0 && toks[m].kind == CDD_TOKEN_ASSIGN) {
                    eq_idx = m;
                    break;
                  }
                }

                rc = cdd_tst_analyze_declarator(
                    toks, specs_end, eq_idx, (sp_flags & TST_KW_CONST) != 0u,
                    &var_idx, &is_decl_fn, &is_arr, &ptr_cnt, &top_const);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(
                      rc, cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                         c_low_sb_free(&hoisted_sb)));
                }

                if (var_idx != (size_t)-1 && !is_decl_fn && !top_const) {
                  size_t blk_rb = end_incl;
                  size_t bscan;
                  int bdepth = 0;
                  char *new_name = NULL;
                  const char *pooled_name = NULL;
                  char *blk_guard = NULL;
                  char *pre_var = NULL;
                  char *post_var = NULL;

                  for (bscan = k; bscan < end_incl; bscan++) {
                    if (TST_IS_SKIP_TOK(&toks[bscan])) {
                      continue;
                    }
                    if (toks[bscan].kind == CDD_TOKEN_LBRACE) {
                      bdepth++;
                    } else if (toks[bscan].kind == CDD_TOKEN_RBRACE) {
                      if (bdepth == 0) {
                        blk_rb = bscan;
                        break;
                      }
                      bdepth--;
                    }
                  }

                  hoist_seq++;
                  rc = tst_format_hoisted_static_name(
                      &toks[fn_name_idx], &toks[var_idx], hoist_seq, &new_name);
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                           c_low_sb_free(&hoisted_sb)));
                  }

                  rc = cdd_tst_pp_build_guard(&fn_pp, 0u, &blk_guard);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(new_name);
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                           c_low_sb_free(&hoisted_sb)));
                  }
                  rc = c_low_slice_text_dup(toks, k, var_idx, &pre_var);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(blk_guard);
                    C_CDD_FREE(new_name);
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                           c_low_sb_free(&hoisted_sb)));
                  }
                  rc = c_low_slice_text_dup(toks, var_idx + 1u, semi + 1u,
                                            &post_var);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(pre_var);
                    C_CDD_FREE(blk_guard);
                    C_CDD_FREE(new_name);
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                           c_low_sb_free(&hoisted_sb)));
                  }

                  rc = c_low_sb_append_n(
                      &hoisted_sb, 8u, blk_guard ? "#if " : "",
                      blk_guard ? blk_guard : "", blk_guard ? "\n" : "",
                      pre_var, " ", new_name, post_var,
                      blk_guard ? "\n#endif\n" : "\n");
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(post_var);
                    C_CDD_FREE(pre_var);
                    C_CDD_FREE(blk_guard);
                    C_CDD_FREE(new_name);
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                           c_low_sb_free(&hoisted_sb)));
                  }
                  C_CDD_FREE(post_var);
                  C_CDD_FREE(pre_var);
                  C_CDD_FREE(blk_guard);

                  rc = cdd_pool_string_safe(tree, new_name, &pooled_name);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(new_name);
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                           c_low_sb_free(&hoisted_sb)));
                  }
                  C_CDD_FREE(new_name);

                  for (bscan = semi + 1u; bscan < blk_rb; bscan++) {
                    if (TST_IS_SKIP_TOK(&toks[bscan])) {
                      continue;
                    }
                    if (toks[bscan].length == toks[var_idx].length &&
                        memcmp(toks[bscan].start, toks[var_idx].start,
                               toks[var_idx].length) == 0) {
                      size_t prev_t;
                      rc = c_low_prev_nz(toks, bscan, &prev_t);
                      if (rc != CDD_C_SUCCESS) {
                        return cdd_c_keep_err(
                            rc, cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                               c_low_sb_free(&hoisted_sb)));
                      }
                      if ((toks[prev_t - 1u].kind == CDD_TOKEN_DOT) |
                          (toks[prev_t - 1u].kind == CDD_TOKEN_ARROW)) {
                        continue;
                      }
                      rc = replace_token_with_text(
                          tree, &toks[bscan], CDD_TOKEN_IDENTIFIER, pooled_name,
                          strlen(pooled_name));
                      if (rc != CDD_C_SUCCESS) {
                        return cdd_c_keep_err(
                            rc, cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                               c_low_sb_free(&hoisted_sb)));
                      }
                    }
                  }

                  rc = c_low_replace_span(tree, k, semi, "");
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(
                        rc, cdd_c_keep_err(cdd_tst_pp_stack_free(&fn_pp),
                                           c_low_sb_free(&hoisted_sb)));
                  }
                  changed = 1;
                  k = semi + 1u;
                  at_stmt = 1;
                  continue;
                }
              }
            }
          }
        }

        at_stmt = ((toks[k].kind == CDD_TOKEN_SEMICOLON) |
                   (toks[k].kind == CDD_TOKEN_LBRACE) |
                   (toks[k].kind == CDD_TOKEN_RBRACE) |
                   (toks[k].kind == CDD_TOKEN_COLON));
        k++;
      }

      pp_rc = cdd_tst_pp_stack_free(&fn_pp);
      if (hoisted_sb.len > 0u) {
        rc = c_low_prepend_tok(tree, &toks[i], hoisted_sb.data);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(
              rc, cdd_c_keep_err(pp_rc, c_low_sb_free(&hoisted_sb)));
        }
      }
      rc = cdd_c_keep_err(pp_rc, c_low_sb_free(&hoisted_sb));
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
    }

    i = end_incl + 1u;
  }

  if (changed) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  return CDD_C_SUCCESS;
}
