/**
 * @file test_gnu_standardizer_internals_coverage.h
 * @brief Grammar branch and coverage unit tests for the GNU standardizer
 * transformer.
 */

#ifndef TEST_GNU_STANDARDIZER_INTERNALS_COVERAGE_H
#define TEST_GNU_STANDARDIZER_INTERNALS_COVERAGE_H

/* clang-format off */
#include "c_cdd_export.h"
#include "cdd_cst_transform.h"
#include "classes/parse/cdd_cst_parser.h"
#include "../../../transformers/gnu_standardizer/gnu_standardizer_internal.h"
#include <greatest.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/** @brief Test definition g_gnu_alloc_fail. */
extern C_CDD_EXPORT volatile int g_gnu_alloc_fail;
/** @brief Test definition g_gnu_replace_fail. */
extern C_CDD_EXPORT volatile int g_gnu_replace_fail;
/** @brief Test definition g_gnu_bld_fail. */
extern C_CDD_EXPORT volatile int g_gnu_bld_fail;
/** @brief Test definition g_gnu_malloc_fail. */
extern C_CDD_EXPORT volatile int g_gnu_malloc_fail;
/** @brief Test definition g_gnu_find_fail. */
extern C_CDD_EXPORT volatile int g_gnu_find_fail;
/** @brief Fault-injection countdown for general allocations. */
extern C_CDD_EXPORT int g_cdd_alloc_fail;
/** @brief Fault-injection countdown for CST token allocations. */
extern C_CDD_EXPORT int g_cdd_cst_alloc_token_fail;

/**
 * @brief Unit test test_gnu_standardizer_reach_100_percent_coverage.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_reach_100_percent_coverage(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_tree_t empty_tree;
  cdd_transform_config_t config;
  size_t i;
  static const char *const snippets[] = {
      "#define OBJ_MACRO 123\n"
      "#define EMPTY_MACRO\n"
      "#define ADD(a, b) ((a) + (b))\n"
      "#define LOG(my_arg...) fn(my_arg)\n"
      "#define FOO(args...) foo(##args, ##args_extra, args, args_extra)\n"
      "#define VA_MACRO(...) fn(__VA_ARGS__)\n"
      "#define TEST_MACRO(my_args, a, args...) foo(##a, ##args, ##args1, "
      "##args_extra, a, args, args1, args_extra, myargs, _args)\n",

      "int dummy_identifier19 = 1;\n"
      "int dummy_length_16_x = 2;\n"
      "int dummy_len_23_identifier = 3;\n"
      "int dummy_len_17_ident = 4;\n"
      "int dummy_len11 = 5;\n"
      "int dummy_len9 = 6;\n"
      "int dummy_len_13_x = 7;\n"
      "int alignof_x = 8;\n",

      "void __attribute__((noinline)) f1(void);\n"
      "void __attribute__((always)) f2(void);\n"
      "void __attribute__((transparent_unit_)) f3(void);\n"
      "void __attribute__((vector_wide)) f4(void);\n"
      "void __attribute__((cleanup)) f5(void);\n"
      "void __attribute__((pure)) f6(void);\n",

      "typedef int QItype __attribute__((mode(QI)));\n"
      "typedef int HItype __attribute__((mode(HI)));\n"
      "typedef int SItype __attribute__((mode(SI)));\n"
      "typedef int DItype __attribute__((mode(DI)));\n"
      "typedef int TItype __attribute__((mode(TI)));\n"
      "typedef int XXtype __attribute__((mode(XX)));\n"
      "typedef int Xtype __attribute__((mode(X)));\n",

      "unsigned __int128 h1 = 0X10000000000000000;\n"
      "unsigned __int128 o1 = 01777777777777777777777;\n"
      "volatile __int128 v128;\n"
      "__int128 i128;\n"
      "_Decimal32 d32; _Fract fr;\n"
      "_Decimal64 d64; _Decimal128 d128; _Accum acc;\n"
      "__fp16 f16; _Float16 fl16; __bf16 bf;\n"
      "typeof_unqual(const volatile restrict unsigned float) unq;\n",

      "union MyU { int a; }; union MyU u = {};\n"
      "enum MyE { E0 }; enum MyE e = {};\n"
      "int myvar = {};\n"
      "int item = {};\n",

      "int test_cases(int x) {\n"
      "  switch(x) { case 5 ... 1: break; default: break; }\n"
      "  return 0;\n"
      "}\n"
      "int test_neg(int x) {\n"
      "  switch(x) { case -5 ... -1: break; case 1 ... -1: break; }\n"
      "  return 0;\n"
      "}\n"
      "int r1[10] = { [5 ... 1] = 0 };\n"
      "int r2[10] = { [0 ... 3] };\n"
      "int r3[10] = { [-5 ... -1] = 1 };\n",

      "void test_elvis(int x) {\n"
      "  int item = x ?: 0;\n"
      "  int value = x ?: 0;\n"
      "  int num = x ?: 0;\n"
      "  int id = x ?: 0;\n"
      "  int result = x ?: 0;\n"
      "  if (x ?: 0) {}\n"
      "  while (x ?: 0) {}\n"
      "  for (x ?: 0; ; ) break;\n"
      "  switch (x ?: 0) { case 1 ?: 0: break; }\n"
      "  do {} while (x ?: 0);\n"
      "}\n",

      "int test_ret_cast(char c) { return (char)c; }\n"
      "int test_exp(int x) {\n"
      "  if (__builtin_expect(x, 1)) return 1;\n"
      "  if (__builtin_expect(x)) return 2;\n"
      "  return 0;\n"
      "}\n"
      "int test_amp(int x) { int *p = &x; return *p; }\n"
      "void f_nest(void) { { void g_nest(void) {} } }\n",

      "void clean_fn(int *p) {}\n"
      "void f_clean(void) { int __attribute__((cleanup(clean_fn))) a, b; }\n"
      "void f_addr_lbl(void) { __label__ l1; void *p = &&l1; goto l1; l1:; }\n"
      "void f_vla_params(int n, int a[n], int b[n]) {}\n"
      "int f_vla_ret(int n) { int a[n]; return 1; }\n"};

  memset(&config, 0, sizeof(config));
  config.fallback_vla_to_malloc = 1;
  memset(&empty_tree, 0, sizeof(empty_tree));

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_gnu(NULL, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_gnu(&empty_tree, NULL));

  /* Test replace_token_with_text edge cases directly */
  {
    cdd_token_t dummy_t;
    cdd_cst_tree_t tr;
    cdd_cst_tree_t *tr_valid = NULL;
    memset(&dummy_t, 0, sizeof(dummy_t));
    memset(&tr, 0, sizeof(tr));
    ASSERT_EQ(
        CDD_C_ERROR_INVALID_ARGUMENT,
        replace_token_with_text(NULL, &dummy_t, CDD_TOKEN_IDENTIFIER, "", 0));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              replace_token_with_text(&tr, NULL, CDD_TOKEN_IDENTIFIER, "", 0));
    ASSERT_NEQ(CDD_C_SUCCESS, replace_token_with_text(
                                  &tr, &dummy_t, CDD_TOKEN_IDENTIFIER, "", 0));

    if (cdd_cst_parse(az_span_create_from_str("int x;"), &tr_valid) == 0 &&
        tr_valid) {
      g_cdd_cst_alloc_token_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_MEMORY,
                replace_token_with_text(tr_valid,
                                        &tr_valid->base_tokens->tokens[0],
                                        CDD_TOKEN_IDENTIFIER, "", 0));
      g_cdd_cst_alloc_token_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tr_valid);
    }
    if (cdd_cst_parse(az_span_create_from_str("void f(void) {}\n"),
                      &tr_valid) == 0 &&
        tr_valid) {
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_transform_gnu(tr_valid, &config));
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tr_valid);
    }
    if (cdd_cst_parse(az_span_create_from_str("typeof(1) x;\n"), &tr_valid) ==
            0 &&
        tr_valid) {
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_transform_gnu(tr_valid, &config));
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tr_valid);
    }
    if (cdd_cst_parse(az_span_create_from_str(
                          "unsigned __int128 x = 0x10000000000000000;\n"),
                      &tr_valid) == 0 &&
        tr_valid) {
      g_cdd_alloc_fail = 3;
      ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_transform_gnu(tr_valid, &config));
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tr_valid);
    }
    if (cdd_cst_parse(az_span_create_from_str(
                          "unsigned __int128 x = 18446744073709551616;\n"),
                      &tr_valid) == 0 &&
        tr_valid) {
      g_cdd_alloc_fail = 3;
      ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_transform_gnu(tr_valid, &config));
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tr_valid);
    }
    if (cdd_cst_parse(az_span_create_from_str("typeof(int[5) x;\n"),
                      &tr_valid) == 0 &&
        tr_valid) {
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_transform_gnu(tr_valid, &config));
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tr_valid);
    }
    if (cdd_cst_parse(az_span_create_from_str("typeof(int[5) x;\n"),
                      &tr_valid) == 0 &&
        tr_valid) {
      g_cdd_cst_alloc_token_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_transform_gnu(tr_valid, &config));
      g_cdd_cst_alloc_token_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tr_valid);
    }
    if (cdd_cst_parse(az_span_create_from_str("__auto_type x = int;\n"),
                      &tr_valid) == 0 &&
        tr_valid) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tr_valid, &config));
      g_cdd_last_alloc_err = cdd_cst_tree_free(tr_valid);
    }
    if (cdd_cst_parse(
            az_span_create_from_str("int f(int n) { int a[n]; return 1; }\n"),
            &tr_valid) == 0 &&
        tr_valid) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tr_valid, NULL));
      g_cdd_last_alloc_err = cdd_cst_tree_free(tr_valid);
    }
  }

  {
    static const char *const test_codes[] = {
        "void f(void) __attribute__((pure));\n",
        "struct __attribute__((packed)) X { int a; };\n",
        "void f(void) __attribute__((noreturn));\n",
        "void f(void) __attribute__((unused));\n",
        "union __attribute__((transparent_union)) TU { int a; };\n",
        "typedef int v4si __attribute__((vector_size(16)));\n",
        "int x __attribute__((aligned(8)));\n",
        "typedef int SItype __attribute__((mode(SI)));\n",
        "void f(void) __attribute__((visibility(\"default\"), used));\n",
        "unsigned __int128 u128; __int128 s128;\n",
        "_Decimal32 d32; _Fract fr; _Decimal64 d64; _Float16 f16;\n",
        "void f(void) { return (void)0; }\n",
        "void cl(int *p) {}\n"
        "void f(void) { int __attribute__((cleanup(cl))) x = 1; return; }\n",
        "void cl(int *p) {}\n"
        "void f(void) { int __attribute__((cleanup(cl))) x = 1; return 1; }\n",
        "void cl(int *p) {}\n"
        "void f(void) {\n"
        "  int __attribute__((cleanup(cl))) x = 1;\n"
        "  goto l1;\n"
        "l1:;\n"
        "  longjmp(0, 1);\n"
        "}\n",
        "void f(void) { __label__ l1; goto l1; l1:; }\n",
        "int x = ({ int a = 1; a; });\n",
        "void f(int n) { int a[n]; }\n",
        "int f(int n) { int a[n]; return 1; }\n",
        "struct S { int a[0]; }; struct M { int a[0]; int b; };\n",
        "enum E { E1, }; struct S { int a, };\n",
        "int f(int x) { switch(x) { case 1 ... 5: break; } return 0; }\n",
        "int arr[10] = { [0 ... 4] = 1 };\n",
        "int f(int x) { return x ?: 0; }\n",
        "void f(void) { int v = 0; (char)v = 1; (int){ 2 }; }\n",
        "int f(int x) { return __builtin_expect(x, 1); }\n",
        "int f(void) { return __extension__ 1; }\n",
        "int f(void) { return __builtin_shuffle(1, 2); }\n",
        "int f(void) { return __builtin_shufflevector(1, 2); }\n",
        "int f(void) { return __alignof__(int); }\n",
        "__complex__ float cf;\n",
        "float rf = __real__ cf;\n",
        "float imf = __imag__ cf;\n",
        "int ty_v = 1; typeof(ty_v) ty;\n",
        "typeof(int[5]) tarr;\n",
        "typeof(int[2][3]) tarr2d;\n",
        "typeof(int[]) tarr2;\n",
        "__auto_type ax = 1;\n",
        "union { int a; };\n",
        "struct { int a; };\n",
        "unsigned __int128 n128 = 0x10000000000000000;\n",
        "void f(void) { (int){ 2 }; }\n",
        "void f(void) { int v = 0; (union U)v = 1; }\n",
        "void f(int n) { int a[n]; goto l1; l1:; }\n",
        "void f(int *ptr) { goto *ptr; }\n",
        "void f(void) { __label__ l1, l2, l3; goto l1; l1:; }\n",
        "int top_zero[0];"};
    size_t j;
    int vla_mode;
    for (vla_mode = 0; vla_mode <= 1; vla_mode++) {
      config.fallback_vla_to_malloc = vla_mode;
      for (j = 0; j < sizeof(test_codes) / sizeof(test_codes[0]); j++) {
        int k;
        for (k = 1; k <= 12; k++) {
          g_gnu_replace_fail = k;
          if (cdd_cst_parse(az_span_create_from_str(test_codes[j]), &tree) ==
                  0 &&
              tree) {
            g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
            g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
            tree = NULL;
          }
        }
        g_gnu_replace_fail = 0;

        for (k = 1; k <= 40; k++) {
          if (cdd_cst_parse(az_span_create_from_str(test_codes[j]), &tree) ==
                  0 &&
              tree) {
            g_cdd_alloc_fail = k;
            g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
            g_cdd_alloc_fail = 0;
            g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
            tree = NULL;
          }
        }
        g_cdd_alloc_fail = 0;

        for (k = 1; k <= 12; k++) {
          g_gnu_alloc_fail = k;
          if (cdd_cst_parse(az_span_create_from_str(test_codes[j]), &tree) ==
                  0 &&
              tree) {
            g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
            g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
            tree = NULL;
          }
        }
        g_gnu_alloc_fail = 0;

        for (k = 1; k <= 12; k++) {
          g_gnu_malloc_fail = k;
          if (cdd_cst_parse(az_span_create_from_str(test_codes[j]), &tree) ==
                  0 &&
              tree) {
            g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
            g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
            tree = NULL;
          }
        }
        g_gnu_malloc_fail = 0;

        for (k = 1; k <= 12; k++) {
          g_gnu_find_fail = k;
          if (cdd_cst_parse(az_span_create_from_str(test_codes[j]), &tree) ==
                  0 &&
              tree) {
            g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
            g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
            tree = NULL;
          }
        }
        g_gnu_find_fail = 0;

        for (k = 1; k <= 35; k++) {
          if (cdd_cst_parse(az_span_create_from_str(test_codes[j]), &tree) ==
                  0 &&
              tree) {
            g_cdd_cst_alloc_token_fail = k;
            g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
            g_cdd_cst_alloc_token_fail = 0;
            g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
            tree = NULL;
          }
        }
        g_cdd_cst_alloc_token_fail = 0;

        for (k = 1; k <= 10; k++) {
          if (cdd_cst_parse(az_span_create_from_str(test_codes[j]), &tree) ==
                  0 &&
              tree) {
            g_cdd_strdup_fail = k;
            g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
            g_cdd_strdup_fail = 0;
            g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
            tree = NULL;
          }
        }
        g_cdd_strdup_fail = 0;
      }
    }
  }

  for (i = 0; i < sizeof(snippets) / sizeof(snippets[0]); i++) {
    int k;
    for (k = 1; k <= 15; k++) {
      if (cdd_cst_parse(az_span_create_from_str(snippets[i]), &tree) == 0 &&
          tree) {
        g_cdd_alloc_fail = k;
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
        g_cdd_alloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
      }
    }
    g_cdd_alloc_fail = 0;

    for (k = 1; k <= 15; k++) {
      g_gnu_malloc_fail = k;
      if (cdd_cst_parse(az_span_create_from_str(snippets[i]), &tree) == 0 &&
          tree) {
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
      }
    }
    g_gnu_malloc_fail = 0;

    for (k = 1; k <= 15; k++) {
      g_gnu_alloc_fail = k;
      if (cdd_cst_parse(az_span_create_from_str(snippets[i]), &tree) == 0 &&
          tree) {
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
      }
    }
    g_gnu_alloc_fail = 0;

    for (k = 1; k <= 15; k++) {
      g_gnu_replace_fail = k;
      if (cdd_cst_parse(az_span_create_from_str(snippets[i]), &tree) == 0 &&
          tree) {
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
      }
    }
    g_gnu_replace_fail = 0;

    for (k = 1; k <= 250; k++) {
      int done_step = 0;
      if (cdd_cst_parse(az_span_create_from_str(snippets[i]), &tree) == 0 &&
          tree) {
        CDD_STEP_FAIL_BEGIN(k);
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
        if (g_cdd_step_fail > 0)
          done_step = 1;
        CDD_STEP_FAIL_BEGIN(0);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
      }
      if (done_step)
        break;
    }

    ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(snippets[i]), &tree));
    ASSERT(tree != NULL);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &config));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  {
    int k;
    const char *nest_cap =
        "int outer(void) { int acc = 0; int add(int d) { acc += d; return acc; "
        "} return add(1); }\n";
    for (k = 1; k <= 250; k++) {
      int done_step = 0;
      if (cdd_cst_parse(az_span_create_from_str(nest_cap), &tree) == 0 &&
          tree) {
        CDD_STEP_FAIL_BEGIN(k);
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
        if (g_cdd_step_fail > 0)
          done_step = 1;
        CDD_STEP_FAIL_BEGIN(0);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
      }
      if (done_step)
        break;
    }
  }

  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_all_grammar_branches.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_all_grammar_branches(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t config;
  size_t i;
  static const char *const codes[] = {
      "__complex__",
      "__real__",
      "__real__ 123",
      "__imag__",
      "__imag__ 123",
      "typeof",
      "typeof x;",
      "typeof(int * const) x;",
      "typeof(",
      "typeof((int))",
      "typeof(int",
      "typeof(int[5) x;",
      "__auto_type",
      "__auto_type x;",
      "__auto_type x = \"str\";",
      "__auto_type x = y;",
      "__auto_type s = struct;",
      "__auto_type x =",
      "017777777777777777777777777777777777777777ULL",
      "int __attribute__;",
      "int __attribute__((packed, x));",
      "int __attribute__ (noreturn) x;",
      "struct __attribute__((packed)) X { int a; }",
      "int __attribute__(((always))) x;",
      "int __attribute__((a, b)) x;",
      "int __attribute__((vector_wide(16))) x;",
      "int __attribute__((pure(16))) x;",
      "int __attribute__((cleanup(8))) x;",
      "__attribute__((",
      "__attribute__ x;",
      "union",
      "struct",
      "union U { int a; };",
      "struct S { int a; };",
      "void f_casts(void) { int v; (struct S)v = 1; (short)v = 1; (char)v = 1; "
      "}",
      "void f_c_eof(void) { (int)x = 1",
      "void f_c_blk(void) { { (int)x = 1; } }",
      "int f_tern(int x) { return x ? 1 : 2; }",
      "int f_ret_c(char c) { return (char)c; }",
      "#define \n",
      "#define\tFOO\t1\n",
      "#define FOO\n",
      "#define FOO(a\n",
      "#define FOO(a, b)\n",
      "#define FOO(x) ...\n",
      "#define FOO(...)\n",
      "#define FOO(args...) foo(##a, ##args, ##args1, ##args_extra, , "
      "\t##args, a, args, args1, args_extra, myargs, _args)\n",
      "#define FOO(a, args...) foo(a, #args)\n",
      "#define FOO(args...) foo(args_more)\n",
      "volatile __int128 v128;\n",
      "int __int128 x;\n",
      "; __int128 x_semi;\n",
      "signed __int128 x_sgn;\n",
      "int f_exp1(void) { return __builtin_expect; }\n",
      "int f_exp2(void) { return __builtin_expect",
      "int f_exp3(int a, int b) { return __builtin_expect(fn(a, b), 1); }\n",
      "int f_cases(int x) { switch(x) { case 1 ... 5: break; case -5 ... -1: "
      "break; case 5 ... 1: break; default: break; } return 0; }\n",
      "int f_cases2(int x) { switch (x) { case 1: ; case 2 ... 5: break; } "
      "return 0; }\n",
      "int f_cases3(int x) { switch (x) { { case 1 ... 5: break; } } return 0; "
      "}\n",
      "int f_c_dot(int x) { return x.y; }\n",
      "int f_c_dot2(int x) { return x..",
      "int a1[10] = { [0 ... 4] = 1 };\n",
      "int a2[10] = { [-5 ... -1] = 1 };\n",
      "int a3[10] = { [5 ... 1] = 1 };\n",
      "int a4[10] = { [0 ... 4] };\n",
      "int a5[10] = { [0 ... 1, 2] = 0 };\n",
      "void f_lbls(void) { __label__ l1, l2; void *p = &&l1; goto l1; l1:; }\n",
      "void f_goto_ptr(int *ptr) { goto *ptr; }\n",
      "void f_lj(void) { longjmp(0, 1); }\n",
      "void f_vla_alloca(int n) { int a[n]; }\n",
      "void f_vla_p(int n, int a[n], int b[n]) {}\n",
      "int f_vla_r(int n) { int a[n]; return 1; }\n",
      "int a_multi[n][m];\n",
      "int a_multi3[n][m][p];\n",
      "int a_multi_num[n][5];\n",
      "int a_empty[];\n",
      "int a_eof[n]",
      "struct S1 { int a[0]; };\n",
      "struct S2 { int a[0]; int b; };\n",
      "int arr_std[1];\n",
      "int arr_add[0 + 1];\n",
      "int arr_init[0] = {0};\n",
      "int arr_eof[0]",
      "enum E { E1, };\n",
      "enum E_eof { E1, ",
      "struct S3 { int a, };\n",
      "struct S1 s1 = {};\n",
      "union U u1 = {};\n",
      "struct dummy {} s_dummy;\n",
      "struct item {} s_item;\n",
      "int value_empty = {};\n",
      "int item_empty = {};\n",
      "struct S s_desig = { .a : {} };\n",
      "int x = __alignof(int);\n",
      "void f_lbl_ref(void) { int *p = &l1; l1 + 1; }\n",
      "void f_lbl_top(void) { l1:; &l1; }\n",
      "int f_par_one(void) { return (1); }\n",
      "void f_ret_par(void) { return (1); }\n",
      "int f_ret_char(void) { return (char)1; }\n",
      "void f_ret_voidptr(void) { return (void * )0; }\n",
      "void f_ret_void_eof(void) { return (void)0",
      "int __attribute__((cleanup(cl))) cl_a, cl_b;\n",
      "int __attribute__((cleanup(cl)));\n",
      "{ void file_level_nested() {} }\n",
      "int (*fp)(void) { return 0; }\n",
      "void f_c_lval_eof(void) { (int }",
      "(int)x = 1;\n",
      "my_label:;\n",
      "{}\n",
      "#define",
      "int __attribute__((mode(SI)) x_m2;\n",
      "int __attribute__((noreturn) x_n1;\n",
      "void f_elvis_kw(int b) {\n"
      "  int item = 1, value = 2, num = 3, id = 4, result = 5;\n"
      "  switch (result ?: b) { case item ?: b: break; }\n"
      "  while (value ?: b) {}\n"
      "  for (num ?: b; ; ) break;\n"
      "  while (id ?: b) {}\n"
      "}\n",
      "void f_lbl_norm(void) { goto norm_lbl; norm_lbl:; }\n",
      "[1];\n",
      "[0 ... 4] = 1;\n",
      "void cl(int *p) {}\n"
      "void f_5_c(void) {\n"
      "  int __attribute__((cleanup(cl))) c1;\n"
      "  int __attribute__((cleanup(cl))) c2;\n"
      "  int __attribute__((cleanup(cl))) c3;\n"
      "  int __attribute__((cleanup(cl))) c4;\n"
      "  int __attribute__((cleanup(cl))) c5;\n"
      "}\n",
      "void f_5_l(void) {\n"
      "  __label__ l1;\n"
      "  __label__ l2;\n"
      "  __label__ l3;\n"
      "  __label__ l4;\n"
      "  __label__ l5;\n"
      "  goto l1; l1:;\n"
      "}\n",
      "void f_5_v(int n) {\n"
      "  int v1[n]; int v2[n]; int v3[n]; int v4[n]; int v5[n];\n"
      "}\n",
      "void f_elvis_cases(int a, int b) {\n"
      "  int x = (a ?: b);\n"
      "  int arr[10];\n"
      "  arr[a ?: b] = 1;\n"
      "  int z = a ?: b;\n"
      "  ; a ?: b;\n"
      "  { a ?: b; }\n"
      "  if (a ?: b) {}\n"
      "  while (a ?: b) {}\n"
      "  for (a ?: b; ; ) break;\n"
      "  do {} while (a ?: b);\n"
      "  switch (a ?: b) { case 1 ?: 0: break; }\n"
      "  int item = a ?: b;\n"
      "  int value = a ?: b;\n"
      "  int num = a ?: b;\n"
      "  int id = a ?: b;\n"
      "  int switch_var = a ?: b;\n"
      "  a ?: b;\n"
      "}\n",
      "int f_elvis_tern(int cond, int a, int b, int c) {\n"
      "  return cond ? a : b ?: c;\n"
      "}\n",
      "void f_33_cleanups(void) {\n"
      "  int __attribute__((cleanup(cl))) c01, c02, c03, c04, c05, c06, c07, "
      "c08, c09, c10,\n"
      "                                  c11, c12, c13, c14, c15, c16, c17, "
      "c18, c19, c20,\n"
      "                                  c21, c22, c23, c24, c25, c26, c27, "
      "c28, c29, c30,\n"
      "                                  c31, c32, c33;\n"
      "}\n",
      "void f_33_labels(void) {\n"
      "  __label__ l01, l02, l03, l04, l05, l06, l07, l08, l09, l10,\n"
      "            l11, l12, l13, l14, l15, l16, l17, l18, l19, l20,\n"
      "            l21, l22, l23, l24, l25, l26, l27, l28, l29, l30,\n"
      "            l31, l32, l33;\n"
      "}\n",
      "void f_5_cleanups(void) {\n"
      "  int __attribute__((cleanup(cl))) c1;\n"
      "  int __attribute__((cleanup(cl))) c2;\n"
      "  int __attribute__((cleanup(cl))) c3;\n"
      "  int __attribute__((cleanup(cl))) c4;\n"
      "  int __attribute__((cleanup(cl))) c5;\n"
      "}\n",
      "void f_5_labels(void) {\n"
      "  __label__ l1;\n"
      "  __label__ l2;\n"
      "  __label__ l3;\n"
      "  __label__ l4;\n"
      "  __label__ l5;\n"
      "  goto l1; l1:;\n"
      "}\n",
      "void f_5_vlas(int n) {\n"
      "  int v1[n]; int v2[n]; int v3[n]; int v4[n]; int v5[n];\n"
      "}\n",
      "a ?: b;\n",
      "? : 0;\n",
      "#define FOO",
      "#define M1(a, args...) fn(a, ##\targs, ##other)\n",
      "__int128 x_at_zero;\n",
      "int __attribute__((mode(SI) x;\n",
      "int __attribute__((noreturn x;\n",
      "void f_c_u1(void) { (union U)v\n",
      "void f_c_u2(void) { (union U)v + 1; }\n",
      "x ?",
      "void f_outer(void) { int __attribute__((cleanup(cl))) x; { int dummy; } "
      "}\n",
      "void f_outer_lbl(void) { __label__ l1; { int dummy; } l1:; }\n",
      "void f_outer_vla(int n) { int a[n]; { int dummy; } }\n",
      "void f_ret_cl_eof(void) { int __attribute__((cleanup(cl))) x; return",
      "void f_goto_eof(void) { goto",
      "void f_lbl_eof(void) { __label__ l1",
      "void f_lbl_full(void) { __label__ l1; l1:; &l1; + &l1; l1",
      "[0]",
      "struct S_zero_eof { int a[0];",
      "{ 1 }",
      "int f_case_def(int x) { switch (x) { case 1: ; case 2 ... 5: break; "
      "default: break; } return 0; }\n",
      "1 ... 5:",
      "case 1 ... -",
      "case 1 ... -x:",
      "case 1 ... x:",
      "[0 ... 1] =",
      "int f_exp_eof(void) { return __builtin_expect(x, 1",
      "void f_exp_range(void) { int item = 1 ... 5; }\n",
      "void f_semi_range(void) { int x = 0; 1 ... 5; }\n",
      "void f_lbl_unmatched(void) { __label__ l1; goto norm_lbl; norm_lbl:; "
      "goto l1; l1:; }\n",
      "int __attribute__((cleanup(cl)));\n"};

  int vla_mode;
  memset(&config, 0, sizeof(config));

  for (vla_mode = 0; vla_mode <= 1; vla_mode++) {
    config.fallback_vla_to_malloc = vla_mode;
    for (i = 0; i < sizeof(codes) / sizeof(codes[0]); i++) {
      if (cdd_cst_parse(az_span_create_from_str(codes[i]), &tree) == 0 &&
          tree) {
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
      }
    }
  }

  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_final_branches.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_final_branches(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t config;
  void *m_ptr = NULL;
  memset(&config, 0, sizeof(config));

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, gnu_malloc(10, NULL));
  g_cdd_alloc_fail = 1;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, gnu_malloc(10, &m_ptr));
  g_cdd_alloc_fail = 0;

  /* 1. L1710 & L1712: is_cast_lvalue == 2 loop without closing ; or = */
  if (cdd_cst_parse(
          az_span_create_from_str("void f(void) { (union U)v = 1; }\n"),
          &tree) == 0 &&
      tree) {
    tree->base_tokens->tokens[11].kind = CDD_TOKEN_PLUS;
    tree->base_tokens->size = 12;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    tree->base_tokens->tokens[11].kind = CDD_TOKEN_ASSIGN;
    tree->base_tokens->size = 16;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* 2. L1855: return (void)expr loop without ; */
  if (cdd_cst_parse(
          az_span_create_from_str("void f(void) { return (void)0; }\n"),
          &tree) == 0 &&
      tree) {
    tree->base_tokens->size -= 2;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    tree->base_tokens->size += 2;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* 3. L1936: cleanup loop without ; */
  if (cdd_cst_parse(
          az_span_create_from_str("void cl(int *p) {} void f(void) { int "
                                  "__attribute__((cleanup(cl))) x; }\n"),
          &tree) == 0 &&
      tree) {
    tree->base_tokens->size -= 2;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    tree->base_tokens->size += 2;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* 4. L2108: return with cleanups loop without ; */
  if (cdd_cst_parse(
          az_span_create_from_str("void cl(int *p) {} void f(void) { int "
                                  "__attribute__((cleanup(cl))) x = 1; "
                                  "return 1; }\n"),
          &tree) == 0 &&
      tree) {
    tree->base_tokens->size -= 3;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    tree->base_tokens->size += 3;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* 5. L2140: return with cleanups and NULL config */
  if (cdd_cst_parse(
          az_span_create_from_str("void cl(int *p) {} int f(void) { int "
                                  "__attribute__((cleanup(cl))) x = 1; "
                                  "return 1; }\n"),
          &tree) == 0 &&
      tree) {
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, NULL));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* 6. L2229: while (i < size) in __label__ reaches end */
  if (cdd_cst_parse(
          az_span_create_from_str("void f(void) { __label__ l1, l2; }\n"),
          &tree) == 0 &&
      tree) {
    size_t ti;
    for (ti = 0; ti < tree->base_tokens->size; ti++) {
      if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_SEMICOLON ||
          tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RBRACE)
        tree->base_tokens->tokens[ti].kind = CDD_TOKEN_IDENTIFIER;
    }
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* 7. L2541: zero-length array loop reaches end */
  if (cdd_cst_parse(az_span_create_from_str("struct S { int a[0]; }\n"),
                    &tree) == 0 &&
      tree) {
    tree->base_tokens->size = 10;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    tree->base_tokens->size = 11;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* 8. L2884: builtin expect loop reaches end without seeing ')' */
  if (cdd_cst_parse(az_span_create_from_str("int f(int x) { return "
                                            "__builtin_expect(x, 1); }\n"),
                    &tree) == 0 &&
      tree) {
    tree->base_tokens->tokens[13].kind = CDD_TOKEN_PLUS;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    tree->base_tokens->tokens[13].kind = CDD_TOKEN_RPAREN;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  if (cdd_cst_parse(az_span_create_from_str("int f(int x) { return "
                                            "__builtin_expect(x, 1); }\n"),
                    &tree) == 0 &&
      tree) {
    tree->base_tokens->size = 9;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    tree->base_tokens->size = 17;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* Empty enum and union defs */
  if (cdd_cst_parse(az_span_create_from_str("void f_ed(void) { union dummy {}; "
                                            "enum item {}; }\n"),
                    &tree) == 0 &&
      tree) {
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* Trailing comma loop reaches end */
  if (cdd_cst_parse(az_span_create_from_str("enum E { E1, };\n"), &tree) == 0 &&
      tree) {
    tree->base_tokens->size = 5;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    tree->base_tokens->size = 7;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* Empty struct at EOF */
  if (cdd_cst_parse(az_span_create_from_str("struct S {};\n"), &tree) == 0 &&
      tree) {
    tree->base_tokens->size = 3;
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    tree->base_tokens->size = 6;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* Elvis with comma operator */
  if (cdd_cst_parse(az_span_create_from_str("int f_c_elv(int a, int b) { "
                                            "return a, a ?: b; }\n"),
                    &tree) == 0 &&
      tree) {
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* Range without case or delimiter */
  if (cdd_cst_parse(az_span_create_from_str("int val = 1 ... 5;\n"), &tree) ==
          0 &&
      tree) {
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  if (cdd_cst_parse(az_span_create_from_str(
                        "int f_br(void) { { 1 ... 5; } return 0; }\n"),
                    &tree) == 0 &&
      tree) {
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* Single & before local label */
  if (cdd_cst_parse(az_span_create_from_str(
                        "void f_lbl_amp(void) { __label__ l1; void *p = "
                        "&l1; (void)p; l1:; }\n"),
                    &tree) == 0 &&
      tree) {
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* 9. L1676: cast closed by RBRACE instead of RPAREN */
  if (cdd_cst_parse(
          az_span_create_from_str("void f(void) { int x; (int)x = 1; }\n"),
          &tree) == 0 &&
      tree) {
    size_t ti;
    for (ti = 0; ti < tree->base_tokens->size; ti++) {
      if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RPAREN) {
        tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RBRACE;
        break;
      }
    }
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* 10. Elvis RBRACKET and RBRACE before ?: */
  if (cdd_cst_parse(
          az_span_create_from_str("int f(int a, int b) { int arr[10]; int z = "
                                  "arr[a] ?: b; return z; }\n"),
          &tree) == 0 &&
      tree) {
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  if (cdd_cst_parse(
          az_span_create_from_str("int f(int a, int b) { int z = ({ int v = a; "
                                  "v; }) ?: b; return z; }\n"),
          &tree) == 0 &&
      tree) {
    g_cdd_last_alloc_err = cdd_transform_gnu(tree, &config);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* 11. Cover remaining branches in gnu_standardizer_helpers.c */
  {
    struct gnu_standardizer_ctx_t gctx_empty;
    const char *inf_ty = NULL;
    char eval_b[64];
    int is_tn = 0;
    int flag_out = 0;
    cdd_transform_config_t cfg_tmp;

    memset(&gctx_empty, 0, sizeof(gctx_empty));
    memset(&cfg_tmp, 0, sizeof(cfg_tmp));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("&x"), &tree));
    /* cdd_asm_visitor with gctx->tree == NULL */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_asm_visitor(tree->root, &gctx_empty));
    /* cdd_infer_type returning non-canonical "int *" -> fallback to "int" */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_infer_type(tree->base_tokens->tokens, 2, &inf_ty));
    ASSERT_STR_EQ("int", inf_ty);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;

    /* cdd_infer_type where cdd_cst_eval_tokens_type sets is_tn = 1 */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("(_Bool)"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_infer_type(tree->base_tokens->tokens, 3, &inf_ty));
    ASSERT_STR_EQ("int", inf_ty);

    /* cdd_eval_expr_type_scoped branches */
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_eval_expr_type_scoped(NULL, NULL, tree->base_tokens->tokens,
                                        1, 0, NULL, 16, &is_tn));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_eval_expr_type_scoped(NULL, NULL, tree->base_tokens->tokens,
                                        1, 0, eval_b, 0, &is_tn));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_eval_expr_type_scoped(NULL, NULL, NULL, 1, 0, eval_b,
                                        sizeof(eval_b), NULL));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_eval_expr_type_scoped(NULL, NULL, tree->base_tokens->tokens,
                                        0, 0, eval_b, sizeof(eval_b), &is_tn));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_eval_expr_type_scoped(NULL, NULL, tree->base_tokens->tokens,
                                        1, 0, eval_b, sizeof(eval_b), &is_tn));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_eval_expr_type_scoped(
                                 &gctx_empty, NULL, tree->base_tokens->tokens,
                                 1, 0, eval_b, sizeof(eval_b), &is_tn));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;

    /* gnu_is_msvc_target and gnu_is_strict_iso_c89 branches */
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, gnu_is_msvc_target(&cfg_tmp, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              gnu_is_strict_iso_c89(&cfg_tmp, NULL));
    cfg_tmp.msvc_ver = 1900;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_is_msvc_target(&cfg_tmp, &flag_out));
    ASSERT_EQ(1, flag_out);
  }

  /* 12. Cover remaining lines and OOM paths in gnu_standardizer.c */
  {
    struct gnu_standardizer_ctx_t gctx_tmp;
    cdd_transform_config_t cfg_tmp;
    int fi;
    const char *nest_src =
        "void outer1(void) {\n"
        "  struct P { int m; } s;\n"
        "  struct P *sp = &s;\n"
        "  int cap = 1;\n"
        "  static int nest_void(void) { int loc = 2; return cap + cap + loc + "
        "s.m + sp->m; }\n"
        "  int nest_empty() { return cap; }\n"
        "  int nest_fp(int (*cb)(int)) { return cb ? cb(cap) : cap; }\n"
        "  int r = nest_void() + nest_empty() + nest_fp((0));\n"
        "}\n";
    const char *filter_src =
        "void outer_filters(void) {\n"
        "  int sizeof(int x) { return x; }\n"
        "  typedef int f_td(void) { return 0; }\n"
        "  int v_eq = f_eq(void) { return 0; }\n"
        "  int fn_long_01234567890123456789012345678901234567890123456789"
        "0123456789012345678901234567890123456789012345678901234567890123456789"
        "(void) { return 0; }\n"
        "}\n";
    const char *oom_gnu_cases[] = {
        "void out(void) { int c = 1; int nf(void) { return c; } "
        "int nf2(int a) { return c + a; } nf(); nf2((2)); }\n",
        "void f_magic(void) { const char *p = __FUNCTION__; "
        "__asm__(\"\" ::: \"memory\"); }\n",
        "__int128 g_i128 = 1; int f_bi(unsigned int x) { return "
        "__builtin_clz(x); }\n"};
    size_t ci;

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, gnu_standardize_fn(NULL));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(nest_src), &tree));
    memset(&gctx_tmp, 0, sizeof(gctx_tmp));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_fn_ctx(tree, &gctx_tmp));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;

    memset(&cfg_tmp, 0, sizeof(cfg_tmp));
    cfg_tmp.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(nest_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg_tmp));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(filter_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg_tmp));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;

    for (ci = 0; ci < sizeof(oom_gnu_cases) / sizeof(oom_gnu_cases[0]); ci++) {
      for (fi = 1; fi <= 35; fi++) {
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(oom_gnu_cases[ci]), &tree));
        g_gnu_alloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg_tmp);
        g_gnu_alloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;

        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(oom_gnu_cases[ci]), &tree));
        g_gnu_replace_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg_tmp);
        g_gnu_replace_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;

        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(oom_gnu_cases[ci]), &tree));
        g_gnu_bld_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg_tmp);
        g_gnu_bld_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;

        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(oom_gnu_cases[ci]), &tree));
        g_cdd_strdup_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg_tmp);
        g_cdd_strdup_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;

        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(oom_gnu_cases[ci]), &tree));
        g_cdd_alloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg_tmp);
        g_cdd_alloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;

        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(oom_gnu_cases[ci]), &tree));
        g_cdd_cst_alloc_token_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg_tmp);
        g_cdd_cst_alloc_token_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;

        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(oom_gnu_cases[ci]), &tree));
        g_cdd_cst_realloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg_tmp);
        g_cdd_cst_realloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;

        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(oom_gnu_cases[ci]), &tree));
        g_cdd_cst_alloc_node_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg_tmp);
        g_cdd_cst_alloc_node_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
      }
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(oom_gnu_cases[ci]), &tree));
      g_gnu_find_fail = 1;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg_tmp);
      g_gnu_find_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
  }

  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_ranges_and_fn_edges.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_ranges_and_fn_edges(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  /* 1. Range decoder & evaluator edges in gnu_standardizer_ranges.c */
  {
    const char *re1 = "void f_rng(int x) {\n"
                      "  int non_enum = 1;\n"
                      "  int a1[] = { [0 ... 1] = {1, 2} };\n"
                      "  switch (x) {\n"
                      "    case L'a' ... L'c': break;\n"
                      "    case '\\x00410' ... '\\x00412': break;\n"
                      "    case '\\x/' ... 'z': break;\n"
                      "    case '\\x@' ... 'z': break;\n"
                      "    case '\\!' ... '~': break;\n"
                      "    case '\\0123' ... '\\0125': break;\n"
                      "    case '\\0!' ... 'z': break;\n"
                      "    case '\\08' ... 'z': break;\n";
    const char *re2 =
        "    case -0b10 ... 0b11: break;\n"
        "    case 0b2 ... 1: break;\n"
        "    case 0b10000000000000000000000000000000000000000000000000000000000"
        "000000 ... 1: break;\n"
        "    case 0.0 ... 1: break;\n"
        "    case 0u ... 10: break;\n"
        "    case non_enum ... 5: break;\n"
        "    case '\\x7e' ... '\\x7f': break;\n"
        "    case 'a' ... 100: break;\n"
        "  }\n"
        "  int a2[] = { [0 ... 1] = a1[0], 9 };\n"
        "  { } 1 ... 2;\n"
        "}\n"
        "int g_top = (1 ... 2);\n";
    char range_edges[1024];
    CDD_SNPRINTF(range_edges, sizeof(range_edges), "%s%s", re1, re2);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(range_edges), &tree));
    /* Run gnu_standardize_ranges directly first so 0b... literals reach it */
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_ranges(tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* Range with >128-char identifier, empty gctx->sem_env, unclosed char,
     enum with has_enum_value == 0, gnu_find_node fail, and EOF range init */
  {
    struct gnu_standardizer_ctx_t empty_gctx;
    char long_case[320];
    memset(&empty_gctx, 0, sizeof(empty_gctx));
    memset(long_case, 'A', 175);
    memcpy(long_case, "void f(int x){switch(x){case ", 29);
    memcpy(long_case + 169, " ... 2: break;}}", 17);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(long_case), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_ranges_ctx(tree, &empty_gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Short identifier with gctx != NULL && gctx->sem_env == NULL */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(
                      "void f(int x){switch(x){case E_SHORT ... 2: break;}}"),
                  &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_ranges_ctx(tree, &empty_gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f(int x){switch(x){case 'a' ... "
                                "'b': break;}}"),
                            &tree));
    /* Mutate first CHAR token to "L'a'" (raw[0] != '\''), second to "'b" */
    {
      size_t ti;
      int seen_ch = 0;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_CHAR) {
          if (!seen_ch) {
            tree->base_tokens->tokens[ti].start = (const uint8_t *)"L'a'";
            tree->base_tokens->tokens[ti].length = 4;
            seen_ch = 1;
          } else {
            tree->base_tokens->tokens[ti].start = (const uint8_t *)"'ba";
            tree->base_tokens->tokens[ti].length = 3;
            break;
          }
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_ranges(tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Mutate NUMBER token to invalid 3-byte binary "0b2" */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "void f(int x){switch(x){case 1 ... 2: break;}}"),
                      &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_NUMBER) {
          tree->base_tokens->tokens[ti].start = (const uint8_t *)"0b2";
          tree->base_tokens->tokens[ti].length = 3;
          break;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_ranges(tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Enum constant with has_enum_value = 0 and g_gnu_find_fail = 1 */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(
                      "enum E { EA = 1 }; void f(int x){switch(x){case EA ... "
                      "3: break;}}"),
                  &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info_ex(
                                 tree, NULL, 0, &empty_gctx.sem_env));
    {
      cdd_cst_symbol_t *es = NULL;
      if (cdd_cst_scope_lookup_symbol(empty_gctx.sem_env, "EA",
                                      CDD_CST_SYMBOL_ENUM_CONSTANT,
                                      &es) == CDD_C_SUCCESS &&
          es) {
        es->has_enum_value = 0;
      }
    }
    g_gnu_find_fail = 1;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_ranges_ctx(tree, &empty_gctx));
    g_gnu_find_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(empty_gctx.sem_env));
    empty_gctx.sem_env = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Unterminated array range initializer at EOF */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("int a = [0 ... 1] = 5"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_ranges(tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. Nested function & gnu_standardize_fn edges in gnu_standardizer.c */
  {
    /* Direct gnu_standardize_fn (gctx == NULL) on nested function */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(
                      "void outer(void) { static int inner(void) { return 1; } "
                      "inner(); }"),
                  &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_fn(tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Capturing >32 outer vars, >64 outer/inner vars, >=96-char var, static
       nested fn, single non-void param token, and non-call identifier match */
    {
      char big_fn[8192];
      size_t pos = 0;
      int k;
      char long_id[110];
      memset(long_id, 'v', 100);
      long_id[100] = '\0';
      pos += (size_t)CDD_SNPRINTF(big_fn + pos, sizeof(big_fn) - pos,
                                  "typedef int T444; void outer(void) {\n");
      pos += (size_t)CDD_SNPRINTF(big_fn + pos, sizeof(big_fn) - pos,
                                  "  int %s = 0;\n", long_id);
      for (k = 0; k < 66; k++) {
        pos += (size_t)CDD_SNPRINTF(big_fn + pos, sizeof(big_fn) - pos,
                                    "  int o%d = %d;\n", k, k);
      }
      pos += (size_t)CDD_SNPRINTF(big_fn + pos, sizeof(big_fn) - pos,
                                  "  static int inner1(int) {\n");
      for (k = 0; k < 66; k++) {
        pos += (size_t)CDD_SNPRINTF(big_fn + pos, sizeof(big_fn) - pos,
                                    "    int i%d = %d;\n", k, k);
      }
      pos += (size_t)CDD_SNPRINTF(big_fn + pos, sizeof(big_fn) - pos,
                                  "    int s = %s", long_id);
      for (k = 0; k < 40; k++) {
        pos += (size_t)CDD_SNPRINTF(big_fn + pos, sizeof(big_fn) - pos,
                                    " + o%d", k);
      }
      pos += (size_t)CDD_SNPRINTF(
          big_fn + pos, sizeof(big_fn) - pos,
          ";\n    return s;\n  }\n"
          "  inline int inner2(T444) { return o10; }\n"
          "  int proto_only(int a);\n"
          "  struct SLoc { int m; } fn_after(void) { return (struct SLoc){0}; "
          "}\n"
          "  inner1(;\n"
          "}\n"
          "(MACRO_FN)(void) {}\n");
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(big_fn), &tree));
      /* Also inject one outer variable symbol with NULL type_str & semicolon
         before '(' synthetic node inside block */
      {
        struct gnu_standardizer_ctx_t gctx;
        cdd_cst_node_t *syn_fn = NULL;
        cdd_cst_node_t *sub_u = NULL;
        cdd_cst_node_t *sub_u2 = NULL;
        cdd_token_t *st1 = NULL;
        cdd_token_t *st2 = NULL;
        cdd_token_t *st3 = NULL;
        memset(&gctx, 0, sizeof(gctx));
        gctx.config = &cfg;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
        /* Find outer function scope and add a variable with type_str == NULL */
        if (gctx.sem_env->global_scope->num_children > 0) {
          cdd_cst_scope_t *osc = gctx.sem_env->global_scope->children[0];
          cdd_cst_scope_t *saved = gctx.sem_env->current_scope;
          gctx.sem_env->current_scope = osc;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_scope_add_symbol(gctx.sem_env, "null_typed_v",
                                             CDD_CST_SYMBOL_VARIABLE, NULL));
          gctx.sem_env->current_scope = saved;
        }
        /* Synthetic FUNCTION_DEFINITION nodes inside block */
        if (tree->root->num_children > 1) {
          cdd_cst_node_t *fn_outer = tree->root->children[1].val.node;
          size_t bi;
          for (bi = 0; bi < fn_outer->num_children; bi++) {
            if (fn_outer->children[bi].kind == CDD_CST_CHILD_NODE &&
                fn_outer->children[bi].val.node->kind == CDD_CST_BLOCK) {
              cdd_cst_node_t *blk = fn_outer->children[bi].val.node;
              ASSERT_EQ(
                  CDD_C_SUCCESS,
                  cdd_cst_alloc_node(CDD_CST_FUNCTION_DEFINITION, &syn_fn));
              ASSERT_EQ(
                  CDD_C_SUCCESS,
                  cdd_cst_create_token(tree, CDD_TOKEN_SEMICOLON, ";", &st1));
              ASSERT_EQ(
                  CDD_C_SUCCESS,
                  cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "sf", &st2));
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_create_token(
                                           tree, CDD_TOKEN_LPAREN, "(", &st3));
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(syn_fn, st1));
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(syn_fn, st2));
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(syn_fn, st3));
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(blk, syn_fn));

              /* Second synthetic FUNCTION_DEFINITION: child_node before 'sf2',
                 and non-BLOCK child_node after '(' */
              syn_fn = NULL;
              ASSERT_EQ(
                  CDD_C_SUCCESS,
                  cdd_cst_alloc_node(CDD_CST_FUNCTION_DEFINITION, &syn_fn));
              ASSERT_EQ(CDD_C_SUCCESS,
                        cdd_cst_alloc_node(CDD_CST_UNKNOWN, &sub_u));
              ASSERT_EQ(CDD_C_SUCCESS,
                        cdd_cst_alloc_node(CDD_CST_UNKNOWN, &sub_u2));
              ASSERT_EQ(CDD_C_SUCCESS,
                        cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "sf2",
                                             &st2));
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_create_token(
                                           tree, CDD_TOKEN_LPAREN, "(", &st3));
              ASSERT_EQ(CDD_C_SUCCESS,
                        cdd_cst_append_child_node(syn_fn, sub_u));
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(syn_fn, st2));
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(syn_fn, st3));
              ASSERT_EQ(CDD_C_SUCCESS,
                        cdd_cst_append_child_node(syn_fn, sub_u2));
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(blk, syn_fn));

              /* Third synthetic FUNCTION_DEFINITION: child_node immediately
                 before '(' (j > 0 && children[j - 1].kind != CHILD_TOKEN) */
              syn_fn = NULL;
              sub_u = NULL;
              ASSERT_EQ(
                  CDD_C_SUCCESS,
                  cdd_cst_alloc_node(CDD_CST_FUNCTION_DEFINITION, &syn_fn));
              ASSERT_EQ(CDD_C_SUCCESS,
                        cdd_cst_alloc_node(CDD_CST_UNKNOWN, &sub_u));
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_create_token(
                                           tree, CDD_TOKEN_LPAREN, "(", &st3));
              ASSERT_EQ(CDD_C_SUCCESS,
                        cdd_cst_append_child_node(syn_fn, sub_u));
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(syn_fn, st3));
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(blk, syn_fn));
              break;
            }
          }
        }
        ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_fn_ctx(tree, &gctx));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Outer function captures null_typed_v referenced in inner nested fn */
    {
      struct gnu_standardizer_ctx_t gctx;
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "void outer(void) { int inner2(int x) { return ntv + "
                        "x; } inner2(1); }"),
                    &tree));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
      if (gctx.sem_env->global_scope->num_children > 0) {
        cdd_cst_scope_t *osc = gctx.sem_env->global_scope->children[0];
        cdd_cst_scope_t *saved = gctx.sem_env->current_scope;
        gctx.sem_env->current_scope = osc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_scope_add_symbol(gctx.sem_env, "ntv",
                                           CDD_CST_SYMBOL_VARIABLE, NULL));
        gctx.sem_env->current_scope = saved;
      }
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_fn_ctx(tree, &gctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_GNU_STANDARDIZER_INTERNALS_COVERAGE_H */
