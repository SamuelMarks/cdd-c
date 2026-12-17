/**
 * @file test_ffi_ocaml5_cov_p1.h
 * @brief FFI batch-3 sanitizer/emitter edges, C header directory dual COBOL,
 * and OCaml 5 native emitter tests.
 */
#ifndef TEST_FFI_OCAML5_COV_P1_H
/** @brief Header guard for test_ffi_ocaml5_cov_p1.h */
#define TEST_FFI_OCAML5_COV_P1_H

/* clang-format off */
#include "ffi/test_ffi_batch2_edges.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Exercises remaining sanitizer, literal-normalizer, ABI-mapping,
 * zero-arg/anon/union/bitfield/array/callback/shim, and `g_fail_io_after`
 * branches across `cdd_ffi_ir_extractor.c`, `cdd_ffi_emit_ocaml.c`,
 * `cdd_ffi_emit_fortran.c`, and `cdd_ffi_emit_cobol.c`.
 *
 * @return Greatest test result.
 */
TEST test_ffi_batch3_100_percent_edges(void) {
  char buf[128];
  char small4[4];
  char small5[5];
  char small8[8];
  char long_id[280];
  char long_digits[150];
  char long_fdigits[150];
  size_t idx;
  int k;
  cdd_c_error_t rc;

  for (idx = 0; idx < 270; idx++) {
    long_id[idx] = (char)('a' + (idx % 26));
  }
  long_id[270] = '\0';

  for (idx = 0; idx < 140; idx++) {
    long_digits[idx] = '9';
    long_fdigits[idx] = (idx == 5) ? '.' : '5';
  }
  long_digits[140] = '\0';
  long_fdigits[140] = '\0';

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/b3"));

  /* 1. Remaining 3 branches in cdd_ffi_ir_extractor.c */
  {
    cdd_ffi_ir_t ext_ir;
    cdd_generate_bindings_config_t ecfg;
    ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_ofc_out/b3/nobrace.h",
                                           "struct OnlyFwdNoBraces;\n"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file(
                  "test_ofc_out/b3/f13.h",
                  "typedef (*implicit_ret_cb)(int a);\n"
                  "int my_variad_f13(int a, ...);\n"
                  "int my_fn_with_13(void (*cb)(int));\n"
                  "int __attribute__((cdecl)) fn_attr_cb(void (*cb)(int));\n"));
    memset(&ecfg, 0, sizeof(ecfg));
    memset(&ext_ir, 0, sizeof(ext_ir));
    ext_ir.nodes_count = 1;
    ext_ir.nodes_capacity = 2;
    ext_ir.nodes = (cdd_ffi_ir_node_t *)calloc(2, sizeof(cdd_ffi_ir_node_t));
    ext_ir.nodes[0].kind = CDD_FFI_NODE_STRUCT;
    ext_ir.nodes[0].name = strdup("OnlyFwdNoBraces");
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_extract_single_file_exports_test(
                                 &ext_ir, "test_ofc_out/b3/nobrace.h",
                                 "struct OnlyFwdNoBraces;\n", &ecfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(&ext_ir));

    memset(&ext_ir, 0, sizeof(ext_ir));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_extract_single_file_exports_test(
                  &ext_ir, "test_ofc_out/b3/f13.h",
                  "typedef (*implicit_ret_cb)(int a);\n"
                  "int my_variad_f13(int a, ...);\n"
                  "int my_fn_with_13(void (*cb)(int));\n"
                  "int __attribute__((cdecl)) fn_attr_cb(void (*cb)(int));\n",
                  &ecfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(&ext_ir));
  }

  /* 2. OCaml sanitizer & emitter edge cases */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ocaml_sanitize_lid(NULL, buf, sizeof(buf)));
  ASSERT_STR_EQ("unnamed_", buf);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ocaml_sanitize_lid("", buf, sizeof(buf)));
  ASSERT_STR_EQ("unnamed_", buf);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ocaml_sanitize_lid("foo1Bar", buf, sizeof(buf)));
  ASSERT_STR_EQ("foo1_bar", buf);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ocaml_sanitize_lid("_Bar", buf, sizeof(buf)));
  ASSERT_STR_EQ("_bar", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ocaml_sanitize_lid("abC", small5, sizeof(small5)));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ocaml_sanitize_lid("'abc", buf, sizeof(buf)));
  ASSERT_STR_EQ("v_'abc", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ocaml_sanitize_lid("999", small4, sizeof(small4)));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ocaml_sanitize_lid("foo--bar", buf, sizeof(buf)));
  ASSERT_STR_EQ("foo_bar", buf);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ocaml_sanitize_lid("-", buf, sizeof(buf)));
  ASSERT_STR_EQ("unnamed_", buf);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ocaml_sanitize_lid("---", buf, sizeof(buf)));
  ASSERT_STR_EQ("unnamed_", buf);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_ocaml_sanitize_uid(NULL, buf, sizeof(buf)));
  ASSERT_STR_EQ("Unnamed", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ocaml_sanitize_uid("Foo--Bar", buf, sizeof(buf)));
  ASSERT_STR_EQ("Foo_Bar", buf);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ocaml_sanitize_uid(long_id, buf, sizeof(buf)));

  /* 3. Fortran sanitizer & line-wrapper edge cases */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_fortran_sanitize_ident(NULL, 3, buf, sizeof(buf)));
  ASSERT_STR_EQ("arg_3", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_fortran_sanitize_ident("123_abc", 0, buf, sizeof(buf)));
  ASSERT_STR_EQ("f_123_abc", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_fortran_sanitize_ident("_abc", 0, buf, sizeof(buf)));
  ASSERT_STR_EQ("f_abc", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_fortran_sanitize_ident("a__b__", 0, buf, sizeof(buf)));
  ASSERT_STR_EQ("a_b", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_fortran_sanitize_ident(
                "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghi"
                "jklmnopqr",
                0, buf, sizeof(buf)));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_fortran_sanitize_ident(long_id, 0, buf, sizeof(buf)));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_fortran_sanitize_ident("integer", 0, small8, sizeof(small8)));

  {
    FILE *wfp = NULL;
    char long_cmt[280];
    char long_nosp[280];
    char long_sq[280];
    char long_sp[280];
    char all_sp[150];
    char forced_sp[150];

    long_cmt[0] = '\t';
    long_cmt[1] = '!';
    long_cmt[2] = ' ';
    for (idx = 3; idx < 265; idx++)
      long_cmt[idx] = 'c';
    long_cmt[265] = '\r';
    long_cmt[266] = '\n';
    long_cmt[267] = '\0';

    for (idx = 0; idx < 260; idx++)
      long_nosp[idx] = 'x';
    long_nosp[260] = '\0';

    long_sq[0] = '\'';
    for (idx = 1; idx < 258; idx++)
      long_sq[idx] = 'q';
    long_sq[258] = '\'';
    long_sq[259] = '\0';

    for (idx = 0; idx < 110; idx++)
      long_sp[idx] = 'a';
    long_sp[110] = ',';
    long_sp[111] = ' ';
    long_sp[112] = ' ';
    long_sp[113] = '"';
    for (idx = 114; idx < 245; idx++)
      long_sp[idx] = 's';
    long_sp[245] = '"';
    long_sp[246] = '\0';

    for (idx = 0; idx < 135; idx++)
      all_sp[idx] = ' ';
    all_sp[135] = '\0';

    for (idx = 0; idx < 120; idx++)
      forced_sp[idx] = 'x';
    forced_sp[120] = ' ';
    forced_sp[121] = ' ';
    forced_sp[122] = 'y';
    forced_sp[123] = '\0';

    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_open_output_file("test_ofc_out/b3",
                                                      "wrap_edge.f90", &wfp));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_fortran_write_wrapped_line(wfp, ""));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_fortran_write_wrapped_line(wfp, "\r\n"));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_fortran_write_wrapped_line(wfp, long_cmt));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_fortran_write_wrapped_line(wfp, long_nosp));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_fortran_write_wrapped_line(wfp, long_sq));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_fortran_write_wrapped_line(wfp, long_sp));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_fortran_write_wrapped_line(wfp, all_sp));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_fortran_write_wrapped_line(wfp, forced_sp));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_close_output_file(&wfp));

    for (k = 1; k <= 12; k++) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_open_output_file("test_ofc_out/b3",
                                                        "wrap_fail.f90", &wfp));
      g_fail_io_after = k;
      rc = cdd_fortran_write_wrapped_line(wfp, long_cmt);
      g_fail_io_after = -1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_close_output_file(&wfp));
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_IO, rc);
    }
    for (k = 1; k <= 12; k++) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_open_output_file(
                                   "test_ofc_out/b3", "wrap_fail2.f90", &wfp));
      g_fail_io_after = k;
      rc = cdd_fortran_write_wrapped_line(wfp, long_sp);
      g_fail_io_after = -1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_close_output_file(&wfp));
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_IO, rc);
    }
    for (k = 1; k <= 12; k++) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_open_output_file(
                                   "test_ofc_out/b3", "wrap_fail3.f90", &wfp));
      g_fail_io_after = k;
      rc = cdd_fortran_write_wrapped_line(wfp, all_sp);
      g_fail_io_after = -1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_close_output_file(&wfp));
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_IO, rc);
    }
  }

  /* 4. COBOL word sanitizer edge cases */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word(NULL, NULL, 0, buf, sizeof(buf)));
  ASSERT_STR_EQ("UNNAMED", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word(NULL, NULL, 1, buf, sizeof(buf)));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word("", "", 0, buf, sizeof(buf)));
  ASSERT_STR_EQ("UNNAMED", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word("", NULL, 1, buf, sizeof(buf)));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cobol_sanitize_word("XMLParser2Test", NULL, 0,
                                                   buf, sizeof(buf)));
  ASSERT_STR_EQ("XML-PARSER2-TEST", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word("a_Bc", NULL, 0, buf, sizeof(buf)));
  ASSERT_STR_EQ("A-BC", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word("XML", NULL, 0, buf, sizeof(buf)));
  ASSERT_STR_EQ("XML", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word("foo---", NULL, 0, buf, sizeof(buf)));
  ASSERT_STR_EQ("FOO", buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word(long_id, NULL, 0, buf, sizeof(buf)));
  ASSERT_EQ(
      CDD_C_ERROR_MEMORY,
      cdd_cobol_sanitize_word("long_name", NULL, 123, small8, sizeof(small8)));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cobol_sanitize_word("long_name", NULL, 12,
                                                   small8, sizeof(small8)));

  /* 5. Rich multi-emitter IR covering all remaining OCaml, Fortran & COBOL
   * branches + full I/O & OOM fault sweeps */
  {
    cdd_ffi_ir_t ir;
    cdd_ffi_ir_node_t nodes[56];
    cdd_ffi_trivia_t triv_top;
    cdd_ffi_trivia_t triv_fn;
    cdd_ffi_enum_variant_t m_var_null[1];
    cdd_ffi_enum_variant_t m_var_val[1];
    cdd_ffi_number_t num_null_spell;
    cdd_ffi_enum_variant_t evars[12];
    cdd_ffi_field_t err_fields[2];
    cdd_ffi_field_t anon_s_fields[1];
    cdd_ffi_field_t zero_sz_fields[1];
    cdd_ffi_field_t rich_s_fields[25];
    cdd_ffi_field_t u_fields[7];
    cdd_ffi_type_t cb0_ret;
    cdd_ffi_type_t cb_voidp_ret;
    cdd_ffi_type_t cb2_ret;
    cdd_ffi_field_t cb2_params[2];
    cdd_ffi_field_t fn_outs_fields[24];
    cdd_ffi_field_t fn_wrap_fields[5];
    cdd_ffi_field_t fn_farr_fields[17];
    cdd_ffi_field_t fn_cstr_ptr_fields[1];
    cdd_ffi_field_t fn_u_byval_fields[2];
    cdd_generate_bindings_config_t cfg;
    char id63_a[65];
    char long_hex[145];
    char long_bin[145];
    char long_oct[145];

    for (idx = 0; idx < 63; idx++)
      id63_a[idx] = 'z';
    id63_a[63] = '\0';

    long_hex[0] = '0';
    long_hex[1] = 'x';
    long_bin[0] = '0';
    long_bin[1] = 'b';
    long_oct[0] = '0';
    for (idx = 2; idx < 140; idx++) {
      long_hex[idx] = 'F';
      long_bin[idx] = '1';
      long_oct[idx - 1] = '7';
    }
    long_oct[139] = '7';
    long_hex[140] = '\0';
    long_bin[140] = '\0';
    long_oct[140] = '\0';

    memset(&ir, 0, sizeof(ir));
    memset(nodes, 0, sizeof(nodes));
    memset(&triv_top, 0, sizeof(triv_top));
    memset(&triv_fn, 0, sizeof(triv_fn));
    memset(m_var_null, 0, sizeof(m_var_null));
    memset(m_var_val, 0, sizeof(m_var_val));
    memset(&num_null_spell, 0, sizeof(num_null_spell));
    memset(evars, 0, sizeof(evars));
    memset(err_fields, 0, sizeof(err_fields));
    memset(anon_s_fields, 0, sizeof(anon_s_fields));
    memset(zero_sz_fields, 0, sizeof(zero_sz_fields));
    memset(rich_s_fields, 0, sizeof(rich_s_fields));
    memset(u_fields, 0, sizeof(u_fields));
    memset(&cb0_ret, 0, sizeof(cb0_ret));
    memset(&cb_voidp_ret, 0, sizeof(cb_voidp_ret));
    memset(&cb2_ret, 0, sizeof(cb2_ret));
    memset(cb2_params, 0, sizeof(cb2_params));
    memset(fn_outs_fields, 0, sizeof(fn_outs_fields));
    memset(fn_wrap_fields, 0, sizeof(fn_wrap_fields));
    memset(fn_farr_fields, 0, sizeof(fn_farr_fields));
    memset(fn_cstr_ptr_fields, 0, sizeof(fn_cstr_ptr_fields));
    memset(fn_u_byval_fields, 0, sizeof(fn_u_byval_fields));
    memset(&cfg, 0, sizeof(cfg));

    /* 0: Unnamed non-empty union BEFORE cdd_ffi_error_t (tests name == NULL in
     * builtin-err scan AND unnamed union in OCaml/COBOL tests/shim!) */
    triv_top.kind = CDD_FFI_TRIVIA_COMMENT_BLOCK;
    triv_top.text = cdd_test_mut_str("/* top trivia */");
    anon_s_fields[0].name = cdd_test_mut_str("");
    anon_s_fields[0].doc = cdd_test_mut_str("Anon field doc");
    anon_s_fields[0].type.kind = CDD_FFI_KIND_INT32;
    nodes[0].kind = CDD_FFI_NODE_UNION;
    nodes[0].name = NULL;
    nodes[0].leading_trivia = &triv_top;
    nodes[0].doc = cdd_test_mut_str("Top union doc");
    nodes[0].fields = anon_s_fields;
    nodes[0].fields_count = 1;

    /* 1: Macro named "cdd_ffi_error_t" BEFORE struct cdd_ffi_error_t */
    nodes[1].kind = CDD_FFI_NODE_MACRO;
    nodes[1].name = cdd_test_mut_str("cdd_ffi_error_t");
    nodes[1].inferred_type = CDD_FFI_MACRO_TYPE_INT;
    nodes[1].evaluated_value = cdd_test_mut_str("1_000");

    /* 2: Macro named "MyDupType" + variants[0].value == NULL */
    nodes[2].kind = CDD_FFI_NODE_MACRO;
    nodes[2].name = cdd_test_mut_str("MyDupType");
    nodes[2].variants = m_var_null;
    nodes[2].variants_count = 1;

    /* 3: Macro with variants[0].value != NULL (" ( + 42u ) ") */
    m_var_val[0].value = cdd_test_mut_str(" ( + 42u ) ");
    nodes[3].kind = CDD_FFI_NODE_MACRO;
    nodes[3].name = cdd_test_mut_str(id63_a);
    nodes[3].inferred_type = CDD_FFI_MACRO_TYPE_INT;
    nodes[3].variants = m_var_val;
    nodes[3].variants_count = 1;

    /* 4..20: Int & Float & String literal normalizer edge macros */
    nodes[4].kind = CDD_FFI_NODE_MACRO;
    nodes[4].name = cdd_test_mut_str(id63_a); /* 63-char collision! */
    nodes[4].inferred_type = CDD_FFI_MACRO_TYPE_INT;
    nodes[4].evaluated_value = cdd_test_mut_str("");

    nodes[5].kind = CDD_FFI_NODE_MACRO;
    nodes[5].name = cdd_test_mut_str("M_EMPTY_LEN");
    nodes[5].inferred_type = CDD_FFI_MACRO_TYPE_INT;
    nodes[5].evaluated_value = cdd_test_mut_str(" ( + u ) ");

    nodes[6].kind = CDD_FFI_NODE_MACRO;
    nodes[6].name = cdd_test_mut_str("M_BAD_HEX");
    nodes[6].inferred_type = CDD_FFI_MACRO_TYPE_INT;
    nodes[6].evaluated_value = cdd_test_mut_str(" - 0x1'Z ");

    nodes[7].kind = CDD_FFI_NODE_MACRO;
    nodes[7].name = cdd_test_mut_str("M_NEG_HEX");
    nodes[7].inferred_type = CDD_FFI_MACRO_TYPE_INT;
    nodes[7].evaluated_value = cdd_test_mut_str("-0x1A");

    nodes[8].kind = CDD_FFI_NODE_MACRO;
    nodes[8].name = cdd_test_mut_str("M_LONG_HEX");
    nodes[8].inferred_type = CDD_FFI_MACRO_TYPE_INT;
    nodes[8].evaluated_value = long_hex;

    nodes[9].kind = CDD_FFI_NODE_MACRO;
    nodes[9].name = cdd_test_mut_str("M_BAD_BIN");
    nodes[9].inferred_type = CDD_FFI_MACRO_TYPE_INT;
    nodes[9].evaluated_value = cdd_test_mut_str("-0b1'2");

    nodes[10].kind = CDD_FFI_NODE_MACRO;
    nodes[10].name = cdd_test_mut_str("M_LONG_BIN");
    nodes[10].inferred_type = CDD_FFI_MACRO_TYPE_INT;
    nodes[10].evaluated_value = long_bin;

    nodes[11].kind = CDD_FFI_NODE_MACRO;
    nodes[11].name = cdd_test_mut_str("M_BAD_OCT");
    nodes[11].inferred_type = CDD_FFI_MACRO_TYPE_INT;
    nodes[11].evaluated_value = cdd_test_mut_str("-07'9");

    nodes[12].kind = CDD_FFI_NODE_MACRO;
    nodes[12].name = cdd_test_mut_str("M_LONG_OCT");
    nodes[12].inferred_type = CDD_FFI_MACRO_TYPE_INT;
    nodes[12].evaluated_value = long_oct;

    nodes[13].kind = CDD_FFI_NODE_MACRO;
    nodes[13].name = cdd_test_mut_str("M_BAD_DEC");
    nodes[13].inferred_type = CDD_FFI_MACRO_TYPE_INT;
    nodes[13].evaluated_value = cdd_test_mut_str("12$3");

    nodes[14].kind = CDD_FFI_NODE_MACRO;
    nodes[14].name = cdd_test_mut_str("M_APOS_ONLY");
    nodes[14].inferred_type = CDD_FFI_MACRO_TYPE_INT;
    nodes[14].evaluated_value = cdd_test_mut_str("'''");

    nodes[15].kind = CDD_FFI_NODE_MACRO;
    nodes[15].name = cdd_test_mut_str("M_HUGE_INT");
    nodes[15].inferred_type = CDD_FFI_MACRO_TYPE_INT;
    nodes[15].evaluated_value = long_digits;

    nodes[16].kind = CDD_FFI_NODE_MACRO;
    nodes[16].name = cdd_test_mut_str("M_FLT_EMPTY");
    nodes[16].inferred_type = CDD_FFI_MACRO_TYPE_FLOAT;
    nodes[16].evaluated_value = cdd_test_mut_str("");

    nodes[17].kind = CDD_FFI_NODE_MACRO;
    nodes[17].name = cdd_test_mut_str("M_FLT_SEP");
    nodes[17].inferred_type = CDD_FFI_MACRO_TYPE_FLOAT;
    nodes[17].evaluated_value = cdd_test_mut_str("1'000.5");

    nodes[18].kind = CDD_FFI_NODE_MACRO;
    nodes[18].name = cdd_test_mut_str("M_FLT_NOCH");
    nodes[18].inferred_type = CDD_FFI_MACRO_TYPE_FLOAT;
    nodes[18].evaluated_value = cdd_test_mut_str("abc");

    nodes[19].kind = CDD_FFI_NODE_MACRO;
    nodes[19].name = cdd_test_mut_str("M_FLT_NODOT");
    nodes[19].inferred_type = CDD_FFI_MACRO_TYPE_FLOAT;
    nodes[19].evaluated_value = cdd_test_mut_str("42");

    nodes[20].kind = CDD_FFI_NODE_MACRO;
    nodes[20].name = cdd_test_mut_str("M_FLT_HUGE");
    nodes[20].inferred_type = CDD_FFI_MACRO_TYPE_FLOAT;
    nodes[20].evaluated_value = long_fdigits;

    nodes[21].kind = CDD_FFI_NODE_MACRO;
    nodes[21].name = cdd_test_mut_str("M_STR_UNQ");
    nodes[21].inferred_type = CDD_FFI_MACRO_TYPE_STRING;
    nodes[21].evaluated_value = cdd_test_mut_str("raw_unquoted");

    nodes[22].kind = CDD_FFI_NODE_MACRO;
    nodes[22].name = cdd_test_mut_str("M_UNKNOWN_KIND");
    nodes[22].inferred_type = CDD_FFI_MACRO_TYPE_UNKNOWN;
    nodes[22].evaluated_value = cdd_test_mut_str("foo");

    /* 23: Enum with doc, binary, octal 07'7, neg hex, zero, 08, null spell */
    evars[0].name = cdd_test_mut_str("EV_BIN");
    evars[0].doc = cdd_test_mut_str("Enum var doc");
    evars[0].value = cdd_test_mut_str("0b1'01");
    evars[1].name = cdd_test_mut_str("EV_NEG_BIN");
    evars[1].value = cdd_test_mut_str("-0b10");
    evars[2].name = cdd_test_mut_str("EV_OCT");
    evars[2].value = cdd_test_mut_str("07'7");
    evars[3].name = cdd_test_mut_str("EV_NEG_DEC");
    evars[3].value = cdd_test_mut_str("-42");
    evars[4].name = cdd_test_mut_str("EV_BAD_OCT_LOW");
    evars[4].value = cdd_test_mut_str("07$");
    evars[5].name = cdd_test_mut_str("EV_ZERO_APOS");
    evars[5].value = cdd_test_mut_str("0'7");
    evars[6].name = cdd_test_mut_str("EV_08");
    evars[6].value = cdd_test_mut_str("08");
    evars[7].name = cdd_test_mut_str("EV_HEX_SEP");
    evars[7].value = cdd_test_mut_str("0x1'A");
    evars[8].name = cdd_test_mut_str("EV_NEG_HEX");
    evars[8].value = cdd_test_mut_str("-0x1A");
    evars[9].name = cdd_test_mut_str("EV_NULL_SPELL");
    evars[9].value = cdd_test_mut_str("1'2");
    evars[9].number_details = &num_null_spell;
    evars[10].name = cdd_test_mut_str("EV_NEG_OCT");
    evars[10].value = cdd_test_mut_str("-077");
    evars[11].name = cdd_test_mut_str("EV_AUTO");
    evars[11].value = NULL;
    nodes[23].kind = CDD_FFI_NODE_ENUM;
    nodes[23].name = cdd_test_mut_str("EdgeEnum");
    nodes[23].variants = evars;
    nodes[23].variants_count = 12;

    /* 24: Unnamed non-empty enum */
    nodes[24].kind = CDD_FFI_NODE_ENUM;
    nodes[24].name = NULL;
    nodes[24].variants = evars;
    nodes[24].variants_count = 1;

    /* 25: Built-in cdd_ffi_error_t struct present in IR! */
    err_fields[0].name = cdd_test_mut_str("code");
    err_fields[0].type.kind = CDD_FFI_KIND_INT32;
    err_fields[1].name = cdd_test_mut_str("message");
    err_fields[1].type.kind = CDD_FFI_KIND_INT8;
    err_fields[1].type.pointer_depth = 1;
    err_fields[1].type.is_const = 1;
    nodes[25].kind = CDD_FFI_NODE_STRUCT;
    nodes[25].name = cdd_test_mut_str("cdd_ffi_error_t");
    nodes[25].fields = err_fields;
    nodes[25].fields_count = 2;

    /* 26: Opaque struct (0 fields) */
    nodes[26].kind = CDD_FFI_NODE_STRUCT;
    nodes[26].name = cdd_test_mut_str("OpaqueRec");

    /* 27: Empty union (0 fields) */
    nodes[27].kind = CDD_FFI_NODE_UNION;
    nodes[27].name = cdd_test_mut_str("EmptyUnion");

    /* 28: Unnamed struct */
    nodes[28].kind = CDD_FFI_NODE_STRUCT;
    nodes[28].name = NULL;
    nodes[28].fields = anon_s_fields;
    nodes[28].fields_count = 1;

    /* 29..30: "my_sub_t" and "sub_t" structs (substring test for
     * fortran_import_add left_ok == 0!) */
    nodes[29].kind = CDD_FFI_NODE_STRUCT;
    nodes[29].name = cdd_test_mut_str("my_sub_t");
    nodes[29].fields = anon_s_fields;
    nodes[29].fields_count = 1;

    nodes[30].kind = CDD_FFI_NODE_STRUCT;
    nodes[30].name = cdd_test_mut_str("sub_t");
    nodes[30].fields = anon_s_fields;
    nodes[30].fields_count = 1;

    /* 31: Zero-byte non-empty struct ZeroSz { MissingStruct x; } */
    zero_sz_fields[0].name = cdd_test_mut_str("x");
    zero_sz_fields[0].type.kind = CDD_FFI_KIND_STRUCT_REF;
    zero_sz_fields[0].type.ref_name = cdd_test_mut_str("MissingStruct");
    nodes[31].kind = CDD_FFI_NODE_STRUCT;
    nodes[31].name = cdd_test_mut_str("ZeroSz");
    nodes[31].fields = zero_sz_fields;
    nodes[31].fields_count = 1;

    /* 32: Function named "MyDupType" BEFORE struct MyDupType */
    triv_fn.kind = CDD_FFI_TRIVIA_COMMENT_BLOCK;
    triv_fn.text = cdd_test_mut_str("/* fn trivia */");
    nodes[32].kind = CDD_FFI_NODE_FUNCTION;
    nodes[32].name = cdd_test_mut_str("MyDupType");
    nodes[32].leading_trivia = &triv_fn;
    nodes[32].doc = cdd_test_mut_str("Fn doc");
    nodes[32].return_or_base_type.kind = CDD_FFI_KIND_VOID;

    /* 33: Struct "MyDupType" */
    rich_s_fields[0].name = cdd_test_mut_str("9lead-i32");
    rich_s_fields[0].doc = cdd_test_mut_str("Lead field doc");
    rich_s_fields[0].type.kind = CDD_FFI_KIND_INT32;
    rich_s_fields[1].name = cdd_test_mut_str("bf_a");
    rich_s_fields[1].type.kind = CDD_FFI_KIND_UINT32;
    rich_s_fields[1].bitfield_width = 3;
    rich_s_fields[2].name = cdd_test_mut_str("bf_b");
    rich_s_fields[2].type.kind = CDD_FFI_KIND_UINT32;
    rich_s_fields[2].bitfield_width = 5;
    rich_s_fields[3].name = NULL;
    rich_s_fields[3].type.kind = CDD_FFI_KIND_UINT32;
    rich_s_fields[3].bitfield_width = 2;
    rich_s_fields[4].name = long_id;
    rich_s_fields[4].type.kind = CDD_FFI_KIND_STD_SHARED_PTR;
    rich_s_fields[5].name = cdd_test_mut_str("uptr");
    rich_s_fields[5].type.kind = CDD_FFI_KIND_STD_UNIQUE_PTR;
    rich_s_fields[6].name = cdd_test_mut_str("uiptr");
    rich_s_fields[6].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    rich_s_fields[6].type.ref_name = cdd_test_mut_str("uintptr_t");
    rich_s_fields[7].name = cdd_test_mut_str("unres_td");
    rich_s_fields[7].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    rich_s_fields[7].type.ref_name = cdd_test_mut_str("MissingTypedef");
    rich_s_fields[8].name = cdd_test_mut_str("enum_as_td");
    rich_s_fields[8].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    rich_s_fields[8].type.ref_name = cdd_test_mut_str("EdgeEnum");
    rich_s_fields[9].name = cdd_test_mut_str("enum_as_st");
    rich_s_fields[9].type.kind = CDD_FFI_KIND_STRUCT_REF;
    rich_s_fields[9].type.ref_name = cdd_test_mut_str("EdgeEnum");
    rich_s_fields[10].name = cdd_test_mut_str("unres_st_arr");
    rich_s_fields[10].type.kind = CDD_FFI_KIND_STRUCT_REF;
    rich_s_fields[10].type.ref_name = cdd_test_mut_str("MissingStruct");
    rich_s_fields[10].type.array_size = 3;
    rich_s_fields[11].name = cdd_test_mut_str("unres_en");
    rich_s_fields[11].type.kind = CDD_FFI_KIND_ENUM_REF;
    rich_s_fields[11].type.ref_name = cdd_test_mut_str("MissingEnum");
    rich_s_fields[12].name = cdd_test_mut_str("c_arr");
    rich_s_fields[12].type.kind = CDD_FFI_KIND_INT32;
    rich_s_fields[12].type.array_size = 2;
    rich_s_fields[12].type.is_const = 1;
    rich_s_fields[13].name = cdd_test_mut_str("cstr_arr");
    rich_s_fields[13].type.kind = CDD_FFI_KIND_INT8;
    rich_s_fields[13].type.pointer_depth = 1;
    rich_s_fields[13].type.array_size = 4;
    rich_s_fields[14].name = cdd_test_mut_str("bool_ptr");
    rich_s_fields[14].type.kind = CDD_FFI_KIND_BOOL;
    rich_s_fields[14].type.pointer_depth = 1;
    rich_s_fields[15].name = cdd_test_mut_str("c_ptr");
    rich_s_fields[15].type.kind = CDD_FFI_KIND_INT32;
    rich_s_fields[15].type.pointer_depth = 1;
    rich_s_fields[15].type.is_const = 1;
    rich_s_fields[16].name = cdd_test_mut_str("deep_ptr");
    rich_s_fields[16].type.kind = CDD_FFI_KIND_INT32;
    rich_s_fields[16].type.pointer_depth = 35;
    cb0_ret.kind = CDD_FFI_KIND_VOID;
    rich_s_fields[17].name = NULL;
    rich_s_fields[17].type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    rich_s_fields[17].type.fn_return_type = &cb0_ret;
    rich_s_fields[18].name = cdd_test_mut_str("var_cb");
    rich_s_fields[18].type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    rich_s_fields[18].type.fn_return_type = &cb0_ret;
    rich_s_fields[18].type.fn_is_variadic = 1;
    rich_s_fields[19].name = cdd_test_mut_str("tmpl_fld");
    rich_s_fields[19].type.kind = CDD_FFI_KIND_TEMPLATE_STRUCT_REF;
    rich_s_fields[19].type.ref_name = cdd_test_mut_str("sub_t");
    rich_s_fields[20].name = cdd_test_mut_str("null_ref_st");
    rich_s_fields[20].type.kind = CDD_FFI_KIND_STRUCT_REF;
    rich_s_fields[20].type.ref_name = NULL;
    rich_s_fields[21].name = cdd_test_mut_str("f32_v");
    rich_s_fields[21].type.kind = CDD_FFI_KIND_FLOAT32;
    rich_s_fields[22].name = cdd_test_mut_str("f64_v");
    rich_s_fields[22].type.kind = CDD_FFI_KIND_FLOAT64;
    rich_s_fields[23].name = cdd_test_mut_str("fixed_cstr");
    rich_s_fields[23].type.kind = CDD_FFI_KIND_INT8;
    rich_s_fields[23].type.array_size = 8;
    rich_s_fields[24].name = cdd_test_mut_str("tail_b");
    rich_s_fields[24].type.kind = CDD_FFI_KIND_INT8;
    nodes[33].kind = CDD_FFI_NODE_STRUCT;
    nodes[33].name = cdd_test_mut_str("MyDupType");
    nodes[33].fields = rich_s_fields;
    nodes[33].fields_count = 25;

    /* 34: Union "RichUnion" with zero-sz array, normal array, ptr, opaque_ptr,
     * funptr, opaque struct, and MyDupType (triggers MyDupType lookup!) */
    u_fields[0].name = cdd_test_mut_str("u_zarr");
    u_fields[0].type.kind = CDD_FFI_KIND_STRUCT_REF;
    u_fields[0].type.ref_name = cdd_test_mut_str("MissingStruct");
    u_fields[0].type.array_size = 2;
    u_fields[1].name = cdd_test_mut_str("u_arr");
    u_fields[1].type.kind = CDD_FFI_KIND_INT32;
    u_fields[1].type.array_size = 2;
    u_fields[2].name = cdd_test_mut_str("u_ptr");
    u_fields[2].type.kind = CDD_FFI_KIND_VOID;
    u_fields[2].type.pointer_depth = 1;
    u_fields[3].name = cdd_test_mut_str("u_opqp");
    u_fields[3].type.kind = CDD_FFI_KIND_OPAQUE_PTR;
    u_fields[4].name = cdd_test_mut_str("u_fp");
    u_fields[4].type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    u_fields[5].name = cdd_test_mut_str("u_opq");
    u_fields[5].type.kind = CDD_FFI_KIND_STRUCT_REF;
    u_fields[5].type.ref_name = cdd_test_mut_str("OpaqueRec");
    u_fields[6].name = cdd_test_mut_str("u_dup");
    u_fields[6].type.kind = CDD_FFI_KIND_STRUCT_REF;
    u_fields[6].type.ref_name = cdd_test_mut_str("MyDupType");
    nodes[34].kind = CDD_FFI_NODE_UNION;
    nodes[34].name = cdd_test_mut_str("RichUnion");
    nodes[34].fields = u_fields;
    nodes[34].fields_count = 7;

    /* 35..40: Typedefs */
    nodes[35].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[35].name = cdd_test_mut_str("UnionAlias");
    nodes[35].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[35].return_or_base_type.ref_name = cdd_test_mut_str("RichUnion");

    nodes[36].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[36].name = cdd_test_mut_str("IntAlias");
    nodes[36].return_or_base_type.kind = CDD_FFI_KIND_INT32;

    nodes[37].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[37].name = cdd_test_mut_str("VoidZeroCb");
    nodes[37].return_or_base_type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    nodes[37].return_or_base_type.fn_return_type = &cb0_ret;

    cb_voidp_ret.kind = CDD_FFI_KIND_VOID;
    cb_voidp_ret.pointer_depth = 1;
    cb2_ret.kind = CDD_FFI_KIND_INT32;
    cb2_params[0].name = cdd_test_mut_str("p_a");
    cb2_params[0].type.kind = CDD_FFI_KIND_STRUCT_REF;
    cb2_params[0].type.ref_name = cdd_test_mut_str("my_sub_t");
    cb2_params[1].name = cdd_test_mut_str("p_b");
    cb2_params[1].type.kind = CDD_FFI_KIND_STRUCT_REF;
    cb2_params[1].type.ref_name = cdd_test_mut_str("sub_t");
    nodes[38].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[38].name = cdd_test_mut_str("TwoArgVoidPtrCb");
    nodes[38].return_or_base_type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    nodes[38].return_or_base_type.fn_return_type = &cb_voidp_ret;
    nodes[38].return_or_base_type.fn_params = cb2_params;
    nodes[38].return_or_base_type.fn_params_count = 2;

    nodes[39].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[39].name = cdd_test_mut_str("VarFnTd");
    nodes[39].return_or_base_type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    nodes[39].return_or_base_type.fn_return_type = &cb2_ret;
    nodes[39].return_or_base_type.fn_is_variadic = 1;

    nodes[40].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[40].name = cdd_test_mut_str("BareFnTd");
    nodes[40].return_or_base_type.kind = CDD_FFI_KIND_FUNCTION_PTR;

    /* 41: Zero-arg non-variadic function returning cdd_ffi_error_t by value */
    nodes[41].kind = CDD_FFI_NODE_FUNCTION;
    nodes[41].name = cdd_test_mut_str("zero_arg_err_fn");
    nodes[41].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[41].return_or_base_type.ref_name =
        cdd_test_mut_str("cdd_ffi_error_t");

    /* 42: Function exercising ALL [out] pointee kinds & unmarshaled [out] edge
     * cases */
    fn_outs_fields[0].name = cdd_test_mut_str("o_voidp");
    fn_outs_fields[0].type.kind = CDD_FFI_KIND_VOID;
    fn_outs_fields[0].type.pointer_depth = 1;
    fn_outs_fields[0].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[1].name = cdd_test_mut_str("o_noref");
    fn_outs_fields[1].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_outs_fields[1].type.pointer_depth = 1;
    fn_outs_fields[1].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[2].name = cdd_test_mut_str("o_miss");
    fn_outs_fields[2].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_outs_fields[2].type.ref_name = cdd_test_mut_str("MissingStruct");
    fn_outs_fields[2].type.pointer_depth = 1;
    fn_outs_fields[2].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[3].name = cdd_test_mut_str("o_empu");
    fn_outs_fields[3].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_outs_fields[3].type.ref_name = cdd_test_mut_str("EmptyUnion");
    fn_outs_fields[3].type.pointer_depth = 1;
    fn_outs_fields[3].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[4].name = cdd_test_mut_str("o_pp");
    fn_outs_fields[4].type.kind = CDD_FFI_KIND_VOID;
    fn_outs_fields[4].type.pointer_depth = 2;
    fn_outs_fields[4].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[5].name = cdd_test_mut_str("o_opqp");
    fn_outs_fields[5].type.kind = CDD_FFI_KIND_OPAQUE_PTR;
    fn_outs_fields[5].type.pointer_depth = 1;
    fn_outs_fields[5].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[6].name = cdd_test_mut_str("o_bool");
    fn_outs_fields[6].type.kind = CDD_FFI_KIND_BOOL;
    fn_outs_fields[6].type.pointer_depth = 1;
    fn_outs_fields[6].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[7].name = cdd_test_mut_str("o_i8");
    fn_outs_fields[7].type.kind = CDD_FFI_KIND_INT8;
    fn_outs_fields[7].type.pointer_depth = 1;
    fn_outs_fields[7].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[8].name = cdd_test_mut_str("o_u8");
    fn_outs_fields[8].type.kind = CDD_FFI_KIND_UINT8;
    fn_outs_fields[8].type.pointer_depth = 1;
    fn_outs_fields[8].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[9].name = cdd_test_mut_str("o_i16");
    fn_outs_fields[9].type.kind = CDD_FFI_KIND_INT16;
    fn_outs_fields[9].type.pointer_depth = 1;
    fn_outs_fields[9].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[10].name = cdd_test_mut_str("o_u16");
    fn_outs_fields[10].type.kind = CDD_FFI_KIND_UINT16;
    fn_outs_fields[10].type.pointer_depth = 1;
    fn_outs_fields[10].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[11].name = cdd_test_mut_str("o_u32");
    fn_outs_fields[11].type.kind = CDD_FFI_KIND_UINT32;
    fn_outs_fields[11].type.pointer_depth = 1;
    fn_outs_fields[11].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[12].name = cdd_test_mut_str("o_i64");
    fn_outs_fields[12].type.kind = CDD_FFI_KIND_INT64;
    fn_outs_fields[12].type.pointer_depth = 1;
    fn_outs_fields[12].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[13].name = cdd_test_mut_str("o_u64");
    fn_outs_fields[13].type.kind = CDD_FFI_KIND_UINT64;
    fn_outs_fields[13].type.pointer_depth = 1;
    fn_outs_fields[13].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[14].name = cdd_test_mut_str("o_uni");
    fn_outs_fields[14].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_outs_fields[14].type.ref_name = cdd_test_mut_str("RichUnion");
    fn_outs_fields[14].type.pointer_depth = 1;
    fn_outs_fields[14].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[15].name = cdd_test_mut_str("o_st_norm");
    fn_outs_fields[15].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_outs_fields[15].type.ref_name = cdd_test_mut_str("sub_t");
    fn_outs_fields[15].type.pointer_depth = 1;
    fn_outs_fields[15].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[16].name = cdd_test_mut_str("o_enm");
    fn_outs_fields[16].type.kind = CDD_FFI_KIND_ENUM_REF;
    fn_outs_fields[16].type.ref_name = cdd_test_mut_str("EdgeEnum");
    fn_outs_fields[16].type.pointer_depth = 1;
    fn_outs_fields[16].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[17].name = cdd_test_mut_str("o_enm_miss");
    fn_outs_fields[17].type.kind = CDD_FFI_KIND_ENUM_REF;
    fn_outs_fields[17].type.ref_name = cdd_test_mut_str("MissingEnum");
    fn_outs_fields[17].type.pointer_depth = 1;
    fn_outs_fields[17].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[18].name = cdd_test_mut_str("o_enm_null");
    fn_outs_fields[18].type.kind = CDD_FFI_KIND_ENUM_REF;
    fn_outs_fields[18].type.ref_name = NULL;
    fn_outs_fields[18].type.pointer_depth = 1;
    fn_outs_fields[18].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[19].name = cdd_test_mut_str("o_td");
    fn_outs_fields[19].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn_outs_fields[19].type.ref_name = cdd_test_mut_str("IntAlias");
    fn_outs_fields[19].type.pointer_depth = 1;
    fn_outs_fields[19].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[20].name = cdd_test_mut_str("in_err");
    fn_outs_fields[20].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_outs_fields[20].type.ref_name = cdd_test_mut_str("cdd_ffi_error_t");
    fn_outs_fields[20].type.pointer_depth = 1;
    fn_outs_fields[20].intent = CDD_FFI_INTENT_IN;
    fn_outs_fields[21].name = cdd_test_mut_str("err1");
    fn_outs_fields[21].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_outs_fields[21].type.ref_name = cdd_test_mut_str("cdd_ffi_error_t");
    fn_outs_fields[21].type.pointer_depth = 1;
    fn_outs_fields[21].intent = CDD_FFI_INTENT_OUT;
    fn_outs_fields[22].name = cdd_test_mut_str("err_none");
    fn_outs_fields[22].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_outs_fields[22].type.ref_name = cdd_test_mut_str("cdd_ffi_error_t");
    fn_outs_fields[22].type.pointer_depth = 1;
    fn_outs_fields[22].intent = CDD_FFI_INTENT_UNKNOWN;
    fn_outs_fields[23].name = cdd_test_mut_str("dup_byval");
    fn_outs_fields[23].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_outs_fields[23].type.ref_name = cdd_test_mut_str("MyDupType");
    nodes[42].kind = CDD_FFI_NODE_FUNCTION;
    nodes[42].name = cdd_test_mut_str("mega_out_fn");
    nodes[42].return_or_base_type.kind = CDD_FFI_KIND_INT32;
    nodes[42].fields = fn_outs_fields;
    nodes[42].fields_count = 24;

    /* 43: Variadic wrapped function returning void* with err**, [inout] void*,
     * [inout] int32*, [out] int32*, and const int32 */
    fn_wrap_fields[0].name = cdd_test_mut_str("err_pp");
    fn_wrap_fields[0].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_wrap_fields[0].type.ref_name = cdd_test_mut_str("cdd_ffi_error_t");
    fn_wrap_fields[0].type.pointer_depth = 2;
    fn_wrap_fields[1].name = cdd_test_mut_str("io_voidp");
    fn_wrap_fields[1].type.kind = CDD_FFI_KIND_VOID;
    fn_wrap_fields[1].type.pointer_depth = 1;
    fn_wrap_fields[1].intent = CDD_FFI_INTENT_INOUT;
    fn_wrap_fields[2].name = cdd_test_mut_str("io_i32");
    fn_wrap_fields[2].type.kind = CDD_FFI_KIND_INT32;
    fn_wrap_fields[2].type.pointer_depth = 1;
    fn_wrap_fields[2].intent = CDD_FFI_INTENT_INOUT;
    fn_wrap_fields[3].name = cdd_test_mut_str("out_v");
    fn_wrap_fields[3].type.kind = CDD_FFI_KIND_INT32;
    fn_wrap_fields[3].type.pointer_depth = 1;
    fn_wrap_fields[3].intent = CDD_FFI_INTENT_OUT;
    fn_wrap_fields[4].name = cdd_test_mut_str("in_v");
    fn_wrap_fields[4].type.kind = CDD_FFI_KIND_INT32;
    fn_wrap_fields[4].type.is_const = 1;
    nodes[43].kind = CDD_FFI_NODE_FUNCTION;
    nodes[43].name = cdd_test_mut_str("var_wrapped_fn");
    nodes[43].return_or_base_type.kind = CDD_FFI_KIND_VOID;
    nodes[43].return_or_base_type.pointer_depth = 1;
    nodes[43].fields = fn_wrap_fields;
    nodes[43].fields_count = 5;
    nodes[43].is_variadic = 1;

    /* 44: Fortran/COBOL array/pointer/template/substring-import edge function
     */
    fn_farr_fields[0].name = cdd_test_mut_str("arr_out");
    fn_farr_fields[0].type.kind = CDD_FFI_KIND_INT32;
    fn_farr_fields[0].type.array_size = 4;
    fn_farr_fields[0].size_bytes = 16;
    fn_farr_fields[0].intent = CDD_FFI_INTENT_OUT;
    fn_farr_fields[1].name = cdd_test_mut_str("arr_io");
    fn_farr_fields[1].type.kind = CDD_FFI_KIND_INT32;
    fn_farr_fields[1].type.array_size = 4;
    fn_farr_fields[1].intent = CDD_FFI_INTENT_INOUT;
    fn_farr_fields[2].name = cdd_test_mut_str("arr_in");
    fn_farr_fields[2].type.kind = CDD_FFI_KIND_INT8;
    fn_farr_fields[2].type.array_size = 8;
    fn_farr_fields[2].intent = CDD_FFI_INTENT_IN;
    fn_farr_fields[3].name = cdd_test_mut_str("arr_const_no_intent");
    fn_farr_fields[3].type.kind = CDD_FFI_KIND_INT32;
    fn_farr_fields[3].type.array_size = 2;
    fn_farr_fields[3].type.is_const = 1;
    fn_farr_fields[4].name = cdd_test_mut_str("enum_as_st_param");
    fn_farr_fields[4].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_farr_fields[4].type.ref_name = cdd_test_mut_str("EdgeEnum");
    fn_farr_fields[5].name = cdd_test_mut_str("arr_ptrs");
    fn_farr_fields[5].type.kind = CDD_FFI_KIND_INT32;
    fn_farr_fields[5].type.pointer_depth = 1;
    fn_farr_fields[5].type.array_size = 3;
    fn_farr_fields[5].intent = CDD_FFI_INTENT_OUT;
    fn_farr_fields[6].name = cdd_test_mut_str("cu8_str");
    fn_farr_fields[6].type.kind = CDD_FFI_KIND_UINT8;
    fn_farr_fields[6].type.pointer_depth = 1;
    fn_farr_fields[6].type.is_const = 1;
    fn_farr_fields[7].name = cdd_test_mut_str("in_nc_cstr");
    fn_farr_fields[7].type.kind = CDD_FFI_KIND_INT8;
    fn_farr_fields[7].type.pointer_depth = 1;
    fn_farr_fields[7].intent = CDD_FFI_INTENT_IN;
    fn_farr_fields[8].name = cdd_test_mut_str("cstr_out");
    fn_farr_fields[8].type.kind = CDD_FFI_KIND_INT8;
    fn_farr_fields[8].type.pointer_depth = 1;
    fn_farr_fields[8].type.is_const = 1;
    fn_farr_fields[8].intent = CDD_FFI_INTENT_OUT;
    fn_farr_fields[9].name = cdd_test_mut_str("cstr_io");
    fn_farr_fields[9].type.kind = CDD_FFI_KIND_INT8;
    fn_farr_fields[9].type.pointer_depth = 1;
    fn_farr_fields[9].type.is_const = 1;
    fn_farr_fields[9].intent = CDD_FFI_INTENT_INOUT;
    fn_farr_fields[10].name = cdd_test_mut_str("fp_ptr");
    fn_farr_fields[10].type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    fn_farr_fields[10].type.pointer_depth = 1;
    fn_farr_fields[11].name = cdd_test_mut_str("in_nc_i32");
    fn_farr_fields[11].type.kind = CDD_FFI_KIND_INT32;
    fn_farr_fields[11].type.pointer_depth = 1;
    fn_farr_fields[11].intent = CDD_FFI_INTENT_IN;
    fn_farr_fields[12].name = cdd_test_mut_str("in_mysub");
    fn_farr_fields[12].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_farr_fields[12].type.ref_name = cdd_test_mut_str("my_sub_t");
    fn_farr_fields[13].name = cdd_test_mut_str("in_sub");
    fn_farr_fields[13].type.kind = CDD_FFI_KIND_TEMPLATE_STRUCT_REF;
    fn_farr_fields[13].type.ref_name = cdd_test_mut_str("sub_t");
    fn_farr_fields[13].type.pointer_depth = 1;
    fn_farr_fields[13].intent = CDD_FFI_INTENT_IN;
    fn_farr_fields[14].name = cdd_test_mut_str("tmpl_val");
    fn_farr_fields[14].type.kind = CDD_FFI_KIND_TEMPLATE_STRUCT_REF;
    fn_farr_fields[14].type.ref_name = cdd_test_mut_str("sub_t");
    fn_farr_fields[15].name = cdd_test_mut_str("opq_p");
    fn_farr_fields[15].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_farr_fields[15].type.ref_name = cdd_test_mut_str("OpaqueRec");
    fn_farr_fields[15].type.pointer_depth = 1;
    fn_farr_fields[15].intent = CDD_FFI_INTENT_OUT;
    fn_farr_fields[16].name = cdd_test_mut_str("fp_byval");
    fn_farr_fields[16].type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    nodes[44].kind = CDD_FFI_NODE_FUNCTION;
    nodes[44].name = cdd_test_mut_str("arr_and_ptr_fn");
    nodes[44].return_or_base_type.kind = CDD_FFI_KIND_OPAQUE_PTR;
    nodes[44].fields = fn_farr_fields;
    nodes[44].fields_count = 17;

    /* 45..51: cstr-arg & shim-routed functions */
    fn_cstr_ptr_fields[0].name = cdd_test_mut_str("s");
    fn_cstr_ptr_fields[0].type.kind = CDD_FFI_KIND_INT8;
    fn_cstr_ptr_fields[0].type.pointer_depth = 1;
    fn_cstr_ptr_fields[0].type.is_const = 1;
    nodes[45].kind = CDD_FFI_NODE_FUNCTION;
    nodes[45].name = cdd_test_mut_str("cstr_ret_ptr");
    nodes[45].return_or_base_type.kind = CDD_FFI_KIND_VOID;
    nodes[45].return_or_base_type.pointer_depth = 1;
    nodes[45].fields = fn_cstr_ptr_fields;
    nodes[45].fields_count = 1;

    nodes[46].kind = CDD_FFI_NODE_FUNCTION;
    nodes[46].name = cdd_test_mut_str("cstr_ret_fp");
    nodes[46].return_or_base_type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    nodes[46].fields = fn_cstr_ptr_fields;
    nodes[46].fields_count = 1;

    nodes[47].kind = CDD_FFI_NODE_FUNCTION;
    nodes[47].name = cdd_test_mut_str("cstr_ret_opq");
    nodes[47].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[47].return_or_base_type.ref_name = cdd_test_mut_str("OpaqueRec");
    nodes[47].fields = fn_cstr_ptr_fields;
    nodes[47].fields_count = 1;

    fn_u_byval_fields[0].name = cdd_test_mut_str("u_in");
    fn_u_byval_fields[0].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_u_byval_fields[0].type.ref_name = cdd_test_mut_str("RichUnion");
    fn_u_byval_fields[1].name = cdd_test_mut_str("z_in");
    fn_u_byval_fields[1].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn_u_byval_fields[1].type.ref_name = cdd_test_mut_str("ZeroSz");
    nodes[48].kind = CDD_FFI_NODE_FUNCTION;
    nodes[48].name = cdd_test_mut_str("union_roundtrip");
    nodes[48].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[48].return_or_base_type.ref_name = cdd_test_mut_str("RichUnion");
    nodes[48].fields = fn_u_byval_fields;
    nodes[48].fields_count = 2;

    /* Shim-routed functions returning const int, FUNCTION_PTR, and const void*
     */
    nodes[49].kind = CDD_FFI_NODE_FUNCTION;
    nodes[49].name = cdd_test_mut_str("shim_ret_const_int");
    nodes[49].return_or_base_type.kind = CDD_FFI_KIND_INT32;
    nodes[49].return_or_base_type.is_const = 1;
    nodes[49].fields = fn_u_byval_fields;
    nodes[49].fields_count = 1;

    nodes[50].kind = CDD_FFI_NODE_FUNCTION;
    nodes[50].name = cdd_test_mut_str("shim_ret_fp");
    nodes[50].return_or_base_type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    nodes[50].fields = fn_u_byval_fields;
    nodes[50].fields_count = 1;

    /* 51: Unnamed 0-param variadic function returning const void* */
    nodes[51].kind = CDD_FFI_NODE_FUNCTION;
    nodes[51].name = NULL;
    nodes[51].return_or_base_type.kind = CDD_FFI_KIND_VOID;
    nodes[51].return_or_base_type.pointer_depth = 1;
    nodes[51].return_or_base_type.is_const = 1;
    nodes[51].is_variadic = 1;

    /* 52: Empty enum (variants_count == 0) */
    nodes[52].kind = CDD_FFI_NODE_ENUM;
    nodes[52].name = cdd_test_mut_str("EmptyEnum");

    /* 53: Quoted string macro */
    nodes[53].kind = CDD_FFI_NODE_MACRO;
    nodes[53].name = cdd_test_mut_str("M_STR_QUOTED");
    nodes[53].inferred_type = CDD_FFI_MACRO_TYPE_STRING;
    nodes[53].evaluated_value = cdd_test_mut_str("\"quoted_str\"");

    /* 54: Shim-routed function returning void */
    nodes[54].kind = CDD_FFI_NODE_FUNCTION;
    nodes[54].name = cdd_test_mut_str("shim_ret_void");
    nodes[54].return_or_base_type.kind = CDD_FFI_KIND_VOID;
    nodes[54].fields = fn_u_byval_fields;
    nodes[54].fields_count = 1;

    /* 55: C-string-arg function returning void */
    nodes[55].kind = CDD_FFI_NODE_FUNCTION;
    nodes[55].name = cdd_test_mut_str("cstr_arg_void");
    nodes[55].return_or_base_type.kind = CDD_FFI_KIND_VOID;
    nodes[55].fields = fn_cstr_ptr_fields;
    nodes[55].fields_count = 1;

    ir.nodes = nodes;
    ir.nodes_count = 56;
    ir.module_name = cdd_test_mut_str("My--Edge--Mod--");

    /* Run with library_name == NULL while ir.module_name != NULL! */
    cfg.output_dir = "test_ofc_out/b3";
    cfg.library_name = NULL;
    cfg.module_name = "---";
    cfg.generate_tests = 1;

    /* Test relaxed ABI layout fallback failures on Fortran & COBOL */
    for (k = 1; k <= 80; k++) {
      g_cdd_step_fail = k;
      rc = cdd_ffi_emit_fortran(&ir, &cfg);
      g_cdd_step_fail = 0;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_NEQ(CDD_C_SUCCESS, rc);
    }
    for (k = 1; k <= 80; k++) {
      g_cdd_step_fail = k;
      rc = cdd_ffi_emit_cobol(&ir, &cfg);
      g_cdd_step_fail = 0;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_NEQ(CDD_C_SUCCESS, rc);
    }

    g_cdd_alloc_fail = 2;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_ffi_emit_fortran(&ir, &cfg));
    g_cdd_alloc_fail = 2;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_ffi_emit_cobol(&ir, &cfg));
    g_cdd_alloc_fail = 0;

    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_ocaml(&ir, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_fortran(&ir, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_cobol(&ir, &cfg));

    /* Also run with library_name == ""! */
    cfg.library_name = "";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_cobol(&ir, &cfg));

    /* Full I/O fault sweeps while nodes[51].is_variadic == 1! */
    g_ffi_fast_sink_io = 1;
    for (k = 1; k <= 4000; k++) {
      g_fail_io_after = k;
      rc = cdd_ffi_emit_ocaml(&ir, &cfg);
      g_fail_io_after = -1;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_IO, rc);
    }
    for (k = 1; k <= 4000; k++) {
      g_fail_io_after = k;
      rc = cdd_ffi_emit_fortran(&ir, &cfg);
      g_fail_io_after = -1;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_IO, rc);
    }
    for (k = 1; k <= 8000; k++) {
      g_fail_io_after = k;
      rc = cdd_ffi_emit_cobol(&ir, &cfg);
      g_fail_io_after = -1;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_IO, rc);
    }
    for (k = 1; k <= 8000; k++) {
      g_ffi_emit_fail_step = k;
      rc = cdd_ffi_emit_ocaml(&ir, &cfg);
      g_ffi_emit_fail_step = 0;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_NEQ(CDD_C_SUCCESS, rc);
    }
    for (k = 1; k <= 8000; k++) {
      g_ffi_emit_fail_step = k;
      rc = cdd_ffi_emit_fortran(&ir, &cfg);
      g_ffi_emit_fail_step = 0;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_NEQ(CDD_C_SUCCESS, rc);
    }
    for (k = 1; k <= 8000; k++) {
      g_ffi_emit_fail_step = k;
      rc = cdd_ffi_emit_cobol(&ir, &cfg);
      g_ffi_emit_fail_step = 0;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_NEQ(CDD_C_SUCCESS, rc);
    }
    g_ffi_fast_sink_io = 0;

    /* Also test ir.module_name == NULL, library_name == NULL, non-variadic
     * unnamed fn, and char* [4] return */
    ir.module_name = NULL;
    cfg.library_name = NULL;
    nodes[51].is_variadic = 0;
    nodes[51].return_or_base_type.kind = CDD_FFI_KIND_INT8;
    nodes[51].return_or_base_type.array_size = 4;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_ocaml(&ir, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_fortran(&ir, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_cobol(&ir, &cfg));

    /* Zero-function IR: OOM + I/O sweeps + Fortran CONTAINS flags */
    ir.nodes_count = 2; /* Only nodes[0..1] (0 functions) */
    for (k = 1; k <= 50; k++) {
      g_cdd_alloc_fail = k;
      rc = cdd_ffi_emit_cobol(&ir, &cfg);
      g_cdd_alloc_fail = 0;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    for (k = 1; k <= 50; k++) {
      g_cdd_strdup_fail = k;
      rc = cdd_ffi_emit_cobol(&ir, &cfg);
      g_cdd_strdup_fail = 0;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    }
    for (k = 1; k <= 200; k++) {
      g_fail_io_after = k;
      rc = cdd_ffi_emit_cobol(&ir, &cfg);
      g_fail_io_after = -1;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_IO, rc);
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_fortran(&ir, &cfg));

    /* Only has_cstr_ret_wrapper == 1 (no union, no cstr arg) */
    {
      cdd_ffi_ir_t cstr_ir;
      cdd_ffi_ir_node_t cstr_fn;
      memset(&cstr_ir, 0, sizeof(cstr_ir));
      memset(&cstr_fn, 0, sizeof(cstr_fn));
      cstr_fn.kind = CDD_FFI_NODE_FUNCTION;
      cstr_fn.name = cdd_test_mut_str("only_cstr_ret");
      cstr_fn.return_or_base_type.kind = CDD_FFI_KIND_INT8;
      cstr_fn.return_or_base_type.pointer_depth = 1;
      cstr_ir.nodes = &cstr_fn;
      cstr_ir.nodes_count = 1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_fortran(&cstr_ir, &cfg));

      /* Only has_cstr_arg_wrapper == 1 (no union, no cstr ret) */
      cstr_fn.return_or_base_type.kind = CDD_FFI_KIND_VOID;
      cstr_fn.return_or_base_type.pointer_depth = 0;
      cstr_fn.fields = fn_cstr_ptr_fields;
      cstr_fn.fields_count = 1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_fortran(&cstr_ir, &cfg));
    }
  }

  PASS();
}

/**
 * @brief Tests C89 directory/umbrella header extraction (negative/errno/hex
 * enums, multi-array C structs, `T **out` pointers, `long`/`size_t` LP64
 * widths, export filtering) and Dual Fixed/Free 72-column COBOL copybook
 * emission.
 *
 * @return Greatest test result.
 */
TEST test_ffi_c_header_dir_and_dual_cobol(void) {
  const char *hdr_a_1 = "/** @file a_types.h */\n"
                        "#ifndef DEMO_A_TYPES_H\n"
                        "#define DEMO_A_TYPES_H\n"
                        "#define NO_DISCARD\n"
                        "#define C_ABSTRACT_HTTP_API\n"
                        "/** @brief Unified status enum. */\n"
                        "NO_DISCARD typedef enum NO_DISCARD DemoErr {\n"
                        "#if defined(NONEXISTENT_ERR_OVERRIDE) || \\\n"
                        "    defined(NONEXISTENT_ERR_OVERRIDE_2)\n"
                        "  DEMO_ERR_IGN = -9999,\n"
                        "#else\n"
                        "  DEMO_OK = 0,\n"
                        "#endif\n"
                        "  DEMO_ERR_NEG = -1000,\n"
                        "  DEMO_ERR_OOM = -ENOMEM,\n"
                        "  DEMO_ERR_HEX = 0x20,\n"
                        "  DEMO_ERR_SHIFT = (1 << 3)\n"
                        "} demo_err_t;\n";
  const char *hdr_a_2 =
      "#define demo_strdup demo_strdup\n"
      "#define DEMO_CYC_A DEMO_CYC_B\n"
      "#define DEMO_CYC_B DEMO_CYC_A\n"
      "struct DemoClient;\n"
      "typedef struct DemoClient DemoClient_t;\n"
      "typedef unsigned long demo_ulong_t;\n"
      "typedef int (*demo_chunk_cb)(void *user_data, const void *chunk, "
      "size_t len);\n";
  const char *hdr_a_3 = "struct DemoVeryLongConfigurationDescriptorRecord {\n"
                        "  char magic_prefix[4];\n"
                        "  char second_tag[8];\n"
                        "  signed char s_byte;\n"
                        "  short int s_port;\n"
                        "  unsigned short int u_flags;\n"
                        "  signed int s_code;\n"
                        "  unsigned u_mask;\n"
                        "  long l_offset;\n"
                        "  size_t buf_cap;\n"
                        "  demo_ulong_t custom_ul;\n"
                        "  demo_err_t last_status;\n"
                        "  demo_chunk_cb on_chunk;\n"
                        "};\n"
                        "#endif\n";
  const char *hdr_b_1 =
      "/** @file b_api.h */\n"
      "#ifndef DEMO_B_API_H\n"
      "#define DEMO_B_API_H\n"
      "#include \"a_types.h\"\n"
      "/**\n"
      " * @brief Initializes a client handle.\n"
      " * @param[out] out_client Output client handle pointer.\n"
      " * @param[in] argv String vector.\n"
      " * @param[in] fixed_id 16-byte ID.\n"
      " */\n";
  const char *hdr_b_2 =
      "C_ABSTRACT_HTTP_API NO_DISCARD demo_err_t demo_client_init(\n"
      "    DemoClient_t **out_client, char *argv[4],\n"
      "    const char fixed_id[16], int[4]);\n"
      "int unexported_internal_mock_helper(const char *s);\n"
      "#ifdef C_ABSTRACT_HTTP_IMPLEMENTATION\n"
      "int ignored_amalgamation_body(void) { return 0; }\n"
      "#endif\n"
      "#endif\n";
  char hdr_a_buf[2048];
  char hdr_b_buf[1024];
  cdd_generate_bindings_config_t cfg;
  cdd_ffi_ir_t *dir_ir = NULL;
  char *cpy_txt = NULL;
  char *cbl_txt = NULL;
  const char *line_p;
  int k;
  cdd_c_error_t rc;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ffi_snprintf_checked(hdr_a_buf, sizeof(hdr_a_buf), "%s%s%s",
                                     hdr_a_1, hdr_a_2, hdr_a_3));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ffi_snprintf_checked(hdr_b_buf, sizeof(hdr_b_buf), "%s%s",
                                     hdr_b_1, hdr_b_2));

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_ir_extract_dir_exports(NULL, NULL, &dir_ir));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_ir_extract_dir_exports("test_ofc_out", NULL, NULL));

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/c_hdr_dir"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/c_hdr_cob"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_ofc_out/c_hdr_dir/a_types.h", hdr_a_buf));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_ofc_out/c_hdr_dir/b_api.h", hdr_b_buf));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_ofc_out/c_hdr_dir/ignore.txt", "ignored\n"));

  memset(&cfg, 0, sizeof(cfg));
  cfg.input = "test_ofc_out/c_hdr_dir";
  cfg.output_dir = "test_ofc_out/c_hdr_cob";
  cfg.target_langs = "cobol";
  cfg.library_name = "demo_c_hdr";
  cfg.module_name = "demo_c_hdr_mod";
  cfg.generate_tests = 1;

  rc = cdd_generate_bindings(&cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  /* Also test recursive single-umbrella header mode */
  cfg.input = "test_ofc_out/c_hdr_dir/b_api.h";
  cfg.recursive_includes = 1;
  rc = cdd_generate_bindings(&cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  /* OOM sweeps on directory extraction */
  for (k = 1; k <= 120; k++) {
    g_cdd_alloc_fail = k;
    rc =
        cdd_ffi_ir_extract_dir_exports("test_ofc_out/c_hdr_dir", &cfg, &dir_ir);
    g_cdd_alloc_fail = 0;
    if (rc == CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(dir_ir));
      C_CDD_FREE(dir_ir);
      dir_ir = NULL;
      break;
    }
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
  }
  for (k = 1; k <= 120; k++) {
    g_cdd_strdup_fail = k;
    rc =
        cdd_ffi_ir_extract_dir_exports("test_ofc_out/c_hdr_dir", &cfg, &dir_ir);
    g_cdd_strdup_fail = 0;
    if (rc == CDD_C_SUCCESS) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(dir_ir));
      C_CDD_FREE(dir_ir);
      dir_ir = NULL;
      break;
    }
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
  }

  ASSERT_EQ(
      CDD_C_SUCCESS,
      ofc_read_text_file("test_ofc_out/c_hdr_cob/demo_c_hdr.cpy", &cpy_txt));
  ASSERT_EQ(CDD_C_SUCCESS,
            ofc_read_text_file("test_ofc_out/c_hdr_cob/demo_c_hdr_mod.cbl",
                               &cbl_txt));

  /* Verify negative, errno, hex, and bitshift enum constants */
  ASSERT(strstr(cpy_txt, "VALUE -1000.") != NULL);
  ASSERT(strstr(cpy_txt, "VALUE -12.") != NULL);
  ASSERT(strstr(cpy_txt, "VALUE 32.") != NULL);
  ASSERT(strstr(cpy_txt, "VALUE 8.") != NULL);
  /* Verify both array fields survived (not collapsed) */
  ASSERT(strstr(cpy_txt, "MAGIC-PREFIX") != NULL);
  ASSERT(strstr(cpy_txt, "OCCURS 4 TIMES") != NULL);
  ASSERT(strstr(cpy_txt, "SECOND-TAG") != NULL);
  ASSERT(strstr(cpy_txt, "OCCURS 8 TIMES") != NULL);
  /* Verify unexported helper was filtered out while C_ABSTRACT_HTTP_API kept */
  ASSERT(strstr(cbl_txt, "demo_client_init") != NULL);
  ASSERT(strstr(cbl_txt, "unexported_internal_mock_helper") == NULL);
  /* Verify parameter array decay (zero OCCURS in LINKAGE SECTION) & 100% doc
   * tags */
  ASSERT(strstr(cbl_txt, "OCCURS ") == NULL);
  ASSERT(strstr(cbl_txt, "*> @file ") != NULL);
  ASSERT(strstr(cbl_txt, "*> @module ") != NULL);
  ASSERT(strstr(cbl_txt, "*> @subprogram ") != NULL);
  ASSERT(strstr(cbl_txt, "*> @param ") != NULL);
  ASSERT(strstr(cbl_txt, "*> @return ") != NULL);
  ASSERT(strstr(cpy_txt, "*> @file ") != NULL);
  ASSERT(strstr(cpy_txt, "*> @record ") != NULL);
  ASSERT(strstr(cpy_txt, "*> @field ") != NULL);

  /* Verify every single line in `.cpy` fits within 72 columns */
  line_p = cpy_txt;
  while (*line_p != '\0') {
    const char *nl = strchr(line_p, '\n');
    size_t llen = nl ? (size_t)(nl - line_p) : strlen(line_p);
    if (llen > 0 && line_p[llen - 1] == '\r')
      llen--;
    ASSERT(llen <= 72);
    if (!nl)
      break;
    line_p = nl + 1;
  }

#if !defined(_WIN32)
  {
    const char *fixed_prog = "       IDENTIFICATION DIVISION.\n"
                             "       PROGRAM-ID. TDUALFIX.\n"
                             "       DATA DIVISION.\n"
                             "       WORKING-STORAGE SECTION.\n"
                             "       COPY \"demo_c_hdr.cpy\".\n"
                             "       PROCEDURE DIVISION.\n"
                             "           GOBACK.\n";
    int sys_rc;
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_ofc_out/c_hdr_cob/tdualfix.cob", fixed_prog));
    sys_rc = system("command -v cobc >/dev/null 2>&1");
    if (sys_rc == 0) {
      sys_rc = system("(cd test_ofc_out/c_hdr_cob && "
                      "cobc -fsyntax-only --fixed -Wall -Wextra -Werror "
                      "-Wcolumn-overflow -I . tdualfix.cob && "
                      "cobc -fsyntax-only --free -Wall -Wextra -Werror "
                      "-I . tdualfix.cob && "
                      "cobc -fsyntax-only --free -Wall -I . "
                      "demo_c_hdr_mod.cbl)");
      ASSERT_EQ(0, sys_rc);
    }
  }
#endif

  free(cpy_txt);
  free(cbl_txt);
  PASS();
}

/**
 * @brief Tests `cdd_ffi_emit_ocaml_native` (`ocaml5` / `ocaml_native`),
 * `_Check_return_ enum` + multiline inline Doxygen enum comments, `>5`-arg
 * bytecode trampolines, custom-block destructors, POD records, `Bigarray`,
 * `g_fail_io_after` sweep, and optional `ocamlc` 5.5 compile smoke checks.
 *
 * @return Greatest test result.
 */
TEST test_ffi_ocaml5_native_emitter_and_c_orm_hdr(void) {
  static const char *const k_hdr_lines[] = {
      "#ifndef DEMO_OC5_H\n",
      "#define DEMO_OC5_H\n",
      "#include <stddef.h>\n",
      "#include <stdint.h>\n",
      "#include <errno.h>\n",
      "#if !defined(inline) /* comment in directive */\n",
      "#define inline __inline__\n",
      "#endif\n",
      "#ifndef _Bool\n",
      "#define _Bool int\n",
      "#endif\n",
      "#if defined(_MSC_VER)\n",
      "typedef _Check_return_ enum {\n",
      "#else\n",
      "typedef enum {\n",
      "#endif\n",
      "  OCAML_ORM_OK = 0,\n",
      "  OCAML_ORM_ERR_MEM = 1, /**< Out of memory,\n",
      "                              allocation failed */\n",
      "  OCAML_ORM_ERR_SQL = 2,\n",
      "  OCAML_ORM_ERR_REFUSED = ECONNREFUSED\n",
      "} ocaml_orm_error_t;\n",
      "typedef uint8_t ocaml_orm_bigbytes_t;\n",
      "typedef int (*demo_progress_cb)(int64_t now, void *ud);\n",
      "struct demo_db;\n",
      "typedef struct demo_db demo_db_t;\n",
      "struct demo_pod {\n",
      "  uint32_t limbs[4];\n",
      "  int32_t scale;\n",
      "  char tag[16];\n",
      "  uint8_t raw_bytes[8];\n",
      "};\n",
      "typedef struct demo_pod demo_pod_t;\n",
      "/** @brief Connects DB. @blocking @param[in] url URL. @param[out] "
      "out_db Handle. @return Error. */\n",
      "OCAML_ORM_EXPORT OCAML_ORM_NO_DISCARD ocaml_orm_error_t "
      "demo_connect(const char *url, demo_db_t **out_db);\n",
      "/** @brief Closes DB. @param[in] db Handle. @return Error. */\n",
      "OCAML_ORM_EXPORT OCAML_ORM_NO_DISCARD ocaml_orm_error_t "
      "demo_db_disconnect(demo_db_t *db);\n",
      "/** @brief >5 args test. @param[out] out_sum Sum. @param[out] out_pod "
      "Pod. @return Error. */\n",
      "OCAML_ORM_EXPORT OCAML_ORM_NO_DISCARD ocaml_orm_error_t demo_many(\n",
      "  demo_db_t *db, int32_t a, int64_t b, double c, const uint8_t *raw, "
      "size_t raw_len,\n",
      "  const ocaml_orm_bigbytes_t *ba, const demo_pod_t *in_pod,\n",
      "  int64_t *out_sum, demo_pod_t *out_pod);\n",
      "/** @brief Bytes out test. @param[out] out_buf Bytes. @param[out] "
      "out_len Len. @return Error. */\n",
      "OCAML_ORM_EXPORT OCAML_ORM_NO_DISCARD ocaml_orm_error_t demo_bytes(\n",
      "  demo_db_t *db, demo_progress_cb cb, void (*dtor)(void *), uint8_t "
      "**out_buf, size_t *out_len);\n",
      "/** @brief Raw ptr bridge test. @param[in] raw_in Addr. @param[out] "
      "out_raw Addr out. @return Error. */\n",
      "OCAML_SERDE_EXPORT OCAML_SERDE_NO_DISCARD ocaml_orm_error_t demo_ptr(\n",
      "  uintptr_t raw_in, uintptr_t *out_raw);\n",
      "#endif\n"};
  char hdr_src[2048];
  size_t hi;
  cdd_generate_bindings_config_t cfg;
  char *raw_ml = NULL;
  char *raw_mli = NULL;
  char *nat_c = NULL;
  int k;
  cdd_c_error_t rc;

  hdr_src[0] = '\0';
  for (hi = 0; hi < sizeof(k_hdr_lines) / sizeof(k_hdr_lines[0]); hi++) {
    CDD_STRCAT(hdr_src, sizeof(hdr_src), k_hdr_lines[hi]);
  }

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_emit_ocaml_native(NULL, NULL));

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/oc5"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_ofc_out/oc5/demo_oc5.h", hdr_src));

  memset(&cfg, 0, sizeof(cfg));
  cfg.input = "test_ofc_out/oc5/demo_oc5.h";
  cfg.output_dir = "test_ofc_out/oc5";
  cfg.target_langs = "ocaml,ocaml5,ir";
  cfg.library_name = "demo_oc5";
  cfg.opaque_pointers = 1;
  cfg.recursive_includes = 1;

  rc = cdd_generate_bindings(&cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  ASSERT_EQ(CDD_C_SUCCESS,
            ofc_read_text_file("test_ofc_out/oc5/demo_oc5_raw.ml", &raw_ml));
  ASSERT_EQ(CDD_C_SUCCESS,
            ofc_read_text_file("test_ofc_out/oc5/demo_oc5_raw.mli", &raw_mli));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      ofc_read_text_file("test_ofc_out/oc5/demo_oc5_native_stubs.c", &nat_c));

  ASSERT(strstr(raw_ml, "type demo_db = external \"cdd_ocaml_demo_db\"") !=
         NULL);
  ASSERT(strstr(raw_ml, "let ocaml_orm_err_mem = 1") != NULL);
  ASSERT(strstr(raw_ml, "cdd_ocaml_const_ocaml_orm_err_refused") != NULL);
  ASSERT(strstr(raw_ml, "sizeof_demo_pod") != NULL);
  ASSERT(strstr(raw_ml, "offsetof_demo_pod_scale") != NULL);
  ASSERT(strstr(raw_ml, "allocation_failed") == NULL);
  ASSERT(strstr(raw_ml, "Bigarray.Array1.t") != NULL);
  ASSERT(strstr(raw_ml, "\"cdd_ocaml_nat_demo_many_byte\"") != NULL);
  ASSERT(strstr(nat_c, "if (demo_db_disconnect(w->ptr) != 0)") != NULL);
  ASSERT(strstr(nat_c, "caml_release_runtime_system();") != NULL);
  ASSERT(strstr(nat_c, "cdd_ocaml_nat_demo_many_byte") != NULL);

  {
    char *ct_ml = NULL;
    char *ct_mli = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              ofc_read_text_file("test_ofc_out/oc5/demo_oc5.ml", &ct_ml));
    ASSERT_EQ(CDD_C_SUCCESS,
              ofc_read_text_file("test_ofc_out/oc5/demo_oc5.mli", &ct_mli));
    ASSERT(strstr(ct_ml, "DEMO_OC5_LIB_PATH") != NULL);
    ASSERT(strstr(ct_ml, "Ocaml_orm_error_t.to_result _ret") != NULL);
    ASSERT(strstr(ct_mli, "ocaml_orm_error_t) result") != NULL);
    free(ct_ml);
    free(ct_mli);
  }

  for (k = 1; k <= 6; k++) {
    g_fail_io_after = k;
    rc = cdd_generate_bindings(&cfg);
    g_fail_io_after = -1;
    if (rc == CDD_C_SUCCESS)
      break;
    ASSERT_EQ(CDD_C_ERROR_IO, rc);
  }

  free(raw_ml);
  free(raw_mli);
  free(nat_c);
  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_FFI_OCAML5_COV_P1_H */
