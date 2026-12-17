/**
 * @file test_code2schema_internals_reach.h
 * @brief Targeted branch coverage reach tests for code2schema.c.
 * @author Samuel Marks
 */

#ifndef TEST_CODE2SCHEMA_INTERNALS_REACH_H
#define TEST_CODE2SCHEMA_INTERNALS_REACH_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include "cdd_c_error.h"
#include "classes/emit/struct.h"
#include "classes/parse/code2schema.h"
#include <greatest.h>
#include <parson.h>
/* clang-format on */

/** @brief Test definition g_cdd_fail_json_set_value. */
extern C_CDD_EXPORT volatile int g_cdd_fail_json_set_value;
/** @brief Test definition g_cdd_fail_json_serialize. */
extern C_CDD_EXPORT int g_cdd_fail_json_serialize;

/**
 * @brief Targeted tests to reach 100% branch coverage in code2schema.c.
 *
 * @return TEST_PASSED on success.
 */
TEST test_code2schema_reach_100_percent_coverage(void) {
  /* 1. copy_string_array_code2schema OOM */
  {
    char **dst = NULL;
    size_t dst_count = 0;
    char *src_arr[1];
    src_arr[0] = cdd_test_mut_str("item");
    ASSERT_EQ(CDD_C_SUCCESS,
              copy_string_array_code2schema(&dst, &dst_count, src_arr, 1));
    g_cdd_last_alloc_err = free_string_array_code2schema(dst, dst_count);
    dst = NULL;
    dst_count = 0;
    g_cdd_alloc_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY,
              copy_string_array_code2schema(&dst, &dst_count, src_arr, 1));
    g_cdd_alloc_fail = 0;
  }

  /* 2. parse_type_union_array_code2schema */
  {
    JSON_Value *arr_v = NULL;
    char **u_types = NULL;
    size_t n_u = 0;
    const char *prim = NULL;
    int nullable = 0;
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err =
          cdd_json_parse_string("[\"string\", \"integer\"]", &_cdd_jv_1);
      arr_v = _cdd_jv_1;
    }
    ASSERT_EQ(CDD_C_SUCCESS, parse_type_union_array_code2schema(
                                 json_value_get_array(arr_v), &u_types, &n_u,
                                 &prim, &nullable));
    g_cdd_last_alloc_err = free_string_array_code2schema(u_types, n_u);
    g_cdd_last_alloc_err = json_value_free(arr_v);

    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string("[\"null\"]", &_cdd_jv_1);
      arr_v = _cdd_jv_1;
    }
    u_types = NULL;
    n_u = 0;
    prim = NULL;
    nullable = 0;
    ASSERT_EQ(CDD_C_SUCCESS, parse_type_union_array_code2schema(
                                 json_value_get_array(arr_v), &u_types, &n_u,
                                 &prim, &nullable));
    g_cdd_last_alloc_err = free_string_array_code2schema(u_types, n_u);
    g_cdd_last_alloc_err = json_value_free(arr_v);
  }

  /* 3. g_cdd_fail_json_set_value in c2s_merge_schema_extras_strings */
  {
    char *extras = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, c_cdd_strdup("{\"orig\":1}", &extras));
    g_cdd_fail_json_set_value = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY,
              c2s_merge_schema_extras_strings(&extras, "{\"a\":1}"));
    g_cdd_fail_json_set_value = 0;
    C_CDD_FREE(extras);
  }

  /* 4. parse_struct_member_line bitfields */
  {
    struct StructFields sf;
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS, parse_struct_member_line("int a :", &sf));
    ASSERT_EQ(CDD_C_SUCCESS, parse_struct_member_line("int b :   ", &sf));
    ASSERT_EQ(CDD_C_SUCCESS, parse_struct_member_line("int c : ;", &sf));
    ASSERT_EQ(CDD_C_SUCCESS, parse_struct_member_line("int d : (1+2)", &sf));
    ASSERT_EQ(CDD_C_SUCCESS, parse_struct_member_line("int e : MY_FLAG", &sf));
    ASSERT_EQ(CDD_C_SUCCESS, parse_struct_member_line("int f : +1", &sf));
    g_cdd_last_alloc_err = struct_fields_free(&sf);
  }

  /* 5. Pointer with * in raw type */
  {
    struct StructFields sf;
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS, parse_struct_member_line("char * *ptr;", &sf));
    ASSERT_EQ(CDD_C_SUCCESS, parse_struct_member_line("int * *pp;", &sf));
    g_cdd_last_alloc_err = struct_fields_free(&sf);
  }

  /* 6. FAM variations */
  {
    struct StructFields sf;
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS, parse_struct_member_line("char buf[];", &sf));
    ASSERT_EQ(CDD_C_SUCCESS, parse_struct_member_line("char name[0];", &sf));
    ASSERT_EQ(CDD_C_SUCCESS, parse_struct_member_line("int items[];", &sf));
    ASSERT_EQ(CDD_C_SUCCESS,
              parse_struct_member_line("uint32_t counts[];", &sf));
    ASSERT_EQ(CDD_C_SUCCESS,
              parse_struct_member_line("/* @shard_key */ int id;", &sf));
    g_cdd_last_alloc_err = struct_fields_free(&sf);
  }

  /* 7. json_object_to_struct_fields properties */
  {
    JSON_Value *schema;
    struct StructFields sf;

    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string(
          "{\"properties\": {\"x\": {\"default\": 10}}}", &_cdd_jv_1);
      schema = _cdd_jv_1;
    }
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS, json_object_to_struct_fields(
                                 json_value_get_object(schema), &sf, NULL));
    g_cdd_last_alloc_err = struct_fields_free(&sf);
    g_cdd_last_alloc_err = json_value_free(schema);

    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string(
          "{\"properties\": {\"arr\": {\"type\": \"array\"}}}", &_cdd_jv_1);
      schema = _cdd_jv_1;
    }
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS, json_object_to_struct_fields(
                                 json_value_get_object(schema), &sf, NULL));
    g_cdd_last_alloc_err = struct_fields_free(&sf);
    g_cdd_last_alloc_err = json_value_free(schema);

    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string(
          "{\"properties\": {\"n\": {\"type\": \"number\", "
          "\"exclusiveMaximum\": false}}}",
          &_cdd_jv_1);
      schema = _cdd_jv_1;
    }
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS, json_object_to_struct_fields(
                                 json_value_get_object(schema), &sf, NULL));
    g_cdd_last_alloc_err = struct_fields_free(&sf);
    g_cdd_last_alloc_err = json_value_free(schema);
  }

  /* 8. c2s_strip_quotes */
  {
    const char *out_s = NULL;
    char buf[16];
    ASSERT_EQ(CDD_C_SUCCESS, c2s_strip_quotes("\"abc\"", buf, 0, &out_s));
    ASSERT_EQ(CDD_C_SUCCESS,
              c2s_strip_quotes("\"abc", buf, sizeof(buf), &out_s));
    ASSERT_EQ(CDD_C_SUCCESS,
              c2s_strip_quotes("\"abc\"", NULL, sizeof(buf), &out_s));
  }

  /* 9. c2s_parse_bool_default and c2s_parse_number_default */
  {
    int has_val = 0;
    int has_nval = 0;
    double nval = 0;
    ASSERT_EQ(CDD_C_SUCCESS, c2s_parse_bool_default("true", NULL, &has_val));
    ASSERT_EQ(CDD_C_SUCCESS, c2s_parse_number_default("123", NULL, &has_nval));
    ASSERT_EQ(CDD_C_SUCCESS,
              c2s_parse_number_default("3.14", &nval, &has_nval));
    ASSERT_EQ(CDD_C_SUCCESS,
              c2s_parse_number_default("not_a_num", &nval, &has_nval));
  }

  /* c2s_collapse_arrays loop exit */
  {
    struct StructFields sf_coll;
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf_coll));
    ASSERT_EQ(0, struct_fields_add(&sf_coll, "n_foo", "integer", "", NULL, ""));
    ASSERT_EQ(0, struct_fields_add(&sf_coll, "bar", "string", "", NULL, ""));
    ASSERT_EQ(CDD_C_SUCCESS, c2s_collapse_arrays(&sf_coll));
    g_cdd_last_alloc_err = struct_fields_free(&sf_coll);
  }

  /* 10. ref_points_to_string_enum */
  {
    JSON_Value *root_v = NULL;
    int pts = 0;
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_value_init_object(&_cdd_jv_1);
      root_v = _cdd_jv_1;
    }
    ASSERT_EQ(CDD_C_SUCCESS, ref_points_to_string_enum(
                                 json_value_get_object(root_v), NULL, &pts));
    ASSERT_EQ(CDD_C_SUCCESS,
              ref_points_to_string_enum(json_value_get_object(root_v),
                                        "#/components/", &pts));
    g_cdd_last_alloc_err = json_value_free(root_v);
  }

  /* 11. required_name_in_list */
  {
    JSON_Value *req_v = NULL;
    int in_l = 0;
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string("[\"a\", 123]", &_cdd_jv_1);
      req_v = _cdd_jv_1;
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              required_name_in_list(json_value_get_array(req_v), NULL, &in_l));
    ASSERT_EQ(CDD_C_SUCCESS,
              required_name_in_list(json_value_get_array(req_v), "b", &in_l));
    g_cdd_last_alloc_err = json_value_free(req_v);
  }

  /* 12. resolve_schema_ref_object */
  {
    JSON_Value *root_v = NULL;
    const JSON_Object *out_obj = NULL;
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_value_init_object(&_cdd_jv_1);
      root_v = _cdd_jv_1;
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              resolve_schema_ref_object(json_value_get_object(root_v), NULL,
                                        &out_obj));
    ASSERT_EQ(CDD_C_SUCCESS,
              resolve_schema_ref_object(json_value_get_object(root_v),
                                        "#/components/", &out_obj));
    g_cdd_last_alloc_err = json_value_free(root_v);
  }

  /* 13. c2s_collect_string_array with non-string */
  {
    JSON_Value *arr_v = NULL;
    char **arr_out = NULL;
    size_t cnt = 0;
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err =
          cdd_json_parse_string("[123, \"valid\"]", &_cdd_jv_1);
      arr_v = _cdd_jv_1;
    }
    ASSERT_EQ(CDD_C_SUCCESS, c2s_collect_string_array(
                                 json_value_get_array(arr_v), &arr_out, &cnt));
    g_cdd_last_alloc_err = free_string_array_code2schema(arr_out, cnt);
    g_cdd_last_alloc_err = json_value_free(arr_v);
  }

  /* 14. sanitize_identifier with char > 'z' */
  {
    char *san = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, sanitize_identifier("hello{world|test}~", &san));
    C_CDD_FREE(san);
  }

  /* 15. make_inline_schema_name empty strings */
  {
    char *iname = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, make_inline_schema_name("", "", "", &iname));
    C_CDD_FREE(iname);
  }

  /* 16. discriminator_value_for_variant non-string value */
  {
    JSON_Value *sch = NULL;
    char *disc_val = NULL;
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err =
          cdd_json_parse_string("{\"mapping\": {\"key\": 123}}", &_cdd_jv_1);
      sch = _cdd_jv_1;
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              discriminator_value_for_variant(json_value_get_object(sch),
                                              "schema", "ref", &disc_val));
    C_CDD_FREE(disc_val);
    g_cdd_last_alloc_err = json_value_free(sch);
  }

  /* 17. merge_struct_field exclusive bounds */
  {
    struct StructField dest, src;
    struct StructFields dest_sfs, src_sfs;
    memset(&dest, 0, sizeof(dest));
    memset(&src, 0, sizeof(src));
    memset(&dest_sfs, 0, sizeof(dest_sfs));
    memset(&src_sfs, 0, sizeof(src_sfs));
    dest.has_min = 1;
    dest.min_val = 5;
    dest.exclusive_min = 1;
    src.has_min = 1;
    src.min_val = 5;
    src.exclusive_min = 1;
    dest.has_max = 1;
    dest.max_val = 10;
    dest.exclusive_max = 1;
    src.has_max = 1;
    src.max_val = 10;
    src.exclusive_max = 1;
    ASSERT_EQ(CDD_C_SUCCESS, merge_struct_field(&dest, &src));
    ASSERT_EQ(CDD_C_SUCCESS, merge_struct_fields(&dest_sfs, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, merge_struct_fields(NULL, &src_sfs));
  }

  /* 18. apply_allof_to_struct_fields & fallback */
  {
    JSON_Value *allof_v = NULL;
    JSON_Value *allof_ref = NULL;
    struct StructFields sf;
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string("[{}]", &_cdd_jv_1);
      allof_v = _cdd_jv_1;
    }
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string(
          "[{\"$ref\": \"#/components/schemas/Foo\"}]", &_cdd_jv_1);
      allof_ref = _cdd_jv_1;
    }
    ASSERT_EQ(CDD_C_SUCCESS, apply_allof_to_struct_fields(
                                 json_value_get_array(allof_v), NULL, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS, apply_allof_to_struct_fields(
                                 json_value_get_array(allof_ref), &sf, NULL));
    g_cdd_last_alloc_err = struct_fields_free(&sf);
    g_cdd_last_alloc_err = json_value_free(allof_ref);
    g_cdd_last_alloc_err = json_value_free(allof_v);

    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string("[{}]", &_cdd_jv_1);
      allof_v = _cdd_jv_1;
    }
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string(
          "[{\"$ref\": \"#/components/schemas/Foo\"}]", &_cdd_jv_1);
      allof_ref = _cdd_jv_1;
    }
    ASSERT_EQ(CDD_C_SUCCESS, apply_union_to_struct_fields_fallback(
                                 json_value_get_array(allof_v), NULL, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS, apply_union_to_struct_fields_fallback(
                                 json_value_get_array(allof_ref), &sf, NULL));
    g_cdd_last_alloc_err = struct_fields_free(&sf);
    g_cdd_last_alloc_err = json_value_free(allof_ref);
    g_cdd_last_alloc_err = json_value_free(allof_v);
  }

  /* 19. apply_union_to_struct_fields_ex branches */
  {
    JSON_Value *u_v = NULL;
    JSON_Value *u_ref = NULL;
    JSON_Value *sch_disc = NULL;
    JSON_Value *sch_disc_empty = NULL;
    JSON_Value *u_no_type = NULL;
    JSON_Value *arr_no_items = NULL;
    JSON_Value *arr_items_ref = NULL;
    JSON_Value *arr_items_obj = NULL;
    JSON_Value *arr_inline_obj = NULL;
    JSON_Value *u_obj = NULL;
    JSON_Value *root_val = NULL;
    struct StructFields sf;
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err =
          cdd_json_parse_string("[{\"type\": \"string\"}]", &_cdd_jv_1);
      u_v = _cdd_jv_1;
    }
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string(
          "[{\"$ref\": \"#/components/schemas/Foo\"}]", &_cdd_jv_1);
      u_ref = _cdd_jv_1;
    }
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string(
          "{\"discriminator\": {\"propertyName\": \"\"}}", &_cdd_jv_1);
      sch_disc = _cdd_jv_1;
    }
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err =
          cdd_json_parse_string("{\"discriminator\": {}}", &_cdd_jv_1);
      sch_disc_empty = _cdd_jv_1;
    }
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err =
          cdd_json_parse_string("[{\"description\": \"desc\"}]", &_cdd_jv_1);
      u_no_type = _cdd_jv_1;
    }
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err =
          cdd_json_parse_string("[{\"type\": \"array\"}]", &_cdd_jv_1);
      arr_no_items = _cdd_jv_1;
    }
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string(
          "[{\"type\": \"array\", \"items\": {\"$ref\": \"#/Foo\"}}]",
          &_cdd_jv_1);
      arr_items_ref = _cdd_jv_1;
    }
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string(
          "[{\"type\": \"array\", \"items\": {\"type\": \"object\"}}]",
          &_cdd_jv_1);
      arr_items_obj = _cdd_jv_1;
    }
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string(
          "[{\"type\": \"array\", \"items\": {\"type\": \"object\", "
          "\"properties\": {\"x\": {\"type\": \"integer\"}}}}]",
          &_cdd_jv_1);
      arr_inline_obj = _cdd_jv_1;
    }
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string(
          "[{\"type\": \"object\", \"properties\": {\"a\": {\"type\": "
          "\"string\"}}}]",
          &_cdd_jv_1);
      u_obj = _cdd_jv_1;
    }
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string(
          "{\"components\": {\"schemas\": {\"Foo\": {\"type\": \"string\"}}}}",
          &_cdd_jv_1);
      root_val = _cdd_jv_1;
    }

    ASSERT_EQ(CDD_C_SUCCESS,
              apply_union_to_struct_fields_ex(json_value_get_array(u_v), NULL,
                                              NULL, NULL, 0, NULL, 0));
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS,
              apply_union_to_struct_fields_ex(json_value_get_array(u_ref), &sf,
                                              NULL, NULL, 0, NULL, 0));
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS,
              apply_union_to_struct_fields_ex(json_value_get_array(u_ref), &sf,
                                              json_value_get_object(root_val),
                                              NULL, 0, NULL, 0));
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS, apply_union_to_struct_fields_ex(
                                 json_value_get_array(u_v), &sf, NULL, NULL, 0,
                                 json_value_get_object(sch_disc), 0));
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS, apply_union_to_struct_fields_ex(
                                 json_value_get_array(u_v), &sf, NULL, NULL, 0,
                                 json_value_get_object(sch_disc_empty), 0));
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS,
              apply_union_to_struct_fields_ex(json_value_get_array(u_no_type),
                                              &sf, NULL, NULL, 0, NULL, 0));
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS,
              apply_union_to_struct_fields_ex(json_value_get_array(u_obj), &sf,
                                              NULL, NULL, 0, NULL, 1));
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS,
              apply_union_to_struct_fields_ex(json_value_get_array(u_obj), &sf,
                                              json_value_get_object(root_val),
                                              NULL, 0, NULL, 1));
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS,
              apply_union_to_struct_fields_ex(json_value_get_array(u_obj), &sf,
                                              json_value_get_object(root_val),
                                              NULL, 0, NULL, 0));
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS, apply_union_to_struct_fields_ex(
                                 json_value_get_array(arr_no_items), &sf, NULL,
                                 NULL, 0, NULL, 1));
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS, apply_union_to_struct_fields_ex(
                                 json_value_get_array(arr_items_obj), &sf, NULL,
                                 NULL, 0, NULL, 1));
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS, apply_union_to_struct_fields_ex(
                                 json_value_get_array(arr_items_ref), &sf, NULL,
                                 NULL, 0, NULL, 1));
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS,
              apply_union_to_struct_fields_ex(
                  json_value_get_array(arr_inline_obj), &sf,
                  json_value_get_object(root_val), NULL, 0, NULL, 1));
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(CDD_C_SUCCESS,
              apply_union_to_struct_fields_ex(
                  json_value_get_array(arr_inline_obj), &sf,
                  json_value_get_object(root_val), NULL, 0, NULL, 0));
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    g_cdd_last_alloc_err = json_value_free(root_val);
    g_cdd_last_alloc_err = json_value_free(u_obj);
    g_cdd_last_alloc_err = json_value_free(arr_inline_obj);
    g_cdd_last_alloc_err = json_value_free(arr_items_obj);
    g_cdd_last_alloc_err = json_value_free(arr_items_ref);
    g_cdd_last_alloc_err = json_value_free(arr_no_items);
    g_cdd_last_alloc_err = json_value_free(u_no_type);
    g_cdd_last_alloc_err = json_value_free(sch_disc_empty);
    g_cdd_last_alloc_err = json_value_free(sch_disc);
    g_cdd_last_alloc_err = json_value_free(u_ref);
    g_cdd_last_alloc_err = json_value_free(u_v);
  }

  /* 20. default value and constraint writers */
  {
    JSON_Value *pobj_v = NULL;
    JSON_Object *pobj = NULL;
    struct StructField f;
    char *tun[1];
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_value_init_object(&_cdd_jv_1);
      pobj_v = _cdd_jv_1;
    }
    pobj = json_value_get_object(pobj_v);
    tun[0] = NULL;
    memset(&f, 0, sizeof(f));

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              c2s_write_default_value(pobj, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              c2s_write_numeric_constraints(pobj, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              c2s_write_string_constraints(pobj, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              c2s_write_array_constraints(pobj, NULL));

    ASSERT_EQ(CDD_C_SUCCESS, c2s_write_default_value(pobj, &f));
    ASSERT_EQ(CDD_C_SUCCESS, c2s_write_numeric_constraints(pobj, &f));
    ASSERT_EQ(CDD_C_SUCCESS, c2s_write_string_constraints(pobj, &f));
    ASSERT_EQ(CDD_C_SUCCESS, c2s_write_array_constraints(pobj, &f));

    CDD_STRCPY(f.type, sizeof(f.type), "boolean");
    CDD_STRCPY(f.default_val, sizeof(f.default_val), "invalid");
    ASSERT_EQ(CDD_C_SUCCESS, c2s_write_default_value(pobj, &f));

    CDD_STRCPY(f.type, sizeof(f.type), "integer");
    CDD_STRCPY(f.default_val, sizeof(f.default_val), "invalid");
    ASSERT_EQ(CDD_C_SUCCESS, c2s_write_default_value(pobj, &f));

    ASSERT_EQ(CDD_C_SUCCESS, c2s_write_type_union(pobj, "string", tun, 1));
    g_cdd_last_alloc_err = json_value_free(pobj_v);
  }

  /* 21. write_struct_to_json_schema invalid and primitive array ref */
  {
    JSON_Value *sch_v = NULL;
    struct StructFields sf;
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_value_init_object(&_cdd_jv_1);
      sch_v = _cdd_jv_1;
    }
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&sf));
    ASSERT_EQ(
        CDD_C_ERROR_INVALID_ARGUMENT,
        write_struct_to_json_schema(json_value_get_object(sch_v), NULL, &sf));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              write_struct_to_json_schema(json_value_get_object(sch_v), "Test",
                                          NULL));

    ASSERT_EQ(0, struct_fields_add(&sf, "arr_b", "array", "boolean", NULL, ""));
    ASSERT_EQ(0, struct_fields_add(&sf, "arr_n", "array", "number", NULL, ""));
    ASSERT_EQ(0, struct_fields_add(&sf, "arr_e", "array", "", NULL, ""));
    sf.fields[0].required = 1;
    sf.fields[1].required = 1;
    ASSERT_EQ(CDD_C_SUCCESS, write_struct_to_json_schema(
                                 json_value_get_object(sch_v), "Test", &sf));
    g_cdd_last_alloc_err = struct_fields_free(&sf);
    g_cdd_last_alloc_err = json_value_free(sch_v);
  }

  /* 22. c2s_parse_union_and_write invalid arguments and non-field line */
  {
    FILE *fp;
    JSON_Value *sch_v;
    fp = fopen("cdd_test_tmp_union.txt", "w");
    fputs("int a;\n}\n", fp);
    fclose(fp);
    fp = fopen("cdd_test_tmp_union.txt", "r");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              c2s_parse_union_and_write(fp, NULL, "U"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              c2s_parse_union_and_write(fp, (JSON_Object *)1, NULL));
    fclose(fp);

    fp = fopen("cdd_test_tmp_union.txt", "w");
    fputs("single_word\nint a;\n}\n", fp);
    fclose(fp);
    fp = fopen("cdd_test_tmp_union.txt", "r");
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_value_init_object(&_cdd_jv_1);
      sch_v = _cdd_jv_1;
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              c2s_parse_union_and_write(fp, json_value_get_object(sch_v), "U"));
    fclose(fp);
    g_cdd_last_alloc_err = json_value_free(sch_v);
    remove("cdd_test_tmp_union.txt");
  }

  /* 23. code2schema_main invalid args and header parsing */
  {
    FILE *fhdr;
    char *av1[2];
    char *av2[2];
    char *argv_full[2];

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, code2schema_main(2, NULL));
    av1[0] = NULL;
    av1[1] = cdd_test_mut_str("out.json");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, code2schema_main(2, av1));

    av2[0] = cdd_test_mut_str("in.h");
    av2[1] = NULL;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, code2schema_main(2, av2));

    fhdr = fopen("cdd_test_tmp_hdr.h", "w");
    fputs("/* comments */\n", fhdr);
    fputs("union NoBrace;\n", fhdr);
    fputs("union {\n  int a;\n};\n", fhdr);
    fputs("union ValidUnion {\n  int a;\n};\n", fhdr);
    fputs("struct NoBrace;\n", fhdr);
    fputs("struct {\n  int a;\n};\n", fhdr);
    fputs("struct StructWithEmptyLines {\n\n  int a;\n\n};\n", fhdr);
    fputs("struct StructWithNestedNoSemi {\n  struct {\n\n    int x;\n\n  } "
          "nested\n  int y;\n};\n",
          fhdr);
    fputs("struct StructWithNestedCompact {\n  struct{\n    int x;\n  } n2;\n  "
          "int req1;\n  int req2;\n};\n",
          fhdr);
    fputs("enum NoBrace;\n", fhdr);
    fputs("enum EnumWithTrailingComma {\n  VAL_A = 1,\n  ,\n  VAL_B,\n};\n",
          fhdr);
    fclose(fhdr);

    argv_full[0] = cdd_test_mut_str("cdd_test_tmp_hdr.h");
    argv_full[1] = cdd_test_mut_str("cdd_test_tmp_out.json");
    ASSERT_EQ(CDD_C_SUCCESS, code2schema_main(2, argv_full));

    remove("cdd_test_tmp_hdr.h");
    remove("cdd_test_tmp_out.json");
  }

  /* 27. name_hint fallback with schema_name NULL and object variant */
  {
    JSON_Value *val = NULL;
    JSON_Array *arr = NULL;
    JSON_Value *root_val = NULL;
    JSON_Object *root = NULL;
    struct StructFields dest;
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string(
          "[{\"properties\":{\"x\":{\"type\":\"string\"}}}]", &_cdd_jv_1);
      val = _cdd_jv_1;
    }
    arr = json_value_get_array(val);
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_value_init_object(&_cdd_jv_1);
      root_val = _cdd_jv_1;
    }
    root = json_value_get_object(root_val);
    ASSERT_EQ(CDD_C_SUCCESS, struct_fields_init(&dest));
    ASSERT_EQ(CDD_C_SUCCESS, apply_union_to_struct_fields_ex(arr, &dest, root,
                                                             NULL, 0, NULL, 1));
    g_cdd_last_alloc_err = struct_fields_free(&dest);
    g_cdd_last_alloc_err = json_value_free(root_val);
    g_cdd_last_alloc_err = json_value_free(val);
  }

  /* 29. unclosed nested struct in code2schema_main */
  {
    FILE *fhdr = fopen("cdd_test_tmp_unclosed.h", "w");
    char *av_unclosed[2];
    fputs("struct Unclosed {\n  struct {\n    int x;\n", fhdr);
    fclose(fhdr);
    av_unclosed[0] = cdd_test_mut_str("cdd_test_tmp_unclosed.h");
    av_unclosed[1] = cdd_test_mut_str("cdd_test_tmp_out.json");
    ASSERT_EQ(CDD_C_SUCCESS, code2schema_main(2, av_unclosed));
    remove("cdd_test_tmp_unclosed.h");
    remove("cdd_test_tmp_out.json");
  }

  /* 30. struct_fields_init failure inside nested struct */
  {
    FILE *fhdr = fopen("cdd_test_tmp_nested_fail.h", "w");
    char *av_nested[2];
    fputs("struct S {\n  struct {\n    int x;\n  } n;\n};\n", fhdr);
    fclose(fhdr);
    av_nested[0] = cdd_test_mut_str("cdd_test_tmp_nested_fail.h");
    av_nested[1] = cdd_test_mut_str("cdd_test_tmp_out.json");
    g_cdd_alloc_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, code2schema_main(2, av_nested));
    g_cdd_alloc_fail = 5;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, code2schema_main(2, av_nested));
    g_cdd_alloc_fail = 0;
    remove("cdd_test_tmp_nested_fail.h");
    remove("cdd_test_tmp_out.json");
  }

  /* 31. struct_fields_init failure on top-level struct in code2schema_main */
  {
    FILE *fhdr = fopen("cdd_test_tmp_struct_fail.h", "w");
    char *av[2];
    fputs("struct S {\n  int a;\n};\n", fhdr);
    fclose(fhdr);
    av[0] = cdd_test_mut_str("cdd_test_tmp_struct_fail.h");
    av[1] = cdd_test_mut_str("cdd_test_tmp_out.json");
    g_cdd_alloc_fail = 4;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, code2schema_main(2, av));
    g_cdd_alloc_fail = 0;
    remove("cdd_test_tmp_struct_fail.h");
    remove("cdd_test_tmp_out.json");
  }

  /* 32. enum in code2schema_main */
  {
    FILE *fhdr = fopen("cdd_test_tmp_enum_fail.h", "w");
    char *av[2];
    fputs("enum E {\n  A = 1,\n  B\n};\n", fhdr);
    fclose(fhdr);
    av[0] = cdd_test_mut_str("cdd_test_tmp_enum_fail.h");
    av[1] = cdd_test_mut_str("cdd_test_tmp_out.json");
    ASSERT_EQ(CDD_C_SUCCESS, code2schema_main(2, av));
    remove("cdd_test_tmp_enum_fail.h");
    remove("cdd_test_tmp_out.json");
  }

  /* 33. Trailing comments, anonymous blocks, unclosed blocks, and nested OOM */
  {
    FILE *fhdr = fopen("cdd_test_tmp_edges.h", "w");
    char *av[2];
    fputs("union;\nstruct;\nenum;\n"
          "union { struct { int x; } s; };\n"
          "struct { int x; };\n"
          "enum { A };\n"
          "enum E { 123, A = 1 };\n"
          "struct S {\n"
          "  ;\n"
          "  int a; /** @brief inline doc */\n"
          "  int b;\n"
          "  /** @brief next line doc */\n"
          "  struct { ; int y; } n;\n"
          "};\n",
          fhdr);
    fclose(fhdr);
    av[0] = cdd_test_mut_str("cdd_test_tmp_edges.h");
    av[1] = cdd_test_mut_str("cdd_test_tmp_out.json");
    ASSERT_EQ(CDD_C_SUCCESS, code2schema_main(2, av));

    /* OOM on parse_struct_member_line inside nested struct */
    fhdr = fopen("cdd_test_tmp_edges.h", "w");
    fputs("struct S { struct { int y; } n; };\n", fhdr);
    fclose(fhdr);
    g_cdd_strdup_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, code2schema_main(2, av));
    g_cdd_strdup_fail = 0;

    /* Unclosed struct at EOF with trailing whitespace */
    fhdr = fopen("cdd_test_tmp_edges.h", "w");
    fputs("struct S { int a;   ", fhdr);
    fclose(fhdr);
    ASSERT_EQ(CDD_C_SUCCESS, code2schema_main(2, av));

    /* Unclosed nested struct at EOF */
    fhdr = fopen("cdd_test_tmp_edges.h", "w");
    fputs("struct S { struct { int a;   ", fhdr);
    fclose(fhdr);
    ASSERT_EQ(CDD_C_SUCCESS, code2schema_main(2, av));

    /* Unclosed enum at EOF with trailing whitespace */
    fhdr = fopen("cdd_test_tmp_edges.h", "w");
    fputs("enum E { A,   ", fhdr);
    fclose(fhdr);
    ASSERT_EQ(CDD_C_SUCCESS, code2schema_main(2, av));

    /* Unclosed union at EOF with trailing whitespace */
    fhdr = fopen("cdd_test_tmp_edges.h", "w");
    fputs("union U { int a;   ", fhdr);
    fclose(fhdr);
    ASSERT_EQ(CDD_C_SUCCESS, code2schema_main(2, av));

    /* c2s_parse_union_and_write OOM on read_from_fh and tokenize */
    fhdr = fopen("cdd_test_tmp_edges.h", "w");
    fputs("int a;\n};\n", fhdr);
    fclose(fhdr);
    {
      JSON_Value *sv = NULL;
      JSON_Object *so = NULL;
      {
        JSON_Value *_cdd_jv_1 = NULL;
        g_cdd_last_alloc_err = cdd_json_value_init_object(&_cdd_jv_1);
        sv = _cdd_jv_1;
      }
      so = json_value_get_object(sv);
      fhdr = fopen("cdd_test_tmp_edges.h", "r");
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_MEMORY, c2s_parse_union_and_write(fhdr, so, "U"));
      g_cdd_alloc_fail = 0;
      fclose(fhdr);

      fhdr = fopen("cdd_test_tmp_edges.h", "r");
      g_cdd_alloc_fail = 2;
      ASSERT_EQ(CDD_C_ERROR_MEMORY, c2s_parse_union_and_write(fhdr, so, "U"));
      g_cdd_alloc_fail = 0;
      fclose(fhdr);
      g_cdd_last_alloc_err = json_value_free(sv);
    }

    remove("cdd_test_tmp_edges.h");
    remove("cdd_test_tmp_out.json");
  }

  /* 34. mapper, unions, and writer remaining error branches */
  {
    struct StructFields sf;
    JSON_Value *v_root = NULL;
    JSON_Object *o_root = NULL;
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_parse_string(
          "{\"MyObj\":{\"type\":\"object\",\"properties\":{"
          "\"x\":{\"type\":\"integer\"}}},"
          "\"MyEnum\":{\"type\":\"string\",\"enum\":[\"A\"]}}",
          &_cdd_jv_1);
      v_root = _cdd_jv_1;
    }
    o_root = json_value_get_object(v_root);

    /* anyOf OOM (lines 301-306 of code2schema_mapper.c) */
    {
      JSON_Value *v_any1 = NULL;
      JSON_Value *v_any2 = NULL;
      {
        JSON_Value *_cdd_jv_1 = NULL;
        g_cdd_last_alloc_err = cdd_json_parse_string(
            "{\"anyOf\":[{\"$ref\":\"#/components/schemas/MyObj\"}]}",
            &_cdd_jv_1);
        v_any1 = _cdd_jv_1;
      }
      {
        JSON_Value *_cdd_jv_1 = NULL;
        g_cdd_last_alloc_err = cdd_json_parse_string(
            "{\"anyOf\":[{\"type\":\"object\",\"properties\":{\"x\":{\"type\":"
            "\"integer\"}}}]}",
            &_cdd_jv_1);
        v_any2 = _cdd_jv_1;
      }
      g_cdd_last_alloc_err = struct_fields_init(&sf);
      g_cdd_alloc_fail = 1;
      ASSERT_NEQ(CDD_C_SUCCESS, c2s_json_object_to_struct_fields_internal(
                                    json_value_get_object(v_any1), &sf, o_root,
                                    "AnyFallback", 0));
      g_cdd_last_alloc_err = struct_fields_free(&sf);
      g_cdd_last_alloc_err = struct_fields_init(&sf);
      g_cdd_alloc_fail = 1;
      ASSERT_NEQ(CDD_C_SUCCESS, c2s_json_object_to_struct_fields_internal(
                                    json_value_get_object(v_any2), &sf, o_root,
                                    "AnyFallback", 0));
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = struct_fields_free(&sf);
      g_cdd_last_alloc_err = json_value_free(v_any1);
      g_cdd_last_alloc_err = json_value_free(v_any2);
    }

    /* direct $ref struct_fields_add OOM (lines 255-256 of code2schema_mapper.c)
     */
    {
      int j;
      JSON_Value *v_ref = NULL;
      {
        JSON_Value *_cdd_jv_1 = NULL;
        g_cdd_last_alloc_err = cdd_json_parse_string(
            "{\"type\":\"object\",\"properties\":{\"direct_ref\":{\"$ref\":\"#/"
            "components/schemas/MyEnum\"}}}",
            &_cdd_jv_1);
        v_ref = _cdd_jv_1;
      }
      g_cdd_last_alloc_err = struct_fields_init(&sf);
      for (j = 0; j < 8; ++j)
        g_cdd_last_alloc_err =
            struct_fields_add(&sf, "pad", "string", NULL, NULL, NULL);
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_MEMORY,
                c2s_json_object_to_struct_fields_internal(
                    json_value_get_object(v_ref), &sf, o_root, "RefOOM", 0));
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = struct_fields_free(&sf);
      g_cdd_last_alloc_err = json_value_free(v_ref);
    }

    /* union array variant items type union OOM (lines 305-307 of
     * code2schema_unions.c) */
    {
      int j;
      JSON_Value *v_uarr = NULL;
      {
        JSON_Value *_cdd_jv_1 = NULL;
        g_cdd_last_alloc_err =
            cdd_json_parse_string("{\"oneOf\":[{\"type\":\"array\",\"items\":{"
                                  "\"type\":[\"string\",\"null\"]}},"
                                  "{\"type\":\"integer\"}]}",
                                  &_cdd_jv_1);
        v_uarr = _cdd_jv_1;
      }
      for (j = 1; j < 10; ++j) {
        g_cdd_last_alloc_err = struct_fields_init(&sf);
        g_cdd_strdup_fail = j;
        g_cdd_last_alloc_err = c2s_json_object_to_struct_fields_internal(
            json_value_get_object(v_uarr), &sf, o_root, "UnionArrOOM", 1);
        g_cdd_strdup_fail = 0;
        g_cdd_last_alloc_err = struct_fields_free(&sf);
      }
      for (j = 1; j < 10; ++j) {
        g_cdd_last_alloc_err = struct_fields_init(&sf);
        g_cdd_alloc_fail = j;
        g_cdd_last_alloc_err = c2s_json_object_to_struct_fields_internal(
            json_value_get_object(v_uarr), &sf, o_root, "UnionArrOOM", 1);
        g_cdd_alloc_fail = 0;
        g_cdd_last_alloc_err = struct_fields_free(&sf);
      }
      g_cdd_last_alloc_err = json_value_free(v_uarr);
    }

    g_cdd_last_alloc_err = json_value_free(v_root);
  }

  /* 35. code2schema.c full branch and comment directive coverage */
  {
    FILE *fhdr = fopen("cdd_test_tmp_c2s_full.h", "w");
    char *av[2];
    int k;
    av[0] = cdd_test_mut_str("cdd_test_tmp_c2s_full.h");
    av[1] = cdd_test_mut_str("cdd_test_tmp_c2s_full.json");

    /* Long comment (>1024 chars) + rich struct/nested/enum comments */
    fprintf(fhdr, "/* ");
    for (k = 0; k < 1020; ++k)
      fputc('a', fhdr);
    fprintf(fhdr, " */ /* second */\n");
    fputs("union UBefore { int a; };\n"
          "/** @details Container details\n"
          " * @cdd(alias = \"cmd_alias\", rename_all = \"camelCase\") */\n"
          "struct "
          "VeryLongIdentifierNameThatExceedsSixtyThreeCharactersForTokenCopy123"
          "45 {\n"
          "  int x;   /** @brief trailing after spaces */\n"
          "  int y;/** @brief trailing immediate */\n"
          "  struct NotAnon *ptr;\n"
          "};\n",
          fhdr);
    fputs("struct RichStruct {\n"
          "  int f0; int f1; int f2; int f3; int f4; int f5; int f6; int f7;\n"
          "  /** @details Nested field details */\n"
          "  struct {\n"
          "    /** @details Inner field details */\n"
          "    int inner_val;\n"
          "    singleword_inner;\n"
          "  } nested_obj\n"
          "  /** @details Top field details */\n"
          "  int top_val;\n"
          "  int no_lead_val;\n"
          "  /** @details Ignored singleword cmt */\n"
          "  singleword_top;\n"
          "  struct {\n"
          "    int x;\n"
          "  };\n"
          "};\n",
          fhdr);
    fputs("/** @details Enum details\n"
          " * @cdd(alias = \"enum_alias\", rename_all = \"snake_case\") */\n"
          "enum RichEnum {\n"
          "  RichEnum,\n"
          "  RichEnum_,\n"
          "  RichEnum_VAL_ONE /* inline cmt */ = 1, /* trailing cmt */\n"
          "  /** @details Variant two details\n"
          "   * @cdd(rename = \"explicit_two\", other) */\n"
          "  RichEnum_VAL_TWO = 2,\n",
          fhdr);
    fputs("  /** @cdd(case = \"lowercase\", replace(\"_\", \"-\")) */\n"
          "  RichEnum_VAL_THREE,\n"
          "  /** @cdd(replace(\"_\", \"-\"), alias = \"four_alias\") */\n"
          "  RichEnum_VAL_FOUR,\n"
          "  /** @cdd(case = \"UPPERCASE\") */\n"
          "  OTHER_PREFIX_FIVE\n"
          "};\n"
          "struct UnclosedAtEof {\n"
          "  int trailing_eof",
          fhdr);
    fclose(fhdr);
    ASSERT_EQ(CDD_C_SUCCESS, code2schema_main(2, av));

    for (k = 1; k <= 60; ++k) {
      g_cdd_strdup_fail = k;
      g_cdd_last_alloc_err = code2schema_main(2, av);
      g_cdd_strdup_fail = 0;
    }
    for (k = 1; k <= 60; ++k) {
      g_cdd_alloc_fail = k;
      g_cdd_last_alloc_err = code2schema_main(2, av);
      g_cdd_alloc_fail = 0;
    }

    /* Enum with >1024 chars inline/trailing comments */
    fhdr = fopen("cdd_test_tmp_c2s_full.h", "w");
    fprintf(fhdr, "enum LongCmtEnum {\n  V1 /* ");
    for (k = 0; k < 1050; ++k)
      fputc('x', fhdr);
    fprintf(fhdr, " */ = 1, /* ");
    for (k = 0; k < 1050; ++k)
      fputc('y', fhdr);
    fprintf(fhdr, " */\n  V2,/** @brief no space after comma */\n};\n"
                  "enum UnclosedEnumCmt {\n  /* cmt */");
    fclose(fhdr);
    ASSERT_EQ(CDD_C_SUCCESS, code2schema_main(2, av));

    fhdr = fopen("cdd_test_tmp_c2s_full.h", "w");
    fputs("struct SimpleTopFieldCmt {\n"
          "  /** @details Field long help\n"
          "   * @cdd(alias = \"f_alias\") */\n"
          "  int x;\n"
          "};\n",
          fhdr);
    fclose(fhdr);
    for (k = 1; k <= 15; ++k) {
      g_cdd_strdup_fail = k;
      g_cdd_last_alloc_err = code2schema_main(2, av);
      g_cdd_strdup_fail = 0;
    }
    for (k = 1; k <= 15; ++k) {
      g_cdd_alloc_fail = k;
      g_cdd_last_alloc_err = code2schema_main(2, av);
      g_cdd_alloc_fail = 0;
    }

    remove("cdd_test_tmp_c2s_full.h");
    remove("cdd_test_tmp_c2s_full.json");
  }

  /* 36. code2schema_writer.c full branch coverage */
  {
    JSON_Value *root_v = NULL;
    JSON_Object *schemas_obj = NULL;
    struct StructFields sf;
    char *aliases[2];
    char *conflicts[2];
    char *requires_arr[2];
    {
      JSON_Value *_cdd_jv_1 = NULL;
      g_cdd_last_alloc_err = cdd_json_value_init_object(&_cdd_jv_1);
      root_v = _cdd_jv_1;
    }
    schemas_obj = json_value_get_object(root_v);

    /* Enum with rename == struct_name, rename != struct_name, replace, other,
     * NULL/UNKNOWN/skip members */
    g_cdd_last_alloc_err = struct_fields_init(&sf);
    sf.is_enum = 1;
    g_cdd_last_alloc_err = enum_members_init(&sf.enum_members);
    CDD_STRCPY(sf.serde_rename, sizeof(sf.serde_rename), "SameEnum");
    sf.serde_rename_all = CDD_SERDE_CASE_SNAKECASE;
    sf.enum_members.serde_rename_all = CDD_SERDE_CASE_NONE;
    CDD_STRCPY(sf.serde_replace_from, sizeof(sf.serde_replace_from), "_");
    CDD_STRCPY(sf.serde_replace_to, sizeof(sf.serde_replace_to), "-");
    g_cdd_last_alloc_err =
        enum_members_add_ex(&sf.enum_members, "UNKNOWN", NULL, 0);
    g_cdd_last_alloc_err =
        enum_members_add_ex(&sf.enum_members, "SKIP_ME", NULL, 1);
    g_cdd_last_alloc_err =
        enum_members_add_ex(&sf.enum_members, "VAL_A", "custom_a", 0);
    sf.enum_members.members[sf.enum_members.size] = NULL;
    sf.enum_members.size++;
    sf.enum_members.serde_other_idx = (int)(sf.enum_members.size - 1);
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_to_json_schema(schemas_obj, "SameEnum", &sf));
    sf.enum_members.serde_other_idx = 99;
    CDD_STRCPY(sf.serde_rename, sizeof(sf.serde_rename), "DiffEnum");
    CDD_STRCPY(sf.enum_members.serde_replace_from,
               sizeof(sf.enum_members.serde_replace_from), "A");
    CDD_STRCPY(sf.enum_members.serde_replace_to,
               sizeof(sf.enum_members.serde_replace_to), "B");
    free(sf.enum_members.serde_skip);
    sf.enum_members.serde_skip = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_to_json_schema(schemas_obj, "OrigEnum", &sf));
    sf.enum_members.size--;
    g_cdd_last_alloc_err = struct_fields_free(&sf);

    /* Object with all container and field serde/cli attributes */
    g_cdd_last_alloc_err = struct_fields_init(&sf);
    CDD_STRCPY(sf.serde_rename, sizeof(sf.serde_rename), "RenamedObj");
    sf.serde_rename_all = CDD_SERDE_CASE_CAMELCASE;
    sf.serde_rename_all_ser = CDD_SERDE_CASE_SNAKECASE;
    sf.serde_rename_all_de = CDD_SERDE_CASE_PASCALCASE;
    CDD_STRCPY(sf.serde_replace_from, sizeof(sf.serde_replace_from), "old");
    CDD_STRCPY(sf.serde_replace_to, sizeof(sf.serde_replace_to), "new");
    CDD_STRCPY(sf.serde_prefix, sizeof(sf.serde_prefix), "pre_");
    CDD_STRCPY(sf.serde_suffix, sizeof(sf.serde_suffix), "_suf");
    sf.serde_deny_unknown_fields = 1;
    sf.serde_default = 1;
    CDD_STRCPY(sf.serde_tag, sizeof(sf.serde_tag), "t");
    CDD_STRCPY(sf.serde_content, sizeof(sf.serde_content), "c");
    sf.serde_untagged = 1;
    sf.is_cli_command = 1;
    CDD_STRCPY(sf.cli_name, sizeof(sf.cli_name), "mycli");
    CDD_STRCPY(sf.cli_version, sizeof(sf.cli_version), "1.0");
    CDD_STRCPY(sf.cli_about, sizeof(sf.cli_about), "about");
    CDD_STRCPY(sf.cli_author, sizeof(sf.cli_author), "author");
    sf.cli_rename_all = CDD_SERDE_CASE_KEBABCASE;
    CDD_STRCPY(sf.cli_env_prefix, sizeof(sf.cli_env_prefix), "APP_");

    /* Field 0: skip_if null, aliases, conflicts, requires, skip=1 */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "f0", "string", NULL, NULL, "4");
    CDD_STRCPY(sf.fields[0].serde_rename, sizeof(sf.fields[0].serde_rename),
               "f0_ren");
    CDD_STRCPY(sf.fields[0].serde_rename_ser,
               sizeof(sf.fields[0].serde_rename_ser), "f0_ser");
    CDD_STRCPY(sf.fields[0].serde_rename_de,
               sizeof(sf.fields[0].serde_rename_de), "f0_de");
    sf.fields[0].serde_case = CDD_SERDE_CASE_UPPERCASE;
    CDD_STRCPY(sf.fields[0].serde_replace_from,
               sizeof(sf.fields[0].serde_replace_from), "a");
    CDD_STRCPY(sf.fields[0].serde_replace_to,
               sizeof(sf.fields[0].serde_replace_to), "b");
    aliases[0] = cdd_test_mut_str("al1");
    aliases[1] = NULL;
    sf.fields[0].serde_aliases = aliases;
    sf.fields[0].n_serde_aliases = 2;
    sf.fields[0].serde_skip = 1;
    sf.fields[0].serde_skip_if_kind = CDD_SERDE_SKIP_IF_NULL;
    sf.fields[0].serde_flatten = 1;
    sf.fields[0].serde_has_default = 1;
    CDD_STRCPY(sf.fields[0].serde_default_fn,
               sizeof(sf.fields[0].serde_default_fn), "def_fn");
    CDD_STRCPY(sf.fields[0].serde_with, sizeof(sf.fields[0].serde_with),
               "mod_w");
    CDD_STRCPY(sf.fields[0].serde_serialize_with,
               sizeof(sf.fields[0].serde_serialize_with), "ser_w");
    CDD_STRCPY(sf.fields[0].serde_deserialize_with,
               sizeof(sf.fields[0].serde_deserialize_with), "de_w");
    sf.fields[0].cli_short = 'f';
    CDD_STRCPY(sf.fields[0].cli_long, sizeof(sf.fields[0].cli_long), "flag0");
    sf.fields[0].cli_negatable = 1;
    sf.fields[0].cli_positional = 1;
    sf.fields[0].cli_index = 0;
    CDD_STRCPY(sf.fields[0].cli_env, sizeof(sf.fields[0].cli_env), "F0_ENV");
    CDD_STRCPY(sf.fields[0].cli_value_name, sizeof(sf.fields[0].cli_value_name),
               "VAL0");
    CDD_STRCPY(sf.fields[0].cli_help, sizeof(sf.fields[0].cli_help), "help0");
    sf.fields[0].cli_action = CDD_CLI_ACTION_COUNT;
    sf.fields[0].cli_value_delimiter = ',';
    sf.fields[0].cli_subcommand = 1;
    conflicts[0] = cdd_test_mut_str("other_f");
    conflicts[1] = NULL;
    sf.fields[0].cli_conflicts_with = conflicts;
    sf.fields[0].n_cli_conflicts_with = 2;
    requires_arr[0] = cdd_test_mut_str("req_f");
    requires_arr[1] = NULL;
    sf.fields[0].cli_requires = requires_arr;
    sf.fields[0].n_cli_requires = 2;
    sf.fields[0].required = 1;

    /* Field 1: skip_serializing=1, skip_deserializing=1, skip_if=empty */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "f1", "string", NULL, NULL, NULL);
    sf.fields[1].serde_skip_serializing = 1;
    sf.fields[1].serde_skip_deserializing = 1;
    sf.fields[1].serde_skip_if_kind = CDD_SERDE_SKIP_IF_EMPTY;
    sf.fields[1].n_serde_aliases = 1;
    sf.fields[1].serde_aliases = NULL;
    sf.fields[1].n_cli_conflicts_with = 1;
    sf.fields[1].cli_conflicts_with = NULL;
    sf.fields[1].n_cli_requires = 1;
    sf.fields[1].cli_requires = NULL;
    sf.fields[1].required = 1;

    /* Field 2: skip_if=zero */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "f2", "integer", NULL, NULL, NULL);
    sf.fields[2].serde_skip_if_kind = CDD_SERDE_SKIP_IF_ZERO;

    /* Field 3: skip_if=custom with fn name */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "f3", "integer", NULL, NULL, NULL);
    sf.fields[3].serde_skip_if_kind = CDD_SERDE_SKIP_IF_FUNC;
    CDD_STRCPY(sf.fields[3].serde_skip_if_fn,
               sizeof(sf.fields[3].serde_skip_if_fn), "my_pred");

    /* Field 4: skip_if=custom with empty fn name */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "f4", "integer", NULL, NULL, NULL);
    sf.fields[4].serde_skip_if_kind = CDD_SERDE_SKIP_IF_FUNC;
    sf.fields[4].has_min = 1;
    sf.fields[4].exclusive_min = 1;
    sf.fields[4].has_max = 1;
    sf.fields[4].exclusive_max = 1;

    /* Field 5: array of number, array of CustomRef, and empty field name */
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "f5", "array", "number", NULL, NULL);
    sf.fields[5].has_min_items = 1;
    sf.fields[5].has_max_items = 1;
    sf.fields[5].unique_items = 1;
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "f6", "array", "CustomRef", NULL, NULL);
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "f7", "string", NULL, "\"hello\"", NULL);
    sf.fields[7].name[0] = '\0';
    sf.fields[7].has_min_len = 1;
    sf.fields[7].has_max_len = 1;
    CDD_STRCPY(sf.fields[7].pattern, sizeof(sf.fields[7].pattern), "^[a-z]+$");
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "f8", "boolean", NULL, "invalid_bool", NULL);
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "f8b", "boolean", NULL, "true", NULL);
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "f9", "number", NULL, "3.14", NULL);
    sf.fields[sf.size - 1].has_min = 1;
    sf.fields[sf.size - 1].has_max = 1;
    g_cdd_last_alloc_err = struct_fields_add(
        &sf, "f10", "object", "#/components/schemas/DirectRef", NULL, NULL);
    g_cdd_last_alloc_err =
        struct_fields_add(&sf, "f11", "object", NULL, NULL, NULL);
    {
      JSON_Value *pv = NULL;
      struct StructField empty_f;
      {
        JSON_Value *_cdd_jv_1 = NULL;
        g_cdd_last_alloc_err = cdd_json_value_init_object(&_cdd_jv_1);
        pv = _cdd_jv_1;
      }
      memset(&empty_f, 0, sizeof(empty_f));
      g_cdd_last_alloc_err = c2s_write_array_constraints(NULL, &empty_f);
      g_cdd_last_alloc_err =
          c2s_write_array_constraints(json_value_get_object(pv), NULL);
      g_cdd_last_alloc_err =
          c2s_write_array_constraints(json_value_get_object(pv), &empty_f);
      CDD_STRCPY(empty_f.type, sizeof(empty_f.type), "string");
      g_cdd_last_alloc_err =
          c2s_write_array_constraints(json_value_get_object(pv), &empty_f);
      g_cdd_last_alloc_err = json_value_free(pv);
    }

    ASSERT_EQ(CDD_C_SUCCESS,
              write_struct_to_json_schema(schemas_obj, "RichObj", &sf));

    sf.fields[0].serde_aliases = NULL;
    sf.fields[0].n_serde_aliases = 0;
    sf.fields[0].cli_conflicts_with = NULL;
    sf.fields[0].n_cli_conflicts_with = 0;
    sf.fields[0].cli_requires = NULL;
    sf.fields[0].n_cli_requires = 0;
    sf.fields[1].n_serde_aliases = 0;
    sf.fields[1].n_cli_conflicts_with = 0;
    sf.fields[1].n_cli_requires = 0;
    g_cdd_last_alloc_err = struct_fields_free(&sf);
    g_cdd_last_alloc_err = json_value_free(root_v);
  }

  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CODE2SCHEMA_INTERNALS_REACH_H */
