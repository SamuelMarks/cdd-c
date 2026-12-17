/**
 * @file test_ffi_batch2_edges.h
 * @brief FFI batch-2 branch, OOM, I/O fault-injection, and C-header extractor
 * edge tests.
 */
#ifndef TEST_FFI_BATCH2_EDGES_H
/** @brief Header guard for test_ffi_batch2_edges.h */
#define TEST_FFI_BATCH2_EDGES_H

/* clang-format off */
#include "ffi/test_ffi_ocaml_fortran_cobol.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Variadic test helper forwarding directly to
 * `cdd_ffi_vsnprintf_checked`.
 *
 * @param[out] buf Destination buffer.
 * @param[in] cap Buffer capacity.
 * @param[in] fmt Format string.
 * @return Status from `cdd_ffi_vsnprintf_checked`.
 */
#if defined(__GNUC__) || defined(__clang__)
static NO_DISCARD cdd_c_error_t ofc_call_vsnprintf(char *buf, size_t cap,
                                                   const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
#endif
static NO_DISCARD cdd_c_error_t ofc_call_vsnprintf(char *buf, size_t cap,
                                                   const char *fmt, ...) {
  va_list ap;
  cdd_c_error_t rc;
  va_start(ap, fmt);
  rc = cdd_ffi_vsnprintf_checked(buf, cap, fmt, ap);
  va_end(ap);
  return rc;
}

/**
 * @brief Exercises remaining edge, overflow, OOM, and stream-error branches in
 * `cdd_ffi_emit_common.c`, `cdd_ffi_ir.c`, `cdd_dsl_parser.c`, and
 * `cdd_ffi_ir_extractor.c`.
 *
 * @return Greatest test result.
 */
TEST test_ffi_batch2_branch_and_oom_edges(void) {
  FILE *fp = NULL;
  char sbuf[32];
  char long_name[1100];
  int fail_idx;
  cdd_c_error_t rc;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/b2"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_ofc_out/b2/ro.txt", "abc"));

  /* 1. Common I/O error branches (read-only stream, closed fd, truncation) */
#if defined(_MSC_VER)
  if (fopen_s(&fp, "test_ofc_out/b2/ro.txt", "r") != 0)
    fp = NULL;
#else
  fp = fopen("test_ofc_out/b2/ro.txt", "r");
#endif
  ASSERT(fp != NULL);
  ASSERT_EQ(CDD_C_ERROR_IO, cdd_ffi_write_str(fp, "x"));
  ASSERT_EQ(CDD_C_ERROR_IO, cdd_ffi_write_bytes(fp, "x", 1));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_write_bytes(fp, "x", 0));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_write_bytes(fp, NULL, 0));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_write_fmt(fp, NULL));
  ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_ffi_write_fmt(fp, "%5000s", "x"));
#if defined(_WIN32)
  {
    cdd_c_error_t close_rc = cdd_ffi_close_output_file(&fp);
    ASSERT(close_rc == CDD_C_SUCCESS || close_rc == CDD_C_ERROR_IO);
  }
#else
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_close_output_file(&fp));
#endif

#if !defined(_WIN32)
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ffi_open_output_file("test_ofc_out/b2", "badclose.txt", &fp));
  fputc('z', fp);
  close(fileno(fp));
  ASSERT_EQ(CDD_C_ERROR_IO, cdd_ffi_close_output_file(&fp));
#endif

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            ofc_call_vsnprintf(NULL, sizeof(sbuf), "%s", "a"));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            ofc_call_vsnprintf(sbuf, 0, "%s", "a"));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            ofc_call_vsnprintf(sbuf, sizeof(sbuf), NULL));

  memset(long_name, 'a', sizeof(long_name) - 1);
  long_name[sizeof(long_name) - 1] = '\0';
  ASSERT_EQ(CDD_C_ERROR_MEMORY,
            cdd_ffi_open_output_file("test_ofc_out/b2", long_name, &fp));

  /* 2. Comment translator styles, delimiters, wrapping, and I/O fault loop */
  {
    cdd_ffi_comment_style_t bad_s1 = {NULL, "/*", NULL, NULL,
                                      NULL, NULL, NULL, 0};
    cdd_ffi_comment_style_t bad_s2 = {NULL, NULL, "*/", NULL,
                                      NULL, NULL, NULL, 0};
    cdd_ffi_comment_style_t plain_blk = {NULL, "/* ", " */", NULL,
                                         NULL, NULL,  NULL,  0};
    cdd_ffi_comment_style_t ocaml_s = {NULL,  "(* ", " *)", "(*",
                                       "( *", "*)",  "* )", 0};
    cdd_ffi_comment_style_t tight_ln = {"!",  NULL, NULL, NULL,
                                        NULL, NULL, NULL, 10};
    cdd_ffi_comment_style_t half_esc = {NULL, "(* ", " *)", "(*",
                                        NULL, "*)",  NULL,  0};
    cdd_ffi_comment_style_t empty_pfx = {"",   NULL, NULL, NULL,
                                         NULL, NULL, NULL, 0};
    cdd_ffi_trivia_t t1, t2, t3, t4, t5;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_open_output_file("test_ofc_out/b2", "cmts.txt", &fp));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_emit_translated_doc(NULL, "doc", "", &plain_blk));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_emit_translated_doc(fp, "doc", "", NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_emit_translated_trivia(fp, NULL, &bad_s1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_emit_translated_trivia(fp, NULL, &bad_s2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_emit_translated_doc(fp, "doc", "", &bad_s1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_emit_translated_doc(fp, "doc", "", &bad_s2));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "   \t  ", "", &tight_ln));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "doc", NULL, &plain_blk));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "doc", "", &half_esc));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "//", "", &empty_pfx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_translated_doc(
                                 fp, "(*(*start and end*)*)", "  ", &ocaml_s));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "a*)*)", "  ", &ocaml_s));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(
                  fp, " \t /*! d1\t\r\n * \r\n *tightstar\r\n*/ \t\r\n", "  ",
                  &ocaml_s));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "/***/", "  ", &tight_ln));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "/**x*/", "  ", &tight_ln));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "/* unclosed", "  ", &tight_ln));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "/x", "  ", &tight_ln));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "x", "  ", &tight_ln));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "//x", "  ", &tight_ln));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "/**/", "  ", &tight_ln));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "/*x*/", "", &tight_ln));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "/// slash3", "  ", &tight_ln));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "//! bang", "  ", &tight_ln));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(fp, "//", "  ", &tight_ln));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(
                  fp, "supercalifragilisticexpialidocious word wrap\n\nline2",
                  "  ", &tight_ln));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_doc(
                  fp, "supercalifragilisticexpialidocious", "", &tight_ln));

    memset(&t1, 0, sizeof(t1));
    memset(&t2, 0, sizeof(t2));
    memset(&t3, 0, sizeof(t3));
    memset(&t4, 0, sizeof(t4));
    memset(&t5, 0, sizeof(t5));
    t1.kind = CDD_FFI_TRIVIA_WHITESPACE;
    t1.text = cdd_test_mut_str(" ");
    t1.next = &t2;
    t2.kind = CDD_FFI_TRIVIA_WHITESPACE;
    t2.text = cdd_test_mut_str("\n\n");
    t2.next = &t3;
    t3.kind = (cdd_ffi_trivia_kind_t)99;
    t3.text = cdd_test_mut_str("ignored");
    t3.next = &t4;
    t4.kind = CDD_FFI_TRIVIA_COMMENT_LINE;
    t4.text = NULL;
    t4.next = &t5;
    t5.kind = CDD_FFI_TRIVIA_COMMENT_BLOCK;
    t5.text = cdd_test_mut_str("/* plain */");
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_emit_translated_trivia(fp, &t1, &plain_blk));

    for (fail_idx = 1; fail_idx <= 40; ++fail_idx) {
      g_fail_io_after = fail_idx;
      rc = cdd_ffi_emit_translated_doc(
          fp, "/**\n * (*a*)\n *\n * supercalifragilistic wrap line\n */", "  ",
          &ocaml_s);
      g_fail_io_after = -1;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_IO, rc);
    }
    for (fail_idx = 1; fail_idx <= 40; ++fail_idx) {
      g_fail_io_after = fail_idx;
      rc = cdd_ffi_emit_translated_doc(
          fp, "/**\n * \n * supercalifragilisticexpialidocious wrap\n */", "  ",
          &tight_ln);
      g_fail_io_after = -1;
      if (rc == CDD_C_SUCCESS)
        break;
      ASSERT_EQ(CDD_C_ERROR_IO, rc);
    }
    g_fail_io_after = 1;
    ASSERT_EQ(CDD_C_ERROR_IO,
              cdd_ffi_emit_translated_doc(fp, "//", "  ", &tight_ln));
    g_fail_io_after = 2;
    ASSERT_EQ(CDD_C_ERROR_IO,
              cdd_ffi_emit_translated_doc(fp, "//", "  ", &tight_ln));
    g_fail_io_after = 1;
    ASSERT_EQ(CDD_C_ERROR_IO,
              cdd_ffi_emit_translated_doc(fp, "single (*x*)", "  ", &ocaml_s));
    g_fail_io_after = -1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_close_output_file(&fp));
  }

  /* 3. IR toposort & layout calculator branches (typedefs, cycles, overflows)
   */
  {
    cdd_ffi_ir_t ir;
    cdd_ffi_ir_node_t nodes[6];
    cdd_ffi_field_t flds[34];
    cdd_ffi_type_t tmpl_arg;
    cdd_ffi_type_t fn_ret;
    cdd_ffi_field_t fn_prm;
    cdd_ffi_abi_profile_t abi;
    const char *builtin_names[31];
    size_t bi;

    /* 3a. Toposort with template_args, fn_return_type, fn_params + fail hook */
    for (fail_idx = 0; fail_idx <= 5; ++fail_idx) {
      cdd_ffi_ir_node_t *heap_nodes =
          (cdd_ffi_ir_node_t *)calloc(4, sizeof(cdd_ffi_ir_node_t));
      ASSERT(heap_nodes != NULL);
      memset(&ir, 0, sizeof(ir));
      memset(&tmpl_arg, 0, sizeof(tmpl_arg));
      memset(&fn_ret, 0, sizeof(fn_ret));
      memset(&fn_prm, 0, sizeof(fn_prm));

      heap_nodes[0].kind = CDD_FFI_NODE_FUNCTION;
      heap_nodes[0].name = cdd_test_mut_str("use_fn");
      heap_nodes[0].return_or_base_type.kind = CDD_FFI_KIND_TEMPLATE_STRUCT_REF;
      tmpl_arg.kind = CDD_FFI_KIND_STRUCT_REF;
      tmpl_arg.ref_name = cdd_test_mut_str("DepA");
      heap_nodes[0].return_or_base_type.template_args = &tmpl_arg;
      heap_nodes[0].return_or_base_type.template_args_count = 1;
      fn_ret.kind = CDD_FFI_KIND_STRUCT_REF;
      fn_ret.ref_name = cdd_test_mut_str("DepB");
      fn_prm.type.kind = CDD_FFI_KIND_STRUCT_REF;
      fn_prm.type.ref_name = cdd_test_mut_str("DepC");
      heap_nodes[0].return_or_base_type.fn_return_type = &fn_ret;
      heap_nodes[0].return_or_base_type.fn_params = &fn_prm;
      heap_nodes[0].return_or_base_type.fn_params_count = 1;

      heap_nodes[1].kind = CDD_FFI_NODE_STRUCT;
      heap_nodes[1].name = cdd_test_mut_str("DepA");
      heap_nodes[2].kind = CDD_FFI_NODE_STRUCT;
      heap_nodes[2].name = cdd_test_mut_str("DepB");
      heap_nodes[3].kind = CDD_FFI_NODE_STRUCT;
      heap_nodes[3].name = cdd_test_mut_str("DepC");
      ir.nodes = heap_nodes;
      ir.nodes_count = 4;

      if (fail_idx > 0) {
        g_cdd_ffi_ir_toposort_fail = fail_idx;
        rc = cdd_ffi_ir_topological_sort(&ir);
        g_cdd_ffi_ir_toposort_fail = 0;
        if (rc == CDD_C_SUCCESS) {
          free(ir.nodes);
          break;
        }
      } else {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_topological_sort(&ir));
      }
      free(ir.nodes);
    }

    /* 3b. Built-in typedef names + STD_SHARED_PTR / STD_UNIQUE_PTR + packed
     * union */
    builtin_names[0] = "size_t";
    builtin_names[1] = "ssize_t";
    builtin_names[2] = "ptrdiff_t";
    builtin_names[3] = "intptr_t";
    builtin_names[4] = "uintptr_t";
    builtin_names[5] = "long";
    builtin_names[6] = "unsigned long";
    builtin_names[7] = "signed long";
    builtin_names[8] = "long int";
    builtin_names[9] = "unsigned long int";
    builtin_names[10] = "int8_t";
    builtin_names[11] = "uint8_t";
    builtin_names[12] = "char";
    builtin_names[13] = "unsigned char";
    builtin_names[14] = "signed char";
    builtin_names[15] = "bool";
    builtin_names[16] = "_Bool";
    builtin_names[17] = "int16_t";
    builtin_names[18] = "uint16_t";
    builtin_names[19] = "short";
    builtin_names[20] = "unsigned short";
    builtin_names[21] = "int32_t";
    builtin_names[22] = "uint32_t";
    builtin_names[23] = "int";
    builtin_names[24] = "unsigned int";
    builtin_names[25] = "float";
    builtin_names[26] = "int64_t";
    builtin_names[27] = "uint64_t";
    builtin_names[28] = "long long";
    builtin_names[29] = "unsigned long long";
    builtin_names[30] = "double";

    memset(&ir, 0, sizeof(ir));
    memset(nodes, 0, sizeof(nodes));
    memset(flds, 0, sizeof(flds));
    for (bi = 0; bi < 31; ++bi) {
      flds[bi].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
      flds[bi].type.ref_name = cdd_test_mut_str(builtin_names[bi]);
    }
    flds[31].type.kind = CDD_FFI_KIND_STD_SHARED_PTR;
    flds[32].type.kind = CDD_FFI_KIND_STD_UNIQUE_PTR;
    flds[33].type.kind = CDD_FFI_KIND_VOID;
    flds[33].type.array_size = 4;
    flds[33].bitfield_width = 1;

    nodes[0].kind = CDD_FFI_NODE_STRUCT;
    nodes[0].name = cdd_test_mut_str("AllBuiltins");
    nodes[0].fields = flds;
    nodes[0].fields_count = 34;

    nodes[1].kind = CDD_FFI_NODE_UNION;
    nodes[1].name = cdd_test_mut_str("PackedU");
    nodes[1].is_packed = 1;
    nodes[1].fields = flds;
    nodes[1].fields_count = 2;

    nodes[2].kind = CDD_FFI_NODE_UNION;
    nodes[2].name = cdd_test_mut_str("EmptyU");

    ir.nodes = nodes;
    ir.nodes_count = 3;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_compute_layout(&ir, NULL));
    ASSERT_EQ(1u, nodes[1].align_bytes);

    /* 3c. Unresolved refs allowed vs cycles vs overflows vs invalid ABI */
    memset(&abi, 0, sizeof(abi));
    abi.kind = (cdd_ffi_abi_kind_t)99;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, &abi));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_abi_profile_init(CDD_FFI_ABI_LP64, &abi));
    abi.pointer_align = 0;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, &abi));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_abi_profile_init(CDD_FFI_ABI_LP64, &abi));
    abi.long_size = 0;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, &abi));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_abi_profile_init(CDD_FFI_ABI_LP64, &abi));
    abi.long_align = 0;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, &abi));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_abi_profile_init(CDD_FFI_ABI_LP64, &abi));
    abi.enum_size = 0;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, &abi));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_abi_profile_init(CDD_FFI_ABI_LP64, &abi));
    abi.enum_align = 0;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, &abi));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_abi_profile_init(CDD_FFI_ABI_LP64, &abi));
    abi.int64_align = 0;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, &abi));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_abi_profile_init(CDD_FFI_ABI_LP64, &abi));
    abi.double_align = 0;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, &abi));

    /* Unresolved ENUM_REF, TYPEDEF_REF, STRUCT_REF, and unknown kind with
     * allow_unresolved_refs */
    memset(&abi, 0, sizeof(abi));
    abi.kind = CDD_FFI_ABI_LP64;
    abi.allow_unresolved_refs = 1;
    memset(flds, 0, sizeof(flds));
    flds[0].type.kind = CDD_FFI_KIND_ENUM_REF;
    flds[0].type.ref_name = cdd_test_mut_str("MissingE");
    flds[1].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    flds[1].type.ref_name = NULL;
    flds[2].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    flds[2].type.ref_name = cdd_test_mut_str("MissingT");
    flds[3].type.kind = CDD_FFI_KIND_STRUCT_REF;
    flds[3].type.ref_name = NULL;
    flds[4].type.kind = (cdd_ffi_primitive_kind_t)99;
    nodes[0].kind = CDD_FFI_NODE_STRUCT;
    nodes[0].fields = flds;
    nodes[0].fields_count = 5;
    ir.nodes = nodes;
    ir.nodes_count = 1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_compute_layout(&ir, &abi));

    /* Strict NULL/unknown ref errors */
    flds[0].type.kind = CDD_FFI_KIND_ENUM_REF;
    flds[0].type.ref_name = NULL;
    nodes[0].fields_count = 1;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));
    flds[0].type.ref_name = cdd_test_mut_str("MissingE");
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_ffi_ir_compute_layout(&ir, NULL));
    flds[0].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    flds[0].type.ref_name = NULL;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));
    flds[0].type.ref_name = cdd_test_mut_str("MissingT");
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_ffi_ir_compute_layout(&ir, NULL));
    flds[0].type.kind = CDD_FFI_KIND_STRUCT_REF;
    flds[0].type.ref_name = NULL;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));
    flds[0].type.kind = (cdd_ffi_primitive_kind_t)99;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));

    /* Cycles through TYPEDEF, ENUM_REF, UNION, FUNCTION */
    memset(nodes, 0, sizeof(nodes));
    nodes[0].kind = CDD_FFI_NODE_TYPEDEF;
    nodes[0].name = cdd_test_mut_str("TycA");
    nodes[0].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    nodes[0].return_or_base_type.ref_name = cdd_test_mut_str("TycA");
    ir.nodes_count = 1;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));

    nodes[0].return_or_base_type.kind = CDD_FFI_KIND_ENUM_REF;
    nodes[0].return_or_base_type.ref_name = cdd_test_mut_str("TycA");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));

    memset(flds, 0, sizeof(flds));
    flds[0].type.kind = CDD_FFI_KIND_STRUCT_REF;
    flds[0].type.ref_name = cdd_test_mut_str("Ucyc");
    nodes[0].kind = CDD_FFI_NODE_UNION;
    nodes[0].name = cdd_test_mut_str("Ucyc");
    nodes[0].fields = flds;
    nodes[0].fields_count = 1;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));

    nodes[0].kind = CDD_FFI_NODE_FUNCTION;
    nodes[0].name = cdd_test_mut_str("Fcyc");
    nodes[0].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
    nodes[0].return_or_base_type.ref_name = cdd_test_mut_str("Ucyc");
    nodes[1].kind = CDD_FFI_NODE_UNION;
    nodes[1].name = cdd_test_mut_str("Ucyc");
    nodes[1].fields = flds;
    nodes[1].fields_count = 1;
    ir.nodes_count = 2;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));

    nodes[0].return_or_base_type.kind = CDD_FFI_KIND_INT32;
    nodes[0].return_or_base_type.ref_name = NULL;
    nodes[0].fields = flds;
    nodes[0].fields_count = 1;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));

#if !defined(_WIN64)
    /* Size/alignment arithmetic overflows (LP64 / 32-bit where
     * 2 * (size_t)LONG_MAX + 1 == SIZE_MAX) */
    memset(nodes, 0, sizeof(nodes));
    memset(flds, 0, sizeof(flds));
    flds[0].type.kind = CDD_FFI_KIND_UINT64;
    flds[0].type.array_size = LONG_MAX;
    nodes[0].kind = CDD_FFI_NODE_STRUCT;
    nodes[0].name = cdd_test_mut_str("ArrOvf");
    nodes[0].fields = flds;
    nodes[0].fields_count = 1;
    ir.nodes_count = 1;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));

    /* 2 * LONG_MAX + 1 = SIZE_MAX: test field addition, alignment, trailing
     * pad, union, and bitfield overflows */
    flds[0].type.kind = CDD_FFI_KIND_UINT8;
    flds[0].type.array_size = LONG_MAX;
    flds[1].type.kind = CDD_FFI_KIND_UINT8;
    flds[1].type.array_size = LONG_MAX;
    flds[2].type.kind = CDD_FFI_KIND_UINT64;
    flds[2].type.array_size = 0;
    nodes[0].fields_count = 3;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));

    /* Exact cur_offset = SIZE_MAX (2*LONG_MAX + 1), then
     * align_up_checked(SIZE_MAX, 8) overflows */
    flds[2].type.kind = CDD_FFI_KIND_UINT8;
    flds[3].type.kind = CDD_FFI_KIND_UINT64;
    nodes[0].fields_count = 4;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));

    /* Bitfield align overflow and bitfield max_sz - f_size overflow */
    flds[3].bitfield_width = 4;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));
    flds[2].bitfield_width = 0;
    flds[2].type.kind = CDD_FFI_KIND_UINT64;
    flds[2].bitfield_width = 4;
    nodes[0].fields_count = 3;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));

    /* Struct trailing pad overflow: field0 uint64 (8), field1 uint8[LONG_MAX],
     * field2 uint8[LONG_MAX - 8] -> cur_offset = SIZE_MAX - 1, struct_align = 8
     */
    memset(flds, 0, sizeof(flds));
    flds[0].type.kind = CDD_FFI_KIND_UINT64;
    flds[1].type.kind = CDD_FFI_KIND_UINT8;
    flds[1].type.array_size = LONG_MAX;
    flds[2].type.kind = CDD_FFI_KIND_UINT8;
    flds[2].type.array_size = LONG_MAX - 8;
    nodes[0].fields_count = 3;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));

    /* Union align_up_checked overflow: variant0 S_sz_max_minus_1 (SIZE_MAX-1,
     * align 1), variant1 uint64 (8, align 8) */
    nodes[0].is_packed = 1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_compute_layout(&ir, NULL));
    flds[3].type.kind = CDD_FFI_KIND_STRUCT_REF;
    flds[3].type.ref_name = cdd_test_mut_str("ArrOvf");
    flds[4].type.kind = CDD_FFI_KIND_UINT64;
    nodes[1].kind = CDD_FFI_NODE_UNION;
    nodes[1].name = cdd_test_mut_str("UOvf");
    nodes[1].fields = &flds[3];
    nodes[1].fields_count = 2;
    ir.nodes_count = 2;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));
    /* aligned_off = SIZE_MAX - 15 (already 8-aligned), f_size = 32 ->
     * aligned_off > max_sz - f_size */
    memset(flds, 0, sizeof(flds));
    flds[0].type.kind = CDD_FFI_KIND_UINT8;
    flds[0].type.array_size = LONG_MAX - 7;
    flds[1].type.kind = CDD_FFI_KIND_UINT8;
    flds[1].type.array_size = LONG_MAX - 7;
    flds[2].type.kind = CDD_FFI_KIND_UINT64;
    flds[2].type.array_size = 4;
    nodes[0].is_packed = 0;
    nodes[0].fields = flds;
    nodes[0].fields_count = 3;
    ir.nodes_count = 1;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));

    /* Same for bitfield: aligned_off = SIZE_MAX - 7 (8-aligned), f_size = 8 ->
     * aligned_off > max_sz - 8 */
    flds[0].type.array_size = LONG_MAX - 3;
    flds[1].type.array_size = LONG_MAX - 3;
    flds[2].type.kind = CDD_FFI_KIND_UINT64;
    flds[2].type.array_size = 0;
    flds[2].bitfield_width = 4;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_compute_layout(&ir, NULL));
#endif
  }

  /* 4. DSL parser all primitives + function-pointer error & OOM paths */
  {
    const char *rich_dsl =
        "func prims(i16 a, u16 b, u32 c, i64 d, isize e, u64 f, usize g, "
        "size_t h, f32 i, f64 j, bool k, "
        "func(func(i32 x) i32 inner, va_list, MyStruct s) func(u8 y) void cb) "
        "i32;";
    const char *cb_dsl = "func f(func(i32 a, va_list, u8 b) i32 cb) i32;";
    const char *cb0_dsl = "func f(func() i32 cb) i32;";
    const char *bad_dsls[5];
    size_t di;
    cdd_dsl_token_list_t toks;
    cdd_ffi_ir_t *parsed = NULL;

    ASSERT_EQ(CDD_C_SUCCESS, cdd_dsl_tokenize(cb0_dsl, &toks));
    for (fail_idx = 1; fail_idx <= 60; ++fail_idx) {
      g_ffi_extractor_alloc_fail = fail_idx;
      rc = cdd_dsl_parse(&toks, &parsed);
      g_ffi_extractor_alloc_fail = 0;
      if (rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(parsed));
        C_CDD_FREE(parsed);
        parsed = NULL;
        break;
      }
      ASSERT(parsed == NULL);
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_dsl_token_list_free(&toks));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_dsl_tokenize(cb_dsl, &toks));
    for (fail_idx = 1; fail_idx <= 120; ++fail_idx) {
      g_ffi_extractor_alloc_fail = fail_idx;
      rc = cdd_dsl_parse(&toks, &parsed);
      g_ffi_extractor_alloc_fail = 0;
      if (rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(parsed));
        C_CDD_FREE(parsed);
        parsed = NULL;
        break;
      }
      ASSERT(parsed == NULL);
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_dsl_token_list_free(&toks));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_dsl_tokenize(rich_dsl, &toks));
    for (fail_idx = 1; fail_idx <= 160; ++fail_idx) {
      g_ffi_extractor_alloc_fail = fail_idx;
      rc = cdd_dsl_parse(&toks, &parsed);
      g_ffi_extractor_alloc_fail = 0;
      if (rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(parsed));
        C_CDD_FREE(parsed);
        parsed = NULL;
        break;
      }
      ASSERT(parsed == NULL);
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_dsl_parse(&toks, &parsed));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(parsed));
    C_CDD_FREE(parsed);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_dsl_token_list_free(&toks));

    bad_dsls[0] = "func f(func i32 cb);";
    bad_dsls[1] = "func f(func(i32 a";
    bad_dsls[2] = "func f(func([in] ) i32 cb);";
    bad_dsls[3] = "func f(func(i32 a) ;);";
    bad_dsls[4] = "func f() :;";
    for (di = 0; di < 5; ++di) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_dsl_tokenize(bad_dsls[di], &toks));
      ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_dsl_parse(&toks, &parsed));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_dsl_token_list_free(&toks));
    }
  }

  /* 5. C/C++ FFI extractor callback, packed, macro, and virtual OOM paths */
  {
    const char *c_hdr_1 = "#pragma pack(push, 1)\n"
                          "#define MY_STR_M \"hello\"\n"
                          "#define MY_FLT_M 2.5\n"
                          "struct SubS { int x; };\n"
                          "union SubU { int y; };\n"
                          "enum SubE { SUB_E0 = 0 };\n"
                          "struct PackedCb {\n"
                          "  struct SubS on_match;\n"
                          "  int plain_int;\n"
                          "};\n"
                          "int sp_fn(int a , int b ) { return a + b; }\n"
                          "int empty_seg_fn(int a , ) { return a; }\n";
    const char *c_hdr_2 =
        "   \n"
        "} /* stray brace */\n"
        "int my_typedef = 1;\n"
        "typedef int NormalTd;\n"
        "int z;typedef struct SubS ( * * RetStructTd ) ( const  char * \t "
        "const p, "
        "struct  SubS *s, union SubU *u, enum  SubE e, void *, const void *, "
        "unsigned int, int very_long_parameter_identifier_name_xyz, "
        "void (*nested)(int, int), ... );\n";
    const char *c_hdr_3 =
        "typedef int (*DupVoidCb)(void);\n"
        "typedef int (*DupVoidCb)(void);\n"
        "typedef int (*DupTdCb)(int a, struct SubS s);\n"
        "typedef int (*DupTdCb)(int a, struct SubS s);\n"
        "typedef struct { int x; } BraceTd;\n"
        "typedef int (*)(int);\n"
        "typedef void (*AbcVoidCb)(int, abc, char, *, void);\n"
        "   (*EmptyRetCb)(int);\n"
        "typedef int (*NoClose1;\n"
        "typedef int (*NoClose2)(int;\n"
        "typedef int (*EmptySegCb)(int a, , *);\n";
    const char *c_hdr_4 = "class ClsSkip { int (*f)(int); };\n"
                          "template <typename T> void tmpl_cb(int (*f)(int));\n"
                          "(*lead_paren)(int);\n"
                          "int )bad_order(int (*f;\n"
                          "int uncl_cb(int (*f;\n"
                          "int *(*ret_fp)(int);\n"
                          "__attribute__((unused)) (*attr_cb)(int);\n"
                          "int __attribute_x(int (*f)(int));\n"
                          "SubS reg_cb_sp ( int (*cb_sp)(void) );\n"
                          "void reg_anon_cb(int (*)(void));\n"
                          "void reg_anon_cb(int (*)(void));\n"
                          "void bad_cb_inner(int (*bad_inner));\n";
    const char *oom_mem_hdr =
        "#pragma pack(1)\n"
        "typedef struct SubS (*OomTd1)(enum SubE e, struct SubS s, int p);\n"
        "SubS oom_cb_fn(int (*)(void));\n"
        "void oom_named_cb(int (*nm)(int));\n"
        "typedef int UnfinishedAtEof";
    const char *struct_cb_raw =
        "#pragma pack(1)\n"
        "struct PackedCb {\n"
        "  int ( * * on_match ) ( void * , unsigned int );\n"
        "  int (*on_plain)(int x);\n"
        "  int (*on_added)(int x);\n"
        "  int (*)(int);\n"
        "  int (not_a_fp)(int);\n"
        "} __attribute__((packed));\n"
        "struct FwdOnly;\n"
        "struct AttrAfter { int x; }; /* packed */\n"
        "struct NoInnerSemi { int (f) }\n"
        "struct NoSemiAtEnd { int x; }\n";
    char long_ret_td[310];
    char long_stmt_s[620];
    char span_4k[4200];
    char long_td[600];
    char long_fn[180];
    char c_hdr[3600];
    char full_struct_raw[5600];
    const char *c_path = "test_ofc_out/b2/ext_cov.h";
    cdd_generate_bindings_config_t cfg;
    cdd_ffi_ir_t *ir_out = NULL;

    memset(long_ret_td, 'a', sizeof(long_ret_td) - 1);
    memcpy(long_ret_td, "typedef struct ", 15);
    memcpy(long_ret_td + 275, " (*LongRetTd)(int);\n", 21);

    memset(long_td, ' ', sizeof(long_td) - 1);
    memcpy(long_td, "typedef int", 11);
    memcpy(long_td + 530, "(*LongTd)(int);\n", 16);
    long_td[546] = '\0';

    memset(long_fn, 'a', 135);
    memcpy(long_fn, "void ", 5);
    memcpy(long_fn + 135, "(int (*cb)(int));\n", 19);

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_snprintf_checked(c_hdr, sizeof(c_hdr), "%s%s%s%s%s%s%s",
                                       c_hdr_1, c_hdr_2, c_hdr_3, c_hdr_4,
                                       long_ret_td, long_td, long_fn));
    ASSERT_EQ(CDD_C_SUCCESS, write_to_file(c_path, c_hdr_1));
    memset(&cfg, 0, sizeof(cfg));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_ir_extract_exports(c_path, c_hdr, &cfg, &ir_out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(ir_out));
    C_CDD_FREE(ir_out);
    ir_out = NULL;

    /* Direct OOM sweep over extract_func_ptr_typedefs_and_packed */
    ASSERT_EQ(CDD_C_SUCCESS, write_to_file(c_path, "int d_v;\n"));
    for (fail_idx = 1; fail_idx <= 60; ++fail_idx) {
      cdd_ffi_ir_t oom_ir;
      memset(&oom_ir, 0, sizeof(oom_ir));
      oom_ir.nodes_count = 1;
      oom_ir.nodes_capacity = 1;
      oom_ir.nodes = (cdd_ffi_ir_node_t *)calloc(1, sizeof(cdd_ffi_ir_node_t));
      oom_ir.nodes[0].kind = CDD_FFI_NODE_STRUCT;
      oom_ir.nodes[0].name = NULL;
      g_ffi_extractor_alloc_fail = fail_idx;
      rc = cdd_ffi_extract_single_file_exports_test(&oom_ir, c_path,
                                                    oom_mem_hdr, &cfg);
      g_ffi_extractor_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(&oom_ir));
      if (rc == CDD_C_SUCCESS)
        break;
    }

    /* Pre-populated union, unnamed node, >4k span, >512 stmt, and PackedCb
     * matching/adding struct callback fields + OOM */
    memset(long_stmt_s, ' ', sizeof(long_stmt_s) - 1);
    memcpy(long_stmt_s, "struct BigStmt { int (", 22);
    memcpy(long_stmt_s + 550, "*big)(int); };\n", 16);
    memset(span_4k, ' ', sizeof(span_4k) - 1);
    memcpy(span_4k, "struct Span4k { int x; }", 24);
    memcpy(span_4k + 4120, ";\n", 3);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_snprintf_checked(full_struct_raw, sizeof(full_struct_raw),
                                       "%s%s%s", long_stmt_s, span_4k,
                                       struct_cb_raw));

    for (fail_idx = 0; fail_idx <= 40; ++fail_idx) {
      cdd_ffi_ir_t pre_ir;
      memset(&pre_ir, 0, sizeof(pre_ir));
      pre_ir.nodes_count = 10;
      pre_ir.nodes_capacity = 12;
      pre_ir.nodes = (cdd_ffi_ir_node_t *)calloc(12, sizeof(cdd_ffi_ir_node_t));
      pre_ir.nodes[0].kind = CDD_FFI_NODE_UNION;
      pre_ir.nodes[0].name = strdup("PreU");
      pre_ir.nodes[1].kind = CDD_FFI_NODE_STRUCT;
      pre_ir.nodes[1].name = NULL;
      pre_ir.nodes[2].kind = CDD_FFI_NODE_STRUCT;
      pre_ir.nodes[2].name = strdup("PackedCb");
      pre_ir.nodes[2].fields_count = 3;
      pre_ir.nodes[2].fields =
          (cdd_ffi_field_t *)calloc(3, sizeof(cdd_ffi_field_t));
      pre_ir.nodes[2].fields[0].name = NULL;
      pre_ir.nodes[2].fields[1].name = strdup("on_match");
      pre_ir.nodes[2].fields[1].type.kind = CDD_FFI_KIND_STRUCT_REF;
      pre_ir.nodes[2].fields[1].type.ref_name = strdup("OldRef");
      pre_ir.nodes[2].fields[2].name = strdup("on_plain");
      pre_ir.nodes[2].fields[2].type.kind = CDD_FFI_KIND_INT32;
      pre_ir.nodes[3].kind = CDD_FFI_NODE_STRUCT;
      pre_ir.nodes[3].name = strdup("FwdOnly");
      pre_ir.nodes[4].kind = CDD_FFI_NODE_STRUCT;
      pre_ir.nodes[4].name = strdup("NoInnerSemi");
      pre_ir.nodes[5].kind = CDD_FFI_NODE_STRUCT;
      pre_ir.nodes[5].name = strdup("NoSemiAtEnd");
      pre_ir.nodes[6].kind = CDD_FFI_NODE_STRUCT;
      pre_ir.nodes[6].name = strdup("AttrAfter");
      pre_ir.nodes[7].kind = CDD_FFI_NODE_STRUCT;
      pre_ir.nodes[7].name = strdup("BigStmt");
      pre_ir.nodes[8].kind = CDD_FFI_NODE_STRUCT;
      pre_ir.nodes[8].name = strdup("Span4k");
      pre_ir.nodes[9].kind = CDD_FFI_NODE_STRUCT;
      pre_ir.nodes[9].name = strdup("UnclosedTail");

      if (fail_idx > 0)
        g_ffi_extractor_alloc_fail = fail_idx;
      rc = cdd_ffi_extract_single_file_exports_test(&pre_ir, c_path,
                                                    full_struct_raw, &cfg);
      g_ffi_extractor_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(&pre_ir));
      if (fail_idx > 0 && rc == CDD_C_SUCCESS)
        break;
    }

    /* Also test unclosed `{` at very end of buffer (`rbrace == NULL`) */
    {
      cdd_ffi_ir_t uncl_ir;
      memset(&uncl_ir, 0, sizeof(uncl_ir));
      uncl_ir.nodes_count = 1;
      uncl_ir.nodes_capacity = 2;
      uncl_ir.nodes = (cdd_ffi_ir_node_t *)calloc(2, sizeof(cdd_ffi_ir_node_t));
      uncl_ir.nodes[0].kind = CDD_FFI_NODE_STRUCT;
      uncl_ir.nodes[0].name = strdup("UnclosedTail");
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_ffi_extract_single_file_exports_test(
                    &uncl_ir, c_path, "/* struct UnclosedTail { */", &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(&uncl_ir));
    }
  }

  PASS();
}

/**
 * @brief Exhaustive line, branch, OOM, step-fault, and I/O fault-injection
 * coverage test across `cdd_api.c`, `inspector.c`, `preprocessor.c`,
 * `preprocessor_eval.c`, `macro_evaluator.c`, `cdd_ffi_ir_types.c`,
 * `cdd_ffi_ir_extractor.c`, `cdd_ffi_emit_fortran.c`, `cdd_ffi_emit_cobol.c`,
 * `cdd_ffi_emit_ocaml.c`, and `cdd_ffi_emit_ocaml5.c`.
 *
 * @return Greatest test result.
 */
TEST test_ffi_ocaml5_and_c_hdr_100_percent_coverage(void) {
  cdd_c_error_t rc;
  int k;

  /* 1. cdd_ffi_ir_types.c exact integer alias spellings */
  {
    static const struct {
      const char *name;
      cdd_ffi_primitive_kind_t expected;
    } k_type_cases[] = {{"short int", CDD_FFI_KIND_INT16},
                        {"signed short", CDD_FFI_KIND_INT16},
                        {"signed int", CDD_FFI_KIND_INT32},
                        {"signed", CDD_FFI_KIND_INT32},
                        {"integer", CDD_FFI_KIND_INT32},
                        {"signed long long", CDD_FFI_KIND_INT64},
                        {"__int64", CDD_FFI_KIND_INT64},
                        {"unsigned __int64", CDD_FFI_KIND_UINT64}};
    size_t ti;
    for (ti = 0; ti < sizeof(k_type_cases) / sizeof(k_type_cases[0]); ti++) {
      cdd_ffi_primitive_kind_t got = CDD_FFI_KIND_VOID;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_map_c_type_to_ffi_kind_test(
                                   k_type_cases[ti].name, &got));
      ASSERT_EQ(k_type_cases[ti].expected, got);
    }
  }

  /* 2. cdd_api.c ocaml_native alias, NULL input dir check, and dir OOM */
  {
    cdd_generate_bindings_config_t cfg;
    ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/oc5_api"));
    ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_ofc_out/oc5_api/tiny.h",
                                           "int tiny_api_fn(int x);\n"));
    memset(&cfg, 0, sizeof(cfg));
    cfg.input = NULL;
    cfg.output_dir = "test_ofc_out/oc5_api";
    cfg.target_langs = "ocaml_native";
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_generate_bindings(&cfg));

    cfg.input = "test_ofc_out/oc5_api/tiny.h";
    cfg.library_name = "demo_nat";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_generate_bindings(&cfg));

    g_fail_io_after = 2;
    rc = cdd_generate_bindings(&cfg);
    g_fail_io_after = -1;
    ASSERT_EQ(CDD_C_ERROR_IO, rc);

    cfg.input = "test_ofc_out/oc5_api";
    g_cdd_alloc_fail = 1;
    rc = cdd_generate_bindings(&cfg);
    g_cdd_alloc_fail = 0;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
  }

  /* 3. inspector.c, preprocessor.c, preprocessor_eval.c, macro_evaluator.c,
   * and cdd_ffi_ir_extractor.c C-header / directory edge cases + OOM sweeps */
  {
    static const char *const k_insp_lines[] = {
        "\n",
        "#define /* cmt */\n",
        "#define 123\n",
        "#define inline __inline__\n",
        "#define EPERM 1\n",
        "#define EMPTY_MAC\n",
        "#define CONT_MAC \\\n  42\n",
        "#ifdef /* cmt */\n#endif\n",
        "#ifdef 123\n#endif\n",
        "#ifdef inline   \n#endif\n",
        "  \r\n",
        "#if defined(inline) && \\\n 1 && \\\r\n 1\n",
        "#include \"sub_hdr.hpp\"\n",
        "#endif\n",
        "typedef \n",
        "typedef  _Check_return_\n",
        "typedef  _Check_return_  enum InspE1 { IE1_A = EMPTY_MAC + 1 } ;\n",
        "typedef _Check_return_extra int cr_extra_t;\n",
        "typedef _Check_return__ int cr_under_t;\n",
        "struct FwdColon : Base;\n",
        "enum InspE2 {\n",
        "  /* single line */ IE2_A /* c1, c2 */ = (1 + 2),\n",
        "  /* multi-line\n",
        "     block comment */\n",
        "  IE2_C /* ok */ = 3, IE2_D /* unclosed\n",
        "     tail of unclosed */,\n",
        "  IE2_B = 4\n",
        "};\n",
        "enum{ ANON_E1 = 1 };\n",
        "enum { ANON_V1 = 10, ANON_V2 = 20 };\n",
        "enum_fake enum RealAfterFake { RAF_A = 1 };\n",
        "typedef\tenum TabTdEnum { TTE_A = 0 } tab_td_enum_t;\n",
        "enum BracedInner {\n",
        "#if 0\n",
        "{\n",
        "#endif\n",
        "#define IN_ENUM_CONT \\\n 1\n",
        "  BI_A = 1,\n",
        "  BI_B = 2\n",
        "#if 1\n",
        "}\n",
        "#endif\n",
        "};\n",
        "#if 1\n",
        "typedef enum DualTag {\n",
        "#elif 0\n",
        "typedef enum DualTag {\n",
        "#endif\n",
        "  DUAL_OK = 0\n",
        "} dual_tag_error_t;\n",
        "#if 1\n",
        "typedef enum DualElseTag {\n",
        "#else\n",
        "typedef enum DualElseTag {\n",
        "#endif\n",
        "  DUAL_ELSE_OK = 0\n",
        "} dual_else_tag_t;\n",
        "struct PackMe_extra { int x; };\n",
        "static inline struct PackMe *pack_helper(struct PackMe) { return 0; "
        "}\n",
        "static inline struct PackMe pack_byval(int a) { struct PackMe r = "
        "{0}; return r; }\n",
        "static inline struct PackMe pack_byval2(int a, int b) { struct PackMe "
        "r = {0}; return r; }\n",
        "struct PlainStruct {\n",
        "#ifdef OPT_BF\n",
        "  int bf : 3  ;\n",
        "#endif\n",
        "  /** @brief Member doc. */\n",
        "  int m_bf : 2  ;\n",
        "  int (*cb_mem)(int);\n",
        "  int (*)(int);\n",
        "  int (*bad_cb);\n",
        "  int flex[];\n",
        "  int arr_sp [2];\n",
        "  int [2];\n",
        "  [2];\n",
        "  int ];\n",
        "  int;\n",
        "};\n",
        "// c99 line comment\n",
        "#define TOP_CONT \\\n 1\n",
        "struct OnlyAnon { int [2]; };\n",
        "struct __attribute__((packed)) PackMe {\n",
        "  int pk_x;\n",
        "};\n",
        "struct EmptySemi { int; };\n",
        "typedef int my_volatile;\n",
        "typedef int my_const;\n",
        "typedef int aconst;\n",
        "typedef int avolatile;\n",
        "int (*global_fp_var)(int);\n",
        "extern \"C\" OCAML_ORM_EXPORT OCAML_ORM_NO_DISCARD int ext_one_fn("
        "int *const p, int *volatile q);\n",
        "extern \"C\" {\n",
        "  struct OpqSpaced   ;\n",
        "  typedef int (*GoodFpTd)(int a);\n",
        "  typedef int (*GoodFpTd)(int a);\n",
        "  typedef int (*)(int);\n",
        "  typedef int (*BadFpTd);\n",
        "  typedef unsigned long size_t;\n",
        "  typedef size_t;\n",
        "  typedef int [4];\n",
        "};\n",
        "/** @brief Intent test. @blocking @param[in,out] pio IO. "
        "@param[out] po Out. @param[in] pi In. */\n",
        "OCAML_ORM_EXPORT OCAML_ORM_NO_DISCARD int fn_intents(\n",
        "    int *pio, int *po, const int *pi, _Out_ int *so,\n",
        "    _Inout_ int *sio, _In_ const int *si, int [4], int [],\n",
        "    const*cp, volatile*vp, cr_extra_t * const mcp,\n",
        "    cr_extra_t * volatile mvp, my_volatile *uvp, my_const *ucp,\n",
        "    aconst *acp, avolatile *avp,\n",
        "    int (*named_cb)(int), int (*)(void), int (*bad_p), void, ...);\n",
        "int _Check_return_(\n",
        "    int x);\n"};
    char *hdr_buf = (char *)calloc(1, 10240);
    char long_a[150];
    char long_b[150];
    char long_param[600];
    size_t li;
    cdd_generate_bindings_config_t ecfg;
    cdd_ffi_ir_t *eir = NULL;

    ASSERT(hdr_buf != NULL);
    for (li = 0; li < sizeof(k_insp_lines) / sizeof(k_insp_lines[0]); li++) {
      CDD_STRCAT(hdr_buf, 10240, k_insp_lines[li]);
    }
    memset(long_a, 'A', 140);
    long_a[140] = '\0';
    memset(long_b, 'B', 140);
    long_b[140] = '\0';
    CDD_STRCAT(hdr_buf, 10240, "struct ");
    CDD_STRCAT(hdr_buf, 10240, long_a);
    CDD_STRCAT(hdr_buf, 10240, " { int v; };\n");
    CDD_STRCAT(hdr_buf, 10240, "enum ");
    CDD_STRCAT(hdr_buf, 10240, long_a);
    CDD_STRCAT(hdr_buf, 10240, " { LA_EV0 = 0 };\n");
    CDD_STRCAT(hdr_buf, 10240, "typedef enum { LONG_EV = 0 } ");
    CDD_STRCAT(hdr_buf, 10240, long_b);
    CDD_STRCAT(hdr_buf, 10240, ";\n");
    CDD_STRCPY(long_param, sizeof(long_param),
               "OCAML_ORM_EXPORT OCAML_ORM_NO_DISCARD int fn_long_param(const "
               "int ");
    memset(long_param + strlen(long_param), 'p', 515);
    long_param[strlen("OCAML_ORM_EXPORT OCAML_ORM_NO_DISCARD int "
                      "fn_long_param(const int ") +
               515] = '\0';
    CDD_STRCAT(long_param, sizeof(long_param), ");\n");
    CDD_STRCAT(hdr_buf, 10240, long_param);
    CDD_STRCAT(hdr_buf, 10240,
               "char q_chr = '\\''; const char *q_str = \"a\\\"b\";\n"
               "char dq_chr = '\"'; const char *sq_str = \"'\";\n");
    CDD_STRCAT(hdr_buf, 10240, "OCAML_ORM_EXPORT int ");
    CDD_STRCAT(hdr_buf, 10240, long_a);
    CDD_STRCAT(hdr_buf, 10240, "(int x);\n");
    CDD_STRCAT(hdr_buf, 10240, "enum LongExE { LEE_0 = ");
    CDD_STRCAT(hdr_buf, 10240, long_a);
    CDD_STRCAT(hdr_buf, 10240, " + ");
    CDD_STRCAT(hdr_buf, 10240, long_b);
    CDD_STRCAT(hdr_buf, 10240, " };\n");
    CDD_STRCAT(hdr_buf, 10240, "enum LongVarNameE { ");
    CDD_STRCAT(hdr_buf, 10240, long_a);
    CDD_STRCAT(hdr_buf, 10240, " = 0 };\n");
    {
      char long_mem[560];
      CDD_STRCPY(long_mem, sizeof(long_mem), "struct LongMemS { int ok; int ");
      memset(long_mem + strlen(long_mem), 'm', 515);
      long_mem[strlen("struct LongMemS { int ok; int ") + 515] = '\0';
      CDD_STRCAT(long_mem, sizeof(long_mem), "; };\n");
      CDD_STRCAT(hdr_buf, 10240, long_mem);
    }
    CDD_STRCAT(hdr_buf, 10240,
               "#define FN_LIKE(x) ((x) + 1)\n"
               ";\n"
               "struct   TwoSpacesOpq ;\n"
               "struct ;\n"
               "struct +;\n"
               "struct HasParen(int);\n"
               "struct HasStar *hs_p;\n"
               "struct FooVar bar_var;\n"
               "typedef int;\n"
               "typedef int dup_td_x;\n"
               "typedef int dup_td_x;\n");
    CDD_STRCAT(hdr_buf, 10240,
               "typedef enum { EMPTY_ALIAS_E = 0 } ;\n"
               "typedef enum{ NO_SP_ENUM = 0 } no_sp_enum_t;\n"
               "typedef enum SameTagAlias { STA_0 = 0 } SameTagAlias;\n"
               "enum EmptyWsE {   };\n"
               "#ifdef UNDEF_GUARD_E\n"
               "enum GuardedCloseE {\n"
               "#endif\n"
               "  GCE_0 = 0\n"
               "};\n"
               "enum BadParenE { BPE_0 = 1 ) , BPE_1 = 2 };\n"
               "enum HashAtEnd { HAE_0 = 1,\n#ifdef X }\n};\n"
               "enum EdgeVars { EV_EMPTY_EQ = , EV_STR = \"hi\", 123 };\n");
    CDD_STRCAT(hdr_buf, 10240,
               "struct StarDocS {\n#define SD_M *a\n  int x;\n};\n"
               "struct HashSemiS { int ok; #define HS_NO_NL ; };\n"
               "int mid_hash_stmt = 1 # ;\n"
               "enum EscSpaceE {\n#define ESE_X \\ \n  ESE_0 = 0\n};\n"
               "enum CommaInParenE { CIP_0 = FN_LIKE((1, 2)), CIP_1 = 3 };\n"
               "enum HashNoNl1 { #define HNN1 , HNN1_OK = 0 };\n"
               "enum HashNoNl2 { { #define HNN2 } , HNN2_OK = 0 };\n"
               "enum UnderscoreVarE { _UVE_0 = 0 };\n"
               "OCAML_ORM_EXPORT int +(int x);\n"
               "OCAML_ORM_EXPORT int fn_cb2(int (*cb)(int a, int b));\n"
               "OCAML_ORM_EXPORT int fn_char4(char, long);\n");
    CDD_STRCAT(hdr_buf, 10240,
               "struct HasNested {\n  int ok;\n  struct { int a; } u;\n};\n"
               "struct HasTmpl {\n  int ok;\n  Box<int> b;\n};\n"
               "struct HasStd {\n  int ok;\n  std::string s;\n};\n"
               "int bad_rp );\n"
               "static int st_skip_fn(int x);\n"
               "(fn_at_zero)(int x);\n"
               "int (fn_paren_id)(int x);\n"
               "fn_no_ret(int x);\n"
               "__attribute__((unused));\n"
               "OCAML_ORM_EXPORT int fn_sp_paren ( int a  ,  , int (np) );\n"
               "OCAML_ORM_EXPORT int fn_unmatched_p(int a) );\n"
               "/** @brief release @ffi_release_gil */\n"
               "OCAML_ORM_EXPORT int fn_nodoc_anon(int);\n");
    CDD_STRCAT(hdr_buf, 10240,
               "struct AfterAttr aa_1;\n"
               "static inline void fn_aa_ptr(struct AfterAttr *p) {}\n"
               "static inline void fn_aa_comma(struct AfterAttr a, int b) {}\n"
               "static inline void fn_aa(struct AfterAttr) {}\n"
               "struct AfterAttr { int x; };\n");
    CDD_STRCAT(hdr_buf, 10240,
               "#ifdef C_ABSTRACT_HTTP_IMPLEMENTATION\nint hid = 1;\n");

    ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/cov100_dir"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_ofc_out/cov100_dir/main_hdr.h", hdr_buf));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file(
                  "test_ofc_out/cov100_dir/sub_hdr.hpp",
                  "*/\n/* C_ABSTRACT_HTTP_ENABLE_WEBSOCKETS */\n"
                  "enum SharedEnum { SE_ONE = 1 };\n"
                  "C_ABSTRACT_HTTP_API int http_loop_run(void);\n"
                  "C_ABSTRACT_HTTP_API int http_plain_helper(void);\n"
                  "#ifdef C_ABSTRACT_HTTP_IMPLEMENTATION\nint h2 = 0;\n#endif\n"
                  "/*"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_ofc_out/cov100_dir/ignore.txt", "not hdr\n"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_ofc_out/cov100_dir/Makefile", "all:\n"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_ofc_out/cov100_dir/shared_a.h",
                            "#define SHARED_MAC 1\n"
                            "#define SharedSame 1\n"
                            "#define SharedSameEnum 1\n"
                            "typedef enum { SDE_1 = 0 } shared_dir_enum_t;\n"
                            "typedef enum {} shared_empty_enum_t;\n"
                            "struct SharedDirPod { int x; };\n"
                            "struct SharedEmptyStruct {};\n"
                            "struct UnclosedS { int a; };\n"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_ofc_out/cov100_dir/shared_b.h",
                            "#define SHARED_MAC 1\n"
                            "struct SharedSame { int x; };\n"
                            "typedef enum { SSE_0 = 0 } SharedSameEnum;\n"
                            "typedef enum { SDE_1 = 0 } shared_dir_enum_t;\n"
                            "typedef enum {} shared_empty_enum_t;\n"
                            "struct SharedDirPod { int x; };\n"
                            "struct SharedEmptyStruct {};\n"
                            "struct UnclosedS { int a;"));
    /* Add 16 tiny headers so directory collector grows capacity 0->16->32 */
    for (k = 0; k < 16; k++) {
      char pbuf[128];
      char cbuf[128];
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_snprintf_checked(
                                   pbuf, sizeof(pbuf),
                                   "test_ofc_out/cov100_dir/extra_%02d.h", k));
      if (k == 0) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "struct AtZero;\n");
      } else if (k == 1) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "'c';\n\"s\";\n");
      } else if (k == 2) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "/*d*/struct AtZeroDoc;\n");
      } else if (k == 3) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "struct UnclosedBr { int x;");
      } else if (k == 4) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "// eof comment");
      } else if (k == 5) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "#define EOF_BS \\");
      } else if (k == 6) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "extern \"C\"");
      } else if (k == 7) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "extern \"C\" { int x; }");
      } else if (k == 8) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "enum EUncl {\n#define X \\");
      } else if (k == 9) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "typedef enum { E_EOF = 0 }");
      } else if (k == 10) {
        CDD_STRCPY(cbuf, sizeof(cbuf), ")fn_bad_order(;");
      } else if (k == 11) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "int x_no_semi");
      } else if (k == 12) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "typedef enum { E_WS = 0 }   ");
      } else if (k == 13) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "enum InnerHashEof { {\n#ifdef X }");
      } else if (k == 14) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "\"s_at_zero\";\n");
      } else if (k == 15) {
        CDD_STRCPY(cbuf, sizeof(cbuf), "int unclosed_fn(int x;");
      } else {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_snprintf_checked(
                                     cbuf, sizeof(cbuf),
                                     "typedef int extra_td_%02d_t;\n/*", k));
      }
      ASSERT_EQ(CDD_C_SUCCESS, write_to_file(pbuf, cbuf));
    }

    memset(&ecfg, 0, sizeof(ecfg));
    ecfg.recursive_includes = 1;
    ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_ofc_out/cov100_dir/bad_pp.txx",
                                           "#if defined(+)\n#endif\n"));
    ASSERT_NEQ(CDD_C_SUCCESS, cdd_ffi_ir_extract_exports(
                                  "test_ofc_out/cov100_dir/bad_pp.txx",
                                  "#if defined(+)\n#endif\n", &ecfg, &eir));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_ir_extract_exports("test_ofc_out/cov100_dir/main_hdr.h",
                                         hdr_buf, &ecfg, &eir));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
    C_CDD_FREE(eir);
    eir = NULL;

    /* Also extract sub_hdr.hpp directly with recursive_includes=1 */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_ffi_ir_extract_exports(
                  "test_ofc_out/cov100_dir/sub_hdr.hpp",
                  "/* C_ABSTRACT_HTTP_ENABLE_WEBSOCKETS */\n"
                  "C_ABSTRACT_HTTP_API int http_loop_run(void);\n/*",
                  &ecfg, &eir));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
    C_CDD_FREE(eir);
    eir = NULL;

    /* Directory extraction + invalid arg + OOM/step/IO sweeps */
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_ffi_ir_extract_dir_exports(NULL, &ecfg, &eir));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_extract_dir_exports(
                                 "test_ofc_out/cov100_dir", &ecfg, &eir));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
    C_CDD_FREE(eir);
    eir = NULL;

    /* Also extract c_abstract_http.h filename trigger + OOM sweep */
    {
      static const char *const k_compact_c_1 =
          "#define CM_INT 7\n"
          "/** @brief Opq doc. */\n"
          "struct CmpOpq;\n"
          "/** @brief Td doc. */\n"
          "typedef int cmp_td_t;\n"
          "/** @brief Fp doc. */\n"
          "typedef int (*cmp_fp_t)(int x);\n"
          "/** @brief Fp2. */typedef int (*cmp_fp2_t)(int x);\n"
          "typedef enum CmpTag { CMP_OK = 0, CMP_E = EPERM } cmp_alias_t;\n";
      static const char *const k_compact_c_2 =
          "typedef enum CmpTag { CMP_OK = 0, CMP_E = EPERM } cmp_alias_t;\n"
          "typedef enum { CMP_ANON_0 = 0 } cmp_anon_t;\n"
          "enum CmpOnlyTag { COT_0 = 0 };\n"
          "struct CmpPod { /** @brief f */ int a : 2; int (*cb)(int); };\n"
          "/** @brief Fn doc. @param[out] out_x Out. */\n"
          "OCAML_ORM_EXPORT CmpOnlyTag cmp_proto_fn(\n"
          "    int *out_x, size_t sz_p, CmpOnlyTag ce, cmp_td_t ct,\n"
          "    int (*inline_cb)(int), int (*)(void), int (*bad_cb), ...);\n";
      char compact_c_buf[1024];
      cdd_generate_bindings_config_t nonrec_cfg;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_ffi_snprintf_checked(compact_c_buf, sizeof(compact_c_buf),
                                         "%s%s", k_compact_c_1, k_compact_c_2));
      ASSERT_EQ(CDD_C_SUCCESS,
                write_to_file("test_ofc_out/cov100_dir/c_abstract_http.h",
                              compact_c_buf));
      memset(&nonrec_cfg, 0, sizeof(nonrec_cfg));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_ffi_ir_extract_exports("test_ofc_out/cov100_dir/shared_a.h",
                                           "int x;\n", NULL, &eir));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
      C_CDD_FREE(eir);
      eir = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_ffi_ir_extract_exports("test_ofc_out/cov100_dir/shared_a.h",
                                           "int x;\n", &nonrec_cfg, &eir));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
      C_CDD_FREE(eir);
      eir = NULL;
      for (k = 1; k <= 80; k++) {
        int rem;
        g_cdd_alloc_fail = k;
        rc = cdd_ffi_ir_extract_exports(
            "test_ofc_out/cov100_dir/c_abstract_http.h", compact_c_buf, &ecfg,
            &eir);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        if (rc == CDD_C_SUCCESS) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
          C_CDD_FREE(eir);
          eir = NULL;
          if (rem > 0)
            break;
        }
      }
      for (k = 1; k <= 40; k++) {
        int rem;
        g_cdd_strdup_fail = k;
        rc = cdd_ffi_ir_extract_exports(
            "test_ofc_out/cov100_dir/c_abstract_http.h", compact_c_buf, &ecfg,
            &eir);
        rem = g_cdd_strdup_fail;
        g_cdd_strdup_fail = 0;
        if (rc == CDD_C_SUCCESS) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
          C_CDD_FREE(eir);
          eir = NULL;
          if (rem > 0)
            break;
        }
      }
      for (k = 1; k <= 200; k++) {
        int rem;
        g_ffi_extractor_alloc_fail = k;
        rc = cdd_ffi_ir_extract_exports(
            "test_ofc_out/cov100_dir/c_abstract_http.h", compact_c_buf, &ecfg,
            &eir);
        rem = g_ffi_extractor_alloc_fail;
        g_ffi_extractor_alloc_fail = 0;
        if (rc == CDD_C_SUCCESS) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
          C_CDD_FREE(eir);
          eir = NULL;
          if (rem > 0)
            break;
        }
      }
    }

    /* Fast focused OOM, strdup, step-fail, unnamed-IR, and extractor_fail=6 */
    {
      static const char *const k_inh_cpp =
          "struct CmpB1 {\n  int b1;\n};\n"
          "struct CmpChild : public CmpB1 {\n  int c1;\n};\n";
      static const char *const k_step_c_1 =
          "#define UNCLOSE_CMT */\n"
          "struct AfterUnclosedCmt;\n"
          "#define ST_MAC 9\n"
          "typedef int st_td_t;\n"
          "/** @brief fp */typedef int (*st_fp_t)(int);\n"
          "typedef enum StTag { STO_0 = 1 + 2 } st_alias_t;\n"
          "enum StNoVarEnum { SNV_0 = 1, SNV_1 = 2 };\n"
          "enum\tNewOnlyTag { NOT_0 = 1, NOT_1 = 2 };\n";
      static const char *const k_step_c_2 =
          "struct RichS { #define RS_M\n; : 3  ; [2]; int ]; int [2]; "
          "int (*)(int); int (*bad_fp); /** @brief f */ int ok_f;};"
          "struct AllBadS { int; };\n"
          "/** @brief d @param[in] a A */\n"
          "OCAML_ORM_EXPORT st_td_t st_fn(st_td_t a, UnknownRef u, "
          "int (*)(void), int (*cb)(int));\n";
      static const char *const k_pure_macro_e =
          "OCAML_ORM_EXPORT enum PureMacroE { PME_0 = \"str_lit\" };\n";
      static const char *const k_pure_fn = "OCAML_ORM_EXPORT int f(void);\n";
      static const char *const k_tiny_step_c =
          "typedef int st_td_t;\n"
          "enum\tPureStepE { PSE_0 = 1 };\n"
          "/** @brief d @param[in] a A */\n"
          "OCAML_ORM_EXPORT int st_fn(\n"
          "    int a, int (*cb)(int));\n";
      char k_step_c[896];
      char struct_edges_buf[800];
      int step_used;
      char *big_hdr_stmt = (char *)calloc(1, 3300);
      cdd_ffi_ir_t null_nm_ir;
      cdd_ffi_field_t null_ref_fld;
      cdd_generate_bindings_config_t fast_cfg;
      ASSERT(big_hdr_stmt != NULL);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_ffi_snprintf_checked(k_step_c, sizeof(k_step_c), "%s%s",
                                         k_step_c_1, k_step_c_2));
      memset(&fast_cfg, 0, sizeof(fast_cfg));
      memset(big_hdr_stmt, ' ', 3250);
      memcpy(big_hdr_stmt, "int ", 4);
      memset(big_hdr_stmt + 4, 'x', 1035);
      memcpy(big_hdr_stmt + 1039, ";\n", 2);
      memcpy(big_hdr_stmt + 1042, "enum ", 5);
      memcpy(big_hdr_stmt + 3120, "{ X0 = 0 };\n", 13);
      ASSERT_EQ(
          CDD_C_SUCCESS,
          write_to_file("test_ofc_out/cov100_dir/big_stmt.h", big_hdr_stmt));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_ffi_ir_extract_exports("test_ofc_out/cov100_dir/big_stmt.h",
                                           big_hdr_stmt, &fast_cfg, &eir));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
      C_CDD_FREE(eir);
      eir = NULL;
      free(big_hdr_stmt);

      ASSERT_EQ(CDD_C_SUCCESS,
                write_to_file("test_ofc_out/cov100_dir/inh.hpp", k_inh_cpp));
      ASSERT_EQ(CDD_C_SUCCESS,
                write_to_file("test_ofc_out/cov100_dir/step_c.h", k_step_c));
      ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_ofc_out/cov100_dir/pure_e.h",
                                             k_pure_macro_e));
      ASSERT_EQ(CDD_C_SUCCESS,
                write_to_file("test_ofc_out/cov100_dir/fail6.h", k_pure_fn));
      ASSERT_EQ(
          CDD_C_SUCCESS,
          write_to_file("test_ofc_out/cov100_dir/tiny_step.h", k_tiny_step_c));
      CDD_STRCPY(struct_edges_buf, sizeof(struct_edges_buf),
                 "struct StarDocS {\n  int ok;\n#define SD_M *a\n  int x;\n};\n"
                 "struct HashSemiS {\n  int ok;\n  #define HS_NO_NL ;\n};\n"
                 "struct LongMemS {\n  int ok;\n  int ");
      memset(struct_edges_buf + strlen(struct_edges_buf), 'm', 515);
      struct_edges_buf[strlen("struct StarDocS {\n  int ok;\n#define SD_M *a\n"
                              "  int x;\n};\n"
                              "struct HashSemiS {\n  int ok;\n  #define "
                              "HS_NO_NL ;\n};\n"
                              "struct LongMemS {\n  int ok;\n  int ") +
                       515] = '\0';
      CDD_STRCAT(struct_edges_buf, sizeof(struct_edges_buf), ";\n};\n");
      ASSERT_EQ(CDD_C_SUCCESS,
                write_to_file("test_ofc_out/cov100_dir/struct_edges.h",
                              struct_edges_buf));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_extract_exports(
                                   "test_ofc_out/cov100_dir/struct_edges.h",
                                   struct_edges_buf, &fast_cfg, &eir));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
      C_CDD_FREE(eir);
      eir = NULL;
      memset(&null_nm_ir, 0, sizeof(null_nm_ir));
      memset(&null_ref_fld, 0, sizeof(null_ref_fld));
      null_ref_fld.type.kind = CDD_FFI_KIND_STRUCT_REF;
      null_ref_fld.type.ref_name = NULL;
      null_nm_ir.nodes_count = 7;
      null_nm_ir.nodes_capacity = 24;
      null_nm_ir.nodes =
          (cdd_ffi_ir_node_t *)calloc(24, sizeof(cdd_ffi_ir_node_t));
      ASSERT(null_nm_ir.nodes != NULL);
      null_nm_ir.nodes[0].kind = CDD_FFI_NODE_ENUM;
      null_nm_ir.nodes[1].kind = CDD_FFI_NODE_MACRO;
      null_nm_ir.nodes[2].kind = CDD_FFI_NODE_FUNCTION;
      null_nm_ir.nodes[2].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
      null_nm_ir.nodes[2].return_or_base_type.ref_name = NULL;
      null_nm_ir.nodes[2].fields =
          (cdd_ffi_field_t *)calloc(2, sizeof(cdd_ffi_field_t));
      ASSERT(null_nm_ir.nodes[2].fields != NULL);
      null_nm_ir.nodes[2].fields[0] = null_ref_fld;
      null_nm_ir.nodes[2].fields[1].type.kind = CDD_FFI_KIND_STRUCT_REF;
      null_nm_ir.nodes[2].fields[1].type.ref_name = C_CDD_RAW_STRDUP("st_td_t");
      null_nm_ir.nodes[2].fields_count = 2;
      null_nm_ir.nodes[3].kind = CDD_FFI_NODE_STRUCT;
      null_nm_ir.nodes[4].kind = CDD_FFI_NODE_ENUM;
      null_nm_ir.nodes[4].name = C_CDD_RAW_STRDUP("StNoVarEnum");
      null_nm_ir.nodes[5].kind = CDD_FFI_NODE_STRUCT;
      null_nm_ir.nodes[5].name = C_CDD_RAW_STRDUP("RichS");
      null_nm_ir.nodes[5].fields =
          (cdd_ffi_field_t *)calloc(1, sizeof(cdd_ffi_field_t));
      null_nm_ir.nodes[5].fields_count = 1;
      null_nm_ir.nodes[6].kind = CDD_FFI_NODE_STRUCT;
      null_nm_ir.nodes[6].name = C_CDD_RAW_STRDUP("AllBadS");
      null_nm_ir.nodes[6].fields =
          (cdd_ffi_field_t *)calloc(1, sizeof(cdd_ffi_field_t));
      null_nm_ir.nodes[6].fields_count = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_ffi_extract_single_file_exports_test(
                    &null_nm_ir, "test_ofc_out/cov100_dir/step_c.h", k_step_c,
                    &fast_cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(&null_nm_ir));

      g_cdd_ffi_extractor_fail = 6;
      rc = cdd_ffi_ir_extract_exports("test_ofc_out/cov100_dir/fail6.h",
                                      k_pure_fn, &fast_cfg, &eir);
      g_cdd_ffi_extractor_fail = 0;
      ASSERT_NEQ(CDD_C_SUCCESS, rc);

      for (k = 1; k <= 120; k++) {
        int rem;
        g_ffi_extractor_alloc_fail = k;
        rc = cdd_ffi_ir_extract_exports("test_ofc_out/cov100_dir/inh.hpp",
                                        k_inh_cpp, &fast_cfg, &eir);
        rem = g_ffi_extractor_alloc_fail;
        g_ffi_extractor_alloc_fail = 0;
        if (rc == CDD_C_SUCCESS) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
          C_CDD_FREE(eir);
          eir = NULL;
          if (rem > 0)
            break;
        }
      }
      for (k = 1; k <= 180; k++) {
        int rem;
        g_ffi_extractor_alloc_fail = k;
        rc = cdd_ffi_ir_extract_exports("test_ofc_out/cov100_dir/step_c.h",
                                        k_step_c, &fast_cfg, &eir);
        rem = g_ffi_extractor_alloc_fail;
        g_ffi_extractor_alloc_fail = 0;
        if (rc == CDD_C_SUCCESS) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
          C_CDD_FREE(eir);
          eir = NULL;
          if (rem > 0)
            break;
        }
      }
      for (k = 1; k <= 250; k++) {
        int rem;
        g_cdd_alloc_fail = k;
        rc = cdd_ffi_ir_extract_exports("test_ofc_out/cov100_dir/pure_e.h",
                                        k_pure_macro_e, &fast_cfg, &eir);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        if (rc == CDD_C_SUCCESS) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
          C_CDD_FREE(eir);
          eir = NULL;
          if (rem > 0)
            break;
        }
      }
      for (k = 1; k <= 80; k++) {
        int rem;
        g_cdd_strdup_fail = k;
        rc = cdd_ffi_ir_extract_exports("test_ofc_out/cov100_dir/pure_e.h",
                                        k_pure_macro_e, &fast_cfg, &eir);
        rem = g_cdd_strdup_fail;
        g_cdd_strdup_fail = 0;
        if (rc == CDD_C_SUCCESS) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
          C_CDD_FREE(eir);
          eir = NULL;
          if (rem > 0)
            break;
        }
      }
      g_cdd_step_fail = 100000;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_extract_exports(
                                   "test_ofc_out/cov100_dir/tiny_step.h",
                                   k_tiny_step_c, &fast_cfg, &eir));
      step_used = 100000 - g_cdd_step_fail;
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
      C_CDD_FREE(eir);
      eir = NULL;
      for (k = (step_used > 80 ? step_used - 80 : 1); k <= step_used + 2; k++) {
        g_cdd_step_fail = k;
        rc = cdd_ffi_ir_extract_exports("test_ofc_out/cov100_dir/tiny_step.h",
                                        k_tiny_step_c, &fast_cfg, &eir);
        g_cdd_step_fail = 0;
        if (rc == CDD_C_SUCCESS) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
          C_CDD_FREE(eir);
          eir = NULL;
        }
      }
    }

    ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/empty_hdr_dir"));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_extract_dir_exports(
                                 "test_ofc_out/empty_hdr_dir", &ecfg, &eir));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
    C_CDD_FREE(eir);
    eir = NULL;

    ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/tmpl_dir"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_ofc_out/tmpl_dir/t.hpp",
                            "template <typename T> struct DirBox { T v; };\n"
                            "struct DirUse { DirBox<int> b; };\n"));
    for (k = 1; k <= 200; k++) {
      int rem;
      g_ffi_extractor_alloc_fail = k;
      rc = cdd_ffi_ir_extract_dir_exports("test_ofc_out/tmpl_dir", &ecfg, &eir);
      rem = g_ffi_extractor_alloc_fail;
      g_ffi_extractor_alloc_fail = 0;
      if (rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
        C_CDD_FREE(eir);
        eir = NULL;
        if (rem > 0)
          break;
      }
    }
    for (k = 1; k <= 60; k++) {
      int rem;
      g_cdd_alloc_fail = k;
      rc = cdd_ffi_ir_extract_dir_exports("test_ofc_out/tmpl_dir", &ecfg, &eir);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      if (rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
        C_CDD_FREE(eir);
        eir = NULL;
        if (rem > 0)
          break;
      }
    }
    for (k = 1; k <= 40; k++) {
      int rem;
      g_cdd_strdup_fail = k;
      rc = cdd_ffi_ir_extract_dir_exports("test_ofc_out/tmpl_dir", &ecfg, &eir);
      rem = g_cdd_strdup_fail;
      g_cdd_strdup_fail = 0;
      if (rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
        C_CDD_FREE(eir);
        eir = NULL;
        if (rem > 0)
          break;
      }
    }

    for (k = 1; k <= 25; k++) {
      g_cdd_alloc_fail = k;
      rc = cdd_ffi_ir_extract_dir_exports("test_ofc_out/cov100_dir", &ecfg,
                                          &eir);
      g_cdd_alloc_fail = 0;
      if (rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
        C_CDD_FREE(eir);
        eir = NULL;
        break;
      }
    }
    for (k = 1; k <= 20; k++) {
      g_cdd_strdup_fail = k;
      rc = cdd_ffi_ir_extract_dir_exports("test_ofc_out/cov100_dir", &ecfg,
                                          &eir);
      g_cdd_strdup_fail = 0;
      if (rc == CDD_C_SUCCESS) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(eir));
        C_CDD_FREE(eir);
        eir = NULL;
        break;
      }
    }
    ASSERT_NEQ(CDD_C_SUCCESS, cdd_ffi_ir_extract_dir_exports(
                                  "test_ofc_out/no_such_dir_xyz", &ecfg, &eir));
    g_fail_io_after = 98;
    rc = cdd_ffi_ir_extract_dir_exports("test_ofc_out/cov100_dir", &ecfg, &eir);
    g_fail_io_after = -1;
    ASSERT_NEQ(CDD_C_SUCCESS, rc);

    free(hdr_buf);
  }

  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_FFI_BATCH2_EDGES_H */
