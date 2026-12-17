/**
 * @file test_ffi_ocaml5_cov_p2.h
 * @brief Exhaustive OCaml 5 native emitter, Fortran, COBOL, and Ctypes branch
 * coverage tests and suites.
 */
#ifndef TEST_FFI_OCAML5_COV_P2_H
/** @brief Header guard for test_ffi_ocaml5_cov_p2.h */
#define TEST_FFI_OCAML5_COV_P2_H

/* clang-format off */
#include "ffi/test_ffi_ocaml5_cov_p1.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Exhaustive Fortran, COBOL, OCaml Ctypes, and OCaml 5 native emitter
 * branch and fault sweeps (part 2).
 *
 * @return Greatest test result.
 */
TEST test_ffi_ocaml5_and_c_hdr_100_percent_coverage_p2(void) {
  cdd_c_error_t rc;
  int k;

  /* 4. Fortran, COBOL, and OCaml (Ctypes) targeted remaining branch edges */
  {
    cdd_ffi_ir_t ir;
    cdd_ffi_ir_node_t *nodes =
        (cdd_ffi_ir_node_t *)calloc(28, sizeof(cdd_ffi_ir_node_t));
    cdd_ffi_enum_variant_t evs[5];
    cdd_ffi_enum_variant_t evs2[2];
    cdd_ffi_field_t u_flds[2];
    cdd_ffi_field_t s_flds[4];
    cdd_ffi_field_t fn1_flds[21];
    cdd_ffi_field_t fn2_flds[1];
    cdd_ffi_field_t fn3_flds[6];
    char long_oc_doc[560];
    cdd_generate_bindings_config_t cfg;

    ASSERT(nodes != NULL);
    memset(&ir, 0, sizeof(ir));
    memset(evs, 0, sizeof(evs));
    memset(evs2, 0, sizeof(evs2));
    memset(u_flds, 0, sizeof(u_flds));
    memset(s_flds, 0, sizeof(s_flds));
    memset(fn1_flds, 0, sizeof(fn1_flds));
    memset(fn2_flds, 0, sizeof(fn2_flds));
    memset(fn3_flds, 0, sizeof(fn3_flds));
    memset(long_oc_doc, 0, sizeof(long_oc_doc));
    memset(&cfg, 0, sizeof(cfg));
    CDD_STRCPY(long_oc_doc, sizeof(long_oc_doc), "/*< (x) a/b\n* ");
    memset(long_oc_doc + strlen(long_oc_doc), 'q', 545 - strlen(long_oc_doc));
    long_oc_doc[545] = '\0';

    /* 0: Enum with colliding capitalized variant names + errno constant */
    evs[0].name = cdd_test_mut_str("dup_v");
    evs[0].value = cdd_test_mut_str("0");
    evs[0].doc = cdd_test_mut_str(
        "/** @brief Has (* and *) and [a]{b}@c\r\n\t* @file f */");
    evs[1].name = cdd_test_mut_str("Dup_v");
    evs[1].value = cdd_test_mut_str("1");
    evs[1].doc = cdd_test_mut_str("/* plain (p) a/b */");
    evs[2].name = cdd_test_mut_str("EAGAIN");
    evs[2].value = cdd_test_mut_str("11");
    evs[2].raw_spelling = cdd_test_mut_str("EAGAIN");
    evs[3].name = cdd_test_mut_str("EnumNotErrno");
    evs[3].value = cdd_test_mut_str("12");
    evs[3].raw_spelling = cdd_test_mut_str("EnumNotErrno");
    evs[3].doc = long_oc_doc;
    evs[4].name = NULL;
    nodes[0].kind = CDD_FFI_NODE_ENUM;
    nodes[0].name = cdd_test_mut_str("my_raw_enum");
    nodes[0].doc = cdd_test_mut_str("\n@brief");
    nodes[0].variants = evs;
    nodes[0].variants_count = 5;

    /* 1: Typedef to enum ending in _error_t */
    nodes[1].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[1].name = cdd_test_mut_str("alias_error_t");
    nodes[1].doc = cdd_test_mut_str("/** doc no brief @module m */");
    nodes[1].return_or_base_type.kind = CDD_FFI_KIND_ENUM_REF;
    nodes[1].return_or_base_type.ref_name = cdd_test_mut_str("my_raw_enum");

    /* 2: Union with size_bytes = 8, and 3: Union with size_bytes = 0 */
    u_flds[0].name = cdd_test_mut_str("u_i64");
    u_flds[0].type.kind = CDD_FFI_KIND_INT64;
    u_flds[0].size_bytes = 8;
    u_flds[0].doc = cdd_test_mut_str("/**   *   */");
    nodes[2].kind = CDD_FFI_NODE_UNION;
    nodes[2].name = cdd_test_mut_str("SizedUnion");
    nodes[2].size_bytes = 8;
    nodes[2].fields = u_flds;
    nodes[2].fields_count = 1;

    nodes[3].kind = CDD_FFI_NODE_UNION;
    nodes[3].name = cdd_test_mut_str("ZeroUnion");
    nodes[3].doc = cdd_test_mut_str("/*< single star angle */");
    nodes[3].size_bytes = 0;

    /* 4: Struct clash_s with field `item` + 32-bit word & ZeroUnion fields */
    s_flds[0].name = cdd_test_mut_str("item");
    s_flds[0].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    s_flds[0].type.ref_name = cdd_test_mut_str("SizedUnion");
    s_flds[0].size_bytes = 8;
    s_flds[1].name = cdd_test_mut_str("sz32");
    s_flds[1].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    s_flds[1].type.ref_name = cdd_test_mut_str("size_t");
    s_flds[1].size_bytes = 4;
    s_flds[2].name = cdd_test_mut_str("lng32");
    s_flds[2].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    s_flds[2].type.ref_name = cdd_test_mut_str("long");
    s_flds[2].size_bytes = 4;
    s_flds[3].name = cdd_test_mut_str("zu_fld");
    s_flds[3].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    s_flds[3].type.ref_name = cdd_test_mut_str("ZeroUnion");
    s_flds[3].size_bytes = 0;
    nodes[4].kind = CDD_FFI_NODE_STRUCT;
    nodes[4].name = cdd_test_mut_str("clash_s");
    nodes[4].doc = cdd_test_mut_str("/**   *  */");
    nodes[4].size_bytes = 16;
    nodes[4].fields = s_flds;
    nodes[4].fields_count = 4;

    /* 5: Typedef to clash_s, 6: PtrTd, 7: FnTd, 8: ScalarTd, 9: bigbytes_t */
    nodes[5].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[5].name = cdd_test_mut_str("clash_s_td");
    nodes[5].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[5].return_or_base_type.ref_name = cdd_test_mut_str("clash_s");
    nodes[5].size_bytes = 8;

    nodes[6].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[6].name = cdd_test_mut_str("PtrTd");
    nodes[6].return_or_base_type.kind = CDD_FFI_KIND_INT32;
    nodes[6].return_or_base_type.pointer_depth = 1;

    nodes[7].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[7].name = cdd_test_mut_str("FnTd");
    nodes[7].return_or_base_type.kind = CDD_FFI_KIND_FUNCTION_PTR;

    nodes[8].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[8].name = cdd_test_mut_str("ScalarTd");
    nodes[8].return_or_base_type.kind = CDD_FFI_KIND_INT32;
    nodes[8].size_bytes = 4;

    nodes[9].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[9].name = cdd_test_mut_str("demo_bigbytes_t");
    nodes[9].return_or_base_type.kind = CDD_FFI_KIND_UINT8;

    /* 10: Struct ending in _error_t (non-enum for ocaml_is_err_enum_return) */
    nodes[10].kind = CDD_FFI_NODE_STRUCT;
    nodes[10].name = cdd_test_mut_str("struct_error_t");

    /* 11: Function `clash_s_item` exercising COBOL/Fortran/OCaml param edges */
    fn1_flds[0].name = cdd_test_mut_str("io_cstr");
    fn1_flds[0].type.kind = CDD_FFI_KIND_INT8;
    fn1_flds[0].type.pointer_depth = 1;
    fn1_flds[0].intent = CDD_FFI_INTENT_INOUT;
    fn1_flds[1].name = cdd_test_mut_str("io_ipp");
    fn1_flds[1].type.kind = CDD_FFI_KIND_INT32;
    fn1_flds[1].type.pointer_depth = 2;
    fn1_flds[1].intent = CDD_FFI_INTENT_INOUT;
    fn1_flds[2].name = cdd_test_mut_str("unk_ipp");
    fn1_flds[2].type.kind = CDD_FFI_KIND_INT32;
    fn1_flds[2].type.pointer_depth = 2;
    fn1_flds[3].name = cdd_test_mut_str("p_sref_ptd");
    fn1_flds[3].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn1_flds[3].type.ref_name = cdd_test_mut_str("PtrTd");
    fn1_flds[3].type.pointer_depth = 1;
    fn1_flds[3].type.is_const = 1;
    fn1_flds[4].name = cdd_test_mut_str("p_sref_ftd");
    fn1_flds[4].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn1_flds[4].type.ref_name = cdd_test_mut_str("FnTd");
    fn1_flds[4].type.pointer_depth = 1;
    fn1_flds[4].type.is_const = 1;
    fn1_flds[5].name = cdd_test_mut_str("p_tref_null");
    fn1_flds[5].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn1_flds[5].type.ref_name = NULL;
    fn1_flds[5].type.pointer_depth = 1;
    fn1_flds[5].type.is_const = 1;
    fn1_flds[6].name = cdd_test_mut_str("p_tref_sz");
    fn1_flds[6].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn1_flds[6].type.ref_name = cdd_test_mut_str("size_t");
    fn1_flds[6].type.pointer_depth = 1;
    fn1_flds[6].intent = CDD_FFI_INTENT_OUT;
    fn1_flds[7].name = cdd_test_mut_str("p_tref_ul");
    fn1_flds[7].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn1_flds[7].type.ref_name = cdd_test_mut_str("unsigned long");
    fn1_flds[7].type.pointer_depth = 1;
    fn1_flds[7].type.is_const = 1;
    fn1_flds[8].name = cdd_test_mut_str("p_tref_ssz");
    fn1_flds[8].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn1_flds[8].type.ref_name = cdd_test_mut_str("ssize_t");
    fn1_flds[8].type.pointer_depth = 1;
    fn1_flds[8].type.is_const = 1;
    fn1_flds[9].name = cdd_test_mut_str("p_tref_long");
    fn1_flds[9].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn1_flds[9].type.ref_name = cdd_test_mut_str("long");
    fn1_flds[9].type.pointer_depth = 1;
    fn1_flds[9].type.is_const = 1;
    fn1_flds[10].name = cdd_test_mut_str("p_tref_enum");
    fn1_flds[10].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn1_flds[10].type.ref_name = cdd_test_mut_str("my_raw_enum");
    fn1_flds[10].type.pointer_depth = 1;
    fn1_flds[10].type.is_const = 1;
    fn1_flds[11].name = cdd_test_mut_str("p_tref_std");
    fn1_flds[11].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn1_flds[11].type.ref_name = cdd_test_mut_str("ScalarTd");
    fn1_flds[11].type.pointer_depth = 1;
    fn1_flds[11].type.is_const = 1;
    fn1_flds[12].name = cdd_test_mut_str("p_tref_ptd");
    fn1_flds[12].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn1_flds[12].type.ref_name = cdd_test_mut_str("PtrTd");
    fn1_flds[12].type.pointer_depth = 1;
    fn1_flds[12].type.is_const = 1;
    fn1_flds[13].name = cdd_test_mut_str("p_tref_ftd");
    fn1_flds[13].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn1_flds[13].type.ref_name = cdd_test_mut_str("FnTd");
    fn1_flds[13].type.pointer_depth = 1;
    fn1_flds[13].type.is_const = 1;
    fn1_flds[14].name = cdd_test_mut_str("p_tref_u0");
    fn1_flds[14].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn1_flds[14].type.ref_name = cdd_test_mut_str("ZeroUnion");
    fn1_flds[15].name = cdd_test_mut_str("p_tref_arr");
    fn1_flds[15].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn1_flds[15].type.ref_name = cdd_test_mut_str("ScalarTd");
    fn1_flds[15].type.array_size = 2;
    fn1_flds[16].name = cdd_test_mut_str("byval_s");
    fn1_flds[16].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fn1_flds[16].type.ref_name = cdd_test_mut_str("clash_s");
    fn1_flds[17].name = cdd_test_mut_str("out_bb");
    fn1_flds[17].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn1_flds[17].type.ref_name = cdd_test_mut_str("demo_bigbytes_t");
    fn1_flds[17].type.pointer_depth = 1;
    fn1_flds[17].intent = CDD_FFI_INTENT_OUT;
    fn1_flds[18].name = cdd_test_mut_str("unk_cstr");
    fn1_flds[18].type.kind = CDD_FFI_KIND_INT8;
    fn1_flds[18].type.pointer_depth = 1;
    fn1_flds[18].intent = CDD_FFI_INTENT_UNKNOWN;
    fn1_flds[19].name = cdd_test_mut_str("p_tref_struct");
    fn1_flds[19].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn1_flds[19].type.ref_name = cdd_test_mut_str("clash_s");
    fn1_flds[19].type.pointer_depth = 1;
    fn1_flds[19].type.is_const = 1;
    fn1_flds[20].name = cdd_test_mut_str("out_std_err");
    fn1_flds[20].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn1_flds[20].type.ref_name = cdd_test_mut_str("ScalarTd");
    fn1_flds[20].type.pointer_depth = 1;
    fn1_flds[20].intent = CDD_FFI_INTENT_OUT;
    nodes[11].kind = CDD_FFI_NODE_FUNCTION;
    nodes[11].name = cdd_test_mut_str("clash_s_item");
    nodes[11].doc = cdd_test_mut_str("\nleading_nl");
    nodes[11].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[11].return_or_base_type.ref_name = cdd_test_mut_str("alias_error_t");
    nodes[11].fields = fn1_flds;
    nodes[11].fields_count = 21;

    /* 12: Unnamed Fortran cstr wrapper function (node->name == NULL) */
    fn2_flds[0].name = cdd_test_mut_str("cs");
    fn2_flds[0].type.kind = CDD_FFI_KIND_INT8;
    fn2_flds[0].type.pointer_depth = 1;
    fn2_flds[0].type.is_const = 1;
    nodes[12].kind = CDD_FFI_NODE_FUNCTION;
    nodes[12].name = NULL;
    nodes[12].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[12].return_or_base_type.ref_name =
        cdd_test_mut_str("c_abstract_http_error_t");
    nodes[12].fields = fn2_flds;
    nodes[12].fields_count = 1;

    /* 13: OCaml pointee_zero_expr / check_out_param / struct_error_t edges */
    fn3_flds[0].name = cdd_test_mut_str("out_ipp");
    fn3_flds[0].type.kind = CDD_FFI_KIND_INT32;
    fn3_flds[0].type.pointer_depth = 2;
    fn3_flds[0].intent = CDD_FFI_INTENT_OUT;
    fn3_flds[1].name = cdd_test_mut_str("out_tds");
    fn3_flds[1].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn3_flds[1].type.ref_name = cdd_test_mut_str("clash_s_td");
    fn3_flds[1].type.pointer_depth = 1;
    fn3_flds[1].intent = CDD_FFI_INTENT_UNKNOWN;
    fn3_flds[2].name = cdd_test_mut_str("out_uptr");
    fn3_flds[2].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn3_flds[2].type.ref_name = cdd_test_mut_str("uintptr_t");
    fn3_flds[2].type.pointer_depth = 1;
    fn3_flds[2].intent = CDD_FFI_INTENT_OUT;
    fn3_flds[3].name = cdd_test_mut_str("out_std");
    fn3_flds[3].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn3_flds[3].type.ref_name = cdd_test_mut_str("ScalarTd");
    fn3_flds[3].type.pointer_depth = 1;
    fn3_flds[3].intent = CDD_FFI_INTENT_OUT;
    fn3_flds[4].name = cdd_test_mut_str("out_ptd");
    fn3_flds[4].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fn3_flds[4].type.ref_name = cdd_test_mut_str("PtrTd");
    fn3_flds[4].type.pointer_depth = 1;
    fn3_flds[4].intent = CDD_FFI_INTENT_OUT;
    nodes[13].kind = CDD_FFI_NODE_FUNCTION;
    nodes[13].name = cdd_test_mut_str("oc_out_edges");
    nodes[13].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[13].return_or_base_type.ref_name = cdd_test_mut_str("struct_error_t");
    nodes[13].fields = fn3_flds;
    nodes[13].fields_count = 5;

    /* 14..19: Enum starting with EPERM + _error_t typedef edge cases */
    evs2[0].name = cdd_test_mut_str("EPERM");
    evs2[0].value = cdd_test_mut_str("1");
    evs2[0].raw_spelling = cdd_test_mut_str("EPERM");
    nodes[14].kind = CDD_FFI_NODE_ENUM;
    nodes[14].name = cdd_test_mut_str("errno_first_enum");
    nodes[14].variants = evs2;
    nodes[14].variants_count = 1;

    nodes[15].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[15].name = cdd_test_mut_str("ptr_error_t");
    nodes[15].return_or_base_type.kind = CDD_FFI_KIND_INT32;
    nodes[15].return_or_base_type.pointer_depth = 1;

    nodes[16].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[16].name = cdd_test_mut_str("scalar_error_t");
    nodes[16].return_or_base_type.kind = CDD_FFI_KIND_INT32;

    nodes[17].kind = CDD_FFI_NODE_FUNCTION;
    nodes[17].name = cdd_test_mut_str("oc_ret_short");
    nodes[17].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[17].return_or_base_type.ref_name = cdd_test_mut_str("short_t");

    nodes[18].kind = CDD_FFI_NODE_FUNCTION;
    nodes[18].name = cdd_test_mut_str("oc_ret_ptr_err");
    nodes[18].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[18].return_or_base_type.ref_name = cdd_test_mut_str("ptr_error_t");

    nodes[19].kind = CDD_FFI_NODE_FUNCTION;
    nodes[19].name = cdd_test_mut_str("oc_ret_scalar_err");
    nodes[19].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[19].return_or_base_type.ref_name = cdd_test_mut_str("scalar_error_t");

    ir.nodes = nodes;
    ir.nodes_count = 20;
    ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/fco_edges"));
    cfg.output_dir = "test_ofc_out/fco_edges";
    cfg.library_name = "fco_edges";

    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_fortran(&ir, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_cobol(&ir, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_ocaml(&ir, &cfg));

    g_ffi_fast_sink_io = 1;
    for (k = 1; k <= 4000; k++) {
      g_ffi_emit_fail_step = k;
      rc = cdd_ffi_emit_ocaml(&ir, &cfg);
      g_ffi_emit_fail_step = 0;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_NEQ(CDD_C_SUCCESS, rc);
    }
    for (k = 1; k <= 4000; k++) {
      g_ffi_emit_fail_step = k;
      rc = cdd_ffi_emit_cobol(&ir, &cfg);
      g_ffi_emit_fail_step = 0;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_NEQ(CDD_C_SUCCESS, rc);
    }
    for (k = 1; k <= 4000; k++) {
      g_fail_io_after = k;
      rc = cdd_ffi_emit_ocaml(&ir, &cfg);
      g_fail_io_after = -1;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_IO, rc);
    }
    g_ffi_fast_sink_io = 0;

    free(nodes);
  }

  /* 5. Exhaustive cdd_ffi_emit_ocaml5.c IR + step-fail + I/O fault sweeps */
  {
    cdd_ffi_ir_t ir;
    cdd_ffi_ir_node_t *nodes =
        (cdd_ffi_ir_node_t *)calloc(80, sizeof(cdd_ffi_ir_node_t));
    cdd_ffi_field_t *f_pool =
        (cdd_ffi_field_t *)calloc(220, sizeof(cdd_ffi_field_t));
    cdd_ffi_enum_variant_t ev1[5];
    cdd_ffi_enum_variant_t ev2[2];
    cdd_ffi_type_t cb_ret_opq_c;
    cdd_ffi_type_t cb_ret_fn;
    cdd_ffi_field_t cb_params[7];
    char long_doc[560];
    cdd_generate_bindings_config_t cfg;
    size_t idx = 0;

    ASSERT(nodes != NULL && f_pool != NULL);
    memset(&ir, 0, sizeof(ir));
    memset(ev1, 0, sizeof(ev1));
    memset(ev2, 0, sizeof(ev2));
    memset(&cb_ret_opq_c, 0, sizeof(cb_ret_opq_c));
    memset(&cb_ret_fn, 0, sizeof(cb_ret_fn));
    memset(cb_params, 0, sizeof(cb_params));
    memset(long_doc, 0, sizeof(long_doc));
    memset(&cfg, 0, sizeof(cfg));
    CDD_STRCPY(long_doc, sizeof(long_doc), "/*< a/b [x]{y}@z\r\n\t * ");
    memset(long_doc + strlen(long_doc), 'd', 545 - strlen(long_doc));
    long_doc[545] = '\0';

    /* Function & macro before same-named struct for oc5_find_type_node */
    nodes[idx].kind = CDD_FFI_NODE_MACRO;
    nodes[idx++].name = cdd_test_mut_str("opq_v");
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("opq_v");
    nodes[idx++].return_or_base_type.kind = CDD_FFI_KIND_VOID;

    /* Unnamed struct & unnamed function (skipped) */
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx++].name = NULL;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx++].name = NULL;

    /* Opaque structs: void dtor, void* dtor, err dtor, no dtor */
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("opq_v");
    nodes[idx++].doc = cdd_test_mut_str("/**   *  */");

    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("opq_vp");
    nodes[idx++].doc = cdd_test_mut_str("/* plain comment */");

    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("opq_e");
    nodes[idx++].doc = cdd_test_mut_str("/** @brief Opaque E @module m */");

    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("opq_none");
    nodes[idx++].doc = cdd_test_mut_str("\nlead_nl");

    /* 4: Typedef opq_e_td -> opq_e */
    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("opq_e_td");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[idx++].return_or_base_type.ref_name = cdd_test_mut_str("opq_e");

    /* 5: Pure nested sub_pod (only referenced via outer_pod!) */
    f_pool[0].name = cdd_test_mut_str("sb_flag");
    f_pool[0].type.kind = CDD_FFI_KIND_BOOL;
    f_pool[0].doc = long_doc;
    f_pool[1].name = cdd_test_mut_str("sb_f32");
    f_pool[1].type.kind = CDD_FFI_KIND_FLOAT32;
    f_pool[1].doc = cdd_test_mut_str("/*< single star angle */");
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("sub_pod");
    nodes[idx].doc = cdd_test_mut_str("/** @brief SubPod @ffi_release_gil */");
    nodes[idx].fields = &f_pool[0];
    nodes[idx++].fields_count = 2;

    /* 6: Scalar typedef ScalarPodTd -> int32_t */
    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("ScalarPodTd");
    nodes[idx++].return_or_base_type.kind = CDD_FFI_KIND_INT32;

    /* 7: outer_pod containing sub_pod, ScalarPodTd, char[8], u8[4], int32[2] */
    f_pool[2].name = cdd_test_mut_str("op_sub");
    f_pool[2].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[2].type.ref_name = cdd_test_mut_str("sub_pod");
    f_pool[3].name = cdd_test_mut_str("op_td");
    f_pool[3].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[3].type.ref_name = cdd_test_mut_str("ScalarPodTd");
    f_pool[4].name = cdd_test_mut_str("op_str");
    f_pool[4].type.kind = CDD_FFI_KIND_INT8;
    f_pool[4].type.array_size = 8;
    f_pool[5].name = cdd_test_mut_str("op_raw");
    f_pool[5].type.kind = CDD_FFI_KIND_UINT8;
    f_pool[5].type.array_size = 4;
    f_pool[6].name = cdd_test_mut_str("op_arr");
    f_pool[6].type.kind = CDD_FFI_KIND_INT32;
    f_pool[6].type.array_size = 2;
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("outer_pod");
    nodes[idx].fields = &f_pool[2];
    nodes[idx++].fields_count = 5;

    /* 8: Unreferenced nested pure POD structs (parent_used == 0) */
    f_pool[7].name = cdd_test_mut_str("un_x");
    f_pool[7].type.kind = CDD_FFI_KIND_INT32;
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("unused_pod");
    nodes[idx].fields = &f_pool[7];
    nodes[idx++].fields_count = 1;

    f_pool[91].name = cdd_test_mut_str("uo_sub");
    f_pool[91].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[91].type.ref_name = cdd_test_mut_str("unused_pod");
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("unused_outer_pod");
    nodes[idx].fields = &f_pool[91];
    nodes[idx++].fields_count = 1;

    /* 9..13: Non-POD structs covering every oc5_is_pure_pod_struct rejection */
    f_pool[8].name = cdd_test_mut_str("bf_named");
    f_pool[8].type.kind = CDD_FFI_KIND_INT32;
    f_pool[8].bitfield_width = 2;
    f_pool[9].name = cdd_test_mut_str("");
    f_pool[9].type.kind = CDD_FFI_KIND_INT32;
    f_pool[92].name = NULL;
    f_pool[92].type.kind = CDD_FFI_KIND_INT32;
    f_pool[93].name = cdd_test_mut_str("cstr_arr");
    f_pool[93].type.kind = CDD_FFI_KIND_INT8;
    f_pool[93].type.pointer_depth = 1;
    f_pool[93].type.array_size = 2;
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("np_bf");
    nodes[idx].fields = &f_pool[8];
    nodes[idx].fields_count = 1;
    nodes[idx++].doc = cdd_test_mut_str("@brief");

    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("np_null_empty_arr");
    nodes[idx].fields = &f_pool[9];
    nodes[idx].fields_count = 0;
    /* Use contiguous slice f_pool[94..96] for null/empty/char*[2] */
    f_pool[94].name = NULL;
    f_pool[94].type.kind = CDD_FFI_KIND_INT32;
    f_pool[95].name = cdd_test_mut_str("");
    f_pool[95].type.kind = CDD_FFI_KIND_INT32;
    f_pool[96] = f_pool[93];
    nodes[idx].fields = &f_pool[94];
    nodes[idx++].fields_count = 3;

    f_pool[97].name = cdd_test_mut_str("f_cst");
    f_pool[97].type.kind = CDD_FFI_KIND_INT32;
    f_pool[97].type.is_const = 1;
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("np_const_fld");
    nodes[idx].fields = &f_pool[97];
    nodes[idx++].fields_count = 1;

    f_pool[10].name = cdd_test_mut_str("f_fp");
    f_pool[10].type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("np_fp");
    nodes[idx].fields = &f_pool[10];
    nodes[idx++].fields_count = 1;

    f_pool[11].name = cdd_test_mut_str("f_opq");
    f_pool[11].type.kind = CDD_FFI_KIND_OPAQUE_PTR;
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("np_opq");
    nodes[idx].fields = &f_pool[11];
    nodes[idx++].fields_count = 1;

    /* 12: PtrTd, FnPtrTd, OpqTd, BigbytesTd, SameNameTd, bytes, TdToNpBf */
    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("PtrTd5");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_INT32;
    nodes[idx++].return_or_base_type.pointer_depth = 1;

    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("FnPtrTd5");
    nodes[idx++].return_or_base_type.kind = CDD_FFI_KIND_FUNCTION_PTR;

    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("OpqPtrTd5");
    nodes[idx++].return_or_base_type.kind = CDD_FFI_KIND_OPAQUE_PTR;

    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("NullSrefTd5");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[idx++].return_or_base_type.ref_name = NULL;

    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("oc5_bigbytes_t");
    nodes[idx++].return_or_base_type.kind = CDD_FFI_KIND_UINT8;

    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("sub_pod");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[idx++].return_or_base_type.ref_name = cdd_test_mut_str("sub_pod");

    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("bytes");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_UINT8;
    nodes[idx++].return_or_base_type.pointer_depth = 1;

    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("TdToNpBf");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[idx++].return_or_base_type.ref_name = cdd_test_mut_str("np_bf");

    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("TdToSubPod");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[idx++].return_or_base_type.ref_name = cdd_test_mut_str("sub_pod");

    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("TdToMissing5");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[idx++].return_or_base_type.ref_name =
        cdd_test_mut_str("MissingBase5");

    nodes[idx].kind = CDD_FFI_NODE_ENUM;
    nodes[idx].name = cdd_test_mut_str("NullBodyEnum5");
    nodes[idx].raw_body = NULL;
    nodes[idx].variants = ev2;
    nodes[idx++].variants_count = 2;

    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("TdToUnkStruct5");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[idx++].return_or_base_type.ref_name =
        cdd_test_mut_str("MissingStruct5");

    nodes[idx].kind = CDD_FFI_NODE_ENUM;
    nodes[idx].name = cdd_test_mut_str("NullBodyEnum5");
    nodes[idx].raw_body = NULL;
    nodes[idx].variants = ev2;
    nodes[idx++].variants_count = 1;

    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("ptr_oc5_error_t");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_INT32;
    nodes[idx++].return_or_base_type.pointer_depth = 1;

    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("scalar_oc5_error_t");
    nodes[idx++].return_or_base_type.kind = CDD_FFI_KIND_INT32;

    /* Structs testing remaining oc5_is_pure_pod_struct branches */
    f_pool[98].name = cdd_test_mut_str("f_snull");
    f_pool[98].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[98].type.ref_name = NULL;
    f_pool[99].name = cdd_test_mut_str("f_sunk");
    f_pool[99].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[99].type.ref_name = cdd_test_mut_str("NoSuchType5");
    f_pool[100].name = cdd_test_mut_str("f_senum");
    f_pool[100].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[100].type.ref_name = cdd_test_mut_str("NamedEnum5");
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("pod_misc_refs");
    nodes[idx].fields = &f_pool[98];
    nodes[idx++].fields_count = 3;

    f_pool[101].name = cdd_test_mut_str("f_fptd");
    f_pool[101].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[101].type.ref_name = cdd_test_mut_str("FnPtrTd5");
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("np_td_fp");
    nodes[idx].fields = &f_pool[101];
    nodes[idx++].fields_count = 1;

    f_pool[102].name = cdd_test_mut_str("f_opqtd");
    f_pool[102].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[102].type.ref_name = cdd_test_mut_str("OpqPtrTd5");
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("np_td_opq");
    nodes[idx].fields = &f_pool[102];
    nodes[idx++].fields_count = 1;

    /* 18, 19: Structs containing PtrTd5 and np_bf */
    f_pool[12].name = cdd_test_mut_str("f_ptd");
    f_pool[12].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[12].type.ref_name = cdd_test_mut_str("PtrTd5");
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("np_td_ptr");
    nodes[idx].fields = &f_pool[12];
    nodes[idx++].fields_count = 1;

    f_pool[13].name = cdd_test_mut_str("f_sub_np");
    f_pool[13].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[13].type.ref_name = cdd_test_mut_str("np_bf");
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx].name = cdd_test_mut_str("np_nested");
    nodes[idx].fields = &f_pool[13];
    nodes[idx++].fields_count = 1;

    /* 20, 21, 22: Enums (anon typedef, named enum + _error_t typedef) */
    ev1[0].name = NULL;
    ev1[1].name = cdd_test_mut_str("EV_NEG");
    ev1[1].value = cdd_test_mut_str("-7");
    ev1[2].name = cdd_test_mut_str("EV_AUTO");
    ev1[2].value = NULL;
    ev1[3].name = cdd_test_mut_str("EACCES");
    ev1[3].value = cdd_test_mut_str("13");
    ev1[3].raw_spelling = cdd_test_mut_str("EACCES");
    ev1[4].name = cdd_test_mut_str("ExNonErrno");
    ev1[4].value = cdd_test_mut_str("14");
    ev1[4].raw_spelling = cdd_test_mut_str("ExNonErrno");
    nodes[idx].kind = CDD_FFI_NODE_ENUM;
    nodes[idx].name = cdd_test_mut_str("anon_td_enum");
    nodes[idx].raw_body = cdd_test_mut_str("typedef_anon");
    nodes[idx].variants = ev1;
    nodes[idx++].variants_count = 5;

    ev2[0].name = cdd_test_mut_str("EPERM");
    ev2[0].value = cdd_test_mut_str("1");
    ev2[0].raw_spelling = cdd_test_mut_str("EPERM");
    ev2[1].name = cdd_test_mut_str("NE_OK");
    ev2[1].value = cdd_test_mut_str("0");
    nodes[idx].kind = CDD_FFI_NODE_ENUM;
    nodes[idx].name = cdd_test_mut_str("NamedEnum5");
    nodes[idx].raw_body = cdd_test_mut_str("named_body");
    nodes[idx].variants = ev2;
    nodes[idx++].variants_count = 2;

    nodes[idx].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[idx].name = cdd_test_mut_str("named_enum5_error_t");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_ENUM_REF;
    nodes[idx++].return_or_base_type.ref_name = cdd_test_mut_str("NamedEnum5");

    /* 23: Struct ending in _error_t (non-enum for oc5_is_error_enum_return) */
    nodes[idx].kind = CDD_FFI_NODE_STRUCT;
    nodes[idx++].name = cdd_test_mut_str("non_enum_error_t");

    /* 24: Void destructor `opq_v_free(struct opq_v *)` */
    f_pool[14].name = cdd_test_mut_str("h");
    f_pool[14].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[14].type.ref_name = cdd_test_mut_str("opq_v");
    f_pool[14].type.pointer_depth = 1;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("opq_v_free");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_VOID;
    nodes[idx].fields = &f_pool[14];
    nodes[idx++].fields_count = 1;

    /* 25: Error-returning destructor via typedef `opq_e_close(opq_e_td *)` */
    f_pool[15].name = cdd_test_mut_str("h");
    f_pool[15].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[15].type.ref_name = cdd_test_mut_str("opq_e_td");
    f_pool[15].type.pointer_depth = 1;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("opq_e_close");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[idx].return_or_base_type.ref_name = cdd_test_mut_str("c_orm_error_t");
    nodes[idx].fields = &f_pool[15];
    nodes[idx++].fields_count = 1;

    /* 26: Non-matching candidate *_free (const ptr, scalar, int*, unk*, ptrtd*,
     * scalartd*, and void* dtor for opq_vp) */
    f_pool[16].name = NULL;
    f_pool[16].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[16].type.ref_name = cdd_test_mut_str("opq_none");
    f_pool[16].type.pointer_depth = 1;
    f_pool[16].type.is_const = 1;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("opq_none_free");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_VOID;
    nodes[idx].fields = &f_pool[16];
    nodes[idx++].fields_count = 1;

    f_pool[103].name = cdd_test_mut_str("h");
    f_pool[103].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[103].type.ref_name = cdd_test_mut_str("opq_vp");
    f_pool[103].type.pointer_depth = 1;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("opq_vp_free");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_VOID;
    nodes[idx].return_or_base_type.pointer_depth = 1;
    nodes[idx].fields = &f_pool[103];
    nodes[idx++].fields_count = 1;

    f_pool[104].name = cdd_test_mut_str("x");
    f_pool[104].type.kind = CDD_FFI_KIND_INT32;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("cand1_free");
    nodes[idx].fields = &f_pool[104];
    nodes[idx++].fields_count = 1;

    f_pool[105].name = cdd_test_mut_str("x");
    f_pool[105].type.kind = CDD_FFI_KIND_INT32;
    f_pool[105].type.pointer_depth = 1;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("cand2_free");
    nodes[idx].fields = &f_pool[105];
    nodes[idx++].fields_count = 1;

    f_pool[106].name = cdd_test_mut_str("x");
    f_pool[106].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[106].type.ref_name = cdd_test_mut_str("NoSuchTd5");
    f_pool[106].type.pointer_depth = 1;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("cand3_free");
    nodes[idx].fields = &f_pool[106];
    nodes[idx++].fields_count = 1;

    f_pool[107].name = cdd_test_mut_str("x");
    f_pool[107].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[107].type.ref_name = cdd_test_mut_str("PtrTd5");
    f_pool[107].type.pointer_depth = 1;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("cand4_free");
    nodes[idx].fields = &f_pool[107];
    nodes[idx++].fields_count = 1;

    f_pool[108].name = cdd_test_mut_str("x");
    f_pool[108].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[108].type.ref_name = cdd_test_mut_str("ScalarPodTd");
    f_pool[108].type.pointer_depth = 1;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("cand5_free");
    nodes[idx].fields = &f_pool[108];
    nodes[idx++].fields_count = 1;

    /* 27: 0-arg void function */
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_zero_void");
    nodes[idx].requires_gil_release = 1;
    nodes[idx++].return_or_base_type.kind = CDD_FFI_KIND_VOID;

    /* 28: Function returning outer_pod by value + rich scalar/enum/ptr inputs
     */
    f_pool[17].name = cdd_test_mut_str("p_b");
    f_pool[17].type.kind = CDD_FFI_KIND_BOOL;
    f_pool[18].name = cdd_test_mut_str("p_i32");
    f_pool[18].type.kind = CDD_FFI_KIND_INT32;
    f_pool[19].name = cdd_test_mut_str("p_u32");
    f_pool[19].type.kind = CDD_FFI_KIND_UINT32;
    f_pool[20].name = cdd_test_mut_str("p_u64");
    f_pool[20].type.kind = CDD_FFI_KIND_UINT64;
    f_pool[21].name = cdd_test_mut_str("p_f32");
    f_pool[21].type.kind = CDD_FFI_KIND_FLOAT32;
    f_pool[22].name = cdd_test_mut_str("p_ssz");
    f_pool[22].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[22].type.ref_name = cdd_test_mut_str("ssize_t");
    f_pool[23].name = cdd_test_mut_str("p_lng");
    f_pool[23].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[23].type.ref_name = cdd_test_mut_str("long");
    f_pool[24].name = cdd_test_mut_str("p_ulng");
    f_pool[24].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[24].type.ref_name = cdd_test_mut_str("unsigned long");
    f_pool[25].name = cdd_test_mut_str("p_iptr");
    f_pool[25].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[25].type.ref_name = cdd_test_mut_str("intptr_t");
    f_pool[26].name = cdd_test_mut_str("p_an_en");
    f_pool[26].type.kind = CDD_FFI_KIND_ENUM_REF;
    f_pool[26].type.ref_name = cdd_test_mut_str("anon_td_enum");
    f_pool[27].name = cdd_test_mut_str("p_nm_en");
    f_pool[27].type.kind = CDD_FFI_KIND_ENUM_REF;
    f_pool[27].type.ref_name = cdd_test_mut_str("NamedEnum5");
    f_pool[28].name = cdd_test_mut_str("p_td_en");
    f_pool[28].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[28].type.ref_name = cdd_test_mut_str("named_enum5_error_t");
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_ret_outer_pod_12");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[idx].return_or_base_type.ref_name = cdd_test_mut_str("outer_pod");
    nodes[idx].fields = &f_pool[17];
    nodes[idx++].fields_count = 12;

    /* 29..34: Direct returns (const void *, bool, int32, float, cstr, enum_ref)
     */
    f_pool[29].name = cdd_test_mut_str("m_cs");
    f_pool[29].type.kind = CDD_FFI_KIND_INT8;
    f_pool[29].type.pointer_depth = 1;
    f_pool[30].name = cdd_test_mut_str("m_bs");
    f_pool[30].type.kind = CDD_FFI_KIND_UINT8;
    f_pool[30].type.pointer_depth = 1;
    f_pool[31].name = cdd_test_mut_str("m_np");
    f_pool[31].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[31].type.ref_name = cdd_test_mut_str("np_bf");
    f_pool[31].type.pointer_depth = 1;
    f_pool[32].name = cdd_test_mut_str("c_np");
    f_pool[32].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[32].type.ref_name = cdd_test_mut_str("np_bf");
    f_pool[32].type.pointer_depth = 1;
    f_pool[32].type.is_const = 1;
    f_pool[33].name = cdd_test_mut_str("pod_val");
    f_pool[33].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[33].type.ref_name = cdd_test_mut_str("outer_pod");
    f_pool[34].name = cdd_test_mut_str("en_miss");
    f_pool[34].type.kind = CDD_FFI_KIND_ENUM_REF;
    f_pool[34].type.ref_name = cdd_test_mut_str("UnkEnum");
    f_pool[35].name = cdd_test_mut_str("en_null");
    f_pool[35].type.kind = CDD_FFI_KIND_ENUM_REF;
    f_pool[35].type.ref_name = NULL;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_ret_cvp");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_VOID;
    nodes[idx].return_or_base_type.pointer_depth = 1;
    nodes[idx].return_or_base_type.is_const = 1;
    nodes[idx].fields = &f_pool[29];
    nodes[idx++].fields_count = 7;

    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_ret_cah");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_ENUM_REF;
    nodes[idx++].return_or_base_type.ref_name =
        cdd_test_mut_str("c_abstract_http_error_t");

    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_ret_non_enum_err");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[idx++].return_or_base_type.ref_name =
        cdd_test_mut_str("non_enum_error_t");

    /* 32: Inline callbacks (0-arg NULL ret, and multi-arg void ** / const void
     * *) */
    cb_ret_opq_c.kind = CDD_FFI_KIND_OPAQUE_PTR;
    cb_ret_opq_c.is_const = 1;
    cb_ret_fn.kind = CDD_FFI_KIND_FUNCTION_PTR;
    cb_params[0].type.kind = CDD_FFI_KIND_OPAQUE_PTR;
    cb_params[1].type.kind = CDD_FFI_KIND_VOID;
    cb_params[1].type.pointer_depth = 1;
    cb_params[1].type.is_const = 1;
    cb_params[2].type.kind = CDD_FFI_KIND_VOID;
    cb_params[2].type.pointer_depth = 2;
    cb_params[3].type = cb_ret_fn;
    cb_params[4].type.kind = CDD_FFI_KIND_INT32;
    cb_params[5].type.kind = CDD_FFI_KIND_OPAQUE_PTR;
    cb_params[5].type.pointer_depth = 1;
    cb_params[6].type.kind = CDD_FFI_KIND_VOID;
    f_pool[36].name = cdd_test_mut_str("cb0");
    f_pool[36].type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    f_pool[37].name = cdd_test_mut_str("cb_many");
    f_pool[37].type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    f_pool[37].type.fn_return_type = &cb_ret_opq_c;
    f_pool[37].type.fn_params = cb_params;
    f_pool[37].type.fn_params_count = 7;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_inline_cbs");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_BOOL;
    nodes[idx].fields = &f_pool[36];
    nodes[idx++].fields_count = 2;

    /* Extra oc5_resolve_type & non-const void* return & named FnPtrTd5 inputs
     */
    f_pool[109].name = cdd_test_mut_str("in_fptd");
    f_pool[109].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[109].type.ref_name = cdd_test_mut_str("FnPtrTd5");
    f_pool[110].name = cdd_test_mut_str("in_fptd_p");
    f_pool[110].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[110].type.ref_name = cdd_test_mut_str("FnPtrTd5");
    f_pool[110].type.pointer_depth = 1;
    f_pool[111].name = cdd_test_mut_str("in_fp_p");
    f_pool[111].type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    f_pool[111].type.pointer_depth = 1;
    f_pool[112].name = cdd_test_mut_str("in_tref_null");
    f_pool[112].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[112].type.ref_name = NULL;
    f_pool[113].name = cdd_test_mut_str("in_uptr_p");
    f_pool[113].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[113].type.ref_name = cdd_test_mut_str("uintptr_t");
    f_pool[113].type.pointer_depth = 1;
    f_pool[114].name = cdd_test_mut_str("in_sz_p");
    f_pool[114].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[114].type.ref_name = cdd_test_mut_str("size_t");
    f_pool[114].type.pointer_depth = 1;
    f_pool[115].name = cdd_test_mut_str("in_pod_mp");
    f_pool[115].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[115].type.ref_name = cdd_test_mut_str("outer_pod");
    f_pool[115].type.pointer_depth = 1;
    f_pool[116].name = cdd_test_mut_str("in_pod_pp");
    f_pool[116].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[116].type.ref_name = cdd_test_mut_str("outer_pod");
    f_pool[116].type.pointer_depth = 2;
    f_pool[117].name = cdd_test_mut_str("in_enum_p");
    f_pool[117].type.kind = CDD_FFI_KIND_ENUM_REF;
    f_pool[117].type.ref_name = cdd_test_mut_str("NamedEnum5");
    f_pool[117].type.pointer_depth = 1;
    f_pool[144].name = cdd_test_mut_str("in_nbe");
    f_pool[144].type.kind = CDD_FFI_KIND_ENUM_REF;
    f_pool[144].type.ref_name = cdd_test_mut_str("NullBodyEnum5");
    /* Use contiguous slice f_pool[150..159] for 10 params */
    memcpy(&f_pool[150], &f_pool[109], 9 * sizeof(cdd_ffi_field_t));
    f_pool[159] = f_pool[144];
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_resolve_extras");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_OPAQUE_PTR;
    nodes[idx].fields = &f_pool[150];
    nodes[idx++].fields_count = 10;

    /* oc5_is_error_enum_return edge returns */
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_ret_unk_err");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[idx++].return_or_base_type.ref_name =
        cdd_test_mut_str("missing_oc5_error_t");

    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_ret_ptr_err");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[idx++].return_or_base_type.ref_name =
        cdd_test_mut_str("ptr_oc5_error_t");

    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_ret_scalar_err");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[idx++].return_or_base_type.ref_name =
        cdd_test_mut_str("scalar_oc5_error_t");

    /* 33: Error-returning fn with 0 synthesizable outs, testing every
     * oc5_is_out_param rejection */
    f_pool[118].name = cdd_test_mut_str("out_arr");
    f_pool[118].type.kind = CDD_FFI_KIND_INT32;
    f_pool[118].type.pointer_depth = 1;
    f_pool[118].type.array_size = 2;
    f_pool[118].intent = CDD_FFI_INTENT_OUT;
    f_pool[119].name = cdd_test_mut_str("out_vp");
    f_pool[119].type.kind = CDD_FFI_KIND_VOID;
    f_pool[119].type.pointer_depth = 1;
    f_pool[120].name = cdd_test_mut_str("out_bb");
    f_pool[120].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[120].type.ref_name = cdd_test_mut_str("oc5_bigbytes_t");
    f_pool[120].type.pointer_depth = 1;
    f_pool[121].name = cdd_test_mut_str("out_np");
    f_pool[121].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[121].type.ref_name = cdd_test_mut_str("np_bf");
    f_pool[121].type.pointer_depth = 1;
    f_pool[122].name = cdd_test_mut_str("out_ptd");
    f_pool[122].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[122].type.ref_name = cdd_test_mut_str("PtrTd5");
    f_pool[122].type.pointer_depth = 1;
    f_pool[123].name = cdd_test_mut_str("out_fptd");
    f_pool[123].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[123].type.ref_name = cdd_test_mut_str("FnPtrTd5");
    f_pool[123].type.pointer_depth = 1;
    f_pool[124].name = cdd_test_mut_str("out_tnp");
    f_pool[124].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[124].type.ref_name = cdd_test_mut_str("TdToNpBf");
    f_pool[124].type.pointer_depth = 1;
    f_pool[125].name = cdd_test_mut_str("out_unk");
    f_pool[125].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[125].type.ref_name = cdd_test_mut_str("NoSuchStruct");
    f_pool[125].type.pointer_depth = 1;
    f_pool[126].name = NULL;
    f_pool[126].type.kind = CDD_FFI_KIND_INT32;
    f_pool[126].type.pointer_depth = 1;
    f_pool[127].name = cdd_test_mut_str("out_opqp");
    f_pool[127].type.kind = CDD_FFI_KIND_OPAQUE_PTR;
    f_pool[127].type.pointer_depth = 1;
    f_pool[128].name = cdd_test_mut_str("out_cp");
    f_pool[128].type.kind = CDD_FFI_KIND_INT8;
    f_pool[128].type.pointer_depth = 1;
    f_pool[129].name = cdd_test_mut_str("out_u8p");
    f_pool[129].type.kind = CDD_FFI_KIND_UINT8;
    f_pool[129].type.pointer_depth = 1;
    f_pool[130].name = cdd_test_mut_str("out_fpp");
    f_pool[130].type.kind = CDD_FFI_KIND_FUNCTION_PTR;
    f_pool[130].type.pointer_depth = 1;
    f_pool[131].name = cdd_test_mut_str("out_snull");
    f_pool[131].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[131].type.ref_name = NULL;
    f_pool[131].type.pointer_depth = 1;
    memcpy(&f_pool[160], &f_pool[118], 14 * sizeof(cdd_ffi_field_t));
    f_pool[174].name = cdd_test_mut_str("out_td_miss");
    f_pool[174].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[174].type.ref_name = cdd_test_mut_str("TdToMissing5");
    f_pool[174].type.pointer_depth = 1;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_err_0_outs");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[idx].return_or_base_type.ref_name =
        cdd_test_mut_str("named_enum5_error_t");
    nodes[idx].fields = &f_pool[160];
    nodes[idx++].fields_count = 15;

    /* 34a: Error-returning fn with 1 out: const char ** preceded by input */
    f_pool[132].name = cdd_test_mut_str("in_lead");
    f_pool[132].type.kind = CDD_FFI_KIND_ENUM_REF;
    f_pool[132].type.ref_name = cdd_test_mut_str("NullBodyEnum5");
    f_pool[133].name = cdd_test_mut_str("out_ccs_single");
    f_pool[133].type.kind = CDD_FFI_KIND_INT8;
    f_pool[133].type.pointer_depth = 2;
    f_pool[133].type.is_const = 1;
    f_pool[133].intent = CDD_FFI_INTENT_OUT;
    f_pool[144].name = cdd_test_mut_str("out_td_unk_s");
    f_pool[144].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[144].type.ref_name = cdd_test_mut_str("TdToUnkStruct5");
    f_pool[144].type.pointer_depth = 1;
    f_pool[144].intent = CDD_FFI_INTENT_IN;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_err_1_int");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[idx].return_or_base_type.ref_name = cdd_test_mut_str("c_orm_error_t");
    nodes[idx].fields = &f_pool[132];
    nodes[idx++].fields_count = 3;

    f_pool[145].name = cdd_test_mut_str("out_td_unk2");
    f_pool[145].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[145].type.ref_name = cdd_test_mut_str("TdToUnkStruct5");
    f_pool[145].type.pointer_depth = 1;
    f_pool[145].intent = CDD_FFI_INTENT_OUT;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_err_1_unk_td");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[idx].return_or_base_type.ref_name = cdd_test_mut_str("c_orm_error_t");
    nodes[idx].fields = &f_pool[145];
    nodes[idx++].fields_count = 1;

    /* 34b: Error-returning fn with 1 out: bytes pair (uint8_t **, size_t *) */
    f_pool[134].name = cdd_test_mut_str("out_bp1");
    f_pool[134].type.kind = CDD_FFI_KIND_UINT8;
    f_pool[134].type.pointer_depth = 2;
    f_pool[134].intent = CDD_FFI_INTENT_OUT;
    f_pool[135].name = cdd_test_mut_str("out_bl1");
    f_pool[135].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[135].type.ref_name = cdd_test_mut_str("size_t");
    f_pool[135].type.pointer_depth = 1;
    f_pool[135].intent = CDD_FFI_INTENT_OUT;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_err_1_bpair");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[idx].return_or_base_type.ref_name = cdd_test_mut_str("c_orm_error_t");
    nodes[idx].fields = &f_pool[134];
    nodes[idx++].fields_count = 2;

    /* 34c: Error-returning fn with POD struct outs, enum/scalar-td outs, and
     * trailing uint8_t** (j + 1 == fields_count) + non-first bytes pair */
    f_pool[136].name = cdd_test_mut_str("out_pod_s");
    f_pool[136].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[136].type.ref_name = cdd_test_mut_str("outer_pod");
    f_pool[136].type.pointer_depth = 1;
    f_pool[137].name = cdd_test_mut_str("out_td_sub");
    f_pool[137].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[137].type.ref_name = cdd_test_mut_str("TdToSubPod");
    f_pool[137].type.pointer_depth = 1;
    f_pool[138].name = cdd_test_mut_str("out_td_en");
    f_pool[138].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[138].type.ref_name = cdd_test_mut_str("named_enum5_error_t");
    f_pool[138].type.pointer_depth = 1;
    f_pool[139].name = cdd_test_mut_str("out_td_sc");
    f_pool[139].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[139].type.ref_name = cdd_test_mut_str("ScalarPodTd");
    f_pool[139].type.pointer_depth = 1;
    f_pool[140].name = cdd_test_mut_str("out_en_dir");
    f_pool[140].type.kind = CDD_FFI_KIND_STRUCT_REF;
    f_pool[140].type.ref_name = cdd_test_mut_str("NamedEnum5");
    f_pool[140].type.pointer_depth = 1;
    f_pool[141].name = cdd_test_mut_str("out_bp2");
    f_pool[141].type.kind = CDD_FFI_KIND_UINT8;
    f_pool[141].type.pointer_depth = 2;
    f_pool[142].name = cdd_test_mut_str("out_bl2");
    f_pool[142].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[142].type.ref_name = cdd_test_mut_str("size_t");
    f_pool[142].type.pointer_depth = 1;
    f_pool[143].name = cdd_test_mut_str("out_u8_last");
    f_pool[143].type.kind = CDD_FFI_KIND_UINT8;
    f_pool[143].type.pointer_depth = 2;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_err_pod_and_tail_u8");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[idx].return_or_base_type.ref_name = cdd_test_mut_str("c_orm_error_t");
    nodes[idx].fields = &f_pool[136];
    nodes[idx++].fields_count = 8;

    /* 34: Error-returning fn with 1 out: owned char ** and 1 out: const char **
     */
    f_pool[45].name = cdd_test_mut_str("out_owned_s");
    f_pool[45].type.kind = CDD_FFI_KIND_INT8;
    f_pool[45].type.pointer_depth = 2;
    f_pool[45].intent = CDD_FFI_INTENT_OUT;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_err_1_str");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[idx].return_or_base_type.ref_name = cdd_test_mut_str("c_orm_error_t");
    nodes[idx].fields = &f_pool[45];
    nodes[idx++].fields_count = 1;

    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_err_1_cstr");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[idx].return_or_base_type.ref_name = cdd_test_mut_str("c_orm_error_t");
    nodes[idx].fields = &f_pool[133];
    nodes[idx++].fields_count = 1;

    /* 35: Error-returning fn with >=2 outs: bytes pair + const char ** +
     * owned char ** + bool * + int32 * + float * + uint8_t ** (unpaired) +
     * size_t * + ssize_t * + intptr_t * + uintptr_t * + long * + ulong * */
    f_pool[46].name = cdd_test_mut_str("out_bptr");
    f_pool[46].type.kind = CDD_FFI_KIND_UINT8;
    f_pool[46].type.pointer_depth = 2;
    f_pool[46].intent = CDD_FFI_INTENT_OUT;
    f_pool[47].name = cdd_test_mut_str("out_blen");
    f_pool[47].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[47].type.ref_name = cdd_test_mut_str("size_t");
    f_pool[47].type.pointer_depth = 1;
    f_pool[47].intent = CDD_FFI_INTENT_OUT;
    f_pool[48].name = cdd_test_mut_str("out_cs");
    f_pool[48].type.kind = CDD_FFI_KIND_INT8;
    f_pool[48].type.pointer_depth = 2;
    f_pool[48].type.is_const = 1;
    f_pool[48].intent = CDD_FFI_INTENT_OUT;
    f_pool[49].name = cdd_test_mut_str("out_ms");
    f_pool[49].type.kind = CDD_FFI_KIND_INT8;
    f_pool[49].type.pointer_depth = 2;
    f_pool[49].intent = CDD_FFI_INTENT_OUT;
    f_pool[50].name = cdd_test_mut_str("out_bo");
    f_pool[50].type.kind = CDD_FFI_KIND_BOOL;
    f_pool[50].type.pointer_depth = 1;
    f_pool[50].intent = CDD_FFI_INTENT_OUT;
    f_pool[51].name = cdd_test_mut_str("out_i32");
    f_pool[51].type.kind = CDD_FFI_KIND_INT32;
    f_pool[51].type.pointer_depth = 1;
    f_pool[51].intent = CDD_FFI_INTENT_OUT;
    f_pool[52].name = cdd_test_mut_str("out_fl");
    f_pool[52].type.kind = CDD_FFI_KIND_FLOAT64;
    f_pool[52].type.pointer_depth = 1;
    f_pool[52].intent = CDD_FFI_INTENT_OUT;
    f_pool[53].name = cdd_test_mut_str("out_ssz");
    f_pool[53].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[53].type.ref_name = cdd_test_mut_str("ssize_t");
    f_pool[53].type.pointer_depth = 1;
    f_pool[53].intent = CDD_FFI_INTENT_OUT;
    f_pool[54].name = cdd_test_mut_str("out_ip");
    f_pool[54].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[54].type.ref_name = cdd_test_mut_str("intptr_t");
    f_pool[54].type.pointer_depth = 1;
    f_pool[54].intent = CDD_FFI_INTENT_OUT;
    f_pool[55].name = cdd_test_mut_str("out_up");
    f_pool[55].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[55].type.ref_name = cdd_test_mut_str("uintptr_t");
    f_pool[55].type.pointer_depth = 1;
    f_pool[55].intent = CDD_FFI_INTENT_OUT;
    f_pool[56].name = cdd_test_mut_str("out_l");
    f_pool[56].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[56].type.ref_name = cdd_test_mut_str("long");
    f_pool[56].type.pointer_depth = 1;
    f_pool[56].intent = CDD_FFI_INTENT_OUT;
    f_pool[57].name = cdd_test_mut_str("out_ul");
    f_pool[57].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    f_pool[57].type.ref_name = cdd_test_mut_str("unsigned long");
    f_pool[57].type.pointer_depth = 1;
    f_pool[57].intent = CDD_FFI_INTENT_OUT;
    f_pool[58].name = cdd_test_mut_str("out_u8_solo");
    f_pool[58].type.kind = CDD_FFI_KIND_UINT8;
    f_pool[58].type.pointer_depth = 2;
    f_pool[58].intent = CDD_FFI_INTENT_OUT;
    f_pool[59].name = cdd_test_mut_str("in_tail");
    f_pool[59].type.kind = CDD_FFI_KIND_INT32;
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_err_multi_outs");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[idx].return_or_base_type.ref_name = cdd_test_mut_str("c_orm_error_t");
    nodes[idx].fields = &f_pool[46];
    nodes[idx++].fields_count = 14;

    /* 36, 37: >30-arg function and variadic function */
    for (k = 0; k < 31; k++) {
      f_pool[60 + k].name = cdd_test_mut_str("a");
      f_pool[60 + k].type.kind = CDD_FFI_KIND_INT32;
    }
    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_31_args");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_INT32;
    nodes[idx].fields = &f_pool[60];
    nodes[idx++].fields_count = 31;

    nodes[idx].kind = CDD_FFI_NODE_FUNCTION;
    nodes[idx].name = cdd_test_mut_str("fn_var_skip");
    nodes[idx].return_or_base_type.kind = CDD_FFI_KIND_VOID;
    nodes[idx++].is_variadic = 1;

    ir.nodes = nodes;
    ir.nodes_count = idx;
    ir.module_name = cdd_test_mut_str("oc5_mod");

    ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/oc5_full"));
    cfg.output_dir = "test_ofc_out/oc5_full";

    /* Test oc5_header_basename & library_name/module_name fallbacks */
    cfg.input = NULL;
    cfg.library_name = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_ocaml_native(&ir, &cfg));

    cfg.input = "";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_ocaml_native(&ir, &cfg));

    cfg.input = "plain_hdr.h";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_ocaml_native(&ir, &cfg));

    cfg.input = "a\\b/fwd_after_back.h";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_ocaml_native(&ir, &cfg));

    ir.module_name = NULL;
    cfg.input = "a/b\\win_hdr.h";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_ocaml_native(&ir, &cfg));

    cfg.input = "dir_slash/";
    cfg.library_name = "oc5_full";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_ocaml_native(&ir, &cfg));

    g_ffi_fast_sink_io = 1;
    for (k = 1; k <= 12000; k++) {
      g_ffi_emit_fail_step = k;
      rc = cdd_ffi_emit_ocaml_native(&ir, &cfg);
      g_ffi_emit_fail_step = 0;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_NEQ(CDD_C_SUCCESS, rc);
    }
    for (k = 1; k <= 12000; k++) {
      g_fail_io_after = k;
      rc = cdd_ffi_emit_ocaml_native(&ir, &cfg);
      g_fail_io_after = -1;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_IO, rc);
    }
    g_ffi_fast_sink_io = 0;

    /* Clamping check on >64-char library_name + NULL config/output_dir checks
     */
    cfg.library_name =
        "extremely_long_library_stem_exceeding_sixty_four_bytes_limit_here_xx";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_ocaml_native(&ir, &cfg));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_emit_ocaml_native(&ir, NULL));
    cfg.output_dir = NULL;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_emit_ocaml_native(&ir, &cfg));

    free(f_pool);
    free(nodes);
  }

  PASS();
}

/**
 * @brief Executes shard 1/3 of the `ffi_ocaml_fortran_cobol_suite` test suite.
 */
SUITE(ffi_ocaml_fortran_cobol_suite) {
  RUN_TEST(test_ffi_abi_layout_calculator);
  RUN_TEST(test_ffi_common_io_and_comment_translation);
  RUN_TEST(test_ffi_typed_fnptr_roundtrip);
  RUN_TEST(test_ffi_ocaml_comprehensive);
  RUN_TEST(test_ffi_fortran_comprehensive);
  RUN_TEST(test_ffi_cobol_comprehensive);
  RUN_TEST(test_ffi_dsl_e2e_and_compiler_smoke);
  RUN_TEST(test_ffi_batch2_branch_and_oom_edges);
  RUN_TEST(test_ffi_c_header_dir_and_dual_cobol);
  RUN_TEST(test_ffi_ocaml5_native_emitter_and_c_orm_hdr);
}

/**
 * @brief Executes shard 2/3 of the `ffi_ocaml_fortran_cobol_p2_suite` suite.
 */
SUITE(ffi_ocaml_fortran_cobol_p2_suite) {
  RUN_TEST(test_ffi_batch3_100_percent_edges);
}

/**
 * @brief Executes shard 3/3 of the `ffi_ocaml_fortran_cobol_p3_suite` suite.
 */
SUITE(ffi_ocaml_fortran_cobol_p3_suite) {
  RUN_TEST(test_ffi_ocaml5_and_c_hdr_100_percent_coverage);
  RUN_TEST(test_ffi_ocaml5_and_c_hdr_100_percent_coverage_p2);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_FFI_OCAML5_COV_P2_H */
