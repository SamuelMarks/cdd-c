/**
 * @file cdd_ffi_emit_fortran.c
 * @brief Production ISO Fortran 2003/2008 (`ISO_C_BINDING`) FFI binding emitter
 * implementation.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "cdd_ffi_emit_fortran_internal.h"
#include "c_cdd/format_specifiers.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/** @brief Fortran `! ` line comment style wrapped within 120 columns. */
static const cdd_ffi_comment_style_t k_fortran_comment_style = {
    "! ", NULL, NULL, NULL, NULL, NULL, NULL, FORTRAN_WRAP_COL};

/**
 * @brief Emits an `ABSTRACT INTERFACE` procedure block for a typed
 * `CDD_FFI_KIND_FUNCTION_PTR` signature (usable with `C_F_PROCPOINTER` and
 * `C_FUNLOC`).
 *
 * @param[in,out] fp Open `.f90` file stream.
 * @param[in] ir Enclosing FFI IR.
 * @param[in] node_fnames Parallel array of disambiguated Fortran node names.
 * @param[in] iface_name Sanitized abstract procedure name.
 * @param[in] fp_type Typed `CDD_FFI_KIND_FUNCTION_PTR` descriptor.
 * @return CDD_C_SUCCESS on success, or error code on I/O/OOM failure.
 */
static NO_DISCARD cdd_c_error_t fortran_emit_callback_abstract_iface(
    FILE *fp, const cdd_ffi_ir_t *ir, char **node_fnames,
    const char *iface_name, const cdd_ffi_type_t *fp_type) {
  fortran_scope_t arg_scope;
  char iface_reg[FORTRAN_MAX_IDENT_LEN + 1];
  char (*arg_names)[FORTRAN_MAX_IDENT_LEN + 1] = NULL;
  char imports[1024];
  char header_line[2048];
  char ret_spec[256];
  int is_void;
  size_t k;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  memset(&arg_scope, 0, sizeof(arg_scope));
  imports[0] = '\0';
  ret_spec[0] = '\0';

  rc = cdd_ffi_snprintf_checked(iface_reg, sizeof(iface_reg), "%s", iface_name);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_fortran_scope_register(&arg_scope, iface_reg, sizeof(iface_reg));
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  if (fp_type->fn_params_count > 0) {
    arg_names = (char (*)[FORTRAN_MAX_IDENT_LEN + 1])
        C_CDD_CALLOC(fp_type->fn_params_count, sizeof(*arg_names));
    if (!arg_names) {
      rc = CDD_C_ERROR_MEMORY;
      goto cleanup;
    }
  }

  for (k = 0; k < fp_type->fn_params_count; k++) {
    rc = cdd_fortran_sanitize_ident(fp_type->fn_params[k].name, k, arg_names[k],
                                    sizeof(arg_names[k]));
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_fortran_scope_register(&arg_scope, arg_names[k],
                                    sizeof(arg_names[k]));
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  is_void = (fp_type->fn_return_type->kind == CDD_FFI_KIND_VOID &&
             fp_type->fn_return_type->pointer_depth == 0);

  rc = cdd_fortran_write_wrapped_line(fp, "  ABSTRACT INTERFACE");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc =
      cdd_ffi_snprintf_checked(header_line, sizeof(header_line), "    %s %s(",
                               is_void ? "SUBROUTINE" : "FUNCTION", iface_name);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  for (k = 0; k < fp_type->fn_params_count; k++) {
    char next_hdr[2048];
    rc = cdd_ffi_snprintf_checked(
        next_hdr, sizeof(next_hdr), "%s%s%s", header_line, arg_names[k],
        (k + 1 < fp_type->fn_params_count) ? ", " : "");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_ffi_snprintf_checked(header_line, sizeof(header_line), "%s",
                                  next_hdr);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  {
    char next_hdr[2048];
    rc = cdd_ffi_snprintf_checked(next_hdr, sizeof(next_hdr), "%s) BIND(C)%s",
                                  header_line,
                                  is_void ? "" : " RESULT(cdd_ret_)");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_fortran_write_wrapped_line(fp, next_hdr);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  /* Collect IMPORT symbols before emitting declarations */
  for (k = 0; k < fp_type->fn_params_count; k++) {
    char dummy_decl[512];
    rc = cdd_fortran_format_param_decl(
        ir, node_fnames, &fp_type->fn_params[k], arg_names[k], dummy_decl,
        sizeof(dummy_decl), imports, sizeof(imports));
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }
  if (!is_void) {
    rc = cdd_fortran_format_return_spec(
        ir, node_fnames, fp_type->fn_return_type, ret_spec, sizeof(ret_spec),
        imports, sizeof(imports));
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (imports[0] != '\0') {
    rc = cdd_fortran_write_line_fmt(fp, "      IMPORT :: %s", imports);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }
  rc = cdd_fortran_write_wrapped_line(fp, "      IMPLICIT NONE");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  for (k = 0; k < fp_type->fn_params_count; k++) {
    char decl_line[512];
    rc = cdd_fortran_format_param_decl(
        ir, node_fnames, &fp_type->fn_params[k], arg_names[k], decl_line,
        sizeof(decl_line), imports, sizeof(imports));
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_fortran_write_wrapped_line(fp, decl_line);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (!is_void) {
    rc = cdd_fortran_write_line_fmt(fp, "      %s :: cdd_ret_", ret_spec);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  rc = cdd_fortran_write_line_fmt(
      fp, "    END %s %s", is_void ? "SUBROUTINE" : "FUNCTION", iface_name);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_fortran_write_wrapped_line(fp, "  END INTERFACE");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_ffi_write_str(fp, "\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

cleanup:
  C_CDD_FREE(arg_names);
  {
    cdd_c_error_t sf = cdd_fortran_scope_free(&arg_scope);
    return cdd_c_keep_err(rc, sf);
  }
}

/**
 * @brief Emits `fpm.toml` (Fortran Package Manager manifest) and optional
 * `<mod_stem>_test.f90` layout/interface verification program.
 *
 * @param[in] ir FFI IR.
 * @param[in] config Generation configuration.
 * @param[in] lib_stem Sanitized library stem.
 * @param[in] mod_name Sanitized Fortran module name.
 * @param[in] node_fnames Parallel array of disambiguated Fortran node names.
 * @return CDD_C_SUCCESS on success, or error code on I/O failure.
 */
static NO_DISCARD cdd_c_error_t emit_fortran_fpm_and_tests(
    const cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config,
    const char *lib_stem, const char *mod_name, char **node_fnames) {
  FILE *fp = NULL;
  cdd_c_error_t rc;

  rc = cdd_ffi_open_output_file(config->output_dir, "fpm.toml", &fp);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = cdd_ffi_write_fmt(fp,
                         "name = \"%s\"\n"
                         "version = \"0.1.0\"\n\n"
                         "[library]\n"
                         "source-dir = \".\"\n\n"
                         "[build]\n"
                         "link = [\"%s\"]\n",
                         lib_stem, lib_stem);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fp));
  }
  rc = cdd_ffi_close_output_file(&fp);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (config->generate_tests) {
    char test_file[256];
    char test_prog[FORTRAN_MAX_IDENT_LEN + 1];
    size_t i;

    rc = cdd_ffi_snprintf_checked(test_file, sizeof(test_file), "%s_test.f90",
                                  mod_name);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_fortran_sanitize_ident(test_file, 0, test_prog, sizeof(test_prog));
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_open_output_file(config->output_dir, test_file, &fp);
    if (rc != CDD_C_SUCCESS)
      return rc;

    rc = cdd_fortran_write_line_fmt(fp, "!> @file %s", test_file);
    if (rc != CDD_C_SUCCESS)
      goto test_cleanup;
    rc = cdd_fortran_write_line_fmt(
        fp,
        "!> @brief Auto-generated Fortran ISO_C_BINDING C_SIZEOF ABI tests for "
        "%s.",
        mod_name);
    if (rc != CDD_C_SUCCESS)
      goto test_cleanup;
    rc = cdd_fortran_write_line_fmt(fp, "PROGRAM %s", test_prog);
    if (rc != CDD_C_SUCCESS)
      goto test_cleanup;
    rc =
        cdd_fortran_write_wrapped_line(fp, "  USE, INTRINSIC :: ISO_C_BINDING");
    if (rc != CDD_C_SUCCESS)
      goto test_cleanup;
    rc = cdd_fortran_write_line_fmt(fp, "  USE %s", mod_name);
    if (rc != CDD_C_SUCCESS)
      goto test_cleanup;
    rc = cdd_fortran_write_wrapped_line(fp, "  IMPLICIT NONE");
    if (rc != CDD_C_SUCCESS)
      goto test_cleanup;

    for (i = 0; i < ir->nodes_count; i++) {
      const cdd_ffi_ir_node_t *node = &ir->nodes[i];
      if ((node->kind == CDD_FFI_NODE_STRUCT ||
           node->kind == CDD_FFI_NODE_UNION) &&
          node->name) {
        rc = cdd_fortran_write_line_fmt(fp, "  TYPE(%s) :: v_%lu",
                                        node_fnames[i], (unsigned long)i);
        if (rc != CDD_C_SUCCESS)
          goto test_cleanup;
      }
    }

    for (i = 0; i < ir->nodes_count; i++) {
      const cdd_ffi_ir_node_t *node = &ir->nodes[i];
      if ((node->kind == CDD_FFI_NODE_STRUCT ||
           node->kind == CDD_FFI_NODE_UNION) &&
          node->name) {
        if (node->kind == CDD_FFI_NODE_UNION && node->size_bytes > 0) {
          rc = cdd_fortran_write_line_fmt(
              fp,
              "  IF (SIZE(TRANSFER(v_%lu, (/ 0_C_INT8_T /)), KIND=C_SIZE_T) "
              "/= %lu_C_SIZE_T) STOP 1",
              (unsigned long)i, (unsigned long)node->size_bytes);
          if (rc != CDD_C_SUCCESS)
            goto test_cleanup;
        } else {
          rc = cdd_fortran_write_line_fmt(
              fp,
              "  IF (SIZE(TRANSFER(v_%lu, (/ 0_C_INT8_T /)), KIND=C_SIZE_T) "
              "<= 0_C_SIZE_T) STOP 1",
              (unsigned long)i);
          if (rc != CDD_C_SUCCESS)
            goto test_cleanup;
        }
      }
    }

    rc = cdd_fortran_write_line_fmt(fp, "END PROGRAM %s", test_prog);
    if (rc != CDD_C_SUCCESS)
      goto test_cleanup;

  test_cleanup: {
    cdd_c_error_t close_rc = cdd_ffi_close_output_file(&fp);
    if (close_rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, close_rc);
    }
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  }

  return CDD_C_SUCCESS;
}

/*
 * @brief Emits Fortran 2003/2008 `ISO_C_BINDING` `.f90` module bindings,
 * `fpm.toml`, and optional `<module>_test.f90` for the given FFI IR.
 *
 * @param[in,out] ir Extracted and topologically sorted FFI IR.
 * @param[in] config Bindings generation configuration.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL args,
 * CDD_C_ERROR_MEMORY on OOM/truncation, or CDD_C_ERROR_IO on file I/O failure.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_emit_fortran(
    cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config) {
  FILE *f = NULL;
  const char *raw_lib;
  const char *raw_mod;
  char lib_stem[FORTRAN_MAX_IDENT_LEN + 1];
  char mod_name[FORTRAN_MAX_IDENT_LEN + 1];
  char mod_file[256];
  fortran_scope_t mod_scope;
  char **node_fnames = NULL;
  size_t i;
  size_t j;
  int has_union_helpers = 0;
  int has_cstr_ret_wrapper = 0;
  int has_cstr_arg_wrapper = 0;
  cdd_c_error_t rc;

  if (!ir || !config || !config->output_dir)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  memset(&mod_scope, 0, sizeof(mod_scope));

  /* Ensure struct and union ABI sizes are populated */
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
  raw_mod = config->module_name ? config->module_name : "mylib_bindings";

  rc = cdd_fortran_sanitize_ident(raw_lib, 0, lib_stem, sizeof(lib_stem));
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_fortran_sanitize_ident(raw_mod, 0, mod_name, sizeof(mod_name));
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_fortran_scope_register(&mod_scope, mod_name, sizeof(mod_name));
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  if (ir->nodes_count > 0) {
    node_fnames = (char **)C_CDD_CALLOC(ir->nodes_count, sizeof(char *));
    if (!node_fnames) {
      rc = CDD_C_ERROR_MEMORY;
      goto cleanup;
    }
    for (i = 0; i < ir->nodes_count; i++) {
      char sbuf[FORTRAN_MAX_IDENT_LEN + 1];
      rc = cdd_fortran_sanitize_ident(ir->nodes[i].name, i, sbuf, sizeof(sbuf));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_fortran_scope_register(&mod_scope, sbuf, sizeof(sbuf));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      node_fnames[i] = C_CDD_STRDUP(sbuf);
      if (!node_fnames[i]) {
        rc = CDD_C_ERROR_MEMORY;
        goto cleanup;
      }
    }
  }

  rc = cdd_ffi_snprintf_checked(mod_file, sizeof(mod_file), "%s.f90", mod_name);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_ffi_open_output_file(config->output_dir, mod_file, &f);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = cdd_fortran_write_line_fmt(f, "!> @file %s", mod_file);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_fortran_write_line_fmt(f, "!> @module %s", mod_name);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_fortran_write_line_fmt(
      f,
      "!> @brief Auto-generated Fortran 2003+ (ISO_C_BINDING) bindings for %s.",
      raw_lib);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_fortran_write_line_fmt(f, "MODULE %s", mod_name);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_fortran_write_wrapped_line(f, "  USE, INTRINSIC :: ISO_C_BINDING");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_fortran_write_wrapped_line(f, "  IMPLICIT NONE");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_ffi_write_str(f, "\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  /* 1. Macros, Enums, Structs, Unions, Typedefs */
  for (i = 0; i < ir->nodes_count; i++) {
    cdd_ffi_ir_node_t *node = &ir->nodes[i];

    if (node->kind == CDD_FFI_NODE_FUNCTION)
      continue;

    rc = cdd_ffi_emit_translated_trivia(f, node->leading_trivia,
                                        &k_fortran_comment_style);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (node->doc) {
      rc = cdd_ffi_emit_translated_doc(f, node->doc, "  ",
                                       &k_fortran_comment_style);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    if (node->kind == CDD_FFI_NODE_MACRO) {
      const char *raw_val =
          node->evaluated_value
              ? node->evaluated_value
              : (node->variants_count > 0 ? node->variants[0].value : NULL);
      if (!raw_val)
        continue;

      if (node->inferred_type == CDD_FFI_MACRO_TYPE_INT) {
        char norm[160];
        rc = cdd_fortran_normalize_int_literal(raw_val, "C_INT64_T", norm,
                                               sizeof(norm));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_line_fmt(
            f, "  INTEGER(C_INT64_T), PARAMETER :: %s = %s", node_fnames[i],
            norm);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else if (node->inferred_type == CDD_FFI_MACRO_TYPE_FLOAT) {
        char norm[160];
        rc = cdd_fortran_normalize_float_literal(raw_val, norm, sizeof(norm));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_line_fmt(
            f, "  REAL(C_DOUBLE), PARAMETER :: %s = %s", node_fnames[i], norm);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else if (node->inferred_type == CDD_FFI_MACRO_TYPE_STRING) {
        rc = cdd_fortran_write_line_fmt(
            f,
            raw_val[0] == '"' ? "  CHARACTER(LEN=*), PARAMETER :: %s = %s"
                              : "  CHARACTER(LEN=*), PARAMETER :: %s = \"%s\"",
            node_fnames[i], raw_val);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      rc = cdd_ffi_write_str(f, "\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (node->kind == CDD_FFI_NODE_ENUM) {
      if (node->variants_count == 0) {
        rc = cdd_fortran_write_line_fmt(
            f, "  INTEGER(C_INT), PARAMETER :: %s_kind = C_INT",
            node_fnames[i]);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else {
        rc = cdd_fortran_write_wrapped_line(f, "  ENUM, BIND(C)");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        for (j = 0; j < node->variants_count; j++) {
          cdd_ffi_enum_variant_t *var = &node->variants[j];
          char v_name[FORTRAN_MAX_IDENT_LEN + 1];
          char v_expr[160];
          const char *v_src;

          if (var->doc) {
            rc = cdd_ffi_emit_translated_doc(f, var->doc, "    ",
                                             &k_fortran_comment_style);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }
          rc = cdd_fortran_sanitize_ident(var->name, j, v_name, sizeof(v_name));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_fortran_scope_register(&mod_scope, v_name, sizeof(v_name));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;

          v_src = (var->number_details && var->number_details->raw_spelling)
                      ? var->number_details->raw_spelling
                      : var->value;
          if (v_src) {
            rc = cdd_fortran_normalize_int_literal(v_src, "C_INT", v_expr,
                                                   sizeof(v_expr));
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          } else {
            rc = cdd_ffi_snprintf_checked(v_expr, sizeof(v_expr), "%lu_C_INT",
                                          (unsigned long)j);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }
          rc = cdd_fortran_write_line_fmt(f, "    ENUMERATOR :: %s = %s",
                                          v_name, v_expr);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        rc = cdd_fortran_write_wrapped_line(f, "  END ENUM");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      rc = cdd_ffi_write_str(f, "\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (node->kind == CDD_FFI_NODE_STRUCT) {
      rc = cdd_fortran_write_line_fmt(f, "  TYPE, BIND(C) :: %s",
                                      node_fnames[i]);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      if (node->fields_count == 0) {
        /* Opaque C struct handle wrapper (empty BIND(C) types are illegal) */
        rc = cdd_fortran_write_wrapped_line(
            f, "    TYPE(C_PTR) :: ptr = C_NULL_PTR");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else {
        fortran_scope_t field_scope;
        memset(&field_scope, 0, sizeof(field_scope));

        for (j = 0; j < node->fields_count; j++) {
          cdd_ffi_field_t *fld = &node->fields[j];
          char f_name[FORTRAN_MAX_IDENT_LEN + 1];
          char f_spec[256];

          if (fld->doc) {
            rc = cdd_ffi_emit_translated_doc(f, fld->doc, "    ",
                                             &k_fortran_comment_style);
            if (rc != CDD_C_SUCCESS)
              goto cleanup_field_scope;
          }
          rc = cdd_fortran_sanitize_ident(fld->name, j, f_name, sizeof(f_name));
          if (rc != CDD_C_SUCCESS)
            goto cleanup_field_scope;
          rc = cdd_fortran_scope_register(&field_scope, f_name, sizeof(f_name));
          if (rc != CDD_C_SUCCESS)
            goto cleanup_field_scope;

          if (fld->type.pointer_depth > 0 ||
              fld->type.kind == CDD_FFI_KIND_OPAQUE_PTR) {
            rc = cdd_ffi_snprintf_checked(f_spec, sizeof(f_spec), "%s",
                                          "TYPE(C_PTR)");
            if (rc != CDD_C_SUCCESS)
              goto cleanup_field_scope;
          } else if (fld->type.kind == CDD_FFI_KIND_FUNCTION_PTR) {
            rc = cdd_ffi_snprintf_checked(f_spec, sizeof(f_spec), "%s",
                                          "TYPE(C_FUNPTR)");
            if (rc != CDD_C_SUCCESS)
              goto cleanup_field_scope;
          } else if (fld->type.array_size > 0 &&
                     fld->type.kind == CDD_FFI_KIND_INT8) {
            rc = cdd_ffi_snprintf_checked(f_spec, sizeof(f_spec), "%s",
                                          "CHARACTER(KIND=C_CHAR)");
            if (rc != CDD_C_SUCCESS)
              goto cleanup_field_scope;
          } else {
            int bind_ok = 0;
            rc = cdd_fortran_map_base_type(ir, node_fnames, &fld->type, f_spec,
                                           sizeof(f_spec), NULL, 0, &bind_ok);
            if (rc != CDD_C_SUCCESS)
              goto cleanup_field_scope;
          }

          if (fld->type.array_size > 0) {
            rc = cdd_fortran_write_line_fmt(f, "    %s, DIMENSION(%ld) :: %s",
                                            f_spec, fld->type.array_size,
                                            f_name);
            if (rc != CDD_C_SUCCESS)
              goto cleanup_field_scope;
          } else {
            rc = cdd_fortran_write_line_fmt(f, "    %s :: %s", f_spec, f_name);
            if (rc != CDD_C_SUCCESS)
              goto cleanup_field_scope;
          }
        }
      cleanup_field_scope: {
        rc = cdd_c_keep_err(rc, cdd_fortran_scope_free(&field_scope));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      }

      rc = cdd_fortran_write_line_fmt(f, "  END TYPE %s", node_fnames[i]);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(f, "\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (node->kind == CDD_FFI_NODE_UNION) {
      size_t u_bytes = node->size_bytes > 0 ? node->size_bytes : 8;
      if (node->fields_count > 0)
        has_union_helpers = 1;

      rc = cdd_fortran_write_line_fmt(f, "  TYPE, BIND(C) :: %s",
                                      node_fnames[i]);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_fortran_write_line_fmt(f, "    INTEGER(C_INT8_T) :: data(%lu)",
                                      (unsigned long)u_bytes);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_fortran_write_line_fmt(f, "  END TYPE %s", node_fnames[i]);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(f, "\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else {
      /* CDD_FFI_NODE_TYPEDEF */
      if (node->return_or_base_type.kind == CDD_FFI_KIND_FUNCTION_PTR &&
          node->return_or_base_type.fn_return_type &&
          !node->return_or_base_type.fn_is_variadic) {
        char cb_iface[FORTRAN_MAX_IDENT_LEN + 1];
        char raw_iface[128];
        rc = cdd_ffi_snprintf_checked(raw_iface, sizeof(raw_iface), "%s_cb",
                                      node_fnames[i]);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_sanitize_ident(raw_iface, i, cb_iface,
                                        sizeof(cb_iface));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_scope_register(&mod_scope, cb_iface, sizeof(cb_iface));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = fortran_emit_callback_abstract_iface(f, ir, node_fnames, cb_iface,
                                                  &node->return_or_base_type);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else {
        rc = cdd_fortran_write_line_fmt(f, "  ! Typedef alias: %s",
                                        node_fnames[i]);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }
  }

  /* 2. ABSTRACT INTERFACE blocks for typed callback fields/parameters */
  for (i = 0; i < ir->nodes_count; i++) {
    cdd_ffi_ir_node_t *node = &ir->nodes[i];
    if (node->kind == CDD_FFI_NODE_STRUCT ||
        node->kind == CDD_FFI_NODE_FUNCTION) {
      for (j = 0; j < node->fields_count; j++) {
        cdd_ffi_field_t *fld = &node->fields[j];
        if (fld->type.kind == CDD_FFI_KIND_FUNCTION_PTR &&
            fld->type.fn_return_type && !fld->type.fn_is_variadic) {
          char raw_cb[128];
          char cb_iface[FORTRAN_MAX_IDENT_LEN + 1];
          rc = cdd_ffi_snprintf_checked(raw_cb, sizeof(raw_cb), "%s_%s_cb",
                                        node_fnames[i],
                                        fld->name ? fld->name : "fn");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc =
              cdd_fortran_sanitize_ident(raw_cb, j, cb_iface, sizeof(cb_iface));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_fortran_scope_register(&mod_scope, cb_iface,
                                          sizeof(cb_iface));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = fortran_emit_callback_abstract_iface(f, ir, node_fnames,
                                                    cb_iface, &fld->type);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
    }
  }

  /* 3. BIND(C) INTERFACE block for exported C functions */
  rc = cdd_fortran_write_wrapped_line(f, "  INTERFACE");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  for (i = 0; i < ir->nodes_count; i++) {
    cdd_ffi_ir_node_t *node = &ir->nodes[i];
    fortran_scope_t arg_scope;
    char fn_reg[FORTRAN_MAX_IDENT_LEN + 1];
    char (*arg_names)[FORTRAN_MAX_IDENT_LEN + 1] = NULL;
    char imports[1024];
    char sig_line[2048];
    char next_sig[2048];
    char ret_spec[256];
    int is_void;
    int fn_has_cstr_arg = 0;
    int fn_has_cstr_ret = 0;

    if (node->kind != CDD_FFI_NODE_FUNCTION)
      continue;

    rc = cdd_ffi_emit_translated_trivia(f, node->leading_trivia,
                                        &k_fortran_comment_style);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (node->doc) {
      rc = cdd_ffi_emit_translated_doc(f, node->doc, "    ",
                                       &k_fortran_comment_style);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    if (node->is_variadic) {
      rc = cdd_fortran_write_line_fmt(f,
                                      "    ! Skipped variadic C function (not "
                                      "ISO_C_BINDING compatible): %s",
                                      node->name ? node->name : "anon");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      continue;
    }

    memset(&arg_scope, 0, sizeof(arg_scope));
    imports[0] = '\0';
    ret_spec[0] = '\0';

    rc = cdd_ffi_snprintf_checked(fn_reg, sizeof(fn_reg), "%s", node_fnames[i]);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_fn_arg;
    rc = cdd_fortran_scope_register(&arg_scope, fn_reg, sizeof(fn_reg));
    if (rc != CDD_C_SUCCESS)
      goto cleanup_fn_arg;

    if (node->fields_count > 0) {
      arg_names = (char (*)[FORTRAN_MAX_IDENT_LEN + 1])
          C_CDD_CALLOC(node->fields_count, sizeof(*arg_names));
      if (!arg_names) {
        rc = CDD_C_ERROR_MEMORY;
        goto cleanup_fn_arg;
      }
    }

    for (j = 0; j < node->fields_count; j++) {
      int is_cs = 0;
      rc = cdd_fortran_sanitize_ident(node->fields[j].name, j, arg_names[j],
                                      sizeof(arg_names[j]));
      if (rc != CDD_C_SUCCESS)
        goto cleanup_fn_arg;
      rc = cdd_fortran_scope_register(&arg_scope, arg_names[j],
                                      sizeof(arg_names[j]));
      if (rc != CDD_C_SUCCESS)
        goto cleanup_fn_arg;
      rc = cdd_fortran_is_const_cstr_param(&node->fields[j], &is_cs);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_fn_arg;
      if (is_cs)
        fn_has_cstr_arg = 1;
    }

    rc = cdd_fortran_is_cstr_return(&node->return_or_base_type,
                                    &fn_has_cstr_ret);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_fn_arg;
    if (fn_has_cstr_arg)
      has_cstr_arg_wrapper = 1;
    if (fn_has_cstr_ret)
      has_cstr_ret_wrapper = 1;

    is_void = (node->return_or_base_type.kind == CDD_FFI_KIND_VOID &&
               node->return_or_base_type.pointer_depth == 0);

    rc = cdd_ffi_snprintf_checked(sig_line, sizeof(sig_line), "    %s %s(",
                                  is_void ? "SUBROUTINE" : "FUNCTION",
                                  node_fnames[i]);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_fn_arg;
    for (j = 0; j < node->fields_count; j++) {
      rc = cdd_ffi_snprintf_checked(next_sig, sizeof(next_sig), "%s%s%s",
                                    sig_line, arg_names[j],
                                    (j + 1 < node->fields_count) ? ", " : "");
      if (rc != CDD_C_SUCCESS)
        goto cleanup_fn_arg;
      rc = cdd_ffi_snprintf_checked(sig_line, sizeof(sig_line), "%s", next_sig);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_fn_arg;
    }
    rc = cdd_ffi_snprintf_checked(next_sig, sizeof(next_sig),
                                  "%s) BIND(C, NAME=\"%s\")%s", sig_line,
                                  node->name ? node->name : node_fnames[i],
                                  is_void ? "" : " RESULT(cdd_ret_)");
    if (rc != CDD_C_SUCCESS)
      goto cleanup_fn_arg;
    rc = cdd_fortran_write_wrapped_line(f, next_sig);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_fn_arg;

    /* Pre-scan declarations to build selective IMPORT :: list */
    for (j = 0; j < node->fields_count; j++) {
      char dummy_decl[512];
      rc = cdd_fortran_format_param_decl(
          ir, node_fnames, &node->fields[j], arg_names[j], dummy_decl,
          sizeof(dummy_decl), imports, sizeof(imports));
      if (rc != CDD_C_SUCCESS)
        goto cleanup_fn_arg;
    }
    if (!is_void) {
      rc = cdd_fortran_format_return_spec(
          ir, node_fnames, &node->return_or_base_type, ret_spec,
          sizeof(ret_spec), imports, sizeof(imports));
      if (rc != CDD_C_SUCCESS)
        goto cleanup_fn_arg;
    }
    if (imports[0] != '\0') {
      rc = cdd_fortran_write_line_fmt(f, "      IMPORT :: %s", imports);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_fn_arg;
    }
    rc = cdd_fortran_write_wrapped_line(f, "      IMPLICIT NONE");
    if (rc != CDD_C_SUCCESS)
      goto cleanup_fn_arg;
    for (j = 0; j < node->fields_count; j++) {
      char decl_line[512];
      rc = cdd_fortran_format_param_decl(
          ir, node_fnames, &node->fields[j], arg_names[j], decl_line,
          sizeof(decl_line), imports, sizeof(imports));
      if (rc != CDD_C_SUCCESS)
        goto cleanup_fn_arg;
      rc = cdd_fortran_write_wrapped_line(f, decl_line);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_fn_arg;
    }
    if (!is_void) {
      rc = cdd_fortran_write_line_fmt(f, "      %s :: cdd_ret_", ret_spec);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_fn_arg;
    }
    rc = cdd_fortran_write_line_fmt(f, "    END %s %s",
                                    is_void ? "SUBROUTINE" : "FUNCTION",
                                    node_fnames[i]);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_fn_arg;
    rc = cdd_ffi_write_str(f, "\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup_fn_arg;

  cleanup_fn_arg:
    C_CDD_FREE(arg_names);
    {
      rc = cdd_c_keep_err(rc, cdd_fortran_scope_free(&arg_scope));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

  rc = cdd_fortran_write_wrapped_line(f, "  END INTERFACE");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_ffi_write_str(f, "\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  /* 4. CONTAINS section: Union TRANSFER accessors & Fortran string wrappers */
  if (has_union_helpers || has_cstr_ret_wrapper || has_cstr_arg_wrapper) {
    rc = cdd_fortran_write_wrapped_line(f, "CONTAINS");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_ffi_write_str(f, "\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    if (has_cstr_ret_wrapper) {
      rc = cdd_ffi_write_str(
          f, "  !> @brief Marshals a NUL-terminated C string pointer into an "
             "allocatable Fortran CHARACTER.\n"
             "  !> @param[in] cstr_ptr C string pointer.\n"
             "  !> @return Allocatable Fortran string copy.\n"
             "  FUNCTION cdd_c_ptr_to_f_string(cstr_ptr) RESULT(cdd_ret_)\n"
             "    TYPE(C_PTR), VALUE :: cstr_ptr\n"
             "    CHARACTER(LEN=:), ALLOCATABLE :: cdd_ret_\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      rc = cdd_ffi_write_str(
          f, "    INTERFACE\n"
             "      !> @brief C standard library strlen binding.\n"
             "      !> @param[in] s NUL-terminated C string pointer.\n"
             "      !> @return Byte length excluding NUL.\n"
             "      FUNCTION cdd_f_c_strlen(s) BIND(C, NAME=\"strlen\") "
             "RESULT(n)\n"
             "        IMPORT :: C_PTR, C_SIZE_T\n"
             "        IMPLICIT NONE\n"
             "        TYPE(C_PTR), VALUE :: s\n"
             "        INTEGER(C_SIZE_T) :: n\n"
             "      END FUNCTION cdd_f_c_strlen\n"
             "    END INTERFACE\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      rc = cdd_ffi_write_str(
          f, "    CHARACTER(KIND=C_CHAR), POINTER :: ch_arr(:)\n"
             "    INTEGER(C_SIZE_T) :: slen, idx\n"
             "    IF (.NOT. C_ASSOCIATED(cstr_ptr)) THEN\n"
             "      cdd_ret_ = \"\"\n"
             "      RETURN\n"
             "    END IF\n"
             "    slen = cdd_f_c_strlen(cstr_ptr)\n"
             "    CALL C_F_POINTER(cstr_ptr, ch_arr, [slen])\n"
             "    ALLOCATE(CHARACTER(LEN=slen) :: cdd_ret_)\n"
             "    DO idx = 1_C_SIZE_T, slen\n"
             "      cdd_ret_(idx:idx) = ch_arr(idx)\n"
             "    END DO\n"
             "  END FUNCTION cdd_c_ptr_to_f_string\n\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    /* Union TRANSFER getter/setter procedures */
    for (i = 0; i < ir->nodes_count; i++) {
      cdd_ffi_ir_node_t *node = &ir->nodes[i];
      if (node->kind != CDD_FFI_NODE_UNION)
        continue;
      for (j = 0; j < node->fields_count; j++) {
        cdd_ffi_field_t *fld = &node->fields[j];
        char f_name[FORTRAN_MAX_IDENT_LEN + 1];
        char raw_get[160];
        char raw_set[160];
        char get_name[FORTRAN_MAX_IDENT_LEN + 1];
        char set_name[FORTRAN_MAX_IDENT_LEN + 1];
        char f_spec[256];
        int bind_ok = 1;

        if (fld->type.array_size > 0)
          continue;

        rc = cdd_fortran_sanitize_ident(fld->name, j, f_name, sizeof(f_name));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        if (fld->type.pointer_depth > 0 ||
            fld->type.kind == CDD_FFI_KIND_OPAQUE_PTR) {
          rc = cdd_ffi_snprintf_checked(f_spec, sizeof(f_spec), "%s",
                                        "TYPE(C_PTR)");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else if (fld->type.kind == CDD_FFI_KIND_FUNCTION_PTR) {
          rc = cdd_ffi_snprintf_checked(f_spec, sizeof(f_spec), "%s",
                                        "TYPE(C_FUNPTR)");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else {
          rc = cdd_fortran_map_base_type(ir, node_fnames, &fld->type, f_spec,
                                         sizeof(f_spec), NULL, 0, &bind_ok);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (!bind_ok)
            continue;
        }

        rc = cdd_ffi_snprintf_checked(raw_get, sizeof(raw_get), "%s_get_%s",
                                      node_fnames[i], f_name);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_sanitize_ident(raw_get, j, get_name, sizeof(get_name));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_scope_register(&mod_scope, get_name, sizeof(get_name));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        rc = cdd_ffi_snprintf_checked(raw_set, sizeof(raw_set), "%s_set_%s",
                                      node_fnames[i], f_name);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_sanitize_ident(raw_set, j, set_name, sizeof(set_name));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_scope_register(&mod_scope, set_name, sizeof(set_name));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        rc = cdd_fortran_write_line_fmt(
            f,
            "  !> @brief Extracts union variant %s from %s.\n"
            "  !> @param[in] u_val Union instance.\n"
            "  !> @return Extracted variant value.",
            f_name, node_fnames[i]);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_line_fmt(
            f, "  FUNCTION %s(u_val) RESULT(cdd_ret_)", get_name);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_line_fmt(f, "    TYPE(%s), INTENT(IN) :: u_val",
                                        node_fnames[i]);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_line_fmt(f, "    %s :: cdd_ret_", f_spec);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_wrapped_line(
            f, "    cdd_ret_ = TRANSFER(u_val%data, cdd_ret_)");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_line_fmt(f, "  END FUNCTION %s\n", get_name);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        rc = cdd_fortran_write_line_fmt(
            f,
            "  !> @brief Stores union variant %s into %s.\n"
            "  !> @param[inout] u_val Union instance.\n"
            "  !> @param[in] f_val Variant value to store.",
            f_name, node_fnames[i]);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_line_fmt(f, "  SUBROUTINE %s(u_val, f_val)",
                                        set_name);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_line_fmt(
            f, "    TYPE(%s), INTENT(INOUT) :: u_val", node_fnames[i]);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_line_fmt(f, "    %s, INTENT(IN) :: f_val",
                                        f_spec);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_wrapped_line(f,
                                            "    INTEGER(C_SIZE_T) :: n_copy");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_wrapped_line(
            f, "    INTEGER(C_INT8_T), ALLOCATABLE :: raw_bytes(:)");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_wrapped_line(
            f, "    raw_bytes = TRANSFER(f_val, (/ 0_C_INT8_T /))");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_wrapped_line(
            f, "    n_copy = MIN(SIZE(u_val%data, KIND=C_SIZE_T), "
               "SIZE(raw_bytes, KIND=C_SIZE_T))");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_wrapped_line(
            f, "    u_val%data(1:n_copy) = raw_bytes(1:n_copy)");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_fortran_write_line_fmt(f, "  END SUBROUTINE %s\n", set_name);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }

    /* Native CHARACTER(LEN=*) string convenience wrappers */
    for (i = 0; i < ir->nodes_count; i++) {
      cdd_ffi_ir_node_t *node = &ir->nodes[i];
      int fn_cstr_arg = 0;
      int fn_cstr_ret = 0;
      int is_void;
      char raw_wrap[160];
      char wrap_name[FORTRAN_MAX_IDENT_LEN + 1];
      char wrap_reg[FORTRAN_MAX_IDENT_LEN + 1];
      fortran_scope_t arg_scope;
      char (*arg_names)[FORTRAN_MAX_IDENT_LEN + 1] = NULL;
      char hdr[2048];
      char next_hdr[2048];
      char call_args[2048];

      memset(&arg_scope, 0, sizeof(arg_scope));

      if (node->kind != CDD_FFI_NODE_FUNCTION || node->is_variadic)
        continue;

      for (j = 0; j < node->fields_count; j++) {
        int cs = 0;
        rc = cdd_fortran_is_const_cstr_param(&node->fields[j], &cs);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
        if (cs)
          fn_cstr_arg = 1;
      }
      rc = cdd_fortran_is_cstr_return(&node->return_or_base_type, &fn_cstr_ret);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_wrap_arg;
      if (!fn_cstr_arg && !fn_cstr_ret)
        continue;

      rc = cdd_ffi_snprintf_checked(raw_wrap, sizeof(raw_wrap), "%s_str",
                                    node_fnames[i]);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_wrap_arg;
      rc =
          cdd_fortran_sanitize_ident(raw_wrap, i, wrap_name, sizeof(wrap_name));
      if (rc != CDD_C_SUCCESS)
        goto cleanup_wrap_arg;
      rc = cdd_fortran_scope_register(&mod_scope, wrap_name, sizeof(wrap_name));
      if (rc != CDD_C_SUCCESS)
        goto cleanup_wrap_arg;

      rc =
          cdd_ffi_snprintf_checked(wrap_reg, sizeof(wrap_reg), "%s", wrap_name);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_wrap_arg;
      rc = cdd_fortran_scope_register(&arg_scope, wrap_reg, sizeof(wrap_reg));
      if (rc != CDD_C_SUCCESS)
        goto cleanup_wrap_arg;

      if (node->fields_count > 0) {
        arg_names = (char (*)[FORTRAN_MAX_IDENT_LEN + 1])
            C_CDD_CALLOC(node->fields_count, sizeof(*arg_names));
        if (!arg_names) {
          rc = CDD_C_ERROR_MEMORY;
          goto cleanup_wrap_arg;
        }
      }
      for (j = 0; j < node->fields_count; j++) {
        rc = cdd_fortran_sanitize_ident(node->fields[j].name, j, arg_names[j],
                                        sizeof(arg_names[j]));
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
        rc = cdd_fortran_scope_register(&arg_scope, arg_names[j],
                                        sizeof(arg_names[j]));
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
      }

      is_void = (node->return_or_base_type.kind == CDD_FFI_KIND_VOID &&
                 node->return_or_base_type.pointer_depth == 0);

      rc = cdd_fortran_write_line_fmt(
          f, "  !> @brief Fortran CHARACTER convenience wrapper for %s.",
          node->name ? node->name : node_fnames[i]);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_wrap_arg;
      for (j = 0; j < node->fields_count; j++) {
        const char *p_dir = "in";
        if (node->fields[j].intent == CDD_FFI_INTENT_OUT)
          p_dir = "out";
        else if (node->fields[j].intent == CDD_FFI_INTENT_INOUT)
          p_dir = "inout";
        rc = cdd_fortran_write_line_fmt(f, "  !> @param[%s] %s Argument %lu.",
                                        p_dir, arg_names[j],
                                        (unsigned long)(j + 1));
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
      }
      if (!is_void) {
        rc = cdd_fortran_write_wrapped_line(
            f, "  !> @return Wrapped C call result.");
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
      }

      rc = cdd_ffi_snprintf_checked(hdr, sizeof(hdr), "  %s %s(",
                                    is_void ? "SUBROUTINE" : "FUNCTION",
                                    wrap_name);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_wrap_arg;
      call_args[0] = '\0';
      for (j = 0; j < node->fields_count; j++) {
        int cs = 0;
        char next_call[2048];
        rc = cdd_fortran_is_const_cstr_param(&node->fields[j], &cs);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
        rc = cdd_ffi_snprintf_checked(next_hdr, sizeof(next_hdr), "%s%s%s", hdr,
                                      arg_names[j],
                                      (j + 1 < node->fields_count) ? ", " : "");
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
        rc = cdd_ffi_snprintf_checked(hdr, sizeof(hdr), "%s", next_hdr);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
        rc = cdd_ffi_snprintf_checked(
            next_call, sizeof(next_call),
            cs ? "%sTRIM(%s) // C_NULL_CHAR%s" : "%s%s%s", call_args,
            arg_names[j], (j + 1 < node->fields_count) ? ", " : "");
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
        rc = cdd_ffi_snprintf_checked(call_args, sizeof(call_args), "%s",
                                      next_call);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
      }
      rc = cdd_ffi_snprintf_checked(next_hdr, sizeof(next_hdr), "%s)%s", hdr,
                                    is_void ? "" : " RESULT(cdd_ret_)");
      if (rc != CDD_C_SUCCESS)
        goto cleanup_wrap_arg;
      rc = cdd_fortran_write_wrapped_line(f, next_hdr);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_wrap_arg;

      for (j = 0; j < node->fields_count; j++) {
        int cs = 0;
        rc = cdd_fortran_is_const_cstr_param(&node->fields[j], &cs);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
        if (cs) {
          rc = cdd_fortran_write_line_fmt(
              f, "    CHARACTER(LEN=*), INTENT(IN) :: %s", arg_names[j]);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_wrap_arg;
        } else {
          char decl_line[512];
          char dummy_imp[128];
          dummy_imp[0] = '\0';
          rc = cdd_fortran_format_param_decl(
              ir, node_fnames, &node->fields[j], arg_names[j], decl_line,
              sizeof(decl_line), dummy_imp, sizeof(dummy_imp));
          if (rc != CDD_C_SUCCESS)
            goto cleanup_wrap_arg;
          rc = cdd_fortran_write_wrapped_line(f, decl_line + 2);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_wrap_arg;
        }
      }

      if (is_void) {
        rc = cdd_fortran_write_line_fmt(f, "    CALL %s(%s)", node_fnames[i],
                                        call_args);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
      } else if (fn_cstr_ret) {
        rc = cdd_fortran_write_wrapped_line(
            f, "    CHARACTER(LEN=:), ALLOCATABLE :: cdd_ret_");
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
        rc = cdd_fortran_write_line_fmt(
            f, "    cdd_ret_ = cdd_c_ptr_to_f_string(%s(%s))", node_fnames[i],
            call_args);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
      } else {
        char ret_spec[256];
        rc = cdd_fortran_format_return_spec(
            ir, node_fnames, &node->return_or_base_type, ret_spec,
            sizeof(ret_spec), NULL, 0);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
        rc = cdd_fortran_write_line_fmt(f, "    %s :: cdd_ret_", ret_spec);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
        rc = cdd_fortran_write_line_fmt(f, "    cdd_ret_ = %s(%s)",
                                        node_fnames[i], call_args);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_wrap_arg;
      }
      rc = cdd_fortran_write_line_fmt(
          f, "  END %s %s\n", is_void ? "SUBROUTINE" : "FUNCTION", wrap_name);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_wrap_arg;

    cleanup_wrap_arg:
      C_CDD_FREE(arg_names);
      rc = cdd_c_keep_err(rc, cdd_fortran_scope_free(&arg_scope));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

  rc = cdd_fortran_write_line_fmt(f, "END MODULE %s", mod_name);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = cdd_ffi_close_output_file(&f);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = emit_fortran_fpm_and_tests(ir, config, lib_stem, mod_name, node_fnames);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

cleanup:
  if (node_fnames) {
    for (i = 0; i < ir->nodes_count; i++) {
      C_CDD_FREE(node_fnames[i]);
    }
    C_CDD_FREE(node_fnames);
  }
  if (f) {
    return cdd_c_keep_err(cdd_c_keep_err(rc, cdd_ffi_close_output_file(&f)),
                          cdd_fortran_scope_free(&mod_scope));
  }
  return cdd_c_keep_err(rc, cdd_fortran_scope_free(&mod_scope));
}
