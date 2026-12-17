/**
 * @file cdd_ffi_emit_ocaml5.c
 * @brief Zero-dependency OCaml 5.5 `external` (`type t = external "..."`) and
 * strict ISO C89 `<caml/mlvalues.h>` stub emitter.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

/** @brief Per-translation-unit callsite step-fail tag for OCaml 5 main TU. */
#define OC5_TU_STEP_TAG 0x44000

#include "cdd_ffi_emit_ocaml5_internal.h"
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/**
 * @brief Emits `<stem>_raw.mli` and `<stem>_raw.ml` simultaneously with 100%
 * `odoc` coverage and OCaml 5.5 `type t = external "..."` opaque handles.
 *
 * @param[in] ir Prepared FFI IR.
 * @param[in] config Generation configuration.
 * @param[in] lib_stem Sanitized library stem.
 * @return CDD_C_SUCCESS on success, or error code on I/O failure.
 */
static NO_DISCARD cdd_c_error_t emit_ocaml5_ml_and_mli(
    const cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config,
    const char *lib_stem) {
  char ml_name[128];
  char mli_name[128];
  FILE *fml = NULL;
  FILE *fmli = NULL;
  size_t i;
  size_t j;
  cdd_c_error_t rc;

  rc =
      cdd_ffi_snprintf_checked(ml_name, sizeof(ml_name), "%s_raw.ml", lib_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_ffi_snprintf_checked(mli_name, sizeof(mli_name), "%s_raw.mli",
                                lib_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = cdd_ffi_open_output_file(config->output_dir, ml_name, &fml);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_ffi_open_output_file(config->output_dir, mli_name, &fmli);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fml));
  }

  rc = cdd_ffi_write_fmt(
      fml, "(** Zero-dependency OCaml 5.5 native FFI bindings for %s. *)\n\n",
      lib_stem);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_ffi_write_fmt(
      fmli, "(** Zero-dependency OCaml 5.5 native FFI interface for %s. *)\n\n",
      lib_stem);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  for (i = 0; i < ir->nodes_count; i++) {
    const cdd_ffi_ir_node_t *node = &ir->nodes[i];
    char doc_sum[512];

    if (!node->name)
      continue;

    if (node->kind == CDD_FFI_NODE_STRUCT) {
      char s_lid[128];
      rc = cdd_ocaml_sanitize_lid(node->name, s_lid, sizeof(s_lid));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_oc5_clean_odoc_summary(node->doc, "Foreign C struct binding.",
                                      doc_sum, sizeof(doc_sum));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      if (node->fields_count == 0) {
        rc = cdd_ffi_write_fmt(
            fml,
            "(** %s *)\n"
            "type %s = external \"cdd_ocaml_%s\"\n\n"
            "(** Wraps a raw C pointer address into opaque handle (%s).\n"
            "    @param ptr Raw C pointer address (`0n` for NULL).\n"
            "    @return Boxed opaque handle. *)\n"
            "external %s_of_ptr : nativeint -> %s = "
            "\"cdd_ocaml_%s_of_ptr\"\n\n",
            doc_sum, s_lid, s_lid, s_lid, s_lid, s_lid, s_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(
            fml,
            "(** Extracts the raw C pointer address from opaque handle (%s).\n"
            "    @param h Opaque handle to inspect.\n"
            "    @return Raw C pointer address (`0n` when closed/NULL). *)\n"
            "external %s_to_ptr : %s -> nativeint = \"cdd_ocaml_%s_to_ptr\"\n\n"
            "(** Checks whether opaque handle (%s) points to a live C object.\n"
            "    @param h Opaque handle to inspect.\n"
            "    @return True when live and non-null, false when closed. *)\n"
            "external %s_is_valid : %s -> bool = \"cdd_ocaml_%s_is_valid\"\n\n",
            s_lid, s_lid, s_lid, s_lid, s_lid, s_lid, s_lid, s_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(
            fmli,
            "(** %s *)\n"
            "type %s = external \"cdd_ocaml_%s\"\n\n"
            "(** Wraps a raw C pointer address into opaque handle (%s).\n"
            "    @param ptr Raw C pointer address (`0n` for NULL).\n"
            "    @return Boxed opaque handle. *)\n"
            "val %s_of_ptr : nativeint -> %s\n\n",
            doc_sum, s_lid, s_lid, s_lid, s_lid, s_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(
            fmli,
            "(** Extracts the raw C pointer address from opaque handle (%s).\n"
            "    @param h Opaque handle to inspect.\n"
            "    @return Raw C pointer address (`0n` when closed/NULL). *)\n"
            "val %s_to_ptr : %s -> nativeint\n\n"
            "(** Checks whether opaque handle (%s) points to a live C object.\n"
            "    @param h Opaque handle to inspect.\n"
            "    @return True when live and non-null, false when closed. *)\n"
            "val %s_is_valid : %s -> bool\n\n",
            s_lid, s_lid, s_lid, s_lid, s_lid, s_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else {
        rc = cdd_ffi_write_fmt(fml, "(** %s *)\ntype %s = {\n", doc_sum, s_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc =
            cdd_ffi_write_fmt(fmli, "(** %s *)\ntype %s = {\n", doc_sum, s_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        for (j = 0; j < node->fields_count; j++) {
          const cdd_ffi_field_t *fld = &node->fields[j];
          char f_lid[128];
          char f_fb[64];
          char f_doc[256];
          char f_ml[192];
          ocaml5_resolved_t fr;

          rc = cdd_ffi_snprintf_checked(f_fb, sizeof(f_fb), "field_%lu",
                                        (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ocaml_sanitize_lid(
              (fld->name && fld->name[0] != '\0') ? fld->name : f_fb, f_lid,
              sizeof(f_lid));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_oc5_clean_odoc_summary(fld->doc, "Struct member field.",
                                          f_doc, sizeof(f_doc));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;

          if (fld->type.array_size > 0 &&
              (fld->type.kind == CDD_FFI_KIND_INT8 ||
               fld->type.kind == CDD_FFI_KIND_UINT8) &&
              fld->type.pointer_depth == 0) {
            rc = cdd_ffi_snprintf_checked(
                f_ml, sizeof(f_ml), "%s",
                fld->type.kind == CDD_FFI_KIND_INT8 ? "string" : "bytes");
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          } else {
            rc = cdd_oc5_resolve_type(ir, &fld->type, fld->type.pointer_depth,
                                      &fr);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = cdd_ffi_snprintf_checked(
                f_ml, sizeof(f_ml), "%s%s", fr.ml_type,
                fld->type.array_size > 0 ? " array" : "");
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }

          rc = cdd_ffi_write_fmt(fml, "  %s : %s;  (** %s *)\n", f_lid, f_ml,
                                 f_doc);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(fmli, "  %s : %s;  (** %s *)\n", f_lid, f_ml,
                                 f_doc);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        rc = cdd_ffi_write_str(fml, "}\n\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_str(fmli, "}\n\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        /* Emit ABI sizeof and offsetof probes for every non-opaque C struct */
        rc = cdd_ffi_write_fmt(
            fml,
            "(** Queries host C `sizeof(struct %s)` in bytes.\n"
            "    @param () Unit argument.\n"
            "    @return Size of `struct %s` in bytes. *)\n"
            "external sizeof_%s : unit -> int = \"cdd_ocaml_sizeof_%s\"\n\n",
            node->name, node->name, s_lid, s_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(
            fmli,
            "(** Queries host C `sizeof(struct %s)` in bytes.\n"
            "    @param () Unit argument.\n"
            "    @return Size of `struct %s` in bytes. *)\n"
            "val sizeof_%s : unit -> int\n\n",
            node->name, node->name, s_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        for (j = 0; j < node->fields_count; j++) {
          const cdd_ffi_field_t *fld = &node->fields[j];
          char f_lid[128];
          if (fld->bitfield_width > 0 || !fld->name || fld->name[0] == '\0')
            continue;
          rc = cdd_ocaml_sanitize_lid(fld->name, f_lid, sizeof(f_lid));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(
              fml,
              "(** Queries host C `offsetof(struct %s, %s)` in bytes.\n"
              "    @param () Unit argument.\n"
              "    @return Byte offset of field `%s`. *)\n"
              "external offsetof_%s_%s : unit -> int = "
              "\"cdd_ocaml_offsetof_%s_%s\"\n\n",
              node->name, fld->name, fld->name, s_lid, f_lid, s_lid, f_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(
              fmli,
              "(** Queries host C `offsetof(struct %s, %s)` in bytes.\n"
              "    @param () Unit argument.\n"
              "    @return Byte offset of field `%s`. *)\n"
              "val offsetof_%s_%s : unit -> int\n\n",
              node->name, fld->name, fld->name, s_lid, f_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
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
      rc = cdd_oc5_clean_odoc_summary(node->doc, "C enumeration constants.",
                                      doc_sum, sizeof(doc_sum));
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
        const cdd_ffi_enum_variant_t *var = &node->variants[j];
        char v_lid[128];
        long v_num = 0;
        if (!var->name)
          continue;
        rc = cdd_ocaml_sanitize_lid(var->name, v_lid, sizeof(v_lid));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (var->raw_spelling && var->raw_spelling[0] == 'E' &&
            isupper((unsigned char)var->raw_spelling[1])) {
          rc = cdd_ffi_write_fmt(
              fml,
              "%s  (** Queries host OS compile-time value of (%s).\n"
              "      @param () Unit argument.\n"
              "      @return Exact host C enumerator integer value. *)\n"
              "  external %s_const : unit -> int = \"cdd_ocaml_const_%s\"\n\n"
              "  (** Enumerator (%s). *)\n"
              "  let %s = %s_const ()\n",
              j > 0 ? "\n" : "", var->name, v_lid, v_lid, var->name, v_lid,
              v_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(
              fmli,
              "%s  (** Queries host OS compile-time value of (%s).\n"
              "      @param () Unit argument.\n"
              "      @return Exact host C enumerator integer value. *)\n"
              "  val %s_const : unit -> int\n\n"
              "  (** Enumerator (%s). *)\n"
              "  val %s : int\n",
              j > 0 ? "\n" : "", var->name, v_lid, var->name, v_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else {
          const char *l_par = "";
          const char *r_par = "";
          if (var->value)
            v_num = strtol(var->value, NULL, 0);
          else
            v_num = (long)j;
          if (v_num < 0) {
            l_par = "(";
            r_par = ")";
          }
          rc = cdd_ffi_write_fmt(fml,
                                 "%s  (** Enumerator (%s). *)\n"
                                 "  let %s = %s%ld%s\n",
                                 j > 0 ? "\n" : "", var->name, v_lid, l_par,
                                 v_num, r_par);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(fmli,
                                 "%s  (** Enumerator (%s). *)\n"
                                 "  val %s : int\n",
                                 j > 0 ? "\n" : "", var->name, v_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
      rc = cdd_ffi_write_fmt(fml,
                             "end\n\n"
                             "(** Integer representation of (%s). *)\n"
                             "type %s = int\n\n",
                             node->name, e_lid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fmli,
                             "end\n\n"
                             "(** Integer representation of (%s). *)\n"
                             "type %s = int\n\n",
                             node->name, e_lid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (node->kind == CDD_FFI_NODE_TYPEDEF) {
      char td_lid[128];
      int is_bb = 0;
      ocaml5_resolved_t tr;

      rc = cdd_ocaml_sanitize_lid(node->name, td_lid, sizeof(td_lid));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_oc5_clean_odoc_summary(node->doc, "C typedef alias.", doc_sum,
                                      sizeof(doc_sum));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_oc5_ends_with(node->name, "bigbytes_t", &is_bb);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      if (is_bb) {
        rc = cdd_ffi_write_fmt(
            fml,
            "(** %s *)\n"
            "type %s = (int, Bigarray.int8_unsigned_elt, Bigarray.c_layout) "
            "Bigarray.Array1.t\n\n",
            doc_sum, td_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_fmt(
            fmli,
            "(** %s *)\n"
            "type %s = (int, Bigarray.int8_unsigned_elt, Bigarray.c_layout) "
            "Bigarray.Array1.t\n\n",
            doc_sum, td_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else if (node->return_or_base_type.pointer_depth == 0 &&
                 (node->return_or_base_type.kind == CDD_FFI_KIND_STRUCT_REF ||
                  node->return_or_base_type.kind == CDD_FFI_KIND_ENUM_REF) &&
                 node->return_or_base_type.ref_name) {
        char ref_lid[128];
        rc = cdd_ocaml_sanitize_lid(node->return_or_base_type.ref_name, ref_lid,
                                    sizeof(ref_lid));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (strcmp(td_lid, ref_lid) != 0) {
          rc = cdd_ffi_write_fmt(fml, "(** %s *)\ntype %s = %s\n\n", doc_sum,
                                 td_lid, ref_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(fmli, "(** %s *)\ntype %s = %s\n\n", doc_sum,
                                 td_lid, ref_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      } else {
        rc = cdd_oc5_resolve_type(ir, &node->return_or_base_type,
                                  node->return_or_base_type.pointer_depth, &tr);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (strcmp(td_lid, tr.ml_type) != 0) {
          rc = cdd_ffi_write_fmt(fml, "(** %s *)\ntype %s = %s\n\n", doc_sum,
                                 td_lid, tr.ml_type);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(fmli, "(** %s *)\ntype %s = %s\n\n", doc_sum,
                                 td_lid, tr.ml_type);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
    } else if (node->kind == CDD_FFI_NODE_FUNCTION && !node->is_variadic &&
               node->fields_count <= 30) {
      char fn_lid[128];
      char in_sig[3072];
      char out_sig[1536];
      char ret_sig[1536];
      size_t in_cnt = 0;
      size_t out_cnt = 0;
      int is_err_ret = 0;

      rc = cdd_oc5_is_error_enum_return(ir, &node->return_or_base_type,
                                        &is_err_ret);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ocaml_sanitize_lid(node->name, fn_lid, sizeof(fn_lid));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_oc5_clean_odoc_summary(node->doc, "Foreign C function call.",
                                      doc_sum, sizeof(doc_sum));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      /* Emit complete odoc header with @param for every exposed input + @return
       */
      rc = cdd_ffi_write_fmt(fml, "(** %s\n", doc_sum);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fmli, "(** %s\n", doc_sum);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      in_sig[0] = '\0';
      out_sig[0] = '\0';

      for (j = 0; j < node->fields_count; j++) {
        const cdd_ffi_field_t *fld = &node->fields[j];
        int is_out_p = 0;
        if (is_err_ret) {
          rc = cdd_oc5_is_out_param(ir, fld, &is_out_p);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        if (is_out_p) {
          ocaml5_resolved_t orv;
          char next_o[1024];
          int is_pair = 0;
          rc = cdd_oc5_is_bytes_out_pair(ir, node, j, &is_pair);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (is_pair) {
            rc = cdd_ffi_snprintf_checked(next_o, sizeof(next_o), "%s%sbytes",
                                          out_sig, out_cnt > 0 ? " * " : "");
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = cdd_ffi_snprintf_checked(out_sig, sizeof(out_sig), "%s",
                                          next_o);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            out_cnt++;
            j++;
            continue;
          }
          rc = cdd_oc5_resolve_type(ir, &fld->type, fld->type.pointer_depth - 1,
                                    &orv);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_snprintf_checked(next_o, sizeof(next_o), "%s%s%s",
                                        out_sig, out_cnt > 0 ? " * " : "",
                                        orv.ml_type);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_snprintf_checked(out_sig, sizeof(out_sig), "%s", next_o);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          out_cnt++;
        } else {
          ocaml5_resolved_t irv;
          char p_lid[96];
          char next_i[3072];
          rc = cdd_oc5_resolve_type(ir, &fld->type, fld->type.pointer_depth,
                                    &irv);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ocaml_sanitize_lid(fld->name ? fld->name : "arg", p_lid,
                                      sizeof(p_lid));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc =
              cdd_ffi_write_fmt(fml, "    @param %s Input parameter.\n", p_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_fmt(fmli, "    @param %s Input parameter.\n",
                                 p_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_snprintf_checked(next_i, sizeof(next_i), "%s%s -> ",
                                        in_sig, irv.ml_type);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_snprintf_checked(in_sig, sizeof(in_sig), "%s", next_i);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          in_cnt++;
        }
      }

      if (in_cnt == 0) {
        rc = cdd_ffi_write_str(fml, "    @param () Unit argument.\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_write_str(fmli, "    @param () Unit argument.\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_snprintf_checked(in_sig, sizeof(in_sig), "%s", "unit -> ");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }

      if (is_err_ret) {
        if (out_cnt == 0) {
          rc = cdd_ffi_snprintf_checked(ret_sig, sizeof(ret_sig), "%s",
                                        "(unit, int) result");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else if (out_cnt == 1) {
          rc = cdd_ffi_snprintf_checked(ret_sig, sizeof(ret_sig),
                                        "(%s, int) result", out_sig);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else {
          rc = cdd_ffi_snprintf_checked(ret_sig, sizeof(ret_sig),
                                        "((%s), int) result", out_sig);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      } else {
        ocaml5_resolved_t rrv;
        rc =
            cdd_oc5_resolve_type(ir, &node->return_or_base_type,
                                 node->return_or_base_type.pointer_depth, &rrv);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_snprintf_checked(ret_sig, sizeof(ret_sig), "%s",
                                      rrv.ml_type);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }

      rc = cdd_ffi_write_str(fml, "    @return Operation result. *)\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(fmli, "    @return Operation result. *)\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      rc = cdd_ffi_write_fmt(fml, "external %s : ", fn_lid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(fml, in_sig);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (in_cnt > 5) {
        rc = cdd_ffi_write_fmt(
            fml, "%s = \"cdd_ocaml_nat_%s_byte\" \"cdd_ocaml_nat_%s\"\n\n",
            ret_sig, fn_lid, fn_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else {
        rc = cdd_ffi_write_fmt(fml, "%s = \"cdd_ocaml_nat_%s\"\n\n", ret_sig,
                               fn_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }

      rc = cdd_ffi_write_fmt(fmli, "val %s : ", fn_lid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(fmli, in_sig);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fmli, "%s\n\n", ret_sig);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

cleanup: {
  return cdd_c_keep_err(cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fml)),
                        cdd_ffi_close_output_file(&fmli));
}
}

/**
 * @brief Emits `<stem>_native_stubs.h` declaring all generated OCaml C89 stub
 * entry points with complete Doxygen documentation.
 *
 * @param[in] ir Prepared FFI IR.
 * @param[in] config Generation configuration.
 * @param[in] lib_stem Sanitized library stem.
 * @return CDD_C_SUCCESS on success, or error code on I/O failure.
 */
static NO_DISCARD cdd_c_error_t emit_ocaml5_c_header(
    const cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config,
    const char *lib_stem) {
  char hdr_name[128];
  char guard[128];
  FILE *fph = NULL;
  size_t i;
  size_t j;
  cdd_c_error_t rc;

  rc = cdd_ffi_snprintf_checked(hdr_name, sizeof(hdr_name), "%s_native_stubs.h",
                                lib_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (i = 0; lib_stem[i] != '\0'; i++) {
    guard[i] = (char)toupper((unsigned char)lib_stem[i]);
  }
  guard[i] = '\0';

  rc = cdd_ffi_open_output_file(config->output_dir, hdr_name, &fph);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = cdd_ffi_write_fmt(
      fph,
      "/**\n"
      " * @file %s\n"
      " * @brief Auto-generated OCaml 5.5 C89 stub declarations for %s.\n"
      " */\n"
      "#ifndef CDD_OCAML_%s_NATIVE_STUBS_H\n"
      "/** @brief Header include guard. */\n"
      "#define CDD_OCAML_%s_NATIVE_STUBS_H\n\n",
      hdr_name, lib_stem, guard, guard);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_h;

  rc = cdd_ffi_write_str(
      fph, "#if !defined(CDD_OCAML_STUB_STANDALONE)\n"
           "#if !defined(__cplusplus) && (!defined(__STDC_VERSION__) || "
           "__STDC_VERSION__ < 199901L) && !defined(inline)\n"
           "#if defined(_MSC_VER)\n"
           "/** @brief C89 inline shim. */\n"
           "#define inline __inline\n"
           "#elif defined(__GNUC__) || defined(__clang__)\n"
           "/** @brief C89 inline shim. */\n"
           "#define inline __inline__\n"
           "#else\n"
           "/** @brief C89 inline shim. */\n"
           "#define inline\n"
           "#endif\n"
           "#endif\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup_h;
  rc = cdd_ffi_write_str(
      fph, "#ifndef CAML_NAME_SPACE\n"
           "/** @brief Restrict OCaml headers to prefixed namespace. */\n"
           "#define CAML_NAME_SPACE\n"
           "#endif\n"
           "#include <caml/mlvalues.h>\n"
           "#endif\n\n"
           "#ifdef __cplusplus\n"
           "extern \"C\" {\n"
           "#endif\n\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup_h;

  for (i = 0; i < ir->nodes_count; i++) {
    const cdd_ffi_ir_node_t *node = &ir->nodes[i];
    if (!node->name)
      continue;
    if (node->kind == CDD_FFI_NODE_STRUCT) {
      char s_lid[128];
      rc = cdd_ocaml_sanitize_lid(node->name, s_lid, sizeof(s_lid));
      if (rc != CDD_C_SUCCESS)
        goto cleanup_h;
      if (node->fields_count == 0) {
        rc = cdd_ffi_write_fmt(
            fph,
            "/**\n"
            " * @brief Wraps a raw C pointer into boxed handle `%s`.\n"
            " * @param v OCaml `nativeint` pointer address.\n"
            " * @return Newly allocated OCaml custom block.\n"
            " */\n"
            "value cdd_ocaml_%s_of_ptr(value v);\n\n"
            "/**\n"
            " * @brief Extracts the raw C pointer from boxed handle `%s`.\n"
            " * @param v OCaml custom block value.\n"
            " * @return Boxed OCaml `nativeint` pointer address.\n"
            " */\n"
            "value cdd_ocaml_%s_to_ptr(value v);\n\n",
            s_lid, s_lid, s_lid, s_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_h;
        rc = cdd_ffi_write_fmt(
            fph,
            "/**\n"
            " * @brief Checks whether boxed handle `%s` wraps a live pointer.\n"
            " * @param v OCaml custom block value.\n"
            " * @return Tagged OCaml boolean.\n"
            " */\n"
            "value cdd_ocaml_%s_is_valid(value v);\n\n",
            s_lid, s_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_h;
      } else {
        rc = cdd_ffi_write_fmt(
            fph,
            "/**\n"
            " * @brief Returns `sizeof(struct %s)` as an OCaml integer.\n"
            " * @param _unit OCaml unit value.\n"
            " * @return Tagged OCaml byte size.\n"
            " */\n"
            "value cdd_ocaml_sizeof_%s(value _unit);\n\n",
            node->name, s_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_h;
        for (j = 0; j < node->fields_count; j++) {
          const cdd_ffi_field_t *fld = &node->fields[j];
          char f_lid[128];
          if (fld->bitfield_width > 0 || !fld->name || fld->name[0] == '\0')
            continue;
          rc = cdd_ocaml_sanitize_lid(fld->name, f_lid, sizeof(f_lid));
          if (rc != CDD_C_SUCCESS)
            goto cleanup_h;
          rc = cdd_ffi_write_fmt(
              fph,
              "/**\n"
              " * @brief Returns `offsetof(struct %s, %s)` as an OCaml int.\n"
              " * @param _unit OCaml unit value.\n"
              " * @return Tagged OCaml byte offset.\n"
              " */\n"
              "value cdd_ocaml_offsetof_%s_%s(value _unit);\n\n",
              node->name, fld->name, s_lid, f_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_h;
        }
      }
    } else if (node->kind == CDD_FFI_NODE_ENUM) {
      for (j = 0; j < node->variants_count; j++) {
        const cdd_ffi_enum_variant_t *var = &node->variants[j];
        if (var->name && var->raw_spelling && var->raw_spelling[0] == 'E' &&
            isupper((unsigned char)var->raw_spelling[1])) {
          char v_lid[128];
          rc = cdd_ocaml_sanitize_lid(var->name, v_lid, sizeof(v_lid));
          if (rc != CDD_C_SUCCESS)
            goto cleanup_h;
          rc = cdd_ffi_write_fmt(
              fph,
              "/**\n"
              " * @brief Returns host compile-time value of `%s`.\n"
              " * @param _unit OCaml unit value.\n"
              " * @return Tagged OCaml integer.\n"
              " */\n"
              "value cdd_ocaml_const_%s(value _unit);\n\n",
              var->name, v_lid);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_h;
        }
      }
    } else if (node->kind == CDD_FFI_NODE_FUNCTION && !node->is_variadic &&
               node->fields_count <= 30) {
      char fn_lid[128];
      size_t in_cnt = 0;
      size_t k;
      int is_err = 0;
      rc =
          cdd_oc5_is_error_enum_return(ir, &node->return_or_base_type, &is_err);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_h;
      rc = cdd_ocaml_sanitize_lid(node->name, fn_lid, sizeof(fn_lid));
      if (rc != CDD_C_SUCCESS)
        goto cleanup_h;
      for (j = 0; j < node->fields_count; j++) {
        int is_out_p = 0;
        if (is_err) {
          rc = cdd_oc5_is_out_param(ir, &node->fields[j], &is_out_p);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_h;
        }
        if (is_out_p) {
          int is_pair = 0;
          rc = cdd_oc5_is_bytes_out_pair(ir, node, j, &is_pair);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_h;
          if (is_pair)
            j++;
        } else {
          in_cnt++;
        }
      }
      rc = cdd_ffi_write_fmt(fph,
                             "/**\n"
                             " * @brief Native OCaml 5.5 C stub for `%s`.\n",
                             node->name);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_h;
      if (in_cnt == 0) {
        rc = cdd_ffi_write_str(fph, " * @param _unit OCaml unit value.\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup_h;
      } else {
        for (k = 0; k < in_cnt; k++) {
          rc =
              cdd_ffi_write_fmt(fph, " * @param _p%lu Input OCaml value %lu.\n",
                                (unsigned long)k, (unsigned long)k);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_h;
        }
      }
      rc = cdd_ffi_write_fmt(fph,
                             " * @return Marshaled OCaml result value.\n"
                             " */\n"
                             "value cdd_ocaml_nat_%s(",
                             fn_lid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_h;
      if (in_cnt == 0) {
        rc = cdd_ffi_write_str(fph, "value _unit);\n\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup_h;
      } else {
        for (k = 0; k < in_cnt; k++) {
          rc = cdd_ffi_write_fmt(fph, "%svalue _p%lu", k > 0 ? ", " : "",
                                 (unsigned long)k);
          if (rc != CDD_C_SUCCESS)
            goto cleanup_h;
        }
        rc = cdd_ffi_write_str(fph, ");\n\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup_h;
      }

      if (in_cnt > 5) {
        rc = cdd_ffi_write_fmt(
            fph,
            "/**\n"
            " * @brief Bytecode trampoline (>5 arguments) for `%s`.\n"
            " * @param argv OCaml bytecode argument vector.\n"
            " * @param argn Argument count (%lu).\n"
            " * @return Marshaled OCaml result value.\n"
            " */\n"
            "value cdd_ocaml_nat_%s_byte(value *argv, int argn);\n\n",
            node->name, (unsigned long)in_cnt, fn_lid);
        if (rc != CDD_C_SUCCESS)
          goto cleanup_h;
      }
    }
  }

  rc = cdd_ffi_write_fmt(fph,
                         "#ifdef __cplusplus\n"
                         "}\n"
                         "#endif\n\n"
                         "#endif /* CDD_OCAML_%s_NATIVE_STUBS_H */\n",
                         guard);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_h;

cleanup_h: { return cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fph)); }
}

/**
 * @brief Emits strict C89 / OCaml 5.5 `<stem>_native_stubs.c` implementing
 * custom-block handles, POD converters, runtime-lock release, and `>5`-arg
 * bytecode trampolines.
 *
 * @param[in] ir Prepared FFI IR.
 * @param[in] config Generation configuration.
 * @param[in] lib_stem Sanitized library stem.
 * @return CDD_C_SUCCESS on success, or error code on I/O failure.
 */
static NO_DISCARD cdd_c_error_t emit_ocaml5_c_stubs(
    const cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config,
    const char *lib_stem) {
  char stub_name[128];
  const char *hdr_base = NULL;
  FILE *fp = NULL;
  size_t i;
  size_t j;
  cdd_c_error_t rc;

  rc = emit_ocaml5_c_header(ir, config, lib_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = cdd_ffi_snprintf_checked(stub_name, sizeof(stub_name),
                                "%s_native_stubs.c", lib_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_oc5_header_basename(config->input, &hdr_base);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = cdd_ffi_open_output_file(config->output_dir, stub_name, &fp);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = cdd_ffi_write_fmt(
      fp,
      "/**\n"
      " * @file %s\n"
      " * @brief Auto-generated OCaml 5.5 C runtime stubs for %s.\n"
      " */\n\n"
      "/* clang-"
      "format off */\n"
      "#include <errno.h>\n"
      "#include <stddef.h>\n"
      "#include <stdlib.h>\n"
      "#include <string.h>\n"
      "#include \"%s\"\n\n",
      stub_name, lib_stem, hdr_base);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_ffi_write_str(
      fp, "#if !defined(CDD_OCAML_STUB_STANDALONE)\n"
          "#ifndef CAML_NAME_SPACE\n"
          "/** @brief Restrict OCaml headers to prefixed namespace. */\n"
          "#define CAML_NAME_SPACE\n"
          "#endif\n"
          "#include <caml/mlvalues.h>\n"
          "#include <caml/memory.h>\n"
          "#include <caml/alloc.h>\n"
          "#include <caml/custom.h>\n"
          "#include <caml/threads.h>\n"
          "#include <caml/bigarray.h>\n"
          "#else\n");
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  /* Standalone pure-C89 mock definitions for C unit/coverage compilation */
  {
    static const char *const k_mock_lines[] = {
        "typedef long value;\n",
        "typedef long intnat;\n",
        "typedef unsigned long uintnat;\n",
        "typedef unsigned long mlsize_t;\n",
        "#define Val_unit ((value)1)\n",
        "#define Val_long(x) ((value)((((long)(x)) << 1) + 1))\n",
        "#define Long_val(x) ((long)((x) >> 1))\n",
        "#define Val_bool(x) ((x) ? (value)3 : (value)1)\n",
        "#define Bool_val(x) ((x) != (value)1)\n",
        "#define Int32_val(x) ((int32_t)Long_val(x))\n",
        "#define Int64_val(x) ((int64_t)Long_val(x))\n",
        "#define Nativeint_val(x) ((intnat)Long_val(x))\n",
        "#define Double_val(x) ((double)Long_val(x))\n",
        "#define String_val(x) ((const char *)(x))\n",
        "#define Bytes_val(x) ((unsigned char *)(x))\n",
        "#define Caml_ba_data_val(x) ((void *)(x))\n",
        "#define caml_string_length(x) strlen((const char *)(x))\n",
        "#define Data_custom_val(x) ((void *)(x))\n",
        "#define Field(x, i) (((value *)(x))[i])\n",
        "#define Store_field(b, i, v) (((value *)(b))[i] = (v))\n",
        "#define CAMLparam0() int _caml_f0 = 0\n",
        "#define CAMLparam1(a) int _caml_f0 = (int)(a)\n",
        "#define CAMLparam2(a,b) int _caml_f0 = (int)((a)+(b))\n",
        "#define CAMLparam3(a,b,c) int _caml_f0 = (int)((a)+(b)+(c))\n",
        "#define CAMLparam4(a,b,c,d) int _caml_f0 = (int)((a)+(b)+(c)+(d))\n",
        "#define CAMLparam5(a,b,c,d,e) int _caml_f0 = "
        "(int)((a)+(b)+(c)+(d)+(e))\n",
        "#define CAMLxparam1(a) enum { _caml_xp1_##a = (int)sizeof(a) }\n",
        "#define CAMLxparam2(a,b) enum { _caml_xp2_##a = "
        "(int)(sizeof(a)+sizeof(b)) }\n",
        "#define CAMLxparam3(a,b,c) enum { _caml_xp3_##a = "
        "(int)(sizeof(a)+sizeof(b)+sizeof(c)) }\n",
        "#define CAMLxparam4(a,b,c,d) enum { _caml_xp4_##a = "
        "(int)(sizeof(a)+sizeof(b)+sizeof(c)+sizeof(d)) }\n",
        "#define CAMLxparam5(a,b,c,d,e) enum { _caml_xp5_##a = "
        "(int)(sizeof(a)+sizeof(b)+sizeof(c)+sizeof(d)+sizeof(e)) }\n",
        "#define CAMLlocal1(a) value a = 0\n",
        "#define CAMLlocal2(a,b) value a = 0, b = 0\n",
        "#define CAMLlocal3(a,b,c) value a = 0, b = 0, c = 0\n",
        "#define CAMLlocal4(a,b,c,d) value a = 0, b = 0, c = 0, d = 0\n",
        "#define CAMLreturn(x) { if (_caml_f0) { _caml_f0 = 0; } return (x); "
        "}\n",
        "#define caml_release_runtime_system() do {} while (0)\n",
        "#define caml_acquire_runtime_system() do {} while (0)\n",
        "/** @brief Standalone OCaml custom_operations table. */\n",
        "struct custom_operations {\n",
        "  const char *identifier; /**< Custom block identifier. */\n",
        "  void (*finalize)(value v); /**< Finalizer callback. */\n",
        "  int (*compare)(value v1, value v2); /**< Structural comparator. "
        "*/\n",
        "  intnat (*hash)(value v); /**< Hash callback. */\n",
        "  void (*serialize)(value v, uintnat *b32, uintnat *b64); /**< "
        "Serializer. */\n",
        "  uintnat (*deserialize)(void *dst); /**< Deserializer. */\n",
        "  int (*compare_ext)(value v1, value v2); /**< External comparator. "
        "*/\n",
        "  const void *fixed_length; /**< Fixed length descriptor. */\n",
        "};\n",
        "#define custom_serialize_default NULL\n",
        "#define custom_deserialize_default NULL\n",
        "#define custom_compare_ext_default NULL\n",
        "#define custom_fixed_length_default NULL\n",
        "#define caml_alloc(w, tag) ((value)calloc(((w) ? (w) : 1u) + "
        "((tag) ? 0u : 0u), sizeof(value)))\n",
        "#define caml_alloc_tuple(w) caml_alloc((w), 0)\n",
        "#define caml_copy_int32(x) Val_long(x)\n",
        "#define caml_copy_int64(x) Val_long((long)(x))\n",
        "#define caml_copy_nativeint(x) Val_long(x)\n",
        "#define caml_copy_double(x) Val_long((long)(x))\n",
        "#define caml_copy_string(s) ((s) ? Val_unit : Val_unit)\n",
        "#define caml_alloc_initialized_string(n, p) (((n) && (p)) ? "
        "Val_unit : Val_unit)\n",
        "#define caml_alloc_custom_mem(ops, sz, mem) ((ops) ? "
        "(value)calloc(1u, ((sz) ? (sz) : 1u) + ((mem) ? 0u : 0u)) : 0)\n",
        "#endif\n",
        "#ifndef CDD_OCAML_MALLOC\n",
        "/** @brief Overridable C heap allocator macro for FFI stubs. */\n",
        "#define CDD_OCAML_MALLOC(sz) malloc(sz)\n",
        "#endif\n",
        "#ifndef CDD_OCAML_FREE_HEAP\n",
        "/** @brief Overridable C heap deallocator macro for FFI stubs. */\n",
        "#define CDD_OCAML_FREE_HEAP(p) free(p)\n",
        "#endif\n",
        "/* clang-",
        "format on */\n\n"};
    size_t mi;
    for (mi = 0; mi < sizeof(k_mock_lines) / sizeof(k_mock_lines[0]); mi++) {
      rc = cdd_ffi_write_str(fp, k_mock_lines[mi]);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

  rc = cdd_oc5_emit_type_stubs(fp, ir);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  /* 3. Emit native + bytecode (>5 args) C stubs for every function */
  for (i = 0; i < ir->nodes_count; i++) {
    const cdd_ffi_ir_node_t *node = &ir->nodes[i];
    char fn_lid[128];
    size_t in_idx[32];
    size_t in_cnt = 0;
    size_t out_cnt = 0;
    size_t first_out_idx = 0;
    int is_err_ret = 0;
    int is_dtor = 0;

    if (node->kind != CDD_FFI_NODE_FUNCTION || !node->name ||
        node->is_variadic || node->fields_count > 30) {
      continue;
    }
    rc = cdd_ocaml_sanitize_lid(node->name, fn_lid, sizeof(fn_lid));
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_oc5_is_error_enum_return(ir, &node->return_or_base_type,
                                      &is_err_ret);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    for (j = 0; j < node->fields_count; j++) {
      int is_out_p = 0;
      if (is_err_ret) {
        rc = cdd_oc5_is_out_param(ir, &node->fields[j], &is_out_p);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      if (is_out_p) {
        int is_pair = 0;
        rc = cdd_oc5_is_bytes_out_pair(ir, node, j, &is_pair);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (out_cnt == 0)
          first_out_idx = j;
        out_cnt++;
        if (is_pair)
          j++;
      } else {
        in_idx[in_cnt++] = j;
      }
    }

    if (in_cnt == 1 && node->fields_count == 1) {
      size_t si;
      for (si = 0; si < ir->nodes_count; si++) {
        if (ir->nodes[si].kind == CDD_FFI_NODE_STRUCT &&
            ir->nodes[si].fields_count == 0 && ir->nodes[si].name) {
          int dtor_match = 0;
          rc = cdd_oc5_is_destructor_for(ir, node, ir->nodes[si].name,
                                         &dtor_match);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (dtor_match) {
            is_dtor = 1;
            break;
          }
        }
      }
    }

    /* Emit file-scope typedefs for any inline unnamed function-ptr params */
    rc = cdd_oc5_emit_inline_fn_ptr_typedefs(fp, ir, node, fn_lid, is_err_ret);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    /* Prototype + Doxygen comment + signature for native stub */
    rc = cdd_ffi_write_fmt(fp,
                           "#if !defined(CDD_OCAML_HAS_STUBS_HEADER)\n"
                           "value cdd_ocaml_nat_%s(",
                           fn_lid);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (in_cnt == 0) {
      rc = cdd_ffi_write_str(fp, "value _unit");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else {
      size_t k;
      for (k = 0; k < in_cnt; k++) {
        rc = cdd_ffi_write_fmt(fp, "%svalue _p%lu", k > 0 ? ", " : "",
                               (unsigned long)k);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }
    rc = cdd_ffi_write_fmt(fp,
                           ");\n#endif\n"
                           "/**\n"
                           " * @brief Native OCaml 5.5 C stub for `%s`.\n",
                           node->name);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (in_cnt == 0) {
      rc = cdd_ffi_write_str(fp, " * @param _unit OCaml unit value.\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else {
      size_t k;
      for (k = 0; k < in_cnt; k++) {
        rc = cdd_ffi_write_fmt(fp, " * @param _p%lu Input OCaml value %lu.\n",
                               (unsigned long)k, (unsigned long)k);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }
    rc = cdd_ffi_write_fmt(fp,
                           " * @return Marshaled OCaml result value.\n */\n"
                           "value cdd_ocaml_nat_%s(",
                           fn_lid);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (in_cnt == 0) {
      rc = cdd_ffi_write_str(fp, "value _unit) {\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else {
      size_t k;
      for (k = 0; k < in_cnt; k++) {
        rc = cdd_ffi_write_fmt(fp, "%svalue _p%lu", k > 0 ? ", " : "",
                               (unsigned long)k);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      rc = cdd_ffi_write_str(fp, ") {\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    /* CAMLparam / CAMLxparam roots */
    if (in_cnt == 0) {
      rc = cdd_ffi_write_str(fp, "  CAMLparam1(_unit);\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else {
      size_t first_n = in_cnt > 5 ? 5 : in_cnt;
      size_t k;
      rc = cdd_ffi_write_fmt(fp, "  CAMLparam%lu(", (unsigned long)first_n);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      for (k = 0; k < first_n; k++) {
        rc = cdd_ffi_write_fmt(fp, "%s_p%lu", k > 0 ? ", " : "",
                               (unsigned long)k);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      rc = cdd_ffi_write_str(fp, ");\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      k = 5;
      while (k < in_cnt) {
        size_t rem = in_cnt - k;
        size_t chunk = rem > 5 ? 5 : rem;
        size_t m;
        rc = cdd_ffi_write_fmt(fp, "  CAMLxparam%lu(", (unsigned long)chunk);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        for (m = 0; m < chunk; m++) {
          rc = cdd_ffi_write_fmt(fp, "%s_p%lu", m > 0 ? ", " : "",
                                 (unsigned long)(k + m));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        rc = cdd_ffi_write_str(fp, ");\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        k += chunk;
      }
    }

    if (!is_err_ret || out_cnt == 0) {
      rc = cdd_ffi_write_str(fp, "  CAMLlocal1(_res);\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (out_cnt == 1) {
      rc = cdd_ffi_write_str(fp, "  CAMLlocal2(_res, _vtmp);\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else {
      rc = cdd_ffi_write_str(fp, "  CAMLlocal3(_res, _tup, _vtmp);\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    /* Declare C local variables BEFORE any executable statements (C89!) */
    if (is_err_ret) {
      rc = cdd_ffi_write_fmt(fp, "  %s _rc;\n",
                             node->return_or_base_type.ref_name);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (node->return_or_base_type.kind != CDD_FFI_KIND_VOID ||
               node->return_or_base_type.pointer_depth > 0) {
      ocaml5_resolved_t rrv;
      const char *ret_c;
      rc = cdd_oc5_resolve_type(ir, &node->return_or_base_type,
                                node->return_or_base_type.pointer_depth, &rrv);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      ret_c = (rrv.kind == OC5_RAW_PTR && node->return_or_base_type.is_const)
                  ? "const void *"
                  : rrv.c_decl;
      rc = cdd_ffi_write_fmt(fp, "  %s _ret;\n", ret_c);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    for (j = 0; j < node->fields_count; j++) {
      const cdd_ffi_field_t *fld = &node->fields[j];
      int is_out_p = 0;
      if (is_err_ret) {
        rc = cdd_oc5_is_out_param(ir, fld, &is_out_p);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      if (is_out_p) {
        int is_pair = 0;
        ocaml5_resolved_t orv;
        rc = cdd_oc5_is_bytes_out_pair(ir, node, j, &is_pair);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (is_pair) {
          rc = cdd_ffi_write_fmt(fp,
                                 "  uint8_t *_out_%lu = NULL;\n"
                                 "  size_t _out_%lu = 0;\n",
                                 (unsigned long)j, (unsigned long)(j + 1));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          j++;
          continue;
        }
        rc = cdd_oc5_resolve_type(ir, &fld->type, fld->type.pointer_depth - 1,
                                  &orv);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (orv.kind == OC5_POD_STRUCT) {
          rc = cdd_ffi_write_fmt(fp, "  %s _out_%lu;\n", orv.c_decl,
                                 (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else {
          rc = cdd_ffi_write_fmt(fp, "  %s _out_%lu = (%s)0;\n", orv.c_decl,
                                 (unsigned long)j, orv.c_decl);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      } else {
        ocaml5_resolved_t irv;
        rc =
            cdd_oc5_resolve_type(ir, &fld->type, fld->type.pointer_depth, &irv);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (irv.kind == OC5_FN_PTR && irv.c_decl[0] == '\0') {
          rc = cdd_ffi_snprintf_checked(irv.c_decl, sizeof(irv.c_decl),
                                        "cdd_fp_%s_%lu", fn_lid,
                                        (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        if (irv.kind == OC5_CSTR) {
          rc = cdd_ffi_write_fmt(fp, "  char *_in_%lu = NULL;\n",
                                 (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else if (irv.kind == OC5_BYTES_PTR) {
          rc = cdd_ffi_write_fmt(fp, "  uint8_t *_in_%lu = NULL;\n",
                                 (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else {
          rc = cdd_ffi_write_fmt(fp, "  %s _in_%lu;\n", irv.c_decl,
                                 (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
    }

    /* Zero-init POD `[out]` structs & pre-copy all OCaml heap inputs BEFORE
     * releasing lock */
    for (j = 0; j < node->fields_count; j++) {
      int is_out_p = 0;
      if (is_err_ret) {
        rc = cdd_oc5_is_out_param(ir, &node->fields[j], &is_out_p);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      if (is_out_p) {
        int is_pair = 0;
        ocaml5_resolved_t orv;
        rc = cdd_oc5_is_bytes_out_pair(ir, node, j, &is_pair);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (is_pair) {
          j++;
          continue;
        }
        rc = cdd_oc5_resolve_type(ir, &node->fields[j].type,
                                  node->fields[j].type.pointer_depth - 1, &orv);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (orv.kind == OC5_POD_STRUCT) {
          rc = cdd_ffi_write_fmt(fp,
                                 "  memset(&_out_%lu, 0, sizeof(_out_%lu));\n",
                                 (unsigned long)j, (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
    }

    {
      size_t k;
      for (k = 0; k < in_cnt; k++) {
        size_t fj = in_idx[k];
        ocaml5_resolved_t irv;
        char p_expr[32];
        char dst_var[32];

        rc = cdd_oc5_resolve_type(ir, &node->fields[fj].type,
                                  node->fields[fj].type.pointer_depth, &irv);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (irv.kind == OC5_FN_PTR && irv.c_decl[0] == '\0') {
          rc = cdd_ffi_snprintf_checked(irv.c_decl, sizeof(irv.c_decl),
                                        "cdd_fp_%s_%lu", fn_lid,
                                        (unsigned long)fj);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        rc = cdd_ffi_snprintf_checked(p_expr, sizeof(p_expr), "_p%lu",
                                      (unsigned long)k);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        rc = cdd_ffi_snprintf_checked(dst_var, sizeof(dst_var), "_in_%lu",
                                      (unsigned long)fj);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;

        if (irv.kind == OC5_CSTR) {
          rc = cdd_ffi_write_fmt(
              fp,
              "  {\n"
              "    size_t _slen = caml_string_length(%s);\n"
              "    _in_%lu = (char *)CDD_OCAML_MALLOC(_slen + 1u);\n"
              "    if (_in_%lu) {\n"
              "      memcpy(_in_%lu, String_val(%s), _slen);\n"
              "      _in_%lu[_slen] = '\\0';\n"
              "    }\n"
              "  }\n",
              p_expr, (unsigned long)fj, (unsigned long)fj, (unsigned long)fj,
              p_expr, (unsigned long)fj);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else if (irv.kind == OC5_BYTES_PTR) {
          rc = cdd_ffi_write_fmt(
              fp,
              "  {\n"
              "    size_t _blen = caml_string_length(%s);\n"
              "    _in_%lu = (uint8_t *)CDD_OCAML_MALLOC(_blen + 1u);\n"
              "    if (_in_%lu) {\n"
              "      memcpy(_in_%lu, Bytes_val(%s), _blen);\n"
              "      _in_%lu[_blen] = 0u;\n"
              "    }\n"
              "  }\n",
              p_expr, (unsigned long)fj, (unsigned long)fj, (unsigned long)fj,
              p_expr, (unsigned long)fj);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else {
          rc = cdd_oc5_emit_ml_to_c_assign(fp, &irv, p_expr, dst_var);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
    }

    /* Release OCaml 5 domain lock around blocking calls */
    if (node->requires_gil_release) {
      rc = cdd_ffi_write_str(fp, "  caml_release_runtime_system();\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    /* Invoke target C function */
    {
      const char *call_pfx = "  ";
      if (is_err_ret) {
        call_pfx = "  _rc = ";
      } else if (node->return_or_base_type.kind != CDD_FFI_KIND_VOID ||
                 node->return_or_base_type.pointer_depth > 0) {
        call_pfx = "  _ret = ";
      }
      rc = cdd_ffi_write_fmt(fp, "%s%s(", call_pfx, node->name);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    for (j = 0; j < node->fields_count; j++) {
      const cdd_ffi_field_t *fld = &node->fields[j];
      int is_out_p = 0;
      if (is_err_ret) {
        rc = cdd_oc5_is_out_param(ir, fld, &is_out_p);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      if (is_out_p) {
        rc = cdd_ffi_write_fmt(fp, "%s&_out_%lu", j > 0 ? ", " : "",
                               (unsigned long)j);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else {
        ocaml5_resolved_t irv;
        const char *arg_pfx = "";
        rc =
            cdd_oc5_resolve_type(ir, &fld->type, fld->type.pointer_depth, &irv);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (irv.kind == OC5_POD_STRUCT && fld->type.pointer_depth == 1) {
          arg_pfx = "&";
        } else if (irv.kind == OC5_CSTR && fld->type.is_const) {
          arg_pfx = "(const char *)";
        } else if (irv.kind == OC5_BYTES_PTR && fld->type.is_const) {
          arg_pfx = "(const uint8_t *)";
        }
        rc = cdd_ffi_write_fmt(fp, "%s%s_in_%lu", j > 0 ? ", " : "", arg_pfx,
                               (unsigned long)j);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }
    rc = cdd_ffi_write_str(fp, ");\n");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    if (node->requires_gil_release) {
      rc = cdd_ffi_write_str(fp, "  caml_acquire_runtime_system();\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    /* If destructor succeeded, null out the custom block cell to prevent
     * double-free */
    if (is_dtor) {
      ocaml5_resolved_t drv;
      rc = cdd_oc5_resolve_type(ir, &node->fields[0].type,
                                node->fields[0].type.pointer_depth, &drv);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_fmt(fp,
                             "  {\n"
                             "    struct cdd_wrap_%s *_dw = (struct "
                             "cdd_wrap_%s *)Data_custom_val(_p0);\n"
                             "    _dw->ptr = NULL;\n"
                             "  }\n",
                             drv.handle_lid, drv.handle_lid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    /* Free temporary input string/bytes copies */
    for (j = 0; j < node->fields_count; j++) {
      int is_out_p = 0;
      if (is_err_ret) {
        rc = cdd_oc5_is_out_param(ir, &node->fields[j], &is_out_p);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      if (!is_out_p) {
        ocaml5_resolved_t irv;
        rc = cdd_oc5_resolve_type(ir, &node->fields[j].type,
                                  node->fields[j].type.pointer_depth, &irv);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (irv.kind == OC5_CSTR || irv.kind == OC5_BYTES_PTR) {
          rc = cdd_ffi_write_fmt(
              fp, "  if (_in_%lu) CDD_OCAML_FREE_HEAP(_in_%lu);\n",
              (unsigned long)j, (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
    }

    /* Construct OCaml return value */
    if (is_err_ret) {
      rc = cdd_ffi_write_str(fp,
                             "  if ((int)_rc != 0) {\n"
                             "    _res = caml_alloc(1u, 1);\n"
                             "    Store_field(_res, 0u, Val_long((long)_rc));\n"
                             "    CAMLreturn(_res);\n"
                             "  }\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;

      if (out_cnt == 0) {
        rc = cdd_ffi_write_str(fp, "  _res = caml_alloc(1u, 0);\n"
                                   "  Store_field(_res, 0u, Val_unit);\n"
                                   "  CAMLreturn(_res);\n}\n\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else if (out_cnt == 1) {
        const cdd_ffi_field_t *fld = &node->fields[first_out_idx];
        int is_pair = 0;
        j = first_out_idx;
        rc = cdd_oc5_is_bytes_out_pair(ir, node, j, &is_pair);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (is_pair) {
          rc = cdd_ffi_write_fmt(
              fp,
              "  {\n"
              "    _vtmp = caml_alloc_initialized_string(_out_%lu, "
              "_out_%lu ? (const char *)_out_%lu : \"\");\n"
              "    if (_out_%lu) CDD_OCAML_FREE_HEAP(_out_%lu);\n"
              "  }\n",
              (unsigned long)(j + 1), (unsigned long)j, (unsigned long)j,
              (unsigned long)j, (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        } else {
          ocaml5_resolved_t orv;
          char cv[32];
          int owned_str =
              (fld->type.pointer_depth == 2 &&
               fld->type.kind == CDD_FFI_KIND_INT8 && !fld->type.is_const)
                  ? 1
                  : 0;
          rc = cdd_oc5_resolve_type(ir, &fld->type, fld->type.pointer_depth - 1,
                                    &orv);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_snprintf_checked(cv, sizeof(cv), "_out_%lu",
                                        (unsigned long)j);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_str(fp, "  {\n");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_oc5_emit_c_to_ml_assign(fp, &orv, cv, owned_str, "_vtmp");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          rc = cdd_ffi_write_str(fp, "  }\n");
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        rc = cdd_ffi_write_str(fp, "  _res = caml_alloc(1u, 0);\n"
                                   "  Store_field(_res, 0u, _vtmp);\n"
                                   "  CAMLreturn(_res);\n}\n\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      } else {
        size_t ti = 0;
        rc = cdd_ffi_write_fmt(fp, "  _tup = caml_alloc_tuple(%luu);\n",
                               (unsigned long)out_cnt);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        for (j = 0; j < node->fields_count; j++) {
          const cdd_ffi_field_t *fld = &node->fields[j];
          int is_out_p = 0;
          int is_pair = 0;
          rc = cdd_oc5_is_out_param(ir, fld, &is_out_p);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (!is_out_p)
            continue;
          rc = cdd_oc5_is_bytes_out_pair(ir, node, j, &is_pair);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (is_pair) {
            rc = cdd_ffi_write_fmt(
                fp,
                "  {\n"
                "    _vtmp = caml_alloc_initialized_string(_out_%lu, "
                "_out_%lu ? (const char *)_out_%lu : \"\");\n"
                "    if (_out_%lu) CDD_OCAML_FREE_HEAP(_out_%lu);\n"
                "    Store_field(_tup, %luu, _vtmp);\n"
                "  }\n",
                (unsigned long)(j + 1), (unsigned long)j, (unsigned long)j,
                (unsigned long)j, (unsigned long)j, (unsigned long)ti);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            ti++;
            j++;
          } else {
            ocaml5_resolved_t orv;
            char cv[32];
            int owned_str =
                (fld->type.pointer_depth == 2 &&
                 fld->type.kind == CDD_FFI_KIND_INT8 && !fld->type.is_const)
                    ? 1
                    : 0;
            rc = cdd_oc5_resolve_type(ir, &fld->type,
                                      fld->type.pointer_depth - 1, &orv);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = cdd_ffi_snprintf_checked(cv, sizeof(cv), "_out_%lu",
                                          (unsigned long)j);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = cdd_ffi_write_str(fp, "  {\n");
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = cdd_oc5_emit_c_to_ml_assign(fp, &orv, cv, owned_str, "_vtmp");
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = cdd_ffi_write_fmt(fp,
                                   "    Store_field(_tup, %luu, _vtmp);\n"
                                   "  }\n",
                                   (unsigned long)ti);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            ti++;
          }
        }
        rc = cdd_ffi_write_str(fp, "  _res = caml_alloc(1u, 0);\n"
                                   "  Store_field(_res, 0u, _tup);\n"
                                   "  CAMLreturn(_res);\n}\n\n");
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    } else {
      ocaml5_resolved_t rrv;
      rc = cdd_oc5_resolve_type(ir, &node->return_or_base_type,
                                node->return_or_base_type.pointer_depth, &rrv);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(fp, "  {\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_oc5_emit_c_to_ml_assign(fp, &rrv, "_ret", 0, "_res");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = cdd_ffi_write_str(fp, "  }\n  CAMLreturn(_res);\n}\n\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    /* Emit >5-arg bytecode trampoline when needed */
    if (in_cnt > 5) {
      size_t k;
      rc = cdd_ffi_write_fmt(
          fp,
          "#if !defined(CDD_OCAML_HAS_STUBS_HEADER)\n"
          "value cdd_ocaml_nat_%s_byte(value *argv, int argn);\n"
          "#endif\n"
          "/**\n"
          " * @brief Bytecode trampoline (>5 arguments) for `%s`.\n"
          " * @param argv OCaml bytecode argument vector.\n"
          " * @param argn Argument count (%lu).\n"
          " * @return Marshaled OCaml result value.\n"
          " */\n"
          "value cdd_ocaml_nat_%s_byte(value *argv, int argn) {\n"
          "  if (argn < %d)\n"
          "    return Val_unit;\n"
          "  return cdd_ocaml_nat_%s(",
          fn_lid, node->name, (unsigned long)in_cnt, fn_lid, (int)in_cnt,
          fn_lid);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      for (k = 0; k < in_cnt; k++) {
        rc = cdd_ffi_write_fmt(fp, "%sargv[%lu]", k > 0 ? ", " : "",
                               (unsigned long)k);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      rc = cdd_ffi_write_str(fp, ");\n}\n\n");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

cleanup: { return cdd_c_keep_err(rc, cdd_ffi_close_output_file(&fp)); }
}

/*
 * @brief Emits zero-dependency OCaml 5.5 native `external` bindings
 * (`<stem>_raw.mli`, `<stem>_raw.ml` using `type t = external "..."`) and
 * callable ISO C89 `<caml/mlvalues.h>` stubs (`<stem>_native_stubs.c`).
 *
 * @param[in,out] ir Extracted and topologically sorted FFI IR.
 * @param[in] config Bindings generation configuration.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_INVALID_ARGUMENT on NULL args,
 * CDD_C_ERROR_MEMORY on OOM/truncation, or CDD_C_ERROR_IO on file I/O failure.
 */
NO_DISCARD cdd_c_error_t cdd_ffi_emit_ocaml_native(
    cdd_ffi_ir_t *ir, const cdd_generate_bindings_config_t *config) {
  const char *raw_lib;
  char lib_stem[OCAML5_MAX_STEM];
  cdd_c_error_t rc;

  if (!ir || !config || !config->output_dir)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  raw_lib = config->library_name
                ? config->library_name
                : (ir->module_name ? ir->module_name : "mylib");
  rc = cdd_ocaml_sanitize_lid(raw_lib, lib_stem, sizeof(lib_stem));
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = emit_ocaml5_ml_and_mli(ir, config, lib_stem);
  if (rc != CDD_C_SUCCESS)
    return rc;

  return emit_ocaml5_c_stubs(ir, config, lib_stem);
}
