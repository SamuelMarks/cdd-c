/**
 * @file test_gnu_standardizer.h
 * @brief Unit tests for the GNU standardizer transformer.
 */

#ifndef TEST_CDD_TRANSFORM_GNU_STANDARDIZER_H
#define TEST_CDD_TRANSFORM_GNU_STANDARDIZER_H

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

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/** @brief Fault-injection countdown for `cdd_cst_alloc_node`. */
extern C_CDD_EXPORT int g_cdd_cst_alloc_node_fail;
/** @brief Fault-injection countdown for `cdd_cst_eval_tokens_type`. */
extern C_CDD_EXPORT int g_cdd_te_fail_step;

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
  ASSERT(strstr(out, "((void)0);") == NULL);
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
  tree = NULL;

  /* Trailing `__attribute__((aligned(...)))` after declarators (`wg`) must
     prepend `_Alignas(...)` at declaration start for valid ISO C11 */
  {
    static const char k_post_al[] =
        "unsigned char b1[10] __attribute__((aligned(32))) = { 0 };\n"
        "unsigned char b2[32] __attribute__((aligned(sizeof(void *))));\n"
        "int s1 __attribute__((aligned(16)));\n"
        "int s2 __attribute__((aligned(16))) = 1;\n"
        "int s3 __attribute__((aligned(16))), s4;\n";
    static const char k_eof_al[] = "int s_eof __attribute__((aligned(8 + 8)))";
    cdd_transform_config_t c11_cfg;
    char *al_out = NULL;
    memset(&c11_cfg, 0, sizeof(c11_cfg));
    c11_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
    ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(k_post_al), &tree));
    ASSERT_EQ(0, cdd_transform_gnu(tree, &c11_cfg));
    ASSERT_EQ(0, cdd_cst_emit(tree, &al_out));
    ASSERT(strstr(al_out, "_Alignas(32) unsigned char b1[10]") != NULL);
    ASSERT(strstr(al_out, "] _Alignas") == NULL);
    ASSERT(strstr(al_out, "_Alignas(16) int s1") != NULL);
    ASSERT(strstr(al_out, "_Alignas(16) int s2") != NULL);
    ASSERT(strstr(al_out, "_Alignas(16) int s3") != NULL);
    free(al_out);
    al_out = NULL;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;

    ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(k_eof_al), &tree));
    ASSERT_EQ(0, cdd_transform_gnu(tree, &c11_cfg));
    ASSERT_EQ(0, cdd_cst_emit(tree, &al_out));
    ASSERT(strstr(al_out, "_Alignas(16)") != NULL);
    free(al_out);
    al_out = NULL;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;

    /* Sub-max_align_t `aligned(1)`/`aligned(4)` must stay `__attribute__`
       under ISO C11 (ISO C11 6.7.5p4 forbids reducing alignment via `_Alignas`)
       and preceding-line visibility/decl macros before `extern`/`static`/
       `typedef` must not absorb leading `_Alignas` specifiers. */
    {
      static const char k_vis_al1[] =
          "VIS_EXT\n"
          "extern const char a_nm[] __attribute__((aligned(16)));\n"
          "VIS_ST\n"
          "static int s_vis __attribute__((aligned(16)));\n"
          "VIS_TD\n"
          "typedef struct { int v; } __attribute__((packed)) t_vis_t;\n"
          "VIS_I\nint g_vi __attribute__((aligned(16)));\n"
          "VIS_D\ndouble g_vd __attribute__((aligned(16)));\n"
          "VIS_7\nint32_t g_v7 __attribute__((aligned(16)));\n";
      static const char k_vis_al2[] =
          "SAME_API extern int g_sl __attribute__((aligned(16)));\n"
          "extern const char sm_al[] __attribute__((aligned(1)));\n"
          "int __attribute__((aligned(4))) pre_sm;\n"
          "int __attribute__((aligned(16))) pre_lg;\n";
      ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(k_vis_al1), &tree));
      ASSERT_EQ(0, cdd_transform_gnu(tree, &c11_cfg));
      ASSERT_EQ(0, cdd_cst_emit(tree, &al_out));
      ASSERT(strstr(al_out, "VIS_EXT\n_Alignas(16) extern const char a_nm[]") !=
             NULL);
      ASSERT(strstr(al_out, "VIS_ST\n_Alignas(16) static int s_vis") != NULL);
      ASSERT(strstr(al_out,
                    "VIS_TD\n\n#pragma pack(push, 1)\ntypedef struct") != NULL);
      free(al_out);
      al_out = NULL;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;

      ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(k_vis_al2), &tree));
      ASSERT_EQ(0, cdd_transform_gnu(tree, &c11_cfg));
      ASSERT_EQ(0, cdd_cst_emit(tree, &al_out));
      ASSERT(strstr(al_out, "_Alignas(16) SAME_API extern int g_sl") != NULL);
      ASSERT(
          strstr(al_out,
                 "extern const char sm_al[] __attribute__((__aligned__(1)))") !=
          NULL);
      ASSERT(strstr(al_out, "int __attribute__((__aligned__(4))) pre_sm") !=
             NULL);
      ASSERT(strstr(al_out, "int _Alignas(16) pre_lg") != NULL);
      free(al_out);
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
  }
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
                     "};\n"
                     "int read_pkt(struct Packet *p) {\n"
                     "  return p->hdr + p->i;\n"
                     "}\n";
  memset(&config, 0, sizeof(config));
  config.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "#pragma warning") == NULL);
  ASSERT(strstr(out, "__cdd_anon_0") != NULL);
  ASSERT(strstr(out, "__cdd_anon_1") != NULL);
  ASSERT(strstr(out, "p->__cdd_anon_0.hdr") != NULL);
  ASSERT(strstr(out, "p->__cdd_anon_1.i") != NULL);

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
 * @brief Verifies Workstream 3 (`5.3`, `5.4`, `5.6`, `5.7`) `noreturn` &
 * `__builtin_unreachable` lowering, PE/COFF `weak` / `weak, alias` / weak
 * `main` / weak extern prototypes, extended GNU attributes
 * (`deprecated("msg")`, `malloc`, `alloc_size`, `ifunc`, `vector_size`,
 * `no_sanitize`, `target`), per-width builtin shim pruning,
 * `--with-auto-win-msvc` `#if` guard widening,
 * `#define` keyword/self-init lowering, `sizeof` unnamed aggregates, and
 * `void *` pointer subtraction/addition.
 *
 * @return Greatest test result.
 */
TEST test_gnu_ws3_noreturn_weak_ext_attrs_vptr_and_sizeof_anon(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  const char *inc_dirs[2];
  char *out = NULL;
  FILE *fh = NULL;
  static const char k_ws3_hdr[] =
      "#ifndef WS3_GNU_ERR_H\n"
      "#define WS3_GNU_ERR_H\n"
      "#define LZMA_API(t) t\n"
      "void hdr_exraise(int) __attribute__((__noreturn__));\n"
      "_Noreturn void hdr_abort(void);\n"
      "LZMA_API(void) hdr_lzma_die(int) __attribute__((noreturn));\n"
      "#endif\n";
  static const char k_p1[] =
      "#include \"ws3_gnu_err.h\"\n"
      "#if defined(__GNUC__)\n"
      "#define redis_unreachable __builtin_unreachable\n"
      "#else\n"
      "#define redis_unreachable abort\n"
      "#endif\n"
      "#define plain_unreach() __builtin_unreachable()\n"
      "#if defined(__clang__) || defined(__GNUC__)\n"
      "static int pop_wrap(unsigned long long x) { return "
      "__builtin_clzll(x); }\n"
      "#endif\n";
  static const char k_p2[] =
      "#define inline __inline__\n"
      "#define uninitialized_var(x) x = x\n"
      "#define DEF_INL static __inline__ __attribute__((always_inline, "
      "target(\"avx2\")))\n"
      "#define DEF_RESTR(p) char *__restrict__ p /* keep */ \"__restrict__\"\n"
      "#define DEF_STR(x) #x ## __restrict__\n"
      "#define SHELL_ALIGN sizeof(union { int i; char *cp; double d; })\n"
      "#define ALIGN1 __attribute__((aligned(1)))\n"
      "void _serverPanic(const char *m) __attribute__((noreturn));\n"
      "void exraise_p(int c) _Noreturn;\n";
  static const char k_p3[] =
      "static int sh_open_fail(const char *s) __attribute__((noreturn)) {\n"
      "  hdr_exraise(1);\n"
      "}\n"
      "int caller_nv(int x) {\n"
      "  if (x > 0) { sh_open_fail(\"a\"); }\n"
      "  else hdr_abort();\n"
      "}\n"
      "void *caller_vp(void) { hdr_lzma_die(2); }\n"
      "#if 1\n# define BC_STATUS int\n#else\n# define BC_STATUS void\n#endif\n"
      "static BC_STATUS zxc_prog_ws3(int x) { if (x) _serverPanic(\"p\"); }\n"
      "__attribute__((noinline, weak)) void _serverAssert(const char *e) {}\n"
      "__attribute__((weak)) int main(int argc, char **argv) { return argc; "
      "}\n";
  static const char k_p4[] =
      "static int internal_fn(int v) { return v + 1; }\n"
      "int pub_weak_alias(int v) __attribute__((weak, "
      "alias(\"internal_fn\")));\n"
      "void optional_hook(int) __attribute__((weak));\n"
      "int g_weak_init __attribute__((weak)) = 5;\n"
      "int g_weak_bss __attribute__((weak));\n"
      "int use_hook(void) {\n"
      "  if (optional_hook) optional_hook(3);\n"
      "  return (optional_hook != 0) + (0 == optional_hook) + !optional_hook;\n"
      "}\n";
  static const char k_p5[] =
      "__attribute__((deprecated(\"use v2\"))) void dep_msg_fn(void);\n"
      "__attribute__((malloc, alloc_size(1, 2), noinline)) void *zm_alloc("
      "unsigned long a, unsigned long b);\n"
      "__attribute__((no_sanitize(\"address\"))) void asan_fn(void);\n"
      "__attribute__((no_sanitize(\"undefined\"), target(\"sse4.2\"))) void "
      "tgt_fn(void);\n"
      "typedef int (*s2ll_t)(const char *, unsigned long);\n"
      "static s2ll_t resolve_s2ll(void) { return 0; }\n"
      "int string2ll(const char *s, unsigned long l) "
      "__attribute__((ifunc(\"resolve_s2ll\")));\n";
  static const char k_p6[] =
      "typedef void (*vfn_t)(int);\n"
      "static vfn_t resolve_vfn(void) { return 0; }\n"
      "void vdispatch(int a) __attribute__((ifunc(\"resolve_vfn\")));\n"
      "typedef unsigned long long v2uq __attribute__((vector_size(16)));\n"
      "struct PairWS3 { int a; int b; };\n"
      "struct HasVpFld { void *vp_m; };\n"
      "void *stackblock(void);\n";
  static const char k_p7[] =
      "long vptr_and_self_init(char *expdest, char * restrict rp, char "
      "*__restrict__ r2) {\n"
      "  int self_i = self_i;\n"
      "  struct PairWS3 self_s = self_s;\n"
      "  int anon_sz = (int)sizeof(struct { int a; double d; });\n"
      "  void *mp = malloc(16);\n"
      "  long d1 = expdest - stackblock();\n"
      "  long d2 = stackblock() - expdest;\n"
      "  void *p_off = mp + UNK_MACRO_OFF;\n"
      "  return d1 + d2 + self_i + self_s.a + anon_sz + (p_off != 0) + "
      "(rp != r2);\n"
      "}\n";
  char full_tu[4096];
  static const cdd_target_msvc_profile_t k_profs[] = {
      CDD_TARGET_PROFILE_MSVC_MODERN, CDD_TARGET_PROFILE_MSVC_LEGACY,
      CDD_TARGET_PROFILE_ISO_C11,     CDD_TARGET_PROFILE_ISO_C99,
      CDD_TARGET_PROFILE_ISO_C89,     CDD_TARGET_PROFILE_WATCOM};
  size_t pi;

#if defined(_MSC_VER)
  if (fopen_s(&fh, "ws3_gnu_err.h", "wb") != 0)
    fh = NULL;
#else
  fh = fopen("ws3_gnu_err.h", "wb");
#endif
  ASSERT(fh != NULL);
  fwrite(k_ws3_hdr, 1, strlen(k_ws3_hdr), fh);
  fclose(fh);

  CDD_SNPRINTF(full_tu, sizeof(full_tu), "%s%s%s%s%s%s%s", k_p1, k_p2, k_p3,
               k_p4, k_p5, k_p6, k_p7);
  inc_dirs[0] = "no_such_ws3_gnu_dir";
  inc_dirs[1] = ".";

  for (pi = 0; pi < sizeof(k_profs) / sizeof(k_profs[0]); pi++) {
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = k_profs[pi];
    cfg.with_auto_win_msvc = 1;
    cfg.include_dirs = inc_dirs;
    cfg.num_include_dirs = 2;
    if (k_profs[pi] == CDD_TARGET_PROFILE_MSVC_LEGACY)
      cfg.msvc_ver = 1310;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(full_tu), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* 1. Per-width builtin pruning: ONLY `__cdd_builtin_clzll` emitted! */
    ASSERT(strstr(out, "__cdd_builtin_clzll") != NULL);
    ASSERT(strstr(out, "__cdd_builtin_clz(") == NULL);
    ASSERT(strstr(out, "__cdd_builtin_ctz") == NULL);
    ASSERT(strstr(out, "__cdd_builtin_popcount") == NULL);

    /* 2. `sizeof` unnamed union/struct lifted to file-scope tag on MSVC/C89 */
    if (k_profs[pi] != CDD_TARGET_PROFILE_ISO_C99 &&
        k_profs[pi] != CDD_TARGET_PROFILE_ISO_C11) {
      ASSERT(strstr(out, "__cdd_sizeof_type_") != NULL);
    }
    /* 3. `#define inline` guarded with `#undef inline`, self-init lowered */
    ASSERT(strstr(out, "#undef inline") != NULL);
    ASSERT(strstr(out, "#define uninitialized_var(x) x = 0") != NULL);
    ASSERT(strstr(out, "int self_i = 0;") != NULL);
    ASSERT(strstr(out, "struct PairWS3 self_s = { 0 };") != NULL);
    /* 4. `void *` subtraction & unresolved macro offset addition lowered */
    ASSERT(
        strstr(out, "(const char *)(expdest) - (const char *)(stackblock())") !=
        NULL);
    ASSERT(
        strstr(out, "(const char *)(stackblock()) - (const char *)(expdest)") !=
        NULL);
    ASSERT(strstr(out, "((void *)((char *)(mp) + (UNK_MACRO_OFF)))") != NULL);
    /* 5. Zero postfix `_Noreturn` */
    ASSERT(strstr(out, ") _Noreturn") == NULL);
    /* 6. `--with-auto-win-msvc` widened `#if defined(__clang__) || ...` */
    ASSERT(strstr(out, "|| defined(_MSC_VER)") != NULL);

    if (k_profs[pi] == CDD_TARGET_PROFILE_MSVC_MODERN) {
      /* `5.3`: void noreturn gets `__declspec(noreturn)`, non-void omits it,
         and non-void callers get `__assume(0);` */
      ASSERT(strstr(out, "__declspec(noreturn) void _serverPanic") != NULL);
      ASSERT(strstr(out, "align(1)") == NULL);
      ASSERT(strstr(out, "__declspec(noreturn) void exraise_p") != NULL);
      ASSERT(strstr(out, "__declspec(noreturn) static int sh_open_fail") ==
             NULL);
      ASSERT(strstr(out, "__assume(0);") != NULL);
      ASSERT(strstr(out, "#define redis_unreachable() __assume(0)") != NULL);
      /* `5.4`: weak + noinline, weak main `/SUBSYSTEM:CONSOLE`, weak alias,
         weak extern prototype */
      ASSERT(strstr(out, "__declspec(noinline)") != NULL);
      ASSERT(strstr(out, "__cdd_weak_default__serverAssert") != NULL);
      ASSERT(strstr(out, "/SUBSYSTEM:CONSOLE") != NULL);
      ASSERT(strstr(out, "__cdd_weak_default_main") != NULL);
      ASSERT(strstr(out, "/alternatename:pub_weak_alias=internal_fn") != NULL);
      ASSERT(strstr(out, "static int internal_fn") == NULL);
      ASSERT(strstr(out, "__cdd_weak_nil_optional_hook") != NULL);
      ASSERT(strstr(out, "__cdd_weak_present") != NULL);
      /* `5.6`: `deprecated("use v2")`, `malloc`+`noinline`, `no_sanitize`,
         `ifunc`, `vector_size(16)` */
      ASSERT(strstr(out, "__declspec(deprecated(\"use v2\"))") != NULL);
      ASSERT(strstr(out, "__declspec(restrict)") != NULL);
      ASSERT(strstr(out, "__declspec(no_sanitize_address)") != NULL);
      ASSERT(strstr(out, "__cdd_ifunc_cache_string2ll") != NULL);
      ASSERT(strstr(out, "__cdd_ifunc_cache_vdispatch") != NULL);
      ASSERT(strstr(out, "__declspec(align(16)) unsigned long long v2uq[(16) / "
                         "sizeof(unsigned long long)]") != NULL);
    } else if (k_profs[pi] == CDD_TARGET_PROFILE_MSVC_LEGACY) {
      /* MSVC 2003/1310 falls back to plain `__declspec(deprecated)` */
      ASSERT(strstr(out, "__declspec(deprecated) void dep_msg_fn") != NULL);
    } else if (k_profs[pi] == CDD_TARGET_PROFILE_ISO_C89 ||
               k_profs[pi] == CDD_TARGET_PROFILE_WATCOM) {
      ASSERT(strstr(out, "return (int)0;") != NULL);
      ASSERT(strstr(out, "return (BC_STATUS)0;") == NULL);
      ASSERT(strstr(out, "return (void*)0;") != NULL ||
             strstr(out, "return (void *)0;") != NULL);
    }

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.with_auto_win_msvc = 1;
    cfg.include_dirs = inc_dirs;
    cfg.num_include_dirs = 2;
    for (fk = 1; fk <= 220; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(full_tu), &tree));
      g_gnu_malloc_fail = fk;
      frc = cdd_transform_gnu(tree, &cfg);
      rem = g_gnu_malloc_fail;
      g_gnu_malloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 350; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(full_tu), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      frc = cdd_transform_gnu(tree, &cfg);
      rem = g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
#endif

  remove("ws3_gnu_err.h");
  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_GNU_STANDARDIZER_H */
