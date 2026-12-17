/**
 * @file test_standalone_json.h
 * @brief Unit tests for standalone JSON struct codegen and comprehensive JSON
 * DOM APIs.
 *
 * @author Samuel Marks
 */

#ifndef TEST_STANDALONE_JSON_H
#define TEST_STANDALONE_JSON_H

/* clang-format off */
#include "c_cdd_export.h"
#include "cdd_test_helpers_export.h"
#include "classes/emit/json.h"
#include "classes/emit/struct.h"
#include <greatest.h>
#include <parson.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

CDD_TEST_HELPERS_EXPORT FILE *cdd_test_tmpfile_global(void);

/**
 * @brief Unit test test_standalone_json_gen.
 * @return Greatest test result.
 */
TEST test_standalone_json_gen(void) {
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
              write_struct_from_json_standalone_func(NULL, "MyStruct", &sf));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_from_json_standalone_func(tmp, NULL, &sf));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_from_json_standalone_func(tmp, "MyStruct", NULL));

    /* empty struct */
    ASSERT_EQ(0, write_struct_from_json_standalone_func(tmp, "MyStruct", &sf));

    /* with string and primitive */
    {
      struct StructField f1 = {0};
      struct StructField f2 = {0};
      struct StructField f3 = {0};
      struct StructField f4 = {0};
      struct StructField f5 = {0};

#if defined(_MSC_VER)
      strcpy_s(f1.name, sizeof(f1.name), "my_str");
      strcpy_s(f1.type, sizeof(f1.type), "string");
      strcpy_s(f1.default_val, sizeof(f1.default_val), "def_s");
#else
      strcpy(f1.name, "my_str");
      strcpy(f1.type, "string");
      strcpy(f1.default_val, "def_s");
#endif
      f1.required = 1;
      f1.has_min_len = 1;
      f1.min_len = 1;
      f1.has_max_len = 1;
      f1.max_len = 10;
      sf.fields[sf.size++] = f1;

      {
        struct StructField f1_2 = {0};
#if defined(_MSC_VER)
        strcpy_s(f1_2.name, sizeof(f1_2.name), "my_str2");
        strcpy_s(f1_2.type, sizeof(f1_2.type), "string");
#else
        strcpy(f1_2.name, "my_str2");
        strcpy(f1_2.type, "string");
#endif
        f1_2.required = 0;
        sf.fields[sf.size++] = f1_2;
      }

#if defined(_MSC_VER)
      strcpy_s(f2.name, sizeof(f2.name), "my_int");
      strcpy_s(f2.type, sizeof(f2.type), "integer");
      strcpy_s(f2.default_val, sizeof(f2.default_val), "42");
#else
      strcpy(f2.name, "my_int");
      strcpy(f2.type, "integer");
      strcpy(f2.default_val, "42");
#endif
      f2.required = 1;
      f2.has_min = 1;
      f2.min_val = 0.0;
      f2.has_max = 1;
      f2.max_val = 100.0;
      sf.fields[sf.size++] = f2;

#if defined(_MSC_VER)
      strcpy_s(f3.name, sizeof(f3.name), "my_bool");
      strcpy_s(f3.type, sizeof(f3.type), "boolean");
      strcpy_s(f3.default_val, sizeof(f3.default_val), "true");
#else
      strcpy(f3.name, "my_bool");
      strcpy(f3.type, "boolean");
      strcpy(f3.default_val, "true");
#endif
      f3.required = 1;
      sf.fields[sf.size++] = f3;

      {
        struct StructField f_opt_bool = {0};
#if defined(_MSC_VER)
        strcpy_s(f_opt_bool.name, sizeof(f_opt_bool.name), "opt_bool");
        strcpy_s(f_opt_bool.type, sizeof(f_opt_bool.type), "boolean");
        strcpy_s(f_opt_bool.default_val, sizeof(f_opt_bool.default_val),
                 "false");
#else
        strcpy(f_opt_bool.name, "opt_bool");
        strcpy(f_opt_bool.type, "boolean");
        strcpy(f_opt_bool.default_val, "false");
#endif
        f_opt_bool.required = 0;
        sf.fields[sf.size++] = f_opt_bool;
      }

#if defined(_MSC_VER)
      strcpy_s(f4.name, sizeof(f4.name), "my_num");
      strcpy_s(f4.type, sizeof(f4.type), "number");
      strcpy_s(f4.default_val, sizeof(f4.default_val), "3.14");
#else
      strcpy(f4.name, "my_num");
      strcpy(f4.type, "number");
      strcpy(f4.default_val, "3.14");
#endif
      f4.required = 1;
      f4.has_min = 1;
      f4.exclusive_min = 1;
      f4.min_val = 0.0;
      f4.has_max = 1;
      f4.exclusive_max = 1;
      f4.max_val = 99.0;
      sf.fields[sf.size++] = f4;

#if defined(_MSC_VER)
      strcpy_s(f5.name, sizeof(f5.name), "my_arr");
      strcpy_s(f5.type, sizeof(f5.type), "array");
#else
      strcpy(f5.name, "my_arr");
      strcpy(f5.type, "array");
#endif
      sf.fields[sf.size++] = f5;
    }

    ASSERT_EQ(0, write_struct_from_json_standalone_func(tmp, "MyStruct", &sf));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_to_json_standalone_func(NULL, "MyStruct", &sf));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_to_json_standalone_func(tmp, NULL, &sf));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_to_json_standalone_func(tmp, "MyStruct", NULL));
    ASSERT_EQ(0, write_struct_to_json_standalone_func(tmp, "MyStruct", &sf));

    fseek(tmp, 0, SEEK_END);
    sz = ftell(tmp);
    rewind(tmp);
    content = (char *)calloc(1, (size_t)sz + 1);
    if (fread(content, 1, (size_t)sz, tmp)) {
    }

    ASSERT(strstr(content, "MyStruct_parse_json"));
    ASSERT(strstr(content, "MyStruct_to_json_standalone"));
    ASSERT(strstr(content, "_cdd_json_buf_append_escaped"));
    ASSERT(strstr(content, "_cdd_json_parse_hex4"));
    ASSERT(strstr(content, "MyStruct_cleanup(ret)"));
    ASSERT(strstr(content, "my_str"));
    ASSERT(strstr(content, "my_int"));

    free(content);
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    /* Test 1D and 2D arrays of all types */
    {
      struct StructFields sf_arr;
      int k;
      ASSERT_EQ(0, struct_fields_init(&sf_arr));
      ASSERT_EQ(0, struct_fields_add(&sf_arr, "a_int", "array", "integer", NULL,
                                     NULL));
      sf_arr.fields[sf_arr.size - 1].has_min_items = 1;
      sf_arr.fields[sf_arr.size - 1].min_items = 1;
      sf_arr.fields[sf_arr.size - 1].has_max_items = 1;
      sf_arr.fields[sf_arr.size - 1].max_items = 5;
      ASSERT_EQ(0, struct_fields_add(&sf_arr, "a_num", "array", "number", NULL,
                                     NULL));
      ASSERT_EQ(0, struct_fields_add(&sf_arr, "a_bool", "array", "boolean",
                                     NULL, NULL));
      ASSERT_EQ(0, struct_fields_add(&sf_arr, "a_str", "array", "string", NULL,
                                     NULL));
      ASSERT_EQ(0, struct_fields_add(&sf_arr, "a_enum", "array",
                                     "#/definitions/Role", NULL, NULL));
      sf_arr.fields[sf_arr.size - 1].is_enum_array = 1;
      ASSERT_EQ(0, struct_fields_add(&sf_arr, "a_obj", "array",
                                     "#/definitions/Child", NULL, NULL));

      ASSERT_EQ(0,
                write_struct_from_json_standalone_func(tmp, "ArrS", &sf_arr));
      ASSERT_EQ(0, write_struct_to_json_standalone_func(tmp, "ArrS", &sf_arr));
      for (k = 0; k < 30; ++k) {
        g_fail_io_after = k;
        g_io_calls = 0;
        g_cdd_last_alloc_err =
            write_struct_to_json_standalone_func(tmp, "ArrS", &sf_arr);
        g_fail_io_after = -1;
      }
      g_cdd_last_alloc_err = struct_fields_free(&sf_arr);
    }

    {
      struct StructFields sf_rich;
      int k;
      ASSERT_EQ(0, struct_fields_init(&sf_rich));
      ASSERT_EQ(0, struct_fields_add(&sf_rich, "role", "enum",
                                     "#/definitions/Role", NULL, NULL));
      ASSERT_EQ(0, struct_fields_add(&sf_rich, "child", "object",
                                     "#/definitions/Child", NULL, NULL));
      ASSERT_EQ(0, struct_fields_add(&sf_rich, "fixed_s", "string", NULL, NULL,
                                     NULL));
      sf_rich.fields[sf_rich.size - 1].fixed_array_len = 8;
      ASSERT_EQ(
          0, struct_fields_add(&sf_rich, "wo_s", "string", NULL, NULL, NULL));
      sf_rich.fields[sf_rich.size - 1].write_only = 1;
      ASSERT_EQ(
          0, struct_fields_add(&sf_rich, "ex_int", "integer", NULL, "0", NULL));
      sf_rich.fields[sf_rich.size - 1].has_min = 1;
      sf_rich.fields[sf_rich.size - 1].exclusive_min = 1;
      sf_rich.fields[sf_rich.size - 1].min_val = 1.0;
      sf_rich.fields[sf_rich.size - 1].has_max = 1;
      sf_rich.fields[sf_rich.size - 1].exclusive_max = 1;
      sf_rich.fields[sf_rich.size - 1].max_val = 10.0;
      ASSERT_EQ(
          0, struct_fields_add(&sf_rich, "b_one", "boolean", NULL, "1", NULL));
      ASSERT_EQ(0,
                write_struct_from_json_standalone_func(tmp, "RichS", &sf_rich));
      ASSERT_EQ(0,
                write_struct_to_json_standalone_func(tmp, "RichS", &sf_rich));
      for (k = 0; k < 25; ++k) {
        g_fail_io_after = k;
        g_io_calls = 0;
        g_cdd_last_alloc_err =
            write_struct_to_json_standalone_func(tmp, "RichS", &sf_rich);
        g_fail_io_after = -1;
      }
      g_cdd_last_alloc_err = struct_fields_free(&sf_rich);
    }

    {
      struct StructFields sf_bool;
      struct StructField fb = {0};
      ASSERT_EQ(0, struct_fields_init(&sf_bool));
#if defined(_MSC_VER)
      strcpy_s(fb.name, sizeof(fb.name), "only_bool");
      strcpy_s(fb.type, sizeof(fb.type), "boolean");
#else
      strcpy(fb.name, "only_bool");
      strcpy(fb.type, "boolean");
#endif
      fb.required = 1;
      sf_bool.fields[sf_bool.size++] = fb;
      ASSERT_EQ(
          0, write_struct_from_json_standalone_func(tmp, "BoolOnly", &sf_bool));
      g_cdd_last_alloc_err = struct_fields_free(&sf_bool);
    }

    {
      struct StructFields sf_edge;
      struct StructField f_ro = {0};
      struct StructField f_str_al = {0};
      struct StructField f_int_al = {0};
      char s_al_buf[] = "s_alias";
      char i_al_buf[] = "i_alias";
      char *str_aliases[2];
      char *int_aliases[2];

      ASSERT_EQ(0, struct_fields_init(&sf_edge));
#if defined(_MSC_VER)
      strcpy_s(f_ro.name, sizeof(f_ro.name), "ro_field");
      strcpy_s(f_ro.type, sizeof(f_ro.type), "string");
      strcpy_s(f_str_al.name, sizeof(f_str_al.name), "str_al");
      strcpy_s(f_str_al.type, sizeof(f_str_al.type), "string");
      strcpy_s(f_int_al.name, sizeof(f_int_al.name), "int_al");
      strcpy_s(f_int_al.type, sizeof(f_int_al.type), "integer");
#else
      strcpy(f_ro.name, "ro_field");
      strcpy(f_ro.type, "string");
      strcpy(f_str_al.name, "str_al");
      strcpy(f_str_al.type, "string");
      strcpy(f_int_al.name, "int_al");
      strcpy(f_int_al.type, "integer");
#endif
      f_ro.read_only = 1;
      str_aliases[0] = s_al_buf;
      str_aliases[1] = NULL;
      f_str_al.serde_aliases = str_aliases;
      f_str_al.n_serde_aliases = 2;

      int_aliases[0] = i_al_buf;
      int_aliases[1] = NULL;
      f_int_al.serde_aliases = int_aliases;
      f_int_al.n_serde_aliases = 2;

      sf_edge.fields[sf_edge.size++] = f_ro;
      sf_edge.fields[sf_edge.size++] = f_str_al;
      sf_edge.fields[sf_edge.size++] = f_int_al;

      ASSERT_EQ(CDD_C_SUCCESS,
                write_struct_from_json_standalone_func(tmp, "EdgeS", &sf_edge));

      sf_edge.fields[1].name[0] = '\0';
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                write_struct_from_json_standalone_func(tmp, "EdgeS", &sf_edge));
      sf_edge.fields[1].name[0] = 's';

      sf_edge.fields[2].name[0] = '\0';
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                write_struct_from_json_standalone_func(tmp, "EdgeS", &sf_edge));

      sf_edge.fields[1].serde_aliases = NULL;
      sf_edge.fields[1].n_serde_aliases = 0;
      sf_edge.fields[2].serde_aliases = NULL;
      sf_edge.fields[2].n_serde_aliases = 0;
      g_cdd_last_alloc_err = struct_fields_free(&sf_edge);
    }

    {
      struct StructFields sf_cov;
      int k;
      ASSERT_EQ(0, struct_fields_init(&sf_cov));
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_cov, "skip_f", "string", NULL, NULL, NULL);
      sf_cov.fields[sf_cov.size - 1].serde_skip = 1;
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_cov, "skip_de", "string", NULL, NULL, NULL);
      sf_cov.fields[sf_cov.size - 1].serde_skip_deserializing = 1;
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_cov, "skip_ser", "string", NULL, NULL, NULL);
      sf_cov.fields[sf_cov.size - 1].serde_skip_serializing = 1;
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_cov, "custom_t", "custom", NULL, NULL, NULL);
      g_cdd_last_alloc_err = struct_fields_add(&sf_cov, "obj_first", "object",
                                               "#/definitions/Sub", NULL, NULL);
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_cov, "fix_str_def", "string", NULL, "hi", NULL);
      sf_cov.fields[sf_cov.size - 1].fixed_array_len = 8;
      g_cdd_last_alloc_err = struct_fields_add(&sf_cov, "enum_def", "enum",
                                               "#/definitions/E", "V1", NULL);
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_cov, "num_excl", "number", NULL, NULL, NULL);
      sf_cov.fields[sf_cov.size - 1].has_min = 1;
      sf_cov.fields[sf_cov.size - 1].exclusive_min = 1;
      sf_cov.fields[sf_cov.size - 1].min_val = 0.0;
      sf_cov.fields[sf_cov.size - 1].has_max = 1;
      sf_cov.fields[sf_cov.size - 1].exclusive_max = 1;
      sf_cov.fields[sf_cov.size - 1].max_val = 100.0;
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_cov, "num_incl", "number", NULL, NULL, NULL);
      sf_cov.fields[sf_cov.size - 1].has_min = 1;
      sf_cov.fields[sf_cov.size - 1].min_val = 0.0;
      sf_cov.fields[sf_cov.size - 1].has_max = 1;
      sf_cov.fields[sf_cov.size - 1].max_val = 100.0;
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_cov, "num_none", "number", NULL, NULL, NULL);
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_cov, "int_f", "integer", NULL, NULL, NULL);
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_cov, "bool_f", "boolean", NULL, NULL, NULL);
      g_cdd_last_alloc_err = struct_fields_add(
          &sf_cov, "enum_arr_explicit", "array", "#/definitions/E", NULL, NULL);
      sf_cov.fields[sf_cov.size - 1].is_enum_array = 1;
      CDD_STRCPY(sf_cov.fields[sf_cov.size - 1].enum_array_ref,
                 sizeof(sf_cov.fields[sf_cov.size - 1].enum_array_ref),
                 "#/definitions/E");
      g_cdd_last_alloc_err =
          struct_fields_add(&sf_cov, "empty_arr", "array", NULL, NULL, NULL);

      ASSERT_EQ(CDD_C_SUCCESS,
                write_struct_from_json_standalone_func(tmp, "CovS", &sf_cov));
      ASSERT_EQ(CDD_C_SUCCESS,
                write_struct_to_json_standalone_func(tmp, "CovS", &sf_cov));
      for (k = 0; k < 40; ++k) {
        cdd_c_error_t rc_io;
        g_fail_io_after = k;
        g_io_calls = 0;
        rc_io = write_struct_to_json_standalone_func(tmp, "CovS", &sf_cov);
        g_fail_io_after = -1;
        if (rc_io == CDD_C_SUCCESS)
          break;
      }
      sf_cov.fields[4].name[0] = '\0';
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                write_struct_to_json_standalone_func(tmp, "CovS", &sf_cov));
      sf_cov.fields[4].name[0] = 'o';
#ifdef CDD_BUILD_TESTS
      {
        extern C_CDD_EXPORT int g_cdd_fail_str_after_last;
        struct StructFields sf_sub_arr;
        ASSERT_EQ(0, struct_fields_init(&sf_sub_arr));
        g_cdd_last_alloc_err = struct_fields_add(
            &sf_sub_arr, "subs", "array", "#/definitions/Sub", NULL, NULL);
        g_cdd_fail_str_after_last = 1;
        ASSERT_NEQ(CDD_C_SUCCESS, write_struct_from_json_standalone_func(
                                      tmp, "CovS", &sf_cov));
        g_cdd_fail_str_after_last = 2;
        ASSERT_NEQ(CDD_C_SUCCESS, write_struct_from_json_standalone_func(
                                      tmp, "CovS", &sf_cov));
        g_cdd_fail_str_after_last = 3;
        ASSERT_NEQ(CDD_C_SUCCESS, write_struct_from_json_standalone_func(
                                      tmp, "CovS", &sf_cov));
        g_cdd_fail_str_after_last = 1;
        ASSERT_NEQ(CDD_C_SUCCESS, write_struct_from_json_standalone_func(
                                      tmp, "SubArrS", &sf_sub_arr));
        g_cdd_fail_str_after_last = 1;
        ASSERT_NEQ(CDD_C_SUCCESS,
                   write_struct_to_json_standalone_func(tmp, "CovS", &sf_cov));
        g_cdd_fail_str_after_last = 2;
        ASSERT_NEQ(CDD_C_SUCCESS,
                   write_struct_to_json_standalone_func(tmp, "CovS", &sf_cov));
        g_cdd_fail_str_after_last = 3;
        ASSERT_NEQ(CDD_C_SUCCESS,
                   write_struct_to_json_standalone_func(tmp, "CovS", &sf_cov));
        g_cdd_fail_str_after_last = 1;
        ASSERT_NEQ(CDD_C_SUCCESS, write_struct_to_json_standalone_func(
                                      tmp, "SubArrS", &sf_sub_arr));
        g_cdd_fail_str_after_last = 0;
        g_cdd_last_alloc_err = struct_fields_free(&sf_sub_arr);
      }
#endif
      g_cdd_last_alloc_err = struct_fields_free(&sf_cov);
    }

    if (tmp)
      fclose(tmp);
    g_fail_io_after = -1;
    PASS();
  }
}

/**
 * @brief Unit test test_json_dom_comprehensive.
 * @return Greatest test result.
 */
TEST test_json_dom_comprehensive(void) {
  JSON_Value *v = NULL;
  JSON_Value *copy = NULL;
  JSON_Object *o = NULL;
  JSON_Array *a = NULL;
  char *s = NULL;
  const char *cs = NULL;
  char bom_json[32];

  /* Null argument checks */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_parse_string(NULL, &v));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_parse_string("{}", NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_parse_file(NULL, &v));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_parse_file("x.json", NULL));
  ASSERT_EQ(CDD_C_ERROR_IO, cdd_json_parse_file("no_such_file_999.json", &v));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_init_object(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_init_array(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_value_init_string("a", NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_init_string(NULL, &v));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_value_init_number(1.0, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_init_boolean(1, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_init_null(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_deep_copy(NULL, &v));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_deep_copy(v, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_serialize_to_string(NULL, &s));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_serialize_to_string(v, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_serialize_to_string_pretty(NULL, &s));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_serialize_to_string_pretty(v, NULL));
  ASSERT_EQ(JSONFailure, json_serialize_to_file_pretty(NULL, "x.json"));

  /* BOM + Unicode escape sequences (1, 2, 3, and 4 byte UTF-8) */
  bom_json[0] = '\xEF';
  bom_json[1] = '\xBB';
  bom_json[2] = '\xBF';
  bom_json[3] = '\"';
  bom_json[4] = '\\';
  bom_json[5] = 'u';
  bom_json[6] = '0';
  bom_json[7] = '0';
  bom_json[8] = '4';
  bom_json[9] = '1';
  bom_json[10] = '\\';
  bom_json[11] = 'u';
  bom_json[12] = '0';
  bom_json[13] = '0';
  bom_json[14] = 'e';
  bom_json[15] = '9';
  bom_json[16] = '\\';
  bom_json[17] = 'u';
  bom_json[18] = '2';
  bom_json[19] = '0';
  bom_json[20] = 'A';
  bom_json[21] = 'C';
  bom_json[22] = '\\';
  bom_json[23] = 'u';
  bom_json[24] = 'D';
  bom_json[25] = '8';
  bom_json[26] = '3';
  bom_json[27] = 'D';
  bom_json[28] = '\\';
  bom_json[29] = 'u';
  bom_json[30] = 'D';
  bom_json[31] = 'E';
  {
    char full_bom[40];
    memcpy(full_bom, bom_json, 32);
    full_bom[32] = '0';
    full_bom[33] = '0';
    full_bom[34] = '\"';
    full_bom[35] = '\0';
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string(full_bom, &v));
    ASSERT(v != NULL);
    g_cdd_last_alloc_err = json_value_free(v);
  }

  /* Invalid escapes, unpaired surrogates, leading zeros, trailing garbage */
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("\"\\uD800\"", &v));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("\"\\uDC00\"", &v));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("\"\\uZZZZ\"", &v));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("\"\\x\"", &v));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("01", &v));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("-a", &v));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("{} extra", &v));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("true false", &v));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("123 abc", &v));
  ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("[1,2] []", &v));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("{}  \n\t\r", &v));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

  /* P1.3 & P1.4: Embedded NUL bytes in strings and object keys */
  {
    size_t slen = 0;
    const char raw_nul[5] = {'a', '\0', 'b', '\0', 'c'};
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_value_init_string_with_len(raw_nul, 5, &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_string_len(v, &slen));
    ASSERT_EQ((size_t)5, slen);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_serialize_to_string(v, &s));
    ASSERT_STR_EQ("\"a\\u0000b\\u0000c\"", s);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(s));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string(
                  "{\"k\\u00001\":\"v\\u00001\",\"k\\u00002\":\"v2\"}", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_object_get_count(v->object_val, &slen));
    ASSERT_EQ((size_t)2, slen);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_deep_copy(v, &copy));
    {
      int eq = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_equals(v, copy, &eq));
      ASSERT_EQ(1, eq);
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(copy));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
  }

  /* P1.5: Parse error diagnostics (line, column, byte_offset) */
  {
    struct cdd_json_parse_error perr;
    ASSERT_EQ(
        CDD_C_ERROR_PARSE,
        cdd_json_parse_string_ex("{\n  \"a\": 1,\n  \"b\": @\n}", &v, &perr));
    ASSERT_EQ((size_t)3, perr.line);
    ASSERT_EQ((size_t)8, perr.column);
    ASSERT(perr.byte_offset > 0);
  }

  /* P1.6: Comments, array_remove/clear, equals, validate, dotremove, buffer */
  {
    int eq = 0;
    int has = 0;
    size_t req_sz = 0;
    char sbuf[128];
    JSON_Value *schema = NULL;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string_with_comments(
            "// top comment\n{\n /* block \n comment */ \"x\": [1, 2, 3]\n}",
            &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("{\"x\":[0]}", &schema));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_validate(schema, v));
    ASSERT_EQ(JSONSuccess, json_validate(schema, v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(schema));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_array_remove(v->object_val->values[0]->array_val, 1));
    ASSERT_EQ((size_t)2,
              json_array_get_count(v->object_val->values[0]->array_val));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_array_clear(v->object_val->values[0]->array_val));
    ASSERT_EQ((size_t)0,
              json_array_get_count(v->object_val->values[0]->array_val));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_object_dotset_string(
                                 v->object_val, "nested.key", "val"));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_dothas_value(v->object_val, "nested.key", &has));
    ASSERT_EQ(1, has);
    ASSERT_EQ(CDD_JSON_TRUE,
              json_object_dothas_value(v->object_val, "nested.key"));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_dotremove(v->object_val, "nested.key"));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_dothas_value(v->object_val, "nested.key", &has));
    ASSERT_EQ(0, has);

    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_serialization_size(v, 0, &req_sz));
    ASSERT(req_sz > 2 && req_sz < sizeof(sbuf));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_buffer(v, sbuf, 2, 0));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_serialize_to_buffer(v, sbuf, sizeof(sbuf), 0));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_equals(v, v, &eq));
    ASSERT_EQ(1, eq);
    ASSERT_EQ(CDD_JSON_TRUE, json_value_equals(v, v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
  }

  /* P2.1 & P2.2: 64-bit integer precision round-trip */
  {
    int64_t i64_in = (((int64_t)1) << 53) + (int64_t)1;
    int64_t i64_out = 0;
    uint64_t u64_in = (uint64_t)-1;
    uint64_t u64_out = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int64(i64_in, &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int64(v, &i64_out));
    ASSERT_EQ(i64_in, i64_out);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_serialize_to_string(v, &s));
    ASSERT_STR_EQ("9007199254740993", s);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(s));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_uint64(u64_in, &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_uint64(v, &u64_out));
    ASSERT_EQ(u64_in, u64_out);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_serialize_to_string(v, &s));
    ASSERT_STR_EQ("18446744073709551615", s);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(s));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string("{\"big\":9007199254740993}", &v));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_get_int64(v->object_val, "big", &i64_out));
    ASSERT_EQ(i64_in, i64_out);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_set_int64(v->object_val, "neg", -i64_in));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_get_int64(v->object_val, "neg", &i64_out));
    ASSERT_EQ(-i64_in, i64_out);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
  }

  /* P2.3: 128-bit integer precision round-trip, object/array helpers & hash
   * index */
  {
    cdd_int128_t i128_in;
    cdd_int128_t i128_out;
    cdd_uint128_t u128_in;
    cdd_uint128_t u128_out;
    int64_t i64_tmp = 0;
    uint64_t u64_tmp = 0;
    int idx;
    char kbuf[32];

    /* 2^100 + 7 = high: 1<<36, low: 7 */
    i128_in.high = ((int64_t)1) << 36;
    i128_in.low = 7u;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int128(i128_in, &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int128(v, &i128_out));
    ASSERT_EQ(i128_in.high, i128_out.high);
    ASSERT_EQ(i128_in.low, i128_out.low);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_uint128(v, &u128_out));
    ASSERT_EQ((uint64_t)i128_in.high, u128_out.high);
    ASSERT_EQ(i128_in.low, u128_out.low);
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_value_get_int64(v, &i64_tmp));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_value_get_uint64(v, &u64_tmp));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_serialize_to_string(v, &s));
    ASSERT_STR_EQ("1267650600228229401496703205383", s);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(s));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* Negative 128-bit integer: -(2^100 + 7) */
    i128_in.high = ~(((int64_t)1) << 36);
    i128_in.low = (~((uint64_t)7u)) + 1u;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int128(i128_in, &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int128(v, &i128_out));
    ASSERT_EQ(i128_in.high, i128_out.high);
    ASSERT_EQ(i128_in.low, i128_out.low);
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_value_get_uint128(v, &u128_out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_serialize_to_string(v, &s));
    ASSERT_STR_EQ("-1267650600228229401496703205383", s);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(s));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* Max unsigned 128-bit integer: 2^128 - 1 */
    u128_in.high = (uint64_t)-1;
    u128_in.low = (uint64_t)-1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_uint128(u128_in, &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_uint128(v, &u128_out));
    ASSERT_EQ(u128_in.high, u128_out.high);
    ASSERT_EQ(u128_in.low, u128_out.low);
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_value_get_int128(v, &i128_out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_serialize_to_string(v, &s));
    ASSERT_STR_EQ("340282366920938463463374607431768211455", s);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(s));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* Parse 128-bit numbers from JSON and test object/array helpers */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string(
                  "{\"u128\":340282366920938463463374607431768211455,"
                  "\"i128\":-1267650600228229401496703205383,"
                  "\"u64\":18446744073709551615}",
                  &v));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_get_uint128(v->object_val, "u128", &u128_out));
    ASSERT_EQ(u128_in.high, u128_out.high);
    ASSERT_EQ(u128_in.low, u128_out.low);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_get_int128(v->object_val, "i128", &i128_out));
    ASSERT_EQ(i128_in.high, i128_out.high);
    ASSERT_EQ(i128_in.low, i128_out.low);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_get_uint64(v->object_val, "u64", &u64_tmp));
    ASSERT_EQ((uint64_t)-1, u64_tmp);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_set_uint64(v->object_val, "u64_2", 12345u));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_set_int128(v->object_val, "i128_2", i128_in));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_set_uint128(v->object_val, "u128_2", u128_in));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* Array 64/128-bit helpers */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_array(&v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_array_append_int64(v->array_val, -42));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_array_append_uint64(v->array_val, 42u));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_array_append_int128(v->array_val, i128_in));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_array_append_uint128(v->array_val, u128_in));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_array_get_int64(v->array_val, 0, &i64_tmp));
    ASSERT_EQ((int64_t)-42, i64_tmp);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_array_get_uint64(v->array_val, 1, &u64_tmp));
    ASSERT_EQ((uint64_t)42u, u64_tmp);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_array_get_int128(v->array_val, 2, &i128_out));
    ASSERT_EQ(i128_in.high, i128_out.high);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_array_get_uint128(v->array_val, 3, &u128_out));
    ASSERT_EQ(u128_in.high, u128_out.high);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* Hash index exercise (> 32 keys, overwrite, lookup, remove) */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_object(&v));
    for (idx = 0; idx < 40; ++idx) {
#if defined(_MSC_VER)
      sprintf_s(kbuf, sizeof(kbuf), "key_%d", idx);
#else
      sprintf(kbuf, "key_%d", idx);
#endif
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_object_set_int64(v->object_val, kbuf, (int64_t)idx));
    }
    /* Overwrite via hash table */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_set_int64(v->object_val, "key_15", 999));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_get_int64(v->object_val, "key_15", &i64_tmp));
    ASSERT_EQ((int64_t)999, i64_tmp);
    ASSERT_EQ(
        CDD_C_ERROR_NOT_FOUND,
        cdd_json_object_get_int64(v->object_val, "missing_key", &i64_tmp));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_object_remove(v->object_val, "key_15"));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_object_get_int64(v->object_val, "key_15", &i64_tmp));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* Trailing commas in cdd_json_parse_string_with_comments */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string_with_comments(
                  "{\"arr\": [1, 2, ], \"obj\": {\"k\": \"v,\", }, }", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* RFC 9535 JSONPath nodelist query & recursive descent */
    {
      JSON_Value *jp_doc = NULL;
      JSON_Value *nodelist = NULL;
      const JSON_Value *first_match = NULL;
      size_t nl_cnt = 0;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_json_parse_string(
              "{\"store\":{\"book\":[{\"author\":\"A\",\"price\":10},"
              "{\"author\":\"B\",\"price\":20}],\"bicycle\":{\"price\":30}}}",
              &jp_doc));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_jsonpath_get(jp_doc, "$..price", &first_match));
      ASSERT(first_match != NULL);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_jsonpath_get(jp_doc, "$..*", &first_match));
      ASSERT(first_match != NULL);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_jsonpath_query(jp_doc, "$..price", &nodelist));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_array_get_count(nodelist->array_val, &nl_cnt));
      ASSERT_EQ(3u, nl_cnt);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_json_jsonpath_query(jp_doc, "$.store.book[*].author", &nodelist));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_array_get_count(nodelist->array_val, &nl_cnt));
      ASSERT_EQ(2u, nl_cnt);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_jsonpath_query(jp_doc, "$.store['book','bicycle']",
                                        &nodelist));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_array_get_count(nodelist->array_val, &nl_cnt));
      ASSERT_EQ(2u, nl_cnt);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));

      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_query(
                                   jp_doc, "$.store.book[0,1]", &nodelist));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_array_get_count(nodelist->array_val, &nl_cnt));
      ASSERT_EQ(2u, nl_cnt);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));

      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_query(
                                   jp_doc, "$.store.book[:2:1]", &nodelist));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_array_get_count(nodelist->array_val, &nl_cnt));
      ASSERT_EQ(2u, nl_cnt);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));

      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_query(
                                   jp_doc, "$.store.book[0:2:1]", &nodelist));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_array_get_count(nodelist->array_val, &nl_cnt));
      ASSERT_EQ(2u, nl_cnt);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));

      /* RFC 9535 compound filters (&&, ||, !) and functions (length, count,
       * match, search) */
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_json_jsonpath_get(
              jp_doc,
              "$.store.book[?(@.price >= 10 && !(@.author == 'A'))].author",
              &first_match));
      ASSERT(first_match != NULL && first_match->type == JSONString);
      ASSERT_STR_EQ("B", first_match->string_val);

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_json_jsonpath_get(
              jp_doc,
              "$.store.book[?(length(@.author) == 1 && match(@.author, 'B'))]",
              &first_match));
      ASSERT(first_match != NULL);

      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_json_jsonpath_get(jp_doc,
                                      "$.store.book[?(@['no_such'] == 1)]",
                                      &first_match));
      ASSERT_NEQ(CDD_C_SUCCESS,
                 cdd_json_jsonpath_get(jp_doc,
                                       "$.store.book[?(search(@.author, '['))]",
                                       &first_match));

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_jsonpath_query(
                    jp_doc,
                    "$.store.book[?(search(@.author, 'A') || @.price == 20)]",
                    &nodelist));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_array_get_count(nodelist->array_val, &nl_cnt));
      ASSERT_EQ(2u, nl_cnt);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));

      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(jp_doc));
    }

    /* RFC 9535 Extended JSONPath: nested filter paths, bracketed filter keys,
     * escaped quotes, root $ comparisons, value(), and I-Regexp match/search */
    {
      JSON_Value *ext_doc = NULL;
      JSON_Value *nodelist = NULL;
      const JSON_Value *first_match = NULL;
      size_t nl_cnt = 0;

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_json_parse_string(
              "{\"max_price\":15,\"a'b\":\"quoted_val\",\"items\":["
              "{\"meta\":{\"code\":\"AB-12\",\"cost\":10},\"tags\":[\"x\"]},"
              "{\"meta\":{\"code\":\"CD-99\",\"cost\":20},\"tags\":[\"y\"]}]}",
              &ext_doc));

      /* Escaped quote in bracketed selector */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_jsonpath_get(ext_doc, "$['a\\'b']", &first_match));
      ASSERT(first_match != NULL && first_match->type == JSONString);
      ASSERT_STR_EQ("quoted_val", first_match->string_val);

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_jsonpath_query(ext_doc, "$['a\\'b']", &nodelist));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_array_get_count(nodelist->array_val, &nl_cnt));
      ASSERT_EQ(1u, nl_cnt);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));

      /* Nested filter path @.meta.cost <= $.max_price and @['meta']['cost'] */
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_json_jsonpath_query(
              ext_doc, "$.items[?(@.meta.cost <= $.max_price)]", &nodelist));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_array_get_count(nodelist->array_val, &nl_cnt));
      ASSERT_EQ(1u, nl_cnt);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_jsonpath_get(
                    ext_doc,
                    "$.items[?(@['meta']['cost'] == 20 && @.tags[0] == 'y')]",
                    &first_match));
      ASSERT(first_match != NULL);

      /* value() function extension and I-Regexp match()/search() */
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_get(
                                   ext_doc,
                                   "$.items[?(value(@.meta.code) == 'AB-12' && "
                                   "match(@.meta.code, '^[A-Z]+-\\\\d+$') && "
                                   "search(@.meta.code, '12|99'))]",
                                   &first_match));
      ASSERT(first_match != NULL);

      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(ext_doc));
    }

    /* RFC 8785 UTF-16 code unit key sorting & canonical number formatting,
     * cdd_json_array_insert_value, cdd_json_serialize_to_fp, and NDJSON */
    {
      JSON_Value *jcs_doc = NULL;
      JSON_Value *nd_arr = NULL;
      JSON_Value *nd_line = NULL;
      JSON_Value *ins_v = NULL;
      char *jcs_str = NULL;
      char *nd_str = NULL;
      size_t cnt = 0;

      /* U+10000 (\uD800\uDC00 -> F0 90 80 80) has UTF-16 unit 0xD800, which
       * must sort BEFORE U+E000 (\uE000 -> EE 80 80, UTF-16 unit 0xE000) */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_parse_string(
                    "{\"\\uE000\":1.00,\"\\uD800\\uDC00\":1e2,\"zero\":-0.0}",
                    &jcs_doc));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_serialize_to_string_canonical(jcs_doc, &jcs_str));
      ASSERT_STR_EQ("{\"zero\":0,\"\xF0\x90\x80\x80\":100,\"\xEE\x80\x80\":1}",
                    jcs_str);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(jcs_str));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(jcs_doc));

      /* NDJSON parse & serialize + cdd_json_array_insert_value */
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_ndjson_parse_line(NULL, &nd_line));
      ASSERT_EQ(CDD_C_ERROR_PARSE,
                cdd_json_ndjson_parse_line("  \r\n", &nd_line));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_ndjson_parse_line("{\"id\":1}\r\n", &nd_line));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nd_line));

      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_ndjson_parse_string(
                                   "{\"a\":1}\n\n{\"b\":2}\r\n", &nd_arr));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_array_get_count(nd_arr->array_val, &cnt));
      ASSERT_EQ(2u, cnt);

      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int64(42, &ins_v));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_array_insert_value(nd_arr->array_val, 1, ins_v));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_array_get_count(nd_arr->array_val, &cnt));
      ASSERT_EQ(3u, cnt);

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_ndjson_serialize_array(nd_arr->array_val, &nd_str));
      ASSERT_STR_EQ("{\"a\":1}\n42\n{\"b\":2}\n", nd_str);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(nd_str));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nd_arr));
    }

    /* Phase 2: cdd_json_parse_buffer, cdd_json_parse_string_with_options,
     * cdd_json_serialize_to_string_canonical,
     * cdd_json_pointer_escape/set/remove
     */
    {
      struct cdd_json_parse_options popts;
      char esc_tok[32];
      JSON_Value *set_val = NULL;
      const JSON_Value *got_val = NULL;

      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_parse_buffer(NULL, 2, &v));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_parse_buffer("{}", 2, NULL));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_parse_buffer("{\"k\":1}trailing", 7, &v));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

      memset(&popts, 0, sizeof(popts));
      popts.reject_duplicate_keys = 1;
      ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string_with_options(
                                       "{\"a\":1,\"a\":2}", &popts, &v));
      popts.max_depth = 2;
      ASSERT_EQ(CDD_C_ERROR_PARSE,
                cdd_json_parse_string_with_options("[[[1]]]", &popts, &v));
      popts.max_depth = 0;
      popts.allow_comments = 1;
      popts.allow_trailing_commas = 1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string_with_options(
                                   "/* c */ {\"b\":2, \"a\":1, }", &popts, &v));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_serialize_to_string_canonical(v, &s));
      ASSERT_STR_EQ("{\"a\":1,\"b\":2}", s);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(s));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_pointer_escape(NULL, esc_tok, sizeof(esc_tok)));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_pointer_escape("a/b~c", NULL, sizeof(esc_tok)));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_pointer_escape("a/b~c", esc_tok, 4));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_pointer_escape("a/b~c", esc_tok, sizeof(esc_tok)));
      ASSERT_STR_EQ("a~1b~0c", esc_tok);

      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string(
                                   "{\"obj\":{\"x\":1},\"arr\":[10,20]}", &v));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int64(99, &set_val));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_pointer_set(v, "/obj/y", set_val));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_pointer_get(v, "/obj/y", &got_val));
      ASSERT(got_val != NULL && got_val->int64_val == 99);

      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int64(30, &set_val));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_pointer_set(v, "/arr/1", set_val));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_pointer_remove(v, "/obj/x"));
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_json_pointer_get(v, "/obj/x", &got_val));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_pointer_remove(v, "/arr/0"));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
    }
  }

  /* P3.1 & P3.4: RFC 6901 JSON Pointer, RFC 7396 Merge Patch, RFC 6902 Patch */
  {
    const JSON_Value *found = NULL;
    JSON_Value *patch = NULL;
    JSON_Value *patched = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string("{\"a\":{\"b/c\":[\"x\",\"y\"]}}", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_pointer_get(v, "#/a/b~1c/1", &found));
    ASSERT(found != NULL && found->type == JSONString);
    ASSERT_STR_EQ("y", found->string_val);

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string("{\"a\":null,\"d\":42}", &patch));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_merge_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_object_get_value(patched->object_val, "a", &copy));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patched));

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string(
            "[{\"op\":\"test\",\"path\":\"/a/b~1c/0\",\"value\":\"x\"},"
            "{\"op\":\"add\",\"path\":\"/a/b~1c/-\",\"value\":\"z\"},"
            "{\"op\":\"replace\",\"path\":\"/a/b~1c/0\",\"value\":\"w\"},"
            "{\"op\":\"copy\",\"from\":\"/a/b~1c/2\",\"path\":\"/copied\"},"
            "{\"op\":\"move\",\"from\":\"/copied\",\"path\":\"/moved\"},"
            "{\"op\":\"remove\",\"path\":\"/a/b~1c/1\"}]",
            &patch));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_pointer_get(patched, "/moved", &found));
    ASSERT_STR_EQ("z", found->string_val);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
  }

  /* Object & Array mutators, dotset/dotget, clear, replace */
  {
    JSON_Value *_cdd_jv_1 = NULL;
    g_cdd_last_alloc_err = cdd_json_value_init_object(&_cdd_jv_1);
    v = _cdd_jv_1;
  }
  o = json_value_get_object(v);
  ASSERT_EQ(JSONSuccess, json_object_dotset_string(o, "a.b.c", "hello"));
  ASSERT_EQ(JSONSuccess, json_object_dotset_number(o, "a.b.n", 12.5));
  ASSERT_EQ(JSONSuccess, json_object_dotset_boolean(o, "a.b.flag", 1));
  ASSERT_EQ(JSONSuccess, json_object_dotset_null(o, "a.b.nil"));
  {
    JSON_Value *_cdd_jv_1 = NULL;
    const char *_cdd_js_1 = NULL;
    if (cdd_json_object_dotget_value(o, "a.b.c", &_cdd_jv_1) == CDD_C_SUCCESS &&
        _cdd_jv_1 && _cdd_jv_1->type == JSONString)
      _cdd_js_1 = _cdd_jv_1->string_val;
    ASSERT_STR_EQ("hello", _cdd_js_1);
  }
  {
    JSON_Value *_cdd_jv_1 = NULL;
    JSON_Object *_cdd_jo_1 = NULL;
    if (cdd_json_object_dotget_value(o, "a.b", &_cdd_jv_1) == CDD_C_SUCCESS &&
        _cdd_jv_1 && _cdd_jv_1->type == JSONObject)
      _cdd_jo_1 = _cdd_jv_1->object_val;
    ASSERT(_cdd_jo_1 != NULL);
  }
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_object_get_string(o, "a", &cs));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_object_get_array(o, "a", &a));

  ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_deep_copy(v, &copy));
  g_cdd_last_alloc_err = json_value_free(copy);
  ASSERT_EQ(JSONSuccess, json_object_clear(o));
  ASSERT_EQ(0u, json_object_get_count(o));
  g_cdd_last_alloc_err = json_value_free(v);

  {
    JSON_Value *_cdd_jv_1 = NULL;
    g_cdd_last_alloc_err = cdd_json_value_init_array(&_cdd_jv_1);
    v = _cdd_jv_1;
  }
  a = json_value_get_array(v);
  ASSERT_EQ(JSONSuccess, json_array_append_string(a, "s0"));
  ASSERT_EQ(JSONSuccess, json_array_append_number(a, 1.0));
  ASSERT_EQ(JSONSuccess, json_array_append_boolean(a, 0));
  ASSERT_EQ(JSONSuccess, json_array_append_null(a));
  ASSERT_EQ(JSONSuccess, json_array_replace_string(a, 0, "s1"));
  ASSERT_EQ(JSONSuccess, json_array_replace_number(a, 1, 2.0));
  ASSERT_EQ(JSONSuccess, json_array_replace_boolean(a, 2, 1));
  ASSERT_EQ(JSONSuccess, json_array_replace_null(a, 3));
  ASSERT_EQ(JSONFailure, json_array_replace_null(a, 99));
  ASSERT_EQ(CDD_JSON_TRUE, json_array_get_boolean(a, 2));
  ASSERT_EQ(CDD_JSON_ERR_BOOL, json_array_get_boolean(a, 99));
  g_cdd_last_alloc_err = json_value_free(v);

  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_STANDALONE_JSON_H */
