/**
 * @file cdd_ffi_emit_ocaml.c
 * @brief Production OCaml (`Ctypes`, `.mli`, `dune`, and C89 stubs) FFI binding
 * emitter implementation.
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

/** @brief Standard OCaml block comment style `(* ... *)`. */
static const cdd_ffi_comment_style_t k_ocaml_comment_style = {
    NULL, "(* ", " *)", "(*", "( *", "*)", "* )", 0};

/**
 * @brief Emits the `<lib>.ml` implementation file and `<lib>.mli` signature
 * file simultaneously to guarantee 100% signature synchronization.
 *
 * @param[in] ir Topologically sorted FFI IR.
 * @param[in] config Generation configuration.
 * @param[in] lib_stem Sanitized lowercase library stem.
 * @return CDD_C_SUCCESS on success, or error code on I/O or formatting failure.
 */
static NO_DISCARD cdd_c_error_t emit_ocaml_ml_and_mli(
    cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config,
    const char *lib_stem) {
  char ml_file[256];
  char mli_file[256];
  FILE *fml = NULL;
  FILE *fmli = NULL;
  char upper_stem[OCAML_MAX_FILE_STEM + 16];
  size_t i;
  size_t j;
  int has_builtin_err_struct = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  for (i = 0; lib_stem[i] != '\0'; i++) {
    upper_stem[i] = (char)toupper((unsigned char)lib_stem[i]);
  }
  upper_stem[i] = '\0';

  rc = cdd_ffi_snprintf_checked(ml_file, sizeof(ml_file), "%s.ml", lib_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_ffi_snprintf_checked(mli_file, sizeof(mli_file), "%s.mli", lib_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_ffi_open_output_file(config->output_dir, ml_file, &fml);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_ffi_open_output_file(config->output_dir, mli_file, &fmli);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fml));
  }

  rc = cdd_ffi_write_fmt(
      fml,
      "(** Auto-generated OCaml Ctypes bindings for %s. *)\n\n"
      "open! Ctypes\n"
      "open! Foreign\n\n"
      "(** Opens the shared foreign library handle.\n"
      "    @param () Unit trigger.\n"
      "    @return Loaded dynamic library handle. *)\n"
      "let _open_lib () =\n"
      "  let env_path k =\n"
      "    match Sys.getenv_opt k with\n"
      "    | Some p when String.length p > 0 -> [ p ]\n"
      "    | _ -> []\n"
      "  in\n"
      "  let candidates =\n"
      "    env_path \"%s_LIB_PATH\" @ env_path \"OCAML_ORM_LIB_PATH\" @ [\n",
      lib_stem, upper_stem);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = cdd_ffi_write_fmt(fml,
                         "      \"lib%s.so\";\n"
                         "      \"lib%s.dylib\";\n"
                         "      \"%s.dll\";\n"
                         "      \"lib%s.dll\";\n"
                         "    ]\n"
                         "  in\n",
                         lib_stem, lib_stem, lib_stem, lib_stem);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = cdd_ffi_write_str(
      fml, "  let rec try_load = function\n"
           "    | [] -> Dl.dlopen ?filename:None ~flags:[Dl.RTLD_NOW; "
           "Dl.RTLD_GLOBAL]\n"
           "    | filename :: rest ->\n"
           "        (try Dl.dlopen ~filename ~flags:[Dl.RTLD_NOW]\n"
           "         with Dl.DL_error _ -> try_load rest)\n"
           "  in\n"
           "  try_load candidates\n\n"
           "(** Cached foreign library handle. *)\n"
           "let _lib = _open_lib ()\n\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = cdd_ffi_write_fmt(
      fmli,
      "(** Auto-generated OCaml Ctypes interface for %s *)\n\n"
      "open! Ctypes\n\n"
      "(** Opens the shared foreign library handle.\n"
      "    @param () Unit trigger.\n"
      "    @return Loaded dynamic library handle. *)\n"
      "val _open_lib : unit -> Dl.library\n\n",
      lib_stem);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  for (i = 0; i < ir->nodes_count; i++) {
    if (ir->nodes[i].name &&
        strcmp(ir->nodes[i].name, "cdd_ffi_error_t") == 0 &&
        ir->nodes[i].kind == CDD_FFI_NODE_STRUCT) {
      has_builtin_err_struct = 1;
      break;
    }
  }

  if (!has_builtin_err_struct) {
    rc = cdd_ffi_write_str(
        fml, "(** Built-in FFI error struct tag. *)\n"
             "type cdd_ffi_error_t\n\n"
             "(** Ctypes descriptor for cdd_ffi_error_t. *)\n"
             "let cdd_ffi_error_t : cdd_ffi_error_t structure typ = "
             "structure \"cdd_ffi_error_t\"\n\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_ffi_write_str(
        fml, "(** Error status code field. *)\n"
             "let cdd_ffi_error_t_code = field cdd_ffi_error_t \"code\" int\n\n"
             "(** Optional error message field. *)\n"
             "let cdd_ffi_error_t_message = field cdd_ffi_error_t \"message\" "
             "string_opt\n\n"
             "(** Seals the cdd_ffi_error_t struct layout. *)\n"
             "let () = seal cdd_ffi_error_t\n\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    rc = cdd_ffi_write_str(
        fmli, "(** Built-in FFI error struct tag. *)\n"
              "type cdd_ffi_error_t\n\n"
              "(** Ctypes descriptor for cdd_ffi_error_t. *)\n"
              "val cdd_ffi_error_t : cdd_ffi_error_t structure typ\n\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_ffi_write_str(
        fmli,
        "(** Error status code field. *)\n"
        "val cdd_ffi_error_t_code : (int, cdd_ffi_error_t structure) field\n\n"
        "(** Optional error message field. *)\n"
        "val cdd_ffi_error_t_message : "
        "(string option, cdd_ffi_error_t structure) field\n\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  /* Emit nodes in IR topological order (macros, enums, structs, unions,
   * typedefs, functions) */
  for (i = 0; i < ir->nodes_count; i++) {
    cdd_ffi_ir_node_t *node = &ir->nodes[i];
    char doc_sum[512];

    rc = cdd_ffi_emit_translated_trivia(fml, node->leading_trivia,
                                        &k_ocaml_comment_style);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    rc = cdd_ocaml_clean_odoc_summary(node->doc, "Foreign C declaration.",
                                      doc_sum, sizeof(doc_sum));
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    if (node->kind == CDD_FFI_NODE_MACRO) {
      char m_lid[128];
      const char *raw_val;

      raw_val =
          node->evaluated_value
              ? node->evaluated_value
              : (node->variants_count > 0 ? node->variants[0].value : NULL);
      if (!raw_val)
        continue;

      rc = cdd_ocaml_sanitize_lid(node->name, m_lid, sizeof(m_lid));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      if (node->inferred_type == CDD_FFI_MACRO_TYPE_INT) {
        char norm[128];
        rc = cdd_ocaml_normalize_int_literal(raw_val, norm, sizeof(norm));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(fml, "(** %s *)\nlet %s = %s\n\n", doc_sum,
                               m_lid, norm);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(fmli, "(** %s *)\nval %s : int\n\n", doc_sum,
                               m_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else if (node->inferred_type == CDD_FFI_MACRO_TYPE_FLOAT) {
        char norm[128];
        rc = cdd_ocaml_normalize_float_literal(raw_val, norm, sizeof(norm));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(fml, "(** %s *)\nlet %s = %s\n\n", doc_sum,
                               m_lid, norm);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(fmli, "(** %s *)\nval %s : float\n\n", doc_sum,
                               m_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else if (node->inferred_type == CDD_FFI_MACRO_TYPE_STRING) {
        if (raw_val[0] == '"') {
          rc = cdd_ffi_write_fmt(fml, "(** %s *)\nlet %s = %s\n\n", doc_sum,
                                 m_lid, raw_val);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else {
          rc = cdd_ffi_write_fmt(fml, "(** %s *)\nlet %s = \"%s\"\n\n", doc_sum,
                                 m_lid, raw_val);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        rc = cdd_ffi_write_fmt(fmli, "(** %s *)\nval %s : string\n\n", doc_sum,
                               m_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    } else if (node->kind == CDD_FFI_NODE_ENUM) {
      char e_uid[128];
      char e_lid[128];

      rc = cdd_ocaml_sanitize_uid(node->name, e_uid, sizeof(e_uid));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ocaml_sanitize_lid(node->name, e_lid, sizeof(e_lid));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      rc = cdd_ffi_write_fmt(fml, "(** %s *)\nmodule %s = struct\n", doc_sum,
                             e_uid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fmli, "(** %s *)\nmodule %s : sig\n", doc_sum,
                             e_uid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      for (j = 0; j < node->variants_count; j++) {
        cdd_ffi_enum_variant_t *var = &node->variants[j];
        char v_lid[128];
        char v_norm[128];
        char v_doc[256];
        const char *v_src;

        rc = cdd_ocaml_clean_odoc_summary(var->doc, "Enumerator constant.",
                                          v_doc, sizeof(v_doc));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ocaml_sanitize_lid(var->name, v_lid, sizeof(v_lid));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        v_src = (var->number_details && var->number_details->raw_spelling)
                    ? var->number_details->raw_spelling
                    : var->value;
        if (var->raw_spelling && var->raw_spelling[0] == 'E' &&
            isupper((unsigned char)var->raw_spelling[1])) {
          rc = cdd_ffi_write_fmt(
              fml,
              "%s  (** Host compile-time constant probe for %s.\n"
              "      @param () Unit argument.\n"
              "      @return Host C enumerator value. *)\n"
              "  external %s_const : unit -> int = \"cdd_ocaml_const_%s\"\n\n"
              "  (** %s *)\n  let %s = %s_const ()\n",
              j > 0 ? "\n" : "", v_lid, v_lid, v_lid, v_doc, v_lid, v_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(
              fmli,
              "%s  (** Host compile-time constant probe for %s.\n"
              "      @param () Unit argument.\n"
              "      @return Host C enumerator value. *)\n"
              "  val %s_const : unit -> int\n\n"
              "  (** %s *)\n  val %s : int\n",
              j > 0 ? "\n" : "", v_lid, v_lid, v_doc, v_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else {
          if (v_src) {
            rc = cdd_ocaml_normalize_int_literal(v_src, v_norm, sizeof(v_norm));
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          } else {
            rc = cdd_ffi_snprintf_checked(v_norm, sizeof(v_norm), "%lu",
                                          (unsigned long)j);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }

          rc = cdd_ffi_write_fmt(fml, "%s  (** %s *)\n  let %s = %s\n",
                                 j > 0 ? "\n" : "", v_doc, v_lid, v_norm);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(fmli, "%s  (** %s *)\n  val %s : int\n",
                                 j > 0 ? "\n" : "", v_doc, v_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }

      rc = cdd_ffi_write_str(fml,
                             "\n  (** Polymorphic variant representation. *)\n"
                             "  type t = [\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(fmli,
                             "\n  (** Polymorphic variant representation. *)\n"
                             "  type t = [\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      for (j = 0; j < node->variants_count; j++) {
        char v_uid[128];
        char v_tag[160];
        size_t ck;
        int collides = 0;
        rc = cdd_ocaml_sanitize_uid(node->variants[j].name, v_uid,
                                    sizeof(v_uid));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        for (ck = 0; ck < node->variants_count; ck++) {
          if (ck != j) {
            char other_uid[128];
            rc = cdd_ocaml_sanitize_uid(node->variants[ck].name, other_uid,
                                        sizeof(other_uid));
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (strcmp(v_uid, other_uid) == 0) {
              collides = 1;
              break;
            }
          }
        }
        rc = collides
                 ? cdd_ffi_snprintf_checked(v_tag, sizeof(v_tag), "%s_%lu",
                                            v_uid, (unsigned long)j)
                 : cdd_ffi_snprintf_checked(v_tag, sizeof(v_tag), "%s", v_uid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(fml, "    | `%s  (** Enumerator tag. *)\n",
                               v_tag);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(fmli, "    | `%s  (** Enumerator tag. *)\n",
                               v_tag);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      rc = cdd_ffi_write_str(
          fml,
          "    | `Unknown of int  (** Unrecognized integer code. *)\n  ]\n\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(
          fmli,
          "    | `Unknown of int  (** Unrecognized integer code. *)\n  ]\n\n"
          "  (** Converts integer code to variant.\n"
          "      @param v Integer code.\n"
          "      @return Decoded variant tag. *)\n"
          "  val of_int : int -> t\n\n"
          "  (** Converts variant tag to integer code.\n"
          "      @param x Variant tag.\n"
          "      @return Encoded integer code. *)\n"
          "  val to_int : t -> int\n\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(
          fmli,
          "  (** Folds an enum return status and output value into a "
          "[result].\n"
          "      @param code Returned enum status ([0] denotes success).\n"
          "      @param ok_val Output value when [code] is [0].\n"
          "      @return [Ok ok_val] when [to_int code = 0], otherwise [Error "
          "code]. *)\n"
          "  val to_result : t -> 'a -> ('a, t) result\n\n"
          "  (** Ctypes view for enum values. *)\n"
          "  val t_view : t typ\n"
          "end\n\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      rc = cdd_ffi_write_str(fml, "  (** Converts integer code to variant.\n"
                                  "      @param v Integer code.\n"
                                  "      @return Decoded variant tag. *)\n"
                                  "  let of_int v =\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      for (j = 0; j < node->variants_count; j++) {
        char v_lid[128];
        char v_uid[128];
        char v_tag[160];
        size_t ck;
        int collides = 0;
        rc = cdd_ocaml_sanitize_lid(node->variants[j].name, v_lid,
                                    sizeof(v_lid));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ocaml_sanitize_uid(node->variants[j].name, v_uid,
                                    sizeof(v_uid));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        for (ck = 0; ck < node->variants_count; ck++) {
          if (ck != j) {
            char other_uid[128];
            rc = cdd_ocaml_sanitize_uid(node->variants[ck].name, other_uid,
                                        sizeof(other_uid));
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (strcmp(v_uid, other_uid) == 0) {
              collides = 1;
              break;
            }
          }
        }
        rc = collides
                 ? cdd_ffi_snprintf_checked(v_tag, sizeof(v_tag), "%s_%lu",
                                            v_uid, (unsigned long)j)
                 : cdd_ffi_snprintf_checked(v_tag, sizeof(v_tag), "%s", v_uid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(fml, "    %sif v = %s then `%s\n",
                               j == 0 ? "" : "else ", v_lid, v_tag);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      rc = cdd_ffi_write_fmt(fml, "    %s`Unknown v\n\n",
                             node->variants_count > 0 ? "else " : "");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      rc =
          cdd_ffi_write_str(fml, "  (** Converts variant tag to integer code.\n"
                                 "      @param x Variant tag.\n"
                                 "      @return Encoded integer code. *)\n"
                                 "  let to_int x =\n"
                                 "    match x with\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      for (j = 0; j < node->variants_count; j++) {
        char v_lid[128];
        char v_uid[128];
        char v_tag[160];
        size_t ck;
        int collides = 0;
        rc = cdd_ocaml_sanitize_lid(node->variants[j].name, v_lid,
                                    sizeof(v_lid));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ocaml_sanitize_uid(node->variants[j].name, v_uid,
                                    sizeof(v_uid));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        for (ck = 0; ck < node->variants_count; ck++) {
          if (ck != j) {
            char other_uid[128];
            rc = cdd_ocaml_sanitize_uid(node->variants[ck].name, other_uid,
                                        sizeof(other_uid));
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (strcmp(v_uid, other_uid) == 0) {
              collides = 1;
              break;
            }
          }
        }
        rc = collides
                 ? cdd_ffi_snprintf_checked(v_tag, sizeof(v_tag), "%s_%lu",
                                            v_uid, (unsigned long)j)
                 : cdd_ffi_snprintf_checked(v_tag, sizeof(v_tag), "%s", v_uid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(fml, "    | `%s -> %s\n", v_tag, v_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      rc = cdd_ffi_write_str(
          fml, "    | `Unknown v -> v\n\n"
               "  (** Folds an enum return status and output value into a "
               "[result].\n"
               "      @param code Returned enum status ([0] denotes success).\n"
               "      @param ok_val Output value when [code] is [0].\n"
               "      @return [Ok ok_val] when [to_int code = 0], otherwise "
               "[Error code]. *)\n"
               "  let to_result code ok_val =\n"
               "    if to_int code <> 0 then Error code else Ok ok_val\n\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(
          fml, "  (** Ctypes view for enum values. *)\n"
               "  let t_view : t typ = view ~read:of_int ~write:to_int int\n"
               "end\n\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      rc = cdd_ffi_write_fmt(fml,
                             "(** %s *)\n"
                             "type %s = %s.t\n\n"
                             "(** Ctypes view for %s. *)\n"
                             "let %s : %s typ = %s.t_view\n\n",
                             doc_sum, e_lid, e_uid, e_lid, e_lid, e_lid, e_uid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fmli,
                             "(** %s *)\n"
                             "type %s = %s.t\n\n"
                             "(** Ctypes view for %s. *)\n"
                             "val %s : %s typ\n\n",
                             doc_sum, e_lid, e_uid, e_lid, e_lid, e_lid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (node->kind == CDD_FFI_NODE_STRUCT ||
               node->kind == CDD_FFI_NODE_UNION) {
      char s_lid[128];
      const char *kind_kw;
      const char *raw_tag;

      kind_kw = (node->kind == CDD_FFI_NODE_UNION) ? "union" : "structure";
      raw_tag = node->name ? node->name : "anon";
      rc = cdd_ocaml_sanitize_lid(raw_tag, s_lid, sizeof(s_lid));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      rc = cdd_ffi_write_fmt(fml,
                             "(** %s *)\n"
                             "type %s\n\n"
                             "(** Ctypes %s descriptor for %s. *)\n"
                             "let %s : %s %s typ = %s \"%s\"\n",
                             doc_sum, s_lid, kind_kw, s_lid, s_lid, s_lid,
                             kind_kw, kind_kw, raw_tag);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fmli,
                             "(** %s *)\n"
                             "type %s\n\n"
                             "(** Ctypes %s descriptor for %s. *)\n"
                             "val %s : %s %s typ\n",
                             doc_sum, s_lid, kind_kw, s_lid, s_lid, s_lid,
                             kind_kw);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      for (j = 0; j < node->fields_count; j++) {
        cdd_ffi_field_t *fld = &node->fields[j];
        char f_lid[128];
        char f_ctyp[512];
        char f_ml[512];
        char f_doc[256];
        char fallback_fname[64];
        const char *raw_fname;

        rc = cdd_ocaml_clean_odoc_summary(fld->doc, "Struct field descriptor.",
                                          f_doc, sizeof(f_doc));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (fld->name && fld->name[0] != '\0') {
          raw_fname = fld->name;
        } else {
          rc = cdd_ffi_snprintf_checked(fallback_fname, sizeof(fallback_fname),
                                        "field_%lu", (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          raw_fname = fallback_fname;
        }
        rc = cdd_ocaml_sanitize_lid(raw_fname, f_lid, sizeof(f_lid));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ocaml_format_type_pair(ir, &fld->type, 0, f_ctyp,
                                        sizeof(f_ctyp), f_ml, sizeof(f_ml));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        {
          char cand_lid[280];
          const char *sep = "_";
          size_t k;
          rc = cdd_ffi_snprintf_checked(cand_lid, sizeof(cand_lid), "%s_%s",
                                        s_lid, f_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          for (k = 0; k < ir->nodes_count; k++) {
            if (ir->nodes[k].kind == CDD_FFI_NODE_FUNCTION &&
                ir->nodes[k].name) {
              char fn_lid[256];
              rc = cdd_ocaml_sanitize_lid(ir->nodes[k].name, fn_lid,
                                          sizeof(fn_lid));
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (strcmp(fn_lid, cand_lid) == 0) {
                sep = "_f_";
                break;
              }
            }
          }
          rc = cdd_ffi_write_fmt(
              fml, "\n(** %s *)\nlet %s%s%s = field %s \"%s\" %s\n", f_doc,
              s_lid, sep, f_lid, s_lid, raw_fname, f_ctyp);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(
              fmli, "\n(** %s *)\nval %s%s%s : (%s, %s %s) field\n", f_doc,
              s_lid, sep, f_lid, f_ml, s_lid, kind_kw);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }

      if (node->fields_count > 0) {
        rc = cdd_ffi_write_fmt(
            fml, "\n(** Seals the %s layout. *)\nlet () = seal %s\n\n", s_lid,
            s_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else {
        rc = cdd_ffi_write_str(fml, "\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      rc = cdd_ffi_write_str(fmli, "\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (node->kind == CDD_FFI_NODE_TYPEDEF) {
      char td_lid[128];
      char td_ctyp[512];
      char td_ml[512];

      rc = cdd_ocaml_sanitize_lid(node->name, td_lid, sizeof(td_lid));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc =
          cdd_ocaml_format_type_pair(ir, &node->return_or_base_type, 0, td_ctyp,
                                     sizeof(td_ctyp), td_ml, sizeof(td_ml));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      rc = cdd_ffi_write_fmt(fml,
                             "(** %s *)\n"
                             "type %s = %s\n\n"
                             "(** Ctypes descriptor for %s. *)\n"
                             "let %s : %s typ = %s\n\n",
                             doc_sum, td_lid, td_ml, td_lid, td_lid, td_lid,
                             td_ctyp);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fmli,
                             "(** %s *)\n"
                             "type %s = %s\n\n"
                             "(** Ctypes descriptor for %s. *)\n"
                             "val %s : %s typ\n\n",
                             doc_sum, td_lid, td_ml, td_lid, td_lid, td_lid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else {
      /* CDD_FFI_NODE_FUNCTION */
      char fn_lid[128];
      char ret_ctyp[512];
      char ret_ml[512];
      char err_enum_uid[128];
      const char *c_sym;
      const char *lock_flag;
      size_t out_count = 0;
      int ret_err_kind = 0;
      int ret_is_err_enum = 0;
      int err_param_idx = -1;
      int needs_wrapper = 0;

      c_sym = node->name ? node->name : "anon_fn";
      rc = cdd_ocaml_sanitize_lid(c_sym, fn_lid, sizeof(fn_lid));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ocaml_format_type_pair(ir, &node->return_or_base_type, 0,
                                      ret_ctyp, sizeof(ret_ctyp), ret_ml,
                                      sizeof(ret_ml));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ocaml_is_ffi_error_type(&node->return_or_base_type,
                                       &ret_err_kind);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ocaml_is_err_enum_return(ir, &node->return_or_base_type,
                                        &ret_is_err_enum, err_enum_uid,
                                        sizeof(err_enum_uid));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      for (j = 0; j < node->fields_count; j++) {
        int is_m = 0;
        int p_err = 0;
        cdd_ffi_type_t pt;
        rc = cdd_ocaml_check_out_param(ir, &node->fields[j], &is_m, &pt);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ocaml_is_ffi_error_type(&node->fields[j].type, &p_err);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (p_err == 2 && node->fields[j].intent != CDD_FFI_INTENT_IN) {
          err_param_idx = (int)j;
          needs_wrapper = 1;
        } else if (is_m) {
          out_count++;
          needs_wrapper = 1;
        }
      }
      if (ret_err_kind == 1 || ret_is_err_enum == 1)
        needs_wrapper = 1;

      lock_flag =
          node->requires_gil_release ? "~release_runtime_lock:true " : "";

      if (needs_wrapper) {
        rc = cdd_ffi_write_fmt(
            fml, "(** Raw Ctypes foreign binding for %s. *)\n", c_sym);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else {
        size_t p_ar = (node->fields_count == 0 && !node->is_variadic)
                          ? 1
                          : (node->fields_count + (node->is_variadic ? 1 : 0));
        size_t pk;
        rc = cdd_ffi_write_fmt(fml, "(** %s *)\n", doc_sum);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(fmli, "(** %s\n", doc_sum);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        for (pk = 0; pk < p_ar; pk++) {
          rc = cdd_ffi_write_fmt(fmli, "    @param _arg_%lu Input argument.\n",
                                 (unsigned long)pk);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        rc = cdd_ffi_write_str(fmli, "    @return Foreign call result. *)\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }

      rc = cdd_ffi_write_fmt(fml, "let %s%s = foreign ~from:_lib %s\"%s\" (",
                             needs_wrapper ? "_raw_" : "", fn_lid, lock_flag,
                             c_sym);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      if (node->fields_count == 0 && !node->is_variadic) {
        rc = cdd_ffi_write_str(fml, "void @-> ");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else {
        for (j = 0; j < node->fields_count; j++) {
          char p_ctyp[512];
          char p_ml[512];
          int is_m_chk = 0;
          cdd_ffi_type_t pt_chk;
          int for_out;
          rc = cdd_ocaml_check_out_param(ir, &node->fields[j], &is_m_chk,
                                         &pt_chk);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          for_out = (is_m_chk || node->fields[j].intent == CDD_FFI_INTENT_OUT ||
                     node->fields[j].intent == CDD_FFI_INTENT_INOUT ||
                     (int)j == err_param_idx)
                        ? 1
                        : 0;
          rc = cdd_ocaml_format_type_pair(ir, &node->fields[j].type, for_out,
                                          p_ctyp, sizeof(p_ctyp), p_ml,
                                          sizeof(p_ml));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(fml, "%s @-> ", p_ctyp);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        if (node->is_variadic) {
          /* Safe fixed-arity string tail for C variadics */
          rc = cdd_ffi_write_str(fml, "string @-> ");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
      rc = cdd_ffi_write_fmt(fml, "returning %s)\n", ret_ctyp);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      if (!needs_wrapper) {
        rc = cdd_ffi_write_str(fml, "\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        rc = cdd_ffi_write_fmt(fmli, "val %s : ", fn_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (node->fields_count == 0 && !node->is_variadic) {
          rc = cdd_ffi_write_str(fmli, "unit -> ");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else {
          for (j = 0; j < node->fields_count; j++) {
            char p_ctyp[512];
            char p_ml[512];
            rc =
                cdd_ocaml_format_type_pair(ir, &node->fields[j].type, 0, p_ctyp,
                                           sizeof(p_ctyp), p_ml, sizeof(p_ml));
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = cdd_ffi_write_fmt(fmli, "%s -> ", p_ml);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }
          if (node->is_variadic) {
            rc = cdd_ffi_write_str(fmli, "string -> ");
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }
        }
        rc = cdd_ffi_write_fmt(fmli, "%s\n\n", ret_ml);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else {
        size_t exposed_inputs = 0;
        int ret_is_void =
            (node->return_or_base_type.kind == CDD_FFI_KIND_VOID &&
             node->return_or_base_type.pointer_depth == 0) ||
            (ret_err_kind == 1) || (ret_is_err_enum == 1);

        /* Emit odoc docstring with @param and @return for wrapped function */
        rc = cdd_ffi_write_fmt(fml, "\n(** %s\n", doc_sum);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(fmli, "(** %s\n", doc_sum);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        for (j = 0; j < node->fields_count; j++) {
          int is_m = 0;
          cdd_ffi_type_t pt;
          int is_pure_out;
          if ((int)j == err_param_idx)
            continue;
          rc = cdd_ocaml_check_out_param(ir, &node->fields[j], &is_m, &pt);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          is_pure_out =
              is_m && node->fields[j].intent != CDD_FFI_INTENT_INOUT ? 1 : 0;
          if (is_pure_out)
            continue;
          exposed_inputs++;
          rc = cdd_ffi_write_fmt(fml, "    @param _arg_%lu Input argument.\n",
                                 (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(fmli, "    @param _arg_%lu Input argument.\n",
                                 (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        if (node->is_variadic) {
          exposed_inputs++;
          rc = cdd_ffi_write_str(fml,
                                 "    @param _var_tail Variadic argument.\n");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_str(fmli,
                                 "    @param _var_tail Variadic argument.\n");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        if (exposed_inputs == 0) {
          rc = cdd_ffi_write_str(fml, "    @param () Unit argument.\n");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_str(fmli, "    @param () Unit argument.\n");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        rc = cdd_ffi_write_str(fml, "    @return Wrapped call result. *)\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_str(fmli, "    @return Wrapped call result. *)\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        exposed_inputs = 0;
        rc = cdd_ffi_write_fmt(fml, "let %s", fn_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(fmli, "val %s : ", fn_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        for (j = 0; j < node->fields_count; j++) {
          int is_m = 0;
          cdd_ffi_type_t pt;
          char pt_ctyp[512];
          char pt_ml[512];
          if ((int)j == err_param_idx)
            continue;
          rc = cdd_ocaml_check_out_param(ir, &node->fields[j], &is_m, &pt);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (is_m && node->fields[j].intent != CDD_FFI_INTENT_INOUT)
            continue;

          exposed_inputs++;
          rc = cdd_ocaml_format_type_pair(
              ir, is_m ? &pt : &node->fields[j].type, is_m ? 1 : 0, pt_ctyp,
              sizeof(pt_ctyp), pt_ml, sizeof(pt_ml));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(fml, " _arg_%lu", (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(fmli, "%s -> ", pt_ml);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        if (node->is_variadic) {
          exposed_inputs++;
          rc = cdd_ffi_write_str(fml, " _var_tail");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_str(fmli, "string -> ");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        if (exposed_inputs == 0) {
          rc = cdd_ffi_write_str(fml, " ()");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_str(fmli, "unit -> ");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        rc = cdd_ffi_write_str(fml, " =\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        /* Allocate temporary Ctypes slots */
        for (j = 0; j < node->fields_count; j++) {
          int is_m = 0;
          cdd_ffi_type_t pt;
          if ((int)j == err_param_idx) {
            rc = cdd_ffi_write_fmt(
                fml,
                "  let _err_%lu = Ctypes.allocate cdd_ffi_error_t "
                "(make cdd_ffi_error_t) in\n",
                (unsigned long)j);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            continue;
          }
          rc = cdd_ocaml_check_out_param(ir, &node->fields[j], &is_m, &pt);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (is_m) {
            char pt_ctyp[512];
            char pt_ml[512];
            rc = cdd_ocaml_format_type_pair(
                ir, &pt, 1, pt_ctyp, sizeof(pt_ctyp), pt_ml, sizeof(pt_ml));
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (node->fields[j].intent == CDD_FFI_INTENT_INOUT) {
              rc = cdd_ffi_write_fmt(
                  fml, "  let _out_%lu = Ctypes.allocate %s _arg_%lu in\n",
                  (unsigned long)j, pt_ctyp, (unsigned long)j);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            } else {
              char zero_expr[128];
              rc = cdd_ocaml_pointee_zero_expr(ir, &pt, zero_expr,
                                               sizeof(zero_expr));
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              rc = cdd_ffi_write_fmt(
                  fml, "  let _out_%lu = Ctypes.allocate %s %s in\n",
                  (unsigned long)j, pt_ctyp, zero_expr);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
          }
        }

        /* Invoke _raw_<fn> */
        rc = cdd_ffi_write_fmt(fml, "  let _ret = _raw_%s", fn_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (node->fields_count == 0 && !node->is_variadic) {
          rc = cdd_ffi_write_str(fml, " ()");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else {
          for (j = 0; j < node->fields_count; j++) {
            int is_m = 0;
            cdd_ffi_type_t pt;
            if ((int)j == err_param_idx) {
              rc = cdd_ffi_write_fmt(fml, " _err_%lu", (unsigned long)j);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              continue;
            }
            rc = cdd_ocaml_check_out_param(ir, &node->fields[j], &is_m, &pt);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = cdd_ffi_write_fmt(fml, is_m ? " _out_%lu" : " _arg_%lu",
                                   (unsigned long)j);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }
          if (node->is_variadic) {
            rc = cdd_ffi_write_str(fml, " _var_tail");
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }
        }
        rc = cdd_ffi_write_str(fml, " in\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        /* Build value tuple & optional Result wrapping */
        {
          char val_expr[2048];
          char val_ml[2048];
          size_t n_elems = (ret_is_void ? 0 : 1) + out_count;

          val_expr[0] = '\0';
          val_ml[0] = '\0';

          if (n_elems == 0) {
            rc = cdd_ffi_snprintf_checked(val_expr, sizeof(val_expr), "%s",
                                          "()");
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = cdd_ffi_snprintf_checked(val_ml, sizeof(val_ml), "%s", "unit");
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          } else {
            size_t emitted_e = 0;
            if (n_elems > 1) {
              rc = cdd_ffi_snprintf_checked(val_expr, sizeof(val_expr), "%s",
                                            "(");
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              rc = cdd_ffi_snprintf_checked(val_ml, sizeof(val_ml), "%s", "(");
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
            if (!ret_is_void) {
              char te[2048];
              char tm[2048];
              rc = cdd_ffi_snprintf_checked(te, sizeof(te), "%s_ret", val_expr);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              rc = cdd_ffi_snprintf_checked(val_expr, sizeof(val_expr), "%s",
                                            te);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              rc = cdd_ffi_snprintf_checked(tm, sizeof(tm), "%s%s", val_ml,
                                            ret_ml);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              rc = cdd_ffi_snprintf_checked(val_ml, sizeof(val_ml), "%s", tm);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              emitted_e++;
            }
            for (j = 0; j < node->fields_count; j++) {
              int is_m = 0;
              cdd_ffi_type_t pt;
              if ((int)j == err_param_idx)
                continue;
              rc = cdd_ocaml_check_out_param(ir, &node->fields[j], &is_m, &pt);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (is_m) {
                char pt_ctyp[512];
                char pt_ml[512];
                char te[2048];
                char tm[2048];
                rc = cdd_ocaml_format_type_pair(
                    ir, &pt, 1, pt_ctyp, sizeof(pt_ctyp), pt_ml, sizeof(pt_ml));
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = cdd_ffi_snprintf_checked(
                    te, sizeof(te), "%s%s(!@ _out_%lu)", val_expr,
                    emitted_e > 0 ? ", " : "", (unsigned long)j);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = cdd_ffi_snprintf_checked(val_expr, sizeof(val_expr), "%s",
                                              te);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc =
                    cdd_ffi_snprintf_checked(tm, sizeof(tm), "%s%s%s", val_ml,
                                             emitted_e > 0 ? " * " : "", pt_ml);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = cdd_ffi_snprintf_checked(val_ml, sizeof(val_ml), "%s", tm);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                emitted_e++;
              }
            }
            if (n_elems > 1) {
              char te[2048];
              char tm[2048];
              rc = cdd_ffi_snprintf_checked(te, sizeof(te), "%s)", val_expr);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              rc = cdd_ffi_snprintf_checked(val_expr, sizeof(val_expr), "%s",
                                            te);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              rc = cdd_ffi_snprintf_checked(tm, sizeof(tm), "%s)", val_ml);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              rc = cdd_ffi_snprintf_checked(val_ml, sizeof(val_ml), "%s", tm);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
          }

          if (ret_err_kind == 1) {
            rc = cdd_ffi_write_fmt(
                fml,
                "  let _code = getf _ret cdd_ffi_error_t_code in\n"
                "  if _code <> 0 then\n"
                "    let _msg = match getf _ret cdd_ffi_error_t_message "
                "with Some s -> s | None -> \"FFI error\" in\n"
                "    Error _msg\n"
                "  else\n"
                "    Ok %s\n\n",
                val_expr);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = cdd_ffi_write_fmt(fmli, "(%s, string) result\n\n", val_ml);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          } else if (err_param_idx >= 0) {
            rc = cdd_ffi_write_fmt(
                fml,
                "  let _err_val = !@ _err_%d in\n"
                "  let _code = getf _err_val cdd_ffi_error_t_code in\n"
                "  if _code <> 0 then\n"
                "    let _msg = match getf _err_val "
                "cdd_ffi_error_t_message with Some s -> s | None -> "
                "\"FFI error\" in\n"
                "    Error _msg\n"
                "  else\n"
                "    Ok %s\n\n",
                err_param_idx, val_expr);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = cdd_ffi_write_fmt(fmli, "(%s, string) result\n\n", val_ml);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          } else if (ret_is_err_enum == 1) {
            rc = cdd_ffi_write_fmt(fml, "  %s.to_result _ret %s\n\n",
                                   err_enum_uid, val_expr);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = cdd_ffi_write_fmt(fmli, "(%s, %s) result\n\n", val_ml, ret_ml);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          } else {
            rc = cdd_ffi_write_fmt(fml, "  %s\n\n", val_expr);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = cdd_ffi_write_fmt(fmli, "%s\n\n", val_ml);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }
        }
      }
    }
  }

  /* Static C-stub external declarations (`Stubs` submodule) */
  rc =
      cdd_ffi_write_fmt(fml,
                        "(** Companion C-stub ABI verification primitives. *)\n"
                        "module Stubs = struct\n"
                        "  (** Queries compiled C-stub ABI version.\n"
                        "      @param () Unit argument.\n"
                        "      @return Stub ABI version integer. *)\n"
                        "  external stub_abi_version : unit -> int = "
                        "\"cdd_ocaml_%s_abi_version\"\n",
                        lib_stem);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_ffi_write_str(
      fmli, "(** Companion C-stub ABI verification primitives. *)\n"
            "module Stubs : sig\n"
            "  (** Queries compiled C-stub ABI version.\n"
            "      @param () Unit argument.\n"
            "      @return Stub ABI version integer. *)\n"
            "  val stub_abi_version : unit -> int\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  for (i = 0; i < ir->nodes_count; i++) {
    if (ir->nodes[i].kind == CDD_FFI_NODE_FUNCTION && ir->nodes[i].name) {
      char fn_lid[128];
      rc = cdd_ocaml_sanitize_lid(ir->nodes[i].name, fn_lid, sizeof(fn_lid));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(
          fml,
          "\n  (** Stub symbol ping for %s.\n"
          "      @param () Unit argument.\n"
          "      @return Zero status integer. *)\n"
          "  external stub_ping_%s : unit -> int = \"cdd_ocaml_stub_%s\"\n",
          fn_lid, fn_lid, fn_lid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fmli,
                             "\n  (** Stub symbol ping for %s.\n"
                             "      @param () Unit argument.\n"
                             "      @return Zero status integer. *)\n"
                             "  val stub_ping_%s : unit -> int\n",
                             fn_lid, fn_lid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

  rc = cdd_ffi_write_str(fml, "end\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_ffi_write_str(fmli, "end\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

cleanup: {
  return cdd_c_keep_err(cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fml)),
                        cdd_ffi_close_output_file(&fmli));
}
}

/**
 * @brief Emits strict ISO C89 OCaml C-stub companion file `<lib>_stubs.c`.
 *
 * @param[in] ir FFI IR.
 * @param[in] config Generation configuration.
 * @param[in] lib_stem Sanitized library stem.
 * @return CDD_C_SUCCESS on success, or error code on I/O failure.
 */
static NO_DISCARD cdd_c_error_t emit_ocaml_c_stubs(
    cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config,
    const char *lib_stem) {
  char stub_file[256];
  FILE *fp = NULL;
  size_t i;
  cdd_c_error_t rc;

  rc = cdd_ffi_snprintf_checked(stub_file, sizeof(stub_file), "%s_stubs.c",
                                lib_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_ffi_open_output_file(config->output_dir, stub_file, &fp);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = cdd_ffi_write_fmt(
      fp,
      "/**\n"
      " * @file %s\n"
      " * @brief Auto-generated strict ISO C89 OCaml C stubs for %s.\n"
      " */\n"
      "/* clang-"
      "format off */\n"
      "#include <errno.h>\n",
      stub_file, lib_stem);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = cdd_ffi_write_str(
      fp, "#if !defined(CDD_OCAML_STUB_STANDALONE)\n"
          "#if !defined(__cplusplus) && (!defined(__STDC_VERSION__) || "
          "__STDC_VERSION__ < 199901L) && !defined(inline)\n"
          "#if defined(_MSC_VER)\n"
          "#define inline __inline\n"
          "#elif defined(__GNUC__) || defined(__clang__)\n"
          "#define inline __inline__\n"
          "#else\n"
          "#define inline\n"
          "#endif\n"
          "#endif\n"
          "#include <caml/mlvalues.h>\n"
          "#include <caml/memory.h>\n"
          "#include <caml/alloc.h>\n"
          "#include <caml/threads.h>\n"
          "#else\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = cdd_ffi_write_str(
      fp, "typedef long value;\n"
          "#define Val_int(x) ((value)(((x) << 1) + 1))\n"
          "#define CAMLparam1(x) value _caml_keep_##x = (x)\n"
          "#define CAMLlocal1(x) value x = 0\n"
          "#define CAMLreturn(x) do { if (_caml_keep_unit) {} return (x); } "
          "while (0)\n"
          "#define caml_release_runtime_system() do {} while (0)\n"
          "#define caml_acquire_runtime_system() do {} while (0)\n"
          "#endif\n"
          "/* clang-"
          "format on */\n\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  for (i = 0; i < ir->nodes_count; i++) {
    if (ir->nodes[i].kind == CDD_FFI_NODE_ENUM) {
      size_t j;
      for (j = 0; j < ir->nodes[i].variants_count; j++) {
        cdd_ffi_enum_variant_t *var = &ir->nodes[i].variants[j];
        if (var->name && var->raw_spelling && var->raw_spelling[0] == 'E' &&
            isupper((unsigned char)var->raw_spelling[1])) {
          char v_lid[128];
          rc = cdd_ocaml_sanitize_lid(var->name, v_lid, sizeof(v_lid));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(
              fp,
              "/**\n"
              " * @brief Returns host compile-time errno constant `%s`.\n"
              " * @param unit OCaml unit value.\n"
              " * @return Tagged OCaml integer.\n"
              " */\n"
              "value cdd_ocaml_const_%s(value unit);\n"
              "value cdd_ocaml_const_%s(value unit) {\n"
              "  CAMLparam1(unit);\n"
              "  CAMLlocal1(res);\n"
              "  res = Val_int((int)(%s));\n"
              "  CAMLreturn(res);\n"
              "}\n\n",
              var->raw_spelling, v_lid, v_lid, var->raw_spelling);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
    }
  }

  rc = cdd_ffi_write_fmt(fp,
                         "/**\n"
                         " * @brief Returns C-stub ABI version for `%s`.\n"
                         " * @param unit OCaml unit value.\n"
                         " * @return Tagged OCaml integer ABI version.\n"
                         " */\n"
                         "value cdd_ocaml_%s_abi_version(value unit);\n"
                         "value cdd_ocaml_%s_abi_version(value unit) {\n"
                         "  CAMLparam1(unit);\n"
                         "  CAMLlocal1(res);\n"
                         "  res = Val_int(1);\n"
                         "  CAMLreturn(res);\n"
                         "}\n\n",
                         lib_stem, lib_stem, lib_stem);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  for (i = 0; i < ir->nodes_count; i++) {
    if (ir->nodes[i].kind == CDD_FFI_NODE_FUNCTION && ir->nodes[i].name) {
      char fn_lid[128];
      rc = cdd_ocaml_sanitize_lid(ir->nodes[i].name, fn_lid, sizeof(fn_lid));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fp,
                             "/**\n"
                             " * @brief Stub symbol ping for `%s`.\n"
                             " * @param unit OCaml unit value.\n"
                             " * @return Tagged zero status integer.\n"
                             " */\n"
                             "value cdd_ocaml_stub_%s(value unit);\n"
                             "value cdd_ocaml_stub_%s(value unit) {\n"
                             "  CAMLparam1(unit);\n"
                             "  CAMLlocal1(res);\n",
                             fn_lid, fn_lid, fn_lid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      if (ir->nodes[i].requires_gil_release) {
        rc = cdd_ffi_write_str(fp, "  caml_release_runtime_system();\n"
                                   "  caml_acquire_runtime_system();\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }

      rc = cdd_ffi_write_str(fp, "  res = Val_int(0);\n"
                                 "  CAMLreturn(res);\n"
                                 "}\n\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

cleanup: {
  cdd_c_error_t close_rc = cdd_ffi_close_output_file(&fp);
  if (close_rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, close_rc);
  }
  return rc;
}
}

/**
 * @brief Emits `dune-project`, `dune`, and (when `config->generate_tests != 0`)
 * `<lib>_test.ml`.
 *
 * @param[in] ir FFI IR.
 * @param[in] config Generation configuration.
 * @param[in] lib_stem Sanitized library stem.
 * @return CDD_C_SUCCESS on success, or error code on I/O failure.
 */
static NO_DISCARD cdd_c_error_t emit_ocaml_dune_and_tests(
    cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config,
    const char *lib_stem) {
  FILE *fp = NULL;
  cdd_c_error_t rc;

  rc = cdd_ffi_open_output_file(config->output_dir, "dune-project", &fp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_ffi_write_fmt(fp,
                         "(lang dune 3.0)\n"
                         "(name %s)\n",
                         lib_stem);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fp));
  }
  rc = cdd_ffi_close_output_file(&fp);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = cdd_ffi_open_output_file(config->output_dir, "dune", &fp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_ffi_write_fmt(fp,
                         "(library\n"
                         " (name %s)\n"
                         " (modules %s)\n"
                         " (libraries ctypes ctypes.foreign)\n"
                         " (foreign_stubs\n"
                         "  (language c)\n"
                         "  (names %s_stubs)))\n",
                         lib_stem, lib_stem, lib_stem);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fp));
  }
  if (config->generate_tests) {
    rc = cdd_ffi_write_fmt(fp,
                           "\n(test\n"
                           " (name %s_test)\n"
                           " (modules %s_test)\n"
                           " (libraries %s ctypes ctypes.foreign))\n",
                           lib_stem, lib_stem, lib_stem);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fp));
    }
  }
  rc = cdd_ffi_close_output_file(&fp);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (config->generate_tests) {
    char test_file[256];
    char mod_uid[128];
    size_t i;

    rc = cdd_ffi_snprintf_checked(test_file, sizeof(test_file), "%s_test.ml",
                                  lib_stem);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ocaml_sanitize_uid(lib_stem, mod_uid, sizeof(mod_uid));
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_ffi_open_output_file(config->output_dir, test_file, &fp);
    if (rc != CDD_C_SUCCESS)
      return rc;

    rc = cdd_ffi_write_fmt(fp,
                           "(* Auto-generated OCaml Ctypes layout and binding "
                           "tests for %s *)\n\n"
                           "open! Ctypes\n\n"
                           "let () =\n",
                           lib_stem);
    if (rc != CDD_C_SUCCESS)
      goto test_cleanup;

    for (i = 0; i < ir->nodes_count; i++) {
      cdd_ffi_ir_node_t *node = &ir->nodes[i];
      if ((node->kind == CDD_FFI_NODE_STRUCT ||
           node->kind == CDD_FFI_NODE_UNION) &&
          node->fields_count > 0 && node->name) {
        char s_lid[128];
        rc = cdd_ocaml_sanitize_lid(node->name, s_lid, sizeof(s_lid));
        if (rc != CDD_C_SUCCESS)
          goto test_cleanup;
        rc = cdd_ffi_write_fmt(fp, "  assert (sizeof %s.%s > 0);\n", mod_uid,
                               s_lid);
        if (rc != CDD_C_SUCCESS)
          goto test_cleanup;
      } else if (node->kind == CDD_FFI_NODE_ENUM && node->variants_count > 0 &&
                 node->name) {
        char e_uid[128];
        char v_lid[128];
        rc = cdd_ocaml_sanitize_uid(node->name, e_uid, sizeof(e_uid));
        if (rc != CDD_C_SUCCESS)
          goto test_cleanup;
        rc = cdd_ocaml_sanitize_lid(node->variants[0].name, v_lid,
                                    sizeof(v_lid));
        if (rc != CDD_C_SUCCESS)
          goto test_cleanup;
        rc = cdd_ffi_write_fmt(
            fp, "  assert (%s.%s.to_int (%s.%s.of_int %s.%s.%s) = %s.%s.%s);\n",
            mod_uid, e_uid, mod_uid, e_uid, mod_uid, e_uid, v_lid, mod_uid,
            e_uid, v_lid);
        if (rc != CDD_C_SUCCESS)
          goto test_cleanup;
      }
    }

    rc = cdd_ffi_write_str(fp, "  ()\n");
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
 * @brief Emits OCaml (`Ctypes` `.ml`, `.mli`, `dune`, `dune-project`, C89
 * `_stubs.c`, and optional `_test.ml`) bindings for the given FFI IR.
 *
 * @param[in,out] ir Extracted and topologically sorted FFI IR.
 * @param[in] config Bindings generation configuration.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL args,
 * CDD_C_ERROR_MEMORY on OOM/truncation, or CDD_C_ERROR_IO on file I/O failure.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_emit_ocaml(
    cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config) {
  const char *raw_lib;
  char lib_stem[OCAML_MAX_FILE_STEM];
  cdd_c_error_t rc;

  if (!ir || !config || !config->output_dir)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  raw_lib = config->library_name
                ? config->library_name
                : (ir->module_name ? ir->module_name : "mylib");
  rc = cdd_ocaml_sanitize_lid(raw_lib, lib_stem, sizeof(lib_stem));
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = emit_ocaml_ml_and_mli(ir, config, lib_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = emit_ocaml_c_stubs(ir, config, lib_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;

  return emit_ocaml_dune_and_tests(ir, config, lib_stem);
}
