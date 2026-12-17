/**
 * @file cdd_ffi_emit_ocaml5_types.c
 * @brief OCaml 5.5 odoc sanitization, C-to-OCaml type resolution, out-parameter
 * classification, and custom-block / POD record marshaling helpers.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

/** @brief Per-translation-unit callsite step-fail tag for OCaml 5 types TU. */
#define OC5_TU_STEP_TAG 0x40000

#include "cdd_ffi_emit_ocaml5_internal.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/**
 * @brief Checks if `str` matches any exact entry in `list` of length `count`.
 *
 * @param[in] str Candidate string to search for.
 * @param[in] list Array of null-terminated string literals.
 * @param[in] count Number of elements in `list`.
 * @param[out] out_found Receives 1 if matched, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
static NO_DISCARD cdd_c_error_t oc5_str_in_list(const char *str,
                                                const char *const *list,
                                                size_t count, int *out_found) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 &&
      cdd_step_fail_hit_ptr(&g_ffi_emit_fail_step, __LINE__, 0,
                            CDD_C_ERROR_IO) != CDD_C_SUCCESS)
    return CDD_C_ERROR_IO;
#endif
  *out_found = 0;
  for (i = 0; i < count; i++) {
    if (strcmp(str, list[i]) == 0) {
      *out_found = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `oc5_str_in_list`. */
#define oc5_str_in_list(str, list, count, out_found)                           \
  CDD_STEP_CALL(0x40000 ^ __LINE__,                                            \
                oc5_str_in_list((str), (list), (count), (out_found)))
#endif

/*
 * @brief Extracts the basename of an input header path for `#include` emission.
 *
 * @param[in] path Full or relative header path (may be NULL or empty).
 * @param[out] out_base Receives pointer to basename segment or default header.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_header_basename(const char *path,
                                                 const char **out_base) {
  const char *slash;
  const char *bslash;
  const char *base;
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  if (!path || path[0] == '\0') {
    *out_base = "ffi_header.h";
    return CDD_C_SUCCESS;
  }
  slash = strrchr(path, '/');
  bslash = strrchr(path, '\\');
  base = path;
  if (slash)
    base = slash + 1;
  if (bslash && bslash + 1 > base)
    base = bslash + 1;
  *out_base = base[0] != '\0' ? base : "ffi_header.h";
  return CDD_C_SUCCESS;
}

/*
 * @brief Sanitizes raw C/Doxygen prose into single-line `odoc`-safe text
 * (escaping `[`, `]`, `{`, `}`, `@`, and `*)`).
 *
 * @param[in] raw Raw Doxygen comment or NULL.
 * @param[in] fallback Non-NULL default summary when `raw` has no prose.
 * @param[out] out_buf Destination buffer (`out_cap >= 8`).
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_clean_odoc_summary(const char *raw,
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

  while (*src != '\0' && pos + 4 < out_cap) {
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

/**
 * @brief Looks up a non-function/non-macro IR node by exact C identifier.
 *
 * @param[in] ir FFI IR module.
 * @param[in] name Target C symbol name.
 * @param[out] out_node Receives matching `cdd_ffi_ir_node_t *` or NULL.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
static NO_DISCARD cdd_c_error_t
oc5_find_type_node(const cdd_ffi_ir_t *ir, const char *name,
                   const cdd_ffi_ir_node_t **out_node) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 &&
      cdd_step_fail_hit_ptr(&g_ffi_emit_fail_step, __LINE__, 0,
                            CDD_C_ERROR_IO) != CDD_C_SUCCESS)
    return CDD_C_ERROR_IO;
#endif
  *out_node = NULL;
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
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `oc5_find_type_node`. */
#define oc5_find_type_node(ir, name, out_node)                                 \
  CDD_STEP_CALL(0x40000 ^ __LINE__,                                            \
                oc5_find_type_node((ir), (name), (out_node)))
#endif

/*
 * @brief Checks if `name` ends with `suffix`.
 *
 * @param[in] name Non-NULL candidate string.
 * @param[in] suffix Non-NULL suffix string.
 * @param[out] out_match Receives 1 if `name` ends with `suffix`, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
NO_DISCARD cdd_c_error_t(cdd_oc5_ends_with)(const char *name,
                                            const char *suffix,
                                            int *out_match) {
  size_t nlen;
  size_t slen;
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 &&
      cdd_step_fail_hit_ptr(&g_ffi_emit_fail_step, __LINE__, 0,
                            CDD_C_ERROR_IO) != CDD_C_SUCCESS)
    return CDD_C_ERROR_IO;
#endif
  nlen = strlen(name);
  slen = strlen(suffix);
  *out_match =
      (nlen >= slen && strcmp(name + nlen - slen, suffix) == 0) ? 1 : 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks whether `fn_node` is a single-argument handle destructor
 * (`*_free`, `*_destroy`, `*_disconnect`, `*_finalize`, `*_close`) for opaque
 * struct `struct_name`.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] fn_node Candidate function node.
 * @param[in] struct_name Target C struct name (e.g. `"ocaml_orm_db"`).
 * @param[out] out_is_dtor Receives 1 if destructor for `struct_name`, else 0.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_is_destructor_for(
    const cdd_ffi_ir_t *ir, const cdd_ffi_ir_node_t *fn_node,
    const char *struct_name, int *out_is_dtor) {
  static const char *const k_dtor_sfx[] = {"_free", "_destroy", "_disconnect",
                                           "_finalize", "_close"};
  const cdd_ffi_type_t *pt;
  const cdd_ffi_ir_node_t *tn = NULL;
  size_t si;
  int has_sfx = 0;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_is_dtor = 0;
  if (fn_node->kind != CDD_FFI_NODE_FUNCTION || !fn_node->name ||
      fn_node->fields_count != 1) {
    return CDD_C_SUCCESS;
  }
  for (si = 0; si < sizeof(k_dtor_sfx) / sizeof(k_dtor_sfx[0]); si++) {
    int m = 0;
    rc = cdd_oc5_ends_with(fn_node->name, k_dtor_sfx[si], &m);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (m) {
      has_sfx = 1;
      break;
    }
  }
  if (!has_sfx)
    return CDD_C_SUCCESS;

  pt = &fn_node->fields[0].type;
  if (pt->pointer_depth != 1 || !pt->ref_name || pt->is_const)
    return CDD_C_SUCCESS;
  if (strcmp(pt->ref_name, struct_name) == 0) {
    *out_is_dtor = 1;
    return CDD_C_SUCCESS;
  }
  rc = oc5_find_type_node(ir, pt->ref_name, &tn);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (tn && tn->kind == CDD_FFI_NODE_TYPEDEF &&
      tn->return_or_base_type.pointer_depth == 0 &&
      tn->return_or_base_type.ref_name &&
      strcmp(tn->return_or_base_type.ref_name, struct_name) == 0) {
    *out_is_dtor = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Finds the preferred C destructor function node for `struct_name`,
 * prioritizing `_free` / `_destroy` / `_disconnect` / `_finalize` / `_close`.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] struct_name Target opaque struct name.
 * @param[out] out_dtor Receives matching function node pointer or NULL.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
static NO_DISCARD cdd_c_error_t
oc5_find_destructor(const cdd_ffi_ir_t *ir, const char *struct_name,
                    const cdd_ffi_ir_node_t **out_dtor) {
  size_t i;
  cdd_c_error_t rc;
  *out_dtor = NULL;
  for (i = 0; i < ir->nodes_count; i++) {
    int is_dtor = 0;
    rc = cdd_oc5_is_destructor_for(ir, &ir->nodes[i], struct_name, &is_dtor);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_dtor) {
      *out_dtor = &ir->nodes[i];
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `sn` is a pure scalar/fixed-array POD struct eligible for
 * automatic value-record marshaling (`cdd_c_to_ml_*` / `cdd_ml_to_c_*`).
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] sn Candidate struct node (`sn->kind == CDD_FFI_NODE_STRUCT`).
 * @param[out] out_is_pod Receives 1 if pure POD struct, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
static NO_DISCARD cdd_c_error_t oc5_is_pure_pod_struct(
    const cdd_ffi_ir_t *ir, const cdd_ffi_ir_node_t *sn, int *out_is_pod) {
  size_t k;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_is_pod = 0;
  if (sn->fields_count == 0)
    return CDD_C_SUCCESS;

  for (k = 0; k < sn->fields_count; k++) {
    const cdd_ffi_field_t *f = &sn->fields[k];
    if (f->bitfield_width > 0 || f->type.is_const || f->type.pointer_depth > 0)
      return CDD_C_SUCCESS;
    if (f->type.kind == CDD_FFI_KIND_FUNCTION_PTR ||
        f->type.kind == CDD_FFI_KIND_OPAQUE_PTR)
      return CDD_C_SUCCESS;
    if ((f->type.kind == CDD_FFI_KIND_TYPEDEF_REF ||
         f->type.kind == CDD_FFI_KIND_STRUCT_REF) &&
        f->type.ref_name) {
      const cdd_ffi_ir_node_t *rn = NULL;
      rc = oc5_find_type_node(ir, f->type.ref_name, &rn);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rn && rn->kind == CDD_FFI_NODE_TYPEDEF) {
        if (rn->return_or_base_type.pointer_depth > 0 ||
            rn->return_or_base_type.kind == CDD_FFI_KIND_FUNCTION_PTR ||
            rn->return_or_base_type.kind == CDD_FFI_KIND_OPAQUE_PTR) {
          return CDD_C_SUCCESS;
        }
      } else if (rn && rn->kind == CDD_FFI_NODE_STRUCT) {
        int nested_pod = 0;
        rc = oc5_is_pure_pod_struct(ir, rn, &nested_pod);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!nested_pod)
          return CDD_C_SUCCESS;
      }
    }
  }
  *out_is_pod = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Populates `kind`, `ml_type`, and `c_decl` on `out`.
 *
 * @param[out] out Target resolved type descriptor.
 * @param[in] kind Resolved marshaling kind.
 * @param[in] ml_type OCaml type expression string.
 * @param[in] c_decl C declaration type string.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
static NO_DISCARD cdd_c_error_t oc5_set_resolved(ocaml5_resolved_t *out,
                                                 ocaml5_val_kind_t kind,
                                                 const char *ml_type,
                                                 const char *c_decl) {
  cdd_c_error_t rc;
  out->kind = kind;
  rc = cdd_ffi_snprintf_checked(out->ml_type, sizeof(out->ml_type), "%s",
                                ml_type);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_ffi_snprintf_checked(out->c_decl, sizeof(out->c_decl), "%s",
                                  c_decl);
}

/*
 * @brief Resolves an FFI type (at effective pointer depth `ptr_depth`) into
 * OCaml 5.5 and C stub marshaling metadata.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] orig Original FFI type descriptor.
 * @param[in] ptr_depth Effective pointer indirection depth to resolve.
 * @param[out] out Resolved type metadata.
 * @return CDD_C_SUCCESS on success, or error code on truncation.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_resolve_type(const cdd_ffi_ir_t *ir,
                                              const cdd_ffi_type_t *orig,
                                              int ptr_depth,
                                              ocaml5_resolved_t *out) {
  static const char *const k_ptr_tds[] = {"uintptr_t", "intptr_t"};
  static const char *const k_int_tds[] = {"size_t", "ssize_t", "ptrdiff_t",
                                          "long", "unsigned long"};
  cdd_ffi_type_t cur = *orig;
  int eff_ptr = ptr_depth;
  int was_typedef = 0;
  cdd_c_error_t rc;

  memset(out, 0, sizeof(*out));
  out->is_const = orig->is_const;
  out->array_size = orig->array_size;

  /* Unwrap typedef chains while detecting `*bigbytes_t` and function-ptr
   * aliases */
  if ((cur.kind == CDD_FFI_KIND_TYPEDEF_REF ||
       cur.kind == CDD_FFI_KIND_STRUCT_REF) &&
      cur.ref_name) {
    int is_bb = 0;
    int is_ptd = 0;
    int is_itd = 0;
    const cdd_ffi_ir_node_t *tn = NULL;

    rc = cdd_oc5_ends_with(cur.ref_name, "bigbytes_t", &is_bb);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (eff_ptr == 1 && is_bb) {
      char c_buf[192];
      rc = cdd_ffi_snprintf_checked(c_buf, sizeof(c_buf), "%s%s *",
                                    cur.is_const ? "const " : "", cur.ref_name);
      if (rc != CDD_C_SUCCESS)
        return rc;
      return oc5_set_resolved(out, OC5_BIGBYTES_PTR,
                              "(int, Bigarray.int8_unsigned_elt, "
                              "Bigarray.c_layout) Bigarray.Array1.t",
                              c_buf);
    }

    rc = oc5_str_in_list(cur.ref_name, k_ptr_tds,
                         sizeof(k_ptr_tds) / sizeof(k_ptr_tds[0]), &is_ptd);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_ptd && eff_ptr == 0) {
      return oc5_set_resolved(out, OC5_RAW_PTR, "nativeint", cur.ref_name);
    }

    rc = oc5_str_in_list(cur.ref_name, k_int_tds,
                         sizeof(k_int_tds) / sizeof(k_int_tds[0]), &is_itd);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_itd && eff_ptr == 0) {
      return oc5_set_resolved(out, OC5_INT, "int", cur.ref_name);
    }

    rc = oc5_find_type_node(ir, cur.ref_name, &tn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (tn && tn->kind == CDD_FFI_NODE_TYPEDEF) {
      if (tn->return_or_base_type.kind == CDD_FFI_KIND_FUNCTION_PTR &&
          eff_ptr == 0) {
        return oc5_set_resolved(out, OC5_FN_PTR, "nativeint", tn->name);
      }
      was_typedef = 1;
      eff_ptr += tn->return_or_base_type.pointer_depth;
      cur = tn->return_or_base_type;
    }
  }

  if (cur.kind == CDD_FFI_KIND_FUNCTION_PTR && eff_ptr == 0) {
    return oc5_set_resolved(out, OC5_FN_PTR, "nativeint", "");
  }

  if (eff_ptr == 1 &&
      (cur.kind == CDD_FFI_KIND_INT8 || cur.kind == CDD_FFI_KIND_UINT8)) {
    if (cur.kind == CDD_FFI_KIND_INT8) {
      return oc5_set_resolved(out, OC5_CSTR, "string",
                              orig->is_const ? "const char *" : "char *");
    }
    return oc5_set_resolved(out, OC5_BYTES_PTR, "bytes",
                            orig->is_const ? "const uint8_t *" : "uint8_t *");
  }

  if ((cur.kind == CDD_FFI_KIND_STRUCT_REF ||
       cur.kind == CDD_FFI_KIND_TYPEDEF_REF ||
       cur.kind == CDD_FFI_KIND_ENUM_REF) &&
      cur.ref_name) {
    const cdd_ffi_ir_node_t *sn = NULL;
    rc = oc5_find_type_node(ir, cur.ref_name, &sn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (sn && sn->kind == CDD_FFI_NODE_STRUCT) {
      int is_pod = 0;
      char c_buf[192];
      rc = cdd_ocaml_sanitize_lid(sn->name, out->handle_lid,
                                  sizeof(out->handle_lid));
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_ffi_snprintf_checked(out->raw_c_tag, sizeof(out->raw_c_tag),
                                    "%s", sn->name);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (sn->fields_count == 0 && eff_ptr == 1) {
        rc = cdd_ffi_snprintf_checked(c_buf, sizeof(c_buf), "%sstruct %s *",
                                      orig->is_const ? "const " : "", sn->name);
        if (rc != CDD_C_SUCCESS)
          return rc;
        return oc5_set_resolved(out, OC5_OPAQUE_HANDLE, out->handle_lid, c_buf);
      }
      rc = oc5_is_pure_pod_struct(ir, sn, &is_pod);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pod && (eff_ptr == 0 || (eff_ptr == 1 && orig->is_const))) {
        rc = cdd_ffi_snprintf_checked(c_buf, sizeof(c_buf), "struct %s",
                                      sn->name);
        if (rc != CDD_C_SUCCESS)
          return rc;
        return oc5_set_resolved(out, OC5_POD_STRUCT, out->handle_lid, c_buf);
      }
      if (eff_ptr == 1) {
        rc = cdd_ffi_snprintf_checked(c_buf, sizeof(c_buf), "%sstruct %s *",
                                      orig->is_const ? "const " : "", sn->name);
        if (rc != CDD_C_SUCCESS)
          return rc;
        return oc5_set_resolved(out, OC5_RAW_PTR, "nativeint", c_buf);
      }
    }
    if (sn && sn->kind == CDD_FFI_NODE_ENUM && eff_ptr == 0) {
      char c_buf[192];
      const char *e_pfx = "";
      const char *e_nm = sn->name;
      int is_anon_td =
          (sn->raw_body && strcmp(sn->raw_body, "typedef_anon") == 0) ? 1 : 0;
      if (was_typedef) {
        e_nm = orig->ref_name;
      } else if (!is_anon_td) {
        e_pfx = "enum ";
      }
      rc = cdd_ffi_snprintf_checked(c_buf, sizeof(c_buf), "%s%s", e_pfx, e_nm);
      if (rc != CDD_C_SUCCESS)
        return rc;
      return oc5_set_resolved(out, OC5_INT, "int", c_buf);
    }
  }

  if (eff_ptr > 0 || cur.kind == CDD_FFI_KIND_OPAQUE_PTR) {
    return oc5_set_resolved(out, OC5_RAW_PTR, "nativeint", "void *");
  }

  switch (cur.kind) {
  case CDD_FFI_KIND_VOID: {
    return oc5_set_resolved(out, OC5_VOID, "unit", "void");
  }
  case CDD_FFI_KIND_BOOL: {
    return oc5_set_resolved(out, OC5_BOOL, "bool", "int");
  }
  case CDD_FFI_KIND_INT32: {
    return oc5_set_resolved(out, OC5_INT32, "int32", "int32_t");
  }
  case CDD_FFI_KIND_UINT32: {
    return oc5_set_resolved(out, OC5_INT64, "int64", "uint32_t");
  }
  case CDD_FFI_KIND_INT64: {
    return oc5_set_resolved(out, OC5_INT64, "int64", "int64_t");
  }
  case CDD_FFI_KIND_UINT64: {
    return oc5_set_resolved(out, OC5_INT64, "int64", "uint64_t");
  }
  case CDD_FFI_KIND_FLOAT32:
  case CDD_FFI_KIND_FLOAT64: {
    return oc5_set_resolved(out, OC5_FLOAT, "float",
                            cur.kind == CDD_FFI_KIND_FLOAT32 ? "float"
                                                             : "double");
  }
  case CDD_FFI_KIND_ENUM_REF:
  default: {
    return oc5_set_resolved(out, OC5_INT, "int",
                            (cur.kind == CDD_FFI_KIND_ENUM_REF && cur.ref_name)
                                ? cur.ref_name
                                : "int");
  }
  }
}

/*
 * @brief Checks if a C function parameter is an `[out]` slot (`@param[out]` or
 * `out_*` pointer) that should be synthesized in C and returned inside `Ok`.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] fld Parameter field descriptor.
 * @param[out] out_is_out Receives 1 if synthesizable `[out]` parameter, else 0.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_is_out_param(const cdd_ffi_ir_t *ir,
                                              const cdd_ffi_field_t *fld,
                                              int *out_is_out) {
  static const char *const k_std_scalars[] = {
      "size_t",    "ssize_t", "ptrdiff_t",    "intptr_t",
      "uintptr_t", "long",    "unsigned long"};
  int has_out_mark = 0;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_is_out = 0;
  if (fld->type.pointer_depth < 1 || fld->type.array_size > 0)
    return CDD_C_SUCCESS;
  if (fld->intent == CDD_FFI_INTENT_OUT)
    has_out_mark = 1;
  else if (fld->intent == CDD_FFI_INTENT_UNKNOWN && fld->name &&
           strncmp(fld->name, "out_", 4) == 0)
    has_out_mark = 1;
  if (!has_out_mark)
    return CDD_C_SUCCESS;

  /* Single-indirection `void *`, `char *`, `uint8_t *`, or non-POD `struct *`
   * are caller-allocated buffers/records rather than synthesized `[out]` slots.
   */
  if (fld->type.pointer_depth == 1) {
    if (fld->type.kind == CDD_FFI_KIND_VOID ||
        fld->type.kind == CDD_FFI_KIND_OPAQUE_PTR ||
        fld->type.kind == CDD_FFI_KIND_INT8 ||
        fld->type.kind == CDD_FFI_KIND_UINT8 ||
        fld->type.kind == CDD_FFI_KIND_FUNCTION_PTR) {
      return CDD_C_SUCCESS;
    }
    if ((fld->type.kind == CDD_FFI_KIND_STRUCT_REF ||
         fld->type.kind == CDD_FFI_KIND_TYPEDEF_REF) &&
        fld->type.ref_name) {
      int is_bb = 0;
      const cdd_ffi_ir_node_t *rn = NULL;
      rc = cdd_oc5_ends_with(fld->type.ref_name, "bigbytes_t", &is_bb);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_bb)
        return CDD_C_SUCCESS;

      rc = oc5_find_type_node(ir, fld->type.ref_name, &rn);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rn && rn->kind == CDD_FFI_NODE_STRUCT) {
        int is_pod = 0;
        rc = oc5_is_pure_pod_struct(ir, rn, &is_pod);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_pod)
          return CDD_C_SUCCESS;
      } else if (rn && rn->kind == CDD_FFI_NODE_TYPEDEF) {
        if (rn->return_or_base_type.pointer_depth > 0 ||
            rn->return_or_base_type.kind == CDD_FFI_KIND_FUNCTION_PTR) {
          return CDD_C_SUCCESS;
        }
        if (rn->return_or_base_type.ref_name) {
          const cdd_ffi_ir_node_t *base_n = NULL;
          rc =
              oc5_find_type_node(ir, rn->return_or_base_type.ref_name, &base_n);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (base_n && base_n->kind == CDD_FFI_NODE_STRUCT) {
            int is_pod = 0;
            rc = oc5_is_pure_pod_struct(ir, base_n, &is_pod);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!is_pod)
              return CDD_C_SUCCESS;
          }
        }
      } else if (!rn) {
        int is_std = 0;
        rc = oc5_str_in_list(fld->type.ref_name, k_std_scalars,
                             sizeof(k_std_scalars) / sizeof(k_std_scalars[0]),
                             &is_std);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_std)
          return CDD_C_SUCCESS;
      }
    }
  }
  *out_is_out = 1;
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `ret_type` is a direct C error-code enum (`*_error_t` or
 * `c_orm_error_t`) where `0` represents success.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] ret_type Function return type descriptor.
 * @param[out] out_is_err Receives 1 if direct error-enum return, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_is_error_enum_return(
    const cdd_ffi_ir_t *ir, const cdd_ffi_type_t *ret_type, int *out_is_err) {
  int is_err_sfx = 0;
  const cdd_ffi_ir_node_t *rn = NULL;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_is_err = 0;
  if (ret_type->pointer_depth != 0 || !ret_type->ref_name)
    return CDD_C_SUCCESS;
  if (strcmp(ret_type->ref_name, "c_abstract_http_error_t") == 0)
    return CDD_C_SUCCESS;
  if (strcmp(ret_type->ref_name, "c_orm_error_t") == 0) {
    *out_is_err = 1;
    return CDD_C_SUCCESS;
  }
  rc = cdd_oc5_ends_with(ret_type->ref_name, "_error_t", &is_err_sfx);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_err_sfx) {
    rc = oc5_find_type_node(ir, ret_type->ref_name, &rn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rn && rn->kind == CDD_FFI_NODE_TYPEDEF &&
        rn->return_or_base_type.pointer_depth == 0 &&
        rn->return_or_base_type.ref_name) {
      rc = oc5_find_type_node(ir, rn->return_or_base_type.ref_name, &rn);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (rn && rn->kind == CDD_FFI_NODE_ENUM)
      *out_is_err = 1;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Checks if `[j, j+1]` in `node->fields` is an `[out]` `(uint8_t **,
 * size_t *)` byte-buffer pair that collapses into a single `bytes` return.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] node Enclosing function node.
 * @param[in] j Index of candidate `uint8_t **` parameter.
 * @param[out] out_pair Receives 1 if `(uint8_t **, size_t *)` out-pair, else 0.
 * @return CDD_C_SUCCESS on success, or injected test failure code.
 */
NO_DISCARD cdd_c_error_t
cdd_oc5_is_bytes_out_pair(const cdd_ffi_ir_t *ir, const cdd_ffi_ir_node_t *node,
                          size_t j, int *out_pair) {
  const cdd_ffi_field_t *fld = &node->fields[j];
  int next_out = 0;
  cdd_c_error_t rc;

  *out_pair = 0;
  if (fld->type.pointer_depth == 2 && fld->type.kind == CDD_FFI_KIND_UINT8 &&
      j + 1 < node->fields_count) {
    rc = cdd_oc5_is_out_param(ir, &node->fields[j + 1], &next_out);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (next_out)
      *out_pair = 1;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Emits a C expression converting an OCaml `value` (`v_expr`) into a C
 * value of `resolved` kind.
 *
 * @param[in,out] fp Output C stream.
 * @param[in] r Resolved type metadata.
 * @param[in] v_expr C expression evaluating to OCaml `value`.
 * @param[in] dst_var Target C variable name to assign.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_IO on write failure.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_emit_ml_to_c_assign(FILE *fp,
                                                     const ocaml5_resolved_t *r,
                                                     const char *v_expr,
                                                     const char *dst_var) {
  switch (r->kind) {
  case OC5_BOOL: {
    return cdd_ffi_write_fmt(fp, "  %s = Bool_val(%s) ? 1 : 0;\n", dst_var,
                             v_expr);
  }
  case OC5_INT: {
    return cdd_ffi_write_fmt(fp, "  %s = (%s)Long_val(%s);\n", dst_var,
                             r->c_decl, v_expr);
  }
  case OC5_INT32: {
    return cdd_ffi_write_fmt(fp, "  %s = (int32_t)Int32_val(%s);\n", dst_var,
                             v_expr);
  }
  case OC5_INT64: {
    return cdd_ffi_write_fmt(fp, "  %s = (%s)Int64_val(%s);\n", dst_var,
                             r->c_decl, v_expr);
  }
  case OC5_FLOAT: {
    return cdd_ffi_write_fmt(fp, "  %s = (%s)Double_val(%s);\n", dst_var,
                             r->c_decl, v_expr);
  }
  case OC5_BIGBYTES_PTR: {
    return cdd_ffi_write_fmt(fp, "  %s = (%s)Caml_ba_data_val(%s);\n", dst_var,
                             r->c_decl, v_expr);
  }
  case OC5_OPAQUE_HANDLE: {
    return cdd_ffi_write_fmt(fp, "  %s = (%s)cdd_unbox_%s(%s);\n", dst_var,
                             r->c_decl, r->handle_lid, v_expr);
  }
  case OC5_POD_STRUCT: {
    return cdd_ffi_write_fmt(fp, "  cdd_ml_to_c_%s(%s, &%s);\n", r->handle_lid,
                             v_expr, dst_var);
  }
  case OC5_FN_PTR: {
    return cdd_ffi_write_fmt(fp,
                             "  {\n"
                             "    union { intnat _raw; %s _fn; } _ufp;\n"
                             "    _ufp._raw = Nativeint_val(%s);\n"
                             "    %s = _ufp._fn;\n"
                             "  }\n",
                             r->c_decl, v_expr, dst_var);
  }
  default: {
    return cdd_ffi_write_fmt(fp, "  %s = (%s)Nativeint_val(%s);\n", dst_var,
                             r->c_decl, v_expr);
  }
  }
}

/*
 * @brief Emits a C statement assigning an OCaml `value` variable (`ml_var`)
 * from a C variable (`c_var`) of `resolved` kind.
 *
 * @param[in,out] fp Output C stream.
 * @param[in] r Resolved type metadata.
 * @param[in] c_var Source C variable name.
 * @param[in] is_owned_heap Non-zero if `char *` must be `free`d after copy.
 * @param[in] ml_var Destination `CAMLlocal` `value` variable name.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_IO on write failure.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_emit_c_to_ml_assign(FILE *fp,
                                                     const ocaml5_resolved_t *r,
                                                     const char *c_var,
                                                     int is_owned_heap,
                                                     const char *ml_var) {
  switch (r->kind) {
  case OC5_VOID: {
    return cdd_ffi_write_fmt(fp, "    %s = Val_unit;\n", ml_var);
  }
  case OC5_BOOL: {
    return cdd_ffi_write_fmt(fp, "    %s = Val_bool(%s != 0);\n", ml_var,
                             c_var);
  }
  case OC5_INT: {
    return cdd_ffi_write_fmt(fp, "    %s = Val_long((long)(%s));\n", ml_var,
                             c_var);
  }
  case OC5_INT32: {
    return cdd_ffi_write_fmt(fp, "    %s = caml_copy_int32((int32_t)(%s));\n",
                             ml_var, c_var);
  }
  case OC5_INT64: {
    return cdd_ffi_write_fmt(fp, "    %s = caml_copy_int64((int64_t)(%s));\n",
                             ml_var, c_var);
  }
  case OC5_FLOAT: {
    return cdd_ffi_write_fmt(fp, "    %s = caml_copy_double((double)(%s));\n",
                             ml_var, c_var);
  }
  case OC5_CSTR: {
    if (is_owned_heap) {
      return cdd_ffi_write_fmt(fp,
                               "    %s = caml_copy_string(%s ? %s : \"\");\n"
                               "    if (%s) CDD_OCAML_FREE_HEAP(%s);\n",
                               ml_var, c_var, c_var, c_var, c_var);
    }
    return cdd_ffi_write_fmt(fp, "    %s = caml_copy_string(%s ? %s : \"\");\n",
                             ml_var, c_var, c_var);
  }
  case OC5_OPAQUE_HANDLE: {
    return cdd_ffi_write_fmt(fp, "    %s = cdd_box_%s(%s);\n", ml_var,
                             r->handle_lid, c_var);
  }
  case OC5_POD_STRUCT: {
    return cdd_ffi_write_fmt(fp, "    %s = cdd_c_to_ml_%s(&%s);\n", ml_var,
                             r->handle_lid, c_var);
  }
  case OC5_RAW_PTR:
  default: {
    return cdd_ffi_write_fmt(
        fp, "    %s = caml_copy_nativeint((intnat)(%s));\n", ml_var, c_var);
  }
  }
}

/**
 * @brief Checks whether any emitted function (or nested POD converter) uses
 * `cdd_c_to_ml_<s_lid>` or `cdd_ml_to_c_<s_lid>`.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] s_lid Sanitized lowercase POD struct name.
 * @param[in] check_c_to_ml 1 to check `cdd_c_to_ml_*`, 0 for `cdd_ml_to_c_*`.
 * @param[out] out_used Receives 1 if referenced, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static NO_DISCARD cdd_c_error_t oc5_pod_converter_used(const cdd_ffi_ir_t *ir,
                                                       const char *s_lid,
                                                       int check_c_to_ml,
                                                       int *out_used) {
  size_t i;
  size_t j;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  *out_used = 0;

  for (i = 0; i < ir->nodes_count; i++) {
    const cdd_ffi_ir_node_t *n = &ir->nodes[i];
    if (!n->name)
      continue;
    if (n->kind == CDD_FFI_NODE_STRUCT) {
      int is_pod = 0;
      rc = oc5_is_pure_pod_struct(ir, n, &is_pod);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pod) {
        char parent_lid[128];
        rc = cdd_ocaml_sanitize_lid(n->name, parent_lid, sizeof(parent_lid));
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (strcmp(parent_lid, s_lid) != 0) {
          for (j = 0; j < n->fields_count; j++) {
            ocaml5_resolved_t fr;
            rc = cdd_oc5_resolve_type(ir, &n->fields[j].type,
                                      n->fields[j].type.pointer_depth, &fr);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (fr.kind == OC5_POD_STRUCT &&
                strcmp(fr.handle_lid, s_lid) == 0) {
              int parent_used = 0;
              rc = oc5_pod_converter_used(ir, parent_lid, check_c_to_ml,
                                          &parent_used);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (parent_used) {
                *out_used = 1;
                return CDD_C_SUCCESS;
              }
            }
          }
        }
      }
    } else if (n->kind == CDD_FFI_NODE_FUNCTION && !n->is_variadic &&
               n->fields_count <= 30) {
      int is_err = 0;
      rc = cdd_oc5_is_error_enum_return(ir, &n->return_or_base_type, &is_err);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (check_c_to_ml && !is_err) {
        ocaml5_resolved_t rrv;
        rc = cdd_oc5_resolve_type(ir, &n->return_or_base_type,
                                  n->return_or_base_type.pointer_depth, &rrv);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rrv.kind == OC5_POD_STRUCT && strcmp(rrv.handle_lid, s_lid) == 0) {
          *out_used = 1;
          return CDD_C_SUCCESS;
        }
      }
      for (j = 0; j < n->fields_count; j++) {
        int is_out_p = 0;
        if (is_err) {
          rc = cdd_oc5_is_out_param(ir, &n->fields[j], &is_out_p);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (is_out_p) {
          int is_pair = 0;
          rc = cdd_oc5_is_bytes_out_pair(ir, n, j, &is_pair);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_pair) {
            j++;
            continue;
          }
          if (check_c_to_ml) {
            ocaml5_resolved_t orv;
            rc =
                cdd_oc5_resolve_type(ir, &n->fields[j].type,
                                     n->fields[j].type.pointer_depth - 1, &orv);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (orv.kind == OC5_POD_STRUCT &&
                strcmp(orv.handle_lid, s_lid) == 0) {
              *out_used = 1;
              return CDD_C_SUCCESS;
            }
          }
        } else if (!check_c_to_ml) {
          ocaml5_resolved_t irv;
          rc = cdd_oc5_resolve_type(ir, &n->fields[j].type,
                                    n->fields[j].type.pointer_depth, &irv);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (irv.kind == OC5_POD_STRUCT &&
              strcmp(irv.handle_lid, s_lid) == 0) {
            *out_used = 1;
            return CDD_C_SUCCESS;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Formats a C89 type parameter spelling for an inline callback
 * parameter.
 *
 * @param[in] ir Enclosing FFI IR.
 * @param[in] t Parameter or return type descriptor.
 * @param[out] out_buf Output C89 type string buffer.
 * @param[in] out_cap Capacity of `out_buf`.
 * @return CDD_C_SUCCESS on success, or truncation error.
 */
static NO_DISCARD cdd_c_error_t
oc5_format_raw_c_param_type(const cdd_ffi_ir_t *ir, const cdd_ffi_type_t *t,
                            char *out_buf, size_t out_cap) {
  ocaml5_resolved_t rv;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_ffi_emit_fail_step > 0 && --g_ffi_emit_fail_step == 0)
    return CDD_C_ERROR_IO;
#endif
  if (t->kind == CDD_FFI_KIND_OPAQUE_PTR && t->pointer_depth == 0) {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%svoid *",
                                    t->is_const ? "const " : "");
  }
  if (t->pointer_depth > 0 && t->kind == CDD_FFI_KIND_VOID) {
    return cdd_ffi_snprintf_checked(out_buf, out_cap, "%svoid %s",
                                    t->is_const ? "const " : "",
                                    t->pointer_depth > 1 ? "**" : "*");
  }
  rc = cdd_oc5_resolve_type(ir, t, t->pointer_depth, &rv);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_ffi_snprintf_checked(out_buf, out_cap, "%s",
                                  rv.c_decl[0] != '\0' ? rv.c_decl : "void *");
}

/*
 * @brief Emits file-scope C89 `typedef` declarations for any inline unnamed
 * function-pointer parameters of `node`.
 *
 * @param[in,out] fp Open `<stem>_native_stubs.c` stream.
 * @param[in] ir Enclosing FFI IR.
 * @param[in] node Function IR node.
 * @param[in] fn_lid Sanitized lowercase function identifier.
 * @param[in] is_err_ret Non-zero if `node` returns an error-code enum.
 * @return CDD_C_SUCCESS on success, or error code on I/O/formatting failure.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_emit_inline_fn_ptr_typedefs(
    FILE *fp, const cdd_ffi_ir_t *ir, const cdd_ffi_ir_node_t *node,
    const char *fn_lid, int is_err_ret) {
  size_t j;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  for (j = 0; j < node->fields_count; j++) {
    const cdd_ffi_field_t *fld = &node->fields[j];
    ocaml5_resolved_t irv;
    int is_out_p = 0;
    if (is_err_ret) {
      rc = cdd_oc5_is_out_param(ir, fld, &is_out_p);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (is_out_p)
      continue;
    rc = cdd_oc5_resolve_type(ir, &fld->type, fld->type.pointer_depth, &irv);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (irv.kind == OC5_FN_PTR && irv.c_decl[0] == '\0') {
      char fp_ret[160];
      size_t pk;
      if (fld->type.fn_return_type) {
        rc = oc5_format_raw_c_param_type(ir, fld->type.fn_return_type, fp_ret,
                                         sizeof(fp_ret));
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        rc = cdd_ffi_snprintf_checked(fp_ret, sizeof(fp_ret), "%s", "void");
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = cdd_ffi_write_fmt(
          fp,
          "/** @brief Inline callback type for `%s` arg %lu. */\n"
          "typedef %s (*cdd_fp_%s_%lu)(",
          node->name, (unsigned long)j, fp_ret, fn_lid, (unsigned long)j);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (fld->type.fn_params_count == 0) {
        rc = cdd_ffi_write_str(fp, "void);\n\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else {
        for (pk = 0; pk < fld->type.fn_params_count; pk++) {
          char p_c[160];
          rc = oc5_format_raw_c_param_type(ir, &fld->type.fn_params[pk].type,
                                           p_c, sizeof(p_c));
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = cdd_ffi_write_fmt(fp, "%s%s", pk > 0 ? ", " : "", p_c);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        rc = cdd_ffi_write_str(fp, ");\n\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return rc;
}

/*
 * @brief Emits opaque custom-block wrappers, host constant/sizeof/offsetof
 * probes, and POD struct C<->OCaml record converters into
 * `<stem>_native_stubs.c`.
 *
 * @param[in,out] fp Open `<stem>_native_stubs.c` stream.
 * @param[in] ir Enclosing FFI IR.
 * @return CDD_C_SUCCESS on success, or error code on I/O failure.
 */
NO_DISCARD cdd_c_error_t cdd_oc5_emit_type_stubs(FILE *fp,
                                                 const cdd_ffi_ir_t *ir) {
  size_t i;
  size_t j;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  /* 1. Emit custom_operations & box/unbox helpers for every opaque struct */
  for (i = 0; i < ir->nodes_count; i++) {
    const cdd_ffi_ir_node_t *node = &ir->nodes[i];
    if (node->kind == CDD_FFI_NODE_STRUCT && node->fields_count == 0 &&
        node->name) {
      char s_lid[128];
      const cdd_ffi_ir_node_t *dtor_node = NULL;
      rc = oc5_find_destructor(ir, node->name, &dtor_node);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_ocaml_sanitize_lid(node->name, s_lid, sizeof(s_lid));
      if (rc != CDD_C_SUCCESS)
        return rc;

      rc = cdd_ffi_write_fmt(
          fp,
          "/** @brief Boxed OCaml custom-block cell for `struct %s`. */\n"
          "struct cdd_wrap_%s {\n"
          "  struct %s *ptr; /**< Underlying C handle pointer (NULL when "
          "closed) */\n"
          "};\n\n",
          node->name, s_lid, node->name);
      if (rc != CDD_C_SUCCESS)
        return rc;

      rc = cdd_ffi_write_fmt(
          fp,
          "/**\n"
          " * @brief GC finalizer for `struct %s` custom blocks.\n"
          " * @param v OCaml custom block value.\n"
          " */\n"
          "static void cdd_finalize_%s(value v) {\n"
          "  struct cdd_wrap_%s *w = (struct cdd_wrap_%s "
          "*)Data_custom_val(v);\n",
          node->name, s_lid, s_lid, s_lid);
      if (rc != CDD_C_SUCCESS)
        return rc;

      if (dtor_node) {
        if (dtor_node->return_or_base_type.kind == CDD_FFI_KIND_VOID &&
            dtor_node->return_or_base_type.pointer_depth == 0) {
          rc = cdd_ffi_write_fmt(fp,
                                 "  if (w->ptr != NULL) {\n"
                                 "    %s(w->ptr);\n"
                                 "    w->ptr = NULL;\n"
                                 "  }\n",
                                 dtor_node->name);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          rc = cdd_ffi_write_fmt(fp,
                                 "  if (w->ptr != NULL) {\n"
                                 "    if (%s(w->ptr) != 0) {\n"
                                 "      w->ptr = NULL;\n"
                                 "    }\n"
                                 "    w->ptr = NULL;\n"
                                 "  }\n",
                                 dtor_node->name);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else {
        rc = cdd_ffi_write_str(fp, "  w->ptr = NULL;\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
      }

      rc = cdd_ffi_write_fmt(fp,
                             "}\n\n"
                             "/**\n"
                             " * @brief Pointer-identity comparator for "
                             "`struct %s` custom blocks.\n"
                             " * @param v1 First custom block.\n"
                             " * @param v2 Second custom block.\n"
                             " * @return -1, 0, or 1.\n"
                             " */\n",
                             node->name);
      if (rc != CDD_C_SUCCESS)
        return rc;

      rc = cdd_ffi_write_fmt(fp,
                             "static int cdd_compare_%s(value v1, value v2) {\n"
                             "  const struct cdd_wrap_%s *a = (const struct "
                             "cdd_wrap_%s *)Data_custom_val(v1);\n"
                             "  const struct cdd_wrap_%s *b = (const struct "
                             "cdd_wrap_%s *)Data_custom_val(v2);\n"
                             "  const void *pa = (const void *)a->ptr;\n"
                             "  const void *pb = (const void *)b->ptr;\n"
                             "  return (pa > pb) - (pa < pb);\n"
                             "}\n\n",
                             s_lid, s_lid, s_lid, s_lid, s_lid);
      if (rc != CDD_C_SUCCESS)
        return rc;

      rc = cdd_ffi_write_fmt(
          fp,
          "/**\n"
          " * @brief Address hash callback for `struct %s` custom blocks.\n"
          " * @param v Custom block value.\n"
          " * @return Address-derived integer hash.\n"
          " */\n"
          "static intnat cdd_hash_%s(value v) {\n"
          "  const struct cdd_wrap_%s *w = (const struct cdd_wrap_%s "
          "*)Data_custom_val(v);\n"
          "  return (intnat)(size_t)w->ptr;\n"
          "}\n\n",
          node->name, s_lid, s_lid, s_lid);
      if (rc != CDD_C_SUCCESS)
        return rc;

      rc = cdd_ffi_write_fmt(
          fp,
          "/** @brief OCaml custom-block operations table for `struct %s`. */\n"
          "static struct custom_operations cdd_ops_%s = {\n"
          "  \"cdd_ocaml.%s\",\n"
          "  cdd_finalize_%s,\n"
          "  cdd_compare_%s,\n"
          "  cdd_hash_%s,\n"
          "  custom_serialize_default,\n"
          "  custom_deserialize_default,\n"
          "  custom_compare_ext_default,\n"
          "  custom_fixed_length_default\n"
          "};\n\n",
          node->name, s_lid, s_lid, s_lid, s_lid, s_lid);
      if (rc != CDD_C_SUCCESS)
        return rc;

      rc = cdd_ffi_write_fmt(fp,
                             "/**\n"
                             " * @brief Boxes a `struct %s *` pointer into an "
                             "OCaml custom block.\n"
                             " * @param p C handle pointer to wrap.\n"
                             " * @return Newly allocated OCaml custom block.\n"
                             " */\n"
                             "static value cdd_box_%s(struct %s *p) {\n"
                             "  value v = caml_alloc_custom_mem(&cdd_ops_%s, "
                             "sizeof(struct cdd_wrap_%s), 64u);\n"
                             "  struct cdd_wrap_%s *w = (struct cdd_wrap_%s "
                             "*)Data_custom_val(v);\n"
                             "  w->ptr = p;\n"
                             "  return v;\n"
                             "}\n\n",
                             node->name, s_lid, node->name, s_lid, s_lid, s_lid,
                             s_lid);
      if (rc != CDD_C_SUCCESS)
        return rc;

      rc = cdd_ffi_write_fmt(
          fp,
          "/**\n"
          " * @brief Unboxes a `struct %s *` pointer from an OCaml custom "
          "block.\n"
          " * @param v OCaml custom block value.\n"
          " * @return Underlying C pointer (or NULL if already closed).\n"
          " */\n"
          "static struct %s *cdd_unbox_%s(value v) {\n"
          "  struct cdd_wrap_%s *w = (struct cdd_wrap_%s "
          "*)Data_custom_val(v);\n"
          "  return w->ptr;\n"
          "}\n\n",
          node->name, node->name, s_lid, s_lid, s_lid);
      if (rc != CDD_C_SUCCESS)
        return rc;

      rc = cdd_ffi_write_fmt(
          fp,
          "#if !defined(CDD_OCAML_HAS_STUBS_HEADER)\n"
          "value cdd_ocaml_%s_of_ptr(value v);\n"
          "#endif\n"
          "/**\n"
          " * @brief Wraps a raw C pointer into boxed handle `%s`.\n"
          " * @param v OCaml `nativeint` pointer address.\n"
          " * @return Newly allocated OCaml custom block.\n"
          " */\n"
          "value cdd_ocaml_%s_of_ptr(value v) {\n"
          "  CAMLparam1(v);\n"
          "  CAMLreturn(cdd_box_%s((struct %s *)Nativeint_val(v)));\n"
          "}\n\n",
          s_lid, s_lid, s_lid, s_lid, node->name);
      if (rc != CDD_C_SUCCESS)
        return rc;

      rc = cdd_ffi_write_fmt(
          fp,
          "#if !defined(CDD_OCAML_HAS_STUBS_HEADER)\n"
          "value cdd_ocaml_%s_to_ptr(value v);\n"
          "#endif\n"
          "/**\n"
          " * @brief Extracts the raw C pointer from boxed handle `%s`.\n"
          " * @param v OCaml custom block value.\n"
          " * @return Boxed OCaml `nativeint` pointer address.\n"
          " */\n"
          "value cdd_ocaml_%s_to_ptr(value v) {\n"
          "  CAMLparam1(v);\n"
          "  CAMLreturn(caml_copy_nativeint((intnat)cdd_unbox_%s(v)));\n"
          "}\n\n",
          s_lid, s_lid, s_lid, s_lid);
      if (rc != CDD_C_SUCCESS)
        return rc;

      rc = cdd_ffi_write_fmt(
          fp,
          "#if !defined(CDD_OCAML_HAS_STUBS_HEADER)\n"
          "value cdd_ocaml_%s_is_valid(value v);\n"
          "#endif\n"
          "/**\n"
          " * @brief Checks whether boxed handle `%s` still wraps a non-NULL C "
          "pointer.\n"
          " * @param v OCaml custom block value.\n"
          " * @return `Val_bool(1)` when non-NULL, else `Val_bool(0)`.\n"
          " */\n"
          "value cdd_ocaml_%s_is_valid(value v) {\n"
          "  CAMLparam1(v);\n"
          "  CAMLreturn(Val_bool(cdd_unbox_%s(v) != NULL));\n"
          "}\n\n",
          s_lid, s_lid, s_lid, s_lid);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  /* 1b. Emit host errno constant probes & struct sizeof/offsetof ABI probes */
  for (i = 0; i < ir->nodes_count; i++) {
    const cdd_ffi_ir_node_t *node = &ir->nodes[i];
    if (!node->name)
      continue;
    if (node->kind == CDD_FFI_NODE_ENUM) {
      for (j = 0; j < node->variants_count; j++) {
        const cdd_ffi_enum_variant_t *var = &node->variants[j];
        if (var->name && var->raw_spelling && var->raw_spelling[0] == 'E' &&
            isupper((unsigned char)var->raw_spelling[1])) {
          char v_lid[128];
          rc = cdd_ocaml_sanitize_lid(var->name, v_lid, sizeof(v_lid));
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = cdd_ffi_write_fmt(
              fp,
              "#if !defined(CDD_OCAML_HAS_STUBS_HEADER)\n"
              "value cdd_ocaml_const_%s(value _unit);\n"
              "#endif\n"
              "/**\n"
              " * @brief Returns host compile-time value of `%s`.\n"
              " * @param _unit OCaml unit value.\n"
              " * @return Tagged OCaml integer.\n"
              " */\n"
              "value cdd_ocaml_const_%s(value _unit) {\n"
              "  CAMLparam1(_unit);\n"
              "  CAMLreturn(Val_long((long)%s));\n"
              "}\n\n",
              v_lid, var->name, v_lid, var->name);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    } else if (node->kind == CDD_FFI_NODE_STRUCT && node->fields_count > 0) {
      char s_lid[128];
      rc = cdd_ocaml_sanitize_lid(node->name, s_lid, sizeof(s_lid));
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_ffi_write_fmt(
          fp,
          "#if !defined(CDD_OCAML_HAS_STUBS_HEADER)\n"
          "value cdd_ocaml_sizeof_%s(value _unit);\n"
          "#endif\n"
          "/**\n"
          " * @brief Returns `sizeof(struct %s)` as an OCaml integer.\n"
          " * @param _unit OCaml unit value.\n"
          " * @return Tagged OCaml byte size.\n"
          " */\n"
          "value cdd_ocaml_sizeof_%s(value _unit) {\n"
          "  CAMLparam1(_unit);\n"
          "  CAMLreturn(Val_long((long)sizeof(struct %s)));\n"
          "}\n\n",
          s_lid, node->name, s_lid, node->name);
      if (rc != CDD_C_SUCCESS)
        return rc;

      for (j = 0; j < node->fields_count; j++) {
        const cdd_ffi_field_t *fld = &node->fields[j];
        char f_lid[128];
        if (fld->bitfield_width > 0 || !fld->name || fld->name[0] == '\0')
          continue;
        rc = cdd_ocaml_sanitize_lid(fld->name, f_lid, sizeof(f_lid));
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = cdd_ffi_write_fmt(
            fp,
            "#if !defined(CDD_OCAML_HAS_STUBS_HEADER)\n"
            "value cdd_ocaml_offsetof_%s_%s(value _unit);\n"
            "#endif\n"
            "/**\n"
            " * @brief Returns `offsetof(struct %s, %s)` as an OCaml int.\n"
            " * @param _unit OCaml unit value.\n"
            " * @return Tagged OCaml byte offset.\n"
            " */\n"
            "value cdd_ocaml_offsetof_%s_%s(value _unit) {\n"
            "  CAMLparam1(_unit);\n"
            "  CAMLreturn(Val_long((long)offsetof(struct %s, %s)));\n"
            "}\n\n",
            s_lid, f_lid, node->name, fld->name, s_lid, f_lid, node->name,
            fld->name);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }

  /* 2. Emit POD struct C <-> OCaml record converters (only when referenced) */
  for (i = 0; i < ir->nodes_count; i++) {
    const cdd_ffi_ir_node_t *node = &ir->nodes[i];
    if (node->kind == CDD_FFI_NODE_STRUCT && node->name) {
      int is_pod = 0;
      char s_lid[128];
      int need_c2ml = 0;
      int need_ml2c = 0;
      int has_elem_arr = 0;

      rc = oc5_is_pure_pod_struct(ir, node, &is_pod);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_pod)
        continue;

      for (j = 0; j < node->fields_count; j++) {
        const cdd_ffi_field_t *fld = &node->fields[j];
        if (fld->type.array_size > 0 && fld->type.kind != CDD_FFI_KIND_INT8 &&
            fld->type.kind != CDD_FFI_KIND_UINT8) {
          has_elem_arr = 1;
          break;
        }
      }

      rc = cdd_ocaml_sanitize_lid(node->name, s_lid, sizeof(s_lid));
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = oc5_pod_converter_used(ir, s_lid, 1, &need_c2ml);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = oc5_pod_converter_used(ir, s_lid, 0, &need_ml2c);
      if (rc != CDD_C_SUCCESS)
        return rc;

      /* C -> ML */
      if (need_c2ml) {
        rc = cdd_ffi_write_fmt(
            fp,
            "/**\n"
            " * @brief Converts `struct %s` into an OCaml record value.\n"
            " * @param src Non-NULL C struct pointer.\n"
            " * @return Newly allocated OCaml record.\n"
            " */\n"
            "static value cdd_c_to_ml_%s(const struct %s *src) {\n"
            "  CAMLparam0();\n"
            "%s"
            "  _rec = caml_alloc_tuple(%luu);\n",
            node->name, s_lid, node->name,
            has_elem_arr ? "  CAMLlocal3(_rec, _fv, _arr);\n  size_t _ai;\n"
                         : "  CAMLlocal2(_rec, _fv);\n",
            (unsigned long)node->fields_count);
        if (rc != CDD_C_SUCCESS)
          return rc;

        for (j = 0; j < node->fields_count; j++) {
          const cdd_ffi_field_t *fld = &node->fields[j];
          ocaml5_resolved_t fr;
          char src_expr[160];

          if (fld->type.array_size > 0 && fld->type.kind == CDD_FFI_KIND_INT8) {
            rc = cdd_ffi_write_fmt(fp,
                                   "  _fv = caml_copy_string(src->%s);\n"
                                   "  Store_field(_rec, %luu, _fv);\n",
                                   fld->name, (unsigned long)j);
            if (rc != CDD_C_SUCCESS)
              return rc;
            continue;
          }
          if (fld->type.array_size > 0 &&
              fld->type.kind == CDD_FFI_KIND_UINT8) {
            rc =
                cdd_ffi_write_fmt(fp,
                                  "  _fv = caml_alloc_initialized_string(%luu, "
                                  "(const char *)src->%s);\n"
                                  "  Store_field(_rec, %luu, _fv);\n",
                                  (unsigned long)fld->type.array_size,
                                  fld->name, (unsigned long)j);
            if (rc != CDD_C_SUCCESS)
              return rc;
            continue;
          }
          rc = cdd_oc5_resolve_type(ir, &fld->type, fld->type.pointer_depth,
                                    &fr);
          if (rc != CDD_C_SUCCESS)
            return rc;

          if (fld->type.array_size > 0) {
            rc = cdd_ffi_write_fmt(fp,
                                   "  _arr = caml_alloc_tuple(%luu);\n"
                                   "  for (_ai = 0; _ai < %luu; _ai++) {\n",
                                   (unsigned long)fld->type.array_size,
                                   (unsigned long)fld->type.array_size);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_ffi_snprintf_checked(src_expr, sizeof(src_expr),
                                          "src->%s[_ai]", fld->name);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_oc5_emit_c_to_ml_assign(fp, &fr, src_expr, 0, "_fv");
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_ffi_write_fmt(fp,
                                   "    Store_field(_arr, _ai, _fv);\n"
                                   "  }\n"
                                   "  Store_field(_rec, %luu, _arr);\n",
                                   (unsigned long)j);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            rc = cdd_ffi_snprintf_checked(src_expr, sizeof(src_expr), "src->%s",
                                          fld->name);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_oc5_emit_c_to_ml_assign(fp, &fr, src_expr, 0, "_fv");
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_ffi_write_fmt(fp, "  Store_field(_rec, %luu, _fv);\n",
                                   (unsigned long)j);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        rc = cdd_ffi_write_str(fp, "  CAMLreturn(_rec);\n}\n\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
      }

      /* ML -> C */
      if (need_ml2c) {
        rc = cdd_ffi_write_fmt(
            fp,
            "/**\n"
            " * @brief Populates `struct %s` from an OCaml record value.\n"
            " * @param v OCaml record value.\n"
            " * @param dst Destination C struct pointer.\n"
            " */\n"
            "static void cdd_ml_to_c_%s(value v, struct %s *dst) {\n"
            "%s"
            "  memset(dst, 0, sizeof(*dst));\n",
            node->name, s_lid, node->name,
            has_elem_arr ? "  size_t _ai;\n" : "");
        if (rc != CDD_C_SUCCESS)
          return rc;

        for (j = 0; j < node->fields_count; j++) {
          const cdd_ffi_field_t *fld = &node->fields[j];
          ocaml5_resolved_t fr;
          char fld_v[96];
          char dst_e[128];

          if (fld->type.array_size > 0 && fld->type.kind == CDD_FFI_KIND_INT8) {
            rc = cdd_ffi_write_fmt(
                fp,
                "  {\n"
                "    const char *_s = String_val(Field(v, %luu));\n"
                "    size_t _n = caml_string_length(Field(v, %luu));\n"
                "    if (_n >= sizeof(dst->%s)) _n = sizeof(dst->%s) - 1u;\n"
                "    memcpy(dst->%s, _s, _n);\n"
                "    dst->%s[_n] = '\\0';\n"
                "  }\n",
                (unsigned long)j, (unsigned long)j, fld->name, fld->name,
                fld->name, fld->name);
            if (rc != CDD_C_SUCCESS)
              return rc;
            continue;
          }
          if (fld->type.array_size > 0 &&
              fld->type.kind == CDD_FFI_KIND_UINT8) {
            rc = cdd_ffi_write_fmt(
                fp,
                "  {\n"
                "    size_t _n = caml_string_length(Field(v, %luu));\n"
                "    if (_n > sizeof(dst->%s)) _n = sizeof(dst->%s);\n"
                "    if (_n > 0u) memcpy(dst->%s, Bytes_val(Field(v, %luu)), "
                "_n);\n"
                "  }\n",
                (unsigned long)j, fld->name, fld->name, fld->name,
                (unsigned long)j);
            if (rc != CDD_C_SUCCESS)
              return rc;
            continue;
          }
          rc = cdd_oc5_resolve_type(ir, &fld->type, fld->type.pointer_depth,
                                    &fr);
          if (rc != CDD_C_SUCCESS)
            return rc;

          if (fld->type.array_size > 0) {
            rc = cdd_ffi_write_fmt(fp, "  for (_ai = 0; _ai < %luu; _ai++) {\n",
                                   (unsigned long)fld->type.array_size);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_ffi_snprintf_checked(fld_v, sizeof(fld_v),
                                          "Field(Field(v, %luu), _ai)",
                                          (unsigned long)j);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_ffi_snprintf_checked(dst_e, sizeof(dst_e), "dst->%s[_ai]",
                                          fld->name);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_oc5_emit_ml_to_c_assign(fp, &fr, fld_v, dst_e);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_ffi_write_str(fp, "  }\n");
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            rc = cdd_ffi_snprintf_checked(fld_v, sizeof(fld_v),
                                          "Field(v, %luu)", (unsigned long)j);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_ffi_snprintf_checked(dst_e, sizeof(dst_e), "dst->%s",
                                          fld->name);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_oc5_emit_ml_to_c_assign(fp, &fr, fld_v, dst_e);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        rc = cdd_ffi_write_str(fp, "}\n\n");
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }

  return rc;
}
