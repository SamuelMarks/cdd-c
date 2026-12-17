/**
 * @file json_dom_parse.c
 * @brief RFC 8259 recursive-descent JSON parser, NDJSON line/stream parser, and
 * incremental push parser.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json_dom_internal.h"
/* clang-format on */

/* --- RFC 8259 Recursive-Descent Parser --- */

/**
 * @brief Cursor state tracking source position during JSON parsing.
 */
struct cdd_json_parse_ctx {
  /** @brief Start of the JSON source buffer. */
  const char *start;
  /** @brief Current cursor position. */
  const char *p;
  /** @brief Current 1-based line number. */
  size_t line;
  /** @brief Current 1-based column number. */
  size_t col;
};

/**
 * @brief Skips ASCII whitespace in a JSON parse context.
 *
 * @param[in,out] ctx Parse context.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cdd_json_skip_ws_ctx(struct cdd_json_parse_ctx *ctx) {
  while (*ctx->p == 32 || *ctx->p == 9 || *ctx->p == 10 || *ctx->p == 13) {
    if (*ctx->p == 10) {
      ctx->line++;
      ctx->col = 1;
    } else {
      ctx->col++;
    }
    ctx->p++;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Skips ASCII whitespace and records the resulting token position.
 *
 * @param[in,out] ctx Parse context.
 * @param[out] out_line Token 1-based line number.
 * @param[out] out_col Token 1-based column number.
 * @param[out] out_offset Token 0-based byte offset.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cdd_json_skip_ws_tok(struct cdd_json_parse_ctx *ctx,
                                          size_t *out_line, size_t *out_col,
                                          size_t *out_offset) {
  while (*ctx->p == 32 || *ctx->p == 9 || *ctx->p == 10 || *ctx->p == 13) {
    if (*ctx->p == 10) {
      ctx->line++;
      ctx->col = 1;
    } else {
      ctx->col++;
    }
    ctx->p++;
  }
  *out_line = ctx->line;
  *out_col = ctx->col;
  *out_offset = (size_t)(ctx->p - ctx->start);
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_get_location(const JSON_Value *val,
                                          size_t *out_line, size_t *out_col,
                                          size_t *out_offset) {
  if (!val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (out_line)
    *out_line = val->src_line;
  if (out_col)
    *out_col = val->src_col;
  if (out_offset)
    *out_offset = val->src_offset;
  return CDD_C_SUCCESS;
}

/* Parses 4 hex digits into an unsigned int. */
cdd_c_error_t cdd_json_parse_hex4(const char *s, unsigned int *out) {
  unsigned int v = 0;
  int i;
  for (i = 0; i < 4; ++i) {
    char c = s[i];
    v <<= 4;
    if (c >= 48 && c <= 57)
      v |= (unsigned int)(c - 48);
    else if (c >= 97 && c <= 102)
      v |= (unsigned int)(c - 97 + 10);
    else if (c >= 65 && c <= 70)
      v |= (unsigned int)(c - 65 + 10);
    else
      return CDD_C_ERROR_PARSE;
  }
  *out = v;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses and unescapes a JSON string literal at *p, returning explicit
 * byte length.
 *
 * @param[in,out] p Cursor positioned at opening quote.
 * @param[out] out Heap-allocated unescaped string.
 * @param[out] out_len Explicit byte length of unescaped string.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_parse_raw_string_len(const char **p, char **out,
                                                   size_t *out_len) {
  const char *scan;
  size_t max_len;
  size_t oi = 0;
  char *res = NULL;
  cdd_c_error_t rc;
  (*p)++;
  scan = *p;
  while (*scan && *scan != 34) {
    unsigned char b0 = (unsigned char)*scan;
    if (b0 < 0x20)
      return CDD_C_ERROR_PARSE;
    if (b0 == 92) {
      scan++;
      if (!*scan)
        return CDD_C_ERROR_PARSE;
      scan++;
    } else if (b0 < 0x80) {
      scan++;
    } else if (b0 >= 0xC2 && b0 <= 0xDF) {
      unsigned char b1 = (unsigned char)scan[1];
      if ((b1 & 0xC0) != 0x80)
        return CDD_C_ERROR_PARSE;
      scan += 2;
    } else if (b0 >= 0xE0 && b0 <= 0xEF) {
      unsigned char b1 = (unsigned char)scan[1];
      unsigned char b2 = (unsigned char)scan[2];
      if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80 ||
          (b0 == 0xE0 && b1 < 0xA0) || (b0 == 0xED && b1 >= 0xA0))
        return CDD_C_ERROR_PARSE;
      scan += 3;
    } else if (b0 >= 0xF0 && b0 <= 0xF4) {
      unsigned char b1 = (unsigned char)scan[1];
      unsigned char b2 = (unsigned char)scan[2];
      unsigned char b3 = (unsigned char)scan[3];
      if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80 || (b3 & 0xC0) != 0x80 ||
          (b0 == 0xF0 && b1 < 0x90) || (b0 == 0xF4 && b1 >= 0x90))
        return CDD_C_ERROR_PARSE;
      scan += 4;
    } else {
      return CDD_C_ERROR_PARSE;
    }
  }
  if (*scan != 34)
    return CDD_C_ERROR_PARSE;
  max_len = (size_t)(scan - *p);
  rc = cdd_json_alloc_fn(max_len + 1, (void **)&res);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (**p != 34) {
    if (**p == 92) {
      char esc;
      (*p)++;
      esc = **p;
      if (esc == 34 || esc == 92 || esc == 47) {
        res[oi++] = esc;
        (*p)++;
      } else if (esc == 98) {
        res[oi++] = 8;
        (*p)++;
      } else if (esc == 102) {
        res[oi++] = 12;
        (*p)++;
      } else if (esc == 110) {
        res[oi++] = 10;
        (*p)++;
      } else if (esc == 114) {
        res[oi++] = 13;
        (*p)++;
      } else if (esc == 116) {
        res[oi++] = 9;
        (*p)++;
      } else if (esc == 117) {
        unsigned int cp = 0;
        (*p)++;
        rc = cdd_json_parse_hex4(*p, &cp);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_json_dealloc_free(res));
        }
        *p += 4;
        if (cp >= 0xD800 && cp <= 0xDBFF) {
          unsigned int low = 0;
          if ((*p)[0] != 92 || (*p)[1] != 117) {
            return cdd_c_keep_err(CDD_C_ERROR_PARSE,
                                  cdd_json_dealloc_free(res));
          }
          rc = cdd_json_parse_hex4(*p + 2, &low);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, cdd_json_dealloc_free(res));
          }
          if (low < 0xDC00 || low > 0xDFFF) {
            return cdd_c_keep_err(CDD_C_ERROR_PARSE,
                                  cdd_json_dealloc_free(res));
          }
          cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
          *p += 6;
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
          return cdd_c_keep_err(CDD_C_ERROR_PARSE, cdd_json_dealloc_free(res));
        }
        if (cp <= 0x7F) {
          res[oi++] = (char)cp;
        } else if (cp <= 0x7FF) {
          res[oi++] = (char)(0xC0 | ((cp >> 6) & 0x1F));
          res[oi++] = (char)(0x80 | (cp & 0x3F));
        } else if (cp <= 0xFFFF) {
          res[oi++] = (char)(0xE0 | ((cp >> 12) & 0x0F));
          res[oi++] = (char)(0x80 | ((cp >> 6) & 0x3F));
          res[oi++] = (char)(0x80 | (cp & 0x3F));
        } else {
          res[oi++] = (char)(0xF0 | ((cp >> 18) & 0x07));
          res[oi++] = (char)(0x80 | ((cp >> 12) & 0x3F));
          res[oi++] = (char)(0x80 | ((cp >> 6) & 0x3F));
          res[oi++] = (char)(0x80 | (cp & 0x3F));
        }
      } else {
        return cdd_c_keep_err(CDD_C_ERROR_PARSE, cdd_json_dealloc_free(res));
      }
    } else {
      res[oi++] = *(*p)++;
    }
  }
  (*p)++;
  res[oi] = 0;
  *out = res;
  *out_len = oi;
  return CDD_C_SUCCESS;
}

static cdd_c_error_t
cdd_json_parse_value(struct cdd_json_parse_ctx *ctx, size_t depth,
                     const struct cdd_json_parse_options *opts,
                     JSON_Value **out);

/**
 * @brief Parses a JSON object starting at "{".
 *
 * @param[in,out] ctx Parse context.
 * @param[in] depth Current nesting depth.
 * @param[in] opts Optional parse options.
 * @param[out] out Parsed JSON_Value.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
cdd_json_parse_object(struct cdd_json_parse_ctx *ctx, size_t depth,
                      const struct cdd_json_parse_options *opts,
                      JSON_Value **out) {
  JSON_Value *val = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t rc_dom;
  ctx->p++;
  ctx->col++;
  rc = cdd_json_value_init_object(&val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc_dom = cdd_json_skip_ws_ctx(ctx);
  if (*ctx->p == 125) {
    ctx->p++;
    ctx->col++;
    *out = val;
    return rc_dom;
  }
  for (;;) {
    char *key = NULL;
    size_t key_len = 0;
    JSON_Value *child = NULL;
    const char *p_cur;
    cdd_c_error_t rc_free;
    rc_dom = cdd_json_skip_ws_ctx(ctx);
    if (*ctx->p == 125) {
      if (opts && !opts->allow_trailing_commas) {
        return cdd_c_keep_err(CDD_C_ERROR_PARSE,
                              cdd_c_keep_err(rc_dom, cdd_json_value_free(val)));
      }
      ctx->p++;
      ctx->col++;
      *out = val;
      return rc_dom;
    }
    if (*ctx->p != 34) {
      return cdd_c_keep_err(CDD_C_ERROR_PARSE,
                            cdd_c_keep_err(rc_dom, cdd_json_value_free(val)));
    }
    p_cur = ctx->p;
    rc = cdd_json_parse_raw_string_len(&p_cur, &key, &key_len);
    if (rc != CDD_C_SUCCESS) {
      ctx->col += (size_t)(p_cur - ctx->p);
      ctx->p = p_cur;
      return cdd_c_keep_err(rc, cdd_json_value_free(val));
    }
    ctx->col += (size_t)(p_cur - ctx->p);
    ctx->p = p_cur;
    if (opts && opts->reject_duplicate_keys) {
      JSON_Value *existing = NULL;
      cdd_c_error_t rc_dup =
          cdd_json_object_getn_value(val->object_val, key, key_len, &existing);
      if (rc_dup == CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            CDD_C_ERROR_PARSE,
            cdd_c_keep_err(rc_dup, cdd_c_keep_err(cdd_json_dealloc_free(key),
                                                  cdd_json_value_free(val))));
      }
    }
    rc_dom = cdd_json_skip_ws_ctx(ctx);
    if (*ctx->p != 58) {
      return cdd_c_keep_err(
          CDD_C_ERROR_PARSE,
          cdd_c_keep_err(rc_dom, cdd_c_keep_err(cdd_json_dealloc_free(key),
                                                cdd_json_value_free(val))));
    }
    ctx->p++;
    ctx->col++;
    rc = cdd_json_parse_value(ctx, depth + 1, opts, &child);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_json_dealloc_free(key),
                                               cdd_json_value_free(val)));
    }
    rc = cdd_json_object_setn_value(val->object_val, key, key_len, child);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(cdd_json_dealloc_free(key),
                             cdd_c_keep_err(cdd_json_value_free(child),
                                            cdd_json_value_free(val))));
    }
    rc_free = cdd_json_dealloc_free(key);
    rc_dom = cdd_json_skip_ws_ctx(ctx);
    if (*ctx->p == 125) {
      ctx->p++;
      ctx->col++;
      *out = val;
      return cdd_c_keep_err(rc_dom, rc_free);
    } else if (*ctx->p == 44) {
      ctx->p++;
      ctx->col++;
    } else {
      return cdd_c_keep_err(
          CDD_C_ERROR_PARSE,
          cdd_c_keep_err(rc_dom,
                         cdd_c_keep_err(rc_free, cdd_json_value_free(val))));
    }
  }
}

/**
 * @brief Parses a JSON array starting at "[".
 *
 * @param[in,out] ctx Parse context.
 * @param[in] depth Current nesting depth.
 * @param[in] opts Optional parse options.
 * @param[out] out Parsed JSON_Value.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
cdd_json_parse_array(struct cdd_json_parse_ctx *ctx, size_t depth,
                     const struct cdd_json_parse_options *opts,
                     JSON_Value **out) {
  JSON_Value *val = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t rc_dom;
  ctx->p++;
  ctx->col++;
  rc = cdd_json_value_init_array(&val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc_dom = cdd_json_skip_ws_ctx(ctx);
  if (*ctx->p == 93) {
    ctx->p++;
    ctx->col++;
    *out = val;
    return rc_dom;
  }
  for (;;) {
    JSON_Value *item = NULL;
    rc_dom = cdd_json_skip_ws_ctx(ctx);
    if (*ctx->p == 93) {
      if (opts && !opts->allow_trailing_commas) {
        return cdd_c_keep_err(CDD_C_ERROR_PARSE,
                              cdd_c_keep_err(rc_dom, cdd_json_value_free(val)));
      }
      ctx->p++;
      ctx->col++;
      *out = val;
      return rc_dom;
    }
    rc = cdd_json_parse_value(ctx, depth + 1, opts, &item);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_value_free(val));
    }
    rc = cdd_json_array_append_value(val->array_val, item);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_json_value_free(item),
                                               cdd_json_value_free(val)));
    }
    rc_dom = cdd_json_skip_ws_ctx(ctx);
    if (*ctx->p == 93) {
      ctx->p++;
      ctx->col++;
      *out = val;
      return rc_dom;
    } else if (*ctx->p == 44) {
      ctx->p++;
      ctx->col++;
    } else {
      return cdd_c_keep_err(CDD_C_ERROR_PARSE,
                            cdd_c_keep_err(rc_dom, cdd_json_value_free(val)));
    }
  }
}

/**
 * @brief Scales a base-10 mantissa by 10^exp10 and initializes a JSONNumber.
 *
 * @param[in] base Base mantissa value.
 * @param[in] exp10 Base-10 exponent.
 * @param[in] is_neg Non-zero to negate the resulting double.
 * @param[out] out Output initialized JSON_Value.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t cdd_json_init_scaled_number(double base, int exp10,
                                                 int is_neg, JSON_Value **out) {
  static const double k_pow10_pos[9] = {1e1,  1e2,  1e4,   1e8,  1e16,
                                        1e32, 1e64, 1e128, 1e256};
  double v = base;
  int e = exp10;
  int idx = 0;
  if (v != 0.0 && e != 0) {
    if (e > 308) {
      v *= 1e308;
    } else if (e < -324) {
      v = 0.0;
    } else if (e > 0) {
      unsigned int ue = (unsigned int)e;
      while (ue > 0) {
        if (ue & 1u)
          v *= k_pow10_pos[idx];
        ue >>= 1u;
        idx++;
      }
    } else {
      unsigned int ue = (unsigned int)(-e);
      while (ue > 0) {
        if (ue & 1u)
          v /= k_pow10_pos[idx];
        ue >>= 1u;
        idx++;
      }
    }
  }
  if (is_neg)
    v = -v;
  return cdd_json_value_init_number(v, out);
}

/**
 * @brief Parses a JSON number at *p, preserving exact 64-bit and 128-bit
 * integer values and enforcing strict RFC 8259 grammar.
 *
 * @param[in,out] p Cursor.
 * @param[out] out Parsed JSON_Value.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_parse_number(const char **p, JSON_Value **out) {
  const char *start = *p;
  const char *s = *p;
  const char *endp;
  int is_neg = 0;
  int is_int = 1;
  uint64_t uacc = 0;
  int overflow64 = 0;
  cdd_uint128_t u128;
  int overflow128 = 0;
  cdd_uint128_t u128_max_div10;
  uint64_t mant = 0;
  int mant_digits = 0;
  int exp_adj = 0;
  int exp_val = 0;
  int exp_neg = 0;
  JSON_Value *jv = NULL;
  cdd_c_error_t rc;

  u128.low = 0u;
  u128.high = 0u;
  /* (2^128 - 1) / 10 = 0x19999999999999999999999999999999 */
  u128_max_div10.high =
      (((uint64_t)0x19999999UL) << 32) | (uint64_t)0x99999999UL;
  u128_max_div10.low =
      (((uint64_t)0x99999999UL) << 32) | (uint64_t)0x99999999UL;

  if (*s == '-') {
    is_neg = 1;
    s++;
  }
  if (*s < '0' || *s > '9')
    return CDD_C_ERROR_PARSE;
  if (*s == '0' && s[1] >= '0' && s[1] <= '9')
    return CDD_C_ERROR_PARSE;

  while (*s >= '0' && *s <= '9') {
    uint64_t digit = (uint64_t)(*s - '0');
    if (uacc > (((uint64_t)-1) - digit) / 10u) {
      overflow64 = 1;
    } else {
      uacc = uacc * 10u + digit;
    }
    if (!overflow128) {
      if (u128.high > u128_max_div10.high ||
          (u128.high == u128_max_div10.high &&
           u128.low * 10u + digit < u128.low)) {
        overflow128 = 1;
      } else {
        uint64_t a_lo = u128.low & 0xFFFFFFFFu;
        uint64_t a_hi = u128.low >> 32;
        uint64_t p00 = a_lo * 10u;
        uint64_t p10 = a_hi * 10u;
        uint64_t mid = p10 + (p00 >> 32);
        uint64_t prod_lo = (mid << 32) | (p00 & 0xFFFFFFFFu);
        uint64_t prod_hi = u128.high * 10u + (mid >> 32);
        u128.low = prod_lo + digit;
        u128.high = prod_hi + (u128.low < prod_lo ? 1u : 0u);
      }
    }
    if (mant_digits < 19) {
      if (mant != 0 || digit != 0) {
        mant = mant * 10u + digit;
        mant_digits++;
      }
    } else {
      exp_adj++;
    }
    s++;
  }

  if (*s == '.') {
    is_int = 0;
    s++;
    if (*s < '0' || *s > '9')
      return CDD_C_ERROR_PARSE;
    while (*s >= '0' && *s <= '9') {
      uint64_t digit = (uint64_t)(*s - '0');
      if (mant_digits < 19) {
        if (mant != 0 || digit != 0) {
          mant = mant * 10u + digit;
          mant_digits++;
          exp_adj--;
        } else {
          exp_adj--;
        }
      }
      s++;
    }
  }

  if (*s == 'e' || *s == 'E') {
    is_int = 0;
    s++;
    if (*s == '+' || *s == '-') {
      if (*s == '-')
        exp_neg = 1;
      s++;
    }
    if (*s < '0' || *s > '9')
      return CDD_C_ERROR_PARSE;
    while (*s >= '0' && *s <= '9') {
      int digit = (int)(*s - '0');
      if (exp_val < 10000) {
        exp_val = exp_val * 10 + digit;
      }
      s++;
    }
    if (exp_neg)
      exp_val = -exp_val;
  }

  endp = s;
  *p = endp;
  rc =
      cdd_json_init_scaled_number((double)mant, exp_val + exp_adj, is_neg, &jv);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (is_int && !overflow128) {
    size_t tok_len = (size_t)(endp - start);
    rc = cdd_json_strndup(start, tok_len, &jv->raw_num_str);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_value_free(jv));
    }
    if (!overflow64) {
      uint64_t max_i64 =
          (((uint64_t)0x7fffffffUL) << 32) | (uint64_t)0xffffffffUL;
      if (is_neg) {
        uint64_t max_neg = ((uint64_t)1u) << 63;
        if (uacc <= max_neg) {
          jv->int64_val =
              (uacc == max_neg) ? (-(int64_t)max_i64 - 1) : -(int64_t)uacc;
          jv->int128_val.low = (uint64_t)jv->int64_val;
          jv->int128_val.high = -1;
          jv->num_kind = 1;
        } else {
          uint64_t neg_lo = 0u - u128.low;
          uint64_t borrow = (u128.low | neg_lo) >> 63;
          jv->int128_val.low = neg_lo;
          jv->int128_val.high = (int64_t)(0u - u128.high - borrow);
          jv->num_kind = 3;
        }
      } else {
        jv->uint64_val = uacc;
        jv->uint128_val = u128;
        jv->int128_val.low = u128.low;
        jv->int128_val.high = 0;
        if (uacc <= max_i64) {
          jv->int64_val = (int64_t)uacc;
          jv->num_kind = 1;
        } else {
          jv->num_kind = 2;
        }
      }
    } else {
      if (is_neg) {
        uint64_t max_neg_hi = ((uint64_t)1u) << 63;
        if (u128.high < max_neg_hi ||
            (u128.high == max_neg_hi && u128.low == 0u)) {
          uint64_t neg_lo = 0u - u128.low;
          uint64_t borrow = (u128.low | neg_lo) >> 63;
          jv->int128_val.low = neg_lo;
          jv->int128_val.high = (int64_t)(0u - u128.high - borrow);
          jv->num_kind = 3;
        }
      } else {
        jv->uint128_val = u128;
        if ((u128.high & (((uint64_t)1u) << 63)) == 0) {
          jv->int128_val.low = u128.low;
          jv->int128_val.high = (int64_t)u128.high;
          jv->num_kind = 3;
        } else {
          jv->num_kind = 4;
        }
      }
    }
  }
  *out = jv;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses any JSON value at *ctx->p.
 *
 * @param[in,out] ctx Parse context.
 * @param[in] depth Current nesting depth.
 * @param[in] opts Optional parse options.
 * @param[out] out Parsed JSON_Value.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
cdd_json_parse_value(struct cdd_json_parse_ctx *ctx, size_t depth,
                     const struct cdd_json_parse_options *opts,
                     JSON_Value **out) {
  cdd_c_error_t rc;
  cdd_c_error_t rc_dom;
  size_t tok_line = 0;
  size_t tok_col = 0;
  size_t tok_offset = 0;
  JSON_Value *val = NULL;
  size_t limit =
      (opts && opts->max_depth > 0) ? opts->max_depth : CDD_JSON_MAX_DEPTH;
  if (depth > limit)
    return CDD_C_ERROR_PARSE;
  rc_dom = cdd_json_skip_ws_tok(ctx, &tok_line, &tok_col, &tok_offset);
  switch (*ctx->p) {
  case 123: {
    rc = cdd_json_parse_object(ctx, depth, opts, &val);
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case 91: {
    rc = cdd_json_parse_array(ctx, depth, opts, &val);
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case 34: {
    char *s = NULL;
    size_t slen = 0;
    const char *p_cur = ctx->p;
    rc = cdd_json_parse_raw_string_len(&p_cur, &s, &slen);
    if (rc != CDD_C_SUCCESS) {
      ctx->col += (size_t)(p_cur - ctx->p);
      ctx->p = p_cur;
      return rc;
    }
    ctx->col += (size_t)(p_cur - ctx->p);
    ctx->p = p_cur;
    rc = cdd_json_value_init_string_no_copy_len(s, slen, &val);
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case 116: {
    if (strncmp(ctx->p, "true", 4) == 0) {
      ctx->p += 4;
      ctx->col += 4;
      rc = cdd_json_value_init_boolean(1, &val);
      if (rc != CDD_C_SUCCESS)
        return rc;
      break;
    }
    return CDD_C_ERROR_PARSE;
  }
  case 102: {
    if (strncmp(ctx->p, "false", 5) == 0) {
      ctx->p += 5;
      ctx->col += 5;
      rc = cdd_json_value_init_boolean(0, &val);
      if (rc != CDD_C_SUCCESS)
        return rc;
      break;
    }
    return CDD_C_ERROR_PARSE;
  }
  case 110: {
    if (strncmp(ctx->p, "null", 4) == 0) {
      ctx->p += 4;
      ctx->col += 4;
      rc = cdd_json_value_init_null(&val);
      if (rc != CDD_C_SUCCESS)
        return rc;
      break;
    }
    return CDD_C_ERROR_PARSE;
  }
  case 45:
  case 48:
  case 49:
  case 50:
  case 51:
  case 52:
  case 53:
  case 54:
  case 55:
  case 56:
  case 57: {
    const char *p_cur = ctx->p;
    rc = cdd_json_parse_number(&p_cur, &val);
    if (rc != CDD_C_SUCCESS) {
      ctx->col += (size_t)(p_cur - ctx->p);
      ctx->p = p_cur;
      return rc;
    }
    ctx->col += (size_t)(p_cur - ctx->p);
    ctx->p = p_cur;
    break;
  }
  default: {
    return cdd_c_keep_err(CDD_C_ERROR_PARSE, rc_dom);
  }
  }
  val->src_line = tok_line;
  val->src_col = tok_col;
  val->src_offset = tok_offset;
  *out = val;
  return rc_dom;
}

/**
 * @brief Populates line, column, and byte offset diagnostics for a parse
 * failure cursor position.
 *
 * @param[in] start Beginning of the JSON input string.
 * @param[in] cur Position where parsing failed.
 * @param[out] err_out Output diagnostics struct.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t
cdd_json_fill_parse_error(const char *start, const char *cur,
                          struct cdd_json_parse_error *err_out) {
  const char *p;
  size_t line = 1;
  size_t col = 1;
  if (!err_out)
    return CDD_C_SUCCESS;
  for (p = start; p < cur; ++p) {
    if (*p == 10) {
      line++;
      col = 1;
    } else {
      col++;
    }
  }
  err_out->line = line;
  err_out->column = col;
  err_out->byte_offset = (size_t)(cur - start);
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_parse_string_ex(const char *str, JSON_Value **out,
                                       struct cdd_json_parse_error *err_out) {
  struct cdd_json_parse_ctx ctx;
  JSON_Value *val = NULL;
  cdd_c_error_t rc;
  if (err_out) {
    err_out->line = 0;
    err_out->column = 0;
    err_out->byte_offset = 0;
  }
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (!str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  ctx.start = str;
  ctx.p = str;
  ctx.line = 1;
  ctx.col = 1;
  if ((unsigned char)ctx.p[0] == 0xEF && (unsigned char)ctx.p[1] == 0xBB &&
      (unsigned char)ctx.p[2] == 0xBF) {
    ctx.p += 3;
    ctx.col += 3;
  }
  rc = cdd_json_parse_value(&ctx, 0, NULL, &val);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_fill_parse_error(str, ctx.p, err_out));
  }
  rc = cdd_json_skip_ws_ctx(&ctx);
  if (*ctx.p != 0) {
    return cdd_c_keep_err(
        CDD_C_ERROR_PARSE,
        cdd_c_keep_err(rc, cdd_c_keep_err(cdd_json_value_free(val),
                                          cdd_json_fill_parse_error(str, ctx.p,
                                                                    err_out))));
  }

  *out = val;
  return rc;
}

cdd_c_error_t cdd_json_parse_string(const char *str, JSON_Value **out) {
  return cdd_json_parse_string_ex(str, out, NULL);
}

cdd_c_error_t cdd_json_parse_buffer(const char *buf, size_t len,
                                    JSON_Value **out) {
  char *copy = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (!buf)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_strndup(buf, len, &copy);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_parse_string(copy, out);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_dealloc_free(copy));
  }
  return cdd_json_dealloc_free(copy);
}

/**
 * @brief Strips C/C++ comments from a JSON string, replacing comment bytes with
 * spaces (preserving newlines) so line, column, and byte offsets remain intact.
 *
 * @param[in] str Input JSON text.
 * @param[out] out_cleaned Newly allocated cleaned string.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_preprocess_source(const char *str,
                                                char **out_cleaned) {
  size_t len, i = 0, oi = 0;
  char *cleaned = NULL;
  int in_str = 0;
  cdd_c_error_t rc;
  *out_cleaned = NULL;
  len = strlen(str);
  rc = cdd_json_alloc_fn(len + 1, (void **)&cleaned);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (i < len) {
    if (in_str) {
      if (str[i] == 92 && i + 1 < len) {
        cleaned[oi++] = str[i++];
        cleaned[oi++] = str[i++];
        continue;
      }
      if (str[i] == 34)
        in_str = 0;
      cleaned[oi++] = str[i++];
    } else {
      if (str[i] == 34) {
        in_str = 1;
        cleaned[oi++] = str[i++];
      } else if (str[i] == 47 && i + 1 < len && str[i + 1] == 47) {
        cleaned[oi++] = ' ';
        cleaned[oi++] = ' ';
        i += 2;
        while (i < len && str[i] != 10) {
          cleaned[oi++] = ' ';
          i++;
        }
      } else if (str[i] == 47 && i + 1 < len && str[i + 1] == 42) {
        cleaned[oi++] = ' ';
        cleaned[oi++] = ' ';
        i += 2;
        while (i + 1 < len && !(str[i] == 42 && str[i + 1] == 47)) {
          cleaned[oi++] = (str[i] == 10) ? (char)10 : ' ';
          i++;
        }
        if (i + 1 >= len) {
          return cdd_c_keep_err(CDD_C_ERROR_PARSE,
                                cdd_json_dealloc_free(cleaned));
        }
        cleaned[oi++] = ' ';
        cleaned[oi++] = ' ';
        i += 2;
      } else {
        cleaned[oi++] = str[i++];
      }
    }
  }
  cleaned[oi] = 0;
  *out_cleaned = cleaned;
  return CDD_C_SUCCESS;
}

cdd_c_error_t
cdd_json_parse_string_with_options(const char *str,
                                   const struct cdd_json_parse_options *options,
                                   JSON_Value **out) {
  char *cleaned = NULL;
  const char *src;
  struct cdd_json_parse_ctx ctx;
  JSON_Value *val = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t rc_ws = CDD_C_SUCCESS;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  cdd_c_error_t rc_clean = CDD_C_SUCCESS;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (!str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (!options) {
    return cdd_json_parse_string(str, out);
  }
  if (options->allow_comments) {
    rc = cdd_json_preprocess_source(str, &cleaned);
    if (rc != CDD_C_SUCCESS)
      return rc;
    src = cleaned;
  } else {
    src = str;
  }
  ctx.start = src;
  ctx.p = src;
  ctx.line = 1;
  ctx.col = 1;
  if ((unsigned char)ctx.p[0] == 0xEF && (unsigned char)ctx.p[1] == 0xBB &&
      (unsigned char)ctx.p[2] == 0xBF) {
    ctx.p += 3;
    ctx.col += 3;
  }
  rc = cdd_json_parse_value(&ctx, 0, options, &val);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc_ws = cdd_json_skip_ws_ctx(&ctx);
  if (*ctx.p != 0) {
    rc_free = cdd_json_value_free(val);
    rc = CDD_C_ERROR_PARSE;
    goto cleanup;
  }
  *out = val;
cleanup:
  if (cleaned) {
    rc_clean = cdd_json_dealloc_free(cleaned);
  }
  return cdd_c_keep_err(
      rc, cdd_c_keep_err(rc_ws, cdd_c_keep_err(rc_free, rc_clean)));
}

cdd_c_error_t cdd_json_parse_string_with_comments(const char *str,
                                                  JSON_Value **out) {
  struct cdd_json_parse_options opts;
  opts.allow_comments = 1;
  opts.allow_trailing_commas = 1;
  opts.reject_duplicate_keys = 0;
  opts.max_depth = 0;
  return cdd_json_parse_string_with_options(str, &opts, out);
}

cdd_c_error_t cdd_json_parse_file(const char *filename, JSON_Value **out) {
  FILE *fp = NULL;
  long fsize;
  size_t read_bytes;
  char *buf = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (!filename)
    return CDD_C_ERROR_INVALID_ARGUMENT;
#if defined(_MSC_VER)
  if (fopen_s(&fp, filename, "rb") != 0 || !fp)
    return CDD_C_ERROR_IO;
#else
  fp = fopen(filename, "rb");
  if (!fp)
    return CDD_C_ERROR_IO;
#endif
  fseek(fp, 0, SEEK_END);
  fsize = ftell(fp);
  fseek(fp, 0, SEEK_SET);
  rc = cdd_json_alloc_fn((size_t)fsize + 1, (void **)&buf);
  if (rc != CDD_C_SUCCESS) {
    fclose(fp);
    return rc;
  }
  read_bytes = fread(buf, 1, (size_t)fsize, fp);
  fclose(fp);
  buf[read_bytes] = 0;
  rc = cdd_json_parse_string(buf, out);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_dealloc_free(buf));
  }
  return cdd_json_dealloc_free(buf);
}

cdd_c_error_t cdd_json_ndjson_parse_line(const char *line, JSON_Value **out) {
  size_t len;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (!line)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  len = strlen(line);
  while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
    --len;
  if (len == 0)
    return CDD_C_ERROR_PARSE;
  return cdd_json_parse_buffer(line, len, out);
}

cdd_c_error_t cdd_json_ndjson_parse_string(const char *ndjson_str,
                                           JSON_Value **out_array) {
  JSON_Value *arr_val = NULL;
  const char *p;
  cdd_c_error_t rc;
  if (!out_array)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_array = NULL;
  if (!ndjson_str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_array(&arr_val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  p = ndjson_str;
  while (*p != '\0') {
    const char *nl = strchr(p, '\n');
    size_t line_len = nl ? (size_t)(nl - p) : strlen(p);
    size_t s = 0;
    while (line_len > 0 && p[line_len - 1] == '\r')
      --line_len;
    while (s < line_len && (p[s] == ' ' || p[s] == '\t'))
      ++s;
    if (s < line_len) {
      JSON_Value *item = NULL;
      rc = cdd_json_parse_buffer(p + s, line_len - s, &item);
      if (rc != CDD_C_SUCCESS) {
        return (cdd_c_error_t)((int)rc | (int)cdd_json_value_free(arr_val));
      }
      rc = cdd_json_array_append_value(arr_val->array_val, item);
      if (rc != CDD_C_SUCCESS) {
        return (cdd_c_error_t)((int)rc | (int)cdd_json_value_free(item) |
                               (int)cdd_json_value_free(arr_val));
      }
    }
    if (!nl)
      break;
    p = nl + 1;
  }
  *out_array = arr_val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_push_parser_init(struct cdd_json_push_parser *parser) {
  if (!parser)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  memset(parser, 0, sizeof(*parser));
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_push_parser_feed(struct cdd_json_push_parser *parser,
                                        const char *chunk, size_t chunk_len) {
  size_t i;
  if (!parser || (!chunk && chunk_len > 0))
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (chunk_len == 0)
    return CDD_C_SUCCESS;
  for (i = 0; i < chunk_len; ++i) {
    char c = chunk[i];
    if (parser->in_string) {
      if (parser->in_escape) {
        parser->in_escape = 0;
      } else if (c == '\\') {
        parser->in_escape = 1;
      } else if (c == '"') {
        parser->in_string = 0;
      } else if ((unsigned char)c < 0x20U) {
        return CDD_C_ERROR_PARSE;
      }
    } else if (c == '"') {
      parser->in_string = 1;
    } else if (c == '{' || c == '[') {
      if ((size_t)parser->depth < sizeof(parser->stack))
        parser->stack[parser->depth] = c;
      parser->depth++;
    } else if (c == '}' || c == ']') {
      char expected = (c == '}') ? '{' : '[';
      if (parser->depth <= 0 ||
          ((size_t)(parser->depth - 1) < sizeof(parser->stack) &&
           parser->stack[parser->depth - 1] != expected)) {
        return CDD_C_ERROR_PARSE;
      }
      parser->depth--;
    }
  }
  if (parser->len + chunk_len + 1 > parser->cap) {
    size_t ncap = parser->cap * 2 + chunk_len + 64;
    char *nbuf = NULL;
    cdd_c_error_t rc = cdd_json_alloc_fn(ncap, (void **)&nbuf);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (parser->buf) {
      memcpy(nbuf, parser->buf, parser->len);
      rc = cdd_json_dealloc_free(parser->buf);
    }
    parser->buf = nbuf;
    parser->cap = ncap;
  }
  memcpy(parser->buf + parser->len, chunk, chunk_len);
  parser->len += chunk_len;
  parser->buf[parser->len] = '\0';
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_push_parser_finish(struct cdd_json_push_parser *parser,
                                          JSON_Value **out) {
  cdd_c_error_t rc;
  cdd_c_error_t rc_free;
  if (!parser || !out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (!parser->buf || parser->len == 0)
    return CDD_C_ERROR_PARSE;
  rc = cdd_json_parse_buffer(parser->buf, parser->len, out);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_push_parser_free(parser));
  }
  rc_free = cdd_json_push_parser_free(parser);
  return rc_free;
}

cdd_c_error_t cdd_json_push_parser_free(struct cdd_json_push_parser *parser) {
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (!parser)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (parser->buf) {
    rc = cdd_json_dealloc_free(parser->buf);
    parser->buf = NULL;
  }
  memset(parser, 0, sizeof(*parser));
  return rc;
}
