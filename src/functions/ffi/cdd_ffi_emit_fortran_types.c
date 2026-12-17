/**
 * @file cdd_ffi_emit_fortran_types.c
 * @brief Fortran `ISO_C_BINDING` identifier scoping, literal normalization, and
 * C-to-Fortran type mapping helpers.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "cdd_ffi_emit_fortran_internal.h"
#include "c_cdd/format_specifiers.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/** @brief Complete table of ISO Fortran reserved keywords and intrinsic names.
 */
static const char *const k_fortran_keywords[] = {"module",
                                                 "program",
                                                 "subroutine",
                                                 "function",
                                                 "interface",
                                                 "type",
                                                 "end",
                                                 "use",
                                                 "import",
                                                 "value",
                                                 "intent",
                                                 "in",
                                                 "out",
                                                 "inout",
                                                 "result",
                                                 "integer",
                                                 "real",
                                                 "logical",
                                                 "character",
                                                 "complex",
                                                 "data",
                                                 "common",
                                                 "call",
                                                 "return",
                                                 "stop",
                                                 "do",
                                                 "if",
                                                 "then",
                                                 "else",
                                                 "select",
                                                 "case",
                                                 "where",
                                                 "forall",
                                                 "target",
                                                 "pointer",
                                                 "allocatable",
                                                 "dimension",
                                                 "parameter",
                                                 "bind",
                                                 "pure",
                                                 "elemental",
                                                 "recursive",
                                                 "abstract",
                                                 "contains",
                                                 "enum",
                                                 "enumerator",
                                                 "private",
                                                 "public",
                                                 "implicit",
                                                 "none",
                                                 "intrinsic",
                                                 "save",
                                                 "external",
                                                 "procedure",
                                                 "class",
                                                 "extends",
                                                 "generic",
                                                 "final",
                                                 "pass",
                                                 "nopass",
                                                 "deferred",
                                                 "non_overridable",
                                                 "volatile",
                                                 "asynchronous",
                                                 "contiguous",
                                                 "codimension",
                                                 "block",
                                                 "associate",
                                                 "critical",
                                                 "error",
                                                 "submodule",
                                                 "c_ptr",
                                                 "c_funptr",
                                                 "c_null_ptr",
                                                 "c_null_funptr",
                                                 "c_null_char",
                                                 "c_int",
                                                 "c_int8_t",
                                                 "c_int16_t",
                                                 "c_int32_t",
                                                 "c_int64_t",
                                                 "c_size_t",
                                                 "c_float",
                                                 "c_double",
                                                 "c_bool",
                                                 "c_char",
                                                 "c_sizeof",
                                                 "c_associated",
                                                 "c_f_pointer",
                                                 "c_f_procpointer",
                                                 "c_loc",
                                                 "c_funloc",
                                                 "transfer",
                                                 "trim",
                                                 "size",
                                                 "min",
                                                 "cdd_ret_"};

/*
 * @brief Frees all entries in a `fortran_scope_t`.
 *
 * @param[in,out] scope Scope table to clean up.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_scope_free(fortran_scope_t *scope) {
  size_t i;
  for (i = 0; i < scope->count; i++) {
    C_CDD_FREE(scope->names[i]);
  }
  C_CDD_FREE(scope->names);
  scope->names = NULL;
  scope->count = 0;
  scope->cap = 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Registers a sanitized lowercase identifier in `scope`, appending `_2`,
 * `_3`, ... on case-insensitive collision while staying `<= 63` characters.
 *
 * @param[in,out] scope Active Fortran scope table.
 * @param[in,out] io_ident Identifier buffer (`ident_cap >= 64`) to disambiguate
 * and register.
 * @param[in] ident_cap Capacity of `io_ident`.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_scope_register(fortran_scope_t *scope,
                                                    char *io_ident,
                                                    size_t ident_cap) {
  char base[FORTRAN_MAX_IDENT_LEN + 1];
  size_t max_len = ident_cap - 1;
  size_t suffix_num = 2;
  cdd_c_error_t rc;

  rc = cdd_ffi_snprintf_checked(base, sizeof(base), "%s", io_ident);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (;;) {
    size_t i;
    int collision = 0;
    for (i = 0; i < scope->count; i++) {
      if (strcmp(scope->names[i], io_ident) == 0) {
        collision = 1;
        break;
      }
    }
    if (!collision)
      break;

    {
      char sfx[24];
      size_t sfx_len;
      size_t base_len;
      rc = cdd_ffi_snprintf_checked(sfx, sizeof(sfx), "_%lu",
                                    (unsigned long)suffix_num++);
      if (rc != CDD_C_SUCCESS)
        return rc;
      sfx_len = strlen(sfx);
      base_len = strlen(base);
      if (base_len + sfx_len > max_len) {
        base_len = max_len - sfx_len;
      }
      memcpy(io_ident, base, base_len);
      memcpy(io_ident + base_len, sfx, sfx_len + 1);
    }
  }

  if (scope->count == scope->cap) {
    size_t new_cap = scope->cap == 0 ? 32 : scope->cap * 2;
    char **new_arr =
        (char **)C_CDD_REALLOC(scope->names, new_cap * sizeof(char *));
    if (!new_arr)
      return CDD_C_ERROR_MEMORY;
    scope->names = new_arr;
    scope->cap = new_cap;
  }
  scope->names[scope->count] = C_CDD_STRDUP(io_ident);
  if (!scope->names[scope->count])
    return CDD_C_ERROR_MEMORY;
  scope->count++;
  return rc;
}

/**
 * @brief Checks if `word` (already lowercase) is a Fortran keyword/intrinsic.
 *
 * @param[in] word Candidate lowercase identifier.
 * @param[out] out_reserved Receives 1 if reserved, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t fortran_is_reserved(const char *word,
                                                    int *out_reserved) {
  size_t i;
  size_t count;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_reserved = 0;
  count = sizeof(k_fortran_keywords) / sizeof(k_fortran_keywords[0]);
  for (i = 0; i < count; i++) {
    if (strcmp(word, k_fortran_keywords[i]) == 0) {
      *out_reserved = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Computes a deterministic 16-bit hash for truncated identifier
 * disambiguation.
 *
 * @param[in] s Input string.
 * @param[out] out_hash Receives 16-bit FNV-style hash.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t fortran_hash16(const char *s,
                                               unsigned int *out_hash) {
  unsigned int h = 2166136261u;
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  while (*s != '\0') {
    h ^= (unsigned int)(unsigned char)(*s++);
    h *= 16777619u;
  }
  *out_hash = (h ^ (h >> 16)) & 0xFFFFu;
  return CDD_C_SUCCESS;
}

/*
 * @brief Sanitizes a C identifier into a valid lowercase Fortran identifier
 * (`<= 63` characters), handling NULL/empty fallbacks and reserved words.
 *
 * @param[in] c_ident Source C identifier (may be NULL or empty).
 * @param[in] fallback_idx Fallback parameter/field index when `c_ident` is
 * NULL/empty.
 * @param[out] out_buf Destination buffer receiving the sanitized identifier.
 * @param[in] out_cap Capacity of `out_buf` in bytes (must be >= 8).
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_sanitize_ident(const char *c_ident,
                                                    size_t fallback_idx,
                                                    char *out_buf,
                                                    size_t out_cap) {
  char tmp[256];
  size_t pos;
  size_t i;
  size_t eff_max;
  int is_res = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (!out_buf || out_cap < 8)
    return CDD_C_ERROR_INVALID_ARGUMENT;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif

  if (!c_ident || c_ident[0] == '\0') {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "arg_%lu",
                                    (unsigned long)fallback_idx);
  }

  eff_max = out_cap - 1;
  if (eff_max > FORTRAN_MAX_IDENT_LEN)
    eff_max = FORTRAN_MAX_IDENT_LEN;

  pos = 0;
  for (i = 0; c_ident[i] != '\0'; i++) {
    unsigned char ch = (unsigned char)c_ident[i];
    char mapped;
    if (isupper(ch)) {
      mapped = (char)tolower(ch);
    } else if (isalnum(ch) || ch == '_') {
      mapped = (char)ch;
    } else {
      mapped = '_';
    }

    if (pos == 0) {
      if (!islower((unsigned char)mapped)) {
        tmp[pos++] = 'f';
        if (mapped != '_')
          tmp[pos++] = '_';
      }
    } else if (mapped == '_' && tmp[pos - 1] == '_') {
      continue;
    }
    if (pos + 1 < sizeof(tmp)) {
      tmp[pos++] = mapped;
    }
  }
  while (pos > 1 && tmp[pos - 1] == '_')
    pos--;
  tmp[pos] = '\0';

  if (pos > eff_max) {
    unsigned int h = 0;
    size_t keep;
    rc = fortran_hash16(c_ident, &h);
    if (rc != CDD_C_SUCCESS)
      return rc;
    keep = eff_max - 5;
    tmp[keep] = '\0';
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s_%04x", tmp, h);
  }

  rc = fortran_is_reserved(tmp, &is_res);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_res) {
    if (pos + 1 > eff_max)
      tmp[eff_max - 1] = '\0';
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s_", tmp);
  }

  return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", tmp);
}

/*
 * @brief Writes a single free-form Fortran code line to `fp`, wrapping lines
 * exceeding 120 columns using valid ISO Fortran free-form `&` continuations.
 *
 * @param[in,out] fp Open output file stream.
 * @param[in] line Single Fortran source line (with or without trailing `\n`).
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL args,
 * or CDD_C_ERROR_IO on stream write failure.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_write_wrapped_line(FILE *fp,
                                                        const char *line) {
  size_t len;
  size_t pos;
  int in_quote;
  char quote_ch;
  cdd_c_error_t rc;

  if (!fp || !line)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  len = strlen(line);
  while (len > 0 && memchr("\r\n", (unsigned char)line[len - 1], 2) != NULL) {
    len--;
  }

  if (len <= FORTRAN_WRAP_COL) {
    if (len > 0) {
      rc = cdd_ffi_write_bytes(fp, line, len);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    return cdd_ffi_write_str(fp, "\n");
  }

  /* Check if comment line */
  {
    size_t lead = 0;
    while (lead < len && memchr(" \t", (unsigned char)line[lead], 2) != NULL)
      lead++;
    if (lead < len && line[lead] == '!') {
      rc = cdd_ffi_write_bytes(fp, line, FORTRAN_WRAP_COL);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_ffi_write_str(fp, "\n");
      if (rc != CDD_C_SUCCESS)
        return rc;
      pos = FORTRAN_WRAP_COL;
      while (pos < len) {
        size_t chunk = (len - pos > FORTRAN_WRAP_COL - 4)
                           ? (FORTRAN_WRAP_COL - 4)
                           : (len - pos);
        rc = cdd_ffi_write_str(fp, "  ! ");
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = cdd_ffi_write_bytes(fp, line + pos, chunk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = cdd_ffi_write_str(fp, "\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
        pos += chunk;
      }
      return CDD_C_SUCCESS;
    }
  }

  pos = 0;
  in_quote = 0;
  quote_ch = '\0';

  for (;;) {
    size_t prefix_cols = (pos == 0) ? 0 : 7; /* "      &" */
    size_t rem = len - pos;
    size_t budget;
    size_t split_rel;
    size_t k;
    int cur_q;
    char cur_qch;
    int split_in_quote;
    int forced_split;

    if (prefix_cols + rem <= FORTRAN_WRAP_COL) {
      rc = cdd_ffi_write_str(fp, "      &");
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rem > 0) {
        rc = cdd_ffi_write_bytes(fp, line + pos, rem);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      return cdd_ffi_write_str(fp, "\n");
    }

    budget = FORTRAN_WRAP_COL - prefix_cols - 2; /* leave room for " &" */
    split_rel = 0;
    cur_q = in_quote;
    cur_qch = quote_ch;

    for (k = 0; k < budget; k++) {
      char c = line[pos + k];
      if (cur_q) {
        if (c == cur_qch) {
          cur_q = 0;
          cur_qch = '\0';
        }
      } else {
        if (c == '"' || c == '\'') {
          cur_q = 1;
          cur_qch = c;
        } else if (memchr(", (", (unsigned char)c, 3) != NULL) {
          split_rel = k + 1;
        }
      }
    }

    forced_split = (split_rel == 0) ? 1 : 0;
    if (forced_split)
      split_rel = budget;

    cur_q = in_quote;
    cur_qch = quote_ch;
    for (k = 0; k < split_rel; k++) {
      char c = line[pos + k];
      if (cur_q && c == cur_qch) {
        cur_q = 0;
        cur_qch = '\0';
      } else if (!cur_q && (c == '"' || c == '\'')) {
        cur_q = 1;
        cur_qch = c;
      }
    }
    split_in_quote = forced_split ? cur_q : 0;

    if (pos > 0) {
      rc = cdd_ffi_write_str(fp, "      &");
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    rc = cdd_ffi_write_bytes(fp, line + pos, split_rel);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_write_str(fp, split_in_quote ? "&\n" : " &\n");
    if (rc != CDD_C_SUCCESS)
      return rc;

    pos += split_rel;
    if (!cur_q) {
      while (pos < len && line[pos] == ' ')
        pos++;
    }
    in_quote = cur_q;
    quote_ch = cur_qch;
  }
}

/*
 * @brief Formats a `printf`-style line and writes it via
 * `cdd_fortran_write_wrapped_line`.
 *
 * @param[in,out] fp Open output file stream.
 * @param[in] fmt Printf-style format string.
 * @return CDD_C_SUCCESS on success, or error code on formatting/I/O failure.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_write_line_fmt(FILE *fp, const char *fmt,
                                                    ...) {
  char buf[4096];
  va_list ap;
  cdd_c_error_t rc;

  va_start(ap, fmt);
  rc = cdd_ffi_vsnprintf_checked(buf, sizeof(buf), fmt, ap);
  if (rc != CDD_C_SUCCESS) {
    va_end(ap);
    return rc;
  }
  va_end(ap);
  return cdd_fortran_write_wrapped_line(fp, buf);
}

/*
 * @brief Normalizes a C integer/enum literal (including C23 hex `0x`, octal
 * `0`, binary `0b`, and `'` digit separators) into an ISO Fortran 2008 constant
 * expression.
 *
 * @param[in] raw Raw C integer literal string.
 * @param[in] kind_name Fortran kind parameter (e.g. `"C_INT"` or
 * `"C_INT64_T"`).
 * @param[out] out_buf Destination buffer.
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_normalize_int_literal(
    const char *raw, const char *kind_name, char *out_buf, size_t out_cap) {
  const char *p;
  size_t len;
  size_t i;
  char digits[128];
  size_t dpos = 0;
  int neg = 0;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  if (raw[0] == '\0') {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "0_%s", kind_name);
  }

  p = raw;
  while (memchr(" \t(", (unsigned char)*p, 3) != NULL)
    p++;
  if (*p == '-') {
    neg = 1;
    p++;
  } else if (*p == '+') {
    p++;
  }
  while (memchr(" \t", (unsigned char)*p, 2) != NULL)
    p++;

  len = strlen(p);
  while (len > 0 && memchr(" \t)uUlL", (unsigned char)p[len - 1], 7) != NULL) {
    len--;
  }
  if (len == 0) {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "0_%s", kind_name);
  }

  if (len > 2 && p[0] == '0' && memchr("xX", (unsigned char)p[1], 2) != NULL) {
    for (i = 2; i < len && dpos + 1 < sizeof(digits); i++) {
      if (p[i] == '\'')
        continue;
      if (!isxdigit((unsigned char)p[i])) {
        return cdd_ffi_snprintf_checked(out_buf, out_cap, "0_%s", kind_name);
      }
      digits[dpos++] = (char)toupper((unsigned char)p[i]);
    }
    digits[dpos] = '\0';
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%sINT(Z'%s', %s)",
                                    neg ? "-" : "", digits, kind_name);
  }

  if (len > 2 && p[0] == '0' && memchr("bB", (unsigned char)p[1], 2) != NULL) {
    for (i = 2; i < len && dpos + 1 < sizeof(digits); i++) {
      if (p[i] == '\'')
        continue;
      if (p[i] != '0' && p[i] != '1') {
        return cdd_ffi_snprintf_checked(out_buf, out_cap, "0_%s", kind_name);
      }
      digits[dpos++] = p[i];
    }
    digits[dpos] = '\0';
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%sINT(B'%s', %s)",
                                    neg ? "-" : "", digits, kind_name);
  }

  if (len > 1 && p[0] == '0' && p[1] >= '0' && p[1] <= '7') {
    for (i = 1; i < len && dpos + 1 < sizeof(digits); i++) {
      if (p[i] == '\'')
        continue;
      if (p[i] < '0' || p[i] > '7') {
        return cdd_ffi_snprintf_checked(out_buf, out_cap, "0_%s", kind_name);
      }
      digits[dpos++] = p[i];
    }
    digits[dpos] = '\0';
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%sINT(O'%s', %s)",
                                    neg ? "-" : "", digits, kind_name);
  }

  for (i = 0; i < len && dpos + 1 < sizeof(digits); i++) {
    if (p[i] == '\'')
      continue;
    if (!isdigit((unsigned char)p[i])) {
      return cdd_ffi_snprintf_checked(out_buf, out_cap, "0_%s", kind_name);
    }
    digits[dpos++] = p[i];
  }
  digits[dpos] = '\0';
  if (dpos == 0) {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "0_%s", kind_name);
  }
  return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s%s_%s", neg ? "-" : "",
                                  digits, kind_name);
}

/*
 * @brief Normalizes a C floating-point literal into a Fortran `REAL(C_DOUBLE)`
 * literal.
 *
 * @param[in] raw Raw C float literal.
 * @param[out] out_buf Destination buffer.
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_normalize_float_literal(const char *raw,
                                                             char *out_buf,
                                                             size_t out_cap) {
  char clean[128];
  size_t pos = 0;
  size_t i;
  int has_dot = 0;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  if (raw[0] == '\0') {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "0.0_C_DOUBLE");
  }

  for (i = 0; raw[i] != '\0' && pos + 4 < sizeof(clean); i++) {
    char c = raw[i];
    if (c == '\'')
      continue;
    if (isdigit((unsigned char)c) ||
        memchr(".eE+-", (unsigned char)c, 5) != NULL) {
      if (memchr(".eE", (unsigned char)c, 3) != NULL)
        has_dot = 1;
      clean[pos++] = c;
    }
  }
  if (pos == 0) {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "0.0_C_DOUBLE");
  }
  if (!has_dot) {
    clean[pos++] = '.';
    clean[pos++] = '0';
  }
  clean[pos] = '\0';
  return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s_C_DOUBLE", clean);
}

/**
 * @brief Looks up a struct/union/enum/typedef node in `ir` and obtains its
 * mapped Fortran identifier from `node_fnames`.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] node_fnames Parallel array of disambiguated Fortran node names.
 * @param[in] ref_name C reference name.
 * @param[out] out_node Receives matched IR node pointer or NULL.
 * @param[out] out_fname Receives disambiguated Fortran name or NULL.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t fortran_resolve_ref(
    const cdd_ffi_ir_t *ir, char **node_fnames, const char *ref_name,
    const cdd_ffi_ir_node_t **out_node, const char **out_fname) {
  size_t i;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_node = NULL;
  *out_fname = NULL;
  if (!ref_name)
    return CDD_C_SUCCESS;

  for (i = 0; i < ir->nodes_count; i++) {
    if (ir->nodes[i].name && strcmp(ir->nodes[i].name, ref_name) == 0 &&
        ir->nodes[i].kind != CDD_FFI_NODE_FUNCTION &&
        ir->nodes[i].kind != CDD_FFI_NODE_MACRO) {
      *out_node = &ir->nodes[i];
      *out_fname = node_fnames[i];
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a symbol name to a comma-separated `IMPORT ::` list if not
 * already present.
 *
 * @param[in,out] io_list Comma-separated symbol list buffer.
 * @param[in] list_cap Capacity of `io_list`.
 * @param[in] sym Non-empty symbol identifier to add.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
static NO_DISCARD cdd_c_error_t fortran_import_add(char *io_list,
                                                   size_t list_cap,
                                                   const char *sym) {
  const char *p;
  size_t sym_len;
  char tmp[1024];
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  sym_len = strlen(sym);
  p = io_list;
  while ((p = strstr(p, sym)) != NULL) {
    int left_ok = (p == io_list || p[-1] == ' ');
    int right_ok = (p[sym_len] == '\0' || p[sym_len] == ',');
    if (left_ok && right_ok)
      return CDD_C_SUCCESS;
    p += sym_len;
  }

  if (io_list[0] == '\0') {
    return cdd_ffi_snprintf_checked(io_list, list_cap, "%s", sym);
  }
  rc = cdd_ffi_snprintf_checked(tmp, sizeof(tmp), "%s, %s", io_list, sym);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_ffi_snprintf_checked(io_list, list_cap, "%s", tmp);
}

/*
 * @brief Maps an unindirected (`pointer_depth == 0`, `array_size <= 0`) FFI
 * base type to its Fortran `ISO_C_BINDING` specifier and records its required
 * `IMPORT ::` symbol.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] node_fnames Parallel array of disambiguated Fortran node names.
 * @param[in] type FFI type descriptor (base kind).
 * @param[out] out_spec Destination buffer for Fortran type specifier.
 * @param[in] spec_cap Capacity of `out_spec`.
 * @param[in,out] io_imports Optional `IMPORT ::` accumulator buffer (may be
 * NULL).
 * @param[in] imports_cap Capacity of `io_imports`.
 * @param[out] out_is_bindable Receives 1 if passable as typed pointee, 0 if
 * opaque/void.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_map_base_type(
    const cdd_ffi_ir_t *ir, char **node_fnames, const cdd_ffi_type_t *type,
    char *out_spec, size_t spec_cap, char *io_imports, size_t imports_cap,
    int *out_is_bindable) {
  const char *imp = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  *out_is_bindable = 1;

  switch (type->kind) {
  case CDD_FFI_KIND_BOOL: {
    imp = "C_BOOL";
    rc = cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s", "LOGICAL(C_BOOL)");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_INT8:
  case CDD_FFI_KIND_UINT8: {
    imp = "C_INT8_T";
    rc =
        cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s", "INTEGER(C_INT8_T)");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_INT16:
  case CDD_FFI_KIND_UINT16: {
    imp = "C_INT16_T";
    rc = cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s",
                                  "INTEGER(C_INT16_T)");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_INT32:
  case CDD_FFI_KIND_UINT32: {
    imp = "C_INT32_T";
    rc = cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s",
                                  "INTEGER(C_INT32_T)");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_INT64:
  case CDD_FFI_KIND_UINT64: {
    imp = "C_INT64_T";
    rc = cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s",
                                  "INTEGER(C_INT64_T)");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_FLOAT32: {
    imp = "C_FLOAT";
    rc = cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s", "REAL(C_FLOAT)");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_FLOAT64: {
    imp = "C_DOUBLE";
    rc = cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s", "REAL(C_DOUBLE)");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_ENUM_REF: {
    imp = "C_INT";
    rc = cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s", "INTEGER(C_INT)");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_TYPEDEF_REF: {
    const cdd_ffi_ir_node_t *rn = NULL;
    const char *rfn = NULL;
    if (type->ref_name && (strcmp(type->ref_name, "size_t") == 0 ||
                           strcmp(type->ref_name, "uintptr_t") == 0)) {
      imp = "C_SIZE_T";
      rc = cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s",
                                    "INTEGER(C_SIZE_T)");
      if (rc != CDD_C_SUCCESS)
        return rc;
      break;
    }
    rc = fortran_resolve_ref(ir, node_fnames, type->ref_name, &rn, &rfn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rn && rn->kind == CDD_FFI_NODE_TYPEDEF) {
      return cdd_fortran_map_base_type(
          ir, node_fnames, &rn->return_or_base_type, out_spec, spec_cap,
          io_imports, imports_cap, out_is_bindable);
    }
    *out_is_bindable = 0;
    imp = "C_PTR";
    rc = cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s", "TYPE(C_PTR)");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_STRUCT_REF:
  case CDD_FFI_KIND_TEMPLATE_STRUCT_REF: {
    const cdd_ffi_ir_node_t *rn = NULL;
    const char *rfn = NULL;
    rc = fortran_resolve_ref(ir, node_fnames, type->ref_name, &rn, &rfn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rn &&
        (rn->kind == CDD_FFI_NODE_STRUCT || rn->kind == CDD_FFI_NODE_UNION)) {
      if (rn->fields_count == 0) {
        *out_is_bindable = 0;
      }
      imp = rfn;
      rc = cdd_ffi_snprintf_checked(out_spec, spec_cap, "TYPE(%s)", rfn);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      *out_is_bindable = 0;
      imp = "C_PTR";
      rc = cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s", "TYPE(C_PTR)");
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    break;
  }
  case CDD_FFI_KIND_FUNCTION_PTR: {
    *out_is_bindable = 0;
    imp = "C_FUNPTR";
    rc = cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s", "TYPE(C_FUNPTR)");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_VOID:
  case CDD_FFI_KIND_OPAQUE_PTR:
  default: {
    *out_is_bindable = 0;
    imp = "C_PTR";
    rc = cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s", "TYPE(C_PTR)");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  }

  if (io_imports) {
    rc = fortran_import_add(io_imports, imports_cap, imp);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Formats a dummy argument declaration inside a `BIND(C)` `INTERFACE`
 * block with exact ISO Fortran 2003/2008 `VALUE`, `INTENT`, and `DIMENSION`
 * attributes.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] node_fnames Parallel array of disambiguated Fortran node names.
 * @param[in] fld Parameter field descriptor.
 * @param[in] arg_name Sanitized Fortran dummy argument name.
 * @param[out] out_decl Destination buffer for full declaration line.
 * @param[in] decl_cap Capacity of `out_decl`.
 * @param[in,out] io_imports `IMPORT ::` symbol list accumulator.
 * @param[in] imports_cap Capacity of `io_imports`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_format_param_decl(
    const cdd_ffi_ir_t *ir, char **node_fnames, const cdd_ffi_field_t *fld,
    const char *arg_name, char *out_decl, size_t decl_cap, char *io_imports,
    size_t imports_cap) {
  char base_spec[256];
  int is_bindable = 0;
  cdd_c_error_t rc;

  /* Fixed-size C array parameter (`T arr[N]`): pass by reference, NO VALUE */
  if (fld->type.array_size > 0 && fld->type.pointer_depth == 0) {
    const char *intent_attr = "";
    if (fld->intent == CDD_FFI_INTENT_OUT)
      intent_attr = ", INTENT(OUT)";
    else if (fld->intent == CDD_FFI_INTENT_INOUT)
      intent_attr = ", INTENT(INOUT)";
    else if (fld->type.is_const || fld->intent == CDD_FFI_INTENT_IN)
      intent_attr = ", INTENT(IN)";

    if (fld->type.kind == CDD_FFI_KIND_INT8) {
      rc = fortran_import_add(io_imports, imports_cap, "C_CHAR");
      if (rc != CDD_C_SUCCESS)
        return rc;
      return cdd_ffi_snprintf_checked(
          out_decl, decl_cap,
          "      CHARACTER(KIND=C_CHAR), DIMENSION(%ld)%s :: %s",
          fld->type.array_size, intent_attr, arg_name);
    }
    rc = cdd_fortran_map_base_type(ir, node_fnames, &fld->type, base_spec,
                                   sizeof(base_spec), io_imports, imports_cap,
                                   &is_bindable);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return cdd_ffi_snprintf_checked(
        out_decl, decl_cap, "      %s, DIMENSION(%ld)%s :: %s", base_spec,
        fld->type.array_size, intent_attr, arg_name);
  }

  /* Pass-by-value C scalars, function pointers, opaque handles, and structs */
  if (fld->type.pointer_depth == 0) {
    rc = cdd_fortran_map_base_type(ir, node_fnames, &fld->type, base_spec,
                                   sizeof(base_spec), io_imports, imports_cap,
                                   &is_bindable);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return cdd_ffi_snprintf_checked(out_decl, decl_cap, "      %s, VALUE :: %s",
                                    base_spec, arg_name);
  }

  /* Single-indirection C pointers (`pointer_depth == 1`) */
  if (fld->type.pointer_depth == 1) {
    /* `const char *` C string input */
    if ((fld->type.kind == CDD_FFI_KIND_INT8 ||
         fld->type.kind == CDD_FFI_KIND_UINT8) &&
        (fld->type.is_const || fld->intent == CDD_FFI_INTENT_IN) &&
        fld->intent != CDD_FFI_INTENT_OUT &&
        fld->intent != CDD_FFI_INTENT_INOUT) {
      rc = fortran_import_add(io_imports, imports_cap, "C_CHAR");
      if (rc != CDD_C_SUCCESS)
        return rc;
      return cdd_ffi_snprintf_checked(
          out_decl, decl_cap,
          "      CHARACTER(KIND=C_CHAR), DIMENSION(*), INTENT(IN) :: %s",
          arg_name);
    }

    /* Mutable `char *` output or input-output character buffer */
    if (fld->type.kind == CDD_FFI_KIND_INT8 &&
        (fld->intent == CDD_FFI_INTENT_OUT ||
         fld->intent == CDD_FFI_INTENT_INOUT)) {
      rc = fortran_import_add(io_imports, imports_cap, "C_CHAR");
      if (rc != CDD_C_SUCCESS)
        return rc;
      return cdd_ffi_snprintf_checked(
          out_decl, decl_cap,
          "      CHARACTER(KIND=C_CHAR), DIMENSION(*), INTENT(%s) :: %s",
          (fld->intent == CDD_FFI_INTENT_OUT) ? "OUT" : "INOUT", arg_name);
    }

    if (fld->type.kind != CDD_FFI_KIND_VOID &&
        fld->type.kind != CDD_FFI_KIND_OPAQUE_PTR &&
        fld->type.kind != CDD_FFI_KIND_FUNCTION_PTR) {
      char trial_imports[1024];
      rc = cdd_ffi_snprintf_checked(trial_imports, sizeof(trial_imports), "%s",
                                    io_imports);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_fortran_map_base_type(ir, node_fnames, &fld->type, base_spec,
                                     sizeof(base_spec), trial_imports,
                                     sizeof(trial_imports), &is_bindable);
      if (rc != CDD_C_SUCCESS)
        return rc;

      if (is_bindable) {
        const char *ptr_intent = NULL;
        if (fld->intent == CDD_FFI_INTENT_OUT) {
          ptr_intent = "OUT";
        } else if (fld->intent == CDD_FFI_INTENT_INOUT) {
          ptr_intent = "INOUT";
        } else if (fld->type.is_const || fld->intent == CDD_FFI_INTENT_IN) {
          ptr_intent = "IN";
        }
        if (ptr_intent) {
          rc = cdd_ffi_snprintf_checked(io_imports, imports_cap, "%s",
                                        trial_imports);
          if (rc != CDD_C_SUCCESS)
            return rc;
          return cdd_ffi_snprintf_checked(out_decl, decl_cap,
                                          "      %s, INTENT(%s) :: %s",
                                          base_spec, ptr_intent, arg_name);
        }
      }
    }
  }

  /* Double-indirection C out-handles (`T **`, `void **`) via C_PTR reference */
  if (fld->type.pointer_depth == 2 && (fld->intent == CDD_FFI_INTENT_OUT ||
                                       fld->intent == CDD_FFI_INTENT_INOUT)) {
    rc = fortran_import_add(io_imports, imports_cap, "C_PTR");
    if (rc != CDD_C_SUCCESS)
      return rc;
    return cdd_ffi_snprintf_checked(
        out_decl, decl_cap, "      TYPE(C_PTR), INTENT(%s) :: %s",
        (fld->intent == CDD_FFI_INTENT_OUT) ? "OUT" : "INOUT", arg_name);
  }

  /* Generic `void *`, opaque struct pointers, unannotated pointers, `T **` */
  rc = fortran_import_add(io_imports, imports_cap, "C_PTR");
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_ffi_snprintf_checked(out_decl, decl_cap,
                                  "      TYPE(C_PTR), VALUE :: %s", arg_name);
}

/*
 * @brief Formats a function return type declaration inside a `BIND(C)`
 * `FUNCTION ... RESULT(cdd_ret_)` block.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] node_fnames Parallel array of disambiguated Fortran node names.
 * @param[in] ret_type Return FFI type descriptor.
 * @param[out] out_spec Destination buffer for return Fortran type specifier.
 * @param[in] spec_cap Capacity of `out_spec`.
 * @param[in,out] io_imports `IMPORT ::` symbol list accumulator.
 * @param[in] imports_cap Capacity of `io_imports`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_format_return_spec(
    const cdd_ffi_ir_t *ir, char **node_fnames, const cdd_ffi_type_t *ret_type,
    char *out_spec, size_t spec_cap, char *io_imports, size_t imports_cap) {
  int is_bindable = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (ret_type->pointer_depth > 0 ||
      ret_type->kind == CDD_FFI_KIND_OPAQUE_PTR) {
    if (io_imports) {
      rc = fortran_import_add(io_imports, imports_cap, "C_PTR");
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    return cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s", "TYPE(C_PTR)");
  }
  if (ret_type->kind == CDD_FFI_KIND_FUNCTION_PTR) {
    if (io_imports) {
      rc = fortran_import_add(io_imports, imports_cap, "C_FUNPTR");
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    return cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s", "TYPE(C_FUNPTR)");
  }
  rc = cdd_fortran_map_base_type(ir, node_fnames, ret_type, out_spec, spec_cap,
                                 io_imports, imports_cap, &is_bindable);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!is_bindable) {
    if (io_imports) {
      rc = fortran_import_add(io_imports, imports_cap, "C_PTR");
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    return cdd_ffi_snprintf_checked(out_spec, spec_cap, "%s", "TYPE(C_PTR)");
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if a function parameter is mapped as a `const char *` C string
 * (`CHARACTER(KIND=C_CHAR), DIMENSION(*), INTENT(IN)`).
 *
 * @param[in] fld Parameter field descriptor.
 * @param[out] out_is_cstr Receives 1 if C string input, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t
cdd_fortran_is_const_cstr_param(const cdd_ffi_field_t *fld, int *out_is_cstr) {
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_is_cstr =
      (fld->type.pointer_depth == 1 && fld->type.array_size <= 0 &&
       (fld->type.kind == CDD_FFI_KIND_INT8 ||
        fld->type.kind == CDD_FFI_KIND_UINT8) &&
       (fld->type.is_const || fld->intent == CDD_FFI_INTENT_IN) &&
       fld->intent != CDD_FFI_INTENT_OUT && fld->intent != CDD_FFI_INTENT_INOUT)
          ? 1
          : 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if a function return type is `const char *` / `char *` eligible
 * for Fortran `CHARACTER(LEN=:), ALLOCATABLE` conversion in `CONTAINS`.
 *
 * @param[in] ret_type Return type descriptor.
 * @param[out] out_is_cstr_ret Receives 1 if `char *` return, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_fortran_is_cstr_return(
    const cdd_ffi_type_t *ret_type, int *out_is_cstr_ret) {
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_is_cstr_ret =
      (ret_type->pointer_depth == 1 && ret_type->array_size <= 0 &&
       ret_type->kind == CDD_FFI_KIND_INT8)
          ? 1
          : 0;
  return CDD_C_SUCCESS;
}
