/**
 * @file test_codegen_oauth2_error.h
 * @brief Unit tests for OAuth2 Error generator.
 *
 * @author Samuel Marks
 */

#ifndef TEST_CODEGEN_OAUTH2_ERROR_H
#define TEST_CODEGEN_OAUTH2_ERROR_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "c_cdd_export.h"
#include "cdd_test_helpers_export.h"
#include <greatest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "classes/emit/oauth2_error.h"
#include "classes/emit/struct.h"
/* clang-format on */

CDD_TEST_HELPERS_EXPORT FILE *cdd_test_tmpfile_global(void);

/**
 * @brief Test for OAuth2 error generation
 * @return TEST
 */
TEST test_oauth2_error_generation(void) {
  FILE *tmp;
#if defined(_MSC_VER)
  if (((tmp = cdd_test_tmpfile_global()) == NULL))
    tmp = NULL;
#else
  tmp = cdd_test_tmpfile_global();
#endif
  {
    struct StructFields sf;
    char *content = NULL;
    long sz;
    ASSERT(tmp);
    ASSERT_EQ(0, struct_fields_init(&sf));

    /* Invalid args */
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_oauth2_error_parser_func(NULL, "OAuth2Error", &sf));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_oauth2_error_parser_func(tmp, NULL, &sf));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_oauth2_error_parser_func(tmp, "OAuth2Error", NULL));

    /* simulate struct { char* error; char* error_description; } */
    {
      struct StructField f1;
      struct StructField f2;
      memset(&f1, 0, sizeof(f1));
      memset(&f2, 0, sizeof(f2));

#if defined(_MSC_VER)
      strcpy_s(f1.name, sizeof(f1.name), "error");
#else
      strcpy(f1.name, "error");
#endif
#if defined(_MSC_VER)
      strcpy_s(f1.type, sizeof(f1.type), "string");
#else
      strcpy(f1.type, "string");
#endif
      sf.fields[sf.size++] = f1;

#if defined(_MSC_VER)
      strcpy_s(f2.name, sizeof(f2.name), "error_description");
#else
      strcpy(f2.name, "error_description");
#endif
#if defined(_MSC_VER)
      strcpy_s(f2.type, sizeof(f2.type), "string");
#else
      strcpy(f2.type, "string");
#endif
      sf.fields[sf.size++] = f2;
    }

    ASSERT_EQ(0, write_oauth2_error_parser_func(tmp, "OAuth2Error", &sf));

    fseek(tmp, 0, SEEK_END);
    sz = ftell(tmp);
    rewind(tmp);
    content = (char *)calloc(1, (size_t)sz + 1);
    if (fread(content, 1, (size_t)sz, tmp)) {
    }

    ASSERT(strstr(content, "enum OAuth2ErrorErrorType"));
    ASSERT(strstr(content, "OAuth2Error_parse_oauth2_error"));
    ASSERT(strstr(content, "invalid_grant"));
    ASSERT(strstr(content, "OAuth2Error_ERROR_INVALID_GRANT"));
    ASSERT(strstr(content, "ret->error_description = val;"));

    free(content);
    g_cdd_last_alloc_err = struct_fields_free(&sf);
    if (tmp)
      fclose(tmp);
    g_fail_io_after = -1;
    PASS();
  }
}

/**
 * @brief Unit test test_oauth2_error_generation_non_string.
 * @return Greatest test result.
 */
TEST test_oauth2_error_generation_non_string(void) {
  FILE *tmp;
#if defined(_MSC_VER)
  if (((tmp = cdd_test_tmpfile_global()) == NULL))
    tmp = NULL;
#else
  tmp = cdd_test_tmpfile_global();
#endif
  {
    struct StructFields sf;
    char *content = NULL;
    long sz;
    ASSERT(tmp);
    ASSERT_EQ(0, struct_fields_init(&sf));

    /* simulate struct with non-string fields */
    {
      struct StructField f1;
      struct StructField f2;
      memset(&f1, 0, sizeof(f1));
      memset(&f2, 0, sizeof(f2));

#if defined(_MSC_VER)
      strcpy_s(f1.name, sizeof(f1.name), "error");
#else
      strcpy(f1.name, "error");
#endif
#if defined(_MSC_VER)
      strcpy_s(f1.type, sizeof(f1.type), "integer");
#else
      strcpy(f1.type, "integer");
#endif
      sf.fields[sf.size++] = f1;

#if defined(_MSC_VER)
      strcpy_s(f2.name, sizeof(f2.name), "error_description");
#else
      strcpy(f2.name, "error_description");
#endif
#if defined(_MSC_VER)
      strcpy_s(f2.type, sizeof(f2.type), "integer");
#else
      strcpy(f2.type, "integer");
#endif
      sf.fields[sf.size++] = f2;
    }

    ASSERT_EQ(0,
              write_oauth2_error_parser_func(tmp, "OAuth2ErrorNonString", &sf));

    fseek(tmp, 0, SEEK_END);
    sz = ftell(tmp);
    rewind(tmp);
    content = (char *)calloc(1, (size_t)sz + 1);
    if (fread(content, 1, (size_t)sz, tmp)) {
    }

    ASSERT(strstr(content, "enum OAuth2ErrorNonStringErrorType"));
    ASSERT(strstr(content, "OAuth2ErrorNonString_parse_oauth2_error"));
    ASSERT(strstr(content, "invalid_grant"));
    ASSERT(strstr(content, "ret->error = val;") == NULL);
    ASSERT(strstr(content, "ret->error_description = val;") == NULL);

    free(content);
    g_cdd_last_alloc_err = struct_fields_free(&sf);
    if (tmp)
      fclose(tmp);
    g_fail_io_after = -1;
    PASS();
  }
}

/**
 * @brief Suite for codegen oauth2 error
 */
SUITE(codegen_oauth2_error_suite) {
  RUN_TEST(test_oauth2_error_generation);
  RUN_TEST(test_oauth2_error_generation_non_string);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CODEGEN_OAUTH2_ERROR_H */
