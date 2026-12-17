/**
 * @file cdd_ffi_emit_cobol.c
 * @brief Production COBOL 2002+ / GnuCOBOL FFI binding emitter implementation.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "cdd_ffi_emit_cobol_internal.h"
#include "c_cdd/format_specifiers.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/** @brief COBOL free-form `*>` inline comment style for C source docs. */
static const cdd_ffi_comment_style_t k_cobol_comment_style = {
    "*> | ", NULL, NULL, NULL, NULL, NULL, NULL, 100};

/**
 * @brief Checks if a type is a struct or union passed/returned by value
 * (`pointer_depth == 0`, `array_size <= 0`, non-opaque struct/union in `ir`).
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] type FFI type descriptor.
 * @param[out] out_byval Receives 1 if struct/union by value, 0 otherwise.
 * @param[out] out_node Optional pointer receiving matched struct/union node.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
cobol_is_byval_record(const cdd_ffi_ir_t *ir, const cdd_ffi_type_t *type,
                      int *out_byval, const cdd_ffi_ir_node_t **out_node) {
  const cdd_ffi_ir_node_t *rn = NULL;
  cdd_c_error_t rc;

  *out_byval = 0;
  if (out_node)
    *out_node = NULL;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif

  if (type->pointer_depth > 0 || type->array_size > 0)
    return CDD_C_SUCCESS;
  if (type->kind != CDD_FFI_KIND_STRUCT_REF &&
      type->kind != CDD_FFI_KIND_TEMPLATE_STRUCT_REF) {
    return CDD_C_SUCCESS;
  }

  rc = cdd_cobol_find_type_node(ir, type->ref_name, &rn);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (rn &&
      (rn->kind == CDD_FFI_NODE_STRUCT || rn->kind == CDD_FFI_NODE_UNION) &&
      rn->fields_count > 0) {
    *out_byval = 1;
    if (out_node)
      *out_node = rn;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether a function requires routing through the generated C89
 * ABI shim (`cdd_cobol_<name>`).
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] fn Function IR node.
 * @param[out] out_needs_shim Receives 1 if shim is used, 0 for direct C `CALL`.
 * @param[out] out_cstr_ret Receives 1 if function returns `char *` / `const
 * char *`.
 * @param[out] out_rec_ret Receives 1 if function returns a struct/union by
 * value.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t cobol_check_fn_shim(const cdd_ffi_ir_t *ir,
                                                    const cdd_ffi_ir_node_t *fn,
                                                    int *out_needs_shim,
                                                    int *out_cstr_ret,
                                                    int *out_rec_ret) {
  size_t j;
  int rec_ret = 0;
  int cstr_ret = 0;
  cdd_c_error_t rc;

  *out_needs_shim = 0;
  *out_cstr_ret = 0;
  *out_rec_ret = 0;

  rc = cobol_is_byval_record(ir, &fn->return_or_base_type, &rec_ret, NULL);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (fn->return_or_base_type.pointer_depth == 1 &&
      fn->return_or_base_type.array_size <= 0 &&
      fn->return_or_base_type.kind == CDD_FFI_KIND_INT8) {
    cstr_ret = 1;
  }

  *out_rec_ret = rec_ret;
  *out_cstr_ret = cstr_ret;

  if (fn->is_variadic || rec_ret || cstr_ret) {
    *out_needs_shim = 1;
    return CDD_C_SUCCESS;
  }

  for (j = 0; j < fn->fields_count; j++) {
    int byval_p = 0;
    rc = cobol_is_byval_record(ir, &fn->fields[j].type, &byval_p, NULL);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (byval_p) {
      *out_needs_shim = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if a C function parameter is an input `const char *` C string
 * eligible for automatic `PIC X(256)` -> null-terminated `WS-C-STR-n`
 * conversion in `<module>.cbl`.
 *
 * @param[in] fld Parameter field descriptor.
 * @param[out] out_is_cstr Receives 1 if input C string, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
cobol_is_const_cstr_param(const cdd_ffi_field_t *fld, int *out_is_cstr) {
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_is_cstr =
      (fld->type.pointer_depth == 1 && fld->type.kind == CDD_FFI_KIND_INT8 &&
       (fld->type.is_const || fld->intent == CDD_FFI_INTENT_IN) &&
       fld->intent != CDD_FFI_INTENT_OUT && fld->intent != CDD_FFI_INTENT_INOUT)
          ? 1
          : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Formats the `LINKAGE SECTION` usage/picture clause and `CALL` passing
 * mode (`BY VALUE` vs `BY REFERENCE`) for a function parameter.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] raw_fld Function parameter field.
 * @param[out] out_lk_clause Linkage item clause (e.g. `PIC X(256)` or `USAGE
 * BINARY-LONG SIGNED`).
 * @param[in] lk_cap Capacity of `out_lk_clause`.
 * @param[out] out_by_ref Receives 1 for `BY REFERENCE`, 0 for `BY VALUE`.
 * @param[out] out_is_cstr Receives 1 if `const char *` null-terminated buffer
 * is used.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
static NO_DISCARD cdd_c_error_t cobol_classify_param(
    const cdd_ffi_ir_t *ir, const cdd_ffi_field_t *raw_fld, char *out_lk_clause,
    size_t lk_cap, int *out_by_ref, int *out_is_cstr) {
  cdd_ffi_field_t eff_fld = *raw_fld;
  const cdd_ffi_field_t *fld = &eff_fld;
  int byval_rec = 0;
  const cdd_ffi_ir_node_t *rec_node = NULL;
  cdd_c_error_t rc;

  *out_by_ref = 0;
  *out_is_cstr = 0;

  /* ISO C89 §6.7.1 parameter array-to-pointer decay */
  if (eff_fld.type.array_size > 0) {
    eff_fld.type.pointer_depth++;
    eff_fld.type.array_size = 0;
  }

  rc = cobol_is_const_cstr_param(fld, out_is_cstr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (*out_is_cstr) {
    *out_by_ref = 1;
    return cdd_ffi_snprintf_checked(out_lk_clause, lk_cap, "%s", "PIC X(256)");
  }

  /* Struct or union passed by value in C -> routed via C89 shim BY REFERENCE */
  rc = cobol_is_byval_record(ir, &fld->type, &byval_rec, &rec_node);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (byval_rec) {
    *out_by_ref = 1;
    return cdd_ffi_snprintf_checked(out_lk_clause, lk_cap, "PIC X(%lu)",
                                    (unsigned long)rec_node->size_bytes);
  }

  /* Double-or-deeper pointer parameter (`T **out`) -> address of pointer BY
   * REFERENCE */
  if (fld->type.pointer_depth >= 2) {
    *out_by_ref = 1;
    return cdd_ffi_snprintf_checked(out_lk_clause, lk_cap, "%s",
                                    "USAGE POINTER");
  }

  /* Single-indirection typed `[out]` / `[inout]` / `const T *` pointer ->
   * passed BY REFERENCE */
  if (fld->type.pointer_depth == 1 && fld->type.kind != CDD_FFI_KIND_VOID &&
      fld->type.kind != CDD_FFI_KIND_OPAQUE_PTR &&
      fld->type.kind != CDD_FFI_KIND_FUNCTION_PTR &&
      (fld->intent == CDD_FFI_INTENT_OUT ||
       fld->intent == CDD_FFI_INTENT_INOUT ||
       fld->intent == CDD_FFI_INTENT_IN || fld->type.is_const)) {
    cdd_ffi_type_t deref = fld->type;
    const cdd_ffi_ir_node_t *rn = NULL;
    deref.pointer_depth = 0;

    if (deref.kind == CDD_FFI_KIND_STRUCT_REF ||
        deref.kind == CDD_FFI_KIND_TEMPLATE_STRUCT_REF) {
      rc = cdd_cobol_find_type_node(ir, deref.ref_name, &rn);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rn && rn->kind == CDD_FFI_NODE_ENUM) {
        *out_by_ref = 1;
        return cdd_ffi_snprintf_checked(out_lk_clause, lk_cap, "%s",
                                        "USAGE BINARY-LONG SIGNED");
      }
      if (rn && rn->kind == CDD_FFI_NODE_TYPEDEF &&
          rn->return_or_base_type.kind != CDD_FFI_KIND_FUNCTION_PTR &&
          rn->return_or_base_type.pointer_depth == 0) {
        *out_by_ref = 1;
        return cdd_cobol_map_usage_clause(ir, &rn->return_or_base_type,
                                          rn->size_bytes, out_lk_clause,
                                          lk_cap);
      }
      if (rn && rn->size_bytes > 0) {
        *out_by_ref = 1;
        return cdd_ffi_snprintf_checked(out_lk_clause, lk_cap, "PIC X(%lu)",
                                        (unsigned long)rn->size_bytes);
      }
    } else if (deref.kind == CDD_FFI_KIND_TYPEDEF_REF) {
      int wcat = 0;
      rc = cdd_cobol_classify_word_typedef(deref.ref_name, &wcat);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (wcat != 0) {
        *out_by_ref = 1;
        return cdd_cobol_map_usage_clause(ir, &deref, sizeof(long),
                                          out_lk_clause, lk_cap);
      }
      rc = cdd_cobol_find_type_node(ir, deref.ref_name, &rn);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rn && rn->kind == CDD_FFI_NODE_ENUM) {
        *out_by_ref = 1;
        return cdd_ffi_snprintf_checked(out_lk_clause, lk_cap, "%s",
                                        "USAGE BINARY-LONG SIGNED");
      }
      if (rn && rn->kind == CDD_FFI_NODE_TYPEDEF &&
          rn->return_or_base_type.kind != CDD_FFI_KIND_FUNCTION_PTR &&
          rn->return_or_base_type.pointer_depth == 0) {
        *out_by_ref = 1;
        return cdd_cobol_map_usage_clause(ir, &rn->return_or_base_type,
                                          rn->size_bytes, out_lk_clause,
                                          lk_cap);
      }
    } else {
      *out_by_ref = 1;
      return cdd_cobol_map_usage_clause(ir, &deref, 0, out_lk_clause, lk_cap);
    }
  }

  /* Pass-by-value C scalar, function pointer, or raw `void *` pointer */
  *out_by_ref = 0;
  return cdd_cobol_map_usage_clause(ir, &fld->type, fld->size_bytes,
                                    out_lk_clause, lk_cap);
}

/**
 * @brief Sanitizes a C identifier into a valid C89 identifier
 * (`[a-zA-Z_][a-zA-Z0-9_]*`) for `<lib>_cobol_shim.h/.c`.
 *
 * @param[in] raw Source identifier string.
 * @param[in] fallback Fallback string when `raw` is NULL/empty (non-empty).
 * @param[out] out_buf Destination buffer (`out_cap > 96`).
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t cobol_sanitize_c_ident(const char *raw,
                                                       const char *fallback,
                                                       char *out_buf,
                                                       size_t out_cap) {
  size_t pos = 0;
  size_t i;
  const char *src = (raw && raw[0] != '\0') ? raw : fallback;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  if (isdigit((unsigned char)src[0])) {
    out_buf[pos++] = '_';
  }
  for (i = 0; src[i] != '\0' && pos + 1 < out_cap; i++) {
    unsigned char ch = (unsigned char)src[i];
    out_buf[pos++] = (isalnum(ch) || ch == '_') ? (char)ch : '_';
  }
  out_buf[pos] = '\0';
  return CDD_C_SUCCESS;
}

/**
 * @brief Formats a portable C89 type declaration for `<lib>_cobol_shim.h/.c`.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] type FFI type descriptor.
 * @param[in] var_name Optional variable/parameter name (may be NULL).
 * @param[out] out_decl Destination buffer.
 * @param[in] decl_cap Capacity of `out_decl`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
static NO_DISCARD cdd_c_error_t
cobol_format_c89_decl(const cdd_ffi_ir_t *ir, const cdd_ffi_type_t *type,
                      const char *var_name, char *out_decl, size_t decl_cap) {
  const char *base_c = "void *";
  char base_buf[160];
  char stars[32];
  int p;
  int eff_ptrs = type->pointer_depth;
  cdd_c_error_t rc;

  switch (type->kind) {
  case CDD_FFI_KIND_VOID:
    base_c = "void";
    break;
  case CDD_FFI_KIND_BOOL:
  case CDD_FFI_KIND_INT8:
    base_c = (type->pointer_depth > 0 && type->kind == CDD_FFI_KIND_INT8)
                 ? "char"
                 : "signed char";
    break;
  case CDD_FFI_KIND_UINT8:
    base_c = "unsigned char";
    break;
  case CDD_FFI_KIND_INT16:
    base_c = "short";
    break;
  case CDD_FFI_KIND_UINT16:
    base_c = "unsigned short";
    break;
  case CDD_FFI_KIND_INT32:
  case CDD_FFI_KIND_ENUM_REF:
    base_c = "int";
    break;
  case CDD_FFI_KIND_UINT32:
    base_c = "unsigned int";
    break;
  case CDD_FFI_KIND_INT64:
    base_c = "cdd_cob_i64";
    break;
  case CDD_FFI_KIND_UINT64:
    base_c = "cdd_cob_u64";
    break;
  case CDD_FFI_KIND_FLOAT32:
    base_c = "float";
    break;
  case CDD_FFI_KIND_FLOAT64:
    base_c = "double";
    break;
  case CDD_FFI_KIND_FUNCTION_PTR:
    if (var_name) {
      return cdd_ffi_snprintf_checked(out_decl, decl_cap, "void (*%s)(void)",
                                      var_name);
    }
    return cdd_ffi_snprintf_checked(out_decl, decl_cap, "%s", "void (*)(void)");
  case CDD_FFI_KIND_STRUCT_REF:
  case CDD_FFI_KIND_TEMPLATE_STRUCT_REF: {
    const cdd_ffi_ir_node_t *rn = NULL;
    rc = cdd_cobol_find_type_node(ir, type->ref_name, &rn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rn &&
        (rn->kind == CDD_FFI_NODE_STRUCT || rn->kind == CDD_FFI_NODE_UNION) &&
        rn->fields_count > 0) {
      char c_tag[128];
      rc = cobol_sanitize_c_ident(rn->name, "anon_rec", c_tag, sizeof(c_tag));
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_ffi_snprintf_checked(
          base_buf, sizeof(base_buf), "%s %s",
          rn->kind == CDD_FFI_NODE_UNION ? "union" : "struct", c_tag);
      if (rc != CDD_C_SUCCESS)
        return rc;
      base_c = base_buf;
    } else {
      base_c = "void";
      if (eff_ptrs == 0)
        eff_ptrs = 1;
    }
    break;
  }
  case CDD_FFI_KIND_TYPEDEF_REF: {
    const cdd_ffi_ir_node_t *rn = NULL;
    int wcat = 0;
    rc = cdd_cobol_classify_word_typedef(type->ref_name, &wcat);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (wcat == 1) {
      base_c = "size_t";
      break;
    }
    if (wcat == 2) {
      base_c = "unsigned long";
      break;
    }
    if (wcat == 3) {
      base_c = "ptrdiff_t";
      break;
    }
    if (wcat == 4) {
      base_c = "long";
      break;
    }
    rc = cdd_cobol_find_type_node(ir, type->ref_name, &rn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rn && rn->kind == CDD_FFI_NODE_ENUM) {
      base_c = "int";
    } else if (rn && rn->kind == CDD_FFI_NODE_TYPEDEF && eff_ptrs == 0 &&
               type->array_size <= 0) {
      return cobol_format_c89_decl(ir, &rn->return_or_base_type, var_name,
                                   out_decl, decl_cap);
    } else {
      base_c = "void";
      if (eff_ptrs == 0)
        eff_ptrs = 1;
    }
    break;
  }
  case CDD_FFI_KIND_OPAQUE_PTR:
  default:
    base_c = "void";
    if (eff_ptrs == 0)
      eff_ptrs = 1;
    break;
  }

  for (p = 0; p < eff_ptrs && (size_t)p + 1 < sizeof(stars); p++) {
    stars[p] = '*';
  }
  stars[p] = '\0';

  if (var_name) {
    if (type->array_size > 0 && eff_ptrs == 0) {
      return cdd_ffi_snprintf_checked(out_decl, decl_cap, "%s%s %s[%ld]",
                                      type->is_const ? "const " : "", base_c,
                                      var_name, type->array_size);
    }
    return cdd_ffi_snprintf_checked(out_decl, decl_cap, "%s%s %s%s",
                                    (type->is_const && eff_ptrs > 0) ? "const "
                                                                     : "",
                                    base_c, stars, var_name);
  }

  return cdd_ffi_snprintf_checked(out_decl, decl_cap, "%s%s%s%s",
                                  (type->is_const && eff_ptrs > 0) ? "const "
                                                                   : "",
                                  base_c, eff_ptrs > 0 ? " " : "", stars);
}

/**
 * @brief Emits `<module_stem>.cbl` containing reusable COBOL wrapper
 * subprograms for every exported `CDD_FFI_NODE_FUNCTION` in `ir`.
 *
 * @param[in] ir Layout-annotated FFI IR.
 * @param[in] config Generation configuration.
 * @param[in] cbl_file Output `.cbl` filename.
 * @param[in] cpy_file Copybook filename (`<lib_stem>.cpy`).
 * @param[in] mod_word Sanitized COBOL module word.
 * @return CDD_C_SUCCESS on success, or error code on I/O/OOM failure.
 */
static NO_DISCARD cdd_c_error_t emit_cobol_subprograms(
    const cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config,
    const char *cbl_file, const char *cpy_file, const char *mod_word) {
  FILE *fp = NULL;
  cobol_scope_t prog_scope;
  size_t i;
  size_t j;
  size_t emitted_fns = 0;
  cdd_c_error_t rc;

  memset(&prog_scope, 0, sizeof(prog_scope));

  rc = cdd_ffi_open_output_file(config->output_dir, cbl_file, &fp);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = cdd_ffi_write_fmt(
      fp,
      ">>SOURCE FORMAT IS FREE\n"
      "*> @file %s\n"
      "*> @brief Auto-generated COBOL FFI wrapper subprograms.\n\n",
      cbl_file);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  for (i = 0; i < ir->nodes_count; i++) {
    const cdd_ffi_ir_node_t *fn = &ir->nodes[i];
    char prog_id[COBOL_MAX_WORD_LEN + 1];
    char c_sym[128];
    char call_target[160];
    int needs_shim = 0;
    int cstr_ret = 0;
    int rec_ret = 0;
    int has_ret_slot = 0;
    size_t k;

    if (fn->kind != CDD_FFI_NODE_FUNCTION)
      continue;

    emitted_fns++;

    rc = cdd_ffi_emit_translated_trivia(fp, fn->leading_trivia,
                                        &k_cobol_comment_style);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (fn->doc) {
      rc = cdd_ffi_emit_translated_doc(fp, fn->doc, "", &k_cobol_comment_style);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    rc = cdd_cobol_scope_make_unique(&prog_scope, fn->name, NULL, prog_id,
                                     sizeof(prog_id));
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cobol_sanitize_c_ident(fn->name, "anon_fn", c_sym, sizeof(c_sym));
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cobol_check_fn_shim(ir, fn, &needs_shim, &cstr_ret, &rec_ret);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    if (needs_shim) {
      rc = cdd_ffi_snprintf_checked(call_target, sizeof(call_target),
                                    "cdd_cobol_%s", c_sym);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else {
      rc = cdd_ffi_snprintf_checked(call_target, sizeof(call_target), "%s",
                                    fn->name ? fn->name : c_sym);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    has_ret_slot = !(fn->return_or_base_type.kind == CDD_FFI_KIND_VOID &&
                     fn->return_or_base_type.pointer_depth == 0);

    rc = cdd_ffi_write_fmt(
        fp,
        "*> @module %s\n"
        "*> @details Auto-generated COBOL FFI wrapper for C symbol %s.\n"
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. %s.\n"
        "DATA DIVISION.\n"
        "WORKING-STORAGE SECTION.\n"
        "COPY \"%s\".\n",
        prog_id, c_sym, prog_id, cpy_file);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    for (j = 0; j < fn->fields_count; j++) {
      char lk_c[128];
      int by_ref = 0;
      int is_cstr = 0;
      rc = cobol_classify_param(ir, &fn->fields[j], lk_c, sizeof(lk_c), &by_ref,
                                &is_cstr);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (is_cstr) {
        rc = cdd_ffi_write_fmt(
            fp,
            "*> @record WS-C-STR-%lu Null-terminated C string buffer.\n"
            "01 WS-C-STR-%lu PIC X(257).\n",
            (unsigned long)j, (unsigned long)j);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }
    if (fn->is_variadic) {
      rc = cdd_ffi_write_str(
          fp,
          "*> @record WS-C-VAR-STR Null-terminated variadic C string buffer.\n"
          "01 WS-C-VAR-STR PIC X(257).\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (cstr_ret) {
      rc = cdd_ffi_write_str(
          fp, "*> @record WS-RET-LEN Return string capacity in bytes.\n"
              "01 WS-RET-LEN USAGE BINARY-LONG UNSIGNED VALUE 256.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    /* LINKAGE SECTION */
    if (fn->fields_count > 0 || fn->is_variadic || has_ret_slot) {
      rc = cdd_ffi_write_str(fp, "LINKAGE SECTION.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      for (j = 0; j < fn->fields_count; j++) {
        char lk_c[128];
        int by_ref = 0;
        int is_cstr = 0;
        rc = cobol_classify_param(ir, &fn->fields[j], lk_c, sizeof(lk_c),
                                  &by_ref, &is_cstr);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(
            fp,
            "*> @record LS-ARG-%lu FFI linkage parameter %lu.\n"
            "01 LS-ARG-%lu %s.\n",
            (unsigned long)j, (unsigned long)j, (unsigned long)j, lk_c);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }

      if (fn->is_variadic) {
        rc = cdd_ffi_write_str(
            fp, "*> @record LS-VAR-TAIL Variadic string linkage parameter.\n"
                "01 LS-VAR-TAIL PIC X(256).\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }

      if (has_ret_slot) {
        if (cstr_ret) {
          rc = cdd_ffi_write_str(
              fp, "*> @record LS-RET FFI C string return buffer.\n"
                  "01 LS-RET PIC X(256).\n");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else if (rec_ret) {
          const cdd_ffi_ir_node_t *rn = NULL;
          rc = cobol_is_byval_record(ir, &fn->return_or_base_type, &rec_ret,
                                     &rn);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(
              fp,
              "*> @record LS-RET FFI by-value record return slot.\n"
              "01 LS-RET PIC X(%lu).\n",
              (unsigned long)rn->size_bytes);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else {
          char ret_clause[128];
          rc = cdd_cobol_map_usage_clause(ir, &fn->return_or_base_type,
                                          fn->size_bytes, ret_clause,
                                          sizeof(ret_clause));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(fp,
                                 "*> @record LS-RET FFI scalar return slot.\n"
                                 "01 LS-RET %s.\n",
                                 ret_clause);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
    }

    /* Structured @subprogram, @param, @return, and @errors docblock */
    rc = cdd_ffi_write_fmt(fp, "*> @subprogram %s Invoke C symbol %s.\n",
                           prog_id, call_target);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    for (j = 0; j < fn->fields_count; j++) {
      rc = cdd_ffi_write_fmt(fp, "*> @param LS-ARG-%lu Linkage argument %lu.\n",
                             (unsigned long)j, (unsigned long)j);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (fn->is_variadic) {
      rc = cdd_ffi_write_str(fp,
                             "*> @param LS-VAR-TAIL Variadic string tail.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (has_ret_slot) {
      rc = cdd_ffi_write_str(fp, "*> @param LS-RET Output return slot.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    rc = cdd_ffi_write_str(
        fp, "*> @return Populates LS-RET when non-void and executes GOBACK.\n"
            "*> @errors Propagates C status via LS-RET; zero STOP RUN.\n"
            "PROCEDURE DIVISION");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (fn->fields_count > 0 || fn->is_variadic || has_ret_slot) {
      rc = cdd_ffi_write_str(fp, " USING");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      for (j = 0; j < fn->fields_count; j++) {
        rc = cdd_ffi_write_fmt(fp, " LS-ARG-%lu", (unsigned long)j);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      if (fn->is_variadic) {
        rc = cdd_ffi_write_str(fp, " LS-VAR-TAIL");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      if (has_ret_slot) {
        rc = cdd_ffi_write_str(fp, " LS-RET");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }
    rc = cdd_ffi_write_str(
        fp, ".\n"
            "*> @paragraph MAIN-ENTRY Marshal arguments and invoke C target.\n"
            "MAIN-ENTRY.\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    /* Null-terminate space-padded COBOL PIC X(n) string inputs */
    for (j = 0; j < fn->fields_count; j++) {
      char lk_c[128];
      int by_ref = 0;
      int is_cstr = 0;
      rc = cobol_classify_param(ir, &fn->fields[j], lk_c, sizeof(lk_c), &by_ref,
                                &is_cstr);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (is_cstr) {
        rc = cdd_ffi_write_fmt(
            fp,
            "    MOVE LOW-VALUES TO WS-C-STR-%lu\n"
            "    STRING FUNCTION TRIM(LS-ARG-%lu TRAILING) DELIMITED BY "
            "SIZE\n"
            "           X\"00\" DELIMITED BY SIZE\n"
            "           INTO WS-C-STR-%lu\n"
            "    END-STRING\n",
            (unsigned long)j, (unsigned long)j, (unsigned long)j);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }
    if (fn->is_variadic) {
      rc = cdd_ffi_write_str(
          fp,
          "    MOVE LOW-VALUES TO WS-C-VAR-STR\n"
          "    STRING FUNCTION TRIM(LS-VAR-TAIL TRAILING) DELIMITED BY SIZE\n"
          "           X\"00\" DELIMITED BY SIZE\n"
          "           INTO WS-C-VAR-STR\n"
          "    END-STRING\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    /* Emit CALL "<exact_c_symbol>" with explicit BY VALUE / BY REFERENCE */
    rc = cdd_ffi_write_fmt(fp, "    CALL \"%s\"\n", call_target);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    {
      size_t call_args = fn->fields_count + (fn->is_variadic ? 1u : 0u) +
                         (rec_ret ? 1u : 0u) + (cstr_ret ? 2u : 0u);
      if (call_args > 0) {
        rc = cdd_ffi_write_str(fp, "        USING\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        for (k = 0; k < fn->fields_count; k++) {
          char lk_c[128];
          int by_ref = 0;
          int is_cstr = 0;
          rc = cobol_classify_param(ir, &fn->fields[k], lk_c, sizeof(lk_c),
                                    &by_ref, &is_cstr);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (is_cstr) {
            rc =
                cdd_ffi_write_fmt(fp, "            BY REFERENCE WS-C-STR-%lu\n",
                                  (unsigned long)k);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          } else {
            rc = cdd_ffi_write_fmt(fp, "            BY %s LS-ARG-%lu\n",
                                   by_ref ? "REFERENCE" : "VALUE",
                                   (unsigned long)k);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }
        }
        if (fn->is_variadic) {
          rc = cdd_ffi_write_str(fp, "            BY REFERENCE WS-C-VAR-STR\n");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        if (rec_ret) {
          rc = cdd_ffi_write_str(fp, "            BY REFERENCE LS-RET\n");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else if (cstr_ret) {
          rc = cdd_ffi_write_str(fp, "            BY REFERENCE LS-RET\n"
                                     "            BY VALUE WS-RET-LEN\n");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
    }

    rc = cdd_ffi_write_str(fp, (has_ret_slot && !rec_ret && !cstr_ret)
                                   ? "        RETURNING LS-RET\n"
                                   : "        RETURNING OMITTED\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    rc = cdd_ffi_write_fmt(fp,
                           "    END-CALL\n"
                           "    GOBACK.\n"
                           "END PROGRAM %s.\n\n",
                           prog_id);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (emitted_fns == 0) {
    char stub_prog[COBOL_MAX_WORD_LEN + 1];
    rc = cdd_cobol_scope_make_unique(&prog_scope, mod_word, NULL, stub_prog,
                                     sizeof(stub_prog));
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_ffi_write_fmt(
        fp,
        "*> @module %s\n"
        "*> @details Auto-generated empty COBOL FFI stub module.\n"
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. %s.\n"
        "DATA DIVISION.\n"
        "WORKING-STORAGE SECTION.\n"
        "COPY \"%s\".\n"
        "*> @subprogram %s No-op FFI stub entry point.\n"
        "*> @return Returns control immediately via GOBACK.\n"
        "*> @errors None.\n"
        "PROCEDURE DIVISION.\n"
        "*> @paragraph MAIN-ENTRY Return immediately.\n"
        "MAIN-ENTRY.\n"
        "    GOBACK.\n"
        "END PROGRAM %s.\n",
        stub_prog, stub_prog, cpy_file, stub_prog, stub_prog);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

cleanup: {
  return cdd_c_keep_err(cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fp)),
                        cdd_cobol_scope_free(&prog_scope));
}
}

/**
 * @brief Emits strict ISO C89 `<lib_stem>_cobol_shim.h` and
 * `<lib_stem>_cobol_shim.c` providing `cdd_cobol_str_to_pic_x` and pointer
 * ABI shims for by-value structs/unions, `char *` returns, and C variadics.
 *
 * @param[in] ir Layout-annotated FFI IR.
 * @param[in] config Generation configuration.
 * @param[in] lib_stem Sanitized file stem.
 * @return CDD_C_SUCCESS on success, or error code on I/O/formatting failure.
 */
static NO_DISCARD cdd_c_error_t emit_cobol_c89_shim(
    const cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config,
    const char *lib_stem) {
  char hdr_name[256];
  char src_name[256];
  char guard[160];
  FILE *fh = NULL;
  FILE *fc = NULL;
  size_t i;
  size_t j;
  cdd_c_error_t rc;

  rc = cdd_ffi_snprintf_checked(hdr_name, sizeof(hdr_name), "%s_cobol_shim.h",
                                lib_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_ffi_snprintf_checked(src_name, sizeof(src_name), "%s_cobol_shim.c",
                                lib_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;

  {
    size_t gi;
    char up[COBOL_MAX_FILE_STEM + 1];
    for (gi = 0; lib_stem[gi] != '\0'; gi++) {
      up[gi] = (char)toupper((unsigned char)lib_stem[gi]);
    }
    up[gi] = '\0';
    rc = cdd_ffi_snprintf_checked(guard, sizeof(guard), "CDD_COBOL_SHIM_%s_H",
                                  up);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  rc = cdd_ffi_open_output_file(config->output_dir, hdr_name, &fh);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_ffi_open_output_file(config->output_dir, src_name, &fc);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fh));
  }

  rc = cdd_ffi_write_fmt(
      fh,
      "/**\n"
      " * @file %s\n"
      " * @brief Strict ISO C89 COBOL ABI shim declarations.\n"
      " * @defgroup cobol_shim_%s COBOL C89 ABI Shims\n"
      " * @{\n"
      " */\n"
      "#ifndef %s\n"
      "#define %s\n\n"
      "#ifdef __cplusplus\n"
      "extern \"C\" {\n"
      "#endif /* __cplusplus */\n\n"
      "/* clang-"
      "format off */\n"
      "#include <stddef.h>\n"
      "/* clang-"
      "format on */\n\n",
      hdr_name, lib_stem, guard, guard);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = cdd_ffi_write_str(
      fh,
      "#if defined(_MSC_VER)\n"
      "/** @brief Portable 64-bit signed integer for COBOL ABI shims. */\n"
      "typedef __int64 cdd_cob_i64;\n"
      "/** @brief Portable 64-bit unsigned integer for COBOL ABI shims. */\n"
      "typedef unsigned __int64 cdd_cob_u64;\n"
      "#elif defined(__GNUC__) || defined(__clang__)\n"
      "/** @brief Portable 64-bit signed integer for COBOL ABI shims. */\n"
      "__extension__ typedef long long cdd_cob_i64;\n"
      "/** @brief Portable 64-bit unsigned integer for COBOL ABI shims. */\n"
      "__extension__ typedef unsigned long long cdd_cob_u64;\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = cdd_ffi_write_str(
      fh,
      "#else\n"
      "/** @brief Portable 64-bit signed integer for COBOL ABI shims. */\n"
      "typedef long cdd_cob_i64;\n"
      "/** @brief Portable 64-bit unsigned integer for COBOL ABI shims. */\n"
      "typedef unsigned long cdd_cob_u64;\n"
      "#endif\n\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = cdd_ffi_write_str(
      fh,
      "/**\n"
      " * @brief Copies a NUL-terminated C string into a space-padded COBOL "
      "PIC X buffer.\n"
      " * @param[in] c_str Optional source C string (NULL space-fills "
      "cob_buf).\n"
      " * @param[out] cob_buf Destination COBOL PIC X character buffer.\n"
      " * @param[in] cob_len Capacity of cob_buf in bytes.\n"
      " * @return 0 on success, or -1 if cob_buf is NULL.\n"
      " */\n"
      "int cdd_cobol_str_to_pic_x(const char *c_str, char *cob_buf,\n"
      "                           unsigned int cob_len);\n\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  /* Emit C89 struct/union definitions needed by shims */
  for (i = 0; i < ir->nodes_count; i++) {
    const cdd_ffi_ir_node_t *node = &ir->nodes[i];
    if ((node->kind == CDD_FFI_NODE_STRUCT ||
         node->kind == CDD_FFI_NODE_UNION) &&
        node->fields_count > 0 && node->name) {
      char c_tag[128];
      const char *kw = (node->kind == CDD_FFI_NODE_UNION) ? "union" : "struct";
      rc = cobol_sanitize_c_ident(node->name, "anon_rec", c_tag, sizeof(c_tag));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fh,
                             "/**\n"
                             " * @brief ABI layout mirror for C %s %s.\n"
                             " */\n"
                             "%s %s {\n",
                             kw, c_tag, kw, c_tag);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      for (j = 0; j < node->fields_count; j++) {
        char f_c_name[128];
        char f_fb[32];
        char f_decl[256];
        rc = cdd_ffi_snprintf_checked(f_fb, sizeof(f_fb), "f_%lu",
                                      (unsigned long)j);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cobol_sanitize_c_ident(node->fields[j].name, f_fb, f_c_name,
                                    sizeof(f_c_name));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cobol_format_c89_decl(ir, &node->fields[j].type, f_c_name, f_decl,
                                   sizeof(f_decl));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(fh, "  %s; /**< Field %s. */\n", f_decl,
                               f_c_name);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      rc = cdd_ffi_write_str(fh, "};\n\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

  /* Write C89 shim source header + cdd_cobol_str_to_pic_x */
  rc = cdd_ffi_write_fmt(
      fc,
      "/**\n"
      " * @file %s\n"
      " * @brief Strict ISO C89 COBOL ABI shim implementation.\n"
      " * @ingroup cobol_shim_%s\n"
      " */\n"
      "/* clang-"
      "format off */\n"
      "#include \"%s\"\n"
      "#include <string.h>\n"
      "/* clang-"
      "format on */\n\n",
      src_name, lib_stem, hdr_name);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = cdd_ffi_write_str(
      fc,
      "/**\n"
      " * @brief Copies a NUL-terminated C string into a space-padded COBOL "
      "PIC X buffer.\n"
      " * @param[in] c_str Optional source C string (NULL space-fills "
      "cob_buf).\n"
      " * @param[out] cob_buf Destination COBOL PIC X character buffer.\n"
      " * @param[in] cob_len Capacity of cob_buf in bytes.\n"
      " * @return 0 on success, or -1 if cob_buf is NULL.\n"
      " */\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = cdd_ffi_write_str(
      fc, "int cdd_cobol_str_to_pic_x(const char *c_str, char *cob_buf,\n"
          "                           unsigned int cob_len) {\n"
          "  unsigned int copy_n;\n"
          "  size_t s_len;\n"
          "  if (!cob_buf)\n"
          "    return -1;\n"
          "  if (cob_len == 0)\n"
          "    return 0;\n"
          "  memset(cob_buf, ' ', (size_t)cob_len);\n"
          "  if (!c_str)\n"
          "    return 0;\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = cdd_ffi_write_str(
      fc,
      "  s_len = strlen(c_str);\n"
      "  copy_n = (s_len < (size_t)cob_len) ? (unsigned int)s_len : cob_len;\n"
      "  if (copy_n > 0) {\n"
      "#if defined(_MSC_VER)\n"
      "    memcpy_s(cob_buf, (size_t)cob_len, c_str, (size_t)copy_n);\n"
      "#else\n"
      "    memcpy(cob_buf, c_str, (size_t)copy_n);\n"
      "#endif\n"
      "  }\n"
      "  return 0;\n"
      "}\n\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  /* Emit function shims where needed (`shim_arity >= 1` whenever `needs_shim`)
   */
  for (i = 0; i < ir->nodes_count; i++) {
    const cdd_ffi_ir_node_t *fn = &ir->nodes[i];
    int needs_shim = 0;
    int cstr_ret = 0;
    int rec_ret = 0;
    char c_sym[128];
    char orig_ret_c[160];
    const char *shim_ret_c;
    size_t shim_arity;
    size_t emitted_p = 0;

    if (fn->kind != CDD_FFI_NODE_FUNCTION)
      continue;

    rc = cobol_check_fn_shim(ir, fn, &needs_shim, &cstr_ret, &rec_ret);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (!needs_shim)
      continue;

    rc = cobol_sanitize_c_ident(fn->name, "anon_fn", c_sym, sizeof(c_sym));
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cobol_format_c89_decl(ir, &fn->return_or_base_type, NULL, orig_ret_c,
                               sizeof(orig_ret_c));
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    shim_ret_c = (rec_ret || cstr_ret) ? "void" : orig_ret_c;

    /* Extern prototype of underlying C symbol in shim .c */
    rc = cdd_ffi_write_fmt(fc,
                           "/**\n"
                           " * @brief External C target %s.\n",
                           c_sym);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (fn->fields_count == 0 && fn->is_variadic) {
      rc = cdd_ffi_write_str(fc, " * @param[in] fmt Format string.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else {
      for (j = 0; j < fn->fields_count; j++) {
        rc = cdd_ffi_write_fmt(fc, " * @param[in] p_%lu Parameter %lu.\n",
                               (unsigned long)j, (unsigned long)j);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }
    if (strcmp(orig_ret_c, "void") != 0) {
      rc = cdd_ffi_write_str(fc, " * @return C call result.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    rc = cdd_ffi_write_fmt(fc, " */\nextern %s %s(", orig_ret_c, c_sym);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (fn->fields_count == 0 && !fn->is_variadic) {
      rc = cdd_ffi_write_str(fc, "void");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else {
      for (j = 0; j < fn->fields_count; j++) {
        char p_decl[256];
        char p_nm[32];
        rc = cdd_ffi_snprintf_checked(p_nm, sizeof(p_nm), "p_%lu",
                                      (unsigned long)j);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cobol_format_c89_decl(ir, &fn->fields[j].type, p_nm, p_decl,
                                   sizeof(p_decl));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(
            fc, "%s%s", p_decl,
            (j + 1 < fn->fields_count || fn->is_variadic) ? ", " : "");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      if (fn->is_variadic) {
        rc = cdd_ffi_write_str(
            fc, fn->fields_count == 0 ? "const char *fmt, ..." : "...");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }
    rc = cdd_ffi_write_str(fc, ");\n\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    /* Doxygen docblock + shim signature in both .h and .c */
    shim_arity = fn->fields_count + (fn->is_variadic ? 1u : 0u) +
                 (rec_ret ? 1u : 0u) + (cstr_ret ? 2u : 0u);

    rc = cdd_ffi_write_fmt(fh,
                           "/**\n"
                           " * @brief COBOL ABI shim wrapper for %s.\n",
                           c_sym);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_ffi_write_fmt(fc,
                           "/**\n"
                           " * @brief COBOL ABI shim wrapper for %s.\n",
                           c_sym);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    for (j = 0; j < fn->fields_count; j++) {
      rc = cdd_ffi_write_fmt(fh, " * @param[in] arg_%lu Shim argument %lu.\n",
                             (unsigned long)j, (unsigned long)j);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fc, " * @param[in] arg_%lu Shim argument %lu.\n",
                             (unsigned long)j, (unsigned long)j);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (fn->is_variadic) {
      rc = cdd_ffi_write_str(fh, " * @param[in] var_tail Variadic string.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(fc, " * @param[in] var_tail Variadic string.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (rec_ret) {
      rc = cdd_ffi_write_str(fh, " * @param[out] out_ret Output record.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(fc, " * @param[out] out_ret Output record.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (cstr_ret) {
      rc = cdd_ffi_write_str(
          fh, " * @param[out] out_pic_x Output COBOL PIC X buffer.\n"
              " * @param[in] out_len Capacity of out_pic_x in bytes.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(
          fc, " * @param[out] out_pic_x Output COBOL PIC X buffer.\n"
              " * @param[in] out_len Capacity of out_pic_x in bytes.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (strcmp(shim_ret_c, "void") != 0) {
      rc = cdd_ffi_write_str(fh, " * @return Underlying C return status.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(fc, " * @return Underlying C return status.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    rc = cdd_ffi_write_fmt(fh, " */\n%s cdd_cobol_%s(", shim_ret_c, c_sym);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_ffi_write_fmt(fc, " */\n%s cdd_cobol_%s(", shim_ret_c, c_sym);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    for (j = 0; j < fn->fields_count; j++) {
      int byval_p = 0;
      const cdd_ffi_ir_node_t *rn = NULL;
      char p_decl[256];
      char p_nm[32];

      rc = cdd_ffi_snprintf_checked(p_nm, sizeof(p_nm), "arg_%lu",
                                    (unsigned long)j);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cobol_is_byval_record(ir, &fn->fields[j].type, &byval_p, &rn);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (byval_p) {
        char c_tag[128];
        rc = cobol_sanitize_c_ident(rn->name, "anon_rec", c_tag, sizeof(c_tag));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_snprintf_checked(
            p_decl, sizeof(p_decl), "const %s %s *%s",
            rn->kind == CDD_FFI_NODE_UNION ? "union" : "struct", c_tag, p_nm);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else {
        rc = cobol_format_c89_decl(ir, &fn->fields[j].type, p_nm, p_decl,
                                   sizeof(p_decl));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }

      emitted_p++;
      rc = cdd_ffi_write_fmt(fh, "%s%s", p_decl,
                             emitted_p < shim_arity ? ", " : "");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fc, "%s%s", p_decl,
                             emitted_p < shim_arity ? ", " : "");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (fn->is_variadic) {
      emitted_p++;
      rc = cdd_ffi_write_fmt(fh, "const char *var_tail%s",
                             emitted_p < shim_arity ? ", " : "");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fc, "const char *var_tail%s",
                             emitted_p < shim_arity ? ", " : "");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (rec_ret) {
      const cdd_ffi_ir_node_t *rn = NULL;
      char c_tag[128];
      const char *r_kw;
      rc = cobol_is_byval_record(ir, &fn->return_or_base_type, &rec_ret, &rn);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cobol_sanitize_c_ident(rn->name, "anon_rec", c_tag, sizeof(c_tag));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      r_kw = (rn->kind == CDD_FFI_NODE_UNION) ? "union" : "struct";
      rc = cdd_ffi_write_fmt(fh, "%s %s *out_ret", r_kw, c_tag);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fc, "%s %s *out_ret", r_kw, c_tag);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (cstr_ret) {
      rc = cdd_ffi_write_str(fh, "char *out_pic_x, unsigned int out_len");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(fc, "char *out_pic_x, unsigned int out_len");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    rc = cdd_ffi_write_str(fh, ");\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_ffi_write_str(fc, ") {\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    /* Shim body (strict C89 declarations at top) */
    if (cstr_ret) {
      rc = cdd_ffi_write_str(fc, "  const char *raw_str;\n  int cp_rc;\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (rec_ret) {
      rc = cdd_ffi_write_fmt(fc, "  %s tmp_ret;\n", orig_ret_c);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    for (j = 0; j < fn->fields_count; j++) {
      int byval_p = 0;
      const cdd_ffi_ir_node_t *rn = NULL;
      rc = cobol_is_byval_record(ir, &fn->fields[j].type, &byval_p, &rn);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (byval_p) {
        char c_tag[128];
        rc = cobol_sanitize_c_ident(rn->name, "anon_rec", c_tag, sizeof(c_tag));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(fc, "  %s %s zero_%lu;\n",
                               rn->kind == CDD_FFI_NODE_UNION ? "union"
                                                              : "struct",
                               c_tag, (unsigned long)j);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }
    for (j = 0; j < fn->fields_count; j++) {
      int byval_p = 0;
      rc = cobol_is_byval_record(ir, &fn->fields[j].type, &byval_p, NULL);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (byval_p) {
        rc =
            cdd_ffi_write_fmt(fc, "  memset(&zero_%lu, 0, sizeof(zero_%lu));\n",
                              (unsigned long)j, (unsigned long)j);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }

    if (cstr_ret) {
      rc = cdd_ffi_write_fmt(fc, "  raw_str = %s(", c_sym);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (rec_ret) {
      rc = cdd_ffi_write_fmt(fc, "  tmp_ret = %s(", c_sym);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (fn->return_or_base_type.kind == CDD_FFI_KIND_VOID &&
               fn->return_or_base_type.pointer_depth == 0) {
      rc = cdd_ffi_write_fmt(fc, "  %s(", c_sym);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else {
      rc = cdd_ffi_write_fmt(fc, "  return %s(", c_sym);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    for (j = 0; j < fn->fields_count; j++) {
      int byval_p = 0;
      rc = cobol_is_byval_record(ir, &fn->fields[j].type, &byval_p, NULL);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (byval_p) {
        rc = cdd_ffi_write_fmt(fc, "arg_%lu ? *arg_%lu : zero_%lu",
                               (unsigned long)j, (unsigned long)j,
                               (unsigned long)j);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else {
        rc = cdd_ffi_write_fmt(fc, "arg_%lu", (unsigned long)j);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      if (j + 1 < fn->fields_count || fn->is_variadic) {
        rc = cdd_ffi_write_str(fc, ", ");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }
    if (fn->is_variadic) {
      rc = cdd_ffi_write_str(fc, fn->fields_count == 0
                                     ? "\"%s\", var_tail ? var_tail : \"\""
                                     : "var_tail ? var_tail : \"\"");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    rc = cdd_ffi_write_str(fc, ");\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    if (cstr_ret) {
      rc = cdd_ffi_write_str(
          fc, "  cp_rc = cdd_cobol_str_to_pic_x(raw_str, out_pic_x, out_len);\n"
              "  if (cp_rc != 0) {\n"
              "    return;\n"
              "  }\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (rec_ret) {
      rc = cdd_ffi_write_str(fc, "  if (out_ret) {\n"
                                 "    *out_ret = tmp_ret;\n"
                                 "  }\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    rc = cdd_ffi_write_str(fc, "}\n\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  rc = cdd_ffi_write_fmt(fh,
                         "\n#ifdef __cplusplus\n"
                         "}\n"
                         "#endif /* __cplusplus */\n\n"
                         "#endif /* %s */\n"
                         "/** @} */\n",
                         guard);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

cleanup: {
  return cdd_c_keep_err(cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fh)),
                        cdd_ffi_close_output_file(&fc));
}
}

/**
 * @brief Emits `<module_stem>_test.cbl` exercising Copybook `FUNCTION
 * BYTE-LENGTH` layout assertions and constant values when
 * `config->generate_tests != 0`.
 *
 * @param[in] ir Layout-annotated FFI IR.
 * @param[in] config Generation configuration.
 * @param[in] mod_stem Sanitized file stem for module.
 * @param[in] cpy_file Copybook filename (`<lib_stem>.cpy`).
 * @param[in] mod_word Sanitized COBOL module word.
 * @param[in] node_words Parallel array of unique COBOL words for `ir->nodes`.
 * @return CDD_C_SUCCESS on success, or error code on I/O failure.
 */
static NO_DISCARD cdd_c_error_t emit_cobol_tests(
    const cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config,
    const char *mod_stem, const char *cpy_file, const char *mod_word,
    char **node_words) {
  char test_file[256];
  char test_prog[COBOL_MAX_WORD_LEN + 1];
  FILE *fp = NULL;
  size_t i;
  cdd_c_error_t rc;

  if (!config->generate_tests)
    return CDD_C_SUCCESS;

  rc = cdd_ffi_snprintf_checked(test_file, sizeof(test_file), "%s_test.cbl",
                                mod_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_cobol_sanitize_word(mod_word, "TST-", 0, test_prog,
                               sizeof(test_prog));
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_ffi_open_output_file(config->output_dir, test_file, &fp);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = cdd_ffi_write_fmt(
      fp,
      ">>SOURCE FORMAT IS FREE\n"
      "*> @file %s\n"
      "*> @brief Auto-generated COBOL Copybook ABI layout test program.\n"
      "*> @module %s\n"
      "*> @details Verifies FUNCTION BYTE-LENGTH against C ABI layout sizes.\n"
      "IDENTIFICATION DIVISION.\n"
      "PROGRAM-ID. %s.\n"
      "DATA DIVISION.\n"
      "WORKING-STORAGE SECTION.\n"
      "COPY \"%s\".\n",
      test_file, test_prog, test_prog, cpy_file);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = cdd_ffi_write_fmt(
      fp,
      "*> @record WS-ACTUAL-LEN Measured byte size of current record.\n"
      "01 WS-ACTUAL-LEN USAGE BINARY-LONG UNSIGNED VALUE 0.\n"
      "*> @subprogram %s Run ABI byte-length assertions.\n"
      "*> @return Returns 0 on exact match; non-zero exit on mismatch.\n"
      "*> @errors Exits with status 1 if any record size mismatches C ABI.\n"
      "PROCEDURE DIVISION.\n"
      "*> @paragraph MAIN-ENTRY Verify every emitted C struct and union size.\n"
      "MAIN-ENTRY.\n"
      "    MOVE CDD-FFI-ABI-READY TO WS-ACTUAL-LEN\n",
      test_prog);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  for (i = 0; i < ir->nodes_count; i++) {
    const cdd_ffi_ir_node_t *node = &ir->nodes[i];
    if ((node->kind == CDD_FFI_NODE_STRUCT ||
         node->kind == CDD_FFI_NODE_UNION) &&
        node->fields_count > 0 && node->size_bytes > 0) {
      rc = cdd_ffi_write_fmt(
          fp,
          "    MOVE FUNCTION BYTE-LENGTH(%s) TO WS-ACTUAL-LEN\n"
          "    IF WS-ACTUAL-LEN NOT = %lu\n"
          "        STOP RUN RETURNING 1\n"
          "    END-IF\n",
          node_words[i], (unsigned long)node->size_bytes);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

  rc = cdd_ffi_write_fmt(fp,
                         "    GOBACK.\n"
                         "END PROGRAM %s.\n",
                         test_prog);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

cleanup: { return cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fp)); }
}

/*
 * @brief Emits COBOL FFI bindings (`<lib>.cpy` Copybook, `<module>.cbl` wrapper
 * subprograms, `<lib>_cobol_shim.h/.c` C89 ABI shim, and optional
 * `<module>_test.cbl`) for the given FFI IR.
 *
 * @param[in,out] ir Extracted and topologically sorted FFI IR.
 * @param[in] config Bindings generation configuration.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL args,
 * CDD_C_ERROR_MEMORY on OOM/truncation, or CDD_C_ERROR_IO on file I/O failure.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_emit_cobol(
    cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config) {
  const char *raw_lib;
  const char *raw_mod;
  char lib_stem[COBOL_MAX_FILE_STEM + 1];
  char mod_stem[COBOL_MAX_FILE_STEM + 1];
  char mod_word[COBOL_MAX_WORD_LEN + 1];
  char cpy_file[128];
  char cbl_file[128];
  cobol_scope_t top_scope;
  char **node_words = NULL;
  size_t i;
  cdd_c_error_t rc;

  if (!ir || !config || !config->output_dir)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  memset(&top_scope, 0, sizeof(top_scope));

  /* Run ABI layout calculation first (falling back to relaxed refs for fuzz
   * IRs) */
  {
    cdd_c_error_t lrc = cdd_ffi_ir_compute_layout(ir, NULL);
    if (lrc != CDD_C_SUCCESS) {
      cdd_ffi_abi_profile_t relaxed_abi;
      if (lrc != CDD_C_ERROR_NOT_FOUND)
        return lrc;
      rc = cdd_ffi_abi_profile_init(CDD_FFI_ABI_HOST, &relaxed_abi);
      if (rc != CDD_C_SUCCESS)
        return rc;
      relaxed_abi.allow_unresolved_refs = 1;
      rc = cdd_ffi_ir_compute_layout(ir, &relaxed_abi);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  raw_lib = config->library_name
                ? config->library_name
                : (ir->module_name ? ir->module_name : "mylib");
  raw_mod = config->module_name ? config->module_name : raw_lib;

  rc = cdd_cobol_sanitize_file_stem(raw_lib, "mylib", lib_stem,
                                    sizeof(lib_stem));
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_cobol_sanitize_file_stem(raw_mod, lib_stem, mod_stem,
                                    sizeof(mod_stem));
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_cobol_sanitize_word(raw_mod, NULL, 0, mod_word, sizeof(mod_word));
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_ffi_snprintf_checked(cpy_file, sizeof(cpy_file), "%s.cpy", lib_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_ffi_snprintf_checked(cbl_file, sizeof(cbl_file), "%s.cbl", mod_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (ir->nodes_count > 0) {
    node_words = (char **)C_CDD_CALLOC(ir->nodes_count, sizeof(char *));
    if (!node_words) {
      rc = CDD_C_ERROR_MEMORY;
      goto cleanup;
    }
    for (i = 0; i < ir->nodes_count; i++) {
      char wbuf[COBOL_MAX_WORD_LEN + 1];
      rc = cdd_cobol_scope_make_unique(&top_scope, ir->nodes[i].name, NULL,
                                       wbuf, sizeof(wbuf));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      node_words[i] = C_CDD_STRDUP(wbuf);
      if (!node_words[i]) {
        rc = CDD_C_ERROR_MEMORY;
        goto cleanup;
      }
    }
  }

  rc = cdd_cobol_emit_copybook(ir, config, cpy_file, mod_word, node_words);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = emit_cobol_subprograms(ir, config, cbl_file, cpy_file, mod_word);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = emit_cobol_c89_shim(ir, config, lib_stem);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = emit_cobol_tests(ir, config, mod_stem, cpy_file, mod_word, node_words);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

cleanup:
  if (node_words) {
    for (i = 0; i < ir->nodes_count; i++) {
      C_CDD_FREE(node_words[i]);
    }
    C_CDD_FREE(node_words);
  }
  return cdd_c_keep_err(rc, cdd_cobol_scope_free(&top_scope));
}
