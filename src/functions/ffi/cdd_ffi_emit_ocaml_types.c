/**
 * @file cdd_ffi_emit_ocaml_types.c
 * @brief OCaml identifier sanitization, literal normalization, Ctypes type-pair
 * formatting, and odoc comment helpers.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "cdd_ffi_emit_ocaml_internal.h"
#include "c_cdd/format_specifiers.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/** @brief Complete table of OCaml reserved keywords and shadowed Ctypes names.
 */
static const char *const k_ocaml_keywords[] = {
    "and",          "as",         "assert",   "asr",       "begin",
    "class",        "constraint", "do",       "done",      "downto",
    "else",         "end",        "effect",   "exception", "external",
    "false",        "for",        "fun",      "function",  "functor",
    "if",           "in",         "include",  "inherit",   "initializer",
    "land",         "lazy",       "let",      "lor",       "lsl",
    "lsr",          "lxor",       "match",    "method",    "mod",
    "module",       "mutable",    "new",      "nonrec",    "object",
    "of",           "open",       "or",       "private",   "rec",
    "sig",          "struct",     "then",     "to",        "true",
    "try",          "type",       "val",      "virtual",   "when",
    "while",        "with",       "unit",     "int",       "int32",
    "int64",        "nativeint",  "char",     "string",    "float",
    "double",       "bool",       "void",     "ptr",       "array",
    "field",        "seal",       "view",     "structure", "union",
    "foreign",      "returning",  "int8_t",   "uint8_t",   "int16_t",
    "uint16_t",     "int32_t",    "uint32_t", "int64_t",   "uint64_t",
    "static_funptr"};

/**
 * @brief Checks whether `word` matches an OCaml keyword or Ctypes combinator.
 *
 * @param[in] word Candidate lowercase identifier.
 * @param[out] out_is_kw Receives 1 if reserved, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t ocaml_is_reserved(const char *word,
                                                  int *out_is_kw) {
  size_t i;
  size_t count;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_is_kw = 0;
  count = sizeof(k_ocaml_keywords) / sizeof(k_ocaml_keywords[0]);
  for (i = 0; i < count; i++) {
    if (strcmp(word, k_ocaml_keywords[i]) == 0) {
      *out_is_kw = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Sanitizes an arbitrary C identifier into a valid lowercase OCaml
 * identifier (`[a-z_][a-zA-Z0-9_']*`), escaping reserved words by appending
 * `_`.
 *
 * @param[in] c_ident Source C identifier (may be NULL or empty).
 * @param[out] out_buf Destination buffer.
 * @param[in] out_cap Capacity of `out_buf` in bytes (must be >= 4).
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_sanitize_lid(const char *c_ident,
                                                char *out_buf, size_t out_cap) {
  size_t pos;
  size_t i;
  size_t max_len;
  int is_kw;
  cdd_c_error_t rc;

  if (!out_buf || out_cap < 4)
    return CDD_C_ERROR_INVALID_ARGUMENT;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif

  out_buf[0] = '\0';
  if (!c_ident || c_ident[0] == '\0') {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "unnamed_");
  }

  max_len = out_cap - 2;
  if (max_len > 96)
    max_len = 96;

  pos = 0;
  for (i = 0; c_ident[i] != '\0' && pos < max_len; i++) {
    unsigned char ch = (unsigned char)c_ident[i];
    if (isupper(ch)) {
      if (i > 0 && (islower((unsigned char)c_ident[i - 1]) ||
                    isdigit((unsigned char)c_ident[i - 1]) ||
                    (isupper((unsigned char)c_ident[i - 1]) &&
                     islower((unsigned char)c_ident[i + 1])))) {
        if (pos + 1 < max_len) {
          out_buf[pos++] = '_';
        }
      }
      out_buf[pos++] = (char)tolower(ch);
    } else if (isalnum(ch) || memchr("_'", ch, 2) != NULL) {
      if (pos == 0 && (isdigit(ch) || ch == '\'')) {
        out_buf[pos++] = 'v';
        out_buf[pos++] = '_';
      }
      if (pos < max_len) {
        out_buf[pos++] = (char)ch;
      }
    } else {
      if (pos == 0 || out_buf[pos - 1] != '_') {
        out_buf[pos++] = '_';
      }
    }
  }
  out_buf[pos] = '\0';

  if (pos == 1 && out_buf[0] == '_') {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "unnamed_");
  }

  rc = ocaml_is_reserved(out_buf, &is_kw);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_kw) {
    out_buf[pos++] = '_';
    out_buf[pos] = '\0';
  }

  return CDD_C_SUCCESS;
}

/*
 * @brief Sanitizes an arbitrary C identifier into a valid capitalized OCaml
 * module or variant constructor identifier (`[A-Z][a-zA-Z0-9_']*`).
 *
 * @param[in] c_ident Source C identifier (may be NULL or empty).
 * @param[out] out_buf Destination buffer.
 * @param[in] out_cap Capacity of `out_buf` in bytes (must be >= 4).
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_INVALID_ARGUMENT.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_sanitize_uid(const char *c_ident,
                                                char *out_buf, size_t out_cap) {
  size_t pos;
  size_t i;
  size_t max_len;
  const char *p;

  if (!out_buf || out_cap < 4)
    return CDD_C_ERROR_INVALID_ARGUMENT;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif

  out_buf[0] = '\0';
  if (!c_ident) {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "Unnamed");
  }

  p = c_ident;
  while (*p != '\0' && !isalnum((unsigned char)*p))
    p++;
  if (*p == '\0') {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "Unnamed");
  }

  max_len = out_cap - 1;
  if (max_len > 96)
    max_len = 96;

  pos = 0;
  if (isdigit((unsigned char)*p)) {
    out_buf[pos++] = 'M';
    out_buf[pos++] = '_';
  } else if (islower((unsigned char)*p)) {
    out_buf[pos++] = (char)toupper((unsigned char)*p);
    p++;
  } else {
    out_buf[pos++] = *p;
    p++;
  }

  for (i = 0; p[i] != '\0' && pos < max_len; i++) {
    unsigned char ch = (unsigned char)p[i];
    if (isalnum(ch) || memchr("_'", ch, 2) != NULL) {
      out_buf[pos++] = (char)ch;
    } else if (out_buf[pos - 1] != '_') {
      out_buf[pos++] = '_';
    }
  }
  out_buf[pos] = '\0';
  return CDD_C_SUCCESS;
}

/*
 * @brief Normalizes a C integer/enum literal (including C23 hex, binary, octal,
 * and `'` digit separators) into a valid OCaml `int` literal expression.
 *
 * @param[in] raw Raw C integer literal string.
 * @param[out] out_buf Destination buffer for OCaml literal (`out_cap >= 16`).
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_normalize_int_literal(const char *raw,
                                                         char *out_buf,
                                                         size_t out_cap) {
  const char *p;
  size_t len;
  size_t pos;
  size_t i;
  int neg;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  if (raw[0] == '\0') {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "0");
  }

  p = raw;
  while (memchr(" \t(", (unsigned char)*p, 3) != NULL)
    p++;

  neg = 0;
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
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "0");
  }

  pos = 0;
  if (neg) {
    out_buf[pos++] = '(';
    out_buf[pos++] = '-';
  }

  if (len > 2 && p[0] == '0' &&
      memchr("xXbB", (unsigned char)p[1], 4) != NULL) {
    out_buf[pos++] = '0';
    out_buf[pos++] = (char)tolower((unsigned char)p[1]);
    i = 2;
  } else if (len > 1 && p[0] == '0' && p[1] >= '0' && p[1] <= '7') {
    out_buf[pos++] = '0';
    out_buf[pos++] = 'o';
    i = 1;
  } else {
    i = 0;
  }

  for (; i < len && pos + 2 < out_cap; i++) {
    char c = p[i];
    if (c == '\'') {
      out_buf[pos++] = '_';
    } else if (isalnum((unsigned char)c) || c == '_') {
      out_buf[pos++] = c;
    } else {
      return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "0");
    }
  }

  if (neg) {
    out_buf[pos++] = ')';
  }
  out_buf[pos] = '\0';
  return CDD_C_SUCCESS;
}

/*
 * @brief Normalizes a C floating-point literal into a valid OCaml `float`
 * literal.
 *
 * @param[in] raw Raw C float literal string.
 * @param[out] out_buf Destination buffer (`out_cap >= 16`).
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_normalize_float_literal(const char *raw,
                                                           char *out_buf,
                                                           size_t out_cap) {
  size_t i;
  size_t pos;
  int has_dot_or_exp;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  if (raw[0] == '\0') {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "0.0");
  }

  pos = 0;
  has_dot_or_exp = 0;
  for (i = 0; raw[i] != '\0' && pos + 3 < out_cap; i++) {
    char c = raw[i];
    if (c == '\'') {
      out_buf[pos++] = '_';
    } else if (isdigit((unsigned char)c) ||
               memchr(".eE+-", (unsigned char)c, 5) != NULL) {
      if (memchr(".eE", (unsigned char)c, 3) != NULL)
        has_dot_or_exp = 1;
      out_buf[pos++] = c;
    }
  }
  if (pos == 0) {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", "0.0");
  }
  if (!has_dot_or_exp) {
    out_buf[pos++] = '.';
    out_buf[pos++] = '0';
  }
  out_buf[pos] = '\0';
  return CDD_C_SUCCESS;
}

/**
 * @brief Finds a node by exact C name and kind mask in `ir`.
 *
 * @param[in] ir FFI IR to search (non-NULL).
 * @param[in] name Target C symbol name.
 * @param[out] out_node Receives pointer to matching node, or NULL if not found.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
ocaml_find_ir_node(const cdd_ffi_ir_t *ir, const char *name,
                   const cdd_ffi_ir_node_t **out_node) {
  size_t i;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_node = NULL;
  if (!name)
    return CDD_C_SUCCESS;

  for (i = 0; i < ir->nodes_count; i++) {
    if (ir->nodes[i].name && strcmp(ir->nodes[i].name, name) == 0 &&
        ir->nodes[i].kind != CDD_FFI_NODE_FUNCTION &&
        ir->nodes[i].kind != CDD_FFI_NODE_MACRO) {
      *out_node = &ir->nodes[i];
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Formats both the OCaml `Ctypes` combinator expression (`ctyp_buf`) and
 * the corresponding `.mli` OCaml type expression (`ml_buf`) for an FFI type.
 *
 * @param[in] ir Enclosing FFI IR (used to resolve struct/union/enum/typedef
 * refs).
 * @param[in] type FFI type descriptor.
 * @param[in] for_out_param Non-zero if parameter is `[out]`/`[inout]` (avoid
 * mapping `char *` to immutable `string`).
 * @param[out] ctyp_buf Output buffer for `Ctypes` value combinator.
 * @param[in] ctyp_cap Capacity of `ctyp_buf`.
 * @param[out] ml_buf Output buffer for OCaml `.mli` type signature.
 * @param[in] ml_cap Capacity of `ml_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_format_type_pair(
    const cdd_ffi_ir_t *ir, const cdd_ffi_type_t *type, int for_out_param,
    char *ctyp_buf, size_t ctyp_cap, char *ml_buf, size_t ml_cap) {
  char base_ctyp[1024];
  char base_ml[1024];
  int eff_ptr_depth;
  int p;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  eff_ptr_depth = type->pointer_depth;

  if (type->pointer_depth == 1 && !for_out_param && type->array_size <= 0 &&
      (type->kind == CDD_FFI_KIND_INT8 || type->kind == CDD_FFI_KIND_UINT8) &&
      type->is_const) {
    rc = cdd_ffi_snprintf_checked(ctyp_buf, ctyp_cap, "%s", "string");
    if (rc != CDD_C_SUCCESS)
      return rc;
    return cdd_ffi_snprintf_checked(ml_buf, ml_cap, "%s", "string");
  }

  switch (type->kind) {
  case CDD_FFI_KIND_VOID: {
    rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s", "void");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s", "unit");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_BOOL: {
    rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s", "bool");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s", "bool");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_INT8: {
    rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s", "char");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s", "char");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_UINT8: {
    rc =
        cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s", "uint8_t");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s",
                                  "Unsigned.uint8");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_INT16: {
    rc =
        cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s", "int16_t");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s", "int");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_UINT16: {
    rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s",
                                  "uint16_t");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s",
                                  "Unsigned.uint16");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_INT32: {
    rc =
        cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s", "int32_t");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s", "int32");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_UINT32: {
    rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s",
                                  "uint32_t");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s",
                                  "Unsigned.uint32");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_INT64: {
    rc =
        cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s", "int64_t");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s", "int64");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_UINT64: {
    rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s",
                                  "uint64_t");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s",
                                  "Unsigned.uint64");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_FLOAT32: {
    rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s", "float");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s", "float");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_FLOAT64: {
    rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s", "double");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s", "float");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case CDD_FFI_KIND_STRUCT_REF:
  case CDD_FFI_KIND_TEMPLATE_STRUCT_REF:
  case CDD_FFI_KIND_ENUM_REF:
  case CDD_FFI_KIND_TYPEDEF_REF: {
    const cdd_ffi_ir_node_t *ref_node = NULL;
    if (type->ref_name && strcmp(type->ref_name, "cdd_ffi_error_t") == 0) {
      rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s",
                                    "cdd_ffi_error_t");
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s",
                                    "cdd_ffi_error_t structure");
      if (rc != CDD_C_SUCCESS)
        return rc;
      break;
    }
    if (type->ref_name && (strcmp(type->ref_name, "size_t") == 0 ||
                           strcmp(type->ref_name, "uintptr_t") == 0)) {
      rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s",
                                    "size_t");
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s",
                                    "Unsigned.size_t");
      if (rc != CDD_C_SUCCESS)
        return rc;
      break;
    }
    rc = ocaml_find_ir_node(ir, type->ref_name, &ref_node);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ref_node) {
      char ref_lid[128];
      rc = cdd_ocaml_sanitize_lid(ref_node->name, ref_lid, sizeof(ref_lid));
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc =
          cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s", ref_lid);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (ref_node->kind == CDD_FFI_NODE_STRUCT) {
        rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s structure",
                                      ref_lid);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (ref_node->kind == CDD_FFI_NODE_UNION) {
        rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s union",
                                      ref_lid);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s", ref_lid);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    } else if (type->kind == CDD_FFI_KIND_ENUM_REF) {
      rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s",
                                    "int32_t");
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s", "int32");
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s",
                                    "(ptr void)");
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s", "unit ptr");
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (eff_ptr_depth > 0)
        eff_ptr_depth--;
    }
    break;
  }
  case CDD_FFI_KIND_FUNCTION_PTR: {
    if (type->fn_return_type && !type->fn_is_variadic) {
      char sig_ctyp[1024];
      char sig_ml[1024];
      char ret_c[256];
      char ret_m[256];
      size_t k;

      sig_ctyp[0] = '\0';
      sig_ml[0] = '\0';
      if (type->fn_params_count == 0) {
        rc = cdd_ffi_snprintf_checked(sig_ctyp, sizeof(sig_ctyp), "%s",
                                      "void @-> ");
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = cdd_ffi_snprintf_checked(sig_ml, sizeof(sig_ml), "%s", "unit -> ");
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        for (k = 0; k < type->fn_params_count; k++) {
          char pc[256];
          char pm[256];
          char tmp_c[1024];
          char tmp_m[1024];
          rc = cdd_ocaml_format_type_pair(ir, &type->fn_params[k].type, 0, pc,
                                          sizeof(pc), pm, sizeof(pm));
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = cdd_ffi_snprintf_checked(tmp_c, sizeof(tmp_c), "%s%s @-> ",
                                        sig_ctyp, pc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc =
              cdd_ffi_snprintf_checked(sig_ctyp, sizeof(sig_ctyp), "%s", tmp_c);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = cdd_ffi_snprintf_checked(tmp_m, sizeof(tmp_m), "%s%s -> ",
                                        sig_ml, pm);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = cdd_ffi_snprintf_checked(sig_ml, sizeof(sig_ml), "%s", tmp_m);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      rc = cdd_ocaml_format_type_pair(ir, type->fn_return_type, 0, ret_c,
                                      sizeof(ret_c), ret_m, sizeof(ret_m));
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp),
                                    "(Foreign.funptr (%sreturning %s))",
                                    sig_ctyp, ret_c);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "(%s%s)", sig_ml,
                                    ret_m);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      rc =
          cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s",
                                   "(static_funptr (void @-> returning void))");
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s",
                                    "(unit -> unit) static_funptr");
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    break;
  }
  case CDD_FFI_KIND_OPAQUE_PTR:
  default: {
    rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s",
                                  "(ptr void)");
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s", "unit ptr");
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  }

  for (p = 0; p < eff_ptr_depth; p++) {
    char next_c[512];
    char next_m[512];
    rc =
        cdd_ffi_snprintf_checked(next_c, sizeof(next_c), "(ptr %s)", base_ctyp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s", next_c);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(next_m, sizeof(next_m), "%s ptr", base_ml);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s", next_m);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  if (type->array_size > 0) {
    char next_c[512];
    char next_m[512];
    rc = cdd_ffi_snprintf_checked(next_c, sizeof(next_c),
                                  "(Ctypes.array %ld %s)", type->array_size,
                                  base_ctyp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ctyp, sizeof(base_ctyp), "%s", next_c);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(next_m, sizeof(next_m), "%s Ctypes.carray",
                                  base_ml);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_snprintf_checked(base_ml, sizeof(base_ml), "%s", next_m);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  rc = cdd_ffi_snprintf_checked(ctyp_buf, ctyp_cap, "%s", base_ctyp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_ffi_snprintf_checked(ml_buf, ml_cap, "%s", base_ml);
}

/*
 * @brief Determines the default zero-value OCaml expression for allocating a
 * pointee `Ctypes` storage slot via `Ctypes.allocate`.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] pointee Pointee FFI type (pointer_depth decremented by 1).
 * @param[out] zero_buf Output buffer receiving the zero initializer expression.
 * @param[in] zero_cap Capacity of `zero_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_pointee_zero_expr(
    const cdd_ffi_ir_t *ir, const cdd_ffi_type_t *pointee, char *zero_buf,
    size_t zero_cap) {
  if (pointee->kind == CDD_FFI_KIND_OPAQUE_PTR ||
      (pointee->pointer_depth == 1 && pointee->kind == CDD_FFI_KIND_VOID)) {
    return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "%s", "null");
  }
  if (pointee->pointer_depth > 0) {
    cdd_ffi_type_t inner = *pointee;
    char inner_ctyp[384];
    char inner_ml[384];
    cdd_c_error_t rc;
    inner.pointer_depth = pointee->pointer_depth - 1;
    rc = cdd_ocaml_format_type_pair(ir, &inner, 1, inner_ctyp,
                                    sizeof(inner_ctyp), inner_ml,
                                    sizeof(inner_ml));
    if (rc != CDD_C_SUCCESS)
      return rc;
    return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "(from_voidp %s null)",
                                    inner_ctyp);
  }

  switch (pointee->kind) {
  case CDD_FFI_KIND_BOOL: {
    return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "%s", "false");
  }
  case CDD_FFI_KIND_INT8: {
    return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "%s", "'\\000'");
  }
  case CDD_FFI_KIND_UINT8: {
    return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "%s",
                                    "Unsigned.UInt8.zero");
  }
  case CDD_FFI_KIND_INT16: {
    return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "%s", "0");
  }
  case CDD_FFI_KIND_UINT16: {
    return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "%s",
                                    "Unsigned.UInt16.zero");
  }
  case CDD_FFI_KIND_INT32: {
    return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "%s", "0l");
  }
  case CDD_FFI_KIND_UINT32: {
    return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "%s",
                                    "Unsigned.UInt32.zero");
  }
  case CDD_FFI_KIND_INT64: {
    return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "%s", "0L");
  }
  case CDD_FFI_KIND_UINT64: {
    return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "%s",
                                    "Unsigned.UInt64.zero");
  }
  case CDD_FFI_KIND_FLOAT32:
  case CDD_FFI_KIND_FLOAT64: {
    return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "%s", "0.0");
  }
  case CDD_FFI_KIND_STRUCT_REF:
  case CDD_FFI_KIND_TYPEDEF_REF:
  default: {
    const cdd_ffi_ir_node_t *rn = NULL;
    cdd_c_error_t rc;
    if (pointee->ref_name &&
        strcmp(pointee->ref_name, "cdd_ffi_error_t") == 0) {
      return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "%s",
                                      "(make cdd_ffi_error_t)");
    }
    if (pointee->ref_name && (strcmp(pointee->ref_name, "size_t") == 0 ||
                              strcmp(pointee->ref_name, "uintptr_t") == 0)) {
      return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "%s",
                                      "Unsigned.Size_t.zero");
    }
    rc = ocaml_find_ir_node(ir, pointee->ref_name, &rn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rn && rn->kind == CDD_FFI_NODE_TYPEDEF &&
        rn->return_or_base_type.pointer_depth == 0 &&
        rn->return_or_base_type.ref_name) {
      rc = ocaml_find_ir_node(ir, rn->return_or_base_type.ref_name, &rn);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (rn &&
        (rn->kind == CDD_FFI_NODE_STRUCT || rn->kind == CDD_FFI_NODE_UNION)) {
      char rlid[128];
      rc = cdd_ocaml_sanitize_lid(rn->name, rlid, sizeof(rlid));
      if (rc != CDD_C_SUCCESS)
        return rc;
      return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "(make %s)", rlid);
    }
    if (rn && rn->kind == CDD_FFI_NODE_ENUM) {
      char ruid[128];
      rc = cdd_ocaml_sanitize_uid(rn->name, ruid, sizeof(ruid));
      if (rc != CDD_C_SUCCESS)
        return rc;
      return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "(%s.of_int 0)",
                                      ruid);
    }
    return cdd_ffi_snprintf_checked(zero_buf, zero_cap, "%s", "0l");
  }
  }
}

/*
 * @brief Checks if an FFI parameter is a marshaled `[out]` or `[inout]` typed
 * single-indirection pointer eligible for `Ctypes.allocate` wrapping.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] f Function parameter field.
 * @param[out] out_is_marshaled Receives 1 if eligible, 0 otherwise.
 * @param[out] out_pointee Receives dereferenced pointee type when eligible.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t
cdd_ocaml_check_out_param(const cdd_ffi_ir_t *ir, const cdd_ffi_field_t *f,
                          int *out_is_marshaled, cdd_ffi_type_t *out_pointee) {
  const cdd_ffi_ir_node_t *rn = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_is_marshaled = 0;
  memset(out_pointee, 0, sizeof(*out_pointee));

  if (f->intent != CDD_FFI_INTENT_OUT && f->intent != CDD_FFI_INTENT_INOUT &&
      !(f->intent == CDD_FFI_INTENT_UNKNOWN && f->name &&
        strncmp(f->name, "out_", 4) == 0))
    return CDD_C_SUCCESS;
  if (f->type.pointer_depth < 1 || f->type.array_size > 0 ||
      f->array_length_ref != NULL)
    return CDD_C_SUCCESS;
  if (f->type.pointer_depth == 1 && f->type.kind == CDD_FFI_KIND_VOID)
    return CDD_C_SUCCESS;

  if (f->type.pointer_depth == 1 &&
      (f->type.kind == CDD_FFI_KIND_STRUCT_REF ||
       f->type.kind == CDD_FFI_KIND_TYPEDEF_REF)) {
    size_t rlen;
    if (!f->type.ref_name)
      return CDD_C_SUCCESS;
    rlen = strlen(f->type.ref_name);
    if (rlen >= 10 && strcmp(f->type.ref_name + rlen - 10, "bigbytes_t") == 0) {
      return CDD_C_SUCCESS;
    }
    if (strcmp(f->type.ref_name, "cdd_ffi_error_t") != 0 &&
        strcmp(f->type.ref_name, "size_t") != 0 &&
        strcmp(f->type.ref_name, "uintptr_t") != 0) {
      rc = ocaml_find_ir_node(ir, f->type.ref_name, &rn);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!rn)
        return CDD_C_SUCCESS;
      if (rn->kind == CDD_FFI_NODE_TYPEDEF &&
          rn->return_or_base_type.pointer_depth == 0 &&
          rn->return_or_base_type.ref_name) {
        rc = ocaml_find_ir_node(ir, rn->return_or_base_type.ref_name, &rn);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if ((rn->kind == CDD_FFI_NODE_STRUCT || rn->kind == CDD_FFI_NODE_UNION) &&
          rn->fields_count == 0) {
        return CDD_C_SUCCESS;
      }
    }
  }

  *out_pointee = f->type;
  out_pointee->pointer_depth = f->type.pointer_depth - 1;
  *out_is_marshaled = 1;
  return CDD_C_SUCCESS;
}

/*
 * @brief Sanitizes raw Doxygen comment text into single-line `odoc`-safe text.
 *
 * @param[in] raw Raw comment or NULL.
 * @param[in] fallback Default summary when `raw` is empty.
 * @param[out] out_buf Destination buffer.
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_clean_odoc_summary(const char *raw,
                                                      const char *fallback,
                                                      char *out_buf,
                                                      size_t out_cap) {
  static const char *const k_stop_tags[] = {
      "@param", "@return", "@blocking", "@ffi_release_gil", "@file", "@module"};
  size_t pos = 0;
  const char *src = raw;
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  out_buf[0] = '\0';

  if (src) {
    const char *b = strstr(src, "@brief");
    if (b)
      src = b + 6;
  }
  if (!src || src[0] == '\0') {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", fallback);
  }

  while (*src != '\0' && pos + 5 < out_cap) {
    if (src[0] == '/' && src[1] == '*') {
      src += 2;
      if (*src == '*' || *src == '<')
        src++;
      continue;
    }
    if (src[0] == '*' && src[1] == '/') {
      src += 2;
      continue;
    }
    if (src[0] == '(' && src[1] == '*') {
      out_buf[pos++] = '(';
      out_buf[pos++] = ' ';
      out_buf[pos++] = '*';
      src += 2;
      continue;
    }
    if (src[0] == '*' && src[1] == ')') {
      out_buf[pos++] = '*';
      out_buf[pos++] = ' ';
      out_buf[pos++] = ')';
      src += 2;
      continue;
    }
    if (src[0] == '@') {
      size_t ti;
      int is_stop = 0;
      for (ti = 0; ti < sizeof(k_stop_tags) / sizeof(k_stop_tags[0]); ti++) {
        if (strncmp(src, k_stop_tags[ti], strlen(k_stop_tags[ti])) == 0) {
          is_stop = 1;
          break;
        }
      }
      if (is_stop)
        break;
    }
    if (memchr("\r\n\t*", (unsigned char)*src, 4) != NULL) {
      if (pos > 0 && out_buf[pos - 1] != ' ')
        out_buf[pos++] = ' ';
      src++;
      continue;
    }
    if (memchr("[]{}@", (unsigned char)*src, 5) != NULL) {
      out_buf[pos++] = '\\';
      out_buf[pos++] = *src++;
      continue;
    }
    out_buf[pos++] = *src++;
  }
  while (pos > 0 && out_buf[pos - 1] == ' ')
    pos--;
  out_buf[pos] = '\0';
  if (pos == 0) {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s", fallback);
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `type` is an error-code enum (`*_error_t`) present in `ir`.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] type Function return type.
 * @param[out] out_is_err_enum Receives 1 if error enum, 0 otherwise.
 * @param[out] out_enum_uid Receives capitalized enum module name when matched.
 * @param[in] uid_cap Capacity of `out_enum_uid`.
 * @return CDD_C_SUCCESS on success.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_is_err_enum_return(
    const cdd_ffi_ir_t *ir, const cdd_ffi_type_t *type, int *out_is_err_enum,
    char *out_enum_uid, size_t uid_cap) {
  const cdd_ffi_ir_node_t *rn = NULL;
  size_t rlen;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif

  *out_is_err_enum = 0;
  out_enum_uid[0] = '\0';
  if (type->pointer_depth != 0 || !type->ref_name)
    return CDD_C_SUCCESS;
  if (strcmp(type->ref_name, "c_abstract_http_error_t") == 0)
    return CDD_C_SUCCESS;
  rlen = strlen(type->ref_name);
  if (rlen < 8 || strcmp(type->ref_name + rlen - 8, "_error_t") != 0)
    return CDD_C_SUCCESS;
  rc = ocaml_find_ir_node(ir, type->ref_name, &rn);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (rn && rn->kind == CDD_FFI_NODE_TYPEDEF &&
      rn->return_or_base_type.pointer_depth == 0 &&
      rn->return_or_base_type.ref_name) {
    rc = ocaml_find_ir_node(ir, rn->return_or_base_type.ref_name, &rn);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (!rn || rn->kind != CDD_FFI_NODE_ENUM)
    return CDD_C_SUCCESS;
  rc = cdd_ocaml_sanitize_uid(rn->name, out_enum_uid, uid_cap);
  if (rc != CDD_C_SUCCESS)
    return rc;
  *out_is_err_enum = 1;
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `type` is `cdd_ffi_error_t` (by value or single pointer).
 *
 * @param[in] type FFI type descriptor.
 * @param[out] out_is_err Receives 1 if `cdd_ffi_error_t` by value, 2 if
 * pointer, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
NO_DISCARD cdd_c_error_t cdd_ocaml_is_ffi_error_type(const cdd_ffi_type_t *type,
                                                     int *out_is_err) {
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_is_err = 0;
  if (type->kind == CDD_FFI_KIND_STRUCT_REF && type->ref_name &&
      strcmp(type->ref_name, "cdd_ffi_error_t") == 0) {
    if (type->pointer_depth == 0)
      *out_is_err = 1;
    else if (type->pointer_depth == 1)
      *out_is_err = 2;
  }
  return CDD_C_SUCCESS;
}
