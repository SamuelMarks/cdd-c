/**
 * @file test_codegen_validation.h
 * @brief Unit tests for validation codegen.
 */

#ifndef TEST_CODEGEN_VALIDATION_H
/**
 * @brief Macro TEST_CODEGEN_VALIDATION_H.
 */
#define TEST_CODEGEN_VALIDATION_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "c_cdd_export.h"
#include "cdd_c_error.h"
#include "cdd_test_helpers_export.h"
#include <greatest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "functions/emit/codegen.h"
#include "c_cdd/memory.h"
/* clang-format on */

CDD_TEST_HELPERS_EXPORT FILE *cdd_test_tmpfile_global(void);

/* Moved extern declarations for C89 compliance */
/** @brief Test definition g_io_calls. */
extern C_CDD_EXPORT int g_io_calls;
/** @brief Test definition g_fail_io_after. */
extern C_CDD_EXPORT int g_fail_io_after;

#ifdef CDD_BUILD_TESTS
/* extern C_CDD_EXPORT int g_fail_io_after; (moved to global) */
/* extern C_CDD_EXPORT int g_io_calls; (moved to global) */
static FILE *mock_tmpfile_val(void) {
  if (g_fail_io_after >= 0 && ++g_io_calls == g_fail_io_after)
    return NULL;
  return cdd_test_tmpfile_global();
}
static long mock_ftell_val(FILE *stream) {
  if (g_fail_io_after == 999)
    return 0;
  return ftell(stream);
}
static size_t mock_fread_val(void *ptr, size_t size, size_t nitems,
                             FILE *stream) {
  if (g_fail_io_after == 998)
    return 0;
  return fread(ptr, size, nitems, stream);
}
#ifdef TMPFILE
#undef TMPFILE
#endif
#define TMPFILE mock_tmpfile_val
#ifdef FTELL
#undef FTELL
#endif
#define FTELL mock_ftell_val
#ifdef FREAD
#undef FREAD
#endif
#define FREAD mock_fread_val
#else
/**
 * @brief Macro TMPFILE.
 */
#define TMPFILE tmpfile
/**
 * @brief Macro FTELL.
 */
#define FTELL ftell
/**
 * @brief Macro FREAD.
 */
#define FREAD fread
#endif

/* Helper: generate code and return as buffer */
/**
 * @brief Helper function gen_parse_code.
 * @param[in] name Parameter name.
 * @param[in,out] sf Parameter sf.
 * @param[in,out] _out_val Parameter _out_val.
 * @return Result status or value.
 */
static cdd_c_error_t gen_parse_code(const char *name, struct StructFields *sf,
                                    char **_out_val) {
  FILE *tmp = TMPFILE();
  long sz;
  char *content = NULL;

  if (!tmp) {
    *_out_val = NULL;
    return 0;
  }

  if (write_struct_from_jsonObject_func(tmp, name, sf, NULL) != 0) {
    if (tmp)
      fclose(tmp);
    {
      *_out_val = NULL;
      return 0;
    }
  }

  fseek(tmp, 0, SEEK_END);
  sz = FTELL(tmp);
  rewind(tmp);

  content = (char *)C_CDD_CALLOC(1, (size_t)sz + 1);
  if (sz > 0)
    FREAD(content, 1, (size_t)sz, tmp);

  if (tmp)
    fclose(tmp);
  {
    *_out_val = content;
    return 0;
  }
}

/**
 * @brief Unit test test_int_min_validation.
 * @return Greatest test result.
 */
TEST test_int_min_validation(void) {
  char *_ast_gen_parse_code_0 = NULL;
  struct StructFields sf;
  char *code;
  struct StructField *f;

  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "val", "integer", NULL, NULL, NULL);

  f = &sf.fields[0];
  f->has_min = 1;
  f->min_val = 10.0;

  code = (g_cdd_last_alloc_err =
              gen_parse_code("SMin", &sf, &_ast_gen_parse_code_0),
          _ast_gen_parse_code_0);
  ASSERT(code != NULL);

  /* Check basic logic */
  ASSERT(strstr(code, "if (tmp < 10.000000) { SMin_cleanup(ret); return "
                      "CDD_C_ERROR_INVALID_ARGUMENT; }"));

  C_CDD_FREE(code);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_int_exclusive_min.
 * @return Greatest test result.
 */
TEST test_int_exclusive_min(void) {
  char *_ast_gen_parse_code_1 = NULL;
  struct StructFields sf;
  char *code;
  struct StructField *f;

  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "val", "integer", NULL, NULL, NULL);

  f = &sf.fields[0];
  f->has_min = 1;
  f->min_val = 5.0;
  f->exclusive_min = 1;

  code = (g_cdd_last_alloc_err =
              gen_parse_code("SExcMin", &sf, &_ast_gen_parse_code_1),
          _ast_gen_parse_code_1);
  ASSERT(code != NULL);

  /* Check exclusive */
  ASSERT(strstr(code, "if (tmp <= 5.000000) { SExcMin_cleanup(ret); return "
                      "CDD_C_ERROR_INVALID_ARGUMENT; }"));

  C_CDD_FREE(code);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_double_max_validation.
 * @return Greatest test result.
 */
TEST test_double_max_validation(void) {
  char *_ast_gen_parse_code_2 = NULL;
  struct StructFields sf;
  char *code;
  struct StructField *f;

  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "val", "number", NULL, NULL, NULL);

  f = &sf.fields[0];
  f->has_max = 1;
  f->max_val = 100.5;

  code = (g_cdd_last_alloc_err =
              gen_parse_code("SMax", &sf, &_ast_gen_parse_code_2),
          _ast_gen_parse_code_2);
  ASSERT(code != NULL);

  /* Check logic */
  ASSERT(strstr(code, "if (tmp > 100.500000) { SMax_cleanup(ret); return "
                      "CDD_C_ERROR_INVALID_ARGUMENT; }"));

  C_CDD_FREE(code);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_double_exclusive_max.
 * @return Greatest test result.
 */
TEST test_double_exclusive_max(void) {
  char *_ast_gen_parse_code_3 = NULL;
  struct StructFields sf;
  char *code;
  struct StructField *f;

  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "val", "number", NULL, NULL, NULL);

  f = &sf.fields[0];
  f->has_max = 1;
  f->max_val = 0.0;
  f->exclusive_max = 1;

  code = (g_cdd_last_alloc_err =
              gen_parse_code("SExcMax", &sf, &_ast_gen_parse_code_3),
          _ast_gen_parse_code_3);
  ASSERT(code != NULL);

  /* Check logic */
  ASSERT(strstr(code, "if (tmp >= 0.000000) { SExcMax_cleanup(ret); return "
                      "CDD_C_ERROR_INVALID_ARGUMENT; }"));

  C_CDD_FREE(code);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_min_and_max.
 * @return Greatest test result.
 */
TEST test_min_and_max(void) {
  char *_ast_gen_parse_code_4 = NULL;
  struct StructFields sf;
  char *code;
  struct StructField *f;

  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "age", "integer", NULL, NULL, NULL);

  f = &sf.fields[0];
  f->has_min = 1;
  f->min_val = 0;
  f->has_max = 1;
  f->max_val = 120;

  code = (g_cdd_last_alloc_err =
              gen_parse_code("Person", &sf, &_ast_gen_parse_code_4),
          _ast_gen_parse_code_4);
  ASSERT(code != NULL);

  ASSERT(strstr(code, "if (tmp < 0.000000) { Person_cleanup(ret); return "
                      "CDD_C_ERROR_INVALID_ARGUMENT; }"));
  ASSERT(strstr(code, "if (tmp > 120.000000) { Person_cleanup(ret); return "
                      "CDD_C_ERROR_INVALID_ARGUMENT; }"));

  C_CDD_FREE(code);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_string_len_validation.
 * @return Greatest test result.
 */
TEST test_string_len_validation(void) {
  char *_ast_gen_parse_code_5 = NULL;
  struct StructFields sf;
  char *code;
  struct StructField *f;

  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "s", "string", NULL, NULL, NULL);

  f = &sf.fields[0];
  f->has_min_len = 1;
  f->min_len = 2;
  f->has_max_len = 1;
  f->max_len = 10;

  code = (g_cdd_last_alloc_err =
              gen_parse_code("StrLen", &sf, &_ast_gen_parse_code_5),
          _ast_gen_parse_code_5);
  ASSERT(code != NULL);

  ASSERT(strstr(code, "strlen(ret->s)"));
  ASSERT(strstr(code, "if (len < 2) { StrLen_cleanup(ret); return "
                      "CDD_C_ERROR_INVALID_ARGUMENT; }"));
  ASSERT(strstr(code, "if (len > 10) { StrLen_cleanup(ret); return "
                      "CDD_C_ERROR_INVALID_ARGUMENT; }"));

  C_CDD_FREE(code);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_string_simple_pattern_prefix.
 * @return Greatest test result.
 */
TEST test_string_simple_pattern_prefix(void) {
  char *_ast_gen_parse_code_6 = NULL;
  struct StructFields sf;
  char *code;
  struct StructField *f;

  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "p", "string", NULL, NULL, NULL);

  f = &sf.fields[0];
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER) ||                         \
    defined(__STDC_LIB_EXT1__) && __STDC_WANT_LIB_EXT1__
  strcpy_s(f->pattern, sizeof(f->pattern), "^prefix");
#else
#if defined(_MSC_VER)
  strcpy_s(f->pattern, sizeof(f->pattern), "^prefix");
#else
#if defined(_MSC_VER)
  strcpy_s(f->pattern, sizeof(f->pattern), "^prefix");
#else
#if defined(_MSC_VER)
  strcpy_s(f->pattern, sizeof(f->pattern), "^prefix");
#else
  strcpy(f->pattern, "^prefix");
#endif
#endif
#endif
#endif

  code = (g_cdd_last_alloc_err =
              gen_parse_code("SPat", &sf, &_ast_gen_parse_code_6),
          _ast_gen_parse_code_6);
  ASSERT(code != NULL);

  ASSERT(strstr(code, "strncmp(ret->p, \"prefix\", 6) != 0"));

  C_CDD_FREE(code);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_string_simple_pattern_suffix.
 * @return Greatest test result.
 */
TEST test_string_simple_pattern_suffix(void) {
  char *_ast_gen_parse_code_7 = NULL;
  struct StructFields sf;
  char *code;
  struct StructField *f;

  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "p", "string", NULL, NULL, NULL);

  f = &sf.fields[0];
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER) ||                         \
    defined(__STDC_LIB_EXT1__) && __STDC_WANT_LIB_EXT1__
  strcpy_s(f->pattern, sizeof(f->pattern), "suffix$");
#else
#if defined(_MSC_VER)
  strcpy_s(f->pattern, sizeof(f->pattern), "suffix$");
#else
#if defined(_MSC_VER)
  strcpy_s(f->pattern, sizeof(f->pattern), "suffix$");
#else
#if defined(_MSC_VER)
  strcpy_s(f->pattern, sizeof(f->pattern), "suffix$");
#else
  strcpy(f->pattern, "suffix$");
#endif
#endif
#endif
#endif

  code = (g_cdd_last_alloc_err =
              gen_parse_code("SSuf", &sf, &_ast_gen_parse_code_7),
          _ast_gen_parse_code_7);
  ASSERT(code != NULL);

  ASSERT(strstr(code, "strcmp(ret->p + len - 6, \"suffix\")"));

  C_CDD_FREE(code);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_string_simple_pattern_exact.
 * @return Greatest test result.
 */
TEST test_string_simple_pattern_exact(void) {
  char *_ast_gen_parse_code_8 = NULL;
  struct StructFields sf;
  char *code;
  struct StructField *f;

  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "p", "string", NULL, NULL, NULL);

  f = &sf.fields[0];
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER) ||                         \
    defined(__STDC_LIB_EXT1__) && __STDC_WANT_LIB_EXT1__
  strcpy_s(f->pattern, sizeof(f->pattern), "^exact$");
#else
#if defined(_MSC_VER)
  strcpy_s(f->pattern, sizeof(f->pattern), "^exact$");
#else
#if defined(_MSC_VER)
  strcpy_s(f->pattern, sizeof(f->pattern), "^exact$");
#else
#if defined(_MSC_VER)
  strcpy_s(f->pattern, sizeof(f->pattern), "^exact$");
#else
  strcpy(f->pattern, "^exact$");
#endif
#endif
#endif
#endif

  code = (g_cdd_last_alloc_err =
              gen_parse_code("SExact", &sf, &_ast_gen_parse_code_8),
          _ast_gen_parse_code_8);
  ASSERT(code != NULL);

  ASSERT(strstr(code, "strcmp(ret->p, \"exact\") != 0"));

  C_CDD_FREE(code);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_string_simple_pattern_contains.
 * @return Greatest test result.
 */
TEST test_string_simple_pattern_contains(void) {
  char *_ast_gen_parse_code_9 = NULL;
  struct StructFields sf;
  char *code;
  struct StructField *f;

  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "p", "string", NULL, NULL, NULL);

  f = &sf.fields[0];
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER) ||                         \
    defined(__STDC_LIB_EXT1__) && __STDC_WANT_LIB_EXT1__
  strcpy_s(f->pattern, sizeof(f->pattern), "sub");
#else
#if defined(_MSC_VER)
  strcpy_s(f->pattern, sizeof(f->pattern), "sub");
#else
#if defined(_MSC_VER)
  strcpy_s(f->pattern, sizeof(f->pattern), "sub");
#else
#if defined(_MSC_VER)
  strcpy_s(f->pattern, sizeof(f->pattern), "sub");
#else
  strcpy(f->pattern, "sub");
#endif
#endif
#endif
#endif

  code = (g_cdd_last_alloc_err =
              gen_parse_code("SSub", &sf, &_ast_gen_parse_code_9),
          _ast_gen_parse_code_9);
  ASSERT(code != NULL);

  ASSERT(strstr(code, "strstr(ret->p, \"sub\") == NULL"));

  C_CDD_FREE(code);
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_validation_errors.
 * @return Greatest test result.
 */
TEST test_validation_errors(void) {
  char *_out = NULL;
  struct StructFields sf;
  g_cdd_last_alloc_err = struct_fields_init(&sf);
  g_cdd_last_alloc_err =
      struct_fields_add(&sf, "x", "integer", NULL, "42", NULL);

  g_io_calls = 0;
  g_fail_io_after = 1; /* TMPFILE fails */
  ASSERT_EQ(0, gen_parse_code("Prim", &sf, &_out));
  ASSERT_EQ(NULL, _out);

  g_io_calls = 0;
  g_fail_io_after = 2; /* write_struct_from_jsonObject_func fails */
  ASSERT_EQ(0, gen_parse_code("Prim", &sf, &_out));
  ASSERT_EQ(NULL, _out);

  g_fail_io_after = 999; /* FTELL returns 0 */
  ASSERT_EQ(0, gen_parse_code("Prim", &sf, &_out));
  ASSERT_NEQ(NULL, _out);
  ASSERT_EQ(0, strlen(_out));
  C_CDD_FREE(_out);

  g_fail_io_after = 998; /* FREAD fails */
  ASSERT_EQ(0, gen_parse_code("Prim", &sf, &_out));
  ASSERT_NEQ(NULL, _out);
  C_CDD_FREE(_out);

  g_fail_io_after = -1;
  g_cdd_last_alloc_err = struct_fields_free(&sf);
  PASS();
}

/**
 * @brief Executes the codegen_validation_suite test suite.
 */
SUITE(codegen_validation_suite) {
  RUN_TEST(test_validation_errors);
  RUN_TEST(test_int_min_validation);
  RUN_TEST(test_int_exclusive_min);
  RUN_TEST(test_double_max_validation);
  RUN_TEST(test_double_exclusive_max);
  RUN_TEST(test_min_and_max);
  RUN_TEST(test_string_len_validation);
  RUN_TEST(test_string_simple_pattern_prefix);
  RUN_TEST(test_string_simple_pattern_suffix);
  RUN_TEST(test_string_simple_pattern_exact);
  RUN_TEST(test_string_simple_pattern_contains);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CODEGEN_VALIDATION_H */
