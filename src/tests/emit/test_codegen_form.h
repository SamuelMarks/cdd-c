/**
 * @file test_codegen_form.h
 * @brief Unit tests for generating URL encoded form functions.
 */

#ifndef TEST_CODEGEN_FORM_H
#define TEST_CODEGEN_FORM_H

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

#include "classes/emit/form.h"
#include "classes/emit/struct.h"
/* clang-format on */

CDD_TEST_HELPERS_EXPORT FILE *cdd_test_tmpfile_global(void);

/**
 * @brief test_form_generation_basic
 * @return TEST
 */
TEST test_form_generation_basic(void) {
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

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_to_form_urlencoded_func(NULL, "Form", &sf));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_to_form_urlencoded_func(tmp, NULL, &sf));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_to_form_urlencoded_func(tmp, "Form", NULL));

    /* add fields */
    {
      struct StructField f1, f2, f3;
      memset(&f1, 0, sizeof(f1));
      memset(&f2, 0, sizeof(f2));
      memset(&f3, 0, sizeof(f3));

#if defined(_MSC_VER)
      strcpy_s(f1.name, sizeof(f1.name), "grant_type");
#else
      strcpy(f1.name, "grant_type");
#endif
#if defined(_MSC_VER)
      strcpy_s(f1.type, sizeof(f1.type), "string");
#else
      strcpy(f1.type, "string");
#endif
      sf.fields[sf.size++] = f1;

#if defined(_MSC_VER)
      strcpy_s(f2.name, sizeof(f2.name), "count");
#else
      strcpy(f2.name, "count");
#endif
#if defined(_MSC_VER)
      strcpy_s(f2.type, sizeof(f2.type), "integer");
#else
      strcpy(f2.type, "integer");
#endif
      sf.fields[sf.size++] = f2;

#if defined(_MSC_VER)
      strcpy_s(f3.name, sizeof(f3.name), "active");
#else
      strcpy(f3.name, "active");
#endif
#if defined(_MSC_VER)
      strcpy_s(f3.type, sizeof(f3.type), "boolean");
#else
      strcpy(f3.type, "boolean");
#endif
      sf.fields[sf.size++] = f3;

      {
        struct StructField f4;
        memset(&f4, 0, sizeof(f4));
#if defined(_MSC_VER)
        strcpy_s(f4.name, sizeof(f4.name), "secret");
        strcpy_s(f4.type, sizeof(f4.type), "string");
#else
        strcpy(f4.name, "secret");
        strcpy(f4.type, "string");
#endif
        f4.write_only = 1;
        sf.fields[sf.size++] = f4;
      }
      g_cdd_last_alloc_err =
          struct_fields_add(&sf, "score", "number", NULL, NULL, NULL);
      sf.fields[sf.size - 1].serde_skip_if_kind = CDD_SERDE_SKIP_IF_ZERO;
      g_cdd_last_alloc_err =
          struct_fields_add(&sf, "price", "number", NULL, NULL, NULL);
      g_cdd_last_alloc_err = struct_fields_add(
          &sf, "status", "enum", "#/components/schemas/Status", NULL, NULL);
      g_cdd_last_alloc_err =
          struct_field_add_alias(&sf.fields[sf.size - 1], "stat");
      g_cdd_last_alloc_err = struct_fields_add(
          &sf, "extra", "object", "#/components/schemas/Extra", NULL, NULL);
      sf.fields[sf.size - 1].serde_flatten = 1;
      g_cdd_last_alloc_err =
          struct_fields_add(&sf, "count", "integer", NULL, NULL, NULL);
      g_cdd_last_alloc_err =
          struct_fields_add(&sf, "ro_field", "string", NULL, NULL, NULL);
      sf.fields[sf.size - 1].read_only = 1;
      g_cdd_last_alloc_err =
          struct_fields_add(&sf, "tags", "array", "string", NULL, NULL);
    }

    ASSERT_EQ(0, write_struct_to_form_urlencoded_func(tmp, "AuthRequest", &sf));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_from_form_urlencoded_func(NULL, "Form", &sf));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_from_form_urlencoded_func(tmp, NULL, &sf));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_from_form_urlencoded_func(tmp, "Form", NULL));
    ASSERT_EQ(0,
              write_struct_from_form_urlencoded_func(tmp, "AuthRequest", &sf));
    g_fail_io_after = 0;
    g_io_calls = 0;
    ASSERT_EQ(CDD_C_ERROR_IO,
              write_struct_from_form_urlencoded_func(tmp, "AuthRequest", &sf));
    g_fail_io_after = -1;

    {
      struct StructFields sf_bad;
      struct StructField f_bad;
      ASSERT_EQ(0, struct_fields_init(&sf_bad));
      memset(&f_bad, 0, sizeof(f_bad));
#if defined(_MSC_VER)
      strcpy_s(f_bad.type, sizeof(f_bad.type), "string");
#else
      strcpy(f_bad.type, "string");
#endif
      sf_bad.fields[sf_bad.size++] = f_bad;
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                write_struct_to_form_urlencoded_func(tmp, "BadForm", &sf_bad));
      ASSERT_EQ(
          CDD_C_ERROR_INVALID_ARGUMENT,
          write_struct_from_form_urlencoded_func(tmp, "BadForm", &sf_bad));
      g_cdd_last_alloc_err = struct_fields_free(&sf_bad);
    }

    {
      struct StructFields sf_no_flat;
      ASSERT_EQ(0, struct_fields_init(&sf_no_flat));
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_no_flat, "ro_f", "string", NULL, NULL, NULL);
      sf_no_flat.fields[sf_no_flat.size - 1].read_only = 1;
      g_cdd_last_alloc_err = struct_fields_add(&sf_no_flat, "skip_ser",
                                               "string", NULL, NULL, NULL);
      sf_no_flat.fields[sf_no_flat.size - 1].serde_skip_serializing = 1;
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_no_flat, "skip_f", "string", NULL, NULL, NULL);
      sf_no_flat.fields[sf_no_flat.size - 1].serde_skip = 1;
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_no_flat, "skip_de", "string", NULL, NULL, NULL);
      sf_no_flat.fields[sf_no_flat.size - 1].serde_skip_deserializing = 1;
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_no_flat, "nested", "object",
                            "#/components/schemas/Nested", NULL, NULL);
      ASSERT_EQ(CDD_C_SUCCESS, write_struct_to_form_urlencoded_func(
                                   tmp, "NoFlatForm", &sf_no_flat));
      ASSERT_EQ(CDD_C_SUCCESS, write_struct_from_form_urlencoded_func(
                                   tmp, "NoFlatForm", &sf_no_flat));
#ifdef CDD_BUILD_TESTS
      {
        extern C_CDD_EXPORT int g_cdd_fail_str_after_last;
        g_cdd_fail_str_after_last = 1;
        ASSERT_NEQ(CDD_C_SUCCESS, write_struct_from_form_urlencoded_func(
                                      tmp, "NoFlatForm", &sf_no_flat));
        g_cdd_fail_str_after_last = 1;
        ASSERT_NEQ(CDD_C_SUCCESS, write_struct_to_form_urlencoded_func(
                                      tmp, "NoFlatForm", &sf_no_flat));
        g_cdd_fail_str_after_last = 1;
        ASSERT_NEQ(CDD_C_SUCCESS, write_struct_to_form_urlencoded_func(
                                      tmp, "AuthRequest", &sf));
        g_cdd_fail_str_after_last = 1;
        ASSERT_NEQ(CDD_C_SUCCESS, write_struct_from_form_urlencoded_func(
                                      tmp, "AuthRequest", &sf));
        g_cdd_fail_str_after_last = 2;
        ASSERT_NEQ(CDD_C_SUCCESS, write_struct_from_form_urlencoded_func(
                                      tmp, "AuthRequest", &sf));
        g_cdd_fail_str_after_last = 0;
      }
#endif
      g_cdd_last_alloc_err = struct_fields_free(&sf_no_flat);
    }

    fseek(tmp, 0, SEEK_END);
    sz = ftell(tmp);
    rewind(tmp);

    content = (char *)calloc(1, (size_t)sz + 1);
    if (fread(content, 1, (size_t)sz, tmp)) {
    }

    ASSERT(strstr(content, "AuthRequest_url_encode_form"));
    ASSERT(strstr(content, "AuthRequest_to_form_urlencoded"));
    ASSERT(strstr(content, "grant_type"));
    ASSERT(strstr(content, "count"));
    ASSERT(strstr(content, "active"));

    free(content);
    g_cdd_last_alloc_err = struct_fields_free(&sf);
    if (tmp)
      fclose(tmp);
    g_fail_io_after = -1;
    PASS();
  }
}

/**
 * @brief codegen_form_suite
 */
SUITE(codegen_form_suite) { RUN_TEST(test_form_generation_basic); }

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CODEGEN_FORM_H */
