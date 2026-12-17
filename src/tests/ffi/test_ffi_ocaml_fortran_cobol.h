/**
 * @file test_ffi_ocaml_fortran_cobol.h
 * @brief Comprehensive unit, branch, OOM, I/O fault-injection, DSL E2E, and
 * compiler smoke tests for FFI ABI layout, comment translation, OCaml, Fortran,
 * and COBOL emitters.
 */
#ifndef TEST_FFI_OCAML_FORTRAN_COBOL_H
/** @brief Header guard for test_ffi_ocaml_fortran_cobol.h */
#define TEST_FFI_OCAML_FORTRAN_COBOL_H

/* clang-format off */
#include "c_cdd/memory.h"
#include "c_cdd/no_discard.h"
#include "c_cdd/safe_crt.h"
#include "cdd_api.h"
#include "cdd_c_error.h"
#include "dsl/cdd_dsl_parser.h"
#include "dsl/cdd_dsl_tokenizer.h"
#include "dsl/cdd_ffi_emit_dsl.h"
#include "ffi/cdd_ffi_ir.h"
#include "functions/ffi/cdd_ffi_emit_cobol.h"
#include "functions/ffi/cdd_ffi_emit_common.h"
#include "functions/ffi/cdd_ffi_emit_fortran.h"
#include "functions/ffi/cdd_ffi_emit_ocaml.h"
#include "functions/ffi/cdd_ffi_ir_extractor.h"
#include "functions/parse/fs.h"
#include <greatest.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_MSC_VER)
#include <io.h>
#else
#include <unistd.h>
#endif
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/** @brief Test fault injection selector for FFI IR extractor internals. */
extern C_CDD_EXPORT int g_cdd_ffi_extractor_fail;

/**
 * @brief Reads an entire generated artifact file into a newly `malloc`'d NUL
 * string for test assertions.
 *
 * @param[in] path Path to generated file.
 * @param[out] out_text Receives `malloc`'d file text (caller `free`s).
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_IO on failure.
 */
static NO_DISCARD cdd_c_error_t ofc_read_text_file(const char *path,
                                                   char **out_text) {
  FILE *fp = NULL;
  long fsz;
  size_t nread;
  char *buf;

  if (!path || !out_text)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_text = NULL;

#if defined(_MSC_VER)
  if (fopen_s(&fp, path, "r") != 0)
    fp = NULL;
#else
  fp = fopen(path, "r");
#endif
  if (!fp)
    return CDD_C_ERROR_IO;

  if (fseek(fp, 0, SEEK_END) != 0) {
    fclose(fp);
    return CDD_C_ERROR_IO;
  }
  fsz = ftell(fp);
  if (fsz < 0) {
    fclose(fp);
    return CDD_C_ERROR_IO;
  }
  if (fseek(fp, 0, SEEK_SET) != 0) {
    fclose(fp);
    return CDD_C_ERROR_IO;
  }

  buf = (char *)malloc((size_t)fsz + 1u);
  if (!buf) {
    fclose(fp);
    return CDD_C_ERROR_MEMORY;
  }
  nread = fread(buf, 1, (size_t)fsz, fp);
  buf[nread] = '\0';
  fclose(fp);
  *out_text = buf;
  return CDD_C_SUCCESS;
}

/**
 * @brief Tests `cdd_ffi_abi_profile_init` and `cdd_ffi_ir_compute_layout`
 * across LP64, LLP64, ILP32, padding, packed structs, bitfields, nested
 * structs, arrays, unions, cycles, unknown refs, overflows, and OOM.
 *
 * @return Greatest test result.
 */
TEST test_ffi_abi_layout_calculator(void) {
  cdd_ffi_abi_profile_t lp64;
  cdd_ffi_abi_profile_t llp64;
  cdd_ffi_abi_profile_t ilp32;
  cdd_ffi_abi_profile_t host_p;
  cdd_ffi_abi_profile_t bad_p;
  cdd_ffi_ir_t ir;
  cdd_ffi_ir_node_t nodes[8];
  cdd_ffi_field_t pad_fields[3];
  cdd_ffi_field_t bf_fields[3];
  cdd_ffi_field_t abi_fields[8];
  cdd_ffi_field_t u_fields[2];
  cdd_ffi_field_t fn_fields[1];
  cdd_c_error_t rc;

  /* 1. Profile initialization and NULL/invalid checks */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_abi_profile_init(CDD_FFI_ABI_LP64, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_abi_profile_init((cdd_ffi_abi_kind_t)99, &lp64));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_abi_profile_init(CDD_FFI_ABI_HOST, &host_p));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_abi_profile_init(CDD_FFI_ABI_LP64, &lp64));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_abi_profile_init(CDD_FFI_ABI_LLP64, &llp64));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_abi_profile_init(CDD_FFI_ABI_ILP32, &ilp32));
  ASSERT_EQ(8u, lp64.pointer_size);
  ASSERT_EQ(8u, lp64.long_size);
  ASSERT_EQ(8u, llp64.pointer_size);
  ASSERT_EQ(4u, llp64.long_size);
  ASSERT_EQ(4u, ilp32.pointer_size);
  ASSERT_EQ(4u, ilp32.int64_align);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_ir_compute_layout(NULL, NULL));

  memset(&ir, 0, sizeof(ir));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_compute_layout(&ir, NULL));

  memset(&bad_p, 0, sizeof(bad_p));
  bad_p.kind = CDD_FFI_ABI_LP64;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_compute_layout(&ir, &bad_p));
  bad_p.pointer_size = 8;
  bad_p.pointer_align = 0;
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_ir_compute_layout(&ir, &bad_p));

  /* 2. Struct padding (`char` + `int32_t` + `char` -> 12 bytes) & packed (6) */
  memset(nodes, 0, sizeof(nodes));
  memset(pad_fields, 0, sizeof(pad_fields));
  memset(bf_fields, 0, sizeof(bf_fields));
  memset(abi_fields, 0, sizeof(abi_fields));
  memset(u_fields, 0, sizeof(u_fields));
  memset(fn_fields, 0, sizeof(fn_fields));

  pad_fields[0].name = cdd_test_mut_str("a");
  pad_fields[0].type.kind = CDD_FFI_KIND_INT8;
  pad_fields[1].name = cdd_test_mut_str("b");
  pad_fields[1].type.kind = CDD_FFI_KIND_INT32;
  pad_fields[2].name = cdd_test_mut_str("c");
  pad_fields[2].type.kind = CDD_FFI_KIND_INT8;

  nodes[0].kind = CDD_FFI_NODE_STRUCT;
  nodes[0].name = cdd_test_mut_str("PaddedStruct");
  nodes[0].fields = pad_fields;
  nodes[0].fields_count = 3;

  /* Node 1: Opaque empty struct */
  nodes[1].kind = CDD_FFI_NODE_STRUCT;
  nodes[1].name = cdd_test_mut_str("EmptyStruct");
  nodes[1].fields_count = 0;

  /* Node 2: Enum */
  nodes[2].kind = CDD_FFI_NODE_ENUM;
  nodes[2].name = cdd_test_mut_str("ColorEnum");

  /* Node 3: Typedef to int64 */
  nodes[3].kind = CDD_FFI_NODE_TYPEDEF;
  nodes[3].name = cdd_test_mut_str("MyI64");
  nodes[3].return_or_base_type.kind = CDD_FFI_KIND_INT64;

  /* Node 4: Union (`char[5]` + `int32_t` -> size 8, align 4) */
  u_fields[0].name = cdd_test_mut_str("raw5");
  u_fields[0].type.kind = CDD_FFI_KIND_UINT8;
  u_fields[0].type.array_size = 5;
  u_fields[1].name = cdd_test_mut_str("i32v");
  u_fields[1].type.kind = CDD_FFI_KIND_INT32;
  nodes[4].kind = CDD_FFI_NODE_UNION;
  nodes[4].name = cdd_test_mut_str("TestUnion");
  nodes[4].fields = u_fields;
  nodes[4].fields_count = 2;

  /* Node 5: Bitfield struct (3 + 5 bits share 4-byte int, 30 bits new int) */
  bf_fields[0].name = cdd_test_mut_str("b1");
  bf_fields[0].type.kind = CDD_FFI_KIND_UINT32;
  bf_fields[0].bitfield_width = 3;
  bf_fields[1].name = cdd_test_mut_str("b2");
  bf_fields[1].type.kind = CDD_FFI_KIND_UINT32;
  bf_fields[1].bitfield_width = 5;
  bf_fields[2].name = cdd_test_mut_str("b3");
  bf_fields[2].type.kind = CDD_FFI_KIND_UINT32;
  bf_fields[2].bitfield_width = 30;
  nodes[5].kind = CDD_FFI_NODE_STRUCT;
  nodes[5].name = cdd_test_mut_str("BitStruct");
  nodes[5].fields = bf_fields;
  nodes[5].fields_count = 3;

  /* Node 6: Composite ABI struct (`long`, `void *`, `PaddedStruct`, builtin
   * typedefs, `MyI64`, `ColorEnum`, `double`) */
  abi_fields[0].name = cdd_test_mut_str("f_long");
  abi_fields[0].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
  abi_fields[0].type.ref_name = cdd_test_mut_str("long");
  abi_fields[1].name = cdd_test_mut_str("f_ptr");
  abi_fields[1].type.kind = CDD_FFI_KIND_OPAQUE_PTR;
  abi_fields[2].name = cdd_test_mut_str("f_nested");
  abi_fields[2].type.kind = CDD_FFI_KIND_STRUCT_REF;
  abi_fields[2].type.ref_name = cdd_test_mut_str("PaddedStruct");
  abi_fields[3].name = cdd_test_mut_str("f_sz");
  abi_fields[3].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
  abi_fields[3].type.ref_name = cdd_test_mut_str("size_t");
  abi_fields[4].name = cdd_test_mut_str("f_my64");
  abi_fields[4].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
  abi_fields[4].type.ref_name = cdd_test_mut_str("MyI64");
  abi_fields[5].name = cdd_test_mut_str("f_enum");
  abi_fields[5].type.kind = CDD_FFI_KIND_ENUM_REF;
  abi_fields[5].type.ref_name = cdd_test_mut_str("ColorEnum");
  abi_fields[6].name = cdd_test_mut_str("f_u16");
  abi_fields[6].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
  abi_fields[6].type.ref_name = cdd_test_mut_str("uint16_t");
  abi_fields[7].name = cdd_test_mut_str("f_dbl");
  abi_fields[7].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
  abi_fields[7].type.ref_name = cdd_test_mut_str("double");
  nodes[6].kind = CDD_FFI_NODE_STRUCT;
  nodes[6].name = cdd_test_mut_str("AbiComposite");
  nodes[6].fields = abi_fields;
  nodes[6].fields_count = 8;

  /* Node 7: Function + Macro exercise */
  fn_fields[0].name = cdd_test_mut_str("p0");
  fn_fields[0].type.kind = CDD_FFI_KIND_FLOAT32;
  nodes[7].kind = CDD_FFI_NODE_FUNCTION;
  nodes[7].name = cdd_test_mut_str("my_fn");
  nodes[7].return_or_base_type.kind = CDD_FFI_KIND_VOID;
  nodes[7].fields = fn_fields;
  nodes[7].fields_count = 1;

  ir.nodes = nodes;
  ir.nodes_count = 8;

  /* OOM on state allocation */
  g_cdd_alloc_fail = 1;
  rc = cdd_ffi_ir_compute_layout(&ir, &lp64);
  g_cdd_alloc_fail = 0;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);

  rc = cdd_ffi_ir_compute_layout(&ir, &lp64);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0u, pad_fields[0].offset_bytes);
  ASSERT_EQ(3u, pad_fields[1].pad_before_bytes);
  ASSERT_EQ(4u, pad_fields[1].offset_bytes);
  ASSERT_EQ(8u, pad_fields[2].offset_bytes);
  ASSERT_EQ(3u, nodes[0].trailing_pad_bytes);
  ASSERT_EQ(12u, nodes[0].size_bytes);
  ASSERT_EQ(4u, nodes[0].align_bytes);
  ASSERT_EQ(0u, nodes[1].size_bytes);
  ASSERT_EQ(8u, nodes[4].size_bytes);
  ASSERT_EQ(4u, nodes[4].align_bytes);
  ASSERT_EQ(3u, u_fields[0].union_tail_pad_bytes);
  ASSERT_EQ(4u, u_fields[1].union_tail_pad_bytes);
  ASSERT_EQ(8u, nodes[5].size_bytes);
  ASSERT_EQ(0u, bf_fields[1].size_bytes);
  ASSERT_EQ(0u, abi_fields[1].pad_before_bytes); /* LP64: 8-byte long + ptr */

  /* LLP64: 4-byte long followed by 8-byte pointer -> 4 bytes pad_before! */
  rc = cdd_ffi_ir_compute_layout(&ir, &llp64);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(4u, abi_fields[0].size_bytes);
  ASSERT_EQ(4u, abi_fields[1].pad_before_bytes);

  /* ILP32: 4-byte long followed by 4-byte pointer -> 0 bytes pad_before! */
  rc = cdd_ffi_ir_compute_layout(&ir, &ilp32);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(4u, abi_fields[0].size_bytes);
  ASSERT_EQ(4u, abi_fields[1].size_bytes);
  ASSERT_EQ(0u, abi_fields[1].pad_before_bytes);

  /* Packed struct (`size_bytes == 6`, `align_bytes == 1`) */
  nodes[0].is_packed = 1;
  rc = cdd_ffi_ir_compute_layout(&ir, &lp64);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(0u, pad_fields[1].pad_before_bytes);
  ASSERT_EQ(0u, nodes[0].trailing_pad_bytes);
  ASSERT_EQ(6u, nodes[0].size_bytes);
  ASSERT_EQ(1u, nodes[0].align_bytes);
  nodes[0].is_packed = 0;

  /* Error branches: unknown STRUCT_REF, unknown TYPEDEF_REF, unknown ENUM_REF,
   * NULL ref_name, cycle, and array size overflow */
  abi_fields[2].type.ref_name = cdd_test_mut_str("MissingStruct");
  ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_ffi_ir_compute_layout(&ir, &lp64));
  abi_fields[2].type.ref_name = NULL;
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_ir_compute_layout(&ir, &lp64));
  abi_fields[2].type.ref_name = cdd_test_mut_str("PaddedStruct");

  abi_fields[4].type.ref_name = cdd_test_mut_str("MissingTypedef");
  ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_ffi_ir_compute_layout(&ir, &lp64));
  abi_fields[4].type.ref_name = NULL;
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_ir_compute_layout(&ir, &lp64));
  abi_fields[4].type.ref_name = cdd_test_mut_str("MyI64");

  abi_fields[5].type.ref_name = cdd_test_mut_str("MissingEnum");
  ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_ffi_ir_compute_layout(&ir, &lp64));
  abi_fields[5].type.ref_name = NULL;
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_ir_compute_layout(&ir, &lp64));
  abi_fields[5].type.ref_name = cdd_test_mut_str("ColorEnum");

  /* By-value cycle: PaddedStruct.fields[0] -> AbiComposite -> PaddedStruct */
  pad_fields[0].type.kind = CDD_FFI_KIND_STRUCT_REF;
  pad_fields[0].type.ref_name = cdd_test_mut_str("AbiComposite");
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_ir_compute_layout(&ir, &lp64));

  /* Invalid kind */
  pad_fields[0].type.kind = (cdd_ffi_primitive_kind_t)999;
  pad_fields[0].type.ref_name = NULL;
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_ir_compute_layout(&ir, &lp64));

  /* Unknown node kind falls back to zero-sized 1-byte aligned entry */
  pad_fields[0].type.kind = CDD_FFI_KIND_INT8;
  nodes[7].kind = (cdd_ffi_node_kind_t)99;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_compute_layout(&ir, &lp64));
  ASSERT_EQ(0u, nodes[7].size_bytes);
  ASSERT_EQ(1u, nodes[7].align_bytes);

  {
    int sf;
    for (sf = 1; sf <= 35; ++sf) {
      g_cdd_step_fail = sf;
      g_cdd_last_alloc_err = cdd_ffi_ir_compute_layout(&ir, NULL);
      g_cdd_step_fail = 0;
    }
    for (sf = 1; sf <= 35; ++sf) {
      cdd_ffi_ir_t sort_ir;
      cdd_ffi_ir_node_t *snodes =
          (cdd_ffi_ir_node_t *)C_CDD_CALLOC(2, sizeof(cdd_ffi_ir_node_t));
      cdd_ffi_field_t sfield;
      memset(&sort_ir, 0, sizeof(sort_ir));
      memset(&sfield, 0, sizeof(sfield));
      snodes[0].kind = CDD_FFI_NODE_STRUCT;
      snodes[0].name = cdd_test_mut_str("S0");
      sfield.name = cdd_test_mut_str("f");
      sfield.type.kind = CDD_FFI_KIND_STRUCT_REF;
      sfield.type.ref_name = cdd_test_mut_str("S1");
      snodes[0].fields = &sfield;
      snodes[0].fields_count = 1;
      snodes[1].kind = CDD_FFI_NODE_STRUCT;
      snodes[1].name = cdd_test_mut_str("S1");
      sort_ir.nodes = snodes;
      sort_ir.nodes_count = 2;
      g_cdd_step_fail = sf;
      g_cdd_last_alloc_err = cdd_ffi_ir_topological_sort(&sort_ir);
      g_cdd_step_fail = 0;
      C_CDD_FREE(sort_ir.nodes);
    }
  }

  PASS();
}

/**
 * @brief Tests `cdd_ffi_write_*`, `cdd_ffi_close_output_file`,
 * `cdd_ffi_snprintf_checked`, `cdd_ffi_emit_translated_trivia`, and
 * `cdd_ffi_emit_translated_doc` including all NULL, truncation, nesting, word
 * wrapping, and `g_fail_io_after` branches.
 *
 * @return Greatest test result.
 */
TEST test_ffi_common_io_and_comment_translation(void) {
  char buf[16];
  FILE *fp = NULL;
  char *text = NULL;
  cdd_ffi_trivia_t t1;
  cdd_ffi_trivia_t t2;
  cdd_ffi_trivia_t t3;
  cdd_ffi_trivia_t t4;
  cdd_ffi_comment_style_t bad_style;
  cdd_ffi_comment_style_t ocaml_style = {NULL,  "(** ", " *)", "(*",
                                         "( *", "*)",   "* )", 0};
  cdd_ffi_comment_style_t fortran_style = {"! ", NULL, NULL, NULL,
                                           NULL, NULL, NULL, 32};
  cdd_ffi_comment_style_t cobol_style = {"*> ", NULL, NULL, NULL,
                                         NULL,  NULL, NULL, 0};
  int k;
  cdd_c_error_t rc;

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_write_str(NULL, "hi"));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_write_bytes(NULL, "hi", 2));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_close_output_file(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_close_output_file(&fp));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_snprintf_checked(NULL, 10, "%s", "a"));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_snprintf_checked(buf, 0, "%s", "a"));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_snprintf_checked(buf, sizeof(buf), NULL));
  ASSERT_EQ(CDD_C_ERROR_MEMORY,
            cdd_ffi_snprintf_checked(buf, 4, "%s", "hello_world"));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_write_fmt(NULL, "%s", "a"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out"));

  rc = cdd_ffi_open_output_file("test_ofc_out", "io_test.txt", &fp);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_write_str(fp, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_write_bytes(fp, NULL, 3));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_write_bytes(fp, NULL, 0));

  memset(&bad_style, 0, sizeof(bad_style));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_emit_translated_trivia(NULL, NULL, &ocaml_style));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_emit_translated_trivia(fp, NULL, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_emit_translated_trivia(fp, NULL, &bad_style));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_emit_translated_doc(NULL, "doc", "", &ocaml_style));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ffi_emit_translated_doc(fp, "doc", "", &bad_style));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ffi_emit_translated_doc(fp, NULL, NULL, &ocaml_style));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ffi_emit_translated_doc(fp, "", NULL, &ocaml_style));

  memset(&t1, 0, sizeof(t1));
  memset(&t2, 0, sizeof(t2));
  memset(&t3, 0, sizeof(t3));
  memset(&t4, 0, sizeof(t4));
  t1.kind = CDD_FFI_TRIVIA_COMMENT_LINE;
  t1.text = cdd_test_mut_str("/// Single line with (* nested *) markers\n");
  t1.next = &t2;
  t2.kind = CDD_FFI_TRIVIA_WHITESPACE;
  t2.text = cdd_test_mut_str("\n\n");
  t2.next = &t3;
  t3.kind = CDD_FFI_TRIVIA_COMMENT_BLOCK;
  t3.text = cdd_test_mut_str("/**\n * Multi-line (* doc *)\n *\n * End\n */");
  t3.next = &t4;
  t4.kind = CDD_FFI_TRIVIA_CONTINUATION;
  t4.text = cdd_test_mut_str("\\\n");

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ffi_emit_translated_trivia(fp, &t1, &ocaml_style));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ffi_emit_translated_doc(
                fp,
                "/** Wrapped Fortran comment line with words and "
                "supercalifragilisticexpialidocious1234567890 */\n",
                "  ", &fortran_style));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ffi_emit_translated_trivia(fp, &t1, &cobol_style));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_close_output_file(&fp));
  ASSERT(fp == NULL);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_close_output_file(&fp));

  rc = ofc_read_text_file("test_ofc_out/io_test.txt", &text);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(text, "( * nested * )") != NULL);
  ASSERT(strstr(text, "( * doc * )") != NULL);
  ASSERT(strstr(text, "  ! Wrapped Fortran") != NULL);
  ASSERT(strstr(text, "*> Single line") != NULL);
  free(text);

  /* Fault-injection sweep across every write & close point */
  for (k = 1; k <= 35; k++) {
    FILE *f2 = NULL;
    g_fail_io_after = k;
    rc = cdd_ffi_open_output_file("test_ofc_out", "io_fail.txt", &f2);
    if (rc == CDD_C_SUCCESS) {
      rc = cdd_ffi_emit_translated_trivia(f2, &t1, &ocaml_style);
      if (rc == CDD_C_SUCCESS) {
        rc = cdd_ffi_emit_translated_doc(f2, "/** a\n * b */", "  ",
                                         &fortran_style);
      }
      {
        cdd_c_error_t rc_c = cdd_ffi_close_output_file(&f2);
        if (rc == CDD_C_SUCCESS && rc_c != CDD_C_SUCCESS)
          rc = rc_c;
      }
    }
    g_fail_io_after = -1;
  }

  PASS();
}

/**
 * @brief Tests typed function-pointer signature extraction, JSON round-trip,
 * and DSL round-trip (`fn_return_type`, `fn_params`, `fn_is_variadic`).
 *
 * @return Greatest test result.
 */
TEST test_ffi_typed_fnptr_roundtrip(void) {
  const char *hdr_path = "test_ofc_out/fnptr_demo.h";
  const char *hdr_src =
      "typedef int (*event_cb_t)(const char *msg, int code);\n"
      "struct PackedHook {\n"
      "  char tag;\n"
      "  int (*on_tick)(double dt);\n"
      "} __attribute__((packed));\n"
      "void register_hook(int (*cb)(int a, ...)) {}\n";
  cdd_generate_bindings_config_t cfg;
  cdd_ffi_ir_t *ir = NULL;
  cdd_ffi_ir_t *ir_json = NULL;
  cdd_ffi_ir_t *ir_dsl = NULL;
  char *json_str = NULL;
  char *dsl_text = NULL;
  cdd_dsl_token_list_t toks;
  size_t i;
  int saw_typedef_cb = 0;
  int saw_struct_cb = 0;
  int saw_param_cb = 0;
  cdd_c_error_t rc;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file(hdr_path, hdr_src));

  memset(&cfg, 0, sizeof(cfg));
  rc = cdd_ffi_ir_extract_exports(hdr_path, hdr_src, &cfg, &ir);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(ir != NULL);

  for (i = 0; i < ir->nodes_count; i++) {
    cdd_ffi_ir_node_t *n = &ir->nodes[i];
    if (n->kind == CDD_FFI_NODE_TYPEDEF && n->name &&
        strcmp(n->name, "event_cb_t") == 0) {
      ASSERT_EQ(CDD_FFI_KIND_FUNCTION_PTR, n->return_or_base_type.kind);
      ASSERT(n->return_or_base_type.fn_return_type != NULL);
      ASSERT_EQ(2u, n->return_or_base_type.fn_params_count);
      saw_typedef_cb = 1;
    } else if (n->kind == CDD_FFI_NODE_STRUCT && n->name &&
               strcmp(n->name, "PackedHook") == 0) {
      size_t f;
      ASSERT_EQ(1, n->is_packed);
      for (f = 0; f < n->fields_count; f++) {
        if (n->fields[f].name && strcmp(n->fields[f].name, "on_tick") == 0) {
          ASSERT_EQ(CDD_FFI_KIND_FUNCTION_PTR, n->fields[f].type.kind);
          ASSERT(n->fields[f].type.fn_return_type != NULL);
          ASSERT_EQ(1u, n->fields[f].type.fn_params_count);
          saw_struct_cb = 1;
        }
      }
    } else if (n->kind == CDD_FFI_NODE_FUNCTION && n->name &&
               strcmp(n->name, "register_hook") == 0 && n->fields_count == 1) {
      ASSERT_EQ(CDD_FFI_KIND_FUNCTION_PTR, n->fields[0].type.kind);
      ASSERT_EQ(1, n->fields[0].type.fn_is_variadic);
      ASSERT_EQ(1u, n->fields[0].type.fn_params_count);
      saw_param_cb = 1;
    }
  }
  ASSERT_EQ(1, saw_typedef_cb);
  ASSERT_EQ(1, saw_struct_cb);
  ASSERT_EQ(1, saw_param_cb);

  /* JSON roundtrip */
  rc = cdd_ffi_ir_to_json(ir, &json_str);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(json_str, "\"fn_return_type\"") != NULL);
  ASSERT(strstr(json_str, "\"fn_params\"") != NULL);
  ASSERT(strstr(json_str, "\"fn_is_variadic\"") != NULL);

  rc = cdd_ffi_ir_from_json(json_str, &ir_json);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  free(json_str);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(ir_json));
  C_CDD_FREE(ir_json);

  /* DSL roundtrip */
  cfg.output_dir = "test_ofc_out";
  rc = cdd_ffi_emit_dsl(ir, &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = ofc_read_text_file("test_out_dsl.dsl", &dsl_text);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(dsl_text, "func(") != NULL);
  ASSERT(strstr(dsl_text, "va_list") != NULL);

  rc = cdd_dsl_tokenize(dsl_text, &toks);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_dsl_parse(&toks, &ir_dsl);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_dsl_token_list_free(&toks));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(ir_dsl));
  C_CDD_FREE(ir_dsl);
  free(dsl_text);
  remove("test_out_dsl.dsl");

  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_ir_free(ir));
  C_CDD_FREE(ir);
  PASS();
}

/**
 * @brief Comprehensive unit, syntax, wrapper, OOM, and `g_fail_io_after` tests
 * for the OCaml emitter (`cdd_ffi_emit_ocaml`).
 *
 * @return Greatest test result.
 */
TEST test_ffi_ocaml_comprehensive(void) {
  char id_buf[64];
  cdd_ffi_ir_t ir;
  cdd_ffi_ir_node_t nodes[12];
  cdd_ffi_enum_variant_t evars[4];
  cdd_ffi_number_t c23_num;
  cdd_ffi_field_t s_fields[4];
  cdd_ffi_field_t u_fields[2];
  cdd_ffi_field_t cb_params[1];
  cdd_ffi_type_t cb_ret;
  cdd_ffi_field_t fn_out_fields[3];
  cdd_ffi_field_t fn_err_fields[2];
  cdd_generate_bindings_config_t cfg;
  char *ml_txt = NULL;
  char *mli_txt = NULL;
  char *dune_txt = NULL;
  char *stub_txt = NULL;
  char *test_txt = NULL;
  int k;
  cdd_c_error_t rc;

  /* Identifier & keyword sanitizers */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ocaml_sanitize_lid("a", NULL, 10));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ocaml_sanitize_lid("a", id_buf, 2));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ocaml_sanitize_uid("a", NULL, 10));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_ocaml_sanitize_uid("a", id_buf, 2));

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ocaml_sanitize_lid("MyStruct", id_buf, sizeof(id_buf)));
  ASSERT_STR_EQ("my_struct", id_buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ocaml_sanitize_lid("type", id_buf, sizeof(id_buf)));
  ASSERT_STR_EQ("type_", id_buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ocaml_sanitize_lid("end", id_buf, sizeof(id_buf)));
  ASSERT_STR_EQ("end_", id_buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ocaml_sanitize_lid("val", id_buf, sizeof(id_buf)));
  ASSERT_STR_EQ("val_", id_buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ocaml_sanitize_lid("module", id_buf, sizeof(id_buf)));
  ASSERT_STR_EQ("module_", id_buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ocaml_sanitize_lid("9lives", id_buf, sizeof(id_buf)));
  ASSERT_STR_EQ("v_9lives", id_buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ocaml_sanitize_lid(NULL, id_buf, sizeof(id_buf)));
  ASSERT_STR_EQ("unnamed_", id_buf);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ocaml_sanitize_uid("my_enum", id_buf, sizeof(id_buf)));
  ASSERT_STR_EQ("My_enum", id_buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ocaml_sanitize_uid("9enum", id_buf, sizeof(id_buf)));
  ASSERT_STR_EQ("M_9enum", id_buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_ocaml_sanitize_uid("---", id_buf, sizeof(id_buf)));
  ASSERT_STR_EQ("Unnamed", id_buf);

  memset(&cfg, 0, sizeof(cfg));
  memset(&ir, 0, sizeof(ir));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_emit_ocaml(NULL, &cfg));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_emit_ocaml(&ir, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_emit_ocaml(&ir, &cfg));

  memset(nodes, 0, sizeof(nodes));
  memset(evars, 0, sizeof(evars));
  memset(&c23_num, 0, sizeof(c23_num));
  memset(s_fields, 0, sizeof(s_fields));
  memset(u_fields, 0, sizeof(u_fields));
  memset(cb_params, 0, sizeof(cb_params));
  memset(&cb_ret, 0, sizeof(cb_ret));
  memset(fn_out_fields, 0, sizeof(fn_out_fields));
  memset(fn_err_fields, 0, sizeof(fn_err_fields));

  /* 0..2: INT, FLOAT, STRING macros */
  nodes[0].kind = CDD_FFI_NODE_MACRO;
  nodes[0].name = cdd_test_mut_str("MAX_ITEMS");
  nodes[0].inferred_type = CDD_FFI_MACRO_TYPE_INT;
  nodes[0].evaluated_value = cdd_test_mut_str("1'000");

  nodes[1].kind = CDD_FFI_NODE_MACRO;
  nodes[1].name = cdd_test_mut_str("PI_APPROX");
  nodes[1].inferred_type = CDD_FFI_MACRO_TYPE_FLOAT;
  nodes[1].evaluated_value = cdd_test_mut_str("3.1415");

  nodes[2].kind = CDD_FFI_NODE_MACRO;
  nodes[2].name = cdd_test_mut_str("TAG_NAME");
  nodes[2].inferred_type = CDD_FFI_MACRO_TYPE_STRING;
  nodes[2].evaluated_value = cdd_test_mut_str("cdd");

  /* 3: Enum with C23 hex/oct/bin/digit-separator literals */
  c23_num.raw_spelling = cdd_test_mut_str("1'024");
  evars[0].name = cdd_test_mut_str("VAL_SEP");
  evars[0].number_details = &c23_num;
  evars[1].name = cdd_test_mut_str("VAL_HEX");
  evars[1].value = cdd_test_mut_str("0x1F");
  evars[2].name = cdd_test_mut_str("VAL_OCT");
  evars[2].value = cdd_test_mut_str("077");
  evars[3].name = cdd_test_mut_str("VAL_NEG");
  evars[3].value = cdd_test_mut_str("-5");
  nodes[3].kind = CDD_FFI_NODE_ENUM;
  nodes[3].name = cdd_test_mut_str("my_enum");
  nodes[3].variants = evars;
  nodes[3].variants_count = 4;

  /* 4: Opaque struct (fields_count == 0 -> no `seal`) */
  nodes[4].kind = CDD_FFI_NODE_STRUCT;
  nodes[4].name = cdd_test_mut_str("OpaqueCtx");
  nodes[4].fields_count = 0;

  /* 5: Sealed struct with keyword field, fixed array, typed ptr, callback */
  cb_params[0].name = cdd_test_mut_str("code");
  cb_params[0].type.kind = CDD_FFI_KIND_INT32;
  cb_ret.kind = CDD_FFI_KIND_BOOL;
  s_fields[0].name = cdd_test_mut_str("type");
  s_fields[0].type.kind = CDD_FFI_KIND_INT32;
  s_fields[1].name = cdd_test_mut_str("arr");
  s_fields[1].type.kind = CDD_FFI_KIND_FLOAT64;
  s_fields[1].type.array_size = 4;
  s_fields[2].name = cdd_test_mut_str("ctx_ptr");
  s_fields[2].type.kind = CDD_FFI_KIND_STRUCT_REF;
  s_fields[2].type.ref_name = cdd_test_mut_str("OpaqueCtx");
  s_fields[2].type.pointer_depth = 1;
  s_fields[3].name = cdd_test_mut_str("on_done");
  s_fields[3].type.kind = CDD_FFI_KIND_FUNCTION_PTR;
  s_fields[3].type.fn_return_type = &cb_ret;
  s_fields[3].type.fn_params = cb_params;
  s_fields[3].type.fn_params_count = 1;
  nodes[5].kind = CDD_FFI_NODE_STRUCT;
  nodes[5].name = cdd_test_mut_str("MyStruct");
  nodes[5].doc = cdd_test_mut_str("/** Struct with (* nested *) comment */");
  nodes[5].fields = s_fields;
  nodes[5].fields_count = 4;

  /* 6: Union */
  u_fields[0].name = cdd_test_mut_str("as_i64");
  u_fields[0].type.kind = CDD_FFI_KIND_INT64;
  u_fields[1].name = cdd_test_mut_str("as_f64");
  u_fields[1].type.kind = CDD_FFI_KIND_FLOAT64;
  nodes[6].kind = CDD_FFI_NODE_UNION;
  nodes[6].name = cdd_test_mut_str("MyUnion");
  nodes[6].fields = u_fields;
  nodes[6].fields_count = 2;

  /* 7: Typedef */
  nodes[7].kind = CDD_FFI_NODE_TYPEDEF;
  nodes[7].name = cdd_test_mut_str("HandleAlias");
  nodes[7].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
  nodes[7].return_or_base_type.ref_name = cdd_test_mut_str("OpaqueCtx");
  nodes[7].return_or_base_type.pointer_depth = 1;

  /* 8: 0-arg function with runtime lock release */
  nodes[8].kind = CDD_FFI_NODE_FUNCTION;
  nodes[8].name = cdd_test_mut_str("MyZeroArg");
  nodes[8].return_or_base_type.kind = CDD_FFI_KIND_VOID;
  nodes[8].requires_gil_release = 1;

  /* 9: Function with `[in]`, `[out]`, and `[inout]` tuple wrapper */
  fn_out_fields[0].name = cdd_test_mut_str("label");
  fn_out_fields[0].type.kind = CDD_FFI_KIND_INT8;
  fn_out_fields[0].type.pointer_depth = 1;
  fn_out_fields[0].type.is_const = 1;
  fn_out_fields[0].intent = CDD_FFI_INTENT_IN;
  fn_out_fields[1].name = cdd_test_mut_str("out_num");
  fn_out_fields[1].type.kind = CDD_FFI_KIND_INT32;
  fn_out_fields[1].type.pointer_depth = 1;
  fn_out_fields[1].intent = CDD_FFI_INTENT_OUT;
  fn_out_fields[2].name = cdd_test_mut_str("io_rec");
  fn_out_fields[2].type.kind = CDD_FFI_KIND_STRUCT_REF;
  fn_out_fields[2].type.ref_name = cdd_test_mut_str("MyStruct");
  fn_out_fields[2].type.pointer_depth = 1;
  fn_out_fields[2].intent = CDD_FFI_INTENT_INOUT;
  nodes[9].kind = CDD_FFI_NODE_FUNCTION;
  nodes[9].name = cdd_test_mut_str("compute_pair");
  nodes[9].return_or_base_type.kind = CDD_FFI_KIND_INT32;
  nodes[9].fields = fn_out_fields;
  nodes[9].fields_count = 3;

  /* 10: Function with `cdd_ffi_error_t *` out-param -> `result` wrapper */
  fn_err_fields[0].name = cdd_test_mut_str("out_val");
  fn_err_fields[0].type.kind = CDD_FFI_KIND_FLOAT64;
  fn_err_fields[0].type.pointer_depth = 1;
  fn_err_fields[0].intent = CDD_FFI_INTENT_OUT;
  fn_err_fields[1].name = cdd_test_mut_str("err");
  fn_err_fields[1].type.kind = CDD_FFI_KIND_STRUCT_REF;
  fn_err_fields[1].type.ref_name = cdd_test_mut_str("cdd_ffi_error_t");
  fn_err_fields[1].type.pointer_depth = 1;
  fn_err_fields[1].intent = CDD_FFI_INTENT_OUT;
  nodes[10].kind = CDD_FFI_NODE_FUNCTION;
  nodes[10].name = cdd_test_mut_str("fallible_op");
  nodes[10].return_or_base_type.kind = CDD_FFI_KIND_VOID;
  nodes[10].fields = fn_err_fields;
  nodes[10].fields_count = 2;

  /* 11: Variadic function returning cdd_ffi_error_t by value */
  nodes[11].kind = CDD_FFI_NODE_FUNCTION;
  nodes[11].name = cdd_test_mut_str("var_err_op");
  nodes[11].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
  nodes[11].return_or_base_type.ref_name = cdd_test_mut_str("cdd_ffi_error_t");
  nodes[11].is_variadic = 1;

  ir.nodes = nodes;
  ir.nodes_count = 12;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/ocaml"));
  cfg.output_dir = "test_ofc_out/ocaml";
  cfg.library_name = "demo_ocaml";
  cfg.generate_tests = 1;

  rc = cdd_ffi_emit_ocaml(&ir, &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  ASSERT_EQ(CDD_C_SUCCESS,
            ofc_read_text_file("test_ofc_out/ocaml/demo_ocaml.ml", &ml_txt));
  ASSERT_EQ(CDD_C_SUCCESS,
            ofc_read_text_file("test_ofc_out/ocaml/demo_ocaml.mli", &mli_txt));
  ASSERT_EQ(CDD_C_SUCCESS,
            ofc_read_text_file("test_ofc_out/ocaml/dune", &dune_txt));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      ofc_read_text_file("test_ofc_out/ocaml/demo_ocaml_stubs.c", &stub_txt));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      ofc_read_text_file("test_ofc_out/ocaml/demo_ocaml_test.ml", &test_txt));

  ASSERT(strstr(ml_txt, "Dl.dlopen") != NULL);
  ASSERT(strstr(ml_txt, "~from:_lib") != NULL);
  ASSERT(strstr(ml_txt, "let max_items = 1_000") != NULL);
  ASSERT(strstr(ml_txt, "module My_enum = struct") != NULL);
  ASSERT(strstr(ml_txt, "0o77") != NULL);
  ASSERT(strstr(ml_txt, "view ~read:of_int ~write:to_int int") != NULL);
  ASSERT(strstr(ml_txt, "type my_struct") != NULL);
  ASSERT(strstr(ml_txt, "(ptr opaque_ctx)") != NULL);
  ASSERT(strstr(ml_txt, "(Ctypes.array 4 double)") != NULL);
  ASSERT(strstr(ml_txt, "Foreign.funptr") != NULL);
  ASSERT(strstr(ml_txt, "union \"MyUnion\"") != NULL);
  ASSERT(strstr(ml_txt, "seal my_union") != NULL);
  ASSERT(strstr(ml_txt, "~release_runtime_lock:true \"MyZeroArg\" (void @-> "
                        "returning void)") != NULL);
  ASSERT(strstr(ml_txt, "Ctypes.allocate") != NULL);
  ASSERT(strstr(ml_txt, "(!@ _out_") != NULL);
  ASSERT(strstr(mli_txt, "result") != NULL);
  ASSERT(strstr(dune_txt, "(libraries ctypes ctypes.foreign)") != NULL);
  ASSERT(strstr(stub_txt, "caml_release_runtime_system") != NULL);
  ASSERT(strstr(test_txt, "sizeof Demo_ocaml.my_struct > 0") != NULL);

  free(ml_txt);
  free(mli_txt);
  free(dune_txt);
  free(stub_txt);
  free(test_txt);

  /* Full g_fail_io_after stream error sweep */
  for (k = 1; k <= 4000; k++) {
    g_fail_io_after = k;
    rc = cdd_ffi_emit_ocaml(&ir, &cfg);
    g_fail_io_after = -1;
    if (rc == CDD_C_SUCCESS)
      break;
    ASSERT_EQ(CDD_C_ERROR_IO, rc);
  }

  PASS();
}

/**
 * @brief Comprehensive unit, ABI (`VALUE` vs `INTENT`), line-wrapping, BOZ
 * literal, union `TRANSFER`, callback `ABSTRACT INTERFACE`, string wrapper,
 * OOM, and `g_fail_io_after` tests for `cdd_ffi_emit_fortran`.
 *
 * @return Greatest test result.
 */
TEST test_ffi_fortran_comprehensive(void) {
  char id_buf[128];
  FILE *wfp = NULL;
  char *wtxt = NULL;
  cdd_ffi_ir_t ir;
  cdd_ffi_ir_node_t nodes[11];
  cdd_ffi_enum_variant_t evars[4];
  cdd_ffi_field_t s_fields[3];
  cdd_ffi_field_t u_fields[2];
  cdd_ffi_field_t cb_params[1];
  cdd_ffi_type_t cb_ret;
  cdd_ffi_field_t fn_fields[10];
  cdd_generate_bindings_config_t cfg;
  char *f90_txt = NULL;
  char *fpm_txt = NULL;
  char *ftest_txt = NULL;
  int k;
  cdd_c_error_t rc;

  /* Sanitizer & 120-col wrapper direct checks */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_fortran_sanitize_ident("x", 0, NULL, 16));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_fortran_sanitize_ident("x", 0, id_buf, 4));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_fortran_sanitize_ident(NULL, 0, id_buf, sizeof(id_buf)));
  ASSERT_STR_EQ("arg_0", id_buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_fortran_sanitize_ident("module", 1, id_buf, sizeof(id_buf)));
  ASSERT_STR_EQ("module_", id_buf);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_fortran_sanitize_ident("very_long_c_identifier_exceeding_sixty_"
                                       "three_characters_by_a_wide_margin_xyz",
                                       0, id_buf, sizeof(id_buf)));
  ASSERT(strlen(id_buf) <= 63u);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_fortran_write_wrapped_line(NULL, "INTEGER :: x"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/fortran"));
  rc = cdd_ffi_open_output_file("test_ofc_out/fortran", "wrap_check.f90", &wfp);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_fortran_write_wrapped_line(wfp, NULL));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_fortran_write_wrapped_line(
          wfp,
          "    FUNCTION super_long_fn(arg_alpha_001, arg_beta_002, "
          "arg_gamma_003, arg_delta_004, arg_eps_005, arg_zeta_006) BIND(C, "
          "NAME=\"super_long_c_symbol_name_that_forces_character_context_"
          "continuation_across_120_columns_cleanly\") RESULT(cdd_ret_)"));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_fortran_write_wrapped_line(
                wfp, "  ! Very long comment line exceeding one hundred and "
                     "twenty columns to exercise free-form comment wrapping "
                     "cleanly in Fortran 2008 output"));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_close_output_file(&wfp));
  ASSERT_EQ(CDD_C_SUCCESS,
            ofc_read_text_file("test_ofc_out/fortran/wrap_check.f90", &wtxt));
  ASSERT(strstr(wtxt, "&\n      &") != NULL);
  free(wtxt);

  memset(&cfg, 0, sizeof(cfg));
  memset(&ir, 0, sizeof(ir));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_emit_fortran(NULL, &cfg));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_emit_fortran(&ir, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_emit_fortran(&ir, &cfg));

  memset(nodes, 0, sizeof(nodes));
  memset(evars, 0, sizeof(evars));
  memset(s_fields, 0, sizeof(s_fields));
  memset(u_fields, 0, sizeof(u_fields));
  memset(cb_params, 0, sizeof(cb_params));
  memset(&cb_ret, 0, sizeof(cb_ret));
  memset(fn_fields, 0, sizeof(fn_fields));

  /* 0..2: INT, FLOAT, STRING macros */
  nodes[0].kind = CDD_FFI_NODE_MACRO;
  nodes[0].name = cdd_test_mut_str("F_MAX");
  nodes[0].inferred_type = CDD_FFI_MACRO_TYPE_INT;
  nodes[0].evaluated_value = cdd_test_mut_str("1'000");

  nodes[1].kind = CDD_FFI_NODE_MACRO;
  nodes[1].name = cdd_test_mut_str("F_PI");
  nodes[1].inferred_type = CDD_FFI_MACRO_TYPE_FLOAT;
  nodes[1].evaluated_value = cdd_test_mut_str("3.14");

  nodes[2].kind = CDD_FFI_NODE_MACRO;
  nodes[2].name = cdd_test_mut_str("F_TAG");
  nodes[2].inferred_type = CDD_FFI_MACRO_TYPE_STRING;
  nodes[2].evaluated_value = cdd_test_mut_str("fort");

  /* 3: Enum with hex, octal, binary, C23 digit-separator */
  evars[0].name = cdd_test_mut_str("E_HEX");
  evars[0].value = cdd_test_mut_str("0x1A");
  evars[1].name = cdd_test_mut_str("E_OCT");
  evars[1].value = cdd_test_mut_str("077");
  evars[2].name = cdd_test_mut_str("E_BIN");
  evars[2].value = cdd_test_mut_str("0b101");
  evars[3].name = cdd_test_mut_str("E_SEP");
  evars[3].value = cdd_test_mut_str("1'000");
  nodes[3].kind = CDD_FFI_NODE_ENUM;
  nodes[3].name = cdd_test_mut_str("ModeEnum");
  nodes[3].variants = evars;
  nodes[3].variants_count = 4;

  /* 4: Opaque empty struct */
  nodes[4].kind = CDD_FFI_NODE_STRUCT;
  nodes[4].name = cdd_test_mut_str("OpaqueState");
  nodes[4].fields_count = 0;

  /* 5: Concrete struct with fixed array & typed callback */
  cb_params[0].name = cdd_test_mut_str("step");
  cb_params[0].type.kind = CDD_FFI_KIND_INT32;
  cb_ret.kind = CDD_FFI_KIND_INT32;
  s_fields[0].name = cdd_test_mut_str("coords");
  s_fields[0].type.kind = CDD_FFI_KIND_FLOAT64;
  s_fields[0].type.array_size = 3;
  s_fields[1].name = cdd_test_mut_str("cb");
  s_fields[1].type.kind = CDD_FFI_KIND_FUNCTION_PTR;
  s_fields[1].type.fn_return_type = &cb_ret;
  s_fields[1].type.fn_params = cb_params;
  s_fields[1].type.fn_params_count = 1;
  s_fields[2].name = cdd_test_mut_str("label");
  s_fields[2].type.kind = CDD_FFI_KIND_INT8;
  s_fields[2].type.array_size = 16;
  nodes[5].kind = CDD_FFI_NODE_STRUCT;
  nodes[5].name = cdd_test_mut_str("Vec3");
  nodes[5].fields = s_fields;
  nodes[5].fields_count = 3;

  /* 6: Union (8 bytes) */
  u_fields[0].name = cdd_test_mut_str("i_val");
  u_fields[0].type.kind = CDD_FFI_KIND_INT32;
  u_fields[1].name = cdd_test_mut_str("d_val");
  u_fields[1].type.kind = CDD_FFI_KIND_FLOAT64;
  nodes[6].kind = CDD_FFI_NODE_UNION;
  nodes[6].name = cdd_test_mut_str("NumberUnion");
  nodes[6].fields = u_fields;
  nodes[6].fields_count = 2;

  /* 7: Callback typedef */
  nodes[7].kind = CDD_FFI_NODE_TYPEDEF;
  nodes[7].name = cdd_test_mut_str("TickFn");
  nodes[7].return_or_base_type.kind = CDD_FFI_KIND_FUNCTION_PTR;
  nodes[7].return_or_base_type.fn_return_type = &cb_ret;
  nodes[7].return_or_base_type.fn_params = cb_params;
  nodes[7].return_or_base_type.fn_params_count = 1;

  /* 8 & 9: Case-colliding functions `Foo` and `foo`!
   * `Foo` tests unnamed arg (`NULL` -> `arg_0`), scalar `VALUE`, `[out]`
   * `INTENT(OUT)` (NO `VALUE`!), `[inout]` `INTENT(INOUT)`, `const char *`
   * string, fixed array, and `const char *` return! */
  fn_fields[0].name = NULL; /* unnamed -> arg_0 */
  fn_fields[0].type.kind = CDD_FFI_KIND_INT32;
  fn_fields[1].name = cdd_test_mut_str("out_v");
  fn_fields[1].type.kind = CDD_FFI_KIND_FLOAT64;
  fn_fields[1].type.pointer_depth = 1;
  fn_fields[1].intent = CDD_FFI_INTENT_OUT;
  fn_fields[2].name = cdd_test_mut_str("inout_vec");
  fn_fields[2].type.kind = CDD_FFI_KIND_STRUCT_REF;
  fn_fields[2].type.ref_name = cdd_test_mut_str("Vec3");
  fn_fields[2].type.pointer_depth = 1;
  fn_fields[2].intent = CDD_FFI_INTENT_INOUT;
  fn_fields[3].name = cdd_test_mut_str("in_s");
  fn_fields[3].type.kind = CDD_FFI_KIND_INT8;
  fn_fields[3].type.pointer_depth = 1;
  fn_fields[3].type.is_const = 1;
  fn_fields[3].intent = CDD_FFI_INTENT_IN;
  fn_fields[4].name = cdd_test_mut_str("arr4");
  fn_fields[4].type.kind = CDD_FFI_KIND_INT32;
  fn_fields[4].type.array_size = 4;
  fn_fields[5].name = cdd_test_mut_str("const_p");
  fn_fields[5].type.kind = CDD_FFI_KIND_INT32;
  fn_fields[5].type.pointer_depth = 1;
  fn_fields[5].type.is_const = 1;
  fn_fields[6].name = cdd_test_mut_str("out_cstr");
  fn_fields[6].type.kind = CDD_FFI_KIND_INT8;
  fn_fields[6].type.pointer_depth = 1;
  fn_fields[6].intent = CDD_FFI_INTENT_OUT;
  fn_fields[7].name = cdd_test_mut_str("inout_cstr");
  fn_fields[7].type.kind = CDD_FFI_KIND_INT8;
  fn_fields[7].type.pointer_depth = 1;
  fn_fields[7].intent = CDD_FFI_INTENT_INOUT;
  fn_fields[8].name = cdd_test_mut_str("out_hnd");
  fn_fields[8].type.kind = CDD_FFI_KIND_OPAQUE_PTR;
  fn_fields[8].type.pointer_depth = 2;
  fn_fields[8].intent = CDD_FFI_INTENT_OUT;
  fn_fields[9].name = cdd_test_mut_str("inout_hnd");
  fn_fields[9].type.kind = CDD_FFI_KIND_OPAQUE_PTR;
  fn_fields[9].type.pointer_depth = 2;
  fn_fields[9].intent = CDD_FFI_INTENT_INOUT;

  nodes[8].kind = CDD_FFI_NODE_FUNCTION;
  nodes[8].name = cdd_test_mut_str("Foo");
  nodes[8].return_or_base_type.kind = CDD_FFI_KIND_INT8;
  nodes[8].return_or_base_type.pointer_depth = 1;
  nodes[8].return_or_base_type.is_const = 1;
  nodes[8].fields = fn_fields;
  nodes[8].fields_count = 10;

  nodes[9].kind = CDD_FFI_NODE_FUNCTION;
  nodes[9].name = cdd_test_mut_str("foo");
  nodes[9].return_or_base_type.kind = CDD_FFI_KIND_VOID;

  /* 10: Variadic C function */
  nodes[10].kind = CDD_FFI_NODE_FUNCTION;
  nodes[10].name = cdd_test_mut_str("var_printf");
  nodes[10].return_or_base_type.kind = CDD_FFI_KIND_INT32;
  nodes[10].is_variadic = 1;

  ir.nodes = nodes;
  ir.nodes_count = 11;

  cfg.output_dir = "test_ofc_out/fortran";
  cfg.library_name = "demo_f90";
  cfg.module_name = "demo_f90_mod";
  cfg.generate_tests = 1;

  rc = cdd_ffi_emit_fortran(&ir, &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  ASSERT_EQ(
      CDD_C_SUCCESS,
      ofc_read_text_file("test_ofc_out/fortran/demo_f90_mod.f90", &f90_txt));
  ASSERT_EQ(CDD_C_SUCCESS,
            ofc_read_text_file("test_ofc_out/fortran/fpm.toml", &fpm_txt));
  ASSERT_EQ(CDD_C_SUCCESS,
            ofc_read_text_file("test_ofc_out/fortran/demo_f90_mod_test.f90",
                               &ftest_txt));

  ASSERT(strstr(f90_txt, "INTEGER(C_INT32_T), VALUE :: arg_0") != NULL);
  ASSERT(strstr(f90_txt, "REAL(C_DOUBLE), INTENT(OUT) :: out_v") != NULL);
  ASSERT(strstr(f90_txt, "TYPE(vec3), INTENT(INOUT) :: inout_vec") != NULL);
  ASSERT(strstr(f90_txt, "INTEGER(C_INT32_T), INTENT(IN) :: const_p") != NULL);
  ASSERT(strstr(f90_txt, "CHARACTER(KIND=C_CHAR), DIMENSION(*), INTENT(OUT) :: "
                         "out_cstr") != NULL);
  ASSERT(strstr(f90_txt,
                "CHARACTER(KIND=C_CHAR), DIMENSION(*), INTENT(INOUT) :: "
                "inout_cstr") != NULL);
  ASSERT(strstr(f90_txt, "TYPE(C_PTR), INTENT(OUT) :: out_hnd") != NULL);
  ASSERT(strstr(f90_txt, "TYPE(C_PTR), INTENT(INOUT) :: inout_hnd") != NULL);
  ASSERT(strstr(f90_txt, "INTEGER(C_INT32_T), DIMENSION(4) :: arr4") != NULL);
  ASSERT(strstr(f90_txt, "RESULT(cdd_ret_)") != NULL);
  ASSERT(strstr(f90_txt, "NAME=\"Foo\")") != NULL);
  ASSERT(strstr(f90_txt, "BIND(C, NAME=\"foo\")") != NULL);
  ASSERT(strstr(f90_txt, "TYPE(C_FUNPTR)") != NULL);
  ASSERT(strstr(f90_txt, "ABSTRACT INTERFACE") != NULL);
  ASSERT(strstr(f90_txt, "TYPE(C_PTR) :: ptr = C_NULL_PTR") != NULL);
  ASSERT(strstr(f90_txt, "INTEGER(C_INT8_T) :: data(8)") != NULL);
  ASSERT(strstr(f90_txt, "INT(Z'1A', C_INT)") != NULL);
  ASSERT(strstr(f90_txt, "INT(O'77', C_INT)") != NULL);
  ASSERT(strstr(f90_txt, "INT(B'101', C_INT)") != NULL);
  ASSERT(strstr(f90_txt, "! Skipped variadic C function") != NULL);
  ASSERT(strstr(f90_txt, "cdd_c_ptr_to_f_string") != NULL);
  ASSERT(strstr(fpm_txt, "name = \"demo_f90\"") != NULL);
  ASSERT(strstr(ftest_txt, "C_SIZEOF") != NULL);

  free(f90_txt);
  free(fpm_txt);
  free(ftest_txt);

  /* OOM & g_fail_io_after sweeps */
  for (k = 1; k <= 200; k++) {
    g_cdd_alloc_fail = k;
    rc = cdd_ffi_emit_fortran(&ir, &cfg);
    g_cdd_alloc_fail = 0;
    if (rc == CDD_C_SUCCESS)
      break;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
  }
  for (k = 1; k <= 200; k++) {
    g_cdd_strdup_fail = k;
    rc = cdd_ffi_emit_fortran(&ir, &cfg);
    g_cdd_strdup_fail = 0;
    if (rc == CDD_C_SUCCESS)
      break;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
  }

  for (k = 1; k <= 2000; k++) {
    g_fail_io_after = k;
    rc = cdd_ffi_emit_fortran(&ir, &cfg);
    g_fail_io_after = -1;
    if (rc == CDD_C_SUCCESS)
      break;
    ASSERT_EQ(CDD_C_ERROR_IO, rc);
  }

  PASS();
}

/**
 * @brief Comprehensive unit, Copybook layout (`FILLER`, `REDEFINES`, `OCCURS`,
 * `CONSTANT AS`, `88`), `.cbl` `BY VALUE`/`BY REFERENCE`/`RETURNING`, C89 shim,
 * OOM, and `g_fail_io_after` tests for `cdd_ffi_emit_cobol`.
 *
 * @return Greatest test result.
 */
TEST test_ffi_cobol_comprehensive(void) {
  char w_a[64];
  char w_b[64];
  cdd_ffi_ir_t ir;
  cdd_ffi_ir_node_t nodes[11];
  cdd_ffi_enum_variant_t evars[2];
  cdd_ffi_field_t pad_fields[12];
  cdd_ffi_field_t u_fields[2];
  cdd_ffi_field_t fn1_fields[3];
  cdd_ffi_field_t fn2_fields[1];
  cdd_generate_bindings_config_t cfg;
  char *cpy_txt = NULL;
  char *cbl_txt = NULL;
  char *shim_h_txt = NULL;
  char *shim_c_txt = NULL;
  char *ctest_txt = NULL;
  int k;
  cdd_c_error_t rc;

  /* Word normalizer, truncation disambiguation, and reserved-word checks */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cobol_sanitize_word("a", NULL, 0, NULL, 16));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_cobol_sanitize_word("a", NULL, 0, w_a, 4));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word("myStructName", NULL, 0, w_a, sizeof(w_a)));
  ASSERT_STR_EQ("MY-STRUCT-NAME", w_a);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word("DATA", NULL, 0, w_a, sizeof(w_a)));
  ASSERT_STR_EQ("CDD-DATA", w_a);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word("STATUS", NULL, 0, w_a, sizeof(w_a)));
  ASSERT_STR_EQ("CDD-STATUS", w_a);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word("VALUE", NULL, 0, w_a, sizeof(w_a)));
  ASSERT_STR_EQ("CDD-VALUE", w_a);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word("RECORD", NULL, 0, w_a, sizeof(w_a)));
  ASSERT_STR_EQ("CDD-RECORD", w_a);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word("return_code", NULL, 0, w_a, sizeof(w_a)));
  ASSERT_STR_EQ("CDD-RETURN-CODE", w_a);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cobol_sanitize_word("1st_item", NULL, 0, w_a, sizeof(w_a)));
  ASSERT_STR_EQ("CDD-1ST-ITEM", w_a);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cobol_sanitize_word(
                               "extremely_long_c_function_identifier_alpha_one",
                               NULL, 0, w_a, sizeof(w_a)));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cobol_sanitize_word(
                               "extremely_long_c_function_identifier_alpha_two",
                               NULL, 0, w_b, sizeof(w_b)));
  ASSERT(strlen(w_a) <= 30u);
  ASSERT(strlen(w_b) <= 30u);
  ASSERT(strcmp(w_a, w_b) != 0);

  memset(&cfg, 0, sizeof(cfg));
  memset(&ir, 0, sizeof(ir));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_emit_cobol(NULL, &cfg));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_emit_cobol(&ir, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_ffi_emit_cobol(&ir, &cfg));

  memset(nodes, 0, sizeof(nodes));
  memset(evars, 0, sizeof(evars));
  memset(pad_fields, 0, sizeof(pad_fields));
  memset(u_fields, 0, sizeof(u_fields));
  memset(fn1_fields, 0, sizeof(fn1_fields));
  memset(fn2_fields, 0, sizeof(fn2_fields));

  /* 0..2: INT (hex), FLOAT, STRING macros */
  nodes[0].kind = CDD_FFI_NODE_MACRO;
  nodes[0].name = cdd_test_mut_str("COB_MASK");
  nodes[0].inferred_type = CDD_FFI_MACRO_TYPE_INT;
  nodes[0].evaluated_value = cdd_test_mut_str("0x1F");

  nodes[1].kind = CDD_FFI_NODE_MACRO;
  nodes[1].name = cdd_test_mut_str("COB_RATE");
  nodes[1].inferred_type = CDD_FFI_MACRO_TYPE_FLOAT;
  nodes[1].evaluated_value = cdd_test_mut_str("2.5");

  nodes[2].kind = CDD_FFI_NODE_MACRO;
  nodes[2].name = cdd_test_mut_str("COB_NAME");
  nodes[2].inferred_type = CDD_FFI_MACRO_TYPE_STRING;
  nodes[2].evaluated_value = cdd_test_mut_str("cobol_abi");

  /* 3: Enum with reserved words */
  evars[0].name = cdd_test_mut_str("STATUS");
  evars[0].value = cdd_test_mut_str("0");
  evars[1].name = cdd_test_mut_str("RECORD");
  evars[1].value = cdd_test_mut_str("0x10");
  nodes[3].kind = CDD_FFI_NODE_ENUM;
  nodes[3].name = cdd_test_mut_str("CobEnum");
  nodes[3].variants = evars;
  nodes[3].variants_count = 2;

  /* 4: Opaque struct */
  nodes[4].kind = CDD_FFI_NODE_STRUCT;
  nodes[4].name = cdd_test_mut_str("OpaqueSession");
  nodes[4].fields_count = 0;

  /* 5: Struct exercising all COBOL native-endian usages + FILLER padding +
   * OCCURS */
  pad_fields[0].name = cdd_test_mut_str("f_i8");
  pad_fields[0].type.kind = CDD_FFI_KIND_INT8;
  pad_fields[1].name = cdd_test_mut_str("f_i32");
  pad_fields[1].type.kind = CDD_FFI_KIND_INT32;
  pad_fields[2].name = cdd_test_mut_str("f_u8");
  pad_fields[2].type.kind = CDD_FFI_KIND_UINT8;
  pad_fields[3].name = cdd_test_mut_str("f_i16");
  pad_fields[3].type.kind = CDD_FFI_KIND_INT16;
  pad_fields[4].name = cdd_test_mut_str("f_u16");
  pad_fields[4].type.kind = CDD_FFI_KIND_UINT16;
  pad_fields[5].name = cdd_test_mut_str("f_u32");
  pad_fields[5].type.kind = CDD_FFI_KIND_UINT32;
  pad_fields[6].name = cdd_test_mut_str("f_i64");
  pad_fields[6].type.kind = CDD_FFI_KIND_INT64;
  pad_fields[7].name = cdd_test_mut_str("f_u64");
  pad_fields[7].type.kind = CDD_FFI_KIND_UINT64;
  pad_fields[8].name = cdd_test_mut_str("f_f32");
  pad_fields[8].type.kind = CDD_FFI_KIND_FLOAT32;
  pad_fields[8].type.array_size = 2;
  pad_fields[9].name = cdd_test_mut_str("f_f64");
  pad_fields[9].type.kind = CDD_FFI_KIND_FLOAT64;
  pad_fields[10].name = cdd_test_mut_str("f_ptr");
  pad_fields[10].type.kind = CDD_FFI_KIND_OPAQUE_PTR;
  pad_fields[11].name = cdd_test_mut_str("f_cb");
  pad_fields[11].type.kind = CDD_FFI_KIND_FUNCTION_PTR;
  nodes[5].kind = CDD_FFI_NODE_STRUCT;
  nodes[5].name = cdd_test_mut_str("FullRecord");
  nodes[5].fields = pad_fields;
  nodes[5].fields_count = 12;

  /* 6: Union with REDEFINES & tail FILLER */
  u_fields[0].name = cdd_test_mut_str("small_i32");
  u_fields[0].type.kind = CDD_FFI_KIND_INT32;
  u_fields[1].name = cdd_test_mut_str("wide_f64");
  u_fields[1].type.kind = CDD_FFI_KIND_FLOAT64;
  nodes[6].kind = CDD_FFI_NODE_UNION;
  nodes[6].name = cdd_test_mut_str("CobUnion");
  nodes[6].fields = u_fields;
  nodes[6].fields_count = 2;

  /* 7: Direct C scalar/pointer function (`BY VALUE`, `BY REFERENCE`,
   * `RETURNING`) */
  fn1_fields[0].name = cdd_test_mut_str("in_str");
  fn1_fields[0].type.kind = CDD_FFI_KIND_INT8;
  fn1_fields[0].type.pointer_depth = 1;
  fn1_fields[0].type.is_const = 1;
  fn1_fields[0].intent = CDD_FFI_INTENT_IN;
  fn1_fields[1].name = cdd_test_mut_str("in_num");
  fn1_fields[1].type.kind = CDD_FFI_KIND_INT32;
  fn1_fields[2].name = cdd_test_mut_str("out_num");
  fn1_fields[2].type.kind = CDD_FFI_KIND_INT32;
  fn1_fields[2].type.pointer_depth = 1;
  fn1_fields[2].intent = CDD_FFI_INTENT_OUT;
  nodes[7].kind = CDD_FFI_NODE_FUNCTION;
  nodes[7].name = cdd_test_mut_str("direct_calc");
  nodes[7].return_or_base_type.kind = CDD_FFI_KIND_INT32;
  nodes[7].fields = fn1_fields;
  nodes[7].fields_count = 3;

  /* 8: Void function -> RETURNING OMITTED */
  nodes[8].kind = CDD_FFI_NODE_FUNCTION;
  nodes[8].name = cdd_test_mut_str("void_reset");
  nodes[8].return_or_base_type.kind = CDD_FFI_KIND_VOID;

  /* 9: By-value struct arg & return -> C89 shim */
  fn2_fields[0].name = cdd_test_mut_str("rec_in");
  fn2_fields[0].type.kind = CDD_FFI_KIND_STRUCT_REF;
  fn2_fields[0].type.ref_name = cdd_test_mut_str("FullRecord");
  nodes[9].kind = CDD_FFI_NODE_FUNCTION;
  nodes[9].name = cdd_test_mut_str("transform_rec");
  nodes[9].return_or_base_type.kind = CDD_FFI_KIND_STRUCT_REF;
  nodes[9].return_or_base_type.ref_name = cdd_test_mut_str("FullRecord");
  nodes[9].fields = fn2_fields;
  nodes[9].fields_count = 1;

  /* 10: Variadic + const char * return -> C89 shim */
  nodes[10].kind = CDD_FFI_NODE_FUNCTION;
  nodes[10].name = cdd_test_mut_str("fmt_msg");
  nodes[10].return_or_base_type.kind = CDD_FFI_KIND_INT8;
  nodes[10].return_or_base_type.pointer_depth = 1;
  nodes[10].return_or_base_type.is_const = 1;
  nodes[10].is_variadic = 1;

  ir.nodes = nodes;
  ir.nodes_count = 11;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/cobol"));
  cfg.output_dir = "test_ofc_out/cobol";
  cfg.library_name = "demo_cob";
  cfg.module_name = "demo_cob_mod";
  cfg.generate_tests = 1;

  rc = cdd_ffi_emit_cobol(&ir, &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  ASSERT_EQ(CDD_C_SUCCESS,
            ofc_read_text_file("test_ofc_out/cobol/demo_cob.cpy", &cpy_txt));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      ofc_read_text_file("test_ofc_out/cobol/demo_cob_mod.cbl", &cbl_txt));
  ASSERT_EQ(CDD_C_SUCCESS,
            ofc_read_text_file("test_ofc_out/cobol/demo_cob_cobol_shim.h",
                               &shim_h_txt));
  ASSERT_EQ(CDD_C_SUCCESS,
            ofc_read_text_file("test_ofc_out/cobol/demo_cob_cobol_shim.c",
                               &shim_c_txt));
  ASSERT_EQ(CDD_C_SUCCESS,
            ofc_read_text_file("test_ofc_out/cobol/demo_cob_mod_test.cbl",
                               &ctest_txt));

  ASSERT(strstr(cpy_txt, "CONSTANT AS H\"1F\"") != NULL);
  ASSERT(strstr(cpy_txt, "88 IS-STATUS VALUE 0.") != NULL);
  ASSERT(strstr(cpy_txt, "OPAQUE-SESSION-HANDLE USAGE POINTER.") != NULL);
  ASSERT(strstr(cpy_txt, "05 FILLER PIC X(3).") != NULL);
  ASSERT(strstr(cpy_txt, "USAGE BINARY-CHAR SIGNED") != NULL);
  ASSERT(strstr(cpy_txt, "USAGE BINARY-CHAR UNSIGNED") != NULL);
  ASSERT(strstr(cpy_txt, "USAGE BINARY-SHORT SIGNED") != NULL);
  ASSERT(strstr(cpy_txt, "USAGE BINARY-SHORT UNSIGNED") != NULL);
  ASSERT(strstr(cpy_txt, "USAGE BINARY-LONG SIGNED") != NULL);
  ASSERT(strstr(cpy_txt, "USAGE BINARY-LONG UNSIGNED") != NULL);
  ASSERT(strstr(cpy_txt, "USAGE BINARY-DOUBLE SIGNED") != NULL);
  ASSERT(strstr(cpy_txt, "USAGE BINARY-DOUBLE UNSIGNED") != NULL);
  ASSERT(strstr(cpy_txt, "OCCURS 2 TIMES USAGE COMP-1") != NULL);
  ASSERT(strstr(cpy_txt, "USAGE COMP-2") != NULL);
  ASSERT(strstr(cpy_txt, "USAGE POINTER") != NULL);
  ASSERT(strstr(cpy_txt, "USAGE PROGRAM-POINTER") != NULL);
  ASSERT(strstr(cpy_txt, "REDEFINES COB-UNION-RAW") != NULL);
  ASSERT(strstr(cpy_txt, "10 FILLER PIC X(4).") != NULL);

  ASSERT(strstr(cbl_txt, ">>SOURCE FORMAT IS FREE") != NULL);
  ASSERT(strstr(cbl_txt, "CALL \"direct_calc\"") != NULL);
  ASSERT(strstr(cbl_txt, "BY VALUE LS-ARG-1") != NULL);
  ASSERT(strstr(cbl_txt, "BY REFERENCE LS-ARG-2") != NULL);
  ASSERT(strstr(cbl_txt, "RETURNING LS-RET") != NULL);
  ASSERT(strstr(cbl_txt, "RETURNING OMITTED") != NULL);
  ASSERT(strstr(cbl_txt, "CALL \"cdd_cobol_transform_rec\"") != NULL);
  ASSERT(strstr(shim_h_txt, "cdd_cobol_str_to_pic_x") != NULL);
  ASSERT(strstr(shim_c_txt, "cdd_cobol_transform_rec") != NULL);
  ASSERT(strstr(ctest_txt, "FUNCTION BYTE-LENGTH(FULL-RECORD)") != NULL);

  free(cpy_txt);
  free(cbl_txt);
  free(shim_h_txt);
  free(shim_c_txt);
  free(ctest_txt);

  /* OOM & g_fail_io_after sweeps */
  for (k = 1; k <= 200; k++) {
    g_cdd_alloc_fail = k;
    rc = cdd_ffi_emit_cobol(&ir, &cfg);
    g_cdd_alloc_fail = 0;
    if (rc == CDD_C_SUCCESS)
      break;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
  }
  for (k = 1; k <= 200; k++) {
    g_cdd_strdup_fail = k;
    rc = cdd_ffi_emit_cobol(&ir, &cfg);
    g_cdd_strdup_fail = 0;
    if (rc == CDD_C_SUCCESS)
      break;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
  }

  for (k = 1; k <= 4000; k++) {
    g_fail_io_after = k;
    rc = cdd_ffi_emit_cobol(&ir, &cfg);
    g_fail_io_after = -1;
    if (rc == CDD_C_SUCCESS)
      break;
    ASSERT_EQ(CDD_C_ERROR_IO, rc);
  }

  /* Extra typedef/struct/enum pointer & ssize_t shim coverage */
  {
    cdd_ffi_ir_t ir2;
    cdd_ffi_ir_node_t n2[5];
    cdd_ffi_field_t sf2[2];
    cdd_ffi_field_t fp2[8];
    memset(&ir2, 0, sizeof(ir2));
    memset(n2, 0, sizeof(n2));
    memset(sf2, 0, sizeof(sf2));
    memset(fp2, 0, sizeof(fp2));

    n2[0].kind = CDD_FFI_NODE_ENUM;
    n2[0].name = cdd_test_mut_str("ExtraEnum");
    n2[0].variants = evars;
    n2[0].variants_count = 2;

    n2[1].kind = CDD_FFI_NODE_TYPEDEF;
    n2[1].name = cdd_test_mut_str("ScalarAlias");
    n2[1].return_or_base_type.kind = CDD_FFI_KIND_INT32;
    n2[1].size_bytes = 4;

    sf2[0].name = cdd_test_mut_str("by_tdef_struct");
    sf2[0].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    sf2[0].type.ref_name = cdd_test_mut_str("SizedStruct");
    sf2[1].name = cdd_test_mut_str("by_sref_tdef");
    sf2[1].type.kind = CDD_FFI_KIND_STRUCT_REF;
    sf2[1].type.ref_name = cdd_test_mut_str("ScalarAlias");

    n2[2].kind = CDD_FFI_NODE_STRUCT;
    n2[2].name = cdd_test_mut_str("SizedStruct");
    n2[2].size_bytes = 8;
    n2[2].fields = pad_fields;
    n2[2].fields_count = 2;

    n2[3].kind = CDD_FFI_NODE_STRUCT;
    n2[3].name = cdd_test_mut_str("HolderStruct");
    n2[3].fields = sf2;
    n2[3].fields_count = 2;

    fp2[0].name = cdd_test_mut_str("p_sref_enum");
    fp2[0].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fp2[0].type.ref_name = cdd_test_mut_str("ExtraEnum");
    fp2[0].type.pointer_depth = 1;
    fp2[0].intent = CDD_FFI_INTENT_OUT;
    fp2[1].name = cdd_test_mut_str("p_sref_tdef");
    fp2[1].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fp2[1].type.ref_name = cdd_test_mut_str("ScalarAlias");
    fp2[1].type.pointer_depth = 1;
    fp2[1].intent = CDD_FFI_INTENT_OUT;
    fp2[2].name = cdd_test_mut_str("p_sz");
    fp2[2].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fp2[2].type.ref_name = cdd_test_mut_str("size_t");
    fp2[2].type.pointer_depth = 1;
    fp2[2].intent = CDD_FFI_INTENT_OUT;
    fp2[3].name = cdd_test_mut_str("p_tdef_enum");
    fp2[3].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fp2[3].type.ref_name = cdd_test_mut_str("ExtraEnum");
    fp2[3].type.pointer_depth = 1;
    fp2[3].intent = CDD_FFI_INTENT_OUT;
    fp2[4].name = cdd_test_mut_str("p_tdef_scal");
    fp2[4].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fp2[4].type.ref_name = cdd_test_mut_str("ScalarAlias");
    fp2[4].type.pointer_depth = 1;
    fp2[4].intent = CDD_FFI_INTENT_OUT;
    fp2[5].name = cdd_test_mut_str("p_unk_tdef");
    fp2[5].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fp2[5].type.ref_name = cdd_test_mut_str("UnknownTypedef");
    fp2[5].type.pointer_depth = 1;
    fp2[5].intent = CDD_FFI_INTENT_OUT;
    fp2[6].name = cdd_test_mut_str("byval_holder");
    fp2[6].type.kind = CDD_FFI_KIND_STRUCT_REF;
    fp2[6].type.ref_name = cdd_test_mut_str("SizedStruct");
    fp2[7].name = cdd_test_mut_str("in_ssize");
    fp2[7].type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    fp2[7].type.ref_name = cdd_test_mut_str("ssize_t");

    n2[4].kind = CDD_FFI_NODE_FUNCTION;
    n2[4].name = cdd_test_mut_str("extra_ptrs_op");
    n2[4].return_or_base_type.kind = CDD_FFI_KIND_TYPEDEF_REF;
    n2[4].return_or_base_type.ref_name = cdd_test_mut_str("ptrdiff_t");
    n2[4].fields = fp2;
    n2[4].fields_count = 8;

    ir2.nodes = n2;
    ir2.nodes_count = 5;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_ffi_emit_cobol(&ir2, &cfg));
  }

  PASS();
}

/**
 * @brief Tests DSL-to-Bindings E2E (`"ocaml,fortran,cobol,dsl"` and `"cbl"`)
 * plus strict C89 and optional external compiler (`gfortran`, `cobc`, `ocamlc`)
 * smoke compilation when installed on the host.
 *
 * @return Greatest test result.
 */
TEST test_ffi_dsl_e2e_and_compiler_smoke(void) {
  const char *dsl_spec =
      "enum CalcStatus {\n"
      "  CALC_OK = 0,\n"
      "  CALC_ERR = 0x10\n"
      "}\n"
      "macro_const CALC_VERSION = 2;\n"
      "func calc_run([in] *const char name, [out] *mut i32 out_code) i32;\n";
  const char *dsl_file = "test_ofc_out/e2e_spec.dsl";
  cdd_generate_bindings_config_t cfg;
  cdd_c_error_t rc;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_ofc_out/e2e"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file(dsl_file, dsl_spec));

  memset(&cfg, 0, sizeof(cfg));
  cfg.input = dsl_file;
  cfg.output_dir = "test_ofc_out/e2e";
  cfg.library_name = "calc_e2e";
  cfg.module_name = "calc_e2e_mod";
  cfg.generate_tests = 1;

  /* 1. Reject invalid / trailing-comma target_langs */
  cfg.target_langs = "ocaml,unknown_lang_xyz";
  ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
            cdd_generate_bindings_from_dsl(dsl_spec, &cfg));
  cfg.target_langs = "ocaml,";
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_generate_bindings_from_dsl(dsl_spec, &cfg));
  cfg.target_langs = ",ocaml";
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_generate_bindings(&cfg));

  /* 2. Generate ocaml,fortran,cobol,dsl from DSL string AND .dsl file */
  cfg.target_langs = "ocaml,fortran,cobol,dsl";
  rc = cdd_generate_bindings_from_dsl(dsl_spec, &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  cfg.target_langs = "cbl";
  rc = cdd_generate_bindings(&cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  remove("test_out_dsl.dsl");

#if !defined(_WIN32)
  /* 3. Strict C89 & external toolchain smoke compilation when installed */
  {
    int sys_rc;
    sys_rc = system("command -v cc >/dev/null 2>&1");
    if (sys_rc == 0) {
      sys_rc = system("cc -std=c89 -pedantic -Wall -Wextra -Werror -c "
                      "test_ofc_out/e2e/calc_e2e_cobol_shim.c "
                      "-o test_ofc_out/e2e/calc_e2e_cobol_shim.o");
      ASSERT_EQ(0, sys_rc);
      sys_rc = system("cc -std=c89 -pedantic -Wall -Wextra -Werror "
                      "-DCDD_OCAML_STUB_STANDALONE -c "
                      "test_ofc_out/e2e/calc_e2e_stubs.c "
                      "-o test_ofc_out/e2e/calc_e2e_stubs.o");
      ASSERT_EQ(0, sys_rc);
    }

    sys_rc = system("command -v gfortran >/dev/null 2>&1");
    if (sys_rc == 0) {
      sys_rc = system(
          "(cd test_ofc_out/e2e && "
          "gfortran -c -Wall -Wextra -Werror -std=f2008 calc_e2e_mod.f90 && "
          "gfortran -fsyntax-only -Wall -Wextra -Werror -std=f2008 "
          "calc_e2e_mod_test.f90)");
      ASSERT_EQ(0, sys_rc);
    }

    sys_rc = system("command -v cobc >/dev/null 2>&1");
    if (sys_rc == 0) {
      sys_rc =
          system("(cd test_ofc_out/e2e && "
                 "cobc -fsyntax-only -free -Wall -I . calc_e2e_mod.cbl && "
                 "cobc -fsyntax-only -free -Wall -I . calc_e2e_mod_test.cbl)");
      ASSERT_EQ(0, sys_rc);
    }

    sys_rc = system("ocamlfind query ctypes >/dev/null 2>&1");
    if (sys_rc == 0) {
      sys_rc = system("(cd test_ofc_out/e2e && "
                      "ocamlfind ocamlc -package ctypes,ctypes.foreign -c "
                      "calc_e2e.mli calc_e2e.ml)");
      ASSERT_EQ(0, sys_rc);
    }
  }
#endif

  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_FFI_OCAML_FORTRAN_COBOL_H */
