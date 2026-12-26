/**
 * @file test_safe_crt_branches.h
 * @brief Branch and OOM unit tests for the Safe CRT transformer.
 */

#ifndef TEST_CDD_TRANSFORM_SAFE_CRT_BRANCHES_H
#define TEST_CDD_TRANSFORM_SAFE_CRT_BRANCHES_H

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
#include "c_str_span.h"
/* clang-format on */

extern C_CDD_EXPORT int g_safe_crt_malloc_fail;
extern C_CDD_EXPORT int g_cdd_cst_alloc_node_fail;
extern C_CDD_EXPORT int g_cdd_query_err_fail;
/** @brief Test definition g_fail_io_after. */
extern C_CDD_EXPORT int g_fail_io_after;
#ifdef CDD_BUILD_TESTS
extern C_CDD_EXPORT int g_mock_safe_crt_rules_fail;
extern C_CDD_EXPORT int g_mock_find_and_mark_fopen_fail;
extern C_CDD_EXPORT int g_mock_check_unsupported_calls_fail;
#endif

/**
 * @brief Unit test test_cdd_transform_safe_crt_oom_malloc.
 * @return Greatest test result.
 */
TEST test_cdd_transform_safe_crt_oom_malloc(void) {
#ifdef CDD_BUILD_TESTS
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t config;
  int i;
  const char code[] = "void f() { char *p = malloc; strcpy(p, \"a\"); }";
  memset(&config, 0, sizeof(config));
  for (i = 1; i <= 20; i++) {
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
    ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
    g_safe_crt_malloc_fail = i;
    g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  }
  g_safe_crt_malloc_fail = 0;
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
#endif
  PASS();
}

/**
 * @brief Unit test test_cdd_transform_safe_crt_oom.
 * @return Greatest test result.
 */
TEST test_cdd_transform_safe_crt_oom(void) {
#ifdef CDD_BUILD_TESTS
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_tree_t *tree2 = NULL;

  const char code[] = {
      'v',  'o', 'i', 'd',  ' ', 'f',  '(', ')', ' ',  '{', ' ', 'c',  'h',
      'a',  'r', ' ', 'b',  'u', 'f',  '[', '1', '0',  ']', ';', ' ',  'c',
      'h',  'a', 'r', ' ',  '*', 'p',  ';', ' ', 'd',  'o', 'u', 'b',  'l',
      'e',  ' ', 'd', ';',  ' ', 'w',  'c', 'h', 'a',  'r', '_', 't',  ' ',
      'w',  'b', 'u', 'f',  '[', '1',  '0', ']', ';',  ' ', 'p', ' ',  '=',
      ' ',  'i', 'f', ' ',  '(', '1',  ')', ' ', 's',  't', 'r', 't',  'o',
      'k',  '(', 'b', 'u',  'f', ',',  ' ', '"', 'a',  '"', ')', ';',  ' ',
      'i',  'f', ' ', '(',  '1', ')',  ' ', 'p', ' ',  '=', ' ', 'w',  'c',
      's',  't', 'o', 'k',  '(', 'w',  'b', 'u', 'f',  ',', ' ', 'L',  '"',
      'a',  '"', ')', ';',  ' ', 'i',  'f', ' ', '(',  '1', ')', ' ',  '_',
      'm',  'b', 's', 't',  'o', 'k',  '(', 'b', 'u',  'f', ',', ' ',  '"',
      'a',  '"', ')', ';',  ' ', 'i',  'f', ' ', '(',  '1', ')', ' ',  's',
      't',  'r', 'e', 'r',  'r', 'o',  'r', '(', '1',  ')', ';', ' ',  'i',
      'f',  ' ', '(', '1',  ')', ' ',  '_', 'w', 'c',  's', 'e', 'r',  'r',
      'o',  'r', '(', '1',  ')', ';',  ' ', 'i', 'f',  ' ', '(', '1',  ')',
      ' ',  '_', 'e', 'c',  'v', 't',  '(', 'd', ',',  ' ', '1', ',',  ' ',
      '0',  ',', ' ', '0',  ')', ';',  ' ', 'i', 'f',  ' ', '(', '1',  ')',
      ' ',  '_', 'f', 'c',  'v', 't',  '(', 'd', ',',  ' ', '1', ',',  ' ',
      '0',  ',', ' ', '0',  ')', ';',  ' ', 'i', 'f',  ' ', '(', '1',  ')',
      ' ',  'c', 't', 'i',  'm', 'e',  '(', 'N', 'U',  'L', 'L', ')',  ';',
      ' ',  'i', 'f', ' ',  '(', '1',  ')', ' ', 'g',  'e', 't', 'e',  'n',
      'v',  '(', '"', 'A',  '"', ')',  ';', ' ', 'F',  'I', 'L', 'E',  ' ',
      '*',  'f', ';', '\n', '#', 'i',  'f', ' ', 'd',  'e', 'f', 'i',  'n',
      'e',  'd', ' ', '(',  '_', 'M',  'S', 'C', '_',  'V', 'E', 'R',  ')',
      '\n', ' ', ' ', 'i',  'f', ' ',  '(', 'f', 'o',  'p', 'e', 'n',  '_',
      's',  '(', '&', 'f',  ',', ' ',  '"', 'A', '"',  ',', ' ', '"',  'B',
      '"',  ')', ' ', '!',  '=', ' ',  '0', ')', ' ',  'f', ' ', '=',  ' ',
      'N',  'U', 'L', 'L',  ';', '\n', '#', 'e', 'l',  's', 'e', '\n', ' ',
      ' ',  'f', ' ', '=',  ' ', 'f',  'o', 'p', 'e',  'n', '(', '"',  'A',
      '"',  ',', ' ', '"',  'B', '"',  ')', ';', '\n', '#', 'e', 'n',  'd',
      'i',  'f', ' ', '\n', 'i', 'f',  ' ', '(', '1',  ')', ' ', '_',  'w',
      'g',  'e', 't', 'e',  'n', 'v',  '(', 'L', '"',  'A', '"', ')',  ';',
      ' ',  's', 't', 'r',  'c', 'p',  'y', '(', 'b',  'u', 'f', ',',  ' ',
      '"',  'a', 'b', 'c',  '"', ')',  ';', ' ', '}',  '\0'};
  cdd_transform_config_t config = {0,
                                   2,
                                   0,
                                   1,
                                   0,
                                   CDD_TARGET_PROFILE_DEFAULT,
                                   0,
                                   0,
                                   CDD_VLA_MODE_ALLOCA,
                                   CDD_SAFE_CRT_OFF,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   NULL,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0,
                                   NULL,
                                   0};

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));

  {
    int i;
    for (i = 1; i <= 200; i++) {
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
      ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
      g_safe_crt_malloc_fail = i;
      g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
      g_safe_crt_malloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
    for (i = 1; i <= 20; i++) {
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
      ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
      g_cdd_cst_alloc_node_fail = i;
      g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
      g_cdd_cst_alloc_node_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
  }

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  g_cdd_cst_alloc_node_fail = 3;
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  g_cdd_cst_alloc_node_fail = 0;
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  g_cdd_query_err_fail = 1;
  ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_transform_safe_crt(tree, &config));
  g_cdd_query_err_fail = 0;
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  g_safe_crt_malloc_fail = 2;
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  g_safe_crt_malloc_fail = 0;
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;
  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  g_safe_crt_malloc_fail = 15;
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  g_safe_crt_malloc_fail = 14;
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  g_safe_crt_malloc_fail = 13;
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  g_safe_crt_malloc_fail = 12;
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  g_safe_crt_malloc_fail = 11;
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  g_safe_crt_malloc_fail = 10;
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  g_safe_crt_malloc_fail = 9;
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  g_safe_crt_malloc_fail = 8;
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  g_safe_crt_malloc_fail = 7;
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  g_safe_crt_malloc_fail = 0;
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  g_safe_crt_malloc_fail = 3;
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  g_safe_crt_malloc_fail = 0;
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  g_safe_crt_malloc_fail = 4;
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  g_safe_crt_malloc_fail = 0;
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  g_safe_crt_malloc_fail = 5;
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
  g_safe_crt_malloc_fail = 0;
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree2));
  g_cdd_last_alloc_err = cdd_transform_safe_crt(tree2, &config);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree2);

  {
    const char *code9 =
        "void edge9() { char buf[256]; strcpy(malloc(10), \"a\"); "
        "str"
        "cpy(calloc(1, 10), \"a\"); strcpy(realloc(NULL, 10), \"a\"); }";
    cdd_cst_tree_t *tree9 = NULL;
    ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code9), &tree9));
    ASSERT_EQ(0, cdd_transform_safe_crt(tree9, &config));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree9);

    {
      const char *code10 = "void edge10() { scanf(\"%s\", NULL); }";
      cdd_cst_tree_t *tree10 = NULL;
      ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code10), &tree10));
      ASSERT_EQ(0, cdd_transform_safe_crt(tree10, &config));
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree10);

      {
        const char *code11 = "void edge11() { scanf(\"%s\", 0); }";
        cdd_cst_tree_t *tree11 = NULL;
        ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code11), &tree11));
        ASSERT_EQ(0, cdd_transform_safe_crt(tree11, &config));
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree11);

        {
          const char code12[] = {
              118, 111, 105, 100, 32,  101, 100, 103, 101, 49,  50,  40,  41,
              32,  123, 32,  99,  104, 97,  114, 32,  98,  117, 102, 91,  49,
              48,  93,  59,  32,  115, 99,  97,  110, 102, 40,  34,  37,  115,
              32,  37,  115, 32,  37,  115, 32,  37,  115, 32,  37,  115, 32,
              37,  115, 32,  37,  115, 32,  37,  115, 32,  37,  115, 32,  37,
              115, 32,  37,  115, 32,  37,  115, 32,  37,  115, 32,  37,  115,
              32,  37,  115, 32,  37,  115, 32,  37,  115, 32,  37,  115, 32,
              37,  115, 32,  37,  115, 32,  37,  115, 32,  37,  115, 32,  37,
              115, 32,  37,  115, 32,  37,  115, 32,  37,  115, 32,  37,  115,
              32,  37,  115, 32,  37,  115, 32,  37,  115, 32,  37,  115, 32,
              37,  115, 32,  37,  115, 32,  37,  115, 34,  44,  32,  98,  117,
              102, 44,  32,  98,  117, 102, 44,  32,  98,  117, 102, 44,  32,
              98,  117, 102, 44,  32,  98,  117, 102, 44,  32,  98,  117, 102,
              44,  32,  98,  117, 102, 44,  32,  98,  117, 102, 44,  32,  98,
              117, 102, 44,  32,  98,  117, 102, 44,  32,  98,  117, 102, 44,
              32,  98,  117, 102, 44,  32,  98,  117, 102, 44,  32,  98,  117,
              102, 44,  32,  98,  117, 102, 44,  32,  98,  117, 102, 44,  32,
              98,  117, 102, 44,  32,  98,  117, 102, 44,  32,  98,  117, 102,
              44,  32,  98,  117, 102, 44,  32,  98,  117, 102, 44,  32,  98,
              117, 102, 44,  32,  98,  117, 102, 44,  32,  98,  117, 102, 44,
              32,  98,  117, 102, 44,  32,  98,  117, 102, 44,  32,  98,  117,
              102, 44,  32,  98,  117, 102, 44,  32,  98,  117, 102, 44,  32,
              98,  117, 102, 44,  32,  98,  117, 102, 44,  32,  98,  117, 102,
              44,  32,  98,  117, 102, 44,  32,  98,  117, 102, 41,  59,  32,
              125, 0};
          cdd_cst_tree_t *tree12 = NULL;
          ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code12), &tree12));
          ASSERT_EQ(0, cdd_transform_safe_crt(tree12, &config));
          g_cdd_last_alloc_err = cdd_cst_tree_free(tree12);

#endif
          g_fail_io_after = -1;
          PASS();
        }
      }
    }
  }
}

/**
 * @brief Unit test test_cdd_transform_safe_crt_needs_buffers.
 * @return Greatest test result.
 */
TEST test_cdd_transform_safe_crt_needs_buffers(void) {
  cdd_transform_config_t config;
  cdd_cst_tree_t *tree = NULL;
  const char *snippets[] = {
      "void test_err_noindent(void){\nchar *msg = strerror(1);\n}\n",
      "void test_err(void) {\n  char *msg = strerror(1);\n}\n",
      "void test_wcserr(void) {\n  wchar_t *msg = _wcserror(1);\n}\n",
      "void test_strtok(void) {\n  char buf[32];\n  char *tok = strtok(buf, "
      "\",\");\n}\n",
      "void test_wcstok(void) {\n  wchar_t buf[32];\n  wchar_t *tok = "
      "wcstok(buf, L\",\");\n}\n",
      "void test_mbstok(void) {\n  unsigned char buf[32];\n  unsigned char "
      "*tok = _mbstok(buf, (unsigned char *)\",\");\n}\n",
      "void test_ecvt(void) {\n  int dec, sign;\n  char *res = _ecvt(3.14, 2, "
      "&dec, &sign);\n}\n",
      "void test_fcvt(void) {\n  int dec, sign;\n  char *res = _fcvt(3.14, 2, "
      "&dec, &sign);\n}\n",
      "void test_getenv(void) {\n  char *val = getenv(\"PATH\");\n}\n",
      "void test_wgetenv(void) {\n  wchar_t *val = _wgetenv(L\"PATH\");\n}\n",
      "void test_putenv(void) {\n  _putenv(\"KEY=VAL\");\n}\n",
      "void test_wputenv(void) {\n  _wputenv(L\"KEY=VAL\");\n}\n",
      "void test_qsort(void) {\n  int arr[4];\n  qsort(arr, 4, sizeof(int), "
      "NULL);\n}\n"};
  size_t i;
  memset(&config, 0, sizeof(config));

  for (i = 0; i < sizeof(snippets) / sizeof(snippets[0]); ++i) {
    cdd_c_error_t rc_t;
    ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(snippets[i]), &tree));
    rc_t = cdd_transform_safe_crt(tree, &config);
    ASSERT_EQ(0, rc_t);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  PASS();
}

/**
 * @brief Unit test test_cdd_transform_safe_crt_more_cases.
 * @return Greatest test result.
 */
TEST test_cdd_transform_safe_crt_more_cases(void) {
  cdd_transform_config_t config;
  cdd_cst_tree_t *tree = NULL;
  const char *snippets[] = {
      "void test_bare_fopen(void) {\n  fopen(\"a\", \"r\");\n}\n",
      "void test_splitpath_null(void) {\n  char drive[3];\n  char dir[256];\n  "
      "char fname[256];\n  char ext[256];\n  _splitpath(\"path\", drive, dir, "
      "NULL, 0);\n}\n",
      "void test_malloc_ident(void) { char *p = malloc; strcpy(p, \"a\"); }\n",
      "void test_putenv_var(void) {\n  char *var = \"KEY=VAL\";\n  "
      "_putenv(var);\n}\n",
      "void test_decl_fopen(void) {\n  FILE *f = fopen(\"a\", \"r\");\n}\n",
      "void test_decl_fopen_ptr(void) {\n  FILE **fp;\n  *fp = fopen(\"a\", "
      "\"r\");\n}\n",
      "void test_struct_fopen(void) {\n  struct S { FILE *f; } s;\n  s.f = "
      "fopen(\"a\", \"r\");\n}\n",
      "void test_scanf_brackets(void) {\n  char buf[32];\n  sscanf(\"str\", "
      "\"%*10[a-z] %*s %10[^]a] %10[]a] %10[a-z] %*c %10C %10S\", buf, buf, "
      "buf, buf, buf);\n}\n",
      "void test_inferred_trivia(void) {\n  char dest[10];\n  /*c1*/ "
      "strcpy(/*c2*/ dest /*c3*/, \"test\");\n}\n",
      "void test_equal_trivia(void) {\n  FILE *f;\n  f /*c1*/ = /*c2*/ "
      "fopen(\"a\", \"r\");\n}\n",
      "void test_already_safe(void) {\n  /*CDD_SAFE_CRT*/ strcpy(dest, "
      "\"a\");\n}\n",
      "void test_scanf_no_args(void) {\n  scanf();\n}\n",
      "void test_sscanf_no_args(void) {\n  sscanf(s);\n}\n",

      "void test_assign_dot_fopen(void) {\n  struct S { FILE *f; } s;\n  s.f = "
      "fopen(\"a\", \"r\");\n}\n",
      "void test_assign_star_fopen(void) {\n  FILE *f; FILE **fp = &f;\n  *fp "
      "= fopen(\"a\", \"r\");\n}\n",

      "void test_semicolon_in_call(void) {\n  foo(a; b);\n}\n",
      "void test_call_comma_stop(void) {\n  (a, b);\n}\n",

      "void test_synthesized(void) {\n\n#if defined(_MSC_VER)\n  int x = "
      "1;\n#endif\n}\n",

      "void test_bare_w_fopen(void) {\n  _wfopen(\"a\", \"r\");\n}\n",
      "void test_bare_freopen(void) {\n  FILE *f = NULL;\n  freopen(\"a\", "
      "\"r\", f);\n}\n",
      "void test_bare_tmpfile(void) {\n  tmpfile();\n}\n",
      "void test_arrow_fopen(void) {\n  struct S { FILE *f; } *s;\n  s->f = "
      "fopen(\"a\", \"r\");\n}\n",
      "void test_bracket_fopen(void) {\n  FILE *arr[2];\n  arr[0] = "
      "fopen(\"a\", \"r\");\n}\n",
      "void test_arrow_tmpfile(void) {\n  struct S { FILE *f; } *s;\n  s->f = "
      "tmpfile();\n}\n",
      "void test_bracket_tmpfile(void) {\n  FILE *arr[2];\n  arr[0] = "
      "tmpfile();\n}\n",
      "void test_nospace_fopen(void) {\n  FILE *f; f=fopen(\"a\",\"r\");\n}\n",
      "void test_zero_args(void) {\n"
      "  strcpy();\n  strncpy();\n  snprintf();\n  printf();\n  memcpy();\n"
      "  _itoa();\n  gets();\n  _splitpath();\n  _makepath();\n  _gcvt();\n"
      "  mbstowcs();\n  wctomb();\n  _searchenv();\n  getenv();\n  _putenv();\n"
      "  qsort();\n  strtok();\n}\n",
      "void test_extra_funcs1(void) {\n"
      "  char buf[32]; wchar_t wbuf[32]; va_list va; FILE *f = NULL;\n"
      "  _snprintf(buf, 32, \"%s\", \"a\");\n  _vsnprintf(buf, 32, \"%s\", "
      "va);\n"
      "  vprintf(\"%s\", va);\n  vfprintf(f, \"%s\", va);\n"
      "  vfscanf(f, \"%s\", buf);\n  vsscanf(\"s\", \"%s\", buf);\n"
      "  wcscpy(wbuf, L\"a\");\n  wcscat(wbuf, L\"b\");\n"
      "  swprintf(wbuf, 32, L\"%s\", L\"a\");\n  vswprintf(wbuf, 32, L\"%s\", "
      "va);\n"
      "}\n",
      "void test_sscanf_variants(void) {\n"
      "  char s2[16]; char s3[16]; char *fmt = \"%s\"; int d;\n"
      "  sscanf(\"str\", \"%d %% %s\", &d, s2);\n"
      "  sscanf(\"str\", \"%*d %s\", s2);\n"
      "  sscanf(\"str\", \"%*\", s2);\n"
      "  sscanf(\"str\", \"%\", s2);\n"
      "  sscanf(\"str\", fmt, s2, s3, &d);\n"
      "}\n",
      "void test_extra_funcs2(void) {\n"
      "  char buf[32]; wchar_t wbuf[32]; unsigned char mbuf[32]; char s[5];\n"
      "  _mbscpy(mbuf, \"a\");\n  _mbscat(mbuf, \"b\");\n"
      "  _strnset(buf, 'a', 5);\n  _strset(buf, 'a');\n  _mbsset(mbuf, 'a');\n"
      "  _strlwr(buf);\n  _strupr(buf);\n  _mbslwr(mbuf);\n  _mbsupr(mbuf);\n"
      "  _wcslwr(wbuf);\n  _wcsupr(wbuf);\n  tmpnam(buf);\n  strlen(s);\n"
      "  wcsncpy(wbuf, L\"a\", 5);\n  wcsncat(wbuf, L\"b\", 5);\n"
      "}\n",
      "void test_extra_funcs3(void) {\n"
      "  char buf[32]; wchar_t wbuf[32]; unsigned char mbuf[32];\n"
      "  _mbsncpy(mbuf, \"a\", 5);\n  _mbsncat(mbuf, \"b\", 5);\n  "
      "_mbsnset(mbuf, 'a', 5);\n"
      "  memmove(buf, buf+1, 5);\n  wmemcpy(wbuf, wbuf+1, 5);\n  "
      "wmemmove(wbuf, wbuf+1, 5);\n"
      "  _ltoa(1, buf, 10);\n  _ultoa(1, buf, 10);\n  _i64toa(1, buf, 10);\n  "
      "_ui64toa(1, buf, 10);\n"
      "}\n",
      "void test_extra_funcs4(void) {\n"
      "  char buf[32]; wchar_t wbuf[32];\n"
      "  _itow(1, wbuf, 10);\n  _ltow(1, wbuf, 10);\n  _ultow(1, wbuf, 10);\n"
      "  _wmakepath(wbuf, L\"c\", L\"dir\", L\"f\", L\"ext\");\n  "
      "wcstombs(buf, wbuf, 32);\n"
      "  _wsearchenv(L\"f\", L\"PATH\", wbuf);\n  _strerror(\"msg\");\n"
      "}\n",
      "void test_putenv_no_eq(void) {\n  _putenv(\"NOEQUALS\");\n  "
      "_putenv(\"=VAL\");\n  _wputenv(L\"KEY=VAL\");\n}\n",
      "void test_long_comment(void) {\n  /* a comment with length >= 16 */\n  "
      "char dest[10];\n  strcpy(dest, \"val\");\n}\n",
      "void test_unclosed_scanset(void) {\n  char buf[32];\n  sscanf(\"str\", "
      "\"%[abc\", buf);\n  sscanf(\"str\", \"%[^abc]\", buf);\n}\n",
      "void test_infer_patterns(void) {\n"
      "  char buf[32];\n"
      "  char *p1 = malloc(64);\n"
      "  char *p2 = calloc(10, 4);\n"
      "  char *p3 = realloc(p1, 128);\n"
      "  strcpy(&buf[2], \"a\");\n"
      "  strcpy(buf + 2, \"b\");\n"
      "  strcpy(p1, \"c\");\n"
      "  strcpy(p2, \"d\");\n"
      "  strcpy(p3, \"e\");\n"
      "}\n",
      "void test_pool_expand(void){\n"
      "char b[1];\n"
      "strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");"
      "strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");"
      "strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");"
      "strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");"
      "strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");"
      "strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");"
      "strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");"
      "strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");strcpy(b,\"\");"
      "strcpy(b,\"\");strcpy(b,\"\");\n}\n"

  };
  size_t i;
  memset(&config, 0, sizeof(config));

  for (i = 0; i < sizeof(snippets) / sizeof(snippets[0]); ++i) {
    int p_rc = cdd_cst_parse(az_span_create_from_str(snippets[i]), &tree);
    int t_rc = 0;
    if (p_rc == 0) {
      t_rc = cdd_transform_safe_crt(tree, &config);
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
    ASSERT_EQ(0, p_rc);
    ASSERT_EQ(0, t_rc);
  }
  PASS();
}

/**
 * @brief Unit test test_cdd_transform_safe_crt_oom_all.
 * @return Greatest test result.
 */
TEST test_cdd_transform_safe_crt_oom_all(void) {
#ifdef CDD_BUILD_TESTS
  cdd_cst_tree_t *tree = NULL;
  const char *oom_snippets[] = {
      "void f1() { char buf[10]; wchar_t wbuf[10]; _mbscpy(buf, \"a\"); "
      "wcscat(wbuf, L\"a\"); vsprintf(buf, \"%d\", NULL); swprintf(wbuf, 10, "
      "L\"a\"); vswprintf(wbuf, 10, L\"a\", NULL); _strnset(buf, 'a', 10); "
      "_strset(buf, 'a'); _mbsset(buf, 'a'); }",
      "void f2() { char buf[10]; wchar_t wbuf[10]; _strupr(buf); _mbslwr(buf); "
      "_mbsupr(buf); _wcslwr(wbuf); _wcsupr(wbuf); wcsncpy(wbuf, L\"a\", 5); "
      "wcsncat(wbuf, L\"a\", 5); _mbsncpy(buf, \"a\", 5); _mbsncat(buf, \"a\", "
      "5); _mbsnset(buf, 'a', 5); }",
      "void f3() { char buf[10]; wchar_t wbuf[10]; FILE *f; _snprintf(buf, 10, "
      "\"a\"); _vsnprintf(buf, 10, \"a\", NULL); vfprintf(f, \"a\", NULL); "
      "memmove(buf, \"a\", 5); wmemcpy(wbuf, L\"a\", 5); wmemmove(wbuf, "
      "L\"a\", 5); }",
      "void f4() { char buf[10]; wchar_t wbuf[10]; FILE *f; sscanf(buf, "
      "\"%d\", &f); vscanf(\"%d\", NULL); vfscanf(f, \"%d\", NULL); "
      "vsscanf(buf, \"%d\", NULL); _ltoa(1, buf, 10); _ultoa(1, buf, 10); "
      "_i64toa(1, buf, 10); _ui64toa(1, buf, 10); _itow(1, wbuf, 10); _ltow(1, "
      "wbuf, 10); _ultow(1, wbuf, 10); }",
      "void f5() { char buf[10]; wchar_t wbuf[10]; double d; "
      "_wsplitpath(L\"a\", wbuf, wbuf, wbuf, wbuf); _wmakepath(wbuf, L\"a\", "
      "L\"a\", L\"a\", L\"a\"); _strerror(\"a\"); _fcvt(d, 1, 0, 0); "
      "_mbstok(buf, \"a\"); strcpy(buf, \"a\"); _strlwr(buf); strncpy(buf, "
      "\"a\", 5); snprintf(buf, 10, \"%d\", 1); printf(\"a\"); memcpy(buf, "
      "\"a\", 5); scanf(\"%d\", &f); _itoa(1, buf, 10); _splitpath(\"a\", buf, "
      "buf, buf, buf); _makepath(buf, \"a\", \"a\", \"a\", \"a\"); _gcvt(d, 1, "
      "buf); mbstowcs(wbuf, buf, 10); }",
      "void f6() { char buf[10]; wchar_t wbuf[10]; FILE *f; wctomb(buf, L'a'); "
      "_searchenv(\"a\", \"b\", buf); getenv(\"A\"); _putenv(\"A=B\"); "
      "strerror(1); _wcserror(1); _ecvt(d, 1, 0, 0); strtok(buf, \"a\"); "
      "qsort(buf, 1, 1, NULL); wcstombs(buf, wbuf, 10); _wsearchenv(L\"a\", "
      "L\"b\", wbuf); _wgetenv(L\"A\"); }",
      "void f7() { char buf[10]; wchar_t wbuf[10]; FILE *f; "
      "_wputenv(L\"A=B\"); wcstok(wbuf, L\"a\"); _fcvt(d, 1, 0, 0); fscanf(f, "
      "\"%d\", &f); bsearch(\"a\", buf, 1, 1, NULL); gets(buf); tmpnam(buf); "
      "strlen(buf); vprintf(\"a\", NULL); }",
      "void f8() { char buf[10]; char *p; strncpy(buf + 2, \"a\", 5); "
      "strncpy(buf, (char*)p, 5); strncpy((char*)malloc(10), \"a\", 5); "
      "strncpy((char*)calloc(1, 10), \"a\", 5); strncpy(malloc(10), \"a\", 5); "
      "strncpy(calloc(1, 10), \"a\", 5); }",
      "void f9() { char buf[10]; wchar_t wbuf[10]; char *p; FILE *f; "
      "scanf(\"%s\", buf); fscanf(f, \"%s\", buf); p = strtok(buf, \"a\"); p = "
      "wcstok(wbuf, L\"a\"); p = _mbstok(buf, \"a\"); _splitpath(\"a\", NULL, "
      "buf, 0, buf); _wsplitpath(L\"a\", NULL, wbuf, 0, wbuf); strncpy(buf, "
      "(p), 5); }",
      "void f10() { FILE *f; FILE *f2; FILE *f3; f = // tr\n fopen(\"a\", "
      "\"b\"); f2 = _wfopen(L\"a\", L\"b\"); f3 = freopen(\"a\", \"b\", f); f "
      "= tmpfile(); }",
      "void f11() { char buf[10]; _splitpath(\"a\", buf, buf, buf, buf, "
      "\"extra\"); _makepath(buf, \"a\", \"a\", \"a\", \"a\", \"extra\"); }",
      "void f12() { char buf[10]; _itoa(1, buf, 10); }",
      "void f13() { char buf[10]; _snprintf(buf, 10); }",
      "void f14() { char buf[10]; scanf(\"%s\"); }",
      ("void f15() { FILE *f; fscanf(f); _putenv(\"NOEQUALS\"); FILE *f_decl = "
       "fopen(\"a\", \"b\"); _wputenv(L\"NOEQUALS\"); }")};
  cdd_transform_config_t config;
  int i;
  size_t j;
  memset(&config, 0, sizeof(config));

  for (j = 0; j < 15; j++) {
    for (i = 1; i <= 30000; i++) {
      int rem;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
      ASSERT_EQ(0,
                cdd_cst_parse(az_span_create_from_str(oom_snippets[j]), &tree));
      g_mock_safe_crt_rules_fail = i;
      g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &config);
      rem = g_mock_safe_crt_rules_fail;
      g_mock_safe_crt_rules_fail = 0;
      if (rem > 0) {
        break;
      }
    }
  }
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
#endif
  PASS();
}

/**
 * @brief Unit test test_cdd_transform_safe_crt_mock_fails.
 * @return Greatest test result.
 */
TEST test_cdd_transform_safe_crt_mock_fails(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t config;
  const char code[] = "void f() { char buf[10]; sprintf(buf, \"%d\", 1); }";

  memset(&config, 0, sizeof(config));

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));

  g_mock_find_and_mark_fopen_fail = 1;
  ASSERT_NEQ(CDD_C_SUCCESS, cdd_transform_safe_crt(tree, &config));
  g_mock_find_and_mark_fopen_fail = 0;

  g_mock_check_unsupported_calls_fail = 1;
  ASSERT_NEQ(CDD_C_SUCCESS, cdd_transform_safe_crt(tree, &config));
  g_mock_check_unsupported_calls_fail = 0;

  g_mock_find_and_mark_fopen_fail = 2;
  ASSERT_NEQ(CDD_C_SUCCESS, cdd_transform_safe_crt(tree, &config));
  g_mock_find_and_mark_fopen_fail = 0;

  g_mock_check_unsupported_calls_fail = 2;
  ASSERT_NEQ(CDD_C_SUCCESS, cdd_transform_safe_crt(tree, &config));
  g_mock_check_unsupported_calls_fail = 0;

  g_mock_find_and_mark_fopen_fail = 3;
  ASSERT_NEQ(CDD_C_SUCCESS, cdd_transform_safe_crt(tree, &config));
  g_mock_find_and_mark_fopen_fail = 0;

  g_mock_check_unsupported_calls_fail = 3;
  ASSERT_NEQ(CDD_C_SUCCESS, cdd_transform_safe_crt(tree, &config));
  g_mock_check_unsupported_calls_fail = 0;

  g_mock_check_unsupported_calls_fail = 4;
  ASSERT_NEQ(CDD_C_SUCCESS, cdd_transform_safe_crt(tree, &config));
  g_mock_check_unsupported_calls_fail = 0;

  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  ASSERT_EQ(0,
            cdd_cst_parse(az_span_create_from_str("void f() { int x = (1); }"),
                          &tree));
  g_mock_check_unsupported_calls_fail = 2;
  ASSERT_NEQ(CDD_C_SUCCESS, cdd_transform_safe_crt(tree, &config));
  g_mock_check_unsupported_calls_fail = 0;
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Sweeps step-faults and token/pool OOM across all 9 Safe CRT scratch
 * variable emitters and builder steps in `cdd_transform_safe_crt`.
 * @return Greatest test result.
 */
TEST test_cdd_transform_safe_crt_percolation_sweeps(void) {
#ifdef CDD_BUILD_TESTS
  extern C_CDD_EXPORT int g_cdd_cst_realloc_fail;
  static const char *const src_all9 =
      "void f(char *b, wchar_t *wb, double d, int *ip) {\n"
      "  (strerror(1), _wcserror(1), strtok(b, \"a\"), wcstok(wb, L\"a\"), "
      "_mbstok(b, \"a\"), _ecvt(d, 1, ip, ip), _fcvt(d, 1, ip, ip), "
      "getenv(\"A\"), _wgetenv(L\"A\"));\n"
      "}\n";
  static const char *const src_1call = "void f(void) { strerror(1); }\n";
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_tree_t empty_tr;
  cdd_transform_config_t cfg;
  int total_steps = 0;
  int s;

  memset(&cfg, 0, sizeof(cfg));
  memset(&empty_tr, 0, sizeof(empty_tr));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_transform_safe_crt(&empty_tr, &cfg));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_safe_crt(NULL, &cfg));
  {
    cdd_cst_node_t root_n, unk_n, inner_n;
    cdd_cst_child_t rc0, uc0;
    memset(&root_n, 0, sizeof(root_n));
    memset(&unk_n, 0, sizeof(unk_n));
    memset(&inner_n, 0, sizeof(inner_n));
    root_n.kind = CDD_CST_TRANSLATION_UNIT;
    unk_n.kind = CDD_CST_UNKNOWN;
    inner_n.kind = CDD_CST_BLOCK;
    uc0.kind = CDD_CST_CHILD_NODE;
    uc0.val.node = &inner_n;
    unk_n.children = &uc0;
    unk_n.num_children = 1;
    rc0.kind = CDD_CST_CHILD_NODE;
    rc0.val.node = &unk_n;
    root_n.children = &rc0;
    root_n.num_children = 1;
    empty_tr.root = &root_n;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_safe_crt(&empty_tr, &cfg));
  }

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_all9), &tree));
  CDD_STEP_FAIL_BEGIN(100000);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_safe_crt(tree, &cfg));
  total_steps = 100000 - g_cdd_step_fail;
  CDD_STEP_FAIL_BEGIN(0);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

  for (s = 1; s <= total_steps + 5; ++s) {
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_all9), &tree));
    CDD_STEP_FAIL_BEGIN(s);
    g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &cfg);
    CDD_STEP_FAIL_BEGIN(0);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  }
  for (s = 1; s <= 350; ++s) {
    cdd_c_error_t r1, r2, r3;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_all9), &tree));
    g_cdd_cst_alloc_token_fail = s;
    r1 = cdd_transform_safe_crt(tree, &cfg);
    g_cdd_cst_alloc_token_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_all9), &tree));
    g_safe_crt_malloc_fail = s;
    r2 = cdd_transform_safe_crt(tree, &cfg);
    g_safe_crt_malloc_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_all9), &tree));
    g_cdd_cst_realloc_fail = s;
    r3 = cdd_transform_safe_crt(tree, &cfg);
    g_cdd_cst_realloc_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    if (r1 == CDD_C_SUCCESS && r2 == CDD_C_SUCCESS && r3 == CDD_C_SUCCESS)
      break;
  }
  for (s = 1; s <= 80; ++s) {
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_1call), &tree));
    g_cdd_cst_alloc_token_fail = s;
    g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &cfg);
    g_cdd_cst_alloc_token_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_1call), &tree));
    g_cdd_cst_realloc_fail = s;
    g_cdd_last_alloc_err = cdd_transform_safe_crt(tree, &cfg);
    g_cdd_cst_realloc_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  }
#endif
  PASS();
}

/**
 * @brief Executes the transformer_safe_crt_branches_suite test suite.
 */
SUITE(transformer_safe_crt_branches_suite) {
  RUN_TEST(test_cdd_transform_safe_crt_oom_all);
  RUN_TEST(test_cdd_transform_safe_crt_oom_malloc);

  RUN_TEST(test_cdd_transform_safe_crt_oom);
  RUN_TEST(test_cdd_transform_safe_crt_needs_buffers);
  RUN_TEST(test_cdd_transform_safe_crt_more_cases);
  RUN_TEST(test_cdd_transform_safe_crt_mock_fails);
  RUN_TEST(test_cdd_transform_safe_crt_percolation_sweeps);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_SAFE_CRT_BRANCHES_H */
