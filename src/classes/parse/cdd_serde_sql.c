/**
 * @file cdd_serde_sql.c
 * @brief SQL reflection metadata lifecycle, `@cdd sql(...)` and
 * `@cdd sql_query(...)` comment directive parsers/formatters, and runtime SQL
 * RTTI registry.
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "c_cdd/sql_meta.h"
#include "c_cdd/memory.h"
#include "c_cdd/reflect.h"
#include "classes/emit/struct.h"
#include "classes/parse/cdd_serde_internal.h"
#include "classes/parse/inspector.h"
#include "functions/parse/str.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/**
 * @brief Entry in the runtime SQL RTTI sidecar registry.
 */
struct cdd_sql_meta_entry {
  const struct cdd_type_info *ti;              /**< Associated type info */
  const struct cdd_sql_table_attr *table_attr; /**< Table SQL metadata */
  const struct cdd_sql_column_attr *col_attrs; /**< Column SQL metadata array */
  size_t n_cols;                               /**< Count of `col_attrs` */
};

/** @brief Dynamic array of registered SQL RTTI entries */
static struct cdd_sql_meta_entry *g_sql_meta_registry = NULL;
/** @brief Active entry count in `g_sql_meta_registry` */
static size_t g_sql_meta_count = 0;
/** @brief Allocated capacity of `g_sql_meta_registry` */
static size_t g_sql_meta_cap = 0;

/**
 * @brief Appends a raw string to a bounded output buffer tracking position.
 *
 * @param[out] dst Destination buffer.
 * @param[in] dst_sz Total capacity of `dst`.
 * @param[in,out] io_pos Current write offset into `dst`.
 * @param[in] src Source NUL-terminated string to append.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT if buffer
 * capacity is exceeded.
 */
static cdd_c_error_t sql_buf_append(char *dst, size_t dst_sz, size_t *io_pos,
                                    const char *src) {
  size_t slen;
  slen = strlen(src);
  if (*io_pos + slen + 1 > dst_sz) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  memcpy(dst + *io_pos, src, slen);
  *io_pos += slen;
  dst[*io_pos] = '\0';
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends `"<escaped>"` (with `"` and `\` escaped) to a bounded output
 * buffer.
 *
 * @param[out] dst Destination buffer.
 * @param[in] dst_sz Total capacity of `dst`.
 * @param[in,out] io_pos Current write offset into `dst`.
 * @param[in] val Raw string value to quote and escape.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT on buffer
 * overflow.
 */
static cdd_c_error_t sql_buf_append_quoted(char *dst, size_t dst_sz,
                                           size_t *io_pos, const char *val) {
  const char *p;
  cdd_c_error_t rc;
  rc = sql_buf_append(dst, dst_sz, io_pos, "\"");
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  p = val;
  while (*p != '\0') {
    char ch_str[3];
    if (*p == '"' || *p == '\\') {
      ch_str[0] = '\\';
      ch_str[1] = *p;
      ch_str[2] = '\0';
    } else if (*p == '\n') {
      ch_str[0] = '\\';
      ch_str[1] = 'n';
      ch_str[2] = '\0';
    } else {
      ch_str[0] = *p;
      ch_str[1] = '\0';
    }
    rc = sql_buf_append(dst, dst_sz, io_pos, ch_str);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    p++;
  }
  return sql_buf_append(dst, dst_sz, io_pos, "\"");
}

/**
 * @brief Parses a signed non-negative integer literal strictly.
 *
 * @param[in] val String representation of an integer.
 * @param[out] out_num Parsed integer output.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_PARSE if non-numeric.
 */
static cdd_c_error_t sql_parse_int_strict(const char *val, int *out_num) {
  const char *p;
  long acc;
  int neg;
  if (val[0] == '\0') {
    return CDD_C_ERROR_PARSE;
  }
  p = val;
  neg = 0;
  if (*p == '-') {
    neg = 1;
    p++;
  } else if (*p == '+') {
    p++;
  }
  if (*p == '\0') {
    return CDD_C_ERROR_PARSE;
  }
  acc = 0;
  while (*p != '\0') {
    if (!isdigit((unsigned char)*p)) {
      return CDD_C_ERROR_PARSE;
    }
    acc = acc * 10 + (long)(*p - '0');
    p++;
  }
  *out_num = neg ? (int)(-acc) : (int)acc;
  return CDD_C_SUCCESS;
}

/**
 * @brief Splits `"name(col1, col2)"` or `"col1, col2"` into optional name and
 * column CSV.
 *
 * @param[in] spec Raw index specification string.
 * @param[out] out_name Buffer for extracted index name (empty if unnamed).
 * @param[in] name_sz Capacity of `out_name`.
 * @param[out] out_cols Buffer for extracted columns CSV.
 * @param[in] cols_sz Capacity of `out_cols`.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_PARSE if columns are empty.
 */
static cdd_c_error_t sql_split_index_spec(const char *spec, char *out_name,
                                          size_t name_sz, char *out_cols,
                                          size_t cols_sz) {
  const char *lp;
  const char *rp;
  cdd_c_error_t rc;
  out_name[0] = '\0';
  out_cols[0] = '\0';
  lp = strchr(spec, '(');
  if (lp) {
    size_t nlen;
    size_t clen;
    char tmp_n[64];
    char tmp_c[128];
    rp = strrchr(lp + 1, ')');
    if (!rp || rp <= lp + 1) {
      return CDD_C_ERROR_PARSE;
    }
    nlen = (size_t)(lp - spec);
    while (nlen > 0 && isspace((unsigned char)spec[nlen - 1])) {
      nlen--;
    }
    if (nlen >= sizeof(tmp_n)) {
      nlen = sizeof(tmp_n) - 1;
    }
    memcpy(tmp_n, spec, nlen);
    tmp_n[nlen] = '\0';
    clen = (size_t)(rp - (lp + 1));
    if (clen >= sizeof(tmp_c)) {
      clen = sizeof(tmp_c) - 1;
    }
    memcpy(tmp_c, lp + 1, clen);
    tmp_c[clen] = '\0';
    rc = cdd_serde_copy_str(out_name, name_sz, tmp_n);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    return cdd_serde_copy_str(out_cols, cols_sz, tmp_c);
  }
  if (spec[0] == '\0') {
    return CDD_C_ERROR_PARSE;
  }
  return cdd_serde_copy_str(out_cols, cols_sz, spec);
}

/**
 * @brief Splits `"tbl(col)"` or `"tbl.col"` or `"tbl"` into `fk_table` and
 * `fk_column`.
 *
 * @param[in] spec Foreign-key target string.
 * @param[out] out_tbl Buffer for referenced table name.
 * @param[in] tbl_sz Capacity of `out_tbl`.
 * @param[out] out_col Buffer for referenced column name.
 * @param[in] col_sz Capacity of `out_col`.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_PARSE on invalid syntax.
 */
static cdd_c_error_t sql_split_fk_spec(const char *spec, char *out_tbl,
                                       size_t tbl_sz, char *out_col,
                                       size_t col_sz) {
  const char *lp;
  const char *dot;
  if (spec[0] == '\0') {
    return CDD_C_ERROR_PARSE;
  }
  lp = strchr(spec, '(');
  if (lp) {
    return sql_split_index_spec(spec, out_tbl, tbl_sz, out_col, col_sz);
  }
  dot = strchr(spec, '.');
  if (dot) {
    char tmp_t[64];
    size_t tlen;
    cdd_c_error_t rc;
    if (dot == spec || dot[1] == '\0') {
      return CDD_C_ERROR_PARSE;
    }
    tlen = (size_t)(dot - spec);
    if (tlen >= sizeof(tmp_t)) {
      tlen = sizeof(tmp_t) - 1;
    }
    memcpy(tmp_t, spec, tlen);
    tmp_t[tlen] = '\0';
    rc = cdd_serde_copy_str(out_tbl, tbl_sz, tmp_t);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    return cdd_serde_copy_str(out_col, col_sz, dot + 1);
  }
  out_col[0] = '\0';
  return cdd_serde_copy_str(out_tbl, tbl_sz, spec);
}

/**
 * @brief Locates the next `sql(...)` or `sql_query(...)` argument slice inside
 * `comment_text`.
 *
 * Recognizes `@cdd sql(...)`, `@cdd(sql(...))`, `@sql(...)`,
 * `#[cdd::sql(...)]`,
 * `[[cdd::sql(...)]]`, and the corresponding `sql_query(...)` forms.
 *
 * @param[in] cur Current scan cursor in `comment_text`.
 * @param[in] want_query Non-zero to match `sql_query`, zero to match `sql`.
 * @param[out] out_start Start of parenthesized argument body (`NULL` if none).
 * @param[out] out_end End of parenthesized argument body.
 * @param[out] out_next Cursor immediately after closing `)`.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_PARSE if parentheses are
 * unbalanced.
 */
static cdd_c_error_t sql_find_directive(const char *cur, int want_query,
                                        const char **out_start,
                                        const char **out_end,
                                        const char **out_next) {
  const char *p;
  const char *kw;
  size_t kw_len;
  kw = want_query ? "sql_query" : "sql";
  kw_len = want_query ? 9U : 3U;
  p = cur;
  while (*p != '\0') {
    int is_tag_prefix;
    is_tag_prefix = 0;
    if (*p == '@') {
      const char *q;
      q = p + 1;
      if (strncmp(q, "cdd", 3) == 0 && !isalnum((unsigned char)q[3]) &&
          q[3] != '_') {
        q += 3;
        while (*q == ' ' || *q == '\t' || *q == '(') {
          q++;
        }
      }
      if (strncmp(q, kw, kw_len) == 0 && !isalnum((unsigned char)q[kw_len]) &&
          q[kw_len] != '_') {
        p = q + kw_len;
        is_tag_prefix = 1;
      }
    } else if ((p[0] == '#' && p[1] == '[') || (p[0] == '[' && p[1] == '[')) {
      const char *q;
      q = p + 2;
      while (isspace((unsigned char)*q)) {
        q++;
      }
      if (strncmp(q, "cdd::", 5) == 0) {
        q += 5;
      }
      if (strncmp(q, kw, kw_len) == 0 && !isalnum((unsigned char)q[kw_len]) &&
          q[kw_len] != '_') {
        p = q + kw_len;
        is_tag_prefix = 1;
      }
    }
    if (is_tag_prefix) {
      const char *body;
      const char *end;
      int depth;
      char in_quote;
      while (*p == ' ' || *p == '\t') {
        p++;
      }
      if (*p != '(') {
        return CDD_C_ERROR_PARSE;
      }
      body = p + 1;
      end = body;
      depth = 1;
      in_quote = 0;
      while (*end != '\0') {
        if (in_quote) {
          if (*end == '\\') {
            end++;
            if (*end == '\0') {
              return CDD_C_ERROR_PARSE;
            }
            end++;
            continue;
          }
          if (*end == in_quote) {
            in_quote = 0;
          }
          end++;
          continue;
        }
        if (end[0] == '*' && end[1] == '/') {
          break;
        }
        if (*end == '"' || *end == '\'') {
          in_quote = *end;
          end++;
          continue;
        }
        if (*end == '(') {
          depth++;
        } else if (*end == ')') {
          depth--;
          if (depth == 0) {
            *out_start = body;
            *out_end = end;
            *out_next = end + 1;
            return CDD_C_SUCCESS;
          }
        }
        end++;
      }
      return CDD_C_ERROR_PARSE;
    }
    p++;
  }
  *out_start = NULL;
  *out_end = NULL;
  *out_next = p;
  return CDD_C_SUCCESS;
}

/**
 * @brief Extracts a potentially long quoted or bare value from `[ *p, end )` as
 * a heap-allocated string.
 *
 * @param[in,out] p Current scan pointer (advanced past value).
 * @param[in] end End of directive body.
 * @param[out] out_heap Output heap-allocated string.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_MEMORY on OOM, or
 * CDD_C_ERROR_PARSE on unclosed quote.
 */
static cdd_c_error_t sql_parse_heap_value(const char **p, const char *end,
                                          char **out_heap) {
  const char *cur;
  size_t max_len;
  size_t pos;
  char *buf;
  cur = *p;
  while (cur < end && isspace((unsigned char)*cur)) {
    cur++;
  }
  max_len = (size_t)(end - cur);
  buf = (char *)C_CDD_MALLOC(max_len + 1);
  if (!buf) {
    return CDD_C_ERROR_MEMORY;
  }
  pos = 0;
  if (cur < end && (*cur == '"' || *cur == '\'')) {
    char quote;
    quote = *cur++;
    while (*cur != quote) {
      char ch;
      ch = *cur++;
      if (ch == '\\') {
        char esc;
        esc = *cur++;
        if (esc == 'n') {
          ch = '\n';
        } else if (esc == 'r') {
          ch = '\r';
        } else if (esc == 't') {
          ch = '\t';
        } else {
          ch = esc;
        }
      }
      buf[pos++] = ch;
    }
    cur++;
  } else {
    while (cur < end && !isspace((unsigned char)*cur) && *cur != ',') {
      buf[pos++] = *cur++;
    }
  }
  buf[pos] = '\0';
  *p = cur;
  *out_heap = buf;
  return CDD_C_SUCCESS;
}

/*
 * @brief Converts a cascade rule string to `enum CddSqlCascadeRule`.
 */
cdd_c_error_t cdd_sql_cascade_from_str(const char *str,
                                       enum CddSqlCascadeRule *out_rule) {
  int eq;
  cdd_c_error_t rc;
  if (!str || !out_rule) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  rc = cdd_serde_str_ieq(str, "CASCADE", &eq);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (eq) {
    *out_rule = CDD_SQL_CASCADE_DELETE;
    return CDD_C_SUCCESS;
  }
  rc = cdd_serde_str_ieq(str, "SET NULL", &eq);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (!eq) {
    rc = cdd_serde_str_ieq(str, "SET_NULL", &eq);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (eq) {
    *out_rule = CDD_SQL_CASCADE_SET_NULL;
    return CDD_C_SUCCESS;
  }
  rc = cdd_serde_str_ieq(str, "RESTRICT", &eq);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (eq) {
    *out_rule = CDD_SQL_CASCADE_RESTRICT;
    return CDD_C_SUCCESS;
  }
  rc = cdd_serde_str_ieq(str, "NO ACTION", &eq);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (!eq) {
    rc = cdd_serde_str_ieq(str, "NO_ACTION", &eq);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (eq) {
    *out_rule = CDD_SQL_CASCADE_NO_ACTION;
    return CDD_C_SUCCESS;
  }
  rc = cdd_serde_str_ieq(str, "NONE", &eq);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (eq || str[0] == '\0') {
    *out_rule = CDD_SQL_CASCADE_NONE;
    return CDD_C_SUCCESS;
  }
  return CDD_C_ERROR_INVALID_ARGUMENT;
}

/*
 * @brief Converts an `enum CddSqlCascadeRule` to its canonical SQL keyword
 * string.
 */
cdd_c_error_t cdd_sql_cascade_to_str(enum CddSqlCascadeRule rule,
                                     const char **out_str) {
  if (!out_str) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  switch (rule) {
  case CDD_SQL_CASCADE_NONE:
    *out_str = "NONE";
    return CDD_C_SUCCESS;
  case CDD_SQL_CASCADE_DELETE:
    *out_str = "CASCADE";
    return CDD_C_SUCCESS;
  case CDD_SQL_CASCADE_SET_NULL:
    *out_str = "SET NULL";
    return CDD_C_SUCCESS;
  case CDD_SQL_CASCADE_RESTRICT:
    *out_str = "RESTRICT";
    return CDD_C_SUCCESS;
  case CDD_SQL_CASCADE_NO_ACTION:
    *out_str = "NO ACTION";
    return CDD_C_SUCCESS;
  default:
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
}

/*
 * @brief Initializes a `cdd_sql_table_attr` structure to zero/default state.
 */
cdd_c_error_t cdd_sql_table_attr_init(struct cdd_sql_table_attr *attr) {
  if (!attr) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  memset(attr, 0, sizeof(*attr));
  return CDD_C_SUCCESS;
}

/*
 * @brief Releases heap-allocated members inside a `cdd_sql_table_attr`.
 */
cdd_c_error_t cdd_sql_table_attr_free(struct cdd_sql_table_attr *attr) {
  if (!attr) {
    return CDD_C_SUCCESS;
  }
  if (attr->indexes) {
    C_CDD_FREE(attr->indexes);
    attr->indexes = NULL;
  }
  attr->n_indexes = 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Deep-copies `src` into `dst`.
 */
cdd_c_error_t cdd_sql_table_attr_deepcopy(const struct cdd_sql_table_attr *src,
                                          struct cdd_sql_table_attr *dst) {
  if (!src || !dst) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  *dst = *src;
  dst->indexes = NULL;
  dst->n_indexes = 0;
  if (src->n_indexes > 0 && src->indexes) {
    struct cdd_sql_index_attr *arr;
    arr = (struct cdd_sql_index_attr *)C_CDD_CALLOC(
        src->n_indexes, sizeof(struct cdd_sql_index_attr));
    if (!arr) {
      return CDD_C_ERROR_MEMORY;
    }
    memcpy(arr, src->indexes,
           src->n_indexes * sizeof(struct cdd_sql_index_attr));
    dst->indexes = arr;
    dst->n_indexes = src->n_indexes;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Appends an index or unique constraint descriptor to a
 * `cdd_sql_table_attr`.
 */
cdd_c_error_t cdd_sql_table_attr_add_index(struct cdd_sql_table_attr *attr,
                                           const char *name,
                                           const char *columns_csv,
                                           int is_unique) {
  struct cdd_sql_index_attr *new_arr;
  struct cdd_sql_index_attr *slot;
  cdd_c_error_t rc;
  if (!attr || !columns_csv || columns_csv[0] == '\0') {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  new_arr = (struct cdd_sql_index_attr *)C_CDD_REALLOC(
      attr->indexes, (attr->n_indexes + 1) * sizeof(struct cdd_sql_index_attr));
  if (!new_arr) {
    return CDD_C_ERROR_MEMORY;
  }
  attr->indexes = new_arr;
  slot = &attr->indexes[attr->n_indexes];
  memset(slot, 0, sizeof(*slot));
  if (name && name[0] != '\0') {
    rc = cdd_serde_copy_str(slot->name, sizeof(slot->name), name);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  rc = cdd_serde_copy_str(slot->columns_csv, sizeof(slot->columns_csv),
                          columns_csv);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  slot->is_unique = is_unique ? 1 : 0;
  attr->n_indexes++;
  return CDD_C_SUCCESS;
}

/*
 * @brief Initializes a `cdd_sql_column_attr` structure to zero/default state.
 */
cdd_c_error_t cdd_sql_column_attr_init(struct cdd_sql_column_attr *attr) {
  if (!attr) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  memset(attr, 0, sizeof(*attr));
  return CDD_C_SUCCESS;
}

/*
 * @brief Deep-copies `src` into `dst` for a `cdd_sql_column_attr`.
 */
cdd_c_error_t
cdd_sql_column_attr_deepcopy(const struct cdd_sql_column_attr *src,
                             struct cdd_sql_column_attr *dst) {
  if (!src || !dst) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  *dst = *src;
  return CDD_C_SUCCESS;
}

/*
 * @brief Initializes a `cdd_sql_query_attr` structure to zero/default state.
 */
cdd_c_error_t cdd_sql_query_attr_init(struct cdd_sql_query_attr *attr) {
  if (!attr) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  memset(attr, 0, sizeof(*attr));
  return CDD_C_SUCCESS;
}

/*
 * @brief Releases heap-allocated SQL text inside a `cdd_sql_query_attr`.
 */
cdd_c_error_t cdd_sql_query_attr_free(struct cdd_sql_query_attr *attr) {
  if (!attr) {
    return CDD_C_SUCCESS;
  }
  if (attr->sql_text) {
    C_CDD_FREE(attr->sql_text);
    attr->sql_text = NULL;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Deep-copies `src` into `dst` for a `cdd_sql_query_attr`.
 */
cdd_c_error_t cdd_sql_query_attr_deepcopy(const struct cdd_sql_query_attr *src,
                                          struct cdd_sql_query_attr *dst) {
  if (!src || !dst) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  *dst = *src;
  dst->sql_text = NULL;
  if (src->sql_text) {
    size_t slen;
    slen = strlen(src->sql_text);
    dst->sql_text = (char *)C_CDD_MALLOC(slen + 1U);
    if (!dst->sql_text) {
      return CDD_C_ERROR_MEMORY;
    }
    memcpy(dst->sql_text, src->sql_text, slen + 1U);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses composite table FK specification `"col1,col2->ref_tbl(r1,r2)"`.
 *
 * @param[in] val Raw `fk = "..."` value string.
 * @param[in,out] attr Target `cdd_sql_table_attr` to populate.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_PARSE on invalid syntax.
 */
static cdd_c_error_t sql_parse_table_fk(const char *val,
                                        struct cdd_sql_table_attr *attr) {
  const char *arrow;
  char lhs[128];
  size_t l_len;
  cdd_c_error_t rc;
  arrow = strstr(val, "->");
  if (!arrow || arrow == val || arrow[2] == '\0') {
    return CDD_C_ERROR_PARSE;
  }
  l_len = (size_t)(arrow - val);
  while (l_len > 0 && isspace((unsigned char)val[l_len - 1])) {
    l_len--;
  }
  if (l_len == 0) {
    return CDD_C_ERROR_PARSE;
  }
  if (l_len >= sizeof(lhs)) {
    l_len = sizeof(lhs) - 1;
  }
  memcpy(lhs, val, l_len);
  lhs[l_len] = '\0';
  rc = cdd_serde_copy_str(attr->fk_columns_csv, sizeof(attr->fk_columns_csv),
                          lhs);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  arrow += 2;
  while (isspace((unsigned char)*arrow)) {
    arrow++;
  }
  return sql_split_fk_spec(arrow, attr->fk_ref_table,
                           sizeof(attr->fk_ref_table), attr->fk_ref_columns_csv,
                           sizeof(attr->fk_ref_columns_csv));
}

/*
 * @brief Parses container-level `@cdd sql(...)` directives into `sf->sql_attr`.
 */
cdd_c_error_t cdd_serde_parse_sql_container_attr(const char *comment_text,
                                                 struct StructFields *sf) {
  const char *scan;
  const char *start;
  const char *end;
  const char *next;
  cdd_c_error_t rc;

  if (!sf) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (!comment_text || comment_text[0] == '\0') {
    return CDD_C_SUCCESS;
  }

  scan = comment_text;
  while (1) {
    const char *p;
    start = NULL;
    end = NULL;
    next = NULL;
    rc = sql_find_directive(scan, 0, &start, &end, &next);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (!start) {
      break;
    }
    if (!sf->sql_attr) {
      sf->sql_attr = (struct cdd_sql_table_attr *)C_CDD_CALLOC(
          1, sizeof(struct cdd_sql_table_attr));
      if (!sf->sql_attr) {
        return CDD_C_ERROR_MEMORY;
      }
    }
    sf->sql_attr->has_sql_attr = 1;

    p = start;
    while (p < end) {
      char key[64];
      char val[512];
      rc = cdd_serde_skip_delims(&p, end);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (p >= end) {
        break;
      }
      rc = cdd_serde_next_key(&p, end, key, sizeof(key));
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (key[0] == '\0') {
        return CDD_C_ERROR_PARSE;
      }
      while (p < end && isspace((unsigned char)*p)) {
        p++;
      }
      if (p < end && (*p == '=' || *p == ':')) {
        int bval;
        p++;
        rc = cdd_serde_parse_value(&p, end, val, sizeof(val));
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        if (strcmp(key, "table") == 0 || strcmp(key, "name") == 0) {
          rc = cdd_serde_copy_str(sf->sql_attr->table_name,
                                  sizeof(sf->sql_attr->table_name), val);
        } else if (strcmp(key, "schema") == 0) {
          rc = cdd_serde_copy_str(sf->sql_attr->schema_name,
                                  sizeof(sf->sql_attr->schema_name), val);
        } else if (strcmp(key, "view") == 0) {
          rc = cdd_serde_parse_bool_val(val, &bval);
          sf->sql_attr->is_view = bval;
        } else if (strcmp(key, "view_sql") == 0) {
          sf->sql_attr->is_view = 1;
          rc = cdd_serde_copy_str(sf->sql_attr->view_sql,
                                  sizeof(sf->sql_attr->view_sql), val);
        } else if (strcmp(key, "pk") == 0 || strcmp(key, "primary_key") == 0) {
          rc = cdd_serde_copy_str(sf->sql_attr->composite_pk_csv,
                                  sizeof(sf->sql_attr->composite_pk_csv), val);
        } else if (strcmp(key, "index") == 0 || strcmp(key, "unique") == 0) {
          char idx_name[64];
          char idx_cols[128];
          int is_uq;
          is_uq = (strcmp(key, "unique") == 0) ? 1 : 0;
          rc = sql_split_index_spec(val, idx_name, sizeof(idx_name), idx_cols,
                                    sizeof(idx_cols));
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          rc = cdd_sql_table_attr_add_index(sf->sql_attr, idx_name, idx_cols,
                                            is_uq);
        } else if (strcmp(key, "fk") == 0 || strcmp(key, "foreign_key") == 0) {
          rc = sql_parse_table_fk(val, sf->sql_attr);
        } else if (strcmp(key, "on_delete") == 0) {
          rc = cdd_sql_cascade_from_str(val, &sf->sql_attr->fk_on_delete);
          if (rc != CDD_C_SUCCESS) {
            return CDD_C_ERROR_PARSE;
          }
        } else if (strcmp(key, "on_update") == 0) {
          rc = cdd_sql_cascade_from_str(val, &sf->sql_attr->fk_on_update);
          if (rc != CDD_C_SUCCESS) {
            return CDD_C_ERROR_PARSE;
          }
        } else if (strcmp(key, "check") == 0) {
          rc = cdd_serde_copy_str(sf->sql_attr->check_expr,
                                  sizeof(sf->sql_attr->check_expr), val);
        } else {
          return CDD_C_ERROR_PARSE;
        }
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
      } else {
        if (strcmp(key, "view") == 0) {
          sf->sql_attr->is_view = 1;
        } else {
          return CDD_C_ERROR_PARSE;
        }
      }
    }
    scan = next;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Parses field-level `@cdd sql(...)` directives into `field->sql_attr`.
 */
cdd_c_error_t cdd_serde_parse_sql_field_attr(const char *comment_text,
                                             struct StructField *field) {
  const char *scan;
  const char *start;
  const char *end;
  const char *next;
  cdd_c_error_t rc;

  if (!field) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (!comment_text || comment_text[0] == '\0') {
    return CDD_C_SUCCESS;
  }

  scan = comment_text;
  while (1) {
    const char *p;
    start = NULL;
    end = NULL;
    next = NULL;
    rc = sql_find_directive(scan, 0, &start, &end, &next);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (!start) {
      break;
    }
    if (!field->sql_attr) {
      field->sql_attr = (struct cdd_sql_column_attr *)C_CDD_CALLOC(
          1, sizeof(struct cdd_sql_column_attr));
      if (!field->sql_attr) {
        return CDD_C_ERROR_MEMORY;
      }
    }
    field->sql_attr->has_sql_attr = 1;

    p = start;
    while (p < end) {
      char key[64];
      char val[512];
      rc = cdd_serde_skip_delims(&p, end);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (p >= end) {
        break;
      }
      rc = cdd_serde_next_key(&p, end, key, sizeof(key));
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (key[0] == '\0') {
        return CDD_C_ERROR_PARSE;
      }
      while (p < end && isspace((unsigned char)*p)) {
        p++;
      }
      if (p < end && (*p == '=' || *p == ':')) {
        int bval;
        int parsed_int;
        p++;
        rc = cdd_serde_parse_value(&p, end, val, sizeof(val));
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        if (strcmp(key, "column") == 0 || strcmp(key, "name") == 0) {
          rc = cdd_serde_copy_str(field->sql_attr->column_name,
                                  sizeof(field->sql_attr->column_name), val);
        } else if (strcmp(key, "type") == 0) {
          rc = cdd_serde_copy_str(field->sql_attr->sql_type,
                                  sizeof(field->sql_attr->sql_type), val);
        } else if (strcmp(key, "length") == 0 ||
                   strcmp(key, "precision") == 0) {
          rc = sql_parse_int_strict(val, &parsed_int);
          if (rc != CDD_C_SUCCESS || parsed_int < 0) {
            return CDD_C_ERROR_PARSE;
          }
          field->sql_attr->has_length = 1;
          field->sql_attr->length = parsed_int;
        } else if (strcmp(key, "scale") == 0) {
          rc = sql_parse_int_strict(val, &parsed_int);
          if (rc != CDD_C_SUCCESS || parsed_int < 0) {
            return CDD_C_ERROR_PARSE;
          }
          field->sql_attr->has_scale = 1;
          field->sql_attr->scale = parsed_int;
        } else if (strcmp(key, "ccsid") == 0) {
          rc = sql_parse_int_strict(val, &parsed_int);
          if (rc != CDD_C_SUCCESS || parsed_int < 0 || parsed_int > 65535) {
            return CDD_C_ERROR_PARSE;
          }
          field->sql_attr->ccsid = (unsigned short)parsed_int;
        } else if (strcmp(key, "primary_key") == 0 || strcmp(key, "pk") == 0) {
          rc = cdd_serde_parse_bool_val(val, &bval);
          field->sql_attr->is_pk = bval;
        } else if (strcmp(key, "auto_increment") == 0 ||
                   strcmp(key, "autoincrement") == 0 ||
                   strcmp(key, "identity") == 0) {
          rc = cdd_serde_parse_bool_val(val, &bval);
          field->sql_attr->is_auto_increment = bval;
        } else if (strcmp(key, "not_null") == 0) {
          rc = cdd_serde_parse_bool_val(val, &bval);
          field->sql_attr->has_nullability = 1;
          field->sql_attr->is_not_null = bval;
        } else if (strcmp(key, "nullable") == 0) {
          rc = cdd_serde_parse_bool_val(val, &bval);
          field->sql_attr->has_nullability = 1;
          field->sql_attr->is_not_null = bval ? 0 : 1;
        } else if (strcmp(key, "unique") == 0) {
          rc = cdd_serde_parse_bool_val(val, &bval);
          field->sql_attr->is_unique = bval;
        } else if (strcmp(key, "for_bit_data") == 0) {
          rc = cdd_serde_parse_bool_val(val, &bval);
          field->sql_attr->is_for_bit_data = bval;
        } else if (strcmp(key, "secure") == 0) {
          rc = cdd_serde_parse_bool_val(val, &bval);
          field->sql_attr->is_secure = bval;
        } else if (strcmp(key, "default") == 0) {
          field->sql_attr->has_default = 1;
          rc = cdd_serde_copy_str(field->sql_attr->default_expr,
                                  sizeof(field->sql_attr->default_expr), val);
          if (rc == CDD_C_SUCCESS && field->default_val[0] == '\0') {
            rc = cdd_serde_copy_str(field->default_val,
                                    sizeof(field->default_val), val);
          }
        } else if (strcmp(key, "fk") == 0 || strcmp(key, "references") == 0) {
          rc = sql_split_fk_spec(
              val, field->sql_attr->fk_table, sizeof(field->sql_attr->fk_table),
              field->sql_attr->fk_column, sizeof(field->sql_attr->fk_column));
        } else if (strcmp(key, "on_delete") == 0) {
          rc = cdd_sql_cascade_from_str(val, &field->sql_attr->on_delete);
          if (rc != CDD_C_SUCCESS) {
            return CDD_C_ERROR_PARSE;
          }
        } else if (strcmp(key, "on_update") == 0) {
          rc = cdd_sql_cascade_from_str(val, &field->sql_attr->on_update);
          if (rc != CDD_C_SUCCESS) {
            return CDD_C_ERROR_PARSE;
          }
        } else if (strcmp(key, "check") == 0) {
          rc = cdd_serde_copy_str(field->sql_attr->check_expr,
                                  sizeof(field->sql_attr->check_expr), val);
        } else {
          return CDD_C_ERROR_PARSE;
        }
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
      } else {
        if (strcmp(key, "primary_key") == 0 || strcmp(key, "pk") == 0) {
          field->sql_attr->is_pk = 1;
        } else if (strcmp(key, "auto_increment") == 0 ||
                   strcmp(key, "autoincrement") == 0 ||
                   strcmp(key, "identity") == 0) {
          field->sql_attr->is_auto_increment = 1;
        } else if (strcmp(key, "not_null") == 0) {
          field->sql_attr->has_nullability = 1;
          field->sql_attr->is_not_null = 1;
        } else if (strcmp(key, "nullable") == 0) {
          field->sql_attr->has_nullability = 1;
          field->sql_attr->is_not_null = 0;
        } else if (strcmp(key, "unique") == 0) {
          field->sql_attr->is_unique = 1;
        } else if (strcmp(key, "for_bit_data") == 0) {
          field->sql_attr->is_for_bit_data = 1;
        } else if (strcmp(key, "secure") == 0) {
          field->sql_attr->is_secure = 1;
        } else {
          return CDD_C_ERROR_PARSE;
        }
      }
    }
    scan = next;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Parses function-level `@cdd sql_query(...)` directives into
 * `sig->sql_query`.
 */
cdd_c_error_t cdd_serde_parse_sql_func_attr(const char *comment_text,
                                            struct FuncSignature *sig) {
  const char *scan;
  const char *start;
  const char *end;
  const char *next;
  cdd_c_error_t rc;

  if (!sig) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (!comment_text || comment_text[0] == '\0') {
    return CDD_C_SUCCESS;
  }

  scan = comment_text;
  while (1) {
    const char *p;
    start = NULL;
    end = NULL;
    next = NULL;
    rc = sql_find_directive(scan, 1, &start, &end, &next);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (!start) {
      break;
    }
    if (!sig->sql_query) {
      sig->sql_query = (struct cdd_sql_query_attr *)C_CDD_CALLOC(
          1, sizeof(struct cdd_sql_query_attr));
      if (!sig->sql_query) {
        return CDD_C_ERROR_MEMORY;
      }
    }
    sig->sql_query->has_query_attr = 1;

    p = start;
    while (p < end) {
      char key[64];
      char val[256];
      rc = cdd_serde_skip_delims(&p, end);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (p >= end) {
        break;
      }
      rc = cdd_serde_next_key(&p, end, key, sizeof(key));
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (key[0] == '\0') {
        return CDD_C_ERROR_PARSE;
      }
      while (p < end && isspace((unsigned char)*p)) {
        p++;
      }
      if (p < end && (*p == '=' || *p == ':')) {
        p++;
        if (strcmp(key, "sql") == 0) {
          char *heap_sql;
          heap_sql = NULL;
          rc = sql_parse_heap_value(&p, end, &heap_sql);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          if (sig->sql_query->sql_text) {
            C_CDD_FREE(sig->sql_query->sql_text);
          }
          sig->sql_query->sql_text = heap_sql;
          continue;
        }
        rc = cdd_serde_parse_value(&p, end, val, sizeof(val));
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        if (strcmp(key, "name") == 0) {
          rc = cdd_serde_copy_str(sig->sql_query->query_name,
                                  sizeof(sig->sql_query->query_name), val);
        } else if (strcmp(key, "struct") == 0 || strcmp(key, "target") == 0) {
          sig->sql_query->result_kind = CDD_SQL_RESULT_STRUCT;
          rc = cdd_serde_copy_str(sig->sql_query->target_type,
                                  sizeof(sig->sql_query->target_type), val);
        } else if (strcmp(key, "scalar") == 0) {
          sig->sql_query->result_kind = CDD_SQL_RESULT_SCALAR;
          rc = cdd_serde_copy_str(sig->sql_query->target_type,
                                  sizeof(sig->sql_query->target_type), val);
        } else if (strcmp(key, "cardinality") == 0) {
          if (strcmp(val, "one") == 0) {
            sig->sql_query->cardinality = CDD_SQL_CARD_ONE;
          } else if (strcmp(val, "exact_one") == 0) {
            sig->sql_query->cardinality = CDD_SQL_CARD_EXACT_ONE;
          } else if (strcmp(val, "many") == 0) {
            sig->sql_query->cardinality = CDD_SQL_CARD_MANY;
          } else {
            return CDD_C_ERROR_PARSE;
          }
        } else {
          return CDD_C_ERROR_PARSE;
        }
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
      } else {
        if (strcmp(key, "one") == 0) {
          sig->sql_query->cardinality = CDD_SQL_CARD_ONE;
        } else if (strcmp(key, "exact_one") == 0) {
          sig->sql_query->cardinality = CDD_SQL_CARD_EXACT_ONE;
        } else if (strcmp(key, "many") == 0) {
          sig->sql_query->cardinality = CDD_SQL_CARD_MANY;
        } else if (strcmp(key, "scalar") == 0) {
          sig->sql_query->result_kind = CDD_SQL_RESULT_SCALAR;
        } else {
          return CDD_C_ERROR_PARSE;
        }
      }
    }
    scan = next;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends `, ` separator to `out_buf` if `*io_count > 0`, and increments
 * `*io_count`.
 *
 * @param[out] out_buf Destination buffer.
 * @param[in] out_sz Capacity of `out_buf`.
 * @param[in,out] io_pos Current write offset.
 * @param[in,out] io_count Number of items emitted so far.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT on buffer
 * overflow.
 */
static cdd_c_error_t sql_buf_sep(char *out_buf, size_t out_sz, size_t *io_pos,
                                 size_t *io_count) {
  cdd_c_error_t rc;
  if (*io_count > 0) {
    rc = sql_buf_append(out_buf, out_sz, io_pos, ", ");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  (*io_count)++;
  return CDD_C_SUCCESS;
}

/*
 * @brief Formats a `cdd_sql_table_attr` into an escaped C89 block comment.
 */
cdd_c_error_t
cdd_serde_format_sql_container_comment(const struct cdd_sql_table_attr *attr,
                                       char *out_buf, size_t out_sz) {
  size_t pos;
  size_t count;
  size_t i;
  cdd_c_error_t rc;

  if (!attr || !out_buf || out_sz == 0) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  pos = 0;
  count = 0;
  out_buf[0] = '\0';
  rc = sql_buf_append(out_buf, out_sz, &pos, "/* @cdd sql(");
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }

  if (attr->table_name[0] != '\0') {
    count++;
    rc = sql_buf_append(out_buf, out_sz, &pos, "table = ");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append_quoted(out_buf, out_sz, &pos, attr->table_name);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->schema_name[0] != '\0') {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos, "schema = ");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append_quoted(out_buf, out_sz, &pos, attr->schema_name);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->is_view) {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos, "view");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (attr->view_sql[0] != '\0') {
      rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = sql_buf_append(out_buf, out_sz, &pos, "view_sql = ");
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = sql_buf_append_quoted(out_buf, out_sz, &pos, attr->view_sql);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
    }
  }
  if (attr->composite_pk_csv[0] != '\0') {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos, "pk = ");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append_quoted(out_buf, out_sz, &pos, attr->composite_pk_csv);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->fk_columns_csv[0] != '\0' && attr->fk_ref_table[0] != '\0') {
    char fk_spec[384];
    if (attr->fk_ref_columns_csv[0] != '\0') {
      CDD_SNPRINTF(fk_spec, sizeof(fk_spec), "%s->%s(%s)", attr->fk_columns_csv,
                   attr->fk_ref_table, attr->fk_ref_columns_csv);
    } else {
      CDD_SNPRINTF(fk_spec, sizeof(fk_spec), "%s->%s", attr->fk_columns_csv,
                   attr->fk_ref_table);
    }
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos, "fk = ");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append_quoted(out_buf, out_sz, &pos, fk_spec);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (attr->fk_on_delete != CDD_SQL_CASCADE_NONE) {
      const char *cs = NULL;
      rc = cdd_sql_cascade_to_str(attr->fk_on_delete, &cs);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = sql_buf_append(out_buf, out_sz, &pos, "on_delete = ");
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = sql_buf_append_quoted(out_buf, out_sz, &pos, cs);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
    }
    if (attr->fk_on_update != CDD_SQL_CASCADE_NONE) {
      const char *cs = NULL;
      rc = cdd_sql_cascade_to_str(attr->fk_on_update, &cs);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = sql_buf_append(out_buf, out_sz, &pos, "on_update = ");
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = sql_buf_append_quoted(out_buf, out_sz, &pos, cs);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
    }
  }
  for (i = 0; i < attr->n_indexes; ++i) {
    char idx_spec[256];
    const struct cdd_sql_index_attr *ix;
    ix = &attr->indexes[i];
    if (ix->name[0] != '\0') {
      CDD_SNPRINTF(idx_spec, sizeof(idx_spec), "%s(%s)", ix->name,
                   ix->columns_csv);
    } else {
      CDD_SNPRINTF(idx_spec, sizeof(idx_spec), "%s", ix->columns_csv);
    }
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos,
                        ix->is_unique ? "unique = " : "index = ");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append_quoted(out_buf, out_sz, &pos, idx_spec);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->check_expr[0] != '\0') {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos, "check = ");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append_quoted(out_buf, out_sz, &pos, attr->check_expr);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  return sql_buf_append(out_buf, out_sz, &pos, ") */");
}

/*
 * @brief Formats a `cdd_sql_column_attr` into an escaped C89 block comment.
 */
cdd_c_error_t
cdd_serde_format_sql_field_comment(const struct cdd_sql_column_attr *attr,
                                   char *out_buf, size_t out_sz) {
  size_t pos;
  size_t count;
  char num_buf[48];
  cdd_c_error_t rc;

  if (!attr || !out_buf || out_sz == 0) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  pos = 0;
  count = 0;
  out_buf[0] = '\0';
  rc = sql_buf_append(out_buf, out_sz, &pos, "/* @cdd sql(");
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }

  if (attr->column_name[0] != '\0') {
    count++;
    rc = sql_buf_append(out_buf, out_sz, &pos, "column = ");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append_quoted(out_buf, out_sz, &pos, attr->column_name);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->sql_type[0] != '\0') {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos, "type = ");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append_quoted(out_buf, out_sz, &pos, attr->sql_type);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->has_length) {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    CDD_SNPRINTF(num_buf, sizeof(num_buf), "%s = %d",
                 attr->has_scale ? "precision" : "length", attr->length);
    rc = sql_buf_append(out_buf, out_sz, &pos, num_buf);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->has_scale) {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    CDD_SNPRINTF(num_buf, sizeof(num_buf), "scale = %d", attr->scale);
    rc = sql_buf_append(out_buf, out_sz, &pos, num_buf);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->is_pk) {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos, "primary_key");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->is_auto_increment) {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos, "auto_increment");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->has_nullability) {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos,
                        attr->is_not_null ? "not_null" : "nullable");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->is_unique) {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos, "unique");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->has_default) {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos, "default = ");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append_quoted(out_buf, out_sz, &pos, attr->default_expr);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->fk_table[0] != '\0') {
    char fk_spec[160];
    if (attr->fk_column[0] != '\0') {
      CDD_SNPRINTF(fk_spec, sizeof(fk_spec), "%s(%s)", attr->fk_table,
                   attr->fk_column);
    } else {
      CDD_SNPRINTF(fk_spec, sizeof(fk_spec), "%s", attr->fk_table);
    }
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos, "fk = ");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append_quoted(out_buf, out_sz, &pos, fk_spec);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (attr->on_delete != CDD_SQL_CASCADE_NONE) {
      const char *cs = NULL;
      rc = cdd_sql_cascade_to_str(attr->on_delete, &cs);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = sql_buf_append(out_buf, out_sz, &pos, "on_delete = ");
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = sql_buf_append_quoted(out_buf, out_sz, &pos, cs);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
    }
    if (attr->on_update != CDD_SQL_CASCADE_NONE) {
      const char *cs = NULL;
      rc = cdd_sql_cascade_to_str(attr->on_update, &cs);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = sql_buf_append(out_buf, out_sz, &pos, "on_update = ");
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      rc = sql_buf_append_quoted(out_buf, out_sz, &pos, cs);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
    }
  }
  if (attr->check_expr[0] != '\0') {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos, "check = ");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append_quoted(out_buf, out_sz, &pos, attr->check_expr);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->ccsid > 0) {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    CDD_SNPRINTF(num_buf, sizeof(num_buf), "ccsid = %u",
                 (unsigned int)attr->ccsid);
    rc = sql_buf_append(out_buf, out_sz, &pos, num_buf);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->is_for_bit_data) {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos, "for_bit_data");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  if (attr->is_secure) {
    rc = sql_buf_sep(out_buf, out_sz, &pos, &count);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = sql_buf_append(out_buf, out_sz, &pos, "secure");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  return sql_buf_append(out_buf, out_sz, &pos, ") */");
}

/*
 * @brief Registers static or runtime SQL table & column reflection descriptors
 * associated with a `struct cdd_type_info` descriptor.
 */
cdd_c_error_t cdd_reflect_register_sql_meta(
    const struct cdd_type_info *ti, const struct cdd_sql_table_attr *table_attr,
    const struct cdd_sql_column_attr *col_attrs, size_t n_cols) {
  size_t i;
  if (!ti || !ti->name || ti->name[0] == '\0') {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  for (i = 0; i < g_sql_meta_count; ++i) {
    if (g_sql_meta_registry[i].ti == ti ||
        strcmp(g_sql_meta_registry[i].ti->name, ti->name) == 0) {
      g_sql_meta_registry[i].ti = ti;
      g_sql_meta_registry[i].table_attr = table_attr;
      g_sql_meta_registry[i].col_attrs = col_attrs;
      g_sql_meta_registry[i].n_cols = n_cols;
      return CDD_C_SUCCESS;
    }
  }
  if (g_sql_meta_count >= g_sql_meta_cap) {
    size_t new_cap;
    struct cdd_sql_meta_entry *new_arr;
    new_cap = (g_sql_meta_cap == 0) ? 8U : (g_sql_meta_cap * 2U);
    new_arr = (struct cdd_sql_meta_entry *)C_CDD_REALLOC(
        g_sql_meta_registry, new_cap * sizeof(struct cdd_sql_meta_entry));
    if (!new_arr) {
      return CDD_C_ERROR_MEMORY;
    }
    g_sql_meta_registry = new_arr;
    g_sql_meta_cap = new_cap;
  }
  g_sql_meta_registry[g_sql_meta_count].ti = ti;
  g_sql_meta_registry[g_sql_meta_count].table_attr = table_attr;
  g_sql_meta_registry[g_sql_meta_count].col_attrs = col_attrs;
  g_sql_meta_registry[g_sql_meta_count].n_cols = n_cols;
  g_sql_meta_count++;
  return CDD_C_SUCCESS;
}

/*
 * @brief Looks up registered SQL table & column reflection descriptors for a
 * `struct cdd_type_info`.
 */
cdd_c_error_t
cdd_reflect_find_sql_meta(const struct cdd_type_info *ti,
                          const struct cdd_sql_table_attr **out_table_attr,
                          const struct cdd_sql_column_attr **out_col_attrs,
                          size_t *out_n_cols) {
  size_t i;
  if (!ti || !ti->name) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (out_table_attr) {
    *out_table_attr = NULL;
  }
  if (out_col_attrs) {
    *out_col_attrs = NULL;
  }
  if (out_n_cols) {
    *out_n_cols = 0;
  }
  for (i = 0; i < g_sql_meta_count; ++i) {
    if (g_sql_meta_registry[i].ti == ti ||
        strcmp(g_sql_meta_registry[i].ti->name, ti->name) == 0) {
      if (out_table_attr) {
        *out_table_attr = g_sql_meta_registry[i].table_attr;
      }
      if (out_col_attrs) {
        *out_col_attrs = g_sql_meta_registry[i].col_attrs;
      }
      if (out_n_cols) {
        *out_n_cols = g_sql_meta_registry[i].n_cols;
      }
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_ERROR_NOT_FOUND;
}

/*
 * @brief Removes a single `struct cdd_type_info` entry from the runtime SQL
 * reflection metadata registry if present.
 */
cdd_c_error_t cdd_reflect_unregister_sql_meta(const struct cdd_type_info *ti) {
  size_t i;
  if (!ti) {
    return CDD_C_SUCCESS;
  }
  for (i = 0; i < g_sql_meta_count; ++i) {
    if (g_sql_meta_registry[i].ti == ti) {
      if (i + 1U < g_sql_meta_count) {
        memmove(&g_sql_meta_registry[i], &g_sql_meta_registry[i + 1U],
                (g_sql_meta_count - i - 1U) *
                    sizeof(struct cdd_sql_meta_entry));
      }
      g_sql_meta_count--;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Clears all entries from the runtime SQL reflection metadata registry.
 */
cdd_c_error_t cdd_reflect_clear_sql_meta(void) {
  if (g_sql_meta_registry) {
    C_CDD_FREE(g_sql_meta_registry);
    g_sql_meta_registry = NULL;
  }
  g_sql_meta_count = 0;
  g_sql_meta_cap = 0;
  return CDD_C_SUCCESS;
}
