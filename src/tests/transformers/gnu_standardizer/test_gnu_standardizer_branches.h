/**
 * @file test_gnu_standardizer_branches.h
 * @brief Branch and error case unit tests for the GNU standardizer transformer.
 */

#ifndef TEST_CDD_TRANSFORM_GNU_STANDARDIZER_BRANCHES_H
#define TEST_CDD_TRANSFORM_GNU_STANDARDIZER_BRANCHES_H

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

/** @brief Test fault injection counter for CST node allocation. */
extern C_CDD_EXPORT int g_cdd_cst_alloc_node_fail;

/**
 * @brief Unit test test_gnu_standardizer_invalid_args.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_invalid_args(void) {
  cdd_cst_tree_t tree;
  memset(&tree, 0, sizeof(tree));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_gnu(NULL, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_gnu(&tree, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, gnu_standardize_fn(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, gnu_standardize_fn(&tree));
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_transparent_union.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_transparent_union(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code =
      "typedef union { int i; } U __attribute__((transparent_union));\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_vector_and_mode.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_vector_and_mode(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "typedef int v4si __attribute__((vector_size(16)));\n"
                     "typedef int q_t __attribute__((mode(QI)));\n"
                     "typedef int h_t __attribute__((mode(HI)));\n"
                     "typedef int s_t __attribute__((mode(SI)));\n"
                     "typedef int d_t __attribute__((mode(DI)));\n"
                     "typedef int t_t __attribute__((mode(TI)));\n"
                     "int x __attribute__((aligned(8)));\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_anon_and_compound.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_anon_and_compound(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "struct S { struct { int a; }; union { int b; }; };\n"
                     "void test_u(void) {\n"
                     "  union U { int x; };\n"
                     "  int val = 0;\n"
                     "  (union U)val = 5;\n"
                     "}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_stmt_expr_contexts.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_stmt_expr_contexts(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "int main() {\n"
                     "  int a = ({ int x = 1; x; });\n"
                     "  int b = ({ int y = 2; y; });\n"
                     "  return a + b;\n"
                     "}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_cleanup_and_longjmp.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_cleanup_and_longjmp(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "void clean_int(int *p) {}\n"
                     "void test_early_ret(void) {\n"
                     "  int __attribute__((cleanup(clean_int))) x = 10;\n"
                     "  if (x) return;\n"
                     "  longjmp(0, 1);\n"
                     "}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  config.fallback_vla_to_malloc = 1;
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_builtin_expect.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_builtin_expect(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "int test_exp(int x) {\n"
                     "  if (__builtin_expect(x, 1)) return 1;\n"
                     "  return 0;\n"
                     "}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_more_cases.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_more_cases(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "int test_sw(int x) {\n"
                     "  switch (x) {\n"
                     "  case 5 ... 1: return 1;\n"
                     "  case -10 ... -5: return 2;\n"
                     "  default: return 0;\n"
                     "  }\n"
                     "}\n"
                     "void test_typeof_unqual(void) {\n"
                     "  const volatile int a = 1;\n"
                     "  typeof_unqual(a) b = 2;\n"
                     "  __typeof_unqual__(a) c = 3;\n"
                     "}\n";
  char *out = NULL;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_more_cases_100.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_more_cases_100(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t config;
  const char *code1 =
      "void my_printf(const char *fmt, ...) __attribute__((format(printf, 1, "
      "2)));\n"
      "int m1 __attribute__((mode(XX)));\n"
      "int m2 __attribute__((mode(byte)));\n"
      "struct __attribute__((packed)) PackedStruct { char a; int b; };\n"
      "union { int u; };\n"
      "struct S_unused_fam { int a[0]; int vla[n]; };\n"
      "void f_auto(int *ptr) {\n"
      "  __auto_type (int) ax = 1;\n"
      "  __auto_type a = short;\n"
      "  typeof(int) my_int = 5;\n"
      "  __typeof_unqual__(volatile int) cv = 1;\n"
      "  __typeof_unqual__(restrict int *) r = 0;\n"
      "}\n";
  const char *code_tramp = "void f_tramp_outer(void) {\n"
                           "  void f_tramp_inner(void) {}\n"
                           "  void (*fp)(void) = f_tramp_inner;\n"
                           "}\n";
  const char *code_zero_mid = "struct S_zero_mid { int a[0]; int b; };\n";
  const char *code2 = "void f_lit(void) {\n"
                      "  unsigned long long x = 18446744073709551616ULL;\n"
                      "}\n"
                      "void f_label_ref(void) {\n"
                      "  __label__ my_lbl;\n"
                      "  void *p = &&my_lbl;\n"
                      "my_lbl:;\n"
                      "}\n"
                      "void f_vla_goto(int n) {\n"
                      "  int a[n];\n"
                      "  goto done;\n"
                      "done:;\n"
                      "}\n";
  const char *code3 = "void f_vla_alloca(int n) {\n"
                      "  {\n"
                      "    int a[n];\n"
                      "  }\n"
                      "}\n"
                      "void f_switch_default(int x) {\n"
                      "  switch (x) {\n"
                      "  default: {}\n"
                      "  }\n"
                      "}\n"
                      "int empty_init_arr[] = {};\n"
                      "int f_expect(int x) {\n"
                      "  if (__builtin_expect((x > 0), 1)) return 1;\n"
                      "  if (__builtin_expect(x)) return 2;\n"
                      "  return 0;\n"
                      "}\n";
  const char *code4 = "#define LOG_WS(fmt, ...) printf(fmt, ## __VA_ARGS__)\n";
  const char *code5 = "int f_omitted_cond(int x, int y, int z) {\n"
                      "  int a = 1, b = x ? : y;\n"
                      "  int c = (x ? : y);\n"
                      "  a = x ? y ? : z : a;\n"
                      "  a = x ? y : z ? : a;\n"
                      "  a = x ? : y;\n"
                      "  case x ? : y;\n"
                      "  while x ? : y;\n"
                      "  for x ? : y;\n"
                      "  do x ? : y;\n"
                      "  switch x ? : y;\n"
                      "  return x + y * z ? : y;\n"
                      "}\n";

  memset(&config, 0, sizeof(config));
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code1), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;
  out = NULL;

  /* Trampoline detection returns CDD_C_ERROR_SYSTEM */
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code_tramp), &tree));
  ASSERT_EQ(CDD_C_ERROR_SYSTEM, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* Zero length in middle polyfills to -1 comment */
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code_zero_mid), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "-1 /* zero-length array in middle of struct */") != NULL);
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;
  out = NULL;

  /* Code2 with label ref and VLA goto */
  config.fallback_vla_to_malloc = 1;
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code2), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;
  out = NULL;

  /* Code3 with alloca mode */
  config.fallback_vla_to_malloc = 0;
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code3), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;
  out = NULL;

  /* Code4 with target_c89 for macro */
  config.fallback_vla_to_malloc = 1;
  config.target_c89 = 1;
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code4), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;
  out = NULL;

  /* Code5 for omitted conditional */
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code5), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));
  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;
  out = NULL;

  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_error_branches.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_error_branches(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t config;
  const char *code_ret_void = "void f(void) { return (void)0; }\n";
  const char *code_noarg_attr = "void f(void) __attribute__((pure));\n";
  const char *code_scope_cleanup =
      "void clean(int *p) {}\n"
      "void f(void) {\n"
      "  {\n"
      "    int __attribute__((cleanup(clean))) x = 1;\n"
      "  }\n"
      "}\n";
  const char *code_cleanup = "void clean(int *p) {}\n"
                             "void f(void) {\n"
                             "  int __attribute__((cleanup(clean))) x = 1;\n"
                             "  return;\n"
                             "}\n";
  const char *code_lbl = "void f(void) {\n"
                         "  __label__ l1;\n"
                         "  goto l1;\n"
                         "l1:;\n"
                         "}\n";
  const char *code_lbl_break = "void f(void) { __label__ l1 = 0; }\n";
  const char *code_cases = "int f(int x) {\n"
                           "  switch (x) {\n"
                           "  case 1 ... 3: return 1;\n"
                           "  }\n"
                           "  return 0;\n"
                           "}\n";
  const char *code_desig = "int arr[5] = { [0 ... 2] = 1 };\n";
  const char *code_vla = "void f(int n) { int a[n]; }\n";
  const char *code_vla_block = "void f(int n) { { int a[n]; } }\n";
  const char *code_stmt = "int x = ({ int a = 1; a; });\n";
  const char *code_complex =
      "__complex__ float z; void fc(void) { __real__ z; __imag__ z; }\n";
  const char *code_align = "int x __attribute__((aligned(8)));\n";
  const char *code_typeof_arr = "typeof(int[5]) arr;\n";
  const char *code_packed = "struct __attribute__((packed)) X { int a; };\n";
  const char *code_lval = "void fl(void) { int val = 0; (char)val = 5; }\n";
  const char *code_cond = "int fc(int x, int y) { return x ? : y; }\n";

  memset(&config, 0, sizeof(config));
  config.fallback_vla_to_malloc = 1;

  /* pool string strdup/malloc fail */
  {
    const char *pout = NULL;
    cdd_cst_tree_t tr;
    memset(&tr, 0, sizeof(tr));
    g_cdd_alloc_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_pool_string_safe(&tr, "abc", &pout));
    g_cdd_alloc_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY,
              cdd_pool_string_safe_len(&tr, "abc", 3, &pout));
    g_cdd_alloc_fail = 0;
  }

  /* Trampoline nested inside a file-level block (parent_func == NULL) */
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(
                                 "{ void f_in(void) {} void (*fp)(void) = "
                                 "f_in; }\n"),
                             &tree));
  ASSERT_EQ(CDD_C_ERROR_SYSTEM, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* typeof with unclosed bracket inside parens */
  ASSERT_EQ(
      0, cdd_cst_parse(az_span_create_from_str("typeof(int[5) arr;\n"), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* packed struct */
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code_packed), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* return void expr */
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code_ret_void), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* OOM on pooling no-arg attribute comment */
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code_noarg_attr), &tree));
  g_cdd_alloc_fail = 2;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_transform_gnu(tree, &config));
  g_cdd_alloc_fail = 0;
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code_noarg_attr), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* code_lbl_break */
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code_lbl_break), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* RBRACE scope cleanups */
  ASSERT_EQ(0,
            cdd_cst_parse(az_span_create_from_str(code_scope_cleanup), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* return cleanups */
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code_cleanup), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* local label ref */
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code_lbl), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* case ranges */
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code_cases), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* designated init ranges */
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code_desig), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* lvalue cast */
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code_lval), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* conditional ? : and standalone x ? : y (lhs_start == 0) */
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code_cond), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str("x ? : y;\n"), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* variadic macro */
  ASSERT_EQ(
      0, cdd_cst_parse(az_span_create_from_str("#define M(args...) f(args)\n"),
                       &tree));
  g_cdd_alloc_fail = 2;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_transform_gnu(tree, &config));
  g_cdd_alloc_fail = 0;
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* g_cdd_cst_alloc_node_fail error returns */
  if (cdd_cst_parse(az_span_create_from_str(code_stmt), &tree) == 0) {
    g_cdd_cst_alloc_node_fail = 1;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  {
    int vi;
    for (vi = 1; vi <= 6; vi++) {
      if (cdd_cst_parse(az_span_create_from_str(code_vla), &tree) == 0) {
        g_cdd_cst_alloc_node_fail = vi;
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
        g_cdd_cst_alloc_node_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
      }
    }
    config.fallback_vla_to_malloc = 0;
    if (cdd_cst_parse(az_span_create_from_str(code_vla), &tree) == 0) {
      g_cdd_cst_alloc_node_fail = 1;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
      g_cdd_cst_alloc_node_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
    config.fallback_vla_to_malloc = 1;
    for (vi = 1; vi <= 6; vi++) {
      if (cdd_cst_parse(az_span_create_from_str(code_vla_block), &tree) == 0) {
        g_cdd_cst_alloc_node_fail = vi;
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
        g_cdd_cst_alloc_node_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
      }
    }
    if (cdd_cst_parse(
            az_span_create_from_str("struct S { int a[0]; int b; };\n"),
            &tree) == 0) {
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
  }
  if (cdd_cst_parse(az_span_create_from_str(code_typeof_arr), &tree) == 0) {
    g_cdd_cst_alloc_node_fail = 1;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  if (cdd_cst_parse(az_span_create_from_str("typeof(int) x;\n"), &tree) == 0) {
    g_cdd_cst_alloc_node_fail = 1;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  if (cdd_cst_parse(az_span_create_from_str("__auto_type x = 1;\n"), &tree) ==
      0) {
    g_cdd_cst_alloc_node_fail = 1;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  if (cdd_cst_parse(az_span_create_from_str("unsigned long long x = "
                                            "18446744073709551616ULL;\n"),
                    &tree) == 0) {
    g_cdd_cst_alloc_node_fail = 1;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  if (cdd_cst_parse(
          az_span_create_from_str("struct Anon { struct { int a; }; };\n"),
          &tree) == 0) {
    g_cdd_cst_alloc_node_fail = 1;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  if (cdd_cst_parse(
          az_span_create_from_str("struct AnonU { union { int a; }; };\n"),
          &tree) == 0) {
    g_cdd_cst_alloc_node_fail = 1;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  if (cdd_cst_parse(az_span_create_from_str(code_complex), &tree) == 0) {
    g_cdd_cst_alloc_node_fail = 1;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  if (cdd_cst_parse(az_span_create_from_str(code_align), &tree) == 0) {
    g_cdd_cst_alloc_node_fail = 1;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  if (cdd_cst_parse(az_span_create_from_str(code_scope_cleanup), &tree) == 0) {
    g_cdd_cst_alloc_node_fail = 1;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  if (cdd_cst_parse(az_span_create_from_str("int f(int x) { return "
                                            "__builtin_expect(x, 1); }\n"),
                    &tree) == 0) {
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  if (cdd_cst_parse(
          az_span_create_from_str("void fc(float z) { __real__ z; }\n"),
          &tree) == 0) {
    g_cdd_cst_alloc_node_fail = 1;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  if (cdd_cst_parse(
          az_span_create_from_str("void fc(float z) { __imag__ z; }\n"),
          &tree) == 0) {
    g_cdd_cst_alloc_node_fail = 1;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  if (cdd_cst_parse(
          az_span_create_from_str("void fc(void) { __auto_type a = 1; }\n"),
          &tree) == 0) {
    g_cdd_cst_alloc_node_fail = 1;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  {
    char long_num[300];
    memset(long_num, '9', 280);
    long_num[280] = '\0';
    {
      char code[400];
#if defined(_MSC_VER)
      sprintf_s(code, sizeof(code), "int x = %s;\n", long_num);
#else
      CDD_SNPRINTF(code, sizeof(code), "int x = %s;\n", long_num);
#endif
      if (cdd_cst_parse(az_span_create_from_str(code), &tree) == 0) {
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
      }
    }
  }

  PASS();
}

/**
 * @brief Unit test test_gnu_unroll_complete_coverage.
 * @return Greatest test result.
 */
TEST test_gnu_unroll_complete_coverage(void) {
  static const char *const k_unroll_srcs[] = {
      "void vfn(void);\n"
      "typedef int my_int_t;\n"
      "int g_se = ({ int a = 1; a; });\n"
      "void f_se(void) {\n"
      "  ({ ; });\n"
      "  ({ vfn(); });\n"
      "  int bad_se = ({ int a = 1; } + 1);\n"
      "  int void_se = ({ vfn(); });\n"
      "  ({ if (1) {} });\n"
      "  ({ lbl: ; });\n"
      "  ({ my_int_t tx = 1; });\n"
      "  ({ double dd = 2.0; });\n"
      "  ({ int dy = 2; });\n"
      "  ({ });\n"
      "  const char *p = ({ const char *q = \"hi\"; (q); });\n"
      "  int arr_se = ({ int b[2] = {1, 2}; b[0] + (1 + 2); });\n"
      "}\n",
      "void cl_fn(int *p);\n"
      "struct Box { int v; };\n"
      "const char *f_cl_ptr(const char *in, int n) {\n"
      "  int __attribute__((cleanup(cl_fn))) top_v = 1;\n"
      "  while (n > 0) {\n"
      "    int __attribute((__cleanup__(cl_fn))) inner_v = 2;\n"
      "    int vla[n];\n"
      "    switch (n) { case 9: break; default: break; }\n"
      "    if (n == 2) break;\n"
      "    if (n == 3) continue;\n"
      "    vla[0] = inner_v;\n"
      "    n--;\n"
      "  }\n"
      "  return in;\n"
      "}\n"
      "struct Box f_cl_box(struct Box b) {\n"
      "  int __attribute__((cleanup(cl_fn))) x = 0;\n"
      "  return b;\n"
      "}\n",
      "void cl_fn2(int *p);\n"
      "f_kr() {\n"
      "  int __attribute__((cleanup(cl_fn2))) x = 0;\n"
      "  return (void)1;\n"
      "}\n",
      "int g_only_se = ({ int a = 1; a; });\n",
      "void f_one_val_se(void) { for (; ({ int a = 1; ((a)); }); ) { break; } "
      "}\n",
      "void f_one_void_se(void) { ({ int a = 1; }); ({ int b = 1; } + 1); }\n",
      "void f_a11(int c) { int r = c ? ({ int __attribute((unused)) x = 1; x; "
      "}) : 0; if (r) {} }\n",
      "void *f_cg(int c) {\n"
      "  void *tbl[] = { &&l1, &&l2 };\n"
      "  void *p = (c > 0) ? &&l1 : &&l2;\n"
      "  goto *p;\n"
      "l1:\n"
      "  p = &&l2;\n"
      "  goto *p;\n"
      "l2:\n"
      "  return &&l1;\n"
      "}\n"
      "void *f_cg_undef(void) {\n"
      "  void *arr[] = { &&undef2 };\n"
      "  void *q = &&undef_lbl;\n"
      "  if (!q) return &&undef3;\n"
      "  goto *q;\n"
      "}\n"
      "void f_many_lbls(void) {\n"
      "  __label__ a, b, c, d, e, f;\n"
      "  a: b: c: d: e: f: ;\n"
      "}\n"};
  size_t si;
  int fi;
  cdd_transform_config_t cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.fallback_vla_to_malloc = 1;

  for (si = 0; si < sizeof(k_unroll_srcs) / sizeof(k_unroll_srcs[0]); si++) {
    cdd_cst_tree_t *tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_unroll_srcs[si]), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_unroll_srcs[si]), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll_ctx(tree, NULL));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }

  for (si = 0; si < sizeof(k_unroll_srcs) / sizeof(k_unroll_srcs[0]); si++) {
    for (fi = 1; fi <= 25; fi++) {
      cdd_cst_tree_t *tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_unroll_srcs[si]), &tree));
      g_gnu_alloc_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_gnu_alloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

      tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_unroll_srcs[si]), &tree));
      g_gnu_replace_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_gnu_replace_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

      tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_unroll_srcs[si]), &tree));
      g_gnu_bld_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_gnu_bld_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

      tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_unroll_srcs[si]), &tree));
      g_gnu_malloc_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_gnu_malloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

      tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_unroll_srcs[si]), &tree));
      g_cdd_strdup_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_cdd_strdup_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

      tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_unroll_srcs[si]), &tree));
      g_cdd_cst_alloc_token_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_cdd_cst_alloc_token_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

      tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_unroll_srcs[si]), &tree));
      g_cdd_cst_realloc_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_cdd_cst_realloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

      tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_unroll_srcs[si]), &tree));
      g_cdd_cst_alloc_node_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_cdd_cst_alloc_node_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    }
  }
  PASS();
}

/**
 * @brief Covers long numeric/identifier truncation caps, 10-char format-checked
 * function name, `__declspec` constructor, and unmatched bracket inside
 * `typeof` across `gnu_standardizer_{builtins,ranges,types}.c`.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_remaining_cap_and_typeof_branches(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char num70[72];
  char num135[140];
  char id70[72];
  char id135[140];
  char src[2048];
  size_t ti;

  memset(num70, '0', 69);
  num70[69] = '1';
  num70[70] = '\0';

  memset(num135, '0', 134);
  num135[134] = '1';
  num135[135] = '\0';

  memset(id70, 'p', 70);
  id70[70] = '\0';

  memset(id135, 'c', 135);
  id135[135] = '\0';

  CDD_SNPRINTF(
      src, sizeof(src),
      "#define VMAC(%s, rest...) (%s)\n"
      "__attribute__((format(printf, 1, 2))) void my_fmt_log(const char *f, "
      "...);\n"
      "__attribute__((constructor)) __declspec(dllexport) void ctor_d(void) "
      "{}\n"
      "__attribute__((constructor)) void %s(void) {}\n"
      "__attribute__((aligned(%s))) int g_al;\n"
      "int fn_caps(int x) {\n"
      "  int cp = __builtin_constant_p(%s);\n"
      "  switch (x) { case %s ... 2: return cp; default: break; }\n"
      "  return 0;\n"
      "}\n",
      id70, id70, id135, num70, num70, num135);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Unmatched `[` inside `typeof(...)` attached to a valid CST function body */
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_cst_parse(az_span_create_from_str(
                        "void f_to(void) { int a[2]; typeof(a[0]) b; }\n"),
                    &tree));
  for (ti = 0; ti < tree->base_tokens->size; ti++) {
    if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RBRACKET && ti > 12) {
      tree->base_tokens->tokens[ti].kind = CDD_TOKEN_IDENTIFIER;
      break;
    }
  }
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Unclosed `typeof(int x` reaching EOF in paren scan loop */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("typeof(int x"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

  PASS();
}

/**
 * @brief Executes the transformer_gnu_standardizer_branches_suite test suite.
 */
SUITE(transformer_gnu_standardizer_branches_suite) {
  RUN_TEST(test_gnu_standardizer_invalid_args);
  RUN_TEST(test_gnu_standardizer_transparent_union);
  RUN_TEST(test_gnu_standardizer_vector_and_mode);
  RUN_TEST(test_gnu_standardizer_anon_and_compound);
  RUN_TEST(test_gnu_standardizer_stmt_expr_contexts);
  RUN_TEST(test_gnu_standardizer_cleanup_and_longjmp);
  RUN_TEST(test_gnu_standardizer_builtin_expect);
  RUN_TEST(test_gnu_standardizer_more_cases);
  RUN_TEST(test_gnu_standardizer_more_cases_100);
  RUN_TEST(test_gnu_standardizer_error_branches);
  RUN_TEST(test_gnu_unroll_complete_coverage);
  RUN_TEST(test_gnu_standardizer_remaining_cap_and_typeof_branches);
}
#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_GNU_STANDARDIZER_BRANCHES_H */
