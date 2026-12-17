/**
 * @file json_dom_query.c
 * @brief RFC 6901 JSON Pointer lookup and RFC 9535 JSONPath query evaluation.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json_dom_internal.h"
/* clang-format on */

/* --- RFC 6901 JSON Pointer & RFC 9535 JSONPath --- */

cdd_c_error_t cdd_json_pointer_unescape(const char *in, size_t len,
                                        char **out_token) {
  size_t i, j = 0;
  char *out = NULL;
  cdd_c_error_t rc;
  if (!out_token)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_token = NULL;
  if (!in)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_ctx_alloc_fn(len + 1, (void **)&out);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (i = 0; i < len; ++i) {
    if (in[i] == '~' && i + 1 < len) {
      if (in[i + 1] == '0') {
        out[j++] = '~';
        i++;
        continue;
      }
      if (in[i + 1] == '1') {
        out[j++] = '/';
        i++;
        continue;
      }
    }
    out[j++] = in[i];
  }
  out[j] = '\0';
  *out_token = out;
  return CDD_C_SUCCESS;
}

/* Validates RFC 6901 tilde escapes and unescapes a pointer token. */
cdd_c_error_t cdd_json_pointer_unescape_strict(const char *in, size_t len,
                                               char **out_token) {
  size_t k;
  for (k = 0; k < len; ++k) {
    if (in[k] == '~') {
      if (k + 1 >= len || (in[k + 1] != '0' && in[k + 1] != '1'))
        return CDD_C_ERROR_INVALID_ARGUMENT;
      ++k;
    }
  }
  return cdd_json_pointer_unescape(in, len, out_token);
}

/* Frees a token allocated by cdd_json_pointer_unescape. */
cdd_c_error_t cdd_json_pointer_token_free(char *tok) {
  return cdd_json_ctx_dealloc_free(tok);
}

cdd_c_error_t cdd_json_pointer_escape(const char *token, char *out_buf,
                                      size_t buf_sz) {
  size_t i = 0;
  size_t pos = 0;
  if (!token || !out_buf || buf_sz == 0)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  while (token[i] != '\0') {
    if (token[i] == '~') {
      if (pos + 2 >= buf_sz)
        return CDD_C_ERROR_INVALID_ARGUMENT;
      out_buf[pos++] = '~';
      out_buf[pos++] = '0';
    } else if (token[i] == '/') {
      if (pos + 2 >= buf_sz)
        return CDD_C_ERROR_INVALID_ARGUMENT;
      out_buf[pos++] = '~';
      out_buf[pos++] = '1';
    } else {
      if (pos + 1 >= buf_sz)
        return CDD_C_ERROR_INVALID_ARGUMENT;
      out_buf[pos++] = token[i];
    }
    ++i;
  }
  out_buf[pos] = '\0';
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_pointer_get(const JSON_Value *root, const char *pointer,
                                   const JSON_Value **out_val) {
  const JSON_Value *cur;
  const char *p;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  if (!out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_val = NULL;
  if (!root || !pointer)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  p = pointer;
  if (*p == '#')
    p++;
  if (*p == '\0') {
    *out_val = root;
    return CDD_C_SUCCESS;
  }
  if (*p != '/')
    return CDD_C_ERROR_INVALID_ARGUMENT;
  cur = root;
  while (*p == '/') {
    const char *slash;
    size_t seg_len;
    char *token = NULL;
    cdd_c_error_t rc;
    p++;
    slash = strchr(p, '/');
    seg_len = slash ? (size_t)(slash - p) : strlen(p);
    rc = cdd_json_pointer_unescape_strict(p, seg_len, &token);
    if (rc != CDD_C_SUCCESS)
      return (cdd_c_error_t)((int)rc | (int)rc_free);
    if (cur->type == JSONObject) {
      JSON_Value *child = NULL;
      rc = cdd_json_object_get_value(cur->object_val, token, &child);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            rc, cdd_c_keep_err(rc_free, cdd_json_pointer_token_free(token)));
      }
      cur = child;
    } else if (cur->type == JSONArray) {
      char *endp = NULL;
      unsigned long idx;
      if (token[0] == '\0' || (token[0] == '0' && token[1] != '\0')) {
        return (cdd_c_error_t)((int)CDD_C_ERROR_NOT_FOUND | (int)rc_free |
                               (int)cdd_json_pointer_token_free(token));
      }
      idx = strtoul(token, &endp, 10);
      if (*endp != '\0' || idx >= cur->array_val->count) {
        return (cdd_c_error_t)((int)CDD_C_ERROR_NOT_FOUND | (int)rc_free |
                               (int)cdd_json_pointer_token_free(token));
      }
      cur = cur->array_val->items[idx];
    } else {
      return (cdd_c_error_t)((int)CDD_C_ERROR_NOT_FOUND | (int)rc_free |
                             (int)cdd_json_pointer_token_free(token));
    }
    rc_free =
        (cdd_c_error_t)((int)rc_free | (int)cdd_json_pointer_token_free(token));
    p += seg_len;
  }
  *out_val = cur;
  return rc_free;
}

/**
 * @brief Looks up a property `kstart[0..klen-1]` on an object element.
 *
 * @param[in] elem Candidate JSON_Value element.
 * @param[in] kstart Property name start.
 * @param[in] klen Property name length.
 * @param[out] out_fval Resolved property value (or NULL if missing).
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cdd_json_filter_lookup_prop(const JSON_Value *elem,
                                                 const char *kstart,
                                                 size_t klen,
                                                 const JSON_Value **out_fval) {
  size_t ki;
  const JSON_Value *src = elem;
  *out_fval = NULL;
  if (src->type != JSONObject)
    return CDD_C_SUCCESS;
  for (ki = 0; ki < src->object_val->count; ++ki) {
    size_t nlen = src->object_val->name_lens[ki];
    if (nlen == klen && memcmp(src->object_val->names[ki], kstart, klen) == 0) {
      *out_fval = src->object_val->values[ki];
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a single- or double-quoted JSONPath string literal, handling
 * `\'`, `\"`, `\\`, `\n`, `\r`, `\t`, `\b`, `\f`, and `\/` escapes.
 *
 * @param[in,out] cursor Pointer to the opening quote (`'` or `"`). Advanced
 * past the closing quote on success.
 * @param[out] out_str Newly allocated unescaped string via
 * `cdd_json_ctx_alloc_fn`.
 * @param[out] out_len Output byte length.
 * @return CDD_C_SUCCESS, CDD_C_ERROR_INVALID_ARGUMENT, or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t cdd_json_parse_jp_quoted(const char **cursor,
                                              char **out_str, size_t *out_len) {
  const char *p = *cursor;
  char quote;
  const char *scan;
  size_t max_len = 0;
  char *buf = NULL;
  size_t oi = 0;
  cdd_c_error_t rc;
  quote = *p++;
  scan = p;
  while (*scan != '\0' && *scan != quote) {
    if (*scan == '\\') {
      ++scan;
      if (*scan == '\0')
        return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    ++scan;
    ++max_len;
  }
  if (*scan != quote)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_ctx_alloc_fn(max_len + 1, (void **)&buf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (*p != quote) {
    if (*p == '\\') {
      ++p;
      if (*p == 'n') {
        buf[oi++] = '\n';
        ++p;
      } else if (*p == 'r') {
        buf[oi++] = '\r';
        ++p;
      } else if (*p == 't') {
        buf[oi++] = '\t';
        ++p;
      } else if (*p == 'b') {
        buf[oi++] = '\b';
        ++p;
      } else if (*p == 'f') {
        buf[oi++] = '\f';
        ++p;
      } else if (*p == 'u') {
        unsigned int cp = 0;
        ++p;
        rc = cdd_json_parse_hex4(p, &cp);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(
              CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_c_keep_err(rc, cdd_json_pointer_token_free(buf)));
        }
        p += 4;
        if (cp >= 0xD800 && cp <= 0xDBFF) {
          unsigned int low = 0;
          if (p[0] != '\\' || p[1] != 'u') {
            return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                                  cdd_json_pointer_token_free(buf));
          }
          rc = cdd_json_parse_hex4(p + 2, &low);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(
                CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_c_keep_err(rc, cdd_json_pointer_token_free(buf)));
          }
          if (low < 0xDC00 || low > 0xDFFF) {
            return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                                  cdd_json_pointer_token_free(buf));
          }
          cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
          p += 6;
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
          return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                                cdd_json_pointer_token_free(buf));
        }
        if (cp <= 0x7F) {
          buf[oi++] = (char)cp;
        } else if (cp <= 0x7FF) {
          buf[oi++] = (char)(0xC0 | ((cp >> 6) & 0x1F));
          buf[oi++] = (char)(0x80 | (cp & 0x3F));
        } else if (cp <= 0xFFFF) {
          buf[oi++] = (char)(0xE0 | ((cp >> 12) & 0x0F));
          buf[oi++] = (char)(0x80 | ((cp >> 6) & 0x3F));
          buf[oi++] = (char)(0x80 | (cp & 0x3F));
        } else {
          buf[oi++] = (char)(0xF0 | ((cp >> 18) & 0x07));
          buf[oi++] = (char)(0x80 | ((cp >> 12) & 0x3F));
          buf[oi++] = (char)(0x80 | ((cp >> 6) & 0x3F));
          buf[oi++] = (char)(0x80 | (cp & 0x3F));
        }
      } else {
        buf[oi++] = *p++;
      }
    } else {
      buf[oi++] = *p++;
    }
  }
  buf[oi] = '\0';
  *cursor = p + 1;
  *out_str = buf;
  *out_len = oi;
  return CDD_C_SUCCESS;
}

/**
 * @brief Skips spaces and horizontal tabs in a filter expression cursor.
 *
 * @param[in,out] cursor Filter cursor.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cdd_json_filter_skip_ws(const char **cursor) {
  while (**cursor == ' ' || **cursor == '\t')
    (*cursor)++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up `key[0..klen-1]` on `elem` and frees `key`.
 *
 * @param[in] elem Candidate JSON_Value element.
 * @param[in] key Owned key string to free.
 * @param[in] klen Byte length of `key`.
 * @param[out] out_fval Resolved property value (or NULL if missing).
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t
cdd_json_filter_lookup_prop_free_key(const JSON_Value *elem, char *key,
                                     size_t klen, const JSON_Value **out_fval) {
  size_t ki;
  *out_fval = NULL;
  if (elem->type == JSONObject) {
    for (ki = 0; ki < elem->object_val->count; ++ki) {
      if (elem->object_val->name_lens[ki] == klen &&
          memcmp(elem->object_val->names[ki], key, klen) == 0) {
        *out_fval = elem->object_val->values[ki];
        break;
      }
    }
  }
  return cdd_json_pointer_token_free(key);
}

/**
 * @brief Executes a single `.` or `[` step inside
 * `cdd_json_filter_resolve_path`.
 *
 * @param[in,out] io_cur Current resolved node (or NULL).
 * @param[in,out] io_p Cursor positioned at `.` or `[`.
 * @return CDD_C_SUCCESS, CDD_C_ERROR_INVALID_ARGUMENT, or
 * CDD_C_ERROR_NOT_SUPPORTED.
 */
static cdd_c_error_t cdd_json_filter_resolve_step(const JSON_Value **io_cur,
                                                  const char **io_p) {
  const char *p = *io_p;
  cdd_c_error_t rc;
  if (*p == '.') {
    const char *kstart;
    size_t klen = 0;
    ++p;
    kstart = p;
    while (!strchr(".[]() \t=!<>|&,", *p)) {
      ++p;
      ++klen;
    }
    if (klen == 0 || *p == '(')
      return CDD_C_ERROR_NOT_SUPPORTED;
    *io_p = p;
    if (*io_cur) {
      return cdd_json_filter_lookup_prop(*io_cur, kstart, klen, io_cur);
    }
    return CDD_C_SUCCESS;
  }
  ++p;
  rc = cdd_json_filter_skip_ws(&p);
  if (*p == 39 || *p == '"') {
    char *key = NULL;
    size_t klen = 0;
    cdd_c_error_t qrc = cdd_json_parse_jp_quoted(&p, &key, &klen);
    if (qrc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(qrc, rc);
    }
    qrc = cdd_json_filter_skip_ws(&p);
    if (*p != ']') {
      return cdd_c_keep_err(
          CDD_C_ERROR_INVALID_ARGUMENT,
          cdd_c_keep_err(qrc, cdd_json_pointer_token_free(key)));
    }
    *io_p = p + 1;
    if (*io_cur) {
      return cdd_c_keep_err(
          rc, cdd_json_filter_lookup_prop_free_key(*io_cur, key, klen, io_cur));
    }
    return cdd_c_keep_err(rc, cdd_json_pointer_token_free(key));
  }
  if (*p == '-' || (*p >= '0' && *p <= '9')) {
    char *endp = NULL;
    long idx = strtol(p, &endp, 10);
    cdd_c_error_t qrc;
    if (endp == p)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    p = endp;
    qrc = cdd_json_filter_skip_ws(&p);
    if (*p != ']') {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, qrc);
    }
    *io_p = p + 1;
    if (*io_cur) {
      if ((*io_cur)->type == JSONArray) {
        long cnt = (long)(*io_cur)->array_val->count;
        long eff = idx < 0 ? cnt + idx : idx;
        *io_cur = (eff >= 0 && eff < cnt)
                      ? (*io_cur)->array_val->items[(size_t)eff]
                      : NULL;
      } else {
        *io_cur = NULL;
      }
    }
    return CDD_C_SUCCESS;
  }
  return CDD_C_ERROR_INVALID_ARGUMENT;
}

/**
 * @brief Resolves a relative (`@...`) or root (`$...`) path inside a filter
 * expression.
 *
 * @param[in] base Base node (`elem` for `@`, `root` for `$`; NULL for syntax
 * validation).
 * @param[in,out] cursor Cursor pointing at `.` or `[` after `@` or `$`.
 * @param[out] out_fval Resolved JSON_Value (or NULL if not found).
 * @return CDD_C_SUCCESS, CDD_C_ERROR_INVALID_ARGUMENT, or
 * CDD_C_ERROR_NOT_SUPPORTED.
 */
static cdd_c_error_t cdd_json_filter_resolve_path(const JSON_Value *base,
                                                  const char **cursor,
                                                  const JSON_Value **out_fval) {
  const char *p = *cursor;
  const JSON_Value *cur = base;
  int steps = 0;
  *out_fval = NULL;
  while (*p == '.' || *p == '[') {
    cdd_c_error_t rc = cdd_json_filter_resolve_step(&cur, &p);
    if (rc != CDD_C_SUCCESS)
      return rc;
    ++steps;
  }
  if (steps == 0)
    return CDD_C_ERROR_NOT_SUPPORTED;
  *cursor = p;
  *out_fval = cur;
  return CDD_C_SUCCESS;
}

/**
 * @brief Evaluates relational operator `op` (1: ==, 2: !=, 3: <=, 4: <, 5: >=,
 * 6: >) on two doubles.
 *
 * @param[in] op Operator code (1..6).
 * @param[in] lhs Left operand.
 * @param[in] rhs Right operand.
 * @return 1 if true, 0 otherwise.
 */
static int cdd_json_double_op_cmp(int op, double lhs, double rhs) {
  if (op == 1)
    return lhs == rhs;
  if (op == 2)
    return lhs != rhs;
  if (op == 3)
    return lhs <= rhs;
  if (op == 4)
    return lhs < rhs;
  if (op == 5)
    return lhs >= rhs;
  return lhs > rhs;
}

/**
 * @brief Evaluates a `match` or `search` I-Regexp filter call (or validates
 * syntax when `elem` is NULL) and frees `pat_owned`.
 *
 * @param[in] fn_kind 2 for `match`, 3 for `search`.
 * @param[in] pat_owned Owned pattern string to free.
 * @param[in] pat_len Pattern byte length.
 * @param[in] elem Candidate JSON_Value element (or NULL for syntax pass).
 * @param[in] fval Resolved target value (or NULL).
 * @param[out] out_res Output match flag (1 or 0).
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
cdd_json_eval_filter_regex_owned(int fn_kind, char *pat_owned, size_t pat_len,
                                 const JSON_Value *elem, const JSON_Value *fval,
                                 int *out_res) {
  int dummy_m = 0;
  const char *s_val = "";
  size_t s_len = 0;
  int *target_res = &dummy_m;
  cdd_c_error_t rc;
  if (elem) {
    if (!fval || fval->type != JSONString) {
      return cdd_json_pointer_token_free(pat_owned);
    }
    s_val = fval->string_val;
    s_len = fval->string_len;
    target_res = out_res;
  }
  if (fn_kind == 2) {
    rc = cdd_json_iregexp_exec(pat_owned, pat_len, s_val, s_len, 0, 1,
                               target_res);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_pointer_token_free(pat_owned));
    }
    return cdd_json_pointer_token_free(pat_owned);
  }
  rc = cdd_json_iregexp_search(pat_owned, pat_len, s_val, s_len, target_res);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_pointer_token_free(pat_owned));
  }
  return cdd_json_pointer_token_free(pat_owned);
}

/**
 * @brief Evaluates a single atomic filter predicate against `elem` (or
 * validates syntax when `elem` is NULL).
 *
 * @param[in] root Root document node for `$` references.
 * @param[in] elem Candidate JSON_Value element (NULL for syntax-only pass).
 * @param[in,out] cursor Filter expression cursor.
 * @param[out] out_res Output 1 if matched, 0 otherwise.
 * @return CDD_C_SUCCESS, CDD_C_ERROR_INVALID_ARGUMENT, or
 * CDD_C_ERROR_NOT_SUPPORTED.
 */
static cdd_c_error_t cdd_json_eval_filter_atom(const JSON_Value *root,
                                               const JSON_Value *elem,
                                               const char **cursor,
                                               int *out_res) {
  const char *p = *cursor;
  const JSON_Value *fval = NULL;
  int fn_kind = 0; /* 0:none, 1:length/count, 2:match, 3:search, 4:value */
  int op = 0;      /* 0:existence, 1:==, 2:!=, 3:<=, 4:<, 5:>=, 6:> */
  JSON_Value_Type rhs_type = JSONError;
  char *rhs_str_owned = NULL;
  const char *rhs_str = NULL;
  size_t rhs_len = 0;
  double rhs_num = 0.0;
  int rhs_bool = 0;
  cdd_c_error_t rc;
  cdd_c_error_t rc_ws;
  cdd_c_error_t rc_ws2;
  cdd_c_error_t rc_ws3;

  *out_res = 0;
  rc_ws = cdd_json_filter_skip_ws(&p);

  if (strncmp(p, "length(@", 8) == 0 || strncmp(p, "count(@", 7) == 0 ||
      strncmp(p, "value(@", 7) == 0) {
    cdd_c_error_t rc_p;
    fn_kind = (p[0] == 'v') ? 4 : 1;
    p += (p[0] == 'l') ? 8 : 7;
    rc = cdd_json_filter_resolve_path(elem, &p, &fval);
    if (rc != CDD_C_SUCCESS) {
      return (CDD_C_ERROR_NOT_SUPPORTED == rc)
                 ? cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc_ws)
                 : cdd_c_keep_err(rc, rc_ws);
    }
    rc_p = cdd_json_filter_skip_ws(&p);
    if (*p != ')') {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc_p);
    }
    ++p;
  } else if (strncmp(p, "match(@", 7) == 0 || strncmp(p, "search(@", 8) == 0) {
    char *pat_owned = NULL;
    size_t pat_len = 0;
    cdd_c_error_t rc_c1, rc_c2, rc_c3;
    fn_kind = (p[0] == 'm') ? 2 : 3;
    p += (fn_kind == 2) ? 7 : 8;
    rc = cdd_json_filter_resolve_path(elem, &p, &fval);
    if (rc != CDD_C_SUCCESS) {
      return (CDD_C_ERROR_NOT_SUPPORTED == rc) ? CDD_C_ERROR_INVALID_ARGUMENT
                                               : rc;
    }
    rc_c1 = cdd_json_filter_skip_ws(&p);
    if (*p != ',') {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc_c1);
    }
    ++p;
    rc_c2 = cdd_json_filter_skip_ws(&p);
    if (*p != 39 && *p != '"') {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc_c2);
    }
    rc = cdd_json_parse_jp_quoted(&p, &pat_owned, &pat_len);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc_c3 = cdd_json_filter_skip_ws(&p);
    if (*p != ')') {
      return cdd_c_keep_err(
          CDD_C_ERROR_INVALID_ARGUMENT,
          cdd_c_keep_err(rc_c3, cdd_json_pointer_token_free(pat_owned)));
    }
    ++p;
    *cursor = p;
    return cdd_json_eval_filter_regex_owned(fn_kind, pat_owned, pat_len, elem,
                                            fval, out_res);
  } else if (p[0] == '@' && (p[1] == '.' || p[1] == '[')) {
    ++p;
    rc = cdd_json_filter_resolve_path(elem, &p, &fval);
    if (rc != CDD_C_SUCCESS)
      return rc;
  } else {
    return CDD_C_ERROR_NOT_SUPPORTED;
  }

  rc_ws2 = cdd_json_filter_skip_ws(&p);
  if ((fn_kind == 0 || fn_kind == 4) &&
      (*p == ')' || *p == ']' || strncmp(p, "&&", 2) == 0 ||
       strncmp(p, "||", 2) == 0)) {
    *cursor = p;
    if (elem) {
      *out_res = (fval != NULL) ? 1 : 0;
    }
    return rc_ws2;
  }
  if (strncmp(p, "==", 2) == 0) {
    op = 1;
    p += 2;
  } else if (strncmp(p, "!=", 2) == 0) {
    op = 2;
    p += 2;
  } else if (strncmp(p, "<=", 2) == 0) {
    op = 3;
    p += 2;
  } else if (*p == '<') {
    op = 4;
    p += 1;
  } else if (strncmp(p, ">=", 2) == 0) {
    op = 5;
    p += 2;
  } else if (*p == '>') {
    op = 6;
    p += 1;
  } else {
    return CDD_C_ERROR_NOT_SUPPORTED;
  }
  rc_ws3 = cdd_json_filter_skip_ws(&p);
  if (*p == 39 || *p == '"') {
    rc = cdd_json_parse_jp_quoted(&p, &rhs_str_owned, &rhs_len);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, rc_ws3);
    }
    rhs_type = JSONString;
    rhs_str = rhs_str_owned;
  } else if (*p == '-' || (*p >= '0' && *p <= '9')) {
    char *endp = NULL;
    rhs_num = strtod(p, &endp);
    if (endp == p)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rhs_type = JSONNumber;
    p = endp;
  } else if (strncmp(p, "true", 4) == 0) {
    rhs_type = JSONBoolean;
    rhs_bool = 1;
    p += 4;
  } else if (strncmp(p, "false", 5) == 0) {
    rhs_type = JSONBoolean;
    rhs_bool = 0;
    p += 5;
  } else if (strncmp(p, "null", 4) == 0) {
    rhs_type = JSONNull;
    p += 4;
  } else if ((p[0] == '$' || p[0] == '@') && (p[1] == '.' || p[1] == '[')) {
    const JSON_Value *rval = NULL;
    const JSON_Value *rhs_base = (p[0] == '$') ? root : elem;
    ++p;
    rc = cdd_json_filter_resolve_path(rhs_base, &p, &rval);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rval) {
      rhs_type = rval->type;
      if (rval->type == JSONString) {
        rhs_str = rval->string_val;
        rhs_len = rval->string_len;
      } else if (rval->type == JSONNumber) {
        rhs_num = rval->number_val;
      } else if (rval->type == JSONBoolean) {
        rhs_bool = rval->boolean_val != 0;
      }
    }
  } else {
    return CDD_C_ERROR_NOT_SUPPORTED;
  }
  *cursor = p;
  if (!elem) {
    if (rhs_str_owned) {
      return cdd_json_pointer_token_free(rhs_str_owned);
    }
    return CDD_C_SUCCESS;
  }

  {
    int matched = 0;
    if (fval) {
      if (fn_kind == 1) {
        if (rhs_type == JSONNumber) {
          if (fval->type == JSONString)
            matched =
                cdd_json_double_op_cmp(op, (double)fval->string_len, rhs_num);
          else if (fval->type == JSONArray)
            matched = cdd_json_double_op_cmp(op, (double)fval->array_val->count,
                                             rhs_num);
          else if (fval->type == JSONObject)
            matched = cdd_json_double_op_cmp(
                op, (double)fval->object_val->count, rhs_num);
        }
      } else if (rhs_type == JSONString && fval->type == JSONString) {
        int eq = (fval->string_len == rhs_len &&
                  memcmp(fval->string_val, rhs_str, rhs_len) == 0);
        matched = (op == 1) ? eq : !eq;
      } else if (rhs_type == JSONNumber && fval->type == JSONNumber) {
        matched = cdd_json_double_op_cmp(op, fval->number_val, rhs_num);
      } else if (rhs_type == JSONBoolean && fval->type == JSONBoolean) {
        int eq = ((fval->boolean_val != 0) == rhs_bool);
        matched = (op == 1) ? eq : !eq;
      } else if (rhs_type == JSONNull) {
        int eq = (fval->type == JSONNull);
        matched = (op == 1) ? eq : !eq;
      }
    }
    *out_res = matched ? 1 : 0;
  }
  if (rhs_str_owned) {
    return cdd_json_pointer_token_free(rhs_str_owned);
  }
  return CDD_C_SUCCESS;
}

static cdd_c_error_t cdd_json_eval_filter_expr(const JSON_Value *root,
                                               const JSON_Value *elem,
                                               const char **cursor,
                                               int *out_res);

/**
 * @brief Evaluates a unary or parenthesized filter factor.
 *
 * @param[in] root Root document node.
 * @param[in] elem Candidate JSON_Value element (or NULL for syntax check).
 * @param[in,out] cursor Filter expression cursor.
 * @param[out] out_res Output 1 if matched, 0 otherwise.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_eval_filter_unary(const JSON_Value *root,
                                                const JSON_Value *elem,
                                                const char **cursor,
                                                int *out_res) {
  const char *p = *cursor;
  int neg = 0;
  int sub = 0;
  cdd_c_error_t rc;
  while (*p == ' ' || *p == '\t' || *p == '!') {
    if (*p == '!')
      neg = !neg;
    ++p;
  }
  if (*p == '(') {
    cdd_c_error_t rc_ws;
    ++p;
    rc = cdd_json_eval_filter_expr(root, elem, &p, &sub);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc_ws = cdd_json_filter_skip_ws(&p);
    if (*p != ')') {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc_ws);
    }
    ++p;
  } else {
    rc = cdd_json_eval_filter_atom(root, elem, &p, &sub);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  *cursor = p;
  *out_res = neg ? !sub : sub;
  return CDD_C_SUCCESS;
}

/**
 * @brief Evaluates a compound RFC 9535 filter expression (`&&`, `||`) against
 * `elem`.
 *
 * @param[in] root Root document node.
 * @param[in] elem Candidate JSON_Value element (or NULL for syntax check).
 * @param[in,out] cursor Filter expression cursor.
 * @param[out] out_res Output 1 if matched, 0 otherwise.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_eval_filter_expr(const JSON_Value *root,
                                               const JSON_Value *elem,
                                               const char **cursor,
                                               int *out_res) {
  const char *p = *cursor;
  int lhs = 0;
  cdd_c_error_t rc;
  rc = cdd_json_eval_filter_unary(root, elem, &p, &lhs);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (;;) {
    int is_and;
    int rhs = 0;
    cdd_c_error_t rc_ws = cdd_json_filter_skip_ws(&p);
    if (strncmp(p, "&&", 2) != 0 && strncmp(p, "||", 2) != 0) {
      *cursor = p;
      *out_res = lhs;
      return rc_ws;
    }
    is_and = (p[0] == '&');
    p += 2;
    rc = cdd_json_eval_filter_unary(root, elem, &p, &rhs);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_and)
      lhs = (lhs && rhs) ? 1 : 0;
    else
      lhs = (lhs || rhs) ? 1 : 0;
  }
}

/**
 * @brief Evaluates an RFC 9535 filter selector `[?(...)]` against a JSONArray,
 * advancing `*cursor` past the closing `]`.
 *
 * @param[in] root Root JSON_Value document.
 * @param[in] arr_val Current JSON_Value (must be JSONArray to match).
 * @param[in,out] cursor Pointer to the character after `?` in the JSONPath.
 * @param[out] out_matched Output pointer receiving the first matched element.
 * @return CDD_C_SUCCESS on match, CDD_C_ERROR_NOT_FOUND if no element matches,
 * CDD_C_ERROR_NOT_SUPPORTED for unsupported filter syntax, or
 * CDD_C_ERROR_INVALID_ARGUMENT if malformed.
 */
static cdd_c_error_t
cdd_json_eval_filter_selector(const JSON_Value *root, const JSON_Value *arr_val,
                              const char **cursor,
                              const JSON_Value **out_matched) {
  const char *expr_start = *cursor;
  const char *p = expr_start;
  int dummy = 0;
  size_t i;
  cdd_c_error_t rc;
  cdd_c_error_t rc_ws;

  rc = cdd_json_eval_filter_expr(root, NULL, &p, &dummy);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc_ws = cdd_json_filter_skip_ws(&p);
  if (*p != ']') {
    return cdd_c_keep_err(CDD_C_ERROR_NOT_SUPPORTED, rc_ws);
  }
  *cursor = p + 1;

  if (arr_val->type != JSONArray)
    return CDD_C_ERROR_NOT_FOUND;

  for (i = 0; i < arr_val->array_val->count; ++i) {
    const JSON_Value *elem = arr_val->array_val->items[i];
    const char *ep = expr_start;
    int matched = 0;
    rc = cdd_json_eval_filter_expr(root, elem, &ep, &matched);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (matched) {
      *out_matched = elem;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_ERROR_NOT_FOUND;
}

/**
 * @brief Recursively searches a JSON_Value tree for the first node matching a
 * key name (or first child if `key` is `"*"`).
 *
 * @param[in] node Current node.
 * @param[in] key Key name or `"*"` for wildcard.
 * @param[out] out_found Output pointer receiving the first matched node.
 * @return CDD_C_SUCCESS if found, or CDD_C_ERROR_NOT_FOUND.
 */
static cdd_c_error_t
cdd_json_find_recursive_first(const JSON_Value *node, const char *key,
                              const JSON_Value **out_found) {
  size_t i, cnt;
  JSON_Value *const *items;
  if (node->type == JSONObject) {
    cnt = node->object_val->count;
    items = node->object_val->values;
  } else if (node->type == JSONArray) {
    cnt = node->array_val->count;
    items = node->array_val->items;
  } else {
    return CDD_C_ERROR_NOT_FOUND;
  }
  if (strcmp(key, "*") == 0) {
    if (cnt > 0) {
      *out_found = items[0];
      return CDD_C_SUCCESS;
    }
    return CDD_C_ERROR_NOT_FOUND;
  }
  if (node->type == JSONObject) {
    JSON_Value *child = NULL;
    cdd_c_error_t rc = cdd_json_object_get_value(node->object_val, key, &child);
    if (rc == CDD_C_SUCCESS) {
      *out_found = child;
      return rc;
    }
  }
  for (i = 0; i < cnt; ++i) {
    cdd_c_error_t rc = cdd_json_find_recursive_first(items[i], key, out_found);
    if (rc == CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_ERROR_NOT_FOUND;
}

/**
 * @brief Appends a deep copy of `node` into `arr`.
 *
 * @param[in,out] arr Target JSON_Array.
 * @param[in] node Node to copy and append.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_nodelist_append(JSON_Array *arr,
                                              const JSON_Value *node) {
  JSON_Value *copy = NULL;
  cdd_c_error_t rc = cdd_json_value_deep_copy(node, &copy);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_array_append_owned(arr, copy);
}

/**
 * @brief Appends a deep copy of `node[kstart..kstart+klen]` (if present on a
 * JSONObject) into `out_arr`.
 *
 * @param[in] node Candidate JSON_Value node.
 * @param[in] kstart Property name bytes.
 * @param[in] klen Property name byte length.
 * @param[in,out] out_arr Destination array.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_nodelist_append_prop(const JSON_Value *node,
                                                   const char *kstart,
                                                   size_t klen,
                                                   JSON_Array *out_arr) {
  if (node->type == JSONObject) {
    JSON_Value *child = NULL;
    cdd_c_error_t rc =
        cdd_json_object_getn_value(node->object_val, kstart, klen, &child);
    if (rc == CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_nodelist_append(out_arr, child));
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends all immediate children of `node` (if JSONObject or JSONArray)
 * to `out_arr`.
 *
 * @param[in] node Node whose children should be appended.
 * @param[in,out] out_arr Destination array.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_nodelist_append_children(const JSON_Value *node,
                                                       JSON_Array *out_arr) {
  size_t i, cnt;
  JSON_Value *const *items;
  if (node->type == JSONObject) {
    cnt = node->object_val->count;
    items = node->object_val->values;
  } else if (node->type == JSONArray) {
    cnt = node->array_val->count;
    items = node->array_val->items;
  } else {
    return CDD_C_SUCCESS;
  }
  for (i = 0; i < cnt; ++i) {
    cdd_c_error_t rc = cdd_json_nodelist_append(out_arr, items[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Recursively collects all descendants matching `key[0..key_len-1]` (or
 * all children if `key` is NULL) into `out_arr`.
 *
 * @param[in] node Current node.
 * @param[in] key Key bytes or NULL for wildcard.
 * @param[in] key_len Byte length of `key`.
 * @param[in,out] out_arr Output JSON_Array receiving deep copies.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_collect_recursive(const JSON_Value *node,
                                                const char *key, size_t key_len,
                                                JSON_Array *out_arr) {
  size_t i, cnt;
  JSON_Value *const *items;
  cdd_c_error_t rc;
  if (!key) {
    rc = cdd_json_nodelist_append_children(node, out_arr);
    if (rc != CDD_C_SUCCESS)
      return rc;
  } else {
    rc = cdd_json_nodelist_append_prop(node, key, key_len, out_arr);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (node->type == JSONObject) {
    cnt = node->object_val->count;
    items = node->object_val->values;
  } else if (node->type == JSONArray) {
    cnt = node->array_val->count;
    items = node->array_val->items;
  } else {
    return CDD_C_SUCCESS;
  }
  for (i = 0; i < cnt; ++i) {
    rc = cdd_json_collect_recursive(items[i], key, key_len, out_arr);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses `[start]:end:step` after the first `:` in an RFC 9535 slice
 * selector.
 *
 * @param[in,out] cursor Pointer to character immediately following the first
 * `:`.
 * @param[out] out_has_end 1 if `end` was specified, 0 otherwise.
 * @param[out] out_end Parsed `end` index.
 * @param[out] out_step Parsed `step` (> 0).
 * @return CDD_C_SUCCESS or CDD_C_ERROR_INVALID_ARGUMENT.
 */
static cdd_c_error_t cdd_json_parse_slice_rest(const char **cursor,
                                               int *out_has_end, long *out_end,
                                               long *out_step) {
  const char *p = *cursor;
  char *endp = NULL;
  *out_has_end = 0;
  *out_end = 0;
  *out_step = 1;
  if (!strchr("]:,", *p)) {
    *out_end = strtol(p, &endp, 10);
    if (endp == p)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    *out_has_end = 1;
    p = endp;
  }
  if (*p == ':') {
    ++p;
    if (!strchr("],", *p)) {
      *out_step = strtol(p, &endp, 10);
      if (endp == p || *out_step == 0)
        return CDD_C_ERROR_INVALID_ARGUMENT;
      p = endp;
    }
  }
  *cursor = p;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_jsonpath_get(const JSON_Value *root,
                                    const char *jsonpath,
                                    const JSON_Value **out_val) {
  const char *p;
  const JSON_Value *cur;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

  if (!out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_val = NULL;
  if (!root || !jsonpath || jsonpath[0] != '$')
    return CDD_C_ERROR_INVALID_ARGUMENT;

  p = jsonpath + 1;
  cur = root;

  while (*p != '\0') {
    if (*p == '.') {
      const char *start;
      size_t len = 0;
      char *key = NULL;
      JSON_Value *child = NULL;
      int is_rec = 0;
      cdd_c_error_t rc;

      ++p;
      if (*p == '.') {
        is_rec = 1;
        ++p;
      }
      if (*p == '*') {
        ++p;
        if (is_rec) {
          const JSON_Value *found = NULL;
          rc = cdd_json_find_recursive_first(cur, "*", &found);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_free);
          }
          cur = found;
          continue;
        }
        if (cur->type == JSONObject) {
          cur =
              (cur->object_val->count > 0) ? cur->object_val->values[0] : NULL;
        } else if (cur->type == JSONArray) {
          cur = (cur->array_val->count > 0) ? cur->array_val->items[0] : NULL;
        } else {
          cur = NULL;
        }
        if (!cur) {
          return cdd_c_keep_err(CDD_C_ERROR_NOT_FOUND, rc_free);
        }
        continue;
      }

      start = p;
      while (*p != '\0' && *p != '.' && *p != '[') {
        ++p;
        ++len;
      }
      if (len == 0) {
        return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc_free);
      }

      rc = cdd_json_ctx_alloc_fn(len + 1, (void **)&key);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
      memcpy(key, start, len);
      key[len] = '\0';
      if (is_rec) {
        const JSON_Value *found = NULL;
        rc = cdd_json_find_recursive_first(cur, key, &found);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(
              rc, cdd_c_keep_err(rc_free, cdd_json_pointer_token_free(key)));
        }
        rc_free = cdd_json_pointer_token_free(key);
        cur = found;
        continue;
      }
      if (cur->type != JSONObject) {
        return cdd_c_keep_err(
            CDD_C_ERROR_NOT_FOUND,
            cdd_c_keep_err(rc_free, cdd_json_pointer_token_free(key)));
      }
      rc = cdd_json_object_get_value(cur->object_val, key, &child);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            rc, cdd_c_keep_err(rc_free, cdd_json_pointer_token_free(key)));
      }
      rc_free = cdd_json_pointer_token_free(key);
      cur = child;
    } else if (*p == '[') {
      ++p;
      if (*p == '?') {
        const JSON_Value *matched = NULL;
        cdd_c_error_t rc;
        ++p;
        rc = cdd_json_eval_filter_selector(root, cur, &p, &matched);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, rc_free);
        }
        cur = matched;
      } else if (strncmp(p, "*]", 2) == 0) {
        p += 2;
        if (cur->type == JSONArray) {
          cur = (cur->array_val->count > 0) ? cur->array_val->items[0] : NULL;
        } else if (cur->type == JSONObject) {
          cur =
              (cur->object_val->count > 0) ? cur->object_val->values[0] : NULL;
        } else {
          cur = NULL;
        }
        if (!cur) {
          return cdd_c_keep_err(CDD_C_ERROR_NOT_FOUND, rc_free);
        }
      } else if (*p == 39 || *p == '"') {
        size_t klen = 0;
        char *key = NULL;
        JSON_Value *child = NULL;
        cdd_c_error_t rc = cdd_json_parse_jp_quoted(&p, &key, &klen);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, rc_free);
        }
        if (*p != ']') {
          return cdd_c_keep_err(
              CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_c_keep_err(rc_free, cdd_json_pointer_token_free(key)));
        }
        ++p;
        if (cur->type != JSONObject) {
          return cdd_c_keep_err(
              CDD_C_ERROR_NOT_FOUND,
              cdd_c_keep_err(rc_free, cdd_json_pointer_token_free(key)));
        }
        rc = cdd_json_object_getn_value(cur->object_val, key, klen, &child);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(
              rc, cdd_c_keep_err(rc_free, cdd_json_pointer_token_free(key)));
        }
        rc_free = cdd_json_pointer_token_free(key);
        cur = child;
      } else {
        char *endp = NULL;
        int has_start = 0;
        long start_idx = 0;
        if (*p != ':') {
          start_idx = strtol(p, &endp, 10);
          if (endp == p) {
            return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc_free);
          }
          has_start = 1;
          p = endp;
        }
        if (*p == ']') {
          size_t arr_cnt;
          size_t eff_idx;
          if (cur->type != JSONArray) {
            return cdd_c_keep_err(CDD_C_ERROR_NOT_FOUND, rc_free);
          }
          arr_cnt = cur->array_val->count;
          if (start_idx < 0) {
            long pos_idx = (long)arr_cnt + start_idx;
            if (pos_idx < 0) {
              return cdd_c_keep_err(CDD_C_ERROR_NOT_FOUND, rc_free);
            }
            eff_idx = (size_t)pos_idx;
          } else {
            eff_idx = (size_t)start_idx;
          }
          if (eff_idx >= arr_cnt) {
            return cdd_c_keep_err(CDD_C_ERROR_NOT_FOUND, rc_free);
          }
          cur = cur->array_val->items[eff_idx];
          ++p;
        } else if (*p == ':') {
          int has_end = 0;
          long end_idx = 0;
          long step = 1;
          long arr_cnt;
          long s, e;
          cdd_c_error_t rc;
          ++p;
          rc = cdd_json_parse_slice_rest(&p, &has_end, &end_idx, &step);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_free);
          }
          if (*p != ']') {
            return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc_free);
          }
          ++p;
          if (cur->type != JSONArray) {
            return cdd_c_keep_err(CDD_C_ERROR_NOT_FOUND, rc_free);
          }
          arr_cnt = (long)cur->array_val->count;
          if (step > 0) {
            s = has_start ? (start_idx < 0 ? arr_cnt + start_idx : start_idx)
                          : 0;
            e = has_end ? (end_idx < 0 ? arr_cnt + end_idx : end_idx) : arr_cnt;
            if (s < 0)
              s = 0;
            if (e > arr_cnt)
              e = arr_cnt;
            if (s >= e) {
              return cdd_c_keep_err(CDD_C_ERROR_NOT_FOUND, rc_free);
            }
            cur = cur->array_val->items[(size_t)s];
          } else {
            s = has_start ? (start_idx < 0 ? arr_cnt + start_idx : start_idx)
                          : (arr_cnt - 1);
            e = has_end ? (end_idx < 0 ? arr_cnt + end_idx : end_idx) : -1;
            if (s >= arr_cnt)
              s = arr_cnt - 1;
            if (e < -1)
              e = -1;
            if (s <= e) {
              return cdd_c_keep_err(CDD_C_ERROR_NOT_FOUND, rc_free);
            }
            cur = cur->array_val->items[(size_t)s];
          }
        } else {
          return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc_free);
        }
      }
    } else {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc_free);
    }
  }

  *out_val = cur;
  return rc_free;
}

/**
 * @brief Executes a single segment of `cdd_json_jsonpath_query`, populating
 * `next_arr` from `src_arr`.
 *
 * @param[in] root Root document node.
 * @param[in] src_arr Current nodelist array.
 * @param[in,out] io_p JSONPath cursor.
 * @param[in,out] next_arr Destination nodelist array.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_jsonpath_query_step(const JSON_Value *root,
                                                  const JSON_Array *src_arr,
                                                  const char **io_p,
                                                  JSON_Array *next_arr) {
  const char *p = *io_p;
  size_t ni;
  cdd_c_error_t rc;

  if (*p == '.') {
    int is_rec = 0;
    const char *start;
    size_t len = 0;
    ++p;
    if (*p == '.') {
      is_rec = 1;
      ++p;
    }
    if (*p == '*') {
      ++p;
      *io_p = p;
      for (ni = 0; ni < src_arr->count; ++ni) {
        const JSON_Value *node = src_arr->items[ni];
        if (is_rec) {
          rc = cdd_json_collect_recursive(node, NULL, 0, next_arr);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          rc = cdd_json_nodelist_append_children(node, next_arr);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      return CDD_C_SUCCESS;
    }
    start = p;
    while (*p != '\0' && *p != '.' && *p != '[') {
      ++p;
      ++len;
    }
    if (len == 0)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    *io_p = p;
    for (ni = 0; ni < src_arr->count; ++ni) {
      const JSON_Value *node = src_arr->items[ni];
      if (is_rec) {
        rc = cdd_json_collect_recursive(node, start, len, next_arr);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        rc = cdd_json_nodelist_append_prop(node, start, len, next_arr);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
    return CDD_C_SUCCESS;
  }

  if (*p != '[')
    return CDD_C_ERROR_INVALID_ARGUMENT;
  ++p;

  if (*p == '?') {
    const char *expr_start;
    int dummy = 0;
    cdd_c_error_t rc_ws;
    ++p;
    expr_start = p;
    rc = cdd_json_eval_filter_expr(root, NULL, &p, &dummy);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc_ws = cdd_json_filter_skip_ws(&p);
    if (*p != ']') {
      return cdd_c_keep_err(CDD_C_ERROR_NOT_SUPPORTED, rc_ws);
    }
    *io_p = p + 1;
    for (ni = 0; ni < src_arr->count; ++ni) {
      const JSON_Value *node = src_arr->items[ni];
      if (node->type == JSONArray) {
        size_t j;
        for (j = 0; j < node->array_val->count; ++j) {
          const JSON_Value *elem = node->array_val->items[j];
          const char *ep = expr_start;
          int matched = 0;
          rc = cdd_json_eval_filter_expr(root, elem, &ep, &matched);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (matched) {
            rc = cdd_json_nodelist_append(next_arr, elem);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
    }
    return CDD_C_SUCCESS;
  }

  if (strncmp(p, "*]", 2) == 0) {
    *io_p = p + 2;
    for (ni = 0; ni < src_arr->count; ++ni) {
      rc = cdd_json_nodelist_append_children(src_arr->items[ni], next_arr);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    return CDD_C_SUCCESS;
  }

  while (*p != ']') {
    cdd_c_error_t rc_ws1;
    cdd_c_error_t rc_ws2;
    rc_ws1 = cdd_json_filter_skip_ws(&p);
    if (*p == 39 || *p == '"') {
      size_t klen = 0;
      char *key = NULL;
      rc = cdd_json_parse_jp_quoted(&p, &key, &klen);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_ws1);
      }
      for (ni = 0; ni < src_arr->count; ++ni) {
        rc = cdd_json_nodelist_append_prop(src_arr->items[ni], key, klen,
                                           next_arr);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_json_pointer_token_free(key));
        }
      }
      rc_ws2 = cdd_json_pointer_token_free(key);
    } else {
      char *endp = NULL;
      int has_start = 0;
      long idx_val = 0;
      if (*p != ':') {
        idx_val = strtol(p, &endp, 10);
        if (endp == p)
          return CDD_C_ERROR_INVALID_ARGUMENT;
        has_start = 1;
        p = endp;
      }
      if (*p == ':') {
        int has_end = 0;
        long end_idx = 0;
        long step = 1;
        ++p;
        rc = cdd_json_parse_slice_rest(&p, &has_end, &end_idx, &step);
        if (rc != CDD_C_SUCCESS)
          return rc;
        for (ni = 0; ni < src_arr->count; ++ni) {
          const JSON_Value *node = src_arr->items[ni];
          if (node->type == JSONArray) {
            long cnt = (long)node->array_val->count;
            long s, e, k;
            if (step > 0) {
              s = has_start ? (idx_val < 0 ? cnt + idx_val : idx_val) : 0;
              e = has_end ? (end_idx < 0 ? cnt + end_idx : end_idx) : cnt;
              if (s < 0)
                s = 0;
              if (e > cnt)
                e = cnt;
              for (k = s; k < e; k += step) {
                rc = cdd_json_nodelist_append(
                    next_arr, node->array_val->items[(size_t)k]);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            } else {
              s = has_start ? (idx_val < 0 ? cnt + idx_val : idx_val)
                            : (cnt - 1);
              e = has_end ? (end_idx < 0 ? cnt + end_idx : end_idx) : -1;
              if (s >= cnt)
                s = cnt - 1;
              if (e < -1)
                e = -1;
              for (k = s; k > e; k += step) {
                rc = cdd_json_nodelist_append(
                    next_arr, node->array_val->items[(size_t)k]);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
          }
        }
      } else {
        for (ni = 0; ni < src_arr->count; ++ni) {
          const JSON_Value *node = src_arr->items[ni];
          if (node->type == JSONArray) {
            long cnt = (long)node->array_val->count;
            long eff = idx_val < 0 ? cnt + idx_val : idx_val;
            if (eff >= 0 && eff < cnt) {
              rc = cdd_json_nodelist_append(
                  next_arr, node->array_val->items[(size_t)eff]);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
      rc_ws2 = CDD_C_SUCCESS;
    }
    rc = cdd_json_filter_skip_ws(&p);
    if (*p != ',' && *p != ']') {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                            cdd_c_keep_err(rc, cdd_c_keep_err(rc_ws1, rc_ws2)));
    }
    if (*p == ',')
      ++p;
  }
  *io_p = p + 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Frees all child `JSON_Value` items and the backing `items` buffer of a
 * `JSON_Array` without freeing the `JSON_Array` struct itself.
 *
 * @param[in,out] arr Target JSON_Array.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cdd_json_array_items_free(JSON_Array *arr) {
  size_t di;
  cdd_c_error_t rc_ign = CDD_C_SUCCESS;
  for (di = 0; di < arr->count; ++di) {
    rc_ign = cdd_json_value_free(arr->items[di]);
  }
  if (arr->items) {
    rc_ign = cdd_json_dealloc_free((void *)arr->items);
  }
  return rc_ign;
}

cdd_c_error_t cdd_json_jsonpath_query(const JSON_Value *root,
                                      const char *jsonpath,
                                      JSON_Value **out_array) {
  const char *p;
  JSON_Value *cur_list = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t rc_ign = CDD_C_SUCCESS;

  if (!out_array)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_array = NULL;
  if (!root || !jsonpath || jsonpath[0] != '$')
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = cdd_json_value_init_array(&cur_list);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_nodelist_append(cur_list->array_val, root);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(cur_list));
  }

  p = jsonpath + 1;
  while (*p != '\0') {
    JSON_Array next_arr;
    memset(&next_arr, 0, sizeof(next_arr));
    next_arr.wrapping_value = cur_list;

    rc = cdd_json_jsonpath_query_step(root, cur_list->array_val, &p, &next_arr);
    if (rc != CDD_C_SUCCESS) {
      rc_ign = cdd_json_array_items_free(&next_arr);
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(rc_ign, cdd_json_value_free(cur_list)));
    }
    rc_ign = cdd_json_array_items_free(cur_list->array_val);
    *cur_list->array_val = next_arr;
  }

  *out_array = cur_list;
  return rc_ign;
}
