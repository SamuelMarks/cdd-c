/**
 * @file c_lowering_preproc_hygiene.c
 * @brief MSVC C4067/C5101/C5105/C5106 preprocessor directive hygiene and
 * __has_include lowering.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_modern_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_preproc_hygiene.c`. */
#define C_LOW_FILE_SALT 0x12000
#endif

/**
 * @brief Evaluates `__has_include(<hdr>)` or `__has_include("hdr")` against
 * `ctx->config->include_dirs` and standard C / OpenWatcom headers.
 *
 * @param[in] ctx Lowering context.
 * @param[in] hdr Header name without surrounding `<...>` or `"..."`.
 * @param[in] is_quoted Non-zero for `"hdr"`, 0 for `<hdr>`.
 * @param[out] out_found Receives 1 if header exists for target, 0 otherwise.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_eval_has_include(const struct c_lowering_ctx_t *ctx,
                                            const char *hdr, int is_quoted,
                                            int *out_found);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_eval_has_include`. */
#define c_low_eval_has_include(ctx, hdr, is_quoted, out_found)                 \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_eval_has_include((ctx), (hdr), (is_quoted), (out_found)))
#endif

/* Evaluates `__has_include(<hdr>)` or `__has_include("hdr")`. */
static cdd_c_error_t(c_low_eval_has_include)(const struct c_lowering_ctx_t *ctx,
                                             const char *hdr, int is_quoted,
                                             int *out_found) {
  static const char *const k_std_watcom_hdrs[] = {
      "alloca.h",   "assert.h",   "conio.h",     "ctype.h",     "direct.h",
      "dos.h",      "errno.h",    "fcntl.h",     "fenv.h",      "float.h",
      "inttypes.h", "io.h",       "iso646.h",    "limits.h",    "locale.h",
      "malloc.h",   "math.h",     "mem.h",       "memory.h",    "process.h",
      "search.h",   "setjmp.h",   "share.h",     "signal.h",    "stdarg.h",
      "stdbool.h",  "stddef.h",   "stdint.h",    "stdio.h",     "stdlib.h",
      "string.h",   "sys/stat.h", "sys/timeb.h", "sys/types.h", "sys/utime.h",
      "time.h",     "unistd.h",   "wchar.h",     "wctype.h"};
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_found = 0;
  if (ctx->config->include_dirs) {
    for (i = 0; i < ctx->config->num_include_dirs; i++) {
      const char *dir = ctx->config->include_dirs[i];
      if (dir[0] != '\0') {
        struct c_low_strbuf_t pb;
        FILE *fp = NULL;
        memset(&pb, 0, sizeof(pb));
        rc = c_low_sb_append_n(&pb, 3, dir, "/", hdr);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&pb));
        }
        fp = fopen(pb.data, "rb");
        if (fp != NULL) {
          fclose(fp);
          *out_found = 1;
          return c_low_sb_free(&pb);
        }
        rc = c_low_sb_free(&pb);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  if (is_quoted) {
    FILE *fp = fopen(hdr, "rb");
    if (fp != NULL) {
      fclose(fp);
      *out_found = 1;
      return CDD_C_SUCCESS;
    }
  }
  for (i = 0; i < sizeof(k_std_watcom_hdrs) / sizeof(k_std_watcom_hdrs[0]);
       i++) {
    if (strcmp(hdr, k_std_watcom_hdrs[i]) == 0) {
      *out_found = 1;
      return CDD_C_SUCCESS;
    }
  }
  if (ctx->is_msvc) {
    static const char *const k_win_hdrs[] = {"windows.h", "winsock2.h",
                                             "ws2tcpip.h"};
    for (i = 0; i < sizeof(k_win_hdrs) / sizeof(k_win_hdrs[0]); i++) {
      if (strcmp(hdr, k_win_hdrs[i]) == 0) {
        *out_found = 1;
        return CDD_C_SUCCESS;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites `__has_include(...)` / `#ifdef __has_include` inside a
 * preprocessor conditional directive token to `1` or `0` for OpenWatcom/C89.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in,out] tok Preprocessor conditional token (`#if`, `#elif`, `#ifdef`).
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_rewrite_has_include_tok(struct c_lowering_ctx_t *ctx,
                                                   cdd_token_t *tok) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  int has_hi = 0;
  struct c_low_strbuf_t sb;
  size_t k = 0;
  const char *pooled = NULL;
  size_t nlen;
  cdd_c_error_t rc;

  rc = c_low_tok_contains(tok, "__has_include", &has_hi);
  if (rc != CDD_C_SUCCESS || !has_hi)
    return rc;

  /* Check `#ifdef __has_include` / `#ifndef __has_include` */
  if (tok->kind == CDD_TOKEN_PREPROC_IFDEF ||
      tok->kind == CDD_TOKEN_PREPROC_IFNDEF) {
    int is_ifndef = (tok->kind == CDD_TOKEN_PREPROC_IFNDEF);
    size_t p = 0;
    int is_ifdef_kw = is_ifndef;
    rc = c_low_skip_hspace(s, 1, len, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_ifdef_kw) {
      rc = c_low_has_word_at(s, len, p, "ifdef", &is_ifdef_kw);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (is_ifdef_kw) {
      int has_w = 0;
      rc = c_low_skip_hspace(s, p + (is_ifndef ? 6 : 5), len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_has_word_at(s, len, p, "__has_include", &has_w);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!has_w) {
        rc = c_low_has_word_at(s, len, p, "__has_include_next", &has_w);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (has_w) {
        return replace_token_with_text(ctx->tree, tok, CDD_TOKEN_PREPROC_IFDEF,
                                       is_ifndef ? "#if 0" : "#if 1", 5);
      }
    }
  }

  memset(&sb, 0, sizeof(sb));
  while (k < len) {
    size_t hi_wlen = 0;
    int has_def = 0;
    int has_hi1 = 0;
    int has_hi2 = 0;
    /* Match `defined ( __has_include )` or `defined __has_include` */
    rc = c_low_has_word_at(s, len, k, "defined", &has_def);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    if (has_def) {
      size_t p = 0;
      int has_par;
      rc = c_low_skip_hspace(s, k + 7, len, &p);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      has_par = (p < len && s[p] == '(');
      if (has_par) {
        rc = c_low_skip_hspace(s, p + 1, len, &p);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
      }
      rc = c_low_has_word_at(s, len, p, "__has_include", &has_hi1);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (has_hi1) {
        hi_wlen = 13;
      } else {
        rc = c_low_has_word_at(s, len, p, "__has_include_next", &has_hi2);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        if (has_hi2)
          hi_wlen = 18;
      }
      if (hi_wlen > 0) {
        size_t q = 0;
        rc = c_low_skip_hspace(s, p + hi_wlen, len, &q);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        if (!has_par || (q < len && s[q] == ')')) {
          if (has_par)
            q++;
          rc = c_low_sb_append(&sb, "1");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          k = q;
          continue;
        }
      }
    }

    /* Match `__has_include(<hdr>)` or `__has_include("hdr")` */
    hi_wlen = 0;
    rc = c_low_has_word_at(s, len, k, "__has_include", &has_hi1);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    if (has_hi1) {
      hi_wlen = 13;
    } else {
      rc = c_low_has_word_at(s, len, k, "__has_include_next", &has_hi2);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (has_hi2)
        hi_wlen = 18;
    }
    if (hi_wlen > 0) {
      size_t p = 0;
      rc = c_low_skip_hspace(s, k + hi_wlen, len, &p);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (p < len && s[p] == '(') {
        rc = c_low_skip_hspace(s, p + 1, len, &p);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        if (p < len && (s[p] == '<' || s[p] == '"')) {
          char end_c = (s[p] == '<') ? '>' : '"';
          int is_q = (s[p] == '"');
          size_t hs = ++p;
          while (p < len && s[p] != end_c && s[p] != '\n')
            p++;
          if (p < len && s[p] == end_c) {
            size_t he = p;
            rc = c_low_skip_hspace(s, p + 1, len, &p);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            if (p < len && s[p] == ')') {
              struct c_low_strbuf_t hsb;
              int fnd = 0;
              memset(&hsb, 0, sizeof(hsb));
              rc = c_low_sb_append_len(&hsb, s + hs, he - hs);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&hsb),
                                                         c_low_sb_free(&sb)));
              }
              rc = c_low_eval_has_include(ctx, hsb.data, is_q, &fnd);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, cdd_c_keep_err(c_low_sb_free(&hsb),
                                                         c_low_sb_free(&sb)));
              }
              rc = c_low_sb_free(&hsb);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              rc = c_low_sb_append(&sb, fnd ? "1" : "0");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              k = p + 1;
              continue;
            }
          }
        }
      }
    }

    rc = c_low_sb_append_len(&sb, s + k, 1);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    k++;
  }

  nlen = sb.len;
  rc = cdd_pool_string_safe(ctx->tree, sb.data, &pooled);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return replace_token_with_text(ctx->tree, tok, tok->kind, pooled, nlen);
}

/**
 * @brief Classifies `#if 0` (returns 0), `#if 1` (returns 1), or symbolic
 * `#if`/`#ifdef`/`#ifndef` (returns -1).
 *
 * @param[in] tok Preprocessor `#if` / `#ifdef` / `#ifndef` token.
 * @param[out] out_val Receives 0, 1, or -1.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_classify_const_pp_if(const cdd_token_t *tok,
                                                int *out_val) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t p = 0;
  int has_if = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_val = -1;
  if (tok->kind != CDD_TOKEN_PREPROC_IFDEF)
    return CDD_C_SUCCESS;
  rc = c_low_skip_hspace(s, 1, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_has_word_at(s, len, p, "if", &has_if);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!has_if)
    return CDD_C_SUCCESS;
  rc = c_low_skip_hspace(s, p + 2, len, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (p < len && (s[p] == '0' || s[p] == '1')) {
    char d = s[p];
    int is_cmt = 0;
    rc = c_low_skip_hspace(s, p + 1, len, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (p < len) {
      rc = c_low_starts_comment(s, p, len, &is_cmt);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (p == len || is_cmt) {
      *out_val = (d == '1') ? 1 : 0;
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_classify_const_pp_if`. */
#define c_low_classify_const_pp_if(tok, out_val)                               \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_classify_const_pp_if((tok), (out_val)))
#endif

/**
 * @brief Metadata for a top-level `#if ... #endif` block inside a macro call
 * argument list.
 */
struct c_low_pp_arg_blk_t {
  size_t pp_if;       /**< Token index of `#if` / `#ifdef` / `#ifndef` */
  size_t pp_end;      /**< Token index of matching `#endif` */
  size_t br_dirs[16]; /**< Directive token indices (`#if`..`#endif`) */
  size_t num_br;      /**< Number of branches before `#endif` */
  int saw_else;       /**< 1 if an explicit `#else` branch is present */
};

/**
 * @brief Appends a non-empty call slice `part` onto `sb`, inserting a single
 * space separator when needed between argument tokens.
 *
 * @param[in,out] sb Destination string buffer.
 * @param[in] part Null-terminated slice text to append.
 * @param[in,out] io_has_prev Non-zero if earlier tokens of this call were
 * emitted.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_append_call_part(struct c_low_strbuf_t *sb,
                                            const char *part,
                                            int *io_has_prev) {
  cdd_c_error_t rc;
  if (part[0] == '\0')
    return CDD_C_SUCCESS;
  if (*io_has_prev) {
    char prev_c = sb->data[sb->len - 1];
    if (prev_c != '(' && prev_c != '\n' && part[0] != ')' && part[0] != ',') {
      rc = c_low_sb_append(sb, " ");
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  *io_has_prev = 1;
  return c_low_sb_append(sb, part);
}

/**
 * @brief Recursively hoists one or more `#if ... [#elif ...] [#else ...]
 * #endif` blocks out of macro/function call `toks[call_s..call_rp]`, reusing
 * identical condition choices so repeated `#if COND` guards do not explode
 * combinatorially.
 *
 * @param[in,out] sb Destination buffer.
 * @param[in] toks Token array.
 * @param[in] call_s Index of macro/function identifier token.
 * @param[in] call_rp Index of closing `)` token.
 * @param[in] blks Collected top-level `#if` blocks inside
 * `(call_s+1..call_rp)`.
 * @param[in] num_blks Number of blocks in `blks`.
 * @param[in] blk_idx Current block index (`0..num_blks`).
 * @param[in,out] choices Active branch choice array (`0..num_blks-1`).
 * @param[in] dist_depth Number of distinct `#if` wrappers emitted on stack.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_emit_hoisted_call_rec(
    struct c_low_strbuf_t *sb, const cdd_token_t *toks, size_t call_s,
    size_t call_rp, const struct c_low_pp_arg_blk_t *blks, size_t num_blks,
    size_t blk_idx, size_t *choices, size_t dist_depth) {
  cdd_c_error_t rc;

  if (blk_idx == num_blks) {
    size_t b;
    int has_prev = 0;
    for (b = 0; b <= num_blks; b++) {
      size_t seg_s = (b == 0) ? call_s : (blks[b - 1].pp_end + 1);
      size_t seg_e = (b < num_blks) ? blks[b].pp_if : (call_rp + 1);
      char *seg = NULL;
      if (seg_e > seg_s) {
        rc = c_low_slice_text_dup(toks, seg_s, seg_e, &seg);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_append_call_part(sb, seg, &has_prev);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(seg);
          return rc;
        }
        C_CDD_FREE(seg);
      }
      if (b < num_blks && choices[b] < blks[b].num_br) {
        size_t ks = blks[b].br_dirs[choices[b]] + 1;
        size_t ke = blks[b].br_dirs[choices[b] + 1];
        if (ke > ks) {
          char *kseg = NULL;
          rc = c_low_slice_text_dup(toks, ks, ke, &kseg);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_append_call_part(sb, kseg, &has_prev);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(kseg);
            return rc;
          }
          C_CDD_FREE(kseg);
        }
      }
    }
    return c_low_sb_append(sb, "\n");
  }

  {
    const struct c_low_pp_arg_blk_t *cur = &blks[blk_idx];
    size_t pb;
    for (pb = 0; pb < blk_idx; pb++) {
      if (blks[pb].num_br == cur->num_br &&
          blks[pb].saw_else == cur->saw_else) {
        size_t bi;
        int same = 1;
        for (bi = 0; bi < cur->num_br; bi++) {
          const cdd_token_t *t1 = &toks[blks[pb].br_dirs[bi]];
          const cdd_token_t *t2 = &toks[cur->br_dirs[bi]];
          if (t1->length != t2->length ||
              memcmp(t1->start, t2->start, t1->length) != 0) {
            same = 0;
            break;
          }
        }
        if (same) {
          choices[blk_idx] = choices[pb];
          return c_low_emit_hoisted_call_rec(sb, toks, call_s, call_rp, blks,
                                             num_blks, blk_idx + 1, choices,
                                             dist_depth);
        }
      }
    }
    if (dist_depth >= 4) {
      choices[blk_idx] = 0;
      return c_low_emit_hoisted_call_rec(sb, toks, call_s, call_rp, blks,
                                         num_blks, blk_idx + 1, choices,
                                         dist_depth);
    }
    {
      size_t bi;
      const cdd_token_t *et = &toks[cur->pp_end];
      for (bi = 0; bi < cur->num_br; bi++) {
        const cdd_token_t *dt = &toks[cur->br_dirs[bi]];
        rc = c_low_sb_append_len(sb, (const char *)dt->start, dt->length);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_sb_append(sb, "\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
        choices[blk_idx] = bi;
        rc = c_low_emit_hoisted_call_rec(sb, toks, call_s, call_rp, blks,
                                         num_blks, blk_idx + 1, choices,
                                         dist_depth + 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (!cur->saw_else) {
        rc = c_low_sb_append(sb, "#else\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
        choices[blk_idx] = cur->num_br;
        rc = c_low_emit_hoisted_call_rec(sb, toks, call_s, call_rp, blks,
                                         num_blks, blk_idx + 1, choices,
                                         dist_depth + 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = c_low_sb_append_len(sb, (const char *)et->start, et->length);
      if (rc != CDD_C_SUCCESS)
        return rc;
      return c_low_sb_append(sb, "\n");
    }
  }
}

/**
 * @brief Checks if preprocessor slice `s[start..len)` contains a whole-word
 * `defined` operator outside string/character literals and comments.
 *
 * @param[in] s Directive character buffer.
 * @param[in] start Start offset of macro replacement body.
 * @param[in] len Total length of `s`.
 * @param[out] out_has Set to 1 if `defined` operator is present, else 0.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_body_has_defined_op(const char *s,
                                                          size_t start,
                                                          size_t len,
                                                          int *out_has) {
  size_t k = start;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has = 0;
  while (k < len) {
    int has_w = 0;
    if (s[k] == '"' || s[k] == '\'') {
      rc = c_low_scan_quoted(s, k, len, &k);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    if (k + 1 < len && s[k] == '/' && s[k + 1] == '*') {
      k += 2;
      while (k + 1 < len && !(s[k] == '*' && s[k + 1] == '/'))
        k++;
      k = (k + 1 < len) ? (k + 2) : len;
      continue;
    }
    if (k + 1 < len && s[k] == '/' && s[k + 1] == '/') {
      k += 2;
      while (k < len && s[k] != '\n')
        k++;
      continue;
    }
    rc = c_low_has_word_at(s, len, k, "defined", &has_w);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (has_w) {
      *out_has = 1;
      return CDD_C_SUCCESS;
    }
    k++;
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_body_has_defined_op`. */
#define c_low_body_has_defined_op(s, start, len, out_has)                      \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_body_has_defined_op((s), (start), (len), (out_has)))
#endif

/**
 * @brief Flattens a multi-line preprocessor expression `s[start..len)` into a
 * single-line trimmed expression on `sb` (collapsing `\\\r?\n` and comments).
 *
 * @param[in] s Directive character buffer.
 * @param[in] start Start offset of expression.
 * @param[in] len Total length of `s`.
 * @param[in,out] sb Destination string buffer.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_flatten_pp_expr(
    const char *s, size_t start, size_t len, struct c_low_strbuf_t *sb) {
  size_t k = 0;
  cdd_c_error_t rc;
  rc = c_low_skip_hspace(s, start, len, &k);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (k < len) {
    if (s[k] == '"' || s[k] == '\'') {
      size_t q_end = k;
      rc = c_low_scan_quoted(s, k, len, &q_end);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_sb_append_len(sb, s + k, q_end - k);
      if (rc != CDD_C_SUCCESS)
        return rc;
      k = q_end;
      continue;
    }
    if (s[k] == '\\' && k + 1 < len && (s[k + 1] == '\n' || s[k + 1] == '\r')) {
      k++;
      rc = c_low_sb_append(sb, " ");
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    if (k + 1 < len && s[k] == '/' && s[k + 1] == '*') {
      k += 2;
      while (k + 1 < len && !(s[k] == '*' && s[k + 1] == '/'))
        k++;
      k = (k + 1 < len) ? (k + 2) : len;
      rc = c_low_sb_append(sb, " ");
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    if (k + 1 < len && s[k] == '/' && s[k + 1] == '/') {
      k += 2;
      while (k < len && s[k] != '\n')
        k++;
      continue;
    }
    if (s[k] == '\r' || s[k] == '\n') {
      k++;
      continue;
    }
    rc = c_low_sb_append_len(sb, s + k, 1);
    if (rc != CDD_C_SUCCESS)
      return rc;
    k++;
  }
  while (sb->len > 0 && isspace((unsigned char)sb->data[sb->len - 1])) {
    sb->len--;
    sb->data[sb->len] = '\0';
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Cached function-like `#define` macro whose body produces `defined`.
 */
struct c_low_c5106_fn_def_t {
  char name[64];  /**< Function-like macro identifier */
  char param[64]; /**< Optional single parameter identifier (empty if 0-arg) */
  char body[256]; /**< Flattened single-line macro body */
};

/**
 * @brief Inline-expands recorded `defined`-producing function-like macros
 * inside `#if` / `#elif` directive token `tok` (`C5105`/`C5106` prevention).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] tok `#if` or `#elif` directive token.
 * @param[in] fn_defs Recorded `defined`-bearing function-like macros.
 * @param[in] num_fn_defs Active count in `fn_defs`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_expand_c5106_fn_in_if(
    cdd_cst_tree_t *tree, cdd_token_t *tok,
    const struct c_low_c5106_fn_def_t *fn_defs, size_t num_fn_defs) {
  const char *s = (const char *)tok->start;
  size_t len = tok->length;
  size_t k = 0;
  int changed = 0;
  struct c_low_strbuf_t sb;
  cdd_c_error_t rc;

  memset(&sb, 0, sizeof(sb));
  while (k < len) {
    size_t fi;
    int matched = 0;
    for (fi = 0; fi < num_fn_defs; fi++) {
      int has_nm = 0;
      rc = c_low_has_word_at(s, len, k, fn_defs[fi].name, &has_nm);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      if (has_nm) {
        size_t lp = 0;
        rc = c_low_skip_hspace(s, k + strlen(fn_defs[fi].name), len, &lp);
        if (rc != CDD_C_SUCCESS)
          goto fail;
        if (lp < len && s[lp] == '(') {
          size_t rp = lp + 1;
          int pd = 1;
          while (rp < len && pd > 0) {
            if (s[rp] == '(')
              pd++;
            else if (s[rp] == ')')
              pd--;
            if (pd > 0)
              rp++;
          }
          if (pd == 0) {
            const char *bd = fn_defs[fi].body;
            size_t blen = strlen(bd);
            size_t bk = 0;
            rc = c_low_sb_append(&sb, "(");
            if (rc != CDD_C_SUCCESS)
              goto fail;
            while (bk < blen) {
              int has_p = 0;
              if (fn_defs[fi].param[0] != '\0') {
                rc = c_low_has_word_at(bd, blen, bk, fn_defs[fi].param, &has_p);
                if (rc != CDD_C_SUCCESS)
                  goto fail;
              }
              if (has_p) {
                rc = c_low_sb_append(&sb, "(");
                if (rc != CDD_C_SUCCESS)
                  goto fail;
                rc = c_low_sb_append_len(&sb, s + lp + 1, rp - (lp + 1));
                if (rc != CDD_C_SUCCESS)
                  goto fail;
                rc = c_low_sb_append(&sb, ")");
                if (rc != CDD_C_SUCCESS)
                  goto fail;
                bk += strlen(fn_defs[fi].param);
              } else {
                rc = c_low_sb_append_len(&sb, bd + bk, 1);
                if (rc != CDD_C_SUCCESS)
                  goto fail;
                bk++;
              }
            }
            rc = c_low_sb_append(&sb, ")");
            if (rc != CDD_C_SUCCESS)
              goto fail;
            k = rp + 1;
            changed = 1;
            matched = 1;
            break;
          }
        }
      }
    }
    if (!matched) {
      rc = c_low_sb_append_len(&sb, s + k, 1);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      k++;
    }
  }
  if (changed) {
    const char *pooled = NULL;
    size_t nlen = sb.len;
    rc = cdd_pool_string_safe(tree, sb.data, &pooled);
    if (rc != CDD_C_SUCCESS)
      goto fail;
    rc = c_low_sb_free(&sb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return replace_token_with_text(tree, tok, tok->kind, pooled, nlen);
  }
  return c_low_sb_free(&sb);

fail: { return cdd_c_keep_err(rc, c_low_sb_free(&sb)); }
}

/*
 * @brief Sanitizes preprocessor directives on MSVC targets to eliminate
 * `C4067` and `C5106`/`C5105`.
 *
 * @param[in,out] tree Owning CST tree.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t
c_low_sanitize_msvc_preproc_c4067_c5106(cdd_cst_tree_t *tree) {
  struct c_low_c5106_fn_def_t fn_defs[8];
  size_t num_fn_defs = 0;
  size_t i;
  cdd_c_error_t rc;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    const char *s = (const char *)t->start;
    size_t len = t->length;

    if (len == 0)
      continue;

    if (t->kind == CDD_TOKEN_PREPROC_DEFINE) {
      size_t p = 0;
      size_t nm_s;
      size_t nm_e;
      rc = c_low_skip_hspace(s, 1, len, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_skip_hspace(s, p + 6, len, &nm_s);
      if (rc != CDD_C_SUCCESS)
        return rc;
      nm_e = nm_s;
      while (nm_e < len && C_LOW_IS_ID_CHAR(s[nm_e]))
        nm_e++;
      if (nm_e > nm_s && nm_e - nm_s < 64) {
        int has_def = 0;
        if (nm_e - nm_s == 15 && memcmp(s + nm_s, "GLOB_ALTDIRFUNC", 15) == 0 &&
            !(i >= 1 && tree->base_tokens->tokens[i - 1].kind ==
                            CDD_TOKEN_PREPROC_ENDIF)) {
          rc = c_low_prepend_tok(
              tree, t,
              "#ifdef GLOB_ALTDIRFUNC\n#undef GLOB_ALTDIRFUNC\n#endif\n");
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        rc = c_low_body_has_defined_op(s, nm_e, len, &has_def);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (has_def) {
          char nm[64];
          struct c_low_strbuf_t expr_sb;
          memcpy(nm, s + nm_s, nm_e - nm_s);
          nm[nm_e - nm_s] = '\0';
          memset(&expr_sb, 0, sizeof(expr_sb));
          if (s[nm_e] == '(') {
            size_t ps = 0;
            size_t pe;
            size_t rp = nm_e + 1;
            while (rp < len && s[rp] != ')')
              rp++;
            if (rp < len && num_fn_defs < 8) {
              rc = c_low_skip_hspace(s, nm_e + 1, rp, &ps);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&expr_sb));
              }
              pe = ps;
              while (pe < rp && C_LOW_IS_ID_CHAR(s[pe]))
                pe++;
              rc = c_low_flatten_pp_expr(s, rp + 1, len, &expr_sb);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&expr_sb));
              }
              if (expr_sb.len > 0 && expr_sb.len < 256 && pe - ps < 64) {
                size_t after_p = 0;
                rc = c_low_skip_hspace(s, pe, rp, &after_p);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&expr_sb));
                }
                if (after_p == rp) {
                  CDD_SNPRINTF(fn_defs[num_fn_defs].name,
                               sizeof(fn_defs[0].name), "%s", nm);
                  memcpy(fn_defs[num_fn_defs].param, s + ps, pe - ps);
                  fn_defs[num_fn_defs].param[pe - ps] = '\0';
                  CDD_SNPRINTF(fn_defs[num_fn_defs].body,
                               sizeof(fn_defs[0].body), "%s", expr_sb.data);
                  num_fn_defs++;
                }
              }
            }
            rc = c_low_sb_free(&expr_sb);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            struct c_low_strbuf_t out_sb;
            const char *pooled = NULL;
            size_t olen;
            rc = c_low_flatten_pp_expr(s, nm_e, len, &expr_sb);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&expr_sb));
            }
            memset(&out_sb, 0, sizeof(out_sb));
            rc = c_low_sb_append_n(&out_sb, 7, "#if (", expr_sb.data,
                                   ")\n#define ", nm, " 1\n#else\n#define ", nm,
                                   " 0\n#endif");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc,
                                    cdd_c_keep_err(c_low_sb_free(&out_sb),
                                                   c_low_sb_free(&expr_sb)));
            }
            olen = out_sb.len;
            rc = cdd_pool_string_safe(tree, out_sb.data, &pooled);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc,
                                    cdd_c_keep_err(c_low_sb_free(&out_sb),
                                                   c_low_sb_free(&expr_sb)));
            }
            rc = c_low_sb_free(&out_sb);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&expr_sb));
            }
            rc = replace_token_with_text(tree, t, CDD_TOKEN_PREPROC_IFDEF,
                                         pooled, olen);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&expr_sb));
            }
            rc = c_low_sb_free(&expr_sb);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
      continue;
    }

    if (t->kind == CDD_TOKEN_PREPROC_ELSE ||
        t->kind == CDD_TOKEN_PREPROC_ENDIF) {
      int is_else = (t->kind == CDD_TOKEN_PREPROC_ELSE);
      size_t kw_p = 0;
      size_t p = 0;
      size_t trim_e = len;
      while (trim_e > 1 && isspace((unsigned char)s[trim_e - 1])) {
        trim_e--;
      }
      rc = c_low_skip_hspace(s, 1, trim_e, &kw_p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_skip_hspace(s, kw_p + (is_else ? 4 : 5), trim_e, &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (p < trim_e) {
        int is_cmt = 0;
        rc = c_low_starts_comment(s, p, trim_e, &is_cmt);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_cmt) {
          struct c_low_strbuf_t sb;
          const char *pooled = NULL;
          size_t ck;
          size_t olen;
          memset(&sb, 0, sizeof(sb));
          rc = c_low_sb_append(&sb, is_else ? "#else /* " : "#endif /* ");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          for (ck = p; ck < trim_e; ck++) {
            char ch = (s[ck] == '*' && ck + 1 < trim_e && s[ck + 1] == '/')
                          ? ' '
                          : s[ck];
            rc = c_low_sb_append_len(&sb, &ch, 1);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
          }
          rc = c_low_sb_append(&sb, " */");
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
      }
      continue;
    }

    if (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
        t->kind == CDD_TOKEN_PREPROC_IFNDEF ||
        t->kind == CDD_TOKEN_PREPROC_ELIF) {
      size_t kw_p = 0;
      size_t trim_e;
      int is_ifdef = 0;
      int is_ifndef = 0;
      if (num_fn_defs > 0) {
        rc = c_low_expand_c5106_fn_in_if(tree, t, fn_defs, num_fn_defs);
        if (rc != CDD_C_SUCCESS)
          return rc;
        s = (const char *)t->start;
        len = t->length;
      }
      trim_e = len;
      while (trim_e > 1 && isspace((unsigned char)s[trim_e - 1])) {
        trim_e--;
      }
      rc = c_low_skip_hspace(s, 1, trim_e, &kw_p);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_has_word_at(s, trim_e, kw_p, "ifdef", &is_ifdef);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_ifdef) {
        rc = c_low_has_word_at(s, trim_e, kw_p, "ifndef", &is_ifndef);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (is_ifdef || is_ifndef) {
        size_t arg_p = 0;
        rc = c_low_skip_hspace(s, kw_p + (is_ifndef ? 6 : 5), trim_e, &arg_p);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (arg_p < trim_e) {
          if (s[arg_p] == '0' || s[arg_p] == '1') {
            size_t after_d = 0;
            int is_cmt = 0;
            rc = c_low_skip_hspace(s, arg_p + 1, trim_e, &after_d);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (after_d < trim_e) {
              rc = c_low_starts_comment(s, after_d, trim_e, &is_cmt);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (after_d == trim_e || is_cmt) {
              int val = ((s[arg_p] == '1') != is_ifndef);
              rc = replace_token_with_text(tree, t, CDD_TOKEN_PREPROC_IFDEF,
                                           val ? "#if 1" : "#if 0", 5);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          } else if (s[arg_p] == '(') {
            struct c_low_strbuf_t sb;
            const char *pooled = NULL;
            size_t olen;
            memset(&sb, 0, sizeof(sb));
            rc = c_low_sb_append(&sb,
                                 is_ifndef ? "#if !defined" : "#if defined");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            rc = c_low_sb_append_len(&sb, s + arg_p, trim_e - arg_p);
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
            rc = replace_token_with_text(tree, t, CDD_TOKEN_PREPROC_IFDEF,
                                         pooled, olen);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (C_LOW_IS_ID_START(s[arg_p])) {
            size_t id_e = arg_p + 1;
            size_t rest_p = 0;
            while (id_e < trim_e && C_LOW_IS_ID_CHAR(s[id_e]))
              id_e++;
            rc = c_low_skip_hspace(s, id_e, trim_e, &rest_p);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (rest_p < trim_e) {
              int is_cmt = 0;
              rc = c_low_starts_comment(s, rest_p, trim_e, &is_cmt);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (!is_cmt) {
                struct c_low_strbuf_t sb;
                const char *pooled = NULL;
                size_t olen;
                memset(&sb, 0, sizeof(sb));
                rc = c_low_sb_append(&sb, is_ifndef ? "#if !defined("
                                                    : "#if defined(");
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                rc = c_low_sb_append_len(&sb, s + arg_p, id_e - arg_p);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                rc = c_low_sb_append(&sb, ") ");
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
                }
                rc = c_low_sb_append_len(&sb, s + rest_p, trim_e - rest_p);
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
                rc = replace_token_with_text(tree, t, CDD_TOKEN_PREPROC_IFDEF,
                                             pooled, olen);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
          }
        }
      } else if (trim_e > kw_p + 2 && s[trim_e - 1] == ';') {
        const char *pooled = NULL;
        rc = cdd_pool_string_safe_len(tree, s, trim_e - 1, &pooled);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, t, t->kind, pooled, trim_e - 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Performs early CST hygiene:
 * - Sanitizes invalid non-UTF-8 bytes in comments (MSVC C4828)
 * - Evaluates `__has_include` on OpenWatcom / C89 (OpenWatcom E1195)
 * - Evaluates `#if 0`/`#if 1` or hoists `#if ... #endif` out of macro argument
 *   lists (MSVC C5101)
 * - Restores `_cdd_anon_N` tags on targets supporting native anonymous
 *   structs/unions (`iso-c99`, `modern`, `legacy`, `watcom`)
 * - Normalizes C23 empty `{}` / `(T){ char _pad; }` compound literals and
 *   initializers to `{ 0 }`
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t
c_lower_hygiene_and_preproc(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  int eval_hi =
      (ctx->config &&
       (ctx->config->target_profile == CDD_TARGET_PROFILE_WATCOM ||
        ctx->config->target_profile == CDD_TARGET_PROFILE_ISO_C89 ||
        (ctx->config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY &&
         ctx->config->msvc_ver > 0 && ctx->config->msvc_ver < 1911)));
  int native_anon =
      (!ctx->config ||
       (ctx->config->target_profile != CDD_TARGET_PROFILE_ISO_C89 &&
        ctx->config->target_profile != CDD_TARGET_PROFILE_MSVC_LEGACY &&
        !(ctx->config->target_profile == CDD_TARGET_PROFILE_DEFAULT &&
          ctx->config->target_c89)));
  int brace_d = 0;
  int agg_stack[32];
  int init_stack[32];
  int saw_eq_at_top = 0;
  cdd_c_error_t rc;

  memset(agg_stack, 0, sizeof(agg_stack));
  memset(init_stack, 0, sizeof(init_stack));

  /* 1. Sanitize invalid UTF-8 bytes in comment trivia across the tree */
  rc = c_low_sanitize_node_utf8(tree, tree->root);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    int is_pp = 0;
    int is_t_id = 0;
    if (t->length == 0)
      continue;

    rc = c_low_is_pp_tok(t, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp) {
      rc = c_low_sanitize_pp_comment_utf8(tree, t);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (eval_hi && (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
                      t->kind == CDD_TOKEN_PREPROC_IFNDEF ||
                      t->kind == CDD_TOKEN_PREPROC_ELIF)) {
        rc = c_low_rewrite_has_include_tok(ctx, t);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      continue;
    }

    if (brace_d == 0) {
      if (t->kind == CDD_TOKEN_ASSIGN)
        saw_eq_at_top = 1;
      else if (t->kind == CDD_TOKEN_SEMICOLON)
        saw_eq_at_top = 0;
    }

    if (t->kind == CDD_TOKEN_LBRACE) {
      /* Empty initializer `= {}`, nested `{ {} }`, or `(Type){}` -> `{ 0 }` */
      int is_init = (brace_d > 0 && init_stack[(brace_d - 1) & 31]);
      size_t pk = 0;
      rc = c_low_prev_nz(tree->base_tokens->tokens, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (pk > 0 &&
          tree->base_tokens->tokens[pk - 1].kind == CDD_TOKEN_LPAREN) {
        is_init = 0;
      } else if (!is_init && pk > 0) {
        enum cdd_token_kind_t pkk = tree->base_tokens->tokens[pk - 1].kind;
        if (pkk == CDD_TOKEN_ASSIGN) {
          is_init = 1;
        } else if (pkk == CDD_TOKEN_RPAREN && (brace_d > 0 || saw_eq_at_top)) {
          size_t lp_k = pk - 1;
          int pd_c = 1;
          size_t b_lp = 0;
          int is_ctrl_p = 0;
          int btk_id = 0;
          const cdd_token_t *btk;
          while (pd_c > 0 && lp_k > 0) {
            lp_k--;
            if (tree->base_tokens->tokens[lp_k].kind == CDD_TOKEN_RPAREN)
              pd_c++;
            else if (tree->base_tokens->tokens[lp_k].kind == CDD_TOKEN_LPAREN)
              pd_c--;
          }
          if (pd_c == 0 && lp_k + 1 < pk - 1) {
            rc = c_low_prev_nz(tree->base_tokens->tokens, lp_k, &b_lp);
            if (rc != CDD_C_SUCCESS)
              return rc;
            btk = &tree->base_tokens->tokens[b_lp - 1];
            rc = c_low_is_ident_tok(btk, &btk_id);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (btk->kind == CDD_TOKEN_KEYWORD_IF) {
              is_ctrl_p = 1;
            } else if (btk_id) {
              int is_sz = 0;
              rc = c_low_tok_eq(btk, "sizeof", &is_sz);
              if (rc != CDD_C_SUCCESS)
                return rc;
              is_ctrl_p = !is_sz;
            }
            if (!is_ctrl_p)
              is_init = 1;
          }
        }
      }
      init_stack[brace_d & 31] = is_init;
      if (is_init) {
        size_t nj = 0;
        rc = c_low_next_nz(tree->base_tokens->tokens, i + 1,
                           tree->base_tokens->size, &nj);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (nj < tree->base_tokens->size &&
            tree->base_tokens->tokens[nj].kind == CDD_TOKEN_RBRACE) {
          rc = replace_token_with_text(tree, &tree->base_tokens->tokens[nj],
                                       CDD_TOKEN_RBRACE, " 0 }", 4);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      {
        int is_agg = (brace_d > 0 && agg_stack[(brace_d - 1) & 31]);
        if (!is_agg) {
          rc = c_low_lbrace_is_agg(tree->base_tokens->tokens, i, 0, NULL,
                                   &is_agg);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        agg_stack[brace_d & 31] = is_agg;
      }
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      /* Restore mandatory `;` after an inner anonymous `struct`/`union` body if
         the parser record-block semicolon deduplicator zeroed its length */
      if (brace_d > 0 && agg_stack[(brace_d - 1) & 31] &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_SEMICOLON &&
          tree->base_tokens->tokens[i + 1].length == 0) {
        rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 1],
                                     CDD_TOKEN_SEMICOLON, ";", 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      continue;
    }

    /* Restore `union _cdd_anon_N { ... };` -> `union { ... };` on targets that
       natively support anonymous structs/unions */
    if (native_anon && brace_d > 0 && agg_stack[(brace_d - 1) & 31]) {
      int is_su = (t->kind == CDD_TOKEN_KEYWORD_STRUCT);
      int is_ca = 0;
      if (!is_su) {
        rc = c_low_tok_eq(t, "union", &is_su);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (is_su && i + 3 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_IDENTIFIER) {
        rc = c_low_tok_starts_with(&tree->base_tokens->tokens[i + 1],
                                   "_cdd_anon_", &is_ca);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (is_ca && tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_LBRACE) {
        size_t rb = 0;
        rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, i + 2,
                                        tree->base_tokens->size, &rb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (tree->base_tokens->tokens[rb + 1].kind == CDD_TOKEN_SEMICOLON) {
          rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 1],
                                       CDD_TOKEN_OTHER, "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }

    /* Empty compound literal `(Type){}` or `(Type){ char _pad; }` -> `{ 0 }` */
    if (t->kind == CDD_TOKEN_LPAREN && i + 3 < tree->base_tokens->size) {
      size_t rp = 0;
      rc = c_low_find_matching_delim(tree->base_tokens->tokens, i,
                                     tree->base_tokens->size, &rp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rp > i + 1 && rp + 2 < tree->base_tokens->size &&
          tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_LBRACE) {
        size_t lb = rp + 1;
        int is_empty_cl =
            (tree->base_tokens->tokens[lb + 1].kind == CDD_TOKEN_RBRACE);
        int is_pad_cl = 0;
        size_t pad_end = lb + 1;
        if (!is_empty_cl && lb + 4 < tree->base_tokens->size &&
            tree->base_tokens->tokens[lb + 4].kind == CDD_TOKEN_RBRACE) {
          char pbuf[32];
          rc = c_low_slice_text(tree->base_tokens->tokens, lb, lb + 5, pbuf,
                                sizeof(pbuf));
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (strstr(pbuf, "_pad") != NULL) {
            is_pad_cl = 1;
            pad_end = lb + 4;
          }
        }
        if (is_empty_cl || is_pad_cl) {
          char eval_ty[128];
          int is_tn = 0;
          rc = cdd_cst_eval_tokens_type(
              ctx->sem_env, ctx->sem_env->global_scope,
              &tree->base_tokens->tokens[i + 1], rp - (i + 1),
              CDD_CST_TYPE_MODE_EXACT, eval_ty, sizeof(eval_ty), &is_tn);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_tn && strcmp(eval_ty, "void") != 0) {
            rc = c_low_replace_span(tree, lb, pad_end, "{ 0 }");
            if (rc != CDD_C_SUCCESS)
              return rc;
            tree->base_tokens->tokens[lb].kind = CDD_TOKEN_LBRACE;
            if (pad_end == lb + 1) {
              rc = replace_token_with_text(tree, &tree->base_tokens->tokens[lb],
                                           CDD_TOKEN_LBRACE, "{", 1);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = replace_token_with_text(tree,
                                           &tree->base_tokens->tokens[lb + 1],
                                           CDD_TOKEN_RBRACE, " 0 }", 4);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
    }

    /* 5c: `#if` / `#ifdef` / `#else` / `#endif` inside macro call arg list */
    rc = c_low_is_ident_tok(t, &is_t_id);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_t_id && i + 4 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      static const char *const k_noncall_kw[] = {
          "for", "while", "switch", "sizeof", "__attribute__", "__declspec"};
      int is_fn_decl = 0;
      size_t lp = i + 1;
      size_t rp = lp + 1;
      int pd = 1;
      int has_brace_in = 0;
      int has_pp_in = 0;
      size_t nki;
      for (nki = 0; nki < sizeof(k_noncall_kw) / sizeof(k_noncall_kw[0]);
           nki++) {
        int eq_kw = 0;
        rc = c_low_tok_eq(t, k_noncall_kw[nki], &eq_kw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (eq_kw) {
          is_fn_decl = 1;
          break;
        }
      }

      if (!is_fn_decl && brace_d == 0 && i > 0) {
        const cdd_token_t *pt = &tree->base_tokens->tokens[i - 1];
        int pt_id = 0;
        if (pt->kind != CDD_TOKEN_KEYWORD_INT && pt->kind != CDD_TOKEN_STAR) {
          rc = c_low_is_ident_tok(pt, &pt_id);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (pt->kind == CDD_TOKEN_KEYWORD_INT || pt->kind == CDD_TOKEN_STAR ||
            pt_id) {
          is_fn_decl = 1;
        }
      }
      while (!is_fn_decl && rp < tree->base_tokens->size) {
        const cdd_token_t *rt = &tree->base_tokens->tokens[rp];
        if (rt->kind == CDD_TOKEN_LPAREN)
          pd++;
        else if (rt->kind == CDD_TOKEN_RPAREN) {
          pd--;
          if (pd == 0)
            break;
        } else if (rt->kind == CDD_TOKEN_LBRACE ||
                   rt->kind == CDD_TOKEN_RBRACE) {
          has_brace_in = 1;
        } else if (rt->kind == CDD_TOKEN_PREPROC_IFDEF ||
                   rt->kind == CDD_TOKEN_PREPROC_IFNDEF) {
          has_pp_in = 1;
        }
        rp++;
      }
      if (!is_fn_decl && !has_brace_in && has_pp_in &&
          rp < tree->base_tokens->size &&
          !(rp + 1 < tree->base_tokens->size &&
            tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_LBRACE)) {
        /* First evaluate any constant `#if 0` / `#if 1` blocks inside args */
        size_t ak = lp + 1;
        while (ak < rp) {
          cdd_token_t *at = &tree->base_tokens->tokens[ak];
          if (at->kind == CDD_TOKEN_PREPROC_IFDEF ||
              at->kind == CDD_TOKEN_PREPROC_IFNDEF) {
            int cval = -1;
            size_t bk = ak + 1;
            int ppd = 1;
            size_t el_idx = 0;
            size_t has_elif = 0;
            size_t end_idx = 0;
            rc = c_low_classify_const_pp_if(at, &cval);
            if (rc != CDD_C_SUCCESS)
              return rc;
            while (bk < rp) {
              enum cdd_token_kind_t bkind = tree->base_tokens->tokens[bk].kind;
              if (bkind == CDD_TOKEN_PREPROC_IFDEF ||
                  bkind == CDD_TOKEN_PREPROC_IFNDEF)
                ppd++;
              else if (bkind == CDD_TOKEN_PREPROC_ELIF) {
                if (ppd == 1)
                  has_elif = 1;
              } else if (bkind == CDD_TOKEN_PREPROC_ELSE) {
                if (ppd == 1)
                  el_idx = bk;
              } else if (bkind == CDD_TOKEN_PREPROC_ENDIF) {
                ppd--;
                if (ppd == 0) {
                  end_idx = bk;
                  break;
                }
              }
              bk++;
            }
            if (end_idx > ak && !has_elif && (cval == 0 || cval == 1)) {
              size_t wk;
              if (cval == 0) {
                size_t wipe_to = el_idx ? el_idx : end_idx;
                for (wk = ak; wk <= wipe_to; wk++) {
                  rc = replace_token_with_text(tree,
                                               &tree->base_tokens->tokens[wk],
                                               CDD_TOKEN_OTHER, "", 0);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
                if (el_idx) {
                  rc = replace_token_with_text(
                      tree, &tree->base_tokens->tokens[end_idx],
                      CDD_TOKEN_OTHER, "", 0);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
              } else {
                rc = replace_token_with_text(tree,
                                             &tree->base_tokens->tokens[ak],
                                             CDD_TOKEN_OTHER, "", 0);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                for (wk = el_idx ? el_idx : end_idx; wk <= end_idx; wk++) {
                  rc = replace_token_with_text(tree,
                                               &tree->base_tokens->tokens[wk],
                                               CDD_TOKEN_OTHER, "", 0);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
              }
              ak = end_idx + 1;
              continue;
            }
          }
          ak++;
        }

        /* Hoist remaining symbolic `#if ... [#elif ...] [#else ...] #endif` */
        {
          struct c_low_pp_arg_blk_t blks[8];
          size_t choices[8];
          size_t num_blks = 0;
          int ppd = 0;
          memset(blks, 0, sizeof(blks));
          memset(choices, 0, sizeof(choices));
          for (ak = lp + 1; ak < rp; ak++) {
            const cdd_token_t *at = &tree->base_tokens->tokens[ak];
            if (at->length == 0)
              continue;
            if (at->kind == CDD_TOKEN_PREPROC_IFDEF ||
                at->kind == CDD_TOKEN_PREPROC_IFNDEF) {
              if (ppd == 0 && num_blks < 8) {
                blks[num_blks].pp_if = ak;
                blks[num_blks].br_dirs[0] = ak;
                blks[num_blks].num_br = 1;
              }
              ppd++;
            } else if (at->kind == CDD_TOKEN_PREPROC_ELIF) {
              if (ppd == 1 && num_blks < 8 && blks[num_blks].num_br < 15) {
                blks[num_blks].br_dirs[blks[num_blks].num_br++] = ak;
              }
            } else if (at->kind == CDD_TOKEN_PREPROC_ELSE) {
              if (ppd == 1 && num_blks < 8 && blks[num_blks].num_br < 15) {
                blks[num_blks].br_dirs[blks[num_blks].num_br++] = ak;
                blks[num_blks].saw_else = 1;
              }
            } else if (at->kind == CDD_TOKEN_PREPROC_ENDIF && ppd > 0) {
              ppd--;
              if (ppd == 0 && num_blks < 8) {
                blks[num_blks].pp_end = ak;
                blks[num_blks].br_dirs[blks[num_blks].num_br] = ak;
                num_blks++;
              }
            }
          }
          if (num_blks > 0) {
            struct c_low_strbuf_t hsb;
            memset(&hsb, 0, sizeof(hsb));
            rc = c_low_sb_append(&hsb, "\n");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&hsb));
            }
            rc = c_low_emit_hoisted_call_rec(&hsb, tree->base_tokens->tokens, i,
                                             rp, blks, num_blks, 0, choices, 0);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&hsb));
            }
            rc = c_low_replace_span(tree, i, rp, hsb.data);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&hsb));
            }
            rc = c_low_sb_free(&hsb);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = rp;
            continue;
          }
        }
      }
    }
  }
  if (ctx->is_msvc || (ctx->config && (ctx->config->with_auto_win_msvc &
                                       CDD_AWM_FLAG_ACTIVE) != 0)) {
    return c_low_sanitize_msvc_preproc_c4067_c5106(tree);
  }
  return CDD_C_SUCCESS;
}
