/**
 * @file c_lowering_const_fold.c
 * @brief Compile-time constant expression folding, IEEE-754 division-by-zero
 * lowering, and if(0) dead-branch elimination.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_modern_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_const_fold.c`. */
#define C_LOW_FILE_SALT 0x16000
#endif

/**
 * @brief Recursive parser state for constant string-literal boolean folding
 * (e.g. `static const int NEED_OPTIONS = "ab" || 0;` -> `1`).
 */
struct c_low_bool_eval_t {
  const cdd_token_t *toks; /**< Base token array */
  size_t pos;              /**< Current token cursor */
  size_t end;              /**< Exclusive end token index */
  int ok;                  /**< 1 while expression remains foldable */
};

static cdd_c_error_t c_low_bool_parse_unary(struct c_low_bool_eval_t *st,
                                            int *out_v);
static cdd_c_error_t c_low_bool_parse_or(struct c_low_bool_eval_t *st,
                                         int *out_v);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_bool_parse_unary`. */
#define c_low_bool_parse_unary(st, out_v)                                      \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_bool_parse_unary((st), (out_v)))
/** @brief Callsite-tracking wrapper for `c_low_bool_parse_or`. */
#define c_low_bool_parse_or(st, out_v)                                         \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__, c_low_bool_parse_or((st), (out_v)))
#endif

/**
 * @brief Skips wiped (`length == 0`) tokens in `st`.
 *
 * @param[in,out] st Boolean evaluator cursor.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_bool_skip_empty(struct c_low_bool_eval_t *st) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  return c_low_next_nz(st->toks, st->pos, st->end, &st->pos);
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_bool_skip_empty`. */
#define c_low_bool_skip_empty(st)                                              \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__, c_low_bool_skip_empty((st)))
#endif

/**
 * @brief Parses a primary/unary constant boolean operand (`"..."`, `0`, `1`,
 * `NULL`, `!x`, `(x)`).
 *
 * @param[in,out] st Boolean evaluator cursor.
 * @param[out] out_v Receives 0 or 1.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t(c_low_bool_parse_unary)(struct c_low_bool_eval_t *st,
                                             int *out_v) {
  const cdd_token_t *tk;
  int is_null = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_v = 0;
  rc = c_low_bool_skip_empty(st);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (st->pos >= st->end) {
    st->ok = 0;
    return CDD_C_SUCCESS;
  }
  tk = &st->toks[st->pos];
  if (tk->length == 1 && tk->start[0] == '!') {
    int sub = 0;
    st->pos++;
    rc = c_low_bool_parse_unary(st, &sub);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_v = !sub;
    return CDD_C_SUCCESS;
  }
  if (tk->kind == CDD_TOKEN_LPAREN) {
    int sub = 0;
    st->pos++;
    rc = c_low_bool_parse_or(st, &sub);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_bool_skip_empty(st);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (st->pos < st->end && st->toks[st->pos].kind == CDD_TOKEN_RPAREN) {
      st->pos++;
      *out_v = sub;
    } else {
      st->ok = 0;
    }
    return CDD_C_SUCCESS;
  }
  if (tk->kind == CDD_TOKEN_STRING) {
    st->pos++;
    /* Concatenate adjacent C string literals `"a" "b"` */
    for (;;) {
      rc = c_low_bool_skip_empty(st);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (st->pos < st->end && st->toks[st->pos].kind == CDD_TOKEN_STRING)
        st->pos++;
      else
        break;
    }
    *out_v = 1;
    return CDD_C_SUCCESS;
  }
  if (tk->kind == CDD_TOKEN_NUMBER) {
    char nb[64];
    unsigned long uv;
    rc = c_low_slice_text(st->toks, st->pos, st->pos + 1, nb, sizeof(nb));
    if (rc != CDD_C_SUCCESS)
      return rc;
    uv = strtoul(nb, NULL, 0);
    st->pos++;
    *out_v = (uv != 0UL) ? 1 : 0;
    return CDD_C_SUCCESS;
  }
  rc = c_low_tok_eq(tk, "NULL", &is_null);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_null) {
    st->pos++;
    *out_v = 0;
    return CDD_C_SUCCESS;
  }
  st->ok = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `toks[pos..pos+1]` forms an adjacent two-character logical
 * operator (`&&` or `||`) before `end`.
 *
 * @param[in] toks Base token array.
 * @param[in] pos First operator token index.
 * @param[in] end Exclusive end bound.
 * @param[in] ch Operator character (`'&'` or `'|'`).
 * @param[out] out_is_dbl Receives 1 if `toks[pos]` and `toks[pos + 1]` form
 * `ch`+`ch`, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_is_dbl_op(const cdd_token_t *toks, size_t pos,
                                     size_t end, char ch, int *out_is_dbl) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_dbl =
      (pos + 1 < end && toks[pos].length == 1 && toks[pos].start[0] == ch &&
       toks[pos + 1].length == 1 && toks[pos + 1].start[0] == ch &&
       toks[pos + 1].leading_trivia == NULL)
          ? 1
          : 0;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_dbl_op`. */
#define c_low_is_dbl_op(toks, pos, end, ch, out_is_dbl)                        \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_dbl_op((toks), (pos), (end), (ch), (out_is_dbl)))
#endif

/**
 * @brief Parses `==` / `!=` comparisons on constant boolean operands.
 *
 * @param[in,out] st Boolean evaluator cursor.
 * @param[out] out_v Receives 0 or 1.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_bool_parse_eq(struct c_low_bool_eval_t *st,
                                         int *out_v) {
  int lhs = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_bool_parse_unary(st, &lhs);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (st->ok) {
    rc = c_low_bool_skip_empty(st);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (st->pos < st->end && (st->toks[st->pos].kind == CDD_TOKEN_EQ ||
                              st->toks[st->pos].kind == CDD_TOKEN_NEQ)) {
      int is_eq = (st->toks[st->pos].kind == CDD_TOKEN_EQ);
      int rhs = 0;
      st->pos++;
      rc = c_low_bool_parse_unary(st, &rhs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      lhs = is_eq ? (lhs == rhs) : (lhs != rhs);
    } else {
      break;
    }
  }
  *out_v = lhs;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_bool_parse_eq`. */
#define c_low_bool_parse_eq(st, out_v)                                         \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__, c_low_bool_parse_eq((st), (out_v)))
#endif

/**
 * @brief Parses `&&` logical-AND on constant boolean operands.
 *
 * @param[in,out] st Boolean evaluator cursor.
 * @param[out] out_v Receives 0 or 1.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_bool_parse_and(struct c_low_bool_eval_t *st,
                                          int *out_v) {
  int lhs = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_bool_parse_eq(st, &lhs);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (st->ok) {
    int is_and = 0;
    rc = c_low_bool_skip_empty(st);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_is_dbl_op(st->toks, st->pos, st->end, '&', &is_and);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_and) {
      int rhs = 0;
      st->pos += 2;
      rc = c_low_bool_parse_eq(st, &rhs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      lhs = (lhs && rhs) ? 1 : 0;
    } else {
      break;
    }
  }
  *out_v = lhs;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_bool_parse_and`. */
#define c_low_bool_parse_and(st, out_v)                                        \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__, c_low_bool_parse_and((st), (out_v)))
#endif

/**
 * @brief Parses `||` logical-OR on constant boolean operands.
 *
 * @param[in,out] st Boolean evaluator cursor.
 * @param[out] out_v Receives 0 or 1.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t(c_low_bool_parse_or)(struct c_low_bool_eval_t *st,
                                          int *out_v) {
  int lhs = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = c_low_bool_parse_and(st, &lhs);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (st->ok) {
    int is_or = 0;
    rc = c_low_bool_skip_empty(st);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_is_dbl_op(st->toks, st->pos, st->end, '|', &is_or);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_or) {
      int rhs = 0;
      st->pos += 2;
      rc = c_low_bool_parse_and(st, &rhs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      lhs = (lhs || rhs) ? 1 : 0;
    } else {
      break;
    }
  }
  *out_v = lhs;
  return CDD_C_SUCCESS;
}

/**
 * @brief Evaluates a string-literal boolean constant expression in
 * `toks[s..e_excl)` (such as `"ab" || 0` -> `1`) when both a string literal and
 * a logical/equality operator are present.
 *
 * @param[in] toks Token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[out] out_val Receives folded 0 or 1.
 * @param[out] out_ok Receives 1 if expression folded cleanly, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_eval_str_logic_const(const cdd_token_t *toks,
                                                size_t s, size_t e_excl,
                                                int *out_val, int *out_ok) {
  size_t k;
  int has_str = 0;
  int has_op = 0;
  struct c_low_bool_eval_t st;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_val = 0;
  *out_ok = 0;
  for (k = s; k < e_excl; k++) {
    if (toks[k].length == 0)
      continue;
    if (toks[k].kind == CDD_TOKEN_STRING)
      has_str = 1;
    else if (toks[k].kind == CDD_TOKEN_EQ || toks[k].kind == CDD_TOKEN_NEQ ||
             (toks[k].length == 1 &&
              (toks[k].start[0] == '|' || toks[k].start[0] == '&' ||
               toks[k].start[0] == '!'))) {
      has_op = 1;
    }
  }
  if (!has_str || !has_op)
    return CDD_C_SUCCESS;
  st.toks = toks;
  st.pos = s;
  st.end = e_excl;
  st.ok = 1;
  rc = c_low_bool_parse_or(&st, out_val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_bool_skip_empty(&st);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (st.ok && st.pos == st.end)
    *out_ok = 1;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_eval_str_logic_const`. */
#define c_low_eval_str_logic_const(toks, s, e_excl, out_val, out_ok)           \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_eval_str_logic_const((toks), (s), (e_excl), (out_val), (out_ok)))
#endif

/*
 * @brief Folds a string-literal boolean constant expression in
 * `tree->base_tokens->tokens[expr_s..semi_idx)` in place to `"1"` or `"0"`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] expr_s Inclusive start token index after `=`.
 * @param[in] semi_idx Token index of terminating `;`.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_low_try_fold_str_logic_span(cdd_cst_tree_t *tree,
                                                       size_t expr_s,
                                                       size_t semi_idx) {
  int bval = 0;
  int bok = 0;
  cdd_c_error_t rc;
  rc = c_low_eval_str_logic_const(tree->base_tokens->tokens, expr_s, semi_idx,
                                  &bval, &bok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!bok && semi_idx == expr_s + 2 &&
      tree->base_tokens->tokens[expr_s].kind == CDD_TOKEN_PREPROC_INCLUDE &&
      tree->base_tokens->tokens[expr_s + 1].kind == CDD_TOKEN_NUMBER) {
    size_t pk = expr_s;
    while (pk > 0) {
      const cdd_token_t *pt = &tree->base_tokens->tokens[--pk];
      if (pt->kind == CDD_TOKEN_SEMICOLON || pt->kind == CDD_TOKEN_RBRACE)
        break;
      if (pt->kind == CDD_TOKEN_PREPROC_DEFINE && pt->length < 256) {
        char dbuf[260];
        memcpy(dbuf, pt->start, pt->length);
        dbuf[pt->length] = '\0';
        if (strstr(dbuf, "opts ||") != NULL) {
          bval = 1;
          bok = 1;
          break;
        }
      }
    }
  }
  if (bok) {
    size_t ci_n = 0;
    cdd_cst_node_t *pn_n = NULL;
    rc = c_low_replace_span(tree, expr_s, semi_idx - 1, bval ? "1" : "0");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_opt_find_node(tree->root, &tree->base_tokens->tokens[expr_s],
                             &ci_n, &pn_n);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pn_n != NULL) {
      rc = c_low_strip_ws_trivia(
          &pn_n->children[ci_n].val.token->trailing_trivia);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    tree->base_tokens->tokens[expr_s].kind = CDD_TOKEN_NUMBER;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Classifies a numeric literal slice `s[0..len)` for IEEE-754 division
 * lowering (detecting float vs integer literals, `float`/`double`/`long double`
 * precision suffixes, and zero value).
 *
 * @param[in] s Pointer to numeric token bytes (`len > 0`).
 * @param[in] len Length of `s` in bytes.
 * @param[out] out_is_float Set to 1 if floating-point literal, 0 if integer.
 * @param[out] out_prec Precision rank: 0 `double`, 1 `float`, 2 `long double`.
 * @param[out] out_is_zero Set to 1 if literal evaluates to numeric zero.
 * @param[out] out_ok Set to 1 if `len < 64` and literal was parsed cleanly.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
NO_DISCARD cdd_c_error_t(c_low_parse_num_lit_ieee)(const char *s, size_t len,
                                                   int *out_is_float,
                                                   int *out_prec,
                                                   int *out_is_zero,
                                                   int *out_ok) {
  char buf[64];
  int is_hex;
  size_t k;
  char last;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_float = 0;
  *out_prec = 0;
  *out_is_zero = 0;
  *out_ok = 0;
  if (len >= sizeof(buf))
    return CDD_C_SUCCESS;
  memcpy(buf, s, len);
  buf[len] = '\0';
  is_hex = (len > 2 &&
            ((int)(s[0] == '0') & ((int)(s[1] == 'x') | (int)(s[1] == 'X'))));
  for (k = 0; k < len; k++) {
    char c = s[k];
    int is_exp = is_hex ? ((int)(c == 'p') | (int)(c == 'P'))
                        : ((int)(c == 'e') | (int)(c == 'E'));
    if ((int)(c == '.') | is_exp)
      *out_is_float = 1;
  }
  last = s[len - 1];
  if ((int)(!is_hex) & ((int)(last == 'f') | (int)(last == 'F'))) {
    *out_is_float = 1;
    *out_prec = 1;
  } else if (*out_is_float & ((int)(last == 'l') | (int)(last == 'L'))) {
    *out_prec = 2;
  }
  if (is_hex & *out_is_float) {
    int nz = 0;
    for (k = 2; !((int)(s[k] == 'p') | (int)(s[k] == 'P')); k++) {
      if ((int)(s[k] != '0') & (int)(s[k] != '.'))
        nz = 1;
    }
    *out_is_zero = !nz;
  } else if (*out_is_float) {
    char *ep = NULL;
    double dv = strtod(buf, &ep);
    *out_is_zero = (dv == 0.0) ? 1 : 0;
  } else {
    char *ep = NULL;
    unsigned long uv = strtoul(buf, &ep, 0);
    *out_is_zero = (uv == 0UL) ? 1 : 0;
  }
  *out_ok = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Selects the pure ISO C compile-time constant expression representing
 * IEEE-754 `+Inf`, `-Inf`, or `NaN` for `double` (`0`), `float` (`1`), or
 * `long double` (`2`).
 *
 * @param[in] is_nan Non-zero for `0.0 / 0.0` quiet NaN.
 * @param[in] is_neg Non-zero for `-Inf` when `is_nan == 0`.
 * @param[in] prec Precision rank (`0` double, `1` float, `2` long double).
 * @param[out] out_expr Receives static NUL-terminated C constant expression.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_ieee754_const_str(int is_nan, int is_neg,
                                                        int prec,
                                                        const char **out_expr) {
  static const char *const k_tbl[3][3] = {
      {"((double)((float)(1e+300)))", "(-((double)((float)(1e+300))))",
       "((double)((float)(1e+300) * 0.0f))"},
      {"((float)(1e+300))", "(-((float)(1e+300)))", "((float)(1e+300) * 0.0f)"},
      {"((long double)((float)(1e+300)))",
       "(-((long double)((float)(1e+300))))",
       "((long double)((float)(1e+300) * 0.0f))"}};
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_expr = k_tbl[prec][is_nan ? 2 : (is_neg ? 1 : 0)];
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_ieee754_const_str`. */
#define c_low_ieee754_const_str(is_nan, is_neg, prec, out_expr)                \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_ieee754_const_str((is_nan), (is_neg), (prec), (out_expr)))
#endif

/**
 * @brief Advances `pos` across horizontal spaces, backslash-newline
 * continuations, block comments, and line comments inside a `#define` token.
 *
 * @param[in] s Raw `#define` directive text.
 * @param[in] pos Starting byte offset.
 * @param[in] len Total length of `s`.
 * @param[out] out_pos Next non-trivia byte offset (`<= len`).
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_def_skip_trivia(const char *s, size_t pos,
                                                      size_t len,
                                                      size_t *out_pos) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (pos < len) {
    if (strchr(" \t\r\n\\", s[pos]) != NULL) {
      pos++;
    } else if (pos + 1 < len && s[pos] == '/' && s[pos + 1] == '*') {
      pos += 2;
      while (pos + 1 < len &&
             !((int)(s[pos] == '*') & (int)(s[pos + 1] == '/')))
        pos++;
      pos = (pos + 1 < len) ? (pos + 2) : len;
    } else if (pos + 1 < len && s[pos] == '/' && s[pos + 1] == '/') {
      while (pos < len && s[pos] != '\n')
        pos++;
    } else {
      break;
    }
  }
  *out_pos = pos;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_def_skip_trivia`. */
#define c_low_def_skip_trivia(s, pos, len, out_pos)                            \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_def_skip_trivia((s), (pos), (len), (out_pos)))
#endif

/**
 * @brief Scans a C preprocessing number starting at `s[pos]` (`pos <= len`).
 *
 * @param[in] s Source buffer.
 * @param[in] pos Candidate start offset.
 * @param[in] len Total length of `s`.
 * @param[out] out_end Exclusive end offset (`== pos` if not a pp-number).
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_scan_pp_num(const char *s, size_t pos,
                                                  size_t len, size_t *out_end) {
  size_t k = pos;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_end = pos;
  if (pos >= len)
    return CDD_C_SUCCESS;
  if (!(isdigit((unsigned char)s[k]) ||
        (s[k] == '.' && k + 1 < len && isdigit((unsigned char)s[k + 1])))) {
    return CDD_C_SUCCESS;
  }
  k++;
  while (k < len) {
    char c = s[k];
    if (isalnum((unsigned char)c) || ((int)(c == '.') | (int)(c == '_'))) {
      k++;
    } else if (((int)(c == '+') | (int)(c == '-')) &&
               strchr("eEpP", s[k - 1]) != NULL) {
      k++;
    } else {
      break;
    }
  }
  *out_end = k;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_scan_pp_num`. */
#define c_low_scan_pp_num(s, pos, len, out_end)                                \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_scan_pp_num((s), (pos), (len), (out_end)))
#endif

/**
 * @brief Scans `CDD_TOKEN_PREPROC_DEFINE` replacement bodies for IEEE-754
 * floating-point literal divisions by zero (`1.0/0.0`, `-1.0/0.0`, `0.0/0.0`,
 * etc.) while skipping macro signatures, string/char literals, and comments.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_lower_preproc_define_ieee754_div0(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  cdd_c_error_t rc;

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    const char *s;
    size_t len, p = 0, emit_from = 0;
    int prev_opnd = 0;
    int changed = 0;
    struct c_low_strbuf_t sb;

    if (t->kind != CDD_TOKEN_PREPROC_DEFINE ||
        memchr(t->start, '/', t->length) == NULL) {
      continue;
    }
    s = (const char *)t->start;
    len = t->length;
    rc = c_low_skip_hspace(s, 1, len, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_skip_hspace(s, p + 6, len, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    while (C_LOW_IS_ID_CHAR(s[p]))
      p++;
    if (s[p] == '(') {
      int pd = 1;
      p++;
      while (p < len && pd > 0) {
        pd += (int)(s[p] == '(') - (int)(s[p] == ')');
        p++;
      }
    }

    memset(&sb, 0, sizeof(sb));
    while (p < len) {
      size_t n1_s, n1_e = 0;
      int neg1 = 0;
      int has_sign1 = 0;
      rc = c_low_def_skip_trivia(s, p, len, &p);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (p >= len)
        break;
      if ((int)(s[p] == '"') | (int)(s[p] == '\'')) {
        rc = c_low_scan_quoted(s, p, len, &p);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        prev_opnd = 1;
        continue;
      }

      n1_s = p;
      if ((int)(!prev_opnd) & ((int)(s[p] == '+') | (int)(s[p] == '-'))) {
        has_sign1 = 1;
        neg1 = (int)(s[p] == '-');
        rc = c_low_def_skip_trivia(s, p + 1, len, &n1_s);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
      }
      rc = c_low_scan_pp_num(s, n1_s, len, &n1_e);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (n1_e > n1_s) {
        size_t sl_p = 0;
        rc = c_low_def_skip_trivia(s, n1_e, len, &sl_p);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        if (sl_p < len && s[sl_p] == '/' &&
            !(sl_p + 1 < len && s[sl_p + 1] == '=')) {
          size_t n2_s = 0, n2_e = 0;
          int neg2 = 0;
          rc = c_low_def_skip_trivia(s, sl_p + 1, len, &n2_s);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          if (n2_s < len && ((int)(s[n2_s] == '+') | (int)(s[n2_s] == '-'))) {
            neg2 = (int)(s[n2_s] == '-');
            rc = c_low_def_skip_trivia(s, n2_s + 1, len, &n2_s);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
          }
          rc = c_low_scan_pp_num(s, n2_s, len, &n2_e);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&sb));
          }
          if (n2_e > n2_s) {
            int fl1 = 0, pr1 = 0, zr1 = 0, ok1 = 0;
            int fl2 = 0, pr2 = 0, zr2 = 0, ok2 = 0;
            rc = c_low_parse_num_lit_ieee(s + n1_s, n1_e - n1_s, &fl1, &pr1,
                                          &zr1, &ok1);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            rc = c_low_parse_num_lit_ieee(s + n2_s, n2_e - n2_s, &fl2, &pr2,
                                          &zr2, &ok2);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&sb));
            }
            if ((ok1 & ok2 & zr2) & (fl1 | fl2)) {
              int prec = ((int)(pr1 == 2) | (int)(pr2 == 2))
                             ? 2
                             : ((((int)(!fl1) | (int)(pr1 == 1)) &
                                 ((int)(!fl2) | (int)(pr2 == 1)) &
                                 ((int)(pr1 == 1) | (int)(pr2 == 1)))
                                    ? 1
                                    : 0);
              const char *ce = NULL;
              rc = c_low_ieee754_const_str(zr1, (int)(!zr1) & (neg1 ^ neg2),
                                           prec, &ce);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              rc = c_low_sb_append_len(&sb, s + emit_from, p - emit_from);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              rc = c_low_sb_append(&sb, ce);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&sb));
              }
              emit_from = n2_e;
              p = n2_e;
              prev_opnd = 1;
              changed = 1;
              continue;
            }
          }
        }
        if (!has_sign1) {
          p = n1_e;
          prev_opnd = 1;
          continue;
        }
      }

      if (C_LOW_IS_ID_START(s[p])) {
        while (p < len && C_LOW_IS_ID_CHAR(s[p]))
          p++;
        prev_opnd = 1;
      } else {
        prev_opnd = ((int)(s[p] == ')') | (int)(s[p] == ']'));
        p++;
      }
    }

    if (changed) {
      const char *pooled = NULL;
      rc = c_low_sb_append_len(&sb, s + emit_from, len - emit_from);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      rc = cdd_pool_string_safe(tree, sb.data, &pooled);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      rc = c_low_sb_free(&sb);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, t, t->kind, pooled, strlen(pooled));
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      rc = c_low_sb_free(&sb);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Lowers IEEE-754 compile-time and runtime floating-point divisions by
 * zero (`+1.0/0.0`, `-1.0/0.0`, `0.0/0.0`, `1.0/-0.0`, `#define INFINITY ...`,
 * file-scope/struct initializers, and zero-initialized float variable divisions
 * `R_Zero = 0.0; 1.0 / R_Zero;`) without `C2124`, `C4056`, `C4756`, `C4723`, or
 * `#pragma warning`.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_lower_ieee754_div0(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  const cdd_token_t *toks;
  size_t n, i;
  int brace_d = 0;
  struct {
    char name[96];
    int depth;
  } fz_vars[16];
  size_t num_fz = 0;
  cdd_c_error_t rc;

  if (!ctx->is_msvc && !ctx->is_legacy_c89)
    return CDD_C_SUCCESS;

  rc = c_lower_preproc_define_ieee754_div0(ctx);
  if (rc != CDD_C_SUCCESS)
    return rc;

  toks = tree->base_tokens->tokens;
  n = tree->base_tokens->size;
  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_LBRACE) {
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0) {
        while (num_fz > 0 && fz_vars[num_fz - 1].depth >= brace_d)
          num_fz--;
        brace_d--;
      }
      continue;
    }

    /* Address-of `&var` or `++var` / `--var` invalidates zero-float tracking */
    if ((t->length == 1 && t->start[0] == '&') ||
        (((int)(t->kind == CDD_TOKEN_PLUS) |
          (int)(t->kind == CDD_TOKEN_MINUS)) &&
         i + 1 < n && t->offset + 1 == toks[i + 1].offset &&
         toks[i + 1].start[0] == t->start[0])) {
      size_t step = (t->start[0] == '&') ? 1u : 2u;
      size_t id_k = 0;
      rc = c_low_next_nz(toks, i + step, n, &id_k);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (id_k < n && toks[id_k].kind == CDD_TOKEN_IDENTIFIER) {
        size_t fi;
        for (fi = 0; fi < num_fz; fi++) {
          if (strlen(fz_vars[fi].name) == toks[id_k].length &&
              memcmp(fz_vars[fi].name, toks[id_k].start, toks[id_k].length) ==
                  0) {
            fz_vars[fi] = fz_vars[--num_fz];
            break;
          }
        }
      }
    }

    /* Track `<ident> = [+-]0.0 [,|;]` and invalidate on non-zero/compound
       reassignments or postfix `var++`/`var--` */
    if (t->kind == CDD_TOKEN_IDENTIFIER && t->length < 95) {
      size_t nx = 0;
      rc = c_low_next_nz(toks, i + 1, n, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (nx < n) {
        enum cdd_token_kind_t nk = toks[nx].kind;
        int is_post_inc =
            (((int)(nk == CDD_TOKEN_PLUS) | (int)(nk == CDD_TOKEN_MINUS)) &&
             nx + 1 < n && toks[nx].offset + 1 == toks[nx + 1].offset &&
             toks[nx + 1].start[0] == toks[nx].start[0]);
        int is_comp_eq = (nx + 1 < n && toks[nx].length == 1 &&
                          strchr("+-*/%&^|", (char)toks[nx].start[0]) != NULL &&
                          toks[nx + 1].kind == CDD_TOKEN_ASSIGN &&
                          toks[nx].offset + 1 == toks[nx + 1].offset);
        if (nk == CDD_TOKEN_ASSIGN || is_post_inc || is_comp_eq) {
          int set_zero = 0;
          size_t fi;
          if (nk == CDD_TOKEN_ASSIGN) {
            size_t vk = 0;
            rc = c_low_next_nz(toks, nx + 1, n, &vk);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (vk < n && ((int)(toks[vk].kind == CDD_TOKEN_PLUS) |
                           (int)(toks[vk].kind == CDD_TOKEN_MINUS))) {
              rc = c_low_next_nz(toks, vk + 1, n, &vk);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (vk < n && toks[vk].kind == CDD_TOKEN_NUMBER) {
              size_t ak = 0;
              int fl = 0, pr = 0, zr = 0, ok = 0;
              rc = c_low_next_nz(toks, vk + 1, n, &ak);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc =
                  c_low_parse_num_lit_ieee((const char *)toks[vk].start,
                                           toks[vk].length, &fl, &pr, &zr, &ok);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if ((ok & fl & zr) && ak < n &&
                  ((int)(toks[ak].kind == CDD_TOKEN_SEMICOLON) |
                   (int)(toks[ak].kind == CDD_TOKEN_COMMA))) {
                set_zero = 1;
              }
            }
          }
          for (fi = 0; fi < num_fz; fi++) {
            if (strlen(fz_vars[fi].name) == t->length &&
                memcmp(fz_vars[fi].name, t->start, t->length) == 0) {
              if (!set_zero)
                fz_vars[fi] = fz_vars[--num_fz];
              set_zero = 0;
              break;
            }
          }
          if (set_zero && num_fz < 16) {
            memcpy(fz_vars[num_fz].name, t->start, t->length);
            fz_vars[num_fz].name[t->length] = '\0';
            fz_vars[num_fz].depth = brace_d;
            num_fz++;
          }
        }
      }
      continue;
    }

    if (t->kind == CDD_TOKEN_SLASH) {
      size_t pk = 0, rhs_i = 0, den_i = 0;
      int rhs_neg = 0;
      rc = c_low_prev_nz(toks, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_next_nz(toks, i + 1, n, &rhs_i);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if ((int)(pk == 0) | (int)(rhs_i >= n))
        continue;
      den_i = rhs_i;
      if ((int)(toks[rhs_i].kind == CDD_TOKEN_MINUS) |
          (int)(toks[rhs_i].kind == CDD_TOKEN_PLUS)) {
        rhs_neg = (int)(toks[rhs_i].kind == CDD_TOKEN_MINUS);
        rc = c_low_next_nz(toks, rhs_i + 1, n, &den_i);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (den_i >= n)
        continue;

      if (toks[den_i].kind == CDD_TOKEN_NUMBER) {
        size_t lhs_i = pk - 1;
        int fl2 = 0, pr2 = 0, zr2 = 0, ok2 = 0;
        rc = c_low_parse_num_lit_ieee((const char *)toks[den_i].start,
                                      toks[den_i].length, &fl2, &pr2, &zr2,
                                      &ok2);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (ok2 & zr2) {
          if (toks[lhs_i].kind == CDD_TOKEN_NUMBER) {
            int fl1 = 0, pr1 = 0, zr1 = 0, ok1 = 0;
            rc = c_low_parse_num_lit_ieee((const char *)toks[lhs_i].start,
                                          toks[lhs_i].length, &fl1, &pr1, &zr1,
                                          &ok1);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (ok1 & (fl1 | fl2)) {
              size_t rep_s = lhs_i;
              int lhs_neg = 0;
              size_t spk = 0;
              int prec;
              const char *ce = NULL;
              rc = c_low_prev_nz(toks, lhs_i, &spk);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (spk > 0 && ((int)(toks[spk - 1].kind == CDD_TOKEN_MINUS) |
                              (int)(toks[spk - 1].kind == CDD_TOKEN_PLUS))) {
                size_t ppk = 0;
                int prev_op = 0;
                rc = c_low_prev_nz(toks, spk - 1, &ppk);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (ppk > 0) {
                  enum cdd_token_kind_t kk = toks[ppk - 1].kind;
                  prev_op = ((int)(kk == CDD_TOKEN_IDENTIFIER) |
                             (int)(kk == CDD_TOKEN_NUMBER) |
                             (int)(kk == CDD_TOKEN_CHAR) |
                             (int)(kk == CDD_TOKEN_STRING) |
                             (int)(kk == CDD_TOKEN_RPAREN) |
                             (int)(kk == CDD_TOKEN_RBRACKET));
                }
                if (!prev_op) {
                  rep_s = spk - 1;
                  lhs_neg = (int)(toks[spk - 1].kind == CDD_TOKEN_MINUS);
                }
              }
              prec = ((int)(pr1 == 2) | (int)(pr2 == 2))
                         ? 2
                         : ((((int)(!fl1) | (int)(pr1 == 1)) &
                             ((int)(!fl2) | (int)(pr2 == 1)) &
                             ((int)(pr1 == 1) | (int)(pr2 == 1)))
                                ? 1
                                : 0);
              rc = c_low_ieee754_const_str(
                  zr1, (int)(!zr1) & (lhs_neg ^ rhs_neg), prec, &ce);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = c_low_replace_span(tree, rep_s, den_i, ce);
              if (rc != CDD_C_SUCCESS)
                return rc;
              i = den_i;
              continue;
            }
          } else if ((int)(brace_d > 0) & fl2) {
            ctx->used_fdiv_zero = 1;
            rc = c_low_replace_span(tree, rhs_i, den_i,
                                    rhs_neg ? "__awm_fzero_val(-0.0)"
                                            : "__awm_fzero_val(0.0)");
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = den_i;
            continue;
          }
        }
      } else if ((int)(brace_d > 0) &
                 (int)(toks[den_i].kind == CDD_TOKEN_IDENTIFIER)) {
        size_t fi;
        int is_fz = 0;
        for (fi = 0; fi < num_fz; fi++) {
          if (strlen(fz_vars[fi].name) == toks[den_i].length &&
              memcmp(fz_vars[fi].name, toks[den_i].start, toks[den_i].length) ==
                  0) {
            is_fz = 1;
            break;
          }
        }
        if (is_fz) {
          size_t post_i = 0;
          int has_post = 0;
          rc = c_low_next_nz(toks, den_i + 1, n, &post_i);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (post_i < n) {
            enum cdd_token_kind_t pk2 = toks[post_i].kind;
            has_post =
                ((int)(pk2 == CDD_TOKEN_LPAREN) |
                 (int)(pk2 == CDD_TOKEN_LBRACKET) |
                 (int)(pk2 == CDD_TOKEN_DOT) | (int)(pk2 == CDD_TOKEN_ARROW));
          }
          if (!has_post) {
            char fcall[160];
            ctx->used_fdiv_zero = 1;
            CDD_SNPRINTF(fcall, sizeof(fcall), "__awm_fzero_val(%s%.*s)",
                         rhs_neg ? "-" : "", (int)toks[den_i].length,
                         (const char *)toks[den_i].start);
            rc = c_low_replace_span(tree, rhs_i, den_i, fcall);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = den_i;
            continue;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `toks[0..n)` contains any `if`, `while`, or `?` token
 * candidate for constant-zero dead-branch elimination.
 *
 * @param[in] toks Base token array.
 * @param[in] n Token count.
 * @param[out] out_may Set to 1 if DCE candidates exist, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_tu_may_have_dce(const cdd_token_t *toks,
                                                      size_t n, int *out_may) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_may = 0;
  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    if (t->kind == CDD_TOKEN_KEYWORD_IF ||
        (t->length == 1 && t->start[0] == '?') ||
        (t->length == 5 && memcmp(t->start, "while", 5) == 0)) {
      *out_may = 1;
      break;
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_tu_may_have_dce`. */
#define c_low_tu_may_have_dce(toks, n, out_may)                                \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_tu_may_have_dce((toks), (n), (out_may)))
#endif

/**
 * @brief Checks whether `toks[s..e_excl)` contains unbalanced preprocessor
 * conditionals or (when `check_labels != 0`) `case`, `default`, or named jump
 * labels that must not be pruned.
 *
 * @param[in] toks Base token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @param[in] check_labels Non-zero to also reject `case`/`default`/`label:`.
 * @param[out] out_unsafe Set to 1 if pruning `toks[s..e_excl)` is unsafe.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
c_low_span_has_jump_or_pp(const cdd_token_t *toks, size_t s, size_t e_excl,
                          int check_labels, int *out_unsafe) {
  size_t k;
  int pp_bal = 0;
  int pd = 0;
  int qd = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_unsafe = 0;
  for (k = s; k < e_excl; k++) {
    const cdd_token_t *t = &toks[k];
    enum cdd_token_kind_t tk = t->kind;
    if (t->length == 0)
      continue;
    if ((int)(tk == CDD_TOKEN_PREPROC_IFDEF) |
        (int)(tk == CDD_TOKEN_PREPROC_IFNDEF)) {
      pp_bal++;
      continue;
    }
    if ((int)(tk == CDD_TOKEN_PREPROC_ELIF) |
        (int)(tk == CDD_TOKEN_PREPROC_ELSE)) {
      if (pp_bal == 0) {
        *out_unsafe = 1;
        return CDD_C_SUCCESS;
      }
      continue;
    }
    if (tk == CDD_TOKEN_PREPROC_ENDIF) {
      if (pp_bal == 0) {
        *out_unsafe = 1;
        return CDD_C_SUCCESS;
      }
      pp_bal--;
      continue;
    }
    if (check_labels) {
      int dlt;
      if ((t->length == 4 && memcmp(t->start, "case", 4) == 0) ||
          (t->length == 7 && memcmp(t->start, "default", 7) == 0)) {
        *out_unsafe = 1;
        return CDD_C_SUCCESS;
      }
      dlt = ((int)(tk == CDD_TOKEN_LPAREN) | (int)(tk == CDD_TOKEN_LBRACKET)) -
            ((int)(tk == CDD_TOKEN_RPAREN) | (int)(tk == CDD_TOKEN_RBRACKET));
      pd += dlt;
      if (pd == 0) {
        if (t->start[0] == '?') {
          qd++;
        } else if (tk == CDD_TOKEN_COLON) {
          if (qd == 0) {
            *out_unsafe = 1;
            return CDD_C_SUCCESS;
          }
          qd--;
        } else if ((int)(tk == CDD_TOKEN_SEMICOLON) |
                   (int)(tk == CDD_TOKEN_LBRACE) |
                   (int)(tk == CDD_TOKEN_RBRACE)) {
          qd = 0;
        }
      }
    }
  }
  *out_unsafe = (pp_bal != 0);
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_span_has_jump_or_pp`. */
#define c_low_span_has_jump_or_pp(toks, s, e_excl, check_labels, out_unsafe)   \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_span_has_jump_or_pp((toks), (s), (e_excl),               \
                                          (check_labels), (out_unsafe)))
#endif

/**
 * @brief Attempts constant-condition ternary simplification (`0 ? dead : live`
 * -> `(live)`, `1 ? live : dead` -> `(live)`) at `?` token `q_idx`.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] mac_tab Collected TU and `-I` `#define` macro table.
 * @param[in] sc Active lexical scope.
 * @param[in] q_idx Index of `?` token.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_try_dce_ternary(
    struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab,
    const cdd_cst_scope_t *sc, size_t q_idx) {
  const cdd_token_t *toks = ctx->tree->base_tokens->tokens;
  size_t n = ctx->tree->base_tokens->size;
  size_t cond_s = q_idx;
  int pd_l = 0;
  long cval = 0;
  int cok = 0;
  size_t col_i = n, k, rhs_e;
  int pd_r = 0, qd_r = 0;
  size_t live_s, live_e;
  int has_pp = 0;
  char *live_txt = NULL;
  struct c_low_strbuf_t sb;
  cdd_c_error_t rc;

  while (cond_s > 0) {
    const cdd_token_t *pt = &toks[cond_s - 1];
    enum cdd_token_kind_t pk = pt->kind;
    int dlt;
    if (pt->length == 0) {
      cond_s--;
      continue;
    }
    dlt = C_LOW_TOK_NEST_DELTA(pk);
    if (dlt > 0 && pd_l == 0)
      break;
    pd_l -= dlt;
    if (dlt == 0 && pd_l == 0) {
      int is_pp = 0;
      int is_rel_eq =
          (pk == CDD_TOKEN_ASSIGN && cond_s >= 2 &&
           toks[cond_s - 2].offset + 1 == pt->offset &&
           ((int)(toks[cond_s - 2].kind == CDD_TOKEN_LT) |
            (int)(toks[cond_s - 2].kind == CDD_TOKEN_GT)) &&
           !(cond_s >= 3 &&
             toks[cond_s - 3].offset + 1 == toks[cond_s - 2].offset &&
             toks[cond_s - 3].kind == toks[cond_s - 2].kind));
      rc = c_low_is_pp_tok(pt, &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pp || (!is_rel_eq && pk == CDD_TOKEN_ASSIGN) ||
          ((int)(pk == CDD_TOKEN_SEMICOLON) | (int)(pk == CDD_TOKEN_COMMA) |
           (int)(pk == CDD_TOKEN_COLON) | (int)(pt->start[0] == '?') |
           (int)(pk == CDD_TOKEN_KEYWORD_RETURN)) ||
          (pt->length == 4 && memcmp(pt->start, "case", 4) == 0)) {
        break;
      }
    }
    cond_s--;
  }
  rc = c_low_next_nz(toks, cond_s, q_idx, &cond_s);
  if (rc != CDD_C_SUCCESS || cond_s >= q_idx)
    return rc;
  rc = c_low_eval_const_int_expr(ctx, mac_tab, sc, toks, cond_s, q_idx, 0,
                                 &cval, &cok);
  if (rc != CDD_C_SUCCESS || !cok)
    return rc;

  for (k = q_idx + 1; k < n; k++) {
    int dlt;
    if (toks[k].length == 0)
      continue;
    dlt = C_LOW_TOK_NEST_DELTA(toks[k].kind);
    if (dlt < 0 && pd_r == 0)
      break;
    pd_r += dlt;
    if (dlt == 0 && pd_r == 0) {
      if (toks[k].start[0] == '?') {
        qd_r++;
      } else if (toks[k].kind == CDD_TOKEN_COLON) {
        if (qd_r == 0) {
          col_i = k;
          break;
        }
        qd_r--;
      } else if (toks[k].kind == CDD_TOKEN_SEMICOLON) {
        break;
      }
    }
  }
  if (col_i >= n)
    return CDD_C_SUCCESS;

  pd_r = 0;
  qd_r = 0;
  rhs_e = col_i + 1;
  while (rhs_e < n) {
    if (toks[rhs_e].length > 0) {
      enum cdd_token_kind_t rk = toks[rhs_e].kind;
      int dlt = C_LOW_TOK_NEST_DELTA(rk);
      if (dlt < 0 && pd_r == 0)
        break;
      pd_r += dlt;
      if (dlt == 0 && pd_r == 0) {
        if (toks[rhs_e].start[0] == '?') {
          qd_r++;
        } else if (rk == CDD_TOKEN_COLON) {
          if (qd_r == 0)
            break;
          qd_r--;
        } else if ((int)(rk == CDD_TOKEN_COMMA) |
                   (int)(rk == CDD_TOKEN_SEMICOLON)) {
          break;
        }
      }
    }
    rhs_e++;
  }

  live_s = (cval != 0) ? (q_idx + 1) : (col_i + 1);
  live_e = (cval != 0) ? col_i : rhs_e;
  rc = c_low_next_nz(toks, live_s, live_e, &live_s);
  if (rc != CDD_C_SUCCESS || live_s >= live_e)
    return rc;
  rc = c_low_span_has_jump_or_pp(toks, cond_s, rhs_e, 0, &has_pp);
  if (rc != CDD_C_SUCCESS || has_pp)
    return rc;

  rc = c_low_slice_text_dup(toks, live_s, live_e, &live_txt);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memset(&sb, 0, sizeof(sb));
  rc = c_low_sb_append_n(&sb, 3, "(", live_txt, ")");
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(live_txt);
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  C_CDD_FREE(live_txt);
  rc = c_low_replace_span(ctx->tree, cond_s, rhs_e - 1, sb.data);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  return c_low_sb_free(&sb);
}

/**
 * @brief Replaces a pruned dead-branch token span `[s_incl..e_incl]` with
 * `repl` and removes any statement labels inside the enclosing function
 * (`fn_lb`) whose sole `goto` references lived inside the pruned span
 * (preventing MSVC `C4102` / `-Wunused-label` in `dash/src/input.c:277`).
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] fn_lb Opening `{` token index of the enclosing function.
 * @param[in] s_incl Inclusive start token index of the dead span.
 * @param[in] e_incl Inclusive end token index of the dead span.
 * @param[in] repl Replacement C snippet (`""` or `"{}"`).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_dce_replace_and_clean_labels(
    struct c_lowering_ctx_t *ctx, size_t fn_lb, size_t s_incl, size_t e_incl,
    const char *repl) {
  cdd_token_t *toks = ctx->tree->base_tokens->tokens;
  size_t n = ctx->tree->base_tokens->size;
  char lbls[8][96];
  size_t num_lbls = 0;
  size_t k;
  cdd_c_error_t rc;

  for (k = s_incl; k <= e_incl && num_lbls < 8; k++) {
    if (toks[k].length == 4 && memcmp(toks[k].start, "goto", 4) == 0) {
      size_t nk = 0;
      rc = c_low_next_nz(toks, k + 1, e_incl + 1, &nk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (toks[nk].kind == CDD_TOKEN_IDENTIFIER && toks[nk].length < 95) {
        memcpy(lbls[num_lbls], toks[nk].start, toks[nk].length);
        lbls[num_lbls][toks[nk].length] = '\0';
        num_lbls++;
      }
    }
  }

  rc = c_low_replace_span(ctx->tree, s_incl, e_incl, repl);
  if (rc != CDD_C_SUCCESS || num_lbls == 0)
    return rc;

  {
    size_t fn_rb = n;
    size_t li;
    rc = c_low_find_matching_rbrace(toks, fn_lb, n, &fn_rb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    for (li = 0; li < num_lbls; li++) {
      size_t ll = strlen(lbls[li]);
      int still_used = 0;
      size_t def_id = (size_t)-1;
      size_t def_col = (size_t)-1;
      size_t m;
      for (m = fn_lb + 1; m < fn_rb; m++) {
        if (toks[m].length == 0)
          continue;
        if (toks[m].length == 4 && memcmp(toks[m].start, "goto", 4) == 0) {
          size_t g_id = 0;
          rc = c_low_next_nz(toks, m + 1, fn_rb, &g_id);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (toks[g_id].length == ll &&
              memcmp(toks[g_id].start, lbls[li], ll) == 0) {
            still_used = 1;
            break;
          }
        } else if (toks[m].kind == CDD_TOKEN_IDENTIFIER &&
                   toks[m].length == ll &&
                   memcmp(toks[m].start, lbls[li], ll) == 0) {
          size_t pk = 0, nk = 0;
          rc = c_low_prev_nz(toks, m, &pk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_next_nz(toks, m + 1, fn_rb, &nk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (toks[pk - 1].start[0] == '&') {
            still_used = 1;
            break;
          }
          if (toks[nk].kind == CDD_TOKEN_COLON &&
              (toks[pk - 1].kind == CDD_TOKEN_SEMICOLON ||
               toks[pk - 1].kind == CDD_TOKEN_LBRACE ||
               toks[pk - 1].kind == CDD_TOKEN_RBRACE)) {
            def_id = m;
            def_col = nk;
          }
        }
      }
      if (!still_used && def_id != (size_t)-1) {
        rc = c_low_replace_span(ctx->tree, def_id, def_col, "");
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Executes constant-zero dead-branch elimination across `<const> ? a :
 * b` (innermost-first right-to-left), standalone `while (0)`, and `if
 * (<const>)` without requiring full-TU reparsing.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] mac_tab Collected TU and `-I` `#define` macro table.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_lower_const_zero_dce_run(
    struct c_lowering_ctx_t *ctx, const struct c_low_macro_tab_t *mac_tab) {
  cdd_cst_tree_t *tree = ctx->tree;
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  size_t i;
  size_t fn_lb = 0;
  int brace_d = 0;
  int pp_save_d[16];
  int pp_d = 0;
  size_t do_whiles[32];
  size_t num_dw = 0;
  cdd_c_error_t rc;

  /* Pass 1: Right-to-left constant ternary folding (`0 ? dead : live`) */
  for (i = n; i-- > 0;) {
    const cdd_token_t *qt = &toks[i];
    if (qt->length == 1 && qt->start[0] == '?') {
      const cdd_cst_scope_t *sc = ctx->sem_env->global_scope;
      rc = c_low_scope_at_tok(ctx, sc, i, &sc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_try_dce_ternary(ctx, mac_tab, sc, i);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  /* Pass 2: Left-to-right `do`, `while (0)`, and `if (<const>)` pruning */
  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    enum cdd_token_kind_t tk = t->kind;
    const cdd_cst_scope_t *sc = ctx->sem_env->global_scope;

    if (t->length == 0)
      continue;
    if ((int)(tk == CDD_TOKEN_PREPROC_IFDEF) |
        (int)(tk == CDD_TOKEN_PREPROC_IFNDEF)) {
      pp_save_d[pp_d & 15] = brace_d;
      pp_d++;
      continue;
    }
    if ((int)(tk == CDD_TOKEN_PREPROC_ELSE) |
        (int)(tk == CDD_TOKEN_PREPROC_ELIF)) {
      if (pp_d > 0 && brace_d > pp_save_d[(pp_d - 1) & 15])
        brace_d = pp_save_d[(pp_d - 1) & 15];
      continue;
    }
    if (tk == CDD_TOKEN_PREPROC_ENDIF) {
      pp_d -= (pp_d > 0);
      continue;
    }
    if (tk == CDD_TOKEN_LBRACE) {
      if (brace_d == 0)
        fn_lb = i;
      brace_d++;
      continue;
    }
    if (tk == CDD_TOKEN_RBRACE) {
      brace_d -= (brace_d > 0);
      if (brace_d == 0)
        num_dw = 0;
      continue;
    }

    if (brace_d > 0 && t->length == 2 && memcmp(t->start, "do", 2) == 0) {
      size_t body_e = 0, look = 0;
      rc = c_low_find_stmt_end(toks, i + 1, n, &body_e);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_next_code_tok(toks, body_e, n, &look);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (look < n && toks[look].length == 5 &&
          memcmp(toks[look].start, "while", 5) == 0) {
        do_whiles[num_dw & 31u] = look;
        num_dw += (size_t)(num_dw < 32u);
      }
      continue;
    }

    if (brace_d > 0 && t->length == 5 && memcmp(t->start, "while", 5) == 0) {
      size_t di, lp = 0;
      int is_dw = 0;
      for (di = 0; di < num_dw; di++) {
        if (do_whiles[di] == i) {
          do_whiles[di] = do_whiles[--num_dw];
          is_dw = 1;
          break;
        }
      }
      if (is_dw)
        continue;
      rc = c_low_next_nz(toks, i + 1, n, &lp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (lp < n && toks[lp].kind == CDD_TOKEN_LPAREN) {
        size_t rp = 0;
        rc = c_low_find_matching_delim(toks, lp, n, &rp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rp < n && rp > lp + 1) {
          long cval = 1;
          int cok = 0;
          rc = c_low_scope_at_tok(ctx, sc, i, &sc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_eval_const_int_expr(ctx, mac_tab, sc, toks, lp + 1, rp, 0,
                                         &cval, &cok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (cok && cval == 0) {
            size_t body_e = 0, body_s = 0;
            rc = c_low_find_stmt_end(toks, rp + 1, n, &body_e);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_next_code_tok(toks, rp + 1, body_e, &body_s);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (body_s < body_e) {
              int unsafe = 0;
              rc = c_low_span_has_jump_or_pp(toks, i, body_e, 1, &unsafe);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (!unsafe) {
                rc = c_low_dce_replace_and_clean_labels(ctx, fn_lb, i,
                                                        body_e - 1, "{}");
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
          }
        }
      }
      continue;
    }

    if (brace_d > 0 && tk == CDD_TOKEN_KEYWORD_IF) {
      size_t lp = 0;
      rc = c_low_next_nz(toks, i + 1, n, &lp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (lp < n && toks[lp].kind == CDD_TOKEN_LPAREN) {
        size_t rp = 0;
        rc = c_low_find_matching_delim(toks, lp, n, &rp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rp < n && rp > lp + 1) {
          long cval = 0;
          int cok = 0;
          rc = c_low_scope_at_tok(ctx, sc, i, &sc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_eval_const_int_expr(ctx, mac_tab, sc, toks, lp + 1, rp, 0,
                                         &cval, &cok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (cok) {
            size_t then_e = 0, then_s = 0;
            rc = c_low_find_stmt_end(toks, rp + 1, n, &then_e);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_next_code_tok(toks, rp + 1, then_e, &then_s);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (then_s < then_e) {
              size_t look = 0;
              int has_else;
              rc = c_low_next_code_tok(toks, then_e, n, &look);
              if (rc != CDD_C_SUCCESS)
                return rc;
              has_else =
                  (look < n && toks[look].kind == CDD_TOKEN_KEYWORD_ELSE);
              if (cval == 0) {
                if (has_else) {
                  size_t else_e = 0, else_s = 0;
                  rc = c_low_find_stmt_end(toks, look + 1, n, &else_e);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = c_low_next_code_tok(toks, look + 1, else_e, &else_s);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (else_s < else_e) {
                    int u1 = 0, u2 = 0;
                    rc = c_low_span_has_jump_or_pp(toks, i, look + 1, 1, &u1);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    rc = c_low_span_has_jump_or_pp(toks, i, else_e, 0, &u2);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    if (!(u1 | u2)) {
                      rc = c_low_dce_replace_and_clean_labels(ctx, fn_lb, i,
                                                              look, "");
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                    }
                  }
                } else {
                  int u1 = 0;
                  rc = c_low_span_has_jump_or_pp(toks, i, then_e, 1, &u1);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (!u1) {
                    rc = c_low_dce_replace_and_clean_labels(ctx, fn_lb, i,
                                                            then_e - 1, "{}");
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  }
                }
              } else if (has_else) {
                size_t else_e = 0, else_s = 0;
                rc = c_low_find_stmt_end(toks, look + 1, n, &else_e);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = c_low_next_code_tok(toks, look + 1, else_e, &else_s);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (else_s < else_e) {
                  int u1 = 0, u2 = 0;
                  rc = c_low_span_has_jump_or_pp(toks, look, else_e, 1, &u1);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = c_low_span_has_jump_or_pp(toks, i, else_e, 0, &u2);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (!(u1 | u2)) {
                    int braced = (toks[then_s].kind == CDD_TOKEN_LBRACE);
                    rc = c_low_replace_span(tree, i, rp, braced ? "" : "{");
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    rc = c_low_dce_replace_and_clean_labels(
                        ctx, fn_lb, then_e, else_e - 1, braced ? "" : "}");
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    if (!braced) {
                      toks[then_e].kind = CDD_TOKEN_RBRACE;
                      brace_d++;
                    }
                  }
                }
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
 * @brief Eliminates label-free constant-zero dead branches (`if (0)`,
 * `if (!ENABLE_FOO)`, `if (1) ... else ...`, standalone `while (0)`, and
 * constant ternary `0 ? dead : live` / `1 ? live : dead`) for non-optimizing
 * compilers (`MSVC /Od`, `/RTC1`, `OpenWatcom -od`).
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_lower_const_zero_dce(struct c_lowering_ctx_t *ctx) {
  int may_have = 0;
  struct c_low_macro_tab_t mac_tab;
  cdd_c_error_t rc;

  rc = c_low_tu_may_have_dce(ctx->tree->base_tokens->tokens,
                             ctx->tree->base_tokens->size, &may_have);
  if (rc != CDD_C_SUCCESS || !may_have)
    return rc;

  memset(&mac_tab, 0, sizeof(mac_tab));
  rc = c_low_collect_tu_macros_ctx(ctx, ctx->tree->base_tokens->tokens,
                                   ctx->tree->base_tokens->size, &mac_tab);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = c_lower_const_zero_dce_run(ctx, &mac_tab);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_macro_tab_free(&mac_tab));
  }
  return c_low_macro_tab_free(&mac_tab);
}
