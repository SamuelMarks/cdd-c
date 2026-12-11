/**
 * @file test_gnu_standardizer.h
 * @brief Unit tests for the GNU standardizer transformer.
 */

#ifndef TEST_CDD_TRANSFORM_GNU_STANDARDIZER_H
#define TEST_CDD_TRANSFORM_GNU_STANDARDIZER_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "c_cdd_export.h"
#include <greatest.h>
#include <string.h>
#include <stdlib.h>
#include "cdd_cst_transform.h"
#include "classes/parse/cdd_cst_parser.h"
#include "classes/emit/cdd_cst_emit.h"
#include "transformers/gnu_standardizer/gnu_standardizer_internal.h"
#include "c_str_span.h"
/* clang-format on */

/** @brief Fault-injection countdown for `cdd_cst_alloc_node`. */
extern C_CDD_EXPORT int g_cdd_cst_alloc_node_fail;

/**
 * @brief Unit test test_cdd_transform_gnu.
 * @return Greatest test result.
 */
TEST test_cdd_transform_gnu(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "void foo() __attribute__((unused));\n"
                     "void bar() __attribute__((noreturn));\n"
                     "struct __attribute__((packed)) X { int a; };\n"
                     "__extension__ int y;\n"
                     "int z = __alignof__(int);\n"
                     "int main() {\n"
                     "  int a = ({ int b = 1; b; });\n"
                     "  int arr[a];\n"
                     "  struct Empty {};\n"
                     "  return 0;\n"
                     "}\n";
  char *out = NULL;
  int rc = 0;
  size_t i;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));

  rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
  ASSERT_EQ(0, rc);

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length > 0) {
      fprintf(stderr, "TOKEN: [%.*s]\n", (int)t->length, t->start);
    }
  }

  rc = cdd_transform_gnu(tree, &config);
  ASSERT_EQ(0, rc);

  rc = cdd_cst_emit(tree, &out);
  ASSERT_EQ(0, rc);

  fprintf(stderr, "OUT WAS: [%s]\n", out);
  ASSERT(strstr(out, "/* unused */") != NULL);
  ASSERT(strstr(out, "_Noreturn") != NULL);
  ASSERT(strstr(out, "pack(push, 1)") != NULL);
  ASSERT(strstr(out, "pack(pop)") != NULL);
  ASSERT(strstr(out, "alloca((a) * sizeof(*arr))") != NULL);
  ASSERT(strstr(out, "_Alignof") != NULL);
  ASSERT(strstr(out, "char _pad;") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_stmt_expr.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_stmt_expr(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code =
      "void side_fx(void);\n"
      "int main() {\n"
      "  int a = ({ int b = 1; b; });\n"
      "  int n = ({ int x = ({ int y = 2; y + 1; }); x * 3; });\n"
      "  ({ side_fx(); });\n"
      "  return a + n;\n"
      "}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "int __cdd_stmt_expr_0;") != NULL);
  ASSERT(strstr(out, "__cdd_stmt_expr_0 = (b);") != NULL);
  ASSERT(strstr(out, "int a = __cdd_stmt_expr_0;") != NULL);
  ASSERT(strstr(out, "__cdd_stmt_expr_2 = (y + 1);") != NULL);
  ASSERT(strstr(out, "int n = __cdd_stmt_expr_1;") != NULL);
  ASSERT(strstr(out, "{ side_fx(); }") != NULL);
  ASSERT(strstr(out, "((void)0);") != NULL);
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_computed_goto.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_computed_goto(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "int main() {\n  void *ptr = &&my_label;\n  goto "
                     "*ptr;\nmy_label:\n  return 0;\n}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "goto *") == NULL);
  ASSERT(strstr(out, "((void *)(size_t)1)") != NULL);
  ASSERT(strstr(out, "switch (__cdd_cgoto_target)") != NULL);
  ASSERT(strstr(out, "case 1: goto my_label;") != NULL);
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_case_ranges.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_case_ranges(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code =
      "int main() {\n  int x = 3;\n  switch(x) {\n  case 1 ... 5:\n    return "
      "1;\n  case -5 ... -1:\n    return 2;\n  }\n  return 0;\n}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "case 1: case 2: case 3: case 4: case 5") != NULL);
  ASSERT(strstr(out, "case -5: case -4: case -3: case -2: case -1") != NULL);
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_range_init.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_range_init(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = cdd_test_mut_str("int main() {\n  int arr[10] = { [2 ... "
                                      "5] = 1 };\n  return 0;\n}\n");
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "[2] = 1, [3] = 1, [4] = 1, [5] = 1") != NULL);
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_local_labels.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_local_labels(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "int main() {\n"
                     "  {\n"
                     "    __label__ my_label, other_label;\n"
                     "    void *ptr = &&my_label;\n"
                     "    goto my_label;\n"
                     "my_label:\n"
                     "    goto other_label;\n"
                     "other_label:\n"
                     "    return 1;\n"
                     "  }\n"
                     "  return 0;\n"
                     "}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  /* The __label__ declaration should be gone, and labels renamed */
  ASSERT(strstr(out, "__label__") == NULL);
  ASSERT(strstr(out, "__cdd_ll_my_label_1") != NULL);
  ASSERT(strstr(out, "__cdd_ll_other_label_2") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_vla_malloc.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_vla_malloc(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "int main() {\n"
                     "  int n = 10;\n"
                     "  int arr[n];\n"
                     "  return 0;\n"
                     "}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  config.fallback_vla_to_malloc = 1;
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  printf("test_gnu_standardizer_vla_malloc: parsed\n");
  fflush(stdout);
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  printf("test_gnu_standardizer_vla_malloc: transformed\n");
  fflush(stdout);
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  printf("test_gnu_standardizer_vla_malloc: emitted out=%p\n", (void *)out);
  fflush(stdout);

  if (out) {
    printf("OUT WAS:\n%s\n", out);
    fflush(stdout);
    ASSERT(strstr(out, "malloc((n) * sizeof(*arr))") != NULL);
    ASSERT(strstr(out, "free(arr)") != NULL);
  }

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_vla_multidim.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_vla_multidim(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "int main() {\n"
                     "  int x = 2, y = 3, z = 4;\n"
                     "  int arr[x][y][z];\n"
                     "  return 0;\n"
                     "}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  config.fallback_vla_to_malloc = 1;
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "malloc") != NULL);
  ASSERT(strstr(out, "free(arr)") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_trailing_comma.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_trailing_comma(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code =
      cdd_test_mut_str("enum X { A, B, C, }; int arr[] = { 1, 2, 3, };");
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "A, B, C  }") != NULL || strstr(out, "A, B, C }") != NULL);
  ASSERT(strstr(out, "1, 2, 3  }") != NULL || strstr(out, "1, 2, 3 }") != NULL);
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_zero_length_array.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_zero_length_array(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "struct flexible {\n"
                     "  int length;\n"
                     "  int data[0];\n"
                     "};\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "int data[1];") != NULL);
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_empty_initializer.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_empty_initializer(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "struct foo { int a; int b[0]; };\n"
                     "struct foo f = { 1, { } };\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "{ 1, {") != NULL);
  ASSERT(strstr(out, "0 } }") != NULL || strstr(out, "0} }") != NULL ||
         strstr(out, "0 }") != NULL);
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_128_bit_literals.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_128_bit_literals(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "int main() {\n"
                     "  __int128 a = 18446744073709551616;\n"
                     "  unsigned __int128 b = 0x10000000000000000;\n"
                     "  return 0;\n"
                     "}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  /* 18446744073709551616 is 2^64, so high=1, low=0 */
  printf("OUT: %s\n", out);
  ASSERT(
      strstr(
          out,
          "cdd_make_uint128(0x0000000000000001ULL, 0x0000000000000000ULL)") !=
      NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_vla_params.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_vla_params(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = cdd_test_mut_str("void func(int n, int arr[n]) {}\n");
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  /* Should strip 'n' */
  ASSERT(strstr(out, "void func(int n, int arr[])") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_return_void_expr.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_return_void_expr(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = cdd_test_mut_str("void func() { return (void)0; }\n");
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "(void)0; return;") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_overlapping_case_ranges.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_overlapping_case_ranges(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code =
      "int main() {\n  int x = 3;\n  switch(x) {\n  case 1 ... 5:\n    return "
      "1;\n  case 4 ... 8:\n    return 2;\n  }\n  return 0;\n}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  /* We just test it generates properly, the compiler will complain. */
  ASSERT(strstr(out, "case 1: case 2: case 3: case 4: case 5") != NULL);
  ASSERT(strstr(out, "case 4: case 5: case 6: case 7: case 8") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_empty_fallthrough_block.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_empty_fallthrough_block(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "int main() {\n  int x = 1;\n  switch(x) {\n  case 1:\n  "
                     "{}\n  case 2:\n    return 2;\n  }\n  return 0;\n}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  /* Should rewrite {} after case label to ; */
  ASSERT(
      strstr(out, "case 1: ;") != NULL || strstr(out, "case 1:\n  ;") != NULL ||
      strstr(out, "case 1: ;") != NULL || strstr(out, "case 1:\n   ;") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_attributes.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_attributes(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "int __attribute__((vector_size(16))) v;\n"
                     "int __attribute__((aligned(16))) a;\n"
                     "int __attribute__((mode(QI))) m;\n"
                     "int __attribute__((pure)) p;\n"
                     "int __attribute__((nonnull(1))) q;\n";
  cdd_transform_config_t config;
  char *out = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));

  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));

  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  /* Should strip vector_size, change aligned to _Alignas, and polyfill mode */
  ASSERT(strstr(out, "vector_size") == NULL);
  ASSERT(strstr(out, "_Alignas(16)") != NULL);
  ASSERT(strstr(out, "/* mode(QI) -> int8_t */") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_magic_identifiers.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_magic_identifiers(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "void my_super_func() {\n"
                     "  const char *a = __FUNCTION__;\n"
                     "  const char *b = __PRETTY_FUNCTION__;\n"
                     "  const char *c = __func__;\n"
                     "}\n";
  cdd_transform_config_t config;
  char *out = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));

  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));

  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "\"my_super_func\"") != NULL);
  ASSERT(strstr(out, "__FUNCTION__") == NULL);
  ASSERT(strstr(out, "__PRETTY_FUNCTION__") == NULL);
  ASSERT(strstr(out, "__func__") == NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_trampoline.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_trampoline(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "void foo() {\n"
                     "  void bar() {}\n"
                     "  void (*p)() = bar;\n"
                     "}\n";
  cdd_transform_config_t config;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));

  memset(&config, 0, sizeof(config));
  ASSERT_EQ(CDD_C_ERROR_SYSTEM, cdd_transform_gnu(tree, &config));

  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_shuffle.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_shuffle(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "void foo() {\n"
                     "  __builtin_shuffle(a, b, mask);\n"
                     "  __builtin_shufflevector(a, b, 0, 1);\n"
                     "}\n";
  cdd_transform_config_t config;
  char *out = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));

  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));

  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "cdd_builtin_shuffle(a, b, mask)") != NULL);
  ASSERT(strstr(out, "cdd_builtin_shufflevector(a, b, 0, 1)") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_cleanup.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_cleanup(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "void my_free(int *p) {}\n"
                     "void test_func() {\n"
                     "  int __attribute__((cleanup(my_free))) x = 5;\n"
                     "  if (x) return 1;\n"
                     "  goto end;\n"
                     "end:;\n"
                     "}\n";
  cdd_transform_config_t config;
  char *out = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));

  memset(&config, 0, sizeof(config));
  {
    int rc = cdd_transform_gnu(tree, &config);
    ASSERT_EQ(0, rc);
  }

  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "my_free(&x);") != NULL);
  ASSERT(strstr(out, "goto cross-scope cleanups unsupported") != NULL);
  ASSERT(strstr(out, "return __cdd_ret;") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_typeof.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_typeof(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "typeof(int) a = 1;\n"
                     "__typeof__(char) b = 'A';\n"
                     "typeof_unqual(float) c = 1.0f;\n"
                     "__typeof_unqual__(double) d = 1.0;\n"
                     "__auto_type e = 2;\n"
                     "typeof(int[5]) arr = {1, 2, 3, 4, 5};\n"
                     "typeof(s.bf) x = 0;\n"
                     "typeof(ptr->bf) y = 0;\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  printf("TYPEOF OUT: %s\n", out);
  ASSERT(strstr(out, "int a = 1;") != NULL);
  ASSERT(strstr(out, "char b = 'A';") != NULL);
  ASSERT(strstr(out, "float c = 1.0f;") != NULL);
  ASSERT(strstr(out, "double d = 1.0;") != NULL);
  ASSERT(strstr(out, "int e = 2;") != NULL);
  printf("OUT: %s\n", out);
  ASSERT(strstr(out, "typedef int __cdd_typeof_arr_") != NULL);
  printf("OUT: %s\n", out);
  ASSERT(strstr(out, "[5]; __cdd_typeof_arr_") != NULL);
  ASSERT(strstr(out, " arr = {1, 2, 3, 4, 5};") != NULL);
  ASSERT(strstr(out, "int x = 0;") != NULL);
  ASSERT(strstr(out, "int y = 0;") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_variadic_macros.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_variadic_macros(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "#define LOG1(fmt, args...) printf(fmt, ##args)\n"
                     "#define LOG2(fmt, ...) printf(fmt, ##__VA_ARGS__)\n"
                     "#define LOG3(args...) printf(args)\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  printf("MACRO OUTPUT: %s\n", out);

  ASSERT(strstr(out, "#define LOG1(fmt, ...) printf(fmt, __VA_ARGS__)") !=
         NULL);
  ASSERT(strstr(out, "#define LOG2(fmt, ...) printf(fmt, __VA_ARGS__)") !=
         NULL);
  ASSERT(strstr(out, "#define LOG3(...) printf(__VA_ARGS__)") != NULL);
  ASSERT(strstr(out, "__VA_OPT__") == NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

  /* Strict ISO C89 call-site variadic macro expansion */
  {
    const char *c89_code = "#define DBG(fmt, args...) printf(fmt, ##args)\n"
                           "void run(void) { DBG(\"val=%d\", 7); }\n";
    tree = NULL;
    out = NULL;
    memset(&config, 0, sizeof(config));
    config.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    config.target_c89 = 1;
    ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(c89_code), &tree));
    ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
    ASSERT_EQ(0, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "printf(\"val=%d\", 7)") != NULL);
    free(out);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_cdd_transform_complex_numbers.
 * @return Greatest test result.
 */
TEST test_cdd_transform_complex_numbers(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "void calc() {\n"
                     "  __complex__ float z;\n"
                     "  __real__ z = 1.0f;\n"
                     "  __imag__ z = 2.0f;\n"
                     "}\n";
  char *out = NULL;
  cdd_transform_config_t cfg = {0};
  int rc = 0;

  rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
  ASSERT_EQ(0, rc);

  rc = cdd_transform_gnu(tree, &cfg);
  ASSERT_EQ(0, rc);

  rc = cdd_cst_emit(tree, &out);
  ASSERT_EQ(0, rc);

  printf("COMPLEX MACRO OUT: %s\n", out);

  printf("COMPLEX MACRO OUT: [%s]\n", out);
  ASSERT(strstr(out, "struct { float real, imag; }") != NULL);
  ASSERT(strstr(out, "z . real = 1.0f;") != NULL ||
         strstr(out, "z.real = 1.0f;") != NULL ||
         strstr(out, "z.real  = 1.0f;") != NULL ||
         strstr(out, "z.real = 1.0f;") != NULL ||
         strstr(out, "z.real  = 1.0f;") != NULL);
  ASSERT(strstr(out, "z . imag = 2.0f;") != NULL ||
         strstr(out, "z.imag = 2.0f;") != NULL ||
         strstr(out, "z.imag  = 2.0f;") != NULL ||
         strstr(out, "z.imag = 2.0f;") != NULL ||
         strstr(out, "z.imag  = 2.0f;") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_comment_preservation.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_comment_preservation(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "/* block start */\n"
                     "int main() { // inline comment\n"
                     "  int a = ({ int b = 1; /* mid-expr */ b; });\n"
                     "  int arr[a]; /* vla decl */\n"
                     "  return 0;\n"
                     "}\n"
                     "/* block end */";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "/* block start */") != NULL);
  ASSERT(strstr(out, "// inline comment") != NULL);
  ASSERT(strstr(out, "/* mid-expr */") != NULL);
  ASSERT(strstr(out, "/* vla decl */") != NULL);
  ASSERT(strstr(out, "/* block end */") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_float_extensions.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_float_extensions(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "_Decimal32 a;\n"
                     "_Decimal64 b;\n"
                     "_Decimal128 c;\n"
                     "__fp16 d;\n"
                     "_Float16 e;\n"
                     "__bf16 f;\n"
                     "_Fract g;\n"
                     "_Accum h;\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "float a;") != NULL);
  ASSERT(strstr(out, "double b;") != NULL);
  ASSERT(strstr(out, "double c;") != NULL);
  ASSERT(strstr(out, "uint16_t d;") != NULL);
  ASSERT(strstr(out, "uint16_t e;") != NULL);
  ASSERT(strstr(out, "uint16_t f;") != NULL);
  ASSERT(strstr(out, "float g;") != NULL);
  ASSERT(strstr(out, "double h;") != NULL);
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_lvalue_cast.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_lvalue_cast(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = cdd_test_mut_str("void f() { int x; (char)x = 5; }\n");
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  printf("LVALUE OUT: %s\n", out);
  ASSERT(strstr(out, "*(char*)&x = 5;") != NULL);
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_omitted_conditional.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_omitted_conditional(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "int main() {\n"
                     "  int a = 1, b = 2;\n"
                     "  int c = a ? : b;\n"
                     "  int d = (a + b) ? : 5;\n"
                     "  return a || b ? : c;\n"
                     "}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "a ? a  : b") != NULL);
  ASSERT(strstr(out, "(a + b) ? (a + b)  : 5") != NULL);
  ASSERT(strstr(out, "a || b ? a || b  : c") != NULL);
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_semantic_include_and_typeof.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_semantic_include_and_typeof(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t config;
  const char *inc_dirs[1];
  const char *hdr_content =
      "typedef struct { char *label; unsigned long count; } hdr_item_t;\n"
      "const char *fetch_item_label(hdr_item_t *it);\n";
  const char *src_code = "#include \"phase2_sem_hdr.h\"\n"
                         "void demo(hdr_item_t *it_ptr) {\n"
                         "  hdr_item_t local_it;\n"
                         "  int nums[4];\n"
                         "  typeof(it_ptr) p_copy = it_ptr;\n"
                         "  typeof(local_it.label) lbl = 0;\n"
                         "  typeof(it_ptr->count) cnt = 0;\n"
                         "  typeof(nums) nums_copy;\n"
                         "  __auto_type fetched = fetch_item_label(it_ptr);\n"
                         "}\n";
  FILE *fp = fopen("phase2_sem_hdr.h", "wb");
  ASSERT(fp != NULL);
  ASSERT_EQ(strlen(hdr_content),
            fwrite(hdr_content, 1, strlen(hdr_content), fp));
  fclose(fp);

  inc_dirs[0] = ".";
  memset(&config, 0, sizeof(config));
  config.include_dirs = inc_dirs;
  config.num_include_dirs = 1;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(src_code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "hdr_item_t * p_copy = it_ptr;") != NULL);
  ASSERT(strstr(out, "char * lbl = 0;") != NULL);
  ASSERT(strstr(out, "unsigned long cnt = 0;") != NULL);
  ASSERT(
      strstr(
          out,
          "typedef int __cdd_typeof_arr_0[4]; __cdd_typeof_arr_0 nums_copy;") !=
      NULL);
  ASSERT(strstr(out, "const char * fetched = fetch_item_label(it_ptr);") !=
         NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  remove("phase2_sem_hdr.h");

  /* VS 2022 17.9+ C23 mode preserves native typeof / typeof_unqual */
  {
    const char *c23_src =
        "__typeof__(int *) p; __typeof_unqual__(const int) q;\n";
    tree = NULL;
    out = NULL;
    memset(&config, 0, sizeof(config));
    config.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    config.msvc_ver = 1939;
    ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(c23_src), &tree));
    ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
    ASSERT_EQ(0, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "typeof(int *) p;") != NULL);
    ASSERT(strstr(out, "typeof_unqual(const int) q;") != NULL);
    free(out);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_cleanup_return_break_continue.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_cleanup_return_break_continue(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t config;
  const char *code =
      "void free_str(char **p);\n"
      "char *work(int mode) {\n"
      "  char * __attribute__((__cleanup__(free_str))) outer_s = 0;\n"
      "  while (mode > 0) {\n"
      "    char * __attribute__((cleanup(free_str))) loop_s = 0;\n"
      "    switch (mode) {\n"
      "      case 1:\n"
      "        continue;\n"
      "      default:\n"
      "        break;\n"
      "    }\n"
      "    if (mode == 2)\n"
      "      break;\n"
      "  }\n"
      "  return outer_s;\n"
      "}\n";
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "__auto_type") == NULL);
  ASSERT(strstr(out, "{ char * __cdd_ret = ( outer_s); free_str(&outer_s); "
                     "return __cdd_ret; }") != NULL);
  ASSERT(strstr(out, "{ free_str(&loop_s); continue; }") != NULL);
  ASSERT(strstr(out, "{ free_str(&loop_s); break; }") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_elvis_typed_hoist.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_elvis_typed_hoist(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t config;
  const char *code = "char *get_opt_str(int id);\n"
                     "char *pick(int id) {\n"
                     "  char *s = get_opt_str(id) ? : \"fallback\";\n"
                     "  int n = id++ ? : 99;\n"
                     "  return s;\n"
                     "}\n";
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "char * __cdd_cond_0 = (get_opt_str(id));") != NULL);
  ASSERT(strstr(out, "char *s = __cdd_cond_0 ? __cdd_cond_0 : \"fallback\";") !=
         NULL);
  ASSERT(strstr(out, "int __cdd_cond_1 = (id++);") != NULL);
  ASSERT(strstr(out, "int n = __cdd_cond_1 ? __cdd_cond_1 : 99;") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_msvc_anon_struct_union.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_msvc_anon_struct_union(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t config;
  const char *code = "struct Packet {\n"
                     "  struct { int hdr; };\n"
                     "  union { int i; float f; };\n"
                     "};\n";
  memset(&config, 0, sizeof(config));
  config.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "_cdd_anon_") == NULL);
  ASSERT(strstr(out, "#pragma warning(disable: 4201)") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test for MSVC attribute lowering, `__attr__` spellings,
 * post-struct `packed`, SAL `_Printf_format_string_`, and `.CRT$XCU`
 * constructors/destructors.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_msvc_attributes_unified(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t config;
  const char *code1 =
      "struct PostPacked { int a; char b; } __attribute__((__packed__));\n"
      "int g_al __attribute__((__aligned__(32)));\n"
      "void die_now(void) __attribute__((__noreturn__));\n"
      "static inline int fast_fn(int x) __attribute__((__always_inline__)) {\n"
      "  return x + 1;\n"
      "}\n";
  const char *code2 =
      "void slow_fn(void) __attribute__((__noinline__));\n"
      "int api_fn(void) __attribute__((__visibility__(\"default\"), "
      "__warn_unused_result__, __deprecated__));\n"
      "int log_msg(int lvl, const char *fmt, ...) "
      "__attribute__((__format__(__printf__, 2, 3)));\n"
      "static void my_init(void) __attribute__((__constructor__)) {}\n"
      "static void my_fini(void) __attribute__((__destructor__)) {}\n";
  char full_code[1536];
  CDD_SNPRINTF(full_code, sizeof(full_code), "%s%s", code1, code2);

  memset(&config, 0, sizeof(config));
  config.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(full_code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "#pragma pack(push, 1)\nstruct PostPacked") != NULL);
  ASSERT(strstr(out, "#pragma pack(pop)") != NULL);
  ASSERT(strstr(out, "__declspec(align(32)) int g_al") != NULL);
  ASSERT(strstr(out, "__declspec(noreturn) void die_now") != NULL);
  ASSERT(strstr(out, "__forceinline static") != NULL);
  ASSERT(strstr(out, "__declspec(noinline) void slow_fn") != NULL);
  ASSERT(strstr(out, "__declspec(dllexport)") == NULL);
  ASSERT(strstr(out, "_Check_return_") != NULL);
  ASSERT(strstr(out, "__declspec(deprecated)") != NULL);
  ASSERT(strstr(out, "_Printf_format_string_ const char *fmt") != NULL);
  ASSERT(strstr(out, "__cdd_ctor_my_init") != NULL);
  ASSERT(strstr(out, "__cdd_dtor_my_fini") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test for character, hex, octal, binary, and enum-constant case
 * and array-initializer ranges.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_extended_ranges(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t config;
  const char *code =
      "enum Bounds { B_LO = 2, B_HI = 4 };\n"
      "int test_rng(int c) {\n"
      "  int tbl[8] = { [B_LO ... B_HI] = (1 + 1), [0b00 ... 0b01] = 9 };\n"
      "  switch (c) {\n"
      "  case 'a' ... 'c': return tbl[0];\n"
      "  case '\\x00' ... '\\x02': return 2;\n"
      "  case 0x10 ... 0x12: return 3;\n"
      "  case B_LO ... B_HI: return 4;\n"
      "  default: return 0;\n"
      "  }\n"
      "}\n";
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "case 'a': case 'b': case 'c'") != NULL);
  ASSERT(strstr(out, "case 0: case 1: case 2") != NULL);
  ASSERT(strstr(out, "case 16: case 17: case 18") != NULL);
  ASSERT(strstr(out, "case 2: case 3: case 4") != NULL);
  ASSERT(strstr(out, "[2] = (1 + 1), [3] = (1 + 1), [4] = (1 + 1)") != NULL);
  ASSERT(strstr(out, "[0] = 9, [1] = 9") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test for GNU `__builtin_*` intrinsics and GCC inline assembly
 * lowering.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_builtins_and_asm(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t config;
  const char *code1a =
      "typedef int my_i32_t;\n"
      "struct Pair { int first; int second; };\n"
      "int use_bi(unsigned int x, int dyn) {\n"
      "  int sum = 0;\n"
      "  int c1 = __builtin_clz(x) + __builtin_ctz(x) + "
      "__builtin_ffs((int)x);\n"
      "  int c2 = __builtin_popcount(x) + __builtin_parity(x) + "
      "(int)__builtin_bswap32(x);\n";
  const char *code1b =
      "  int ov = __builtin_add_overflow((int)x, dyn, &sum);\n"
      "  int k1 = __builtin_constant_p(42);\n"
      "  int k2 = __builtin_constant_p(dyn);\n"
      "  int ch = __builtin_choose_expr(1, 10, 20);\n"
      "  int tc = __builtin_types_compatible_p(my_i32_t, int);\n"
      "  size_t off = __builtin_offsetof(struct Pair, second);\n";
  const char *code2 =
      "  void *tmp = __builtin_alloca(16);\n"
      "  __builtin_memset(tmp, 0, 16);\n"
      "  __builtin_prefetch(tmp, 0, 1);\n"
      "  __asm__ __volatile__(\"\" : : : \"memory\");\n"
      "  __asm__(\"pause\");\n"
      "  __asm__(\"bswap %0\" : \"+r\"(x));\n"
      "  __asm__(\"cli\");\n"
      "  if (dyn < -999) { __builtin_trap(); __builtin_unreachable(); }\n"
      "  return c1 + c2 + ov + k1 + k2 + ch + tc + (int)off + sum;\n"
      "}\n";
  char full_code[1536];
  CDD_SNPRINTF(full_code, sizeof(full_code), "%s%s%s", code1a, code1b, code2);

  memset(&config, 0, sizeof(config));
  config.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(full_code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "__cdd_builtin_clz(") != NULL);
  ASSERT(strstr(out, "__cdd_builtin_ctz(") != NULL);
  ASSERT(strstr(out, "__cdd_builtin_ffs(") != NULL);
  ASSERT(strstr(out, "__cdd_builtin_popcount(") != NULL);
  ASSERT(strstr(out, "__cdd_builtin_parity(") != NULL);
  ASSERT(strstr(out, "__cdd_builtin_bswap32(") != NULL);
  ASSERT(strstr(out, "__cdd_builtin_sadd_overflow(") != NULL);
  ASSERT(strstr(out, "int k1 = 1;") != NULL);
  ASSERT(strstr(out, "int k2 = 0;") != NULL);
  ASSERT(strstr(out, "int ch = (10);") != NULL);
  ASSERT(strstr(out, "int tc = 1;") != NULL);
  ASSERT(strstr(out, "((size_t)&(((struct Pair *)0)->second))") != NULL);
  ASSERT(strstr(out, "_alloca(16)") != NULL);
  ASSERT(strstr(out, "memset(tmp, 0, 16)") != NULL);
  ASSERT(strstr(out, "_ReadWriteBarrier()") != NULL);
  ASSERT(strstr(out, "_mm_pause()") != NULL);
  ASSERT(strstr(out, "#if !defined(_MSC_VER)") != NULL);
  ASSERT(strstr(out, "__debugbreak()") != NULL);
  ASSERT(strstr(out, "__assume(0)") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test for lifting non-capturing and outer-local-capturing nested
 * functions.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_nested_functions_lift(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t config;
  const char *code =
      "int outer_calc(int base) {\n"
      "  int acc = base * 2;\n"
      "  int pure_twice(int v) { return v * 2; }\n"
      "  int add_to_acc(int delta) { acc = acc + delta; return acc; }\n"
      "  return pure_twice(3) + add_to_acc(5);\n"
      "}\n";
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "static int pure_twice(int v)") != NULL);
  ASSERT(strstr(out, "struct __cdd_frame_add_to_acc { int *acc; };") != NULL);
  ASSERT(strstr(out, "static int add_to_acc(struct __cdd_frame_add_to_acc "
                     "*__cdd_frame, int delta)") != NULL);
  ASSERT(strstr(out, "(*__cdd_frame->acc)") != NULL);
  ASSERT(strstr(out, "__cdd_f_add_to_acc.acc = &acc") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test for lexical extensions (`0b...`, `\e`, `#warning`), `void *`
 * arithmetic, and `__int128` operator lowering.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_lexical_vptr_and_int128_ops(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t config;
  const char *code =
      "#warning \"portability notice\"\n"
      "int run_ext(void *buf, const void *end) {\n"
      "  int mask = 0b10101100;\n"
      "  const char *ansi = \"\\e[31mred\\\\e\";\n"
      "  char esc_ch = '\\e';\n"
      "  __int128 a = 1;\n"
      "  __int128 b = 2;\n"
      "  __int128 c;\n"
      "  buf += 4;\n"
      "  buf++;\n"
      "  c = a + b;\n"
      "  a += b;\n"
      "  if (c < a) { buf = buf + 2; }\n"
      "  return (int)(end - buf) + mask + (int)ansi[0] + (int)esc_ch;\n"
      "}\n";
  memset(&config, 0, sizeof(config));
  config.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  config.msvc_ver = 1310;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "#include <cdd_int128.h>") != NULL);
  ASSERT(strstr(out, "#pragma message(\"warning: portability notice\")") !=
         NULL);
  ASSERT(strstr(out, "0xac") != NULL);
  ASSERT(strstr(out, "\"\\033[31mred\\\\e\"") != NULL);
  ASSERT(strstr(out, "'\\033'") != NULL);
  ASSERT(strstr(out, "buf = (void *)((char *)(buf) + (4))") != NULL);
  ASSERT(strstr(out, "cdd_int128_add(") != NULL);
  ASSERT(strstr(out, "cdd_int128_cmp(") != NULL);
  ASSERT(strstr(out, "((void *)((char *)(buf) + (2)))") != NULL);
  ASSERT(strstr(out, "((const char *)(end) - (const char *)(buf))") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Golden CST transformation and OOM percolation suite across
 * `--target-msvc=legacy`, `--target-msvc=modern`, and `--target-c89`.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_golden_legacy_modern_and_oom(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
  int flag = 0;

  /* 1. Direct entry-point wrappers & helper profile predicates */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, gnu_is_msvc_target(NULL, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, gnu_is_strict_iso_c89(NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_is_msvc_target(NULL, &flag));
  ASSERT_EQ(0, flag);
  ASSERT_EQ(CDD_C_SUCCESS, gnu_is_strict_iso_c89(NULL, &flag));
  ASSERT_EQ(0, flag);
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_is_strict_iso_c89(&cfg, &flag));
  ASSERT_EQ(0, flag);
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_is_strict_iso_c89(&cfg, &flag));
  ASSERT_EQ(1, flag);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("int x = 1;\n"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(tree));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr(tree));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_ranges(tree));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types(tree));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
  {
    uint64_t hi = 0, lo = 0;
    const char *inf_t = NULL;
    char ebuf[32];
    struct gnu_standardizer_ctx_t tmp_gctx;
    cdd_cst_scope_env_t null_env;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_parse_bin_128_literal(NULL, 0, NULL, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_parse_bin_128_literal(NULL, 0, &hi, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_parse_bin_128_literal(NULL, 0, &hi, &lo));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_parse_bin_128_literal("0b1'01ULL", 9, &hi, &lo));
    ASSERT_EQ(5U, (unsigned int)lo);

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_eval_expr_type_scoped(NULL, NULL, NULL, 0, 0, NULL, 0, NULL));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_eval_expr_type_scoped(NULL, NULL, NULL, 0, 0, ebuf,
                                        sizeof(ebuf), &flag));
    memset(&null_env, 0, sizeof(null_env));
    memset(&tmp_gctx, 0, sizeof(tmp_gctx));
    tmp_gctx.sem_env = &null_env;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_eval_expr_type_scoped(
                                 &tmp_gctx, NULL, tree->base_tokens->tokens, 1,
                                 0, ebuf, sizeof(ebuf), &flag));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tree->base_tokens->tokens,
                                            tree->base_tokens->size, &inf_t));
  }
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("1 + 2"), &tree));
  {
    const char *inf_t = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_infer_type(tree->base_tokens->tokens, 3, &inf_t));
    ASSERT_STR_EQ("int", inf_t);
  }
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 2. MSVC Legacy golden: rdtsc/cpuid/bswap asm, builtins, void* & int128 */
  {
    const char *p1 =
        "#warning \"check legacy\"\n"
        "typedef int my_i32_t;\n"
        "int g_se = ({ int t = 4; t + 2; });\n"
        "struct WrapU { union { int u_a; long u_b; }; };\n"
        "int msvc_gold(void *vp, const void *cvp, int dyn) {\n"
        "  unsigned int lo = 0, hi = 0, eax = 0, ebx = 0, ecx = 0, edx = 0;\n";
    const char *p2 =
        "  unsigned long long v64 = 0b1000000000000000000000000000000000ULL;\n"
        "  long long s64 = 0b1011LL;\n"
        "  unsigned __int128 big = "
        "0b100000000000000000000000000000000000000000000000000000000000000000;"
        "\n"
        "  __int128 sa = 0, sb = 0;\n"
        "  __asm__ volatile(\"rdtsc\" : \"=a\"(lo), \"=d\"(hi));\n"
        "  __asm__(\"rdtsc\");\n";
    const char *p3 = "  __asm__(\"cpuid\" : \"=a\"(eax), \"=b\"(ebx), "
                     "\"=c\"(ecx), \"=d\"(edx) : \"a\"(1));\n"
                     "  __asm__(\"cpuid\" : : \"a\"(0));\n"
                     "  __asm__(\"bswapl %0\" : \"+r\"(eax));\n"
                     "  __asm__(\"bswapq %0\" : \"+r\"(v64));\n"
                     "  vp++; ++vp; cvp--; --cvp; vp += 4; cvp -= 2;\n"
                     "  vp = 2 + vp;\n";
    const char *p4 = "  sa += sb; sa -= sb; sa *= sb; sa /= sb; sa %= sb;\n"
                     "  sa &= sb; sa |= sb; sa ^= sb; sa <<= 2; big >>= 1;\n"
                     "  sa = -sb; big = ~big;\n"
                     "  sa = (sa * sb) ^ (sa << 1);\n"
                     "  if (sa <= sb || big != big) { ({ lo++; }); }\n";
    const char *p5 = "  int c1 = __builtin_choose_expr(dyn, 10, 20);\n"
                     "  int c2 = __builtin_types_compatible_p(my_i32_t, int);\n"
                     "  int ov = __builtin_sadd_overflow(1, 2, &c1) + "
                     "__builtin_usubll_overflow(4ULL, 1ULL, &v64);\n"
                     "  int bits = __builtin_parity(3) + __builtin_ffs(4) + "
                     "__builtin_clzll(8ULL) + __builtin_ctzll(8ULL) + "
                     "__builtin_popcountll(7ULL) + __builtin_bswap16(258);\n"
                     "  __builtin_prefetch(vp, 0, 3);\n"
                     "  return c1 + c2 + ov + bits + (int)s64;\n}\n";
    char full_src[3072];
    const char *fp = full_src;
    CDD_SNPRINTF(full_src, sizeof(full_src), "%s%s%s%s%s", p1, p2, p3, p4, p5);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.msvc_ver = 1310;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(fp), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#pragma message(\"warning: check legacy\")") != NULL);
    ASSERT(strstr(out, "__cdd_stmt_fn_0") != NULL);
    ASSERT(strstr(out, "#pragma warning(disable: 4201)") != NULL);
    ASSERT(strstr(out, "__rdtsc()") != NULL);
    ASSERT(strstr(out, "__cpuid(") != NULL);
    ASSERT(strstr(out, "UI64") != NULL);
    ASSERT(strstr(out, "I64") != NULL);
    ASSERT(strstr(out, "cdd_int128_neg") != NULL);
    ASSERT(strstr(out, "cdd_uint128_not") != NULL);
    ASSERT(strstr(out, "cdd_int128_shl") != NULL);
    ASSERT(strstr(out, "cdd_uint128_shr") != NULL);
    free(out);
    out = NULL;

#ifdef CDD_BUILD_TESTS
    {
      int k;
      for (k = 1; k <= 45; k++) {
        cdd_cst_tree_t *ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(fp), &ot));
        g_cdd_alloc_fail = k;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));
      }
    }
#endif
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 3. Strict ISO C89 golden: variadic macro call-site expansion, escape char
        ranges, forward computed gotos, and non-MSVC #warning */
  {
    const char *c89_a = "#warning plain_warn\n"
                        "#define LOGA(fmt, args...) call_log(fmt, ##args)\n"
                        "#define LOGB(fmt, ...) call_log(fmt, __VA_ARGS__)\n"
                        "#define LOGR(...) raw_log(__VA_ARGS__)\n"
                        "struct HasAnonU { union { int ua; }; };\n";
    const char *c89_b =
        "int c89_fn(int ch) {\n"
        "  void *lbl = &&fwd_lbl;\n"
        "  LOGA(\"only\");\n"
        "  LOGA(\"two\", 1);\n"
        "  LOGB(\"one\");\n"
        "  LOGB(\"more\", 2, 3);\n"
        "  LOGR(9);\n"
        "  switch (ch) {\n"
        "    case '\\a' ... '\\b': return 1;\n"
        "    case '\\t' ... '\\n': return 2;\n"
        "    case '\\v' ... '\\r': return 3;\n"
        "    case '\\e': case '\\\\': case '\\'': case '\\\"': case '\\?':\n"
        "    case '\\010' ... '\\011': case '\\z': return 4;\n"
        "    default: break;\n"
        "  }\n"
        "  goto *lbl;\n"
        "fwd_lbl:\n"
        "  return 0;\n"
        "}\n";
    char c89_src[1536];
    const char *cp = c89_src;
    CDD_SNPRINTF(c89_src, sizeof(c89_src), "%s%s", c89_a, c89_b);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(cp), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "/* #warning plain_warn */") != NULL);
    ASSERT(strstr(out, "call_log(\"only\")") != NULL);
    ASSERT(strstr(out, "call_log(\"two\", 1)") != NULL);
    ASSERT(strstr(out, "raw_log(9)") != NULL);
    ASSERT(strstr(out, "_cdd_anon_") != NULL);
    ASSERT(strstr(out, "__cdd_cgoto_dispatch") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 4. Modern MSVC golden */
  {
    const char *mod_src =
        "int mod_fn(char *d, const char *s) {\n"
        "  __builtin_memcpy(d, s, 4);\n"
        "  __builtin_memmove(d, s, 4);\n"
        "  __builtin_memset(d, 0, 4);\n"
        "  if ((int)__builtin_strlen(d) < 0) __builtin_trap();\n"
        "  return (int)__builtin_bswap64(1ULL);\n"
        "}\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(mod_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "memcpy(d, s, 4)") != NULL);
    ASSERT(strstr(out, "__debugbreak") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Unit test test_gnu_builtins_expr_types_complete_coverage.
 * @return Greatest test result.
 */
TEST test_gnu_builtins_expr_types_complete_coverage(void) {
  cdd_cst_tree_t *tc_tree = NULL;
  char *tc_out = NULL;
  cdd_transform_config_t tc_cfg;

  /* 1. Null and contextless entry points for builtins & inline asm */
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(NULL));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(NULL, NULL));
  {
    const char *ctx0_src =
        "int ctx0(int x) {\n"
        "  __asm__(\"yield\");\n"
        "  __asm__(\"\" : : : \"memory\");\n"
        "  return __builtin_ffs(x) + __builtin_constant_p(42) +\n"
        "         __builtin_constant_p(x) + (int)(long)__builtin_alloca(4);\n"
        "}\n";
    struct gnu_standardizer_ctx_t empty_gctx;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ctx0_src), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(tc_tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&empty_gctx, 0, sizeof(empty_gctx));
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("int k0 = 0;\n"), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS,
              gnu_standardize_builtins_ctx(tc_tree, &empty_gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;
  }

  /* 2a. Inline ASM variants across MSVC_MODERN, ISO_C89, and Default */
  {
    const char *a1 =
        "int asm_all(void) {\n"
        "  unsigned int lo = 0, hi = 0, ea = 0, eb = 0, ec = 0, ed = 0;\n"
        "  asm volatile(\"\" : : : \"memory\");\n"
        "  __asm __volatile__(\"pause\");\n"
        "  __asm__(\"yield\");\n"
        "  asm(\"rep; nop\");\n"
        "  __asm(\"rep;nop\");\n";
    const char *a2 =
        "  __asm__(\"rdtsc\" : \"=a\"(lo), \"=d\"(hi));\n"
        "  { __asm__(\"rdtsc\" : \"=a\"(lo), \"=d\"(hi)) }\n"
        "  __asm__(\"rdtsc\" : \"=a\"(lo));\n"
        "  __asm__(\"rdtsc\");\n"
        "  __asm__(\"cpuid\" : \"=a\"(ea), \"=b\"(eb), \"=c\"(ec), \"=d\"(ed)"
        " : \"a\"(1) : \"cc\");\n";
    const char *a3 = "  __asm__(\"cpuid\" : \"=a\"(ea) : \"a\"(0));\n"
                     "  __asm__(\"cpuid\" : \"=a\"(ea));\n"
                     "  __asm__(\"bswap %0\" : \"+r\"(ea));\n"
                     "  __asm__(\"cli\");\n"
                     "  { __asm__(\"cli\") }\n"
                     "  __asm__ goto(\"cli\" : : : \"memory\" : end_lbl);\n"
                     "  asm();\n"
                     "end_lbl:\n"
                     "  return (int)(lo + hi + ea + eb + ec + ed);\n}\n";
    char asm_buf[2048];
    const char *asm_p = asm_buf;
    CDD_SNPRINTF(asm_buf, sizeof(asm_buf), "%s%s%s", a1, a2, a3);

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(asm_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "_ReadWriteBarrier()") != NULL);
    ASSERT(strstr(tc_out, "_mm_pause()") != NULL);
    ASSERT(strstr(tc_out, "__rdtsc()") != NULL);
    ASSERT(strstr(tc_out, "__cpuid(") != NULL);
    ASSERT(strstr(tc_out, "!defined(_MSC_VER)") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    tc_cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(asm_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "((void)0)") != NULL);
    ASSERT(strstr(tc_out, "defined(__GNUC__)") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(asm_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "((void)0)") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;
  }

  /* 2b. Complete __builtin_* suite on MSVC_MODERN and ISO_C89 */
  {
    const char *b1 =
        "enum { BI_EC = 3 };\n"
        "typedef long bi_long_t;\n"
        "struct BiS { int a; int f; };\n"
        "int bi_fn(int x, unsigned int u, long sl, unsigned long ul,\n"
        "          long long sll, unsigned long long ull, char *d,\n"
        "          const char *s, size_t n) {\n"
        "  int arr[2] = { 1, 2 };\n"
        "  unsigned short u16 = 7;\n"
        "  int r = 0;\n";
    const char *b2 =
        "  r += __builtin_clz(u) + __builtin_clzl(ul) + __builtin_clzll(ull);\n"
        "  r += __builtin_ctz(u) + __builtin_ctzl(ul) + __builtin_ctzll(ull);\n"
        "  r += __builtin_ffs(x) + __builtin_ffsl(sl) + __builtin_ffsll(sll);\n"
        "  r += __builtin_popcount(u) + __builtin_popcountl(ul) +\n"
        "       __builtin_popcountll(ull);\n";
    const char *b3 =
        "  r += __builtin_parity(u) + __builtin_parityl(ul) +\n"
        "       __builtin_parityll(ull);\n"
        "  r += (int)__builtin_bswap16(u16) + (int)__builtin_bswap32(u) +\n"
        "       (int)__builtin_bswap64(ull);\n"
        "  r += __builtin_sadd_overflow(x, 1, &x) +\n"
        "       __builtin_saddl_overflow(sl, 1L, &sl) +\n"
        "       __builtin_saddll_overflow(sll, 1LL, &sll);\n";
    const char *b4 = "  r += __builtin_uadd_overflow(u, 1U, &u) +\n"
                     "       __builtin_uaddl_overflow(ul, 1UL, &ul) +\n"
                     "       __builtin_uaddll_overflow(ull, 1ULL, &ull);\n"
                     "  r += __builtin_ssub_overflow(x, 1, &x) +\n"
                     "       __builtin_ssubl_overflow(sl, 1L, &sl) +\n"
                     "       __builtin_ssubll_overflow(sll, 1LL, &sll);\n";
    const char *b5 = "  r += __builtin_usub_overflow(u, 1U, &u) +\n"
                     "       __builtin_usubl_overflow(ul, 1UL, &ul) +\n"
                     "       __builtin_usubll_overflow(ull, 1ULL, &ull);\n"
                     "  r += __builtin_smul_overflow(x, 2, &x) +\n"
                     "       __builtin_smull_overflow(sl, 2L, &sl) +\n"
                     "       __builtin_smulll_overflow(sll, 2LL, &sll);\n";
    const char *b6 = "  r += __builtin_umul_overflow(u, 2U, &u) +\n"
                     "       __builtin_umull_overflow(ul, 2UL, &ul) +\n"
                     "       __builtin_umulll_overflow(ull, 2ULL, &ull);\n"
                     "  r += __builtin_add_overflow(x, 1, &x) +\n"
                     "       __builtin_sub_overflow(ul, 1UL, &ul) +\n"
                     "       __builtin_mul_overflow(sll, 2LL, &sll) +\n"
                     "       __builtin_add_overflow(ull, 1ULL, &ull);\n";
    const char *b7 =
        "  if (x == -99) __builtin_unreachable();\n"
        "  if (x == -98) __builtin_trap();\n"
        "  __builtin_prefetch(d);\n"
        "  __builtin_prefetch(d, 0, 2);\n"
        "  r += __builtin_constant_p(42) + __builtin_constant_p(x);\n"
        "  r += __builtin_choose_expr(1, arr[0] + 1, arr[1] + 2);\n"
        "  r += __builtin_choose_expr(0, arr[0], arr[1]);\n"
        "  r += __builtin_choose_expr(x, 10, 20);\n";
    const char *b8 =
        "  r += __builtin_choose_expr(0x1, 3, 4) +\n"
        "       __builtin_choose_expr(0b0, 5, 6) +\n"
        "       __builtin_choose_expr(!0 + -1 + sizeof(int) + 'a' + BI_EC,\n"
        "                             7, 8);\n"
        "  r += __builtin_types_compatible_p(int, int) +\n"
        "       __builtin_types_compatible_p(int, long) +\n"
        "       __builtin_types_compatible_p(long, bi_long_t);\n";
    const char *b9 = "  r += (int)__builtin_offsetof(struct BiS, f);\n"
                     "  if (__builtin_alloca(n) != 0) {\n"
                     "    __builtin_memcpy(d, s, 4);\n"
                     "    __builtin_memset(d, 0, 4);\n"
                     "    __builtin_memmove(d, s, 4);\n"
                     "    r += (int)__builtin_strlen(d);\n"
                     "  }\n"
                     "  return r;\n}\n";
    char bi_buf[4096];
    const char *bi_p = bi_buf;
    CDD_SNPRINTF(bi_buf, sizeof(bi_buf), "%s%s%s%s%s%s%s%s%s", b1, b2, b3, b4,
                 b5, b6, b7, b8, b9);

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(bi_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "_alloca") != NULL);
    ASSERT(strstr(tc_out, "__assume(0)") != NULL);
    ASSERT(strstr(tc_out, "__debugbreak()") != NULL);
    ASSERT(strstr(tc_out, "((size_t)&(((struct BiS *)0)->f))") != NULL);
    ASSERT(strstr(tc_out, "__cdd_builtin_smul_overflow") != NULL);
    ASSERT(strstr(tc_out, "__cdd_builtin_umul_overflow") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    tc_cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(bi_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "alloca(n)") != NULL);
    ASSERT(strstr(tc_out, "abort()") != NULL);
    ASSERT(strstr(tc_out, "((void)0)") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;
  }

  /* 3. Expressions: fp/const void* arith, full __int128 ops, Elvis, anon,
        and __alignof on MSVC vs ISO_C89 */
  {
    const char *e1 =
        "struct Anon1 { struct { int a1; }; union { int a2; long a3; }; };\n"
        "struct Anon2 { struct { int b1; }; union { char b2; int b3; }; };\n"
        "int g_al_a = (int)__alignof(int);\n"
        "int g_al_b = (int)__alignof__(long);\n"
        "int expr_all(void (*fp)(void), const void *cvp, const void *cvp2,\n"
        "             int x, int y) {\n";
    const char *e2 = "  __int128 sa = 0, sb = 1, sc = 0;\n"
                     "  unsigned __int128 ua = 2, ub = 1, uc = 0;\n"
                     "  long pdiff;\n"
                     "  int cmp = 0, el1, el2, el3;\n"
                     "  fp = fp + 1; fp = 1 + fp; fp = fp - 1;\n"
                     "  cvp = cvp + 1; cvp = 1 + cvp; cvp = cvp - 1;\n"
                     "  pdiff = (long)(cvp - cvp2);\n";
    const char *e3 = "  fp += 2; fp -= 2; cvp += (1 + 1); cvp -= 2;\n"
                     "  fp++; ++fp; fp--; --fp;\n"
                     "  cvp++; ++cvp; cvp--; --cvp;\n"
                     "  sc = sa + sb; sc = sa - sb; sc = sa * sb;\n"
                     "  sc = sa / sb; sc = sa % sb;\n"
                     "  sc = sa & sb; sc = sa | sb; sc = sa ^ sb;\n"
                     "  sc = sa << 2; sc = sa >> 2;\n";
    const char *e4 = "  uc = ua + ub; uc = ua - ub; uc = ua * ub;\n"
                     "  uc = ua / ub; uc = ua % ub;\n"
                     "  uc = ua & ub; uc = ua | ub; uc = ua ^ ub;\n"
                     "  uc = ua << 2; uc = ua >> 2;\n"
                     "  cmp += (sa == sb); cmp += (sa != sb);\n"
                     "  cmp += (sa < sb); cmp += (sa <= sb);\n"
                     "  cmp += (sa > sb); cmp += (sa >= sb);\n";
    const char *e5 = "  cmp += (ua == ub); cmp += (ua != ub);\n"
                     "  cmp += (ua < ub); cmp += (ua <= ub);\n"
                     "  cmp += (ua > ub); cmp += (ua >= ub);\n"
                     "  sa += sb; sa -= sb; sa *= sb; sa /= sb; sa %= sb;\n"
                     "  sa &= sb; sa |= sb; sa ^= sb; sa <<= 2; sa >>= 2;\n"
                     "  ua += ub; ua -= ub; ua *= ub; ua /= ub; ua %= ub;\n"
                     "  ua &= ub; ua |= ub; ua ^= ub; ua <<= 2; ua >>= 2;\n";
    const char *e6 = "  sc = -sa; sc = ~sa; uc = -ua; uc = ~ua;\n"
                     "  if (sa) { cmp++; }\n"
                     "  if (ua) { cmp++; }\n"
                     "  while (sa) { break; }\n"
                     "  while (sa > sb) { break; }\n"
                     "  el1 = --x ?: y;\n"
                     "  el2 = (x = 1) ?: y;\n"
                     "  el3 = ++x ?: y;\n"
                     "  return cmp + el1 + el2 + el3 + (int)pdiff;\n}\n";
    char ex_buf[3584];
    const char *ex_p = ex_buf;
    CDD_SNPRINTF(ex_buf, sizeof(ex_buf), "%s%s%s%s%s%s", e1, e2, e3, e4, e5,
                 e6);

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    tc_cfg.msvc_ver = 1900;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ex_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "__alignof") != NULL);
    ASSERT(strstr(tc_out, "#pragma warning(disable: 4201)") != NULL);
    ASSERT(strstr(tc_out, "const char *") != NULL);
    ASSERT(strstr(tc_out, "const void *") != NULL);
    ASSERT(strstr(tc_out, "cdd_int128_mod") != NULL);
    ASSERT(strstr(tc_out, "cdd_int128_shr") != NULL);
    ASSERT(strstr(tc_out, "cdd_uint128_mod") != NULL);
    ASSERT(strstr(tc_out, "cdd_uint128_shr") != NULL);
    ASSERT(strstr(tc_out, "__cdd_cond_") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    tc_cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ex_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "_cdd_anon_") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;
  }

  /* 4a. Attributes & #warning across MSVC_LEGACY, ISO_C89, and Default C11 */
  {
    const char *t1 = "#warning \"quoted msg\"\n"
                     "#warning bare_msg\n"
                     "#  warning   spaced_msg   \n"
                     "__attribute__((unused)) int g_lead;\n"
                     "int g_al_def __attribute__((aligned));\n"
                     "int g_al_16 __attribute((aligned(16)));\n"
                     "int g_sec __attribute__((section(\".mysec\"))) = 1;\n"
                     "int g_wk __attribute__((weak)) = 2;\n"
                     "int g_us __attribute__((used)) = 3;\n";
    const char *t2 =
        "void fn_nr(void) __attribute__((noreturn));\n"
        "void fn_nr2(void) __attribute((noreturn));\n"
        "int fn_ni(int a) __attribute__((noinline)) { return a; }\n"
        "static int fn_ai0(void) __attribute__((always_inline)) { return 0; }\n"
        "static inline int fn_ai1(void) __attribute__((always_inline)) {\n"
        "  return 1;\n}\n";
    const char *t3 =
        "static __inline int fn_ai2(void) __attribute__((always_inline)) {\n"
        "  return 2;\n}\n"
        "static __inline__ int fn_ai3(void) __attribute__((always_inline)) {\n"
        "  return 3;\n}\n"
        "int fn_vd(void) __attribute__((visibility(\"default\"))) {\n"
        "  return 1;\n}\n"
        "int fn_vh(void) __attribute__((visibility(\"hidden\"))) {\n"
        "  return 2;\n}\n";
    const char *t4 =
        "int fn_wur(void) __attribute__((warn_unused_result)) { return 3; }\n"
        "void fn_f1(const char *fmt, ...)\n"
        "    __attribute__((format(printf, 1, 2)));\n"
        "void fn_f2(void (*cb)(int), const char *fmt, ...)\n"
        "    __attribute__((format(printf, 2, 3)));\n"
        "void fn_fs(const char *fmt, ...)\n"
        "    __attribute__((format(scanf, 1, 2)));\n"
        "void init_proto(void) __attribute__((constructor));\n"
        "void fini_proto(void) __attribute__((destructor));\n";
    char ty_buf[3072];
    const char *ty_p = ty_buf;
    CDD_SNPRINTF(ty_buf, sizeof(ty_buf), "%s%s%s%s", t1, t2, t3, t4);

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ty_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "#pragma message(\"warning: quoted msg\")") != NULL);
    ASSERT(strstr(tc_out, "#pragma message(\"warning: bare_msg\")") != NULL);
    ASSERT(strstr(tc_out, "__declspec(align(16))") != NULL);
    ASSERT(strstr(tc_out, "__declspec(allocate(\".mysec\"))") != NULL);
    ASSERT(strstr(tc_out, "__declspec(noreturn)") != NULL);
    ASSERT(strstr(tc_out, "__declspec(noinline)") != NULL);
    ASSERT(strstr(tc_out, "__forceinline") != NULL);
    ASSERT(strstr(tc_out, "__declspec(dllexport)") == NULL);
    ASSERT(strstr(tc_out, "_Check_return_") != NULL);
    ASSERT(strstr(tc_out, "_Printf_format_string_") != NULL);
    ASSERT(strstr(tc_out, ".CRT$XCU") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    tc_cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ty_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "/* #warning") != NULL);
    ASSERT(strstr(tc_out, "/* aligned(16) */") != NULL);
    ASSERT(strstr(tc_out, "/* noreturn */") != NULL);
    ASSERT(strstr(tc_out, "/* always_inline */") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ty_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "_Alignas(16)") != NULL);
    ASSERT(strstr(tc_out, "_Noreturn") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;
  }

  /* 4b. Binary literals (msvc_ver 1300 vs 1900), C23 typeof (msvc_ver 1940),
         and , ##args variadic macros under target_c89 = 1 */
  {
    const char *bin_src = "unsigned long long b1 = 0B1010'0101ULL;\n"
                          "unsigned long long b2 = 0b11ull;\n"
                          "long long b3 = 0b11ll;\n"
                          "long long b4 = 0B101LL;\n"
                          "int b5 = 0b110;\n";
    const char *tf_src = "int base_v = 7;\n"
                         "typeof(base_v) tv1 = 8;\n"
                         "__typeof__(base_v) tv2 = 9;\n";
    const char *vm_src = "#define VMA(fmt, args...) vm_fn(fmt, ##args)\n"
                         "#define VMB( fmt, rest) vm_fn(fmt, ## rest, 0)\n"
                         "int vm_entry(void) {\n"
                         "  VMA(\"a\");\n"
                         "  VMA(\"b\", 1, 2);\n"
                         "  VMB(\"c\");\n"
                         "  VMB(\"d\", 9);\n"
                         "  return 0;\n}\n";

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    tc_cfg.msvc_ver = 1300;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(bin_src), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "0xa5UI64") != NULL);
    ASSERT(strstr(tc_out, "0x3UI64") != NULL);
    ASSERT(strstr(tc_out, "0x3I64") != NULL);
    ASSERT(strstr(tc_out, "0x5I64") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    tc_cfg.msvc_ver = 1900;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(bin_src), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "0xa5ULL") != NULL);
    ASSERT(strstr(tc_out, "0x3ull") != NULL);
    ASSERT(strstr(tc_out, "0x3ll") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    tc_cfg.msvc_ver = 1940;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(tf_src), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "typeof(base_v)") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    tc_cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(vm_src), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "vm_fn(\"a\")") != NULL);
    ASSERT(strstr(tc_out, "vm_fn(\"b\", 1, 2)") != NULL);
    ASSERT(strstr(tc_out, "vm_fn(\"c\", 0)") != NULL);
    ASSERT(strstr(tc_out, "vm_fn(\"d\", 9, 0)") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;
  }

  /* 5. OOM / fault-injection sweeps across builtins, exprs, and types */
#ifdef CDD_BUILD_TESTS
  {
    const char *oom_bi1 = "struct OS { int f; };\n"
                          "int obi(int x, unsigned int u, char *p) {\n"
                          "  unsigned int lo = 0, hi = 0;\n"
                          "  __asm__ volatile(\"\" : : : \"memory\");\n"
                          "  __asm__(\"pause\");\n"
                          "  __asm__(\"rdtsc\" : \"=a\"(lo), \"=d\"(hi));\n"
                          "  __asm__(\"cpuid\" : \"=a\"(lo) : \"a\"(0));\n"
                          "  __asm__(\"bswap %0\" : \"+r\"(u));\n"
                          "  __asm__(\"cli\");\n";
    const char *oom_bi2 =
        "  if (x < -9) { __builtin_unreachable(); __builtin_trap(); }\n"
        "  __builtin_prefetch(p);\n"
        "  return __builtin_smul_overflow(x, 2, &x) +\n"
        "         __builtin_add_overflow(x, 1, &x) +\n"
        "         __builtin_choose_expr(1, 3, 4) +\n"
        "         __builtin_constant_p(x) +\n"
        "         __builtin_types_compatible_p(int, int) +\n"
        "         (int)__builtin_offsetof(struct OS, f) +\n"
        "         (int)(long)__builtin_alloca(4);\n}\n";
    const char *oom_ex = "struct OAnon { union { int u; }; };\n"
                         "int oex(void *vp, int x) {\n"
                         "  __int128 sa = 0, sb = 1;\n"
                         "  int r = (--x) ?: 2;\n"
                         "  vp++; ++vp; vp += 1; vp = vp + 1;\n"
                         "  sa += sb; sa = -sb; sa = sa + sb;\n"
                         "  return r + (int)__alignof__(int);\n}\n";
    const char *oom_ty1 =
        "#warning \"oom_w\"\n"
        "#define OVM(f, args...) ofn(f, ##args)\n"
        "int g_ov = 0b101ULL;\n"
        "int g_oa __attribute__((aligned(16)));\n"
        "int g_os __attribute__((section(\".s\"))) = 1;\n"
        "void o_nr(void) __attribute__((noreturn));\n"
        "int o_ni(void) __attribute__((noinline)) { return 0; }\n"
        "static inline int o_ai(void) __attribute__((always_inline)) {\n"
        "  return 1;\n}\n";
    const char *oom_ty2a =
        "#define OVM2(f, args...) printf(f, ##args)\r\n"
        "int o_vd(void) __attribute__((visibility(\"default\"))) {\n"
        "  return 2;\n}\n"
        "int o_wk __attribute__((weak)) = 0;\n"
        "int o_mx __attribute__((mode(XX))) = 0;\n"
        "int o_wr(void) __attribute__((warn_unused_result)) { return 1; }\n"
        "void o_fm(const char *p, ...) __attribute__((format(printf, 1, 2)));\n"
        "void o_ip(void) __attribute__((constructor));\n";
    const char *oom_ty2b =
        "__int128 o_bigb = "
        "0b10000000000000000000000000000000000000000000000000000000000000001;\n"
        "int o_b64 = 0b100000000000000000000000000000000LL;\n"
        "int o_arr[4]; typeof(o_arr) o_arr2;\n"
        "int o_m(void) { while (o_bigb < 0) {} OVM(\"a\", 1); "
        "return __builtin_choose_expr(0b1, 1, 2); }\n";
    char oom_bi_buf[1024];
    char oom_ty_buf[1536];
    const char *oom_cases[4];
    int oom_c89[4];
    size_t ci;
    int fi;

    CDD_SNPRINTF(oom_bi_buf, sizeof(oom_bi_buf), "%s%s", oom_bi1, oom_bi2);
    CDD_SNPRINTF(oom_ty_buf, sizeof(oom_ty_buf), "%s%s%s", oom_ty1, oom_ty2a,
                 oom_ty2b);
    oom_cases[0] = oom_bi_buf;
    oom_c89[0] = 0;
    oom_cases[1] = oom_ex;
    oom_c89[1] = 0;
    oom_cases[2] = oom_ty_buf;
    oom_c89[2] = 0;
    oom_cases[3] = oom_ty_buf;
    oom_c89[3] = 1;

    for (ci = 0; ci < 4; ci++) {
      memset(&tc_cfg, 0, sizeof(tc_cfg));
      if (oom_c89[ci]) {
        tc_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
        tc_cfg.target_c89 = 1;
      } else {
        tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
        tc_cfg.msvc_ver = 1300;
      }
      for (fi = 1; fi <= 30; fi++) {
        cdd_cst_tree_t *ot = NULL;

        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_gnu_alloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_gnu_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));

        ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_gnu_replace_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));

        ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_gnu_bld_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_gnu_bld_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));

        ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_cdd_alloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));

        ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_cdd_strdup_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_cdd_strdup_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));

        ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_cdd_cst_alloc_token_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_cdd_cst_alloc_token_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));

        ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_cdd_cst_realloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_cdd_cst_realloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));

        ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_cdd_cst_alloc_node_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_cdd_cst_alloc_node_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));
      }
    }
  }
#endif

  /* Focused edge cases and micro-OOM sweeps for builtins, expr, and types */
  {
    char long_asm[512];
    char pad_a[270];
    const char *micro_cases[] = {
        "void f(int n, int *p) { __builtin_unreachable( /* c */  ); "
        "__asm__(\"cli\"); __builtin_alloca(n); "
        "__builtin_add_overflow(1, 2, p); }\n",
        "void f(__int128 a, __int128 b) { __int128 c = ~a; "
        "for (; (~a), (a + b), 0; ) {} }\n",
        "const char *g_esc = \"\\e\"; "
        "__inline__ int f_ai(void) __attribute__((always_inline, deprecated)) "
        "{ return 0; }\n",
        "#define MV(f, a...) fn(f, ##a)\nvoid h(void) { MV(1, 2); }\n",
        "void f_vptr(void **pp, void *arr[2]) { "
        "*pp += (__extension__ 4); (__extension__ arr[0]) += 2; "
        "if ((*pp += 1)) {} }\n",
        "__attribute__((aligned(8))) int g_lead_al;\n"
        "void f_p_attr(int x __attribute__((unused)));\n"
        "int g_70 "
        "__attribute__((__custom_attribute_name_that_definitely_exceeds_sixty_"
        "four_characters_limit__));\n"
        "__attribute__((format(printf, 1, 2))) int g_fmt_lead;\n",
        "void f_fmt_hi(const char *s) __attribute__((format(printf, 5, 6)));\n"
        "void f_fmt_w(const char *s, ...) "
        "__attribute__((format(printf, 00000000000000001, 2)));\n"
        "int g_ctor_var __attribute__((constructor));\n"
        "int g_b_sfx = 0b1010uuuuuuuuuuuuuuuuuu;\n"
        "extern int ga_e, gb_e; int g_elv_top = (ga_e + gb_e) ?: 3;\n"
        "void f_elv_nest(int a, int b) { for (; (a + b) ?: 0; ) {} "
        "if ((__auto_type x = 1)) {} }\n"};
    size_t mi;
    int fi;
    cdd_cst_tree_t *mt = NULL;

    memset(pad_a, 'x', 262);
    pad_a[262] = '\0';
    CDD_SNPRINTF(long_asm, sizeof(long_asm),
                 "void f(void) { __asm__ goto (\"%s\" : : : : lbl); lbl: ; }\n",
                 pad_a);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(long_asm), &mt));
    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(mt, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

    /* Direct gnu_standardize_builtins for 0b1, empty choose_expr arg, wiped tok
     */
    mt = NULL;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "int x = __builtin_choose_expr(0 + 1, 2 + 3, 4) + "
                          "__builtin_choose_expr(0b1, 1, 2) + "
                          "__builtin_choose_expr(, 3, 4);\n"),
                      &mt));
    mt->base_tokens->tokens[6].length = 0;
    mt->base_tokens->tokens[10].length = 0;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(mt));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

    /* Empty root with unclosed call, unclosed struct {, and msvc_ver=1940 OOM
     */
    {
      cdd_cst_tree_t empty_tr;
      cdd_cst_node_t dummy_root;
      struct gnu_standardizer_ctx_t empty_gctx;
      cdd_transform_config_t iso_c89_cfg;
      memset(&empty_tr, 0, sizeof(empty_tr));
      memset(&dummy_root, 0, sizeof(dummy_root));
      memset(&empty_gctx, 0, sizeof(empty_gctx));
      memset(&iso_c89_cfg, 0, sizeof(iso_c89_cfg));
      iso_c89_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      iso_c89_cfg.target_c89 = 1;
      empty_tr.root = &dummy_root;
      empty_gctx.tree = &empty_tr;
      empty_gctx.config = &iso_c89_cfg;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_lexer_tokenize(az_span_create_from_str(
                                 "struct { int a; __builtin_add_overflow(1"),
                             &empty_tr.base_tokens));
      g_cdd_last_alloc_err =
          gnu_standardize_builtins_ctx(&empty_tr, &empty_gctx);
      g_cdd_last_alloc_err = gnu_standardize_expr_ctx(&empty_tr, &empty_gctx);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_lexer_free_token_list(empty_tr.base_tokens));

      mt = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str("__typeof__(int) y;\n"), &mt));
      memset(&tc_cfg, 0, sizeof(tc_cfg));
      tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      tc_cfg.msvc_ver = 1940;
      g_gnu_replace_fail = 1;
      g_cdd_last_alloc_err = cdd_transform_gnu(mt, &tc_cfg);
      g_gnu_replace_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

      mt = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str("void f(__int128 a, __int128 b) { "
                                            "a = a + (0 + b); }\n"),
                    &mt));
      mt->base_tokens->tokens[16].length = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(mt, &tc_cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));
    }

    for (mi = 0; mi < sizeof(micro_cases) / sizeof(micro_cases[0]); mi++) {
      memset(&tc_cfg, 0, sizeof(tc_cfg));
      if (mi == 3) {
        tc_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
        tc_cfg.target_c89 = 1;
      } else {
        tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
        tc_cfg.msvc_ver = 1300;
      }
      mt = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(micro_cases[mi]), &mt));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(mt, &tc_cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

#ifdef CDD_BUILD_TESTS
      for (fi = 1; fi <= 25; fi++) {
        mt = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(micro_cases[mi]), &mt));
        g_gnu_replace_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(mt, &tc_cfg);
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

        mt = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(micro_cases[mi]), &mt));
        g_gnu_malloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(mt, &tc_cfg);
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

        mt = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(micro_cases[mi]), &mt));
        g_cdd_alloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(mt, &tc_cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

        mt = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(micro_cases[mi]), &mt));
        g_cdd_cst_alloc_token_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(mt, &tc_cfg);
        g_cdd_cst_alloc_token_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

        mt = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(micro_cases[mi]), &mt));
        g_cdd_cst_realloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(mt, &tc_cfg);
        g_cdd_cst_realloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));
      }
#endif
    }
  }

  PASS();
}

/**
 * @brief Covers braceless `if`/`else`/`while`/`for`/`case` statement
 * expressions (with loop `break`/`continue`, `else if (({ ... }))`, and
 * discarded value), Elvis RHS pointer/array type inference & `case`/`else`
 * wrapping, `__builtin_cpu_supports`, and non-nested block macro headers.
 *
 * @return Greatest test result.
 */
TEST test_gnu_unroll_elvis_and_braceless_branches(void) {
  static const char *const k_lines[] = {
      "void do_void(void) {}\n",
      "int run_all(int c, const char *p_str) {\n",
      "  char arr_fb[4];\n",
      "  const char *r = 0;\n",
      "  int x = 0;\n",
      "  { int tag CUSTOM_FOR(x = 0; x < 1) { x++; } }\n",
      "  { (1 + int)x = 1; }\n",
      "  if ((x < c)) x = 1;\n",
      "  x += __builtin_cpu_supports(\"avx2\");\n",
      "  r = ext_unk_s(c) ?: \"lit\";\n",
      "  r = ext_unk_p(c) ?: p_str;\n",
      "  r = ext_unk_a(c) ?: arr_fb;\n",
      "  switch (c) {\n",
      "  case 1: r = ext_unk_c(c) ?: \"c1\"; break;\n",
      "  case 2: x = ({ int v2 = 2; v2; }); break;\n",
      "  default: ({ do_void(); }); break;\n",
      "  }\n",
      "  if (c > 9) r = p_str;\n",
      "  else r = ext_unk_e(c) ?: \"el\";\n",
      "  if (c == 1) ({ int d1 = 3; d1 + 1; });\n",
      "  else ({ for (; c < 0; ) { break; } do_void(); });\n",
      "  while (c > 100) ({ if (c == 101) break; c--; });\n",
      "  while (c > 200) x = ({ int wv = 1; wv; });\n",
      "  for (; c > 300; c--) x = ({ int fv = 2; fv; });\n",
      "  for (; c > 400; c--) ({ do_void(); });\n",
      "  if (c == 2) {\n",
      "    x = 2;\n",
      "  } else if (c == 3)\n",
      "    x = ({ int e3 = 3; e3; }) + ({ int e3b = 1; e3b; });\n",
      "  else if (({ int ch = (c == 4); ch; }) && (c == 4)) {\n",
      "    if (c) { x = 4; }\n",
      "  } else if (({ int ch2 = (c == 5); ch2; }))\n",
      "    x = 5;\n",
      "  else\n",
      "    ({ if (c < 0) return 0; });\n",
      "  ({ int disc = 7; disc; });\n",
      "  return x + (r != 0);\n",
      "}\n"};
  char src[2560];
  size_t li;
  size_t pos = 0;
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  for (li = 0; li < sizeof(k_lines) / sizeof(k_lines[0]); li++) {
    size_t ll = strlen(k_lines[li]);
    memcpy(src + pos, k_lines[li], ll);
    pos += ll;
  }
  src[pos] = '\0';

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  ASSERT(strstr(out, "const char * __cdd_cond_") != NULL);
  ASSERT(strstr(out, "(void)(") != NULL);
  ASSERT(strstr(out, "((void)__cdd_stmt_expr_") != NULL);
  free(out);

  /* Malformed/unterminated statement-expression sub-statement edge cases */
  {
    static const char *const k_edges[] = {
        "void f(int c) { if (1) {} else x = ({ int a = 1; a; }) }\n",
        "void f(int c) { if (1) {} else x = (({ int a = 1; a; })) }\n",
        "void f(int c) { if (1) {} else if (({ int a = 1; a; })) x = (1) }\n",
        "void f(int c) { (if (1) {} else if (({ int a = 1; a; })) x = 1) }\n",
        ("void f(int c) { if (1) {} else if (({ int a = 1; a; })) { x = 1; } "
         "else x = ({ int b = 2; b; }); }\n")};
    size_t ei;
    for (ei = 0; ei < sizeof(k_edges) / sizeof(k_edges[0]); ei++) {
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_edges[ei]), &tree));
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    }
  }

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 1800; fk++) {
      cdd_c_error_t grc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      g_cdd_step_fail = fk;
      grc = cdd_transform_gnu(tree, &cfg);
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (grc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 1200; fk++) {
      cdd_c_error_t grc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      g_cdd_alloc_fail = fk;
      grc = cdd_transform_gnu(tree, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (grc == CDD_C_SUCCESS)
        break;
    }
    /* Targeted micro fault-injection sweeps for cpu_supports, elvis, braceless
     */
    {
      static const char *const k_micro[] = {
          "int f(void) { return __builtin_cpu_supports(\"sse2\"); }\n",
          "const char *f(const char *p) { return ext_fn(1) ?: p; }\n",
          "void f(int c) { if (c) ({ 1 + 2; }); }\n"};
      size_t mi;
      cdd_c_error_t grc;
      for (mi = 0; mi < 3; mi++) {
        for (fk = 1; fk <= 600; fk++) {
          int rem_s;
          tree = NULL;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro[mi]), &tree));
          g_cdd_step_fail = fk;
          grc = cdd_transform_gnu(tree, &cfg);
          rem_s = g_cdd_step_fail;
          g_cdd_step_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          if (grc == CDD_C_SUCCESS && rem_s > 0)
            break;
        }
        for (fk = 1; fk <= 160; fk++) {
          tree = NULL;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro[mi]), &tree));
          g_cdd_alloc_fail = fk;
          grc = cdd_transform_gnu(tree, &cfg);
          g_cdd_alloc_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          if (grc == CDD_C_SUCCESS)
            break;
        }
        for (fk = 1; fk <= 10; fk++) {
          tree = NULL;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro[mi]), &tree));
          g_gnu_find_fail = fk;
          grc = cdd_transform_gnu(tree, &cfg);
          g_gnu_find_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          if (grc == CDD_C_SUCCESS)
            break;
        }
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Covers remaining GNU standardizer branches across `\e` escapes,
 * `for(;;)` nested-fn disambiguation, empty `{}` contexts, cast-as-lvalue
 * prefixes, Elvis `else` wrapping, `void` return forms, `_Pragma` / BSD
 * attributes / `aligned(sizeof(...))`, and `else if (({ ... }))` unrolling.
 *
 * @return Greatest test result.
 */
TEST test_gnu_zero_patch_branch_completion(void) {
  static const char *const k_snips[] = {
      /* 1. gnu_standardizer.c L140 `for (;;)` without `=` & cleanup top-level
            `break;` with `num_ctrl == 0` */
      "void cln_fn(int *p) { (void)p; }\n"
      "void outer_for_inf(void) {\n"
      "  __attribute__((cleanup(cln_fn))) int cx = 0;\n"
      "  for (;;) { break; }\n"
      "  if (cx) break;\n"
      "}\n",
      /* 2. gnu_standardizer_ranges.c empty `{}` after `else`, `}`, `do`, 2-char
            struct tag, `(x) {}` at token 0, and unbalanced `) {}` */
      "(x) {}\n", "void ) {}\n",
      "struct S2 {};\n"
      "void range_empty_ctx(int c) {\n"
      "  if (c) {} else {}\n"
      "  { {} }\n"
      "  do {} while (0);\n"
      "}\n",
      /* 3. gnu_standardizer_expr.c cast-as-lvalue prefixes, Elvis with child
            block before `else` and non-semi tail, void return variants, and
            `void *` `+` then `-` */
      "typedef int _my_i_t;\n"
      "int ext_i(void);\n"
      "void v_helper(void) {}\n"
      "void *v_ptr_fn(void) { return (void *)0; }\n"
      "struct RBox { int v; } rbox_fn(void) { struct RBox r = {0}; return r; "
      "}\n",
      "typedef int _my_i_t;\n"
      "int ext_i(void);\n"
      "void v_helper(void) {}\n"
      "void (paren_void_fn)(int c) {\n"
      "  int x = 0;\n"
      "  int *p = &x, *q = &x, *r = &x;\n"
      "  void *vp = &x;\n"
      "  if (c) {} (int *)p = q;\n"
      "lbl: (_my_i_t *)p = q;\n"
      "  x = 1, (int *)p = q;\n"
      "  r = (int *)p = q;\n"
      "  if ((1 + 2)x == 0) {}\n"
      "  if (c) { x = 1; } else p = ext_i() ?: q;\n"
      "  if (ext_i() ?: 1) { x = 2; }\n"
      "  vp = vp + 4 - 2;\n"
      "  if (r && vp) return (v_helper());\n"
      "}\n",
      "void ret_eof(void) { return v_helper()",
      "void knr_like() { return; }\n"
      "(bad_fn)(void) { return 1; }\n",
      /* 4. gnu_standardizer_types.c `aligned(...)`, `_Pragma`, `__packed`,
            `__aligned`, `__dead2`, `\e` escapes */
      "__packed int g_pack_tok0;\n"
      "_Pragma(\"comment(user, \\\"a\\\\b\\\")\")\n"
      "_Pragma(\"pack()\")\n"
      "__attribute__((aligned(12345678901234567890123456789012345))) int "
      "a_big;\n"
      "__attribute__((aligned(sizeof))) int a_sz1;\n"
      "__attribute__((aligned(sizeof[2]))) int a_sz2;\n",
      "__attribute__((aligned(sizeof(struct "
      "VeryLongStructTypeNameExceedingSixtyFourBytesInBufferCapacityTest)))) "
      "int a_sz_long;\n"
      "__attribute__((aligned(MY_ALIGN_A + MY_ALIGN_B + MY_ALIGN_C + "
      "MY_ALIGN_D + MY_ALIGN_E + MY_ALIGN_F + MY_ALIGN_G))) int a_dyn_long;\n"
      "struct A0 { int x; } __aligned(0);\n"
      "void die_c89(void) __dead2;\n"
      "const char *ge = \"\\\\e\\e[31m\\x1b\";\n"
      "char gec = '\\e';\n",
      "struct PackEof { int x; } __packed", "struct Pack6 { int x; } PACKED;",
      "struct PackNo8 { int x; } notpack8;",
      "struct PackNo6 { int x; } notpk6;", "struct AlEof1 { int x; } __aligned",
      "struct AlEof2 { int x; } __aligned 4;",
      "struct AlEof3 { int x; } __aligned((16)", "__attribute__((aligned((16",
      "_Pragma", "_Pragma(", "_Pragma(123)", "_Pragma(\"hi\" extra)",
      /* 5. gnu_standardizer_unroll.c token-0 `({ ... })`, braceless no-semi,
            `[0] = ({ ... })`, `else if (({ ... }))` chains, post-`}` `({ })` */
      "({ 1; });\n", "({ 1; })",
      "void unroll_edges(int c, int *arr) {\n"
      "  if (c) ({ 1 });\n"
      "  if (({ int _h = c; { int _b = 1; _h += _b; } _h; })) arr[0] = 1;\n"
      "  arr[0] = ({ int _v = 2; _v; });\n"
      "  if (c) arr[0] = (1) + ({ int _w = 3; _w; });\n"
      "  if (c == 0) {\n"
      "    arr[0] = 0;\n"
      "  } else if (({ int _e1 = c; _e1 > 0; }))\n"
      "    arr[0] = (1 + arr[0]);\n"
      "  else if ((c < -1)) {\n"
      "    { arr[0] = 2; }\n"
      "  } else\n"
      "    arr[0] = 3;\n"
      "  if (c == 9) {} else ({ arr[0] = 4; });\n"
      "  { { arr[0] = 5; } ({ int _af = 6; _af; }); }\n"
      "}\n",
      "void unroll_trunc1(int c) { if (0) {} else if (({ int x = c; x; }) }",
      "void unroll_trunc2(int c) { if (0) {} else if (({ int x = c; x; })) { { "
      "int a = 1; } } }",
      "void unroll_trunc3(int c) { if (0) {} else if (({ int x = c; x; })) y = "
      "1 }",
      "void unroll_trunc4(int c) { if (0) {} else if (({ int x = c; x; })) }",
      "void unroll_trunc5(int c) { if (0) {} else if (({ int x = c; x; })) ) ; "
      "}",
      "void unroll_trunc6(int c) { if (c) y = ({ int x = c; x; }) }",
      "void unroll_trunc7(int c) { if (c) (y = ({ int x = c; x; })) }",
      "void unroll_trunc8(int c) { if (0) {} else if (({ int x = c; x; })) y = "
      "1; else if }",
      "void unroll_trunc9(int c) { if (0) {} else if (({ int x = c; x; })) y = "
      "1; else if ( }",
      "void unroll_trunc10(int c) { if (0) {} else if (({ int x = c; x; })) { "
      "y = 1; } else }",
      "__packed struct LeadPack0 { char a; };\n", "int __aligned",
      "int _Pragma;\n_Pragma(\"/* \\\" \\\\ \\t */\")\n",
      "int g_al1 __attribute__((aligned(ALIGNO)));\n"
      "int g_al2 __attribute__((aligned(sizeof(int) * 2)));\n"
      "int g_al3 __attribute__((aligned(sizeof(struct "
      "very_long_struct_tag_name_exceeding_sixty_four_bytes_limit_here))));\n"
      "int g_al4 __aligned(sizeof(size_t));\n"
      "int g_al5 __aligned(sizeof(double));\n",
      "struct { int x; } *ret_anon_ptr_fn(void) { return 0; }\n"
      "void g_vfn(void);\n"
      "void noexcept fn_noex_pre(void) { return g_vfn(); }\n"
      "void f_ret_unterm(void) { return g_vfn()) }\n",
      "int ext_elv_fn(void);\n"
      "void expr_and_ranges_edges(char *p, char *q, int c) {\n"
      "  { int a = 1; (void)a; } {}\n"
      "  ((char *)p = q);\n"
      "  (char * __unused)p = q;\n"
      "  (char * _Pragma(\"pack()\"))p = q;\n"
      "  (__extension__ char *)p = q;\n"
      "  if (c) { c = 1; } else c = ext_elv_fn() ?: 2;\n"
      "  switch (c) { case 1: c = ~0 + noexcept + (ext_elv_fn() ?: 2); break; "
      "}\n"
      "}\n",
      "void unroll_more_edges1(int c, int *arr) {\n"
      "  if (noexcept) c = ({ 1; });\n"
      "  if (sizeof(struct { int a; })) c = ({ 1; });\n"
      "  (void)0, c = ({ 2; });\n"
      "  struct { int a; } (*fp)(void) = ({ (void *)0; });\n"
      "  if (c) c = ({ 1; }) + arr[0];\n"
      "  if (c) c = ({ 1; }) + 0 { int z_sbd = 1; (void)z_sbd; }\n"
      "  (void)fp;\n"
      "}\n",
      "void unroll_more_edges2(int c) {\n"
      "  int k;\n"
      "  if (c) for (k = ({ 0; }); k < 1; k++) { int z = 1; (void)z; }\n"
      "  if (0) {} else if (({ 1; })) for (k = 0; k < 1; k++) { int w = 1; "
      "(void)w; }\n"
      "  { ({ 1; }); ({ 2; }); { int q = 0; (void)q; } ({ 3; }); lbl_u: ({ 4; "
      "}); }\n"
      "}\n",
      "void unroll_lone_break(void) { break; }\n"};
  size_t si, mi;
  {
    cdd_cst_tree_t *t_null = NULL;
    cdd_transform_config_t cfg_vla_fb;
    size_t saved_u, trim_u;
    if (cdd_cst_parse(az_span_create_from_str(
                          "void f(int n) { while (1) { int a[n]; break; } }\n"),
                      &t_null) == CDD_C_SUCCESS &&
        t_null) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(t_null, NULL));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(t_null));
    }
    memset(&cfg_vla_fb, 0, sizeof(cfg_vla_fb));
    cfg_vla_fb.fallback_vla_to_malloc = 1;
    t_null = NULL;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "void f(int n) { while (1) { int a[n]; break; } }\n"
                          "void f2(int n) { int outer_v[n]; { return; } }\n"),
                      &t_null));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(t_null, &cfg_vla_fb));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(t_null));

    /* GCC-16 branch completion: aligned(sizeof(void*)) on non-MSVC, >256-char
       `_Pragma`, `_mm_pause`/`((void)0)` inside `({ ... })`, loop/switch/
       continue inside `({ ... });`, top-level `)`/`(x)` before `({ ... });`,
       and `for`/`MACR5` braceless `({ ... })` headers */
    {
      char long_prag[360];
      size_t pk;
      static const char *const k_gcc_br[] = {
          "struct AlP { int x; } __attribute__((aligned(sizeof(void *))));\n",
          "void fp(void) { ({ __asm__ __volatile__(\"pause\"); }); "
          "({ __asm__ __volatile__(\"\" : : : \"memory\"); }); }\n",
          "void fl(int c) {\n"
          "  int x = 0;\n"
          "  if (c) ({ while (0) { break; } });\n"
          "  if (c) ({ do { break; } while (0); });\n"
          "  if (c) ({ switch (c) { default: break; } });\n"
          "  while (c) if (c) ({ continue; });\n"
          "  for (; c; ) ({ c = 0; });\n"
          "  MACR5(1) ({ c = 0; });\n"
          "  foo(1) ({ c = 0; });\n"
          "  for (; c; ) x = ({ 1; });\n"
          "  MACR5(1) x = ({ 1; });\n"
          "  foo(1) x = ({ 1; });\n"
          "  (void)x;\n"
          "}\n",
          "_Pragma(\"GCC diagnostic push\")\n"
          "_Pragma(\"clang diagnostic pop\")\n"
          "_Pragma(\"G\")\n"
          "_Pragma(\"GCCX\")\n"
          "_Pragma(\"clangX\")\n",
          "#define GN_MAC(v) (v)\n"
          "void *fn_nest_and_lbl(int c) {\n"
          "#pragma p\n"
          "  {}\n"
          "  if GN_MAC(c) { c = 1; }\n"
          "  switch (c) { case GN_MAC(1): { c = 2; break; } }\n"
          "  if (c == 77) return &&unseen_ret;\n"
          "  {\n"
          "    void *p = &&lbl;\n"
          "    void *qp = (&&unseen_paren);\n"
          "    void *q = (c ? &&unseen1 : &&unseen2);\n"
          "    int r = (1 && lbl) || ((c) && lbl) || (c && lbl);\n"
          "    (void)qp; (void)q; (void)r;\n"
          "  lbl:\n"
          "    if (c > 9) goto *p;\n"
          "  }\n"
          "  return 0;\n"
          "}\n",
          ") ({ int a = 1; a; });\n",
          "(c) ({ int a = 1; a; });\n",
          "int UNDECL_ELV(int);\n"
          "void f_elvis_and_amp(int *p) {\n"
          "  static double sx = UNDECL_ELV_NO_DECL(1) ?: 2.0;\n"
          "  double dx = UNDECL_ELV_NO_DECL(1) ?: 2.0;\n"
          "  int *vp = &*p + ({ int z = 0; z; });\n"
          "  int y = 1 |+2 + ({ int z = 1; z; });\n"
          "  if (sx > 0.0 || dx > 0.0 || y > 0 || vp != 0) y = 0;\n"
          "}\n"};
      size_t gi, gm;
      memcpy(long_prag, "_Pragma(\"", 9);
      for (pk = 0; pk < 270; pk++)
        long_prag[9 + pk] = 'p';
      memcpy(long_prag + 279, "\")\nint gp_x;\n", 14);
      long_prag[292] = '\0';
      for (gm = 0; gm < 3; gm++) {
        cdd_transform_config_t gcfg;
        cdd_cst_tree_t *gt = NULL;
        memset(&gcfg, 0, sizeof(gcfg));
        gcfg.target_profile = (gm == 0)
                                  ? CDD_TARGET_PROFILE_MSVC_LEGACY
                                  : (gm == 1 ? CDD_TARGET_PROFILE_WATCOM
                                             : CDD_TARGET_PROFILE_ISO_C99);
        gcfg.target_c89 = 1;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(long_prag), &gt));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(gt, &gcfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(gt));
        for (gi = 0; gi < sizeof(k_gcc_br) / sizeof(k_gcc_br[0]); gi++) {
          gt = NULL;
          if (cdd_cst_parse(az_span_create_from_str(k_gcc_br[gi]), &gt) ==
                  CDD_C_SUCCESS &&
              gt) {
            ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(gt, &gcfg));
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(gt));
          }
        }
      }
    }

    /* Trim inside second `else if (` to cover `sk < total` on `ipd > 0` */
    t_null = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(
                      "void f(int c) { if (0) {} else if (({ int x = c; x; })) "
                      "c = 1; else if (c > 0) c = 2; }"),
                  &t_null));
    saved_u = t_null->base_tokens->size;
    for (trim_u = 1; trim_u <= 10 && trim_u < saved_u; trim_u++) {
      cdd_cst_tree_t *tu2 = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str(
                  "void f(int c) { if (0) {} else if (({ int x = c; x; })) "
                  "c = 1; else if (c > 0) c = 2; }"),
              &tu2));
      tu2->base_tokens->size = saved_u - trim_u;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tu2, &cfg_vla_fb));
      tu2->base_tokens->size = saved_u;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tu2));
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(t_null));
  }
  for (mi = 0; mi < 5; mi++) {
    cdd_transform_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    if (mi == 0) {
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
      cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    } else if (mi == 1) {
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      cfg.target_c89 = 1;
    } else if (mi == 2) {
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.target_c89 = 1;
    } else if (mi == 3) {
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.target_c99 = 1;
    } else {
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    }
    for (si = 0; si < sizeof(k_snips) / sizeof(k_snips[0]); si++) {
      cdd_cst_tree_t *tree = NULL;
      if (cdd_cst_parse(az_span_create_from_str(k_snips[si]), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        cdd_c_error_t grc = cdd_transform_gnu(tree, &cfg);
        ASSERT(grc == CDD_C_SUCCESS || grc == CDD_C_ERROR_PARSE);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      }
    }
  }
  PASS();
}

/**
 * @brief Concatenates up to two C snippet parts, runs `cdd_transform_gnu`, and
 * emits the transformed output for assertions.
 *
 * @param[in] part1 First half of input GNU C source snippet.
 * @param[in] part2 Optional second half of input GNU C source snippet.
 * @param[in] cfg Transformer configuration.
 * @param[out] out_str Heap-allocated emitted output string.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static cdd_c_error_t run_gnu_test_snippet(const char *part1, const char *part2,
                                          const cdd_transform_config_t *cfg,
                                          char **out_str) {
  cdd_cst_tree_t *tree = NULL;
  cdd_c_error_t rc;
  size_t l1 = strlen(part1);
  size_t l2 = part2 ? strlen(part2) : 0;
  char full[2048];
  *out_str = NULL;
  memcpy(full, part1, l1);
  if (l2 > 0)
    memcpy(full + l1, part2, l2);
  full[l1 + l2] = '\0';
  rc = cdd_cst_parse(az_span_create_from_str(full), &tree);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_transform_gnu(tree, cfg);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
  }
  rc = cdd_cst_emit(tree, out_str);
  return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
}

/**
 * @brief Unit test for Watcom macro expansion, `##` pasting, prototype skip,
 * and `__func__` pooled-token variadic expansion without UB pointer math.
 *
 * @return Greatest test result.
 */
TEST test_gnu_watcom_macros_and_magic_func(void) {
  cdd_transform_config_t cfg;
  char *out = NULL;
  cdd_c_error_t rc;
  const char *s1;
  const char *s2;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  cfg.target_c89 = 1;

  /* 1a: Variadic macro with pooled __func__ replacement */
  s1 = "#define cant_happen(format, ...) r_fatal(format, __VA_ARGS__)\n"
       "void r_fatal(const char *fmt, ...);\n"
       "void f(void) {\n"
       "  cant_happen(\"%s\", __func__);\n"
       "  cant_happen(\"%s %d\", __func__, 7);\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "r_fatal(\"%s\", \"f\")") != NULL);
  ASSERT(strstr(out, "r_fatal(\"%s %d\", \"f\", 7)") != NULL);
  ASSERT(strstr(out, "cant_happen(\"%s\"") == NULL);
  free(out);

  /* 1b: Multi-arg substitution ZVINIT & INC */
  s1 = "#define ZVINIT(flags, num, ptr) {(flags), (double)(num), {(ptr)}}\n"
       "#define INC(idx, inc) ((idx) = ((idx) + (inc)) & 0xff)\n"
       "struct zvalue { int f; double n; struct { void *p; } u; };\n"
       "static struct zvalue u = ZVINIT(0, 0.0, 0);\n"
       "void g(int x, int step) { INC(x, step); }\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "{(0), (double)(0.0), {(0)}}") != NULL);
  ASSERT(strstr(out, "((x) = ((x) + (step)) & 0xff)") != NULL);
  ASSERT(strstr(out, "struct zvalue") != NULL);
  ASSERT(strstr(strstr(out, "struct zvalue"), "(num)") == NULL);
  ASSERT(strstr(strstr(out, "struct zvalue"), "(ptr)") == NULL);
  ASSERT(strstr(strstr(out, "struct zvalue"), "(inc)") == NULL);
  free(out);

  /* 1b: ## token pasting and # stringification */
  s1 = "#define ALLOC(name) (act_##name*)alloc(sizeof(act_##name))\n"
       "#define STR(x) #x\n"
       "typedef struct { int v; } act_foo;\n"
       "void *alloc(unsigned long n);\n"
       "void *h(const char **sp) {\n"
       "  *sp = STR(hi \"there\");\n"
       "  return ALLOC(foo);\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "(act_foo*)alloc(sizeof(act_foo))") != NULL);
  ASSERT(strstr(out, "\"hi \\\"there\\\"\"") != NULL);
  free(out);

  /* 1b: Function prototype declarator must NEVER be macro-expanded */
  s1 = "#define pw_encrypt(clear, salt, cleanup) pw_encrypt(clear, salt)\n"
       "extern char *pw_encrypt(const char *clear, const char *salt, "
       "int cleanup);\n"
       "char *call_pw(const char *a, const char *b) {\n"
       "  return pw_encrypt(a, b, 1);\n"
       "}\n";
  s2 = "#undef pw_encrypt\n"
       "char *pw_encrypt(const char *clear, const char *salt, "
       "int cleanup) { return (char *)clear; }\n";
  rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "extern char *pw_encrypt(const char *clear, const char "
                     "*salt, int cleanup);") != NULL);
  ASSERT(strstr(out, "return pw_encrypt(a, b)") != NULL);
  ASSERT(strstr(out, "pw_encrypt(a, b, 1)") == NULL);
  free(out);

  /* 1b + 3: DECODER(et_type, MAP({{...}})) followed by file-scope typedef */
  s1 = "#define MAP(...) __VA_ARGS__\n"
       "#define DECODER(name, values) \\\n"
       "  /* keep */ static char *name(int type) { \\\n"
       "    struct {int v; char *s;} a[] = values; return a[0].s; }\n"
       "DECODER(et_type, MAP({{0,\"NONE\"},\n{1,\"REL\"}}))\n"
       "typedef int (*FnPtr)(int, int);\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "static char *et_type(int type)") != NULL);
  ASSERT(strstr(out, "{{0,\"NONE\"},") != NULL);
  ASSERT(strstr(out, "typedef int (*FnPtr)(int, int);") != NULL);
  ASSERT(strstr(out, "__cdd_stmt_expr") == NULL);
  free(out);

  PASS();
}

/**
 * @brief Unit test for `CDD_BI_INLINE` builtin shims and `#define` memory
 * barrier rewriting across MSVC and OpenWatcom/C89 targets.
 *
 * @return Greatest test result.
 */
TEST test_gnu_builtin_shims_and_define_barrier(void) {
  cdd_transform_config_t cfg;
  char *out = NULL;
  cdd_c_error_t rc;
  const char *bi_p1 =
      "#define barrier() asm volatile (\"\":::\"memory\")\n"
      "#define mb_full() __asm__ __volatile__ (\"\" : : : \"memory\")\n"
      "int f_bi(unsigned int u, unsigned long long ull, int a, int *rp,\n"
      "         unsigned int *urp) {\n"
      "  int r = __builtin_ctz(u) + __builtin_clz(u) + __builtin_ffs(a) +\n"
      "          __builtin_popcount(u) + __builtin_parity(u) +\n"
      "          (int)__builtin_bswap16(1) + (int)__builtin_bswap32(u) +\n"
      "          (int)__builtin_bswap64(ull);\n";
  const char *bi_p2 = "  r += __builtin_add_overflow(a, 1, rp);\n"
                      "  r += __builtin_sub_overflow(a, 1, rp);\n"
                      "  r += __builtin_mul_overflow(a, 2, rp);\n"
                      "  r += __builtin_add_overflow(u, 1U, urp);\n"
                      "  r += __builtin_mul_overflow(u, 2U, urp);\n"
                      "  barrier();\n"
                      "  return r;\n"
                      "}\n";

  /* MSVC target */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.msvc_ver = 1930;
  rc = run_gnu_test_snippet(bi_p1, bi_p2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "#if defined(_MSC_VER) || defined(__WATCOMC__)") != NULL);
  ASSERT(strstr(out, "#define CDD_BI_INLINE __inline") != NULL);
  ASSERT(strstr(out, "static CDD_BI_INLINE") != NULL);
  ASSERT(strstr(out, "static __inline__") == NULL);
  ASSERT(strstr(out, "#define barrier() _ReadWriteBarrier()") != NULL);
  ASSERT(strstr(out, "#define mb_full() _ReadWriteBarrier()") != NULL);
  ASSERT(strstr(out, "asm volatile") == NULL);
  free(out);

  /* OpenWatcom target */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  cfg.target_c89 = 1;
  rc = run_gnu_test_snippet(bi_p1, bi_p2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "#if defined(_MSC_VER) || defined(__WATCOMC__)") != NULL);
  ASSERT(strstr(out, "#define CDD_BI_INLINE __inline") != NULL);
  ASSERT(strstr(out, "static CDD_BI_INLINE") != NULL);
  ASSERT(strstr(out, "static __inline__") == NULL);
  ASSERT(strstr(out, "#define barrier() ((void)0)") != NULL);
  ASSERT(strstr(out, "#define mb_full() ((void)0)") != NULL);
  ASSERT(strstr(out, "asm volatile") == NULL);
  free(out);

  PASS();
}

/**
 * @brief Unit test for `IDENT({ ... })` disambiguation and GNU statement
 * expression `({ ... })` lowering across `#ifdef`, `else if`, `?:`, `&&`/`||`,
 * `while`, `switch`/`case`, `__typeof__`, and 64-bit types.
 *
 * @return Greatest test result.
 */
TEST test_gnu_stmt_expr_disambig_and_lowering(void) {
  cdd_transform_config_t cfg;
  char *out = NULL;
  cdd_c_error_t rc;
  const char *s1;
  const char *s2;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.msvc_ver = 1930;

  /* 3: IDENT({ ... }) macro/call brace argument disambiguation */
  s1 = "#define MAP(...) __VA_ARGS__\n"
       "#define DECODER(name, values) static char *name(int type) { "
       "struct {int v; char *s;} a[] = values; return a[0].s; }\n"
       "DECODER(et_type, MAP({{0,\"NONE\"},\n{1,\"REL\"}}))\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "MAP({{0,\"NONE\"},") != NULL);
  ASSERT(strstr(out, "__cdd_stmt_expr") == NULL);
  free(out);

  /* 4a: __typeof, __typeof__, and __extension__ ({ ... }) */
  s1 = "long f_ty(long a) {\n"
       "  __typeof(a) b = a;\n"
       "  __typeof__(a) c = __extension__ ({ __typeof__(b) t = b; t + 1; });\n"
       "  return c;\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "__typeof") == NULL);
  ASSERT(strstr(out, "__extension__") == NULL);
  ASSERT(strstr(out, "long b = a;") != NULL);
  free(out);

  /* 4b: #endif newline boundary, split #ifdef/#endif, and short-circuit && */
  s1 = "int add_ovf(long *p, int a, int b);\n"
       "int f_pp(int a, int x, int suppressint) {\n"
       "#if 1\n"
       "  a++;\n"
       "#endif\n"
       "  if (({ int y = a; y; })) a = 0;\n"
       "  if (x) {\n"
       "#ifdef NOTYET\n"
       "    goto alloc;\n"
       "  } else {\n"
       "  alloc:\n"
       "#endif\n"
       "    ({ suppressint++; 0; });\n"
       "  }\n";
  s2 = "#ifdef FOO\n"
       "  ({ suppressint++; 0; });\n"
       "#endif\n"
       "  {\n"
       "    long nplus = 0;\n"
       "    if (!add_ovf(&nplus, a, x) &&\n"
       "        !({ long c = nplus + 1; if (c > 9) c = 0; c; }))\n"
       "      return 1;\n"
       "  }\n"
       "  return suppressint;\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "#endifint") == NULL);
  ASSERT(strstr(out, "#endif{") == NULL);
  ASSERT(strstr(out, "long nplus") != NULL);
  ASSERT(strstr(out, "long nplus") < strstr(out, "nplus + 1"));
  free(out);

  /* 4c & 4d: Multiple stmt-exprs in one statement + else if (...) */
  s1 = "int fn(int v);\n"
       "int f_multi(int k) {\n"
       "  if (k == 0) k = 1;\n"
       "  else if (fn(({ int x = 1; x; }))) k = 2;\n"
       "  else if (fn(({ int z = 0; if (k) z = 3; z; }))) k = 4;\n";
  s2 = "  if ((!({ int a = 1; a; })) || ({ int b = 2; if (k) b = 0; b; }))\n"
       "    return ({ int c = 1; if (k) c = 2; c; }) +\n"
       "           ({ int d = 3; if (k) d = 4; d; });\n"
       "  return k;\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "_0int") == NULL);
  ASSERT(strstr(out, "| |") == NULL);
  ASSERT(strstr(out, "& &") == NULL);
  ASSERT(strstr(out, "k = 1;\n  else") != NULL ||
         strstr(out, "k = 1; else") != NULL);
  free(out);

  /* 4e & 4f: ?: ternary, while pure ({} & {continue;}) & impure, switch/case,
   * and 64-bit size_t / pointer return types */
  s1 = "typedef unsigned long size_t;\n"
       "int xfork(void); int vfork(void);\n"
       "size_t f_loops(int mmu, int c1, int c3, unsigned char *buf,\n"
       "               int pos, int sw) {\n"
       "  int pid = mmu ? xfork() : ({ int p = vfork(); p; });\n"
       "  while (c1 && ({ unsigned char x = buf[pos]; x == 32; }) &&\n"
       "         c3) { continue; }\n"
       "  while (c1 &&\n"
       "         ({ unsigned char y = buf[pos]; y == 9; })) {}\n";
  s2 = "  int inl = c1 ? xfork() : ({ int a = 0; if (c1) a = 7; a; });\n"
       "  while (c1 && ({ int r = 0; if (buf[pos]) r = 1; r; })) {\n"
       "    pos += inl;\n"
       "  }\n"
       "  switch (sw) {\n"
       "  case 1:\n"
       "    pid += ({ int q = pos + 1; if (q > 5) q = 5; q; });\n"
       "    break;\n"
       "  default:\n"
       "    break;\n"
       "  }\n"
       "  return ({ size_t sz = sizeof(size_t) + (size_t)pid;\n"
       "            if (sz == 0) sz = 1; sz; });\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "{ 0 }") == NULL);
  ASSERT(strstr(out, "__cdd_stmt_fn_") == NULL);
  ASSERT(strstr(out, "static case") == NULL);
  ASSERT(strstr(out, "for (;;)") != NULL);
  ASSERT(strstr(out, "size_t __cdd_stmt_expr_") != NULL);
  free(out);

  PASS();
}

/**
 * @brief Unit test for GNU Elvis pointer types, `return void_expr;`, attributes
 * & pragmas (`_Noreturn`, `C4646`/`C4141`/`C2485`, `aligned`, `.CRT$XCU`
 * `push_macro("read")`, `visibility`, packed sub-byte bitfields, `#pragma
 * unroll`, `__alignof__`), `gnu_is_real_nested_fn`, and `void *` pointer math.
 *
 * @return Greatest test result.
 */
TEST test_gnu_elvis_void_return_attrs_and_vptr(void) {
  cdd_transform_config_t cfg;
  char *out = NULL;
  cdd_c_error_t rc;
  const char *s1;
  const char *s2;

  /* 5: Elvis pointer inference */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.msvc_ver = 1930;
  s1 = "void *newlocale(int m, const char *loc, void *base);\n"
       "void *uselocale(void *loc);\n"
       "const char *prefix(const char *s, const char *p);\n"
       "struct E { char *args; };\n";
  s2 = "const char *f_elvis(const char *s, struct E *ep) {\n"
       "  const char *opt = prefix(s, \"a\") ?: prefix(s, \"b\");\n"
       "  uselocale(newlocale(0, \"C.UTF-8\", 0) ?:\n"
       "            newlocale(0, \"en_US.UTF-8\", 0));\n"
       "  return opt ?: (ep->args ?: \"\");\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "int __cdd_cond_") == NULL);
  ASSERT(strstr(out, "const char * __cdd_cond_") != NULL ||
         strstr(out, "const char *__cdd_cond_") != NULL);
  ASSERT(strstr(out, "void * __cdd_cond_") != NULL ||
         strstr(out, "void *__cdd_cond_") != NULL);
  free(out);

  /* 6 & 7b: return void_expr in void functions + C4646/C4141/C2485 */
  s1 = "#define noinline __attribute__((noinline))\n"
       "void error_msg(char *fmt, ...);\n"
       "int puts(const char *s);\n"
       "static int sh_open_fail(int) __attribute__((__noreturn__));\n";
  s2 = "static __attribute__((__always_inline__)) inline void fast_fn(void) "
       "{}\n"
       "noinline void f_vr(int x) { if (x) return error_msg(\"bad\"); }\n"
       "void g_vr(void) { return (void)puts(\"hi\"); }\n";
  rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "error_msg(\"bad\"); return;") != NULL);
  ASSERT(strstr(out, "(void)puts(\"hi\"); return;") != NULL);
  ASSERT(strstr(out, "noreturn") == NULL);
  ASSERT(strstr(out, "__forceinline") != NULL);
  ASSERT(strstr(out, "__forceinline  inline") == NULL);
  ASSERT(strstr(out, "__forceinline inline") == NULL);
  ASSERT(strstr(out, "__declspec(__declspec") == NULL);
  ASSERT(strstr(out, "__declspec(noinline) void f_vr") != NULL);
  free(out);

  /* 7a: --target-msvc=iso-c99 _Noreturn never trailing */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
  cfg.target_c99 = 1;
  s1 = "void exraise(int) __attribute__((__noreturn__));\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, ") _Noreturn") == NULL);
  ASSERT(strstr(out, "__attribute__") == NULL);
  free(out);

  /* 7c, 7d, 7e, 7f, 7g under MSVC */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.msvc_ver = 1930;
  s1 = "typedef __attribute__((__aligned__(1))) unsigned int u32;\n"
       "typedef struct __attribute__((aligned(64))) { int x; } IOThread;\n"
       "__attribute__((aligned(64))) unsigned long fn_al(void);\n"
       "#if 1\n"
       "int g_pre;\n"
       "#endif\n"
       "__attribute__((noinline)) void after_endif(void);\n"
       "__attribute__((visibility(\"default\"))) int pub_fn(void);\n"
       "__attribute__((constructor)) static void my_ctor(void) {}\n";
  s2 = "typedef struct __attribute__((__packed__)) kvBits {\n"
       "  unsigned a:2;\n"
       "  unsigned b:1;\n"
       "  unsigned c:5;\n"
       "} kvBits;\n"
       "int f_p(void) {\n"
       "  int i, s = 0;\n"
       "#pragma unroll\n"
       "  for (i = 0; i < 4; i++) s += i;\n"
       "  return s + (int)__alignof__(double);\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "_Alignas") == NULL);
  ASSERT(strstr(out, "#endif__declspec") == NULL);
  ASSERT(strstr(out, "dllexport") == NULL);
  ASSERT(strstr(out, "#pragma push_macro(\"read\")") != NULL);
  ASSERT(strstr(out, "#undef read") != NULL);
  ASSERT(strstr(out, "#pragma pop_macro(\"read\")") != NULL);
  ASSERT(strstr(out, "unsigned char a:2;") != NULL);
  ASSERT(strstr(out, "unsigned char b:1;") != NULL);
  ASSERT(strstr(out, "unsigned char c:5;") != NULL);
  ASSERT(strstr(out, "#pragma unroll") == NULL);
  ASSERT(strstr(out, "__alignof(double)") != NULL);
  free(out);

  /* 7c (default C11 aligned on typedef/struct/fn) & 7g (Watcom __alignof__) */
  memset(&cfg, 0, sizeof(cfg));
  s1 = "typedef __attribute__((__aligned__(1))) unsigned int u32;\n"
       "typedef struct __attribute__((aligned(64))) { int x; } IOThread;\n"
       "__attribute__((aligned(64))) unsigned long fn_al(void);\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "_Alignas") == NULL);
  free(out);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  cfg.target_c89 = 1;
  s1 = "int f_ow(void) {\n"
       "  int i, s = 0;\n"
       "#pragma unroll\n"
       "  for (i = 0; i < 4; i++) s += i;\n"
       "  return s + (int)__alignof__(double);\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "#pragma unroll") == NULL);
  ASSERT(strstr(out, "__alignof__") == NULL);
  ASSERT(strstr(out, "_Alignof") == NULL);
  free(out);

  /* 8a & 8b: gnu_is_real_nested_fn rejections + genuine void* arithmetic only
   */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.msvc_ver = 1930;
  s1 = "typedef unsigned long uintptr_t;\n"
       "typedef unsigned long uint64_t;\n"
       "extern uint64_t (*getMonotonicUs)(void);\n"
       "void *f_8(int a, int b, void **values, int pos,\n"
       "          uint64_t start, void *vp) {\n"
       "  void **p2 = values + pos;\n"
       "  uint64_t dt = getMonotonicUs() - start;\n";
  s2 = "  void *sent = ((void *)(uintptr_t)-1);\n"
       "  void *vp2 = vp + 4;\n"
       "  while likely(a < b) { a++; }\n"
       "fail:\n"
       "  LOOP_MACRO(a, b) { b--; }\n"
       "  (void)p2; (void)dt; (void)vp2;\n"
       "  return sent;\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "while likely(a < b)") != NULL);
  ASSERT(strstr(out, "LOOP_MACRO(a, b)") != NULL);
  ASSERT(strstr(out, "values + pos") != NULL);
  ASSERT(strstr(out, "getMonotonicUs() - start") != NULL);
  ASSERT(strstr(out, "((void *)(uintptr_t)-1)") != NULL);
  ASSERT(strstr(out, "((void *)((char *)(vp) + (4)))") != NULL);
  free(out);

  PASS();
}

/**
 * @brief Covers Wave 02 C++ empty-method qualifiers, LLP64 `*l` builtin
 * promotion, multi-token `((void *)p)` arithmetic, 10+-digit decimal 64-bit
 * integer suffixes, and ternary Mode-1 braceless-`if` statement expressions.
 *
 * @return Greatest test result.
 */
TEST test_gnu_wave02_cxx_quals_builtins_vptr_s64_and_unroll(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  cdd_c_error_t rc;

  /* 1. C++ method qualifiers before empty `{}` in `gnu_standardizer_ranges.c`
   */
  {
    static const char *const k_rng_cases[] = {
        "const {}",
        "struct S { void f1() const & noexcept override final {} void f2() "
        "volatile && {} };\n"};
    size_t ri;
    for (ri = 0; ri < 2; ri++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_rng_cases[ri]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_ranges(tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, ri == 0 ? "{ 0 }" : "{}") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 1b. Pre-merged `((void *)p)` and `((const void *)p)` single tokens */
  {
    static const char k_pre_vp[] =
        "int f_pvp(char *p) { return (VP_TOK + 1) != (CVP_TOK + 2); }\n";
    size_t ti;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_pre_vp), &tree));
    for (ti = 0; ti < tree->base_tokens->size; ti++) {
      cdd_token_t *tk = &tree->base_tokens->tokens[ti];
      if (tk->length == 6 && memcmp(tk->start, "VP_TOK", 6) == 0) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  replace_token_with_text(tree, tk, CDD_TOKEN_OTHER,
                                          "((void *)p)", 11));
      } else if (tk->length == 7 && memcmp(tk->start, "CVP_TOK", 7) == 0) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  replace_token_with_text(tree, tk, CDD_TOKEN_OTHER,
                                          "((const void *)p)", 17));
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. LLP64 `__builtin_*l` 64-bit operand promotion + multi-token `((void
     *)p)`
        + 10+-digit decimal 64-bit literals + `#ifdef` macro skip */
  {
    const char *s1 = "#ifdef OPT_M\n"
                     "#define SKIP_SIMPLE(a) ((a) + 1)\n"
                     "#define KEEP_VAR(a, ...) fn_v(a, ##__VA_ARGS__)\n"
                     "#define KEEP_BR(a) { int _z = (a); (void)_z; }\n"
                     "#endif\n"
                     "#endif\n"
                     "typedef unsigned long long uint64_t;\n"
                     "typedef unsigned long long size_t;\n"
                     "typedef long long ptrdiff_t;\n"
                     "typedef long long intptr_t;\n"
                     "typedef long long off_t;\n"
                     "int fn_v(int a, ...);\n";
    const char *s2_a =
        "long long f_b64(long long ll_v, uint64_t u64_v, size_t sz_v,\n"
        "                ptrdiff_t pd_v, intptr_t ip_v, off_t off_v,\n"
        "                int i_v, char *p) {\n"
        "  void *v1 = ((void *)p) + 1;\n"
        "  const void *v2 = ((const void *)p) + 2;\n"
        "  long long k1 = 5000000000;\n"
        "  long long k2 = 2147483648;\n";
    const char *s2_b =
        "  long long k3 = 1000000000;\n"
        "  long long k4 = 1234567890L;\n"
        "  int b = __builtin_clzl(ll_v) + __builtin_ctzl(u64_v) +\n"
        "          __builtin_ffsl(off_v) + __builtin_popcountl(sz_v) +\n"
        "          __builtin_parityl(pd_v) + __builtin_clzl(ip_v) +\n"
        "          __builtin_clzl(i_v);\n"
        "  KEEP_VAR(1);\n"
        "  return k1 + k2 + k3 + k4 + b + (v1 != v2);\n"
        "}\n";
    char s2[1024];
    CDD_SNPRINTF(s2, sizeof(s2), "%s%s", s2_a, s2_b);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    ASSERT(strstr(out, "5000000000LL") != NULL);
    ASSERT(strstr(out, "2147483648LL") != NULL);
    ASSERT(strstr(out, "(char *)(((void *)p)) + (1)") != NULL);
    ASSERT(strstr(out, "(const char *)(((const void *)p)) + (2)") != NULL);
    free(out);
    out = NULL;

    /* Legacy `msvc_ver = 1300` -> `I64`, `msvc_ver = 0` `MSVC_LEGACY`, `WATCOM`
       + AWM, and `ISO_C89` (`gnu_expand_c89_macros`) */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.msvc_ver = 1300;
    rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    ASSERT(strstr(out, "5000000000I64") != NULL);
    free(out);
    out = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    free(out);
    out = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    free(out);
    out = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;
    rc = run_gnu_test_snippet(
        "#ifndef OPT_IFN\n#define SK_IFN(a) ((a) + 2)\n#endif\n", s2, &cfg,
        &out);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    free(out);
    out = NULL;

    rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    free(out);
    out = NULL;

#ifdef CDD_BUILD_TESTS
    {
      int fk;
      static const char k_b64_short[] =
          "typedef long long size_t;\n"
          "int fb(size_t s, char *p) {\n"
          "  long long k = 5000000000;\n"
          "  unsigned long long ku = 18446744073709551615;\n"
          "  void *v = ((void *)p) + 1;\n"
          "  return __builtin_clzl(s) + __builtin_ffsll(s) + (int)(k + ku) + "
          "(v != 0);\n"
          "}\n";
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.msvc_ver = 1920;
      for (fk = 1; fk <= 1500; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_b64_short), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_gnu(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 300; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_b64_short), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_gnu(tree, &cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
    }
#endif
  }

  /* 3. Ternary Mode-1 braceless-`if` statement expression, `#ifdef`-embedded
        `has_child_block == 0` statement expressions, and `const` type strip */
  {
    static const char k_tern_se[] =
        "int f_tern(int c, int *p) {\n"
        "  const int kc = 3;\n"
        "  int *const kp = p;\n"
        "  int r1 = ({ const int ic = kc; ic; });\n"
        "  int *r2 = ({ int * const ip = kp; ip; });\n"
        "  int r3 = 0\n"
        "#ifdef A\n"
        "  + ({ int pa = 1; pa; })\n"
        "#endif\n"
        "  ;\n"
        "  int r4 = 0\n"
        "#ifdef A\n"
        "  + ({ int pb = 1; while (0) {} pb; })\n"
        "#endif\n"
        "  ;\n"
        "  return c ? r1 + r3 + r4 + (r2 != 0) : ({ int a = 0; if (c) a = 5; "
        "if (c) a += 2; a; });\n"
        "}\n"
        "void f_vr(void) { return ({ while (0) {} }); }\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_tern_se), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "? (void)(") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

#ifdef CDD_BUILD_TESTS
    {
      int fk;
      for (fk = 1; fk <= 250; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_tern_se), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_gnu(tree, &cfg);
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
      for (fk = 1; fk <= 250; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_tern_se), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_gnu(tree, &cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
      for (fk = 1; fk <= 350; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_tern_se), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_gnu(tree, &cfg);
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
    }
#endif
  }

  /* 4. Conditional duplicate `#define` guard in `gnu_expand_c89_macros` */
  {
    static const char k_dup_def_a[] =
        "#define   \n"
        "# define x 1\n"
        "#\tdefine\tother_mac 2\n"
        "#define nest_msg2(...) ((void)0)\n"
        "#define nest_msg_x(...) ((void)0)\n"
        "#if TEST_DEBUG\n"
        "#define nest_msg(...) do { bad_depth++; } while (0)\n"
        "#define obj_dup(...) do { bad_obj++; } while (0)\n";
    static const char k_dup_def_b[] =
        "#define once_blk(...) do { ok_once++; } while (0)\n"
        "#else\n"
        "#define nest_msg(...) ((void)0)\n"
        "#define obj_dup\n"
        "#endif\n"
        "int f_dup_def(void) {\n"
        "  int ok_once = 0;\n"
        "  nest_msg(1);\n"
        "  once_blk(1);\n"
        "  return ok_once;\n"
        "}\n";
    char k_dup_def[640];
    CDD_SNPRINTF(k_dup_def, sizeof(k_dup_def), "%s%s", k_dup_def_a,
                 k_dup_def_b);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_dup_def), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "nest_msg(1);") != NULL);
    ASSERT(strstr(out, "do { ok_once++; } while (0);") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Unbalanced `{`/`}` and `(`/`)` macro bodies (FreeBSD `uname.c`
       `NATIVE_SYSCTL2_GET` + `NATIVE_SET` pattern) must not be expanded in
       isolation under Watcom/C89 */
    {
      static const char k_unbal_a[] =
          "#define LIT_DELIM(x) ((x) ? \"{\\\"(\" : (int)'}')\n"
          "#define UNBAL_RB(x) } (x)\n"
          "#define UNBAL_RP(x) ) (x)\n"
          "#define UNBAL_LP(x) ((x)\n"
          "#define NATIVE_GET(var) static void native_##var(void) { int m[] = "
          "{ 1 }; (void)m;\n";
      static const char k_unbal_b[] =
          "#define NATIVE_SET return; } struct __hack\n"
          "NATIVE_GET(sysname) {\n"
          "} NATIVE_SET;\n"
          "int f_unbal_chk(int v) { (void)LIT_DELIM(v); return 0; }\n"
          "#define UNCL_Q(x) \"abc\\";
      char k_unbal[640];
      CDD_SNPRINTF(k_unbal, sizeof(k_unbal), "%s%s", k_unbal_a, k_unbal_b);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_unbal), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "NATIVE_GET(sysname)") != NULL);
      ASSERT(strstr(out, "NATIVE_SET;") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 5. Builtins long edge-cases, fused const-void-ptr, unroll `*const`,
        computed-goto `&&label` boundary tokens, and `#ifdef` while-cond */
  {
    static const char k_gs_e1[] =
        "#define V_NL(f, a...) p(f, ##a)\n"
        "#ifdef C_MAC\n"
        "#define cp_m(a, b) fn_cp(a , ## b)\n"
        "#define blk_m(a) do { (void)(a); } while (0)\n"
        "#endif\n"
        "#define CVP_M(x) ((const void *)(x))\n"
        "void ) f_bad_rp(void) { return g(); }\n"
        "void ((*(*f_fp2(void))(int)))(int) { return 0; }\n";
    static const char k_gs_e2[] =
        "void (*f_ret_vfp(void))(void) { return 0; }\n"
        "void f_v_ret_br(void) { return { 1 }; return (); }\n"
        "int f_bclz(long x) {\n"
        "  void *fp = (void *)&__builtin_clzl;\n"
        "  long long n1 = 1000000000;\n"
        "  unsigned long long n2 = 10000000000000000000;\n"
        "  return __builtin_clzl() + __builtin_clzl(x, 1) + (fp != 0) + "
        "(int)(n1 + n2);\n"
        "}\n";
    static const char k_gs_e3[] =
        "int f_cgoto_ext(int c, int *arr, const char *p) {\n"
        "  void *tbl[2] = { &&L1, &&L2 };\n"
        "  int b = ('a' && c) + (\"s\" && c) + (arr[0] && c) + ((c) && 1);\n"
        "  int *const kpc = arr;\n"
        "  int *r_kpc = ({ int *const ic = kpc; ic; });\n"
        "  const void *cv = CVP_M(p) + 1;\n"
        "  if (c) L1: b++; else L2: b--;\n"
        "#ifdef CG_PP\n  L3: b++;\n#endif\n"
        "  goto *tbl[c & 1];\n"
        "  return b + (r_kpc != 0) + (cv != 0);\n"
        "}\n";
    static const char k_gs_e4[] =
        "int f_wh_pp(int n) {\n"
        "  int s = __extension__ ({ int e = 1; e; });\n"
        "  const int r1 = ({ while (0) {} undecl_f1(); });\n"
        "  int * const r2 = ({ while (0) {} undecl_f2(); });\n"
        "  int *const r3 = ({ while (0) {} undecl_f3(); });\n";
    static const char k_gs_e5[] =
        "#ifdef SP_BLK\n"
        "  if (1) {\n"
        "    s += ({ int a = 1; a; });\n"
        "    while (({ int k = n--; while (0) {} k; }) > 0) s++;\n"
        "#else\n"
        "  if (0) {\n"
        "#endif\n"
        "  }\n"
        "  if (n > 0) ({ int d = 1; while (0) {} s += d; })\n"
        "  if (n > 1) s += ({ int d2 = 1; while (0) {} d2; });\n"
        "  return s + r1 + (r2 != 0) + (r3 != 0);\n"
        "}\n";
    char gs_all[2200];
    char gs_45[900];
    CDD_SNPRINTF(gs_45, sizeof(gs_45), "%s%s", k_gs_e4, k_gs_e5);
    CDD_SNPRINTF(gs_all, sizeof(gs_all), "%s%s%s%s", k_gs_e1, k_gs_e2, k_gs_e3,
                 gs_45);

    /* NULL config run */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("#define V_NL(f, a...) p(f, ##a)\n"
                                          "long long g_nl = 5000000000;\n"),
                  &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Standard non-MSVC config on 10-digit literal */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_DEFAULT;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("long long g_st = 5000000000;\n"),
                      &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Watcom + MSVC runs on `gs_all` */
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(gs_all), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.msvc_ver = 1920;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(gs_all), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "static __attribute__((always_inline))\n"
                                "  inline int nl_ai_fn(void) { return 1; }\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "__forceinline") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Standalone fused `((const void *)` without `void *` token pair, and
       synthetic unclosed `__builtin_clzl(` */
    {
      size_t ti;
      cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(
                            "#define CVP_ONLY(x) ((const void *)(x))\n"
                            "const char *f_cvpo(const char *p) { "
                            "return (const char *)(CVP_ONLY(p) + 1); }\n"),
                        &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
      cfg.msvc_ver = 1920;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "int f_uclz(long x) { return __builtin_clzl(x); }\n"),
                    &tree));
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].length == 14 &&
            memcmp(tree->base_tokens->tokens[ti].start, "__builtin_clzl", 14) ==
                0) {
          tree->base_tokens->tokens[ti + 3].kind = CDD_TOKEN_SEMICOLON;
          break;
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str("__builtin_clzl"), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Split-brace `!has_child_block`, ternary `is_braceless_if` edge forms,
       LHS decl kinds, `#ifdef` stack overflow, and void-return delimiters */
    {
      static const char k_split_se[] =
          "int f_split_se(int x) {\n"
          "  int a = (0\n#ifdef F_SPL\n"
          "  + ({ __typeof__(int) t = 1; t + x; })\n"
          "  );\n"
          "  while (({ __typeof__(int) w = 1; if (a) a -= w; a > 0; })) a--;\n"
          "  if (x) ({ a + 1; });\n"
          "  ({ if (x) a = 2; a + 1; });\n"
          "  ({ });\n#endif\n"
          "  return a;\n}\n";
      static const char k_unr_ext_a[] =
          "#else\n#endif\n"
          "return 0;\n"
          "int unk_se_a(void); struct SGs unk_se_b(void);\n"
          "__int128 unk_se_c(void); int unk_se_d(void);\n"
          "struct SGs { int v; };\n"
          "void f_top_ve(void) { return (__typeof__(int))0, (void)0; }\n"
          "void MY_STAR_AT((int *)) f_at_st(void) {}\n"
          "void f_ve3(int *p) { return (void)p[0]; }\n"
          "void f_ve4(void) { return (void)(struct SGs){0}.v; }\n"
          "void f_ve5(void) { return rp_mut_tok; }\n"
          "int (*f_fp_ret(int a))(int *(*cb)(void)) { (void)a; return 0; }\n";
      static const char k_unr_ext_b1[] =
          "int f_unr_lhs(int x) {\n"
          "  unsigned __typeof__(int) tv = ({ unk_se_a(); });\n"
          "  struct SGs sv = ({ unk_se_b(); });\n"
          "  __int128 iv = ({ unk_se_c(); });\n"
          "  int av[1] = ({ 0; });\n"
          "  __auto_type au = ({ unk_se_d(); });\n"
          "  int mt = x ?\n    1 :\n    ({ if (x) tv = 2; tv; });\n"
          "  public: tv = x && ({ if (x) tv = 5; tv; });\n";
      static const char k_unr_ext_b2[] =
          "  int t1 = x ? ({ if ((x)) tv = 3; tv; }) : 0;\n"
          "  int t2 = x ? ({ if; 1; }) : 0;\n"
          "  int t3 = x ? ({ if x + 1 + 2; 1; }) : 0;\n"
          "  int t4 = x ? ({ if () tv = 1; 1; }) : 0;\n"
          "  int t5 = x ? ({ if (x); 1; }) : 0;\n"
          "  int t6 = x ? ({ if (uncl_mut_tok) tv = 1; 1; }) : 0;\n"
          "  if (x) ; else tv = ({ if (x) tv = 4; tv + 1; });\n"
          "  return tv + sv.v + (int)iv + av[0] + au + mt + t1 + t2 + t3 + t4 "
          "+ t5 + t6;\n"
          "}\n";
      char unr_b_only[768];
      char unr_buf[2400];
      size_t up = 0;
      int pi;
      CDD_SNPRINTF(unr_b_only, sizeof(unr_b_only), "%s%s", k_unr_ext_b1,
                   k_unr_ext_b2);
      for (pi = 0; pi < 18; pi++) {
        up += (size_t)CDD_SNPRINTF(unr_buf + up, sizeof(unr_buf) - up,
                                   "#ifdef PP_%d\n", pi);
      }
      for (pi = 0; pi < 18; pi++) {
        up += (size_t)CDD_SNPRINTF(unr_buf + up, sizeof(unr_buf) - up,
                                   "#endif\n");
      }
      CDD_SNPRINTF(unr_buf + up, sizeof(unr_buf) - up, "%s%s", k_unr_ext_a,
                   unr_b_only);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_split_se), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(unr_buf), &tree));
      {
        size_t mti;
        for (mti = 0; mti + 1 < tree->base_tokens->size; mti++) {
          if (tree->base_tokens->tokens[mti].length == 10 &&
              memcmp(tree->base_tokens->tokens[mti].start, "rp_mut_tok", 10) ==
                  0) {
            tree->base_tokens->tokens[mti].kind = CDD_TOKEN_RPAREN;
          } else if (tree->base_tokens->tokens[mti].length == 12 &&
                     memcmp(tree->base_tokens->tokens[mti].start,
                            "uncl_mut_tok", 12) == 0) {
            tree->base_tokens->tokens[mti + 1].kind = CDD_TOKEN_RBRACKET;
          }
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
#ifdef CDD_BUILD_TESTS
      {
        int fk;
        for (fk = 1; fk <= 400; fk++) {
          int rem = 0;
          cdd_c_error_t frc;
          tree = NULL;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_split_se), &tree));
          g_cdd_step_fail = fk;
          frc = cdd_transform_gnu(tree, &cfg);
          rem = g_cdd_step_fail;
          g_cdd_step_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          if (frc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 120; fk++) {
          int rem = 0;
          cdd_c_error_t frc;
          tree = NULL;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f_wl_se(int x) { while (x) x = ({ if (x) "
                                "x = 2; x + 1; }); }\n"),
                            &tree));
          g_cdd_step_fail = fk;
          frc = cdd_transform_gnu(tree, &cfg);
          rem = g_cdd_step_fail;
          g_cdd_step_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          if (frc == CDD_C_SUCCESS && rem > 0)
            break;
        }
      }
#endif
    }

#ifdef CDD_BUILD_TESTS
    {
      int fk;
      for (fk = 1; fk <= 420; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(gs_45), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_gnu(tree, &cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
      for (fk = 1; fk <= 800; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(gs_45), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_gnu(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
#endif
  }

  PASS();
}

/**
 * @brief Executes the transformer_gnu_standardizer_suite test suite.
 */
SUITE(transformer_gnu_standardizer_suite) {
  RUN_TEST(test_cdd_transform_gnu);
  RUN_TEST(test_gnu_standardizer_stmt_expr);
  RUN_TEST(test_gnu_standardizer_computed_goto);
  RUN_TEST(test_gnu_standardizer_case_ranges);
  RUN_TEST(test_gnu_standardizer_range_init);
  RUN_TEST(test_gnu_standardizer_local_labels);
  RUN_TEST(test_gnu_standardizer_vla_malloc);
  RUN_TEST(test_gnu_standardizer_vla_multidim);
  RUN_TEST(test_gnu_standardizer_trailing_comma);
  RUN_TEST(test_gnu_standardizer_zero_length_array);
  RUN_TEST(test_gnu_standardizer_empty_initializer);
  RUN_TEST(test_gnu_standardizer_128_bit_literals);
  RUN_TEST(test_gnu_standardizer_vla_params);
  RUN_TEST(test_gnu_standardizer_return_void_expr);
  RUN_TEST(test_gnu_standardizer_overlapping_case_ranges);
  RUN_TEST(test_gnu_standardizer_empty_fallthrough_block);
  RUN_TEST(test_gnu_standardizer_attributes);
  RUN_TEST(test_gnu_standardizer_magic_identifiers);
  RUN_TEST(test_gnu_standardizer_trampoline);
  RUN_TEST(test_gnu_standardizer_cleanup);
  RUN_TEST(test_gnu_standardizer_shuffle);
  RUN_TEST(test_gnu_standardizer_typeof);
  RUN_TEST(test_gnu_standardizer_variadic_macros);
  RUN_TEST(test_cdd_transform_complex_numbers);
  RUN_TEST(test_gnu_standardizer_comment_preservation);
  RUN_TEST(test_gnu_standardizer_float_extensions);
  RUN_TEST(test_gnu_standardizer_lvalue_cast);
  RUN_TEST(test_gnu_standardizer_omitted_conditional);
  RUN_TEST(test_gnu_standardizer_semantic_include_and_typeof);
  RUN_TEST(test_gnu_standardizer_cleanup_return_break_continue);
  RUN_TEST(test_gnu_standardizer_elvis_typed_hoist);
  RUN_TEST(test_gnu_standardizer_msvc_anon_struct_union);
  RUN_TEST(test_gnu_standardizer_msvc_attributes_unified);
  RUN_TEST(test_gnu_standardizer_extended_ranges);
  RUN_TEST(test_gnu_standardizer_builtins_and_asm);
  RUN_TEST(test_gnu_standardizer_nested_functions_lift);
  RUN_TEST(test_gnu_standardizer_lexical_vptr_and_int128_ops);
  RUN_TEST(test_gnu_standardizer_golden_legacy_modern_and_oom);
  RUN_TEST(test_gnu_builtins_expr_types_complete_coverage);
  RUN_TEST(test_gnu_unroll_elvis_and_braceless_branches);
  RUN_TEST(test_gnu_zero_patch_branch_completion);
  RUN_TEST(test_gnu_watcom_macros_and_magic_func);
  RUN_TEST(test_gnu_builtin_shims_and_define_barrier);
  RUN_TEST(test_gnu_stmt_expr_disambig_and_lowering);
  RUN_TEST(test_gnu_elvis_void_return_attrs_and_vptr);
  RUN_TEST(test_gnu_wave02_cxx_quals_builtins_vptr_s64_and_unroll);
}
#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_GNU_STANDARDIZER_H */
