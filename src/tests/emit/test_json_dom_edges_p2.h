/**
 * @file test_json_dom_edges_p2.h
 * @brief Exhaustive coverage tests for json_dom.c (part 2: OOM sweeps and
 * parser/serializer edge branches).
 *
 * @author Samuel Marks
 */

#ifndef TEST_JSON_DOM_EDGES_P2_H
#define TEST_JSON_DOM_EDGES_P2_H

/* clang-format off */
#include "emit/test_json_dom_edges_p1.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Exhaustive coverage test for json_dom.c OOM sweeps and
 * parser/serializer branches (part 2).
 *
 * @return Greatest test result.
 */
TEST test_json_dom_exhaustive_edges_p2(void) {
  JSON_Value *v = NULL;
  JSON_Value *v2 = NULL;
  JSON_Object *o = NULL;
  JSON_Array *a = NULL;
  char *s = NULL;
  const char *cs = NULL;
  size_t len = 0;
  int bval = 0;
  cdd_int128_t i128;
  cdd_uint128_t u128;

  /* 13. OOM sweep across parsing, serialization, deep copy, JSONPath, Patch */
  {
    int fi;
    ASSERT_EQ(JSONSuccess, json_set_allocation_functions(test_custom_malloc,
                                                         test_custom_free));
    for (fi = 0; fi < 45; ++fi) {
      JSON_Value *oom_v = NULL;
      JSON_Value *oom_v2 = NULL;
      char *oom_s = NULL;
      g_custom_alloc_cnt = 0;
      g_custom_fail_at = fi;
      if (cdd_json_parse_string(
              "{\"k1\":\"v1\",\"k2\":[1,2,3],\"k3\":{\"sub\":true},"
              "\"k4\":12345678901234567890}",
              &oom_v) == CDD_C_SUCCESS) {
        if (cdd_json_value_deep_copy(oom_v, &oom_v2) == CDD_C_SUCCESS) {
          g_cdd_last_alloc_err = cdd_json_value_free(oom_v2);
        }
        if (cdd_json_serialize_to_string_pretty(oom_v, &oom_s) ==
            CDD_C_SUCCESS) {
          g_cdd_last_alloc_err = cdd_json_free_serialized_string(oom_s);
        }
        if (cdd_json_serialize_to_string_canonical(oom_v, &oom_s) ==
            CDD_C_SUCCESS) {
          g_cdd_last_alloc_err = cdd_json_free_serialized_string(oom_s);
        }
        if (cdd_json_jsonpath_query(oom_v, "$..*", &oom_v2) == CDD_C_SUCCESS) {
          g_cdd_last_alloc_err = cdd_json_value_free(oom_v2);
        }
        g_cdd_last_alloc_err = cdd_json_value_free(oom_v);
      }
    }
    /* Targeted OOM and edge sweep for remaining branches */
    for (fi = 0; fi < 15; ++fi) {
      JSON_Value *tv = NULL;
      JSON_Value *tv2 = NULL;
      JSON_Object *to = NULL;
      JSON_Array *ta = NULL;
      char *ts = NULL;
      struct cdd_json_parse_options popts;
      memset(&popts, 0, sizeof(popts));
      popts.allow_comments = 1;
      g_custom_alloc_cnt = 0;
      g_custom_fail_at = fi;
      if (cdd_json_value_init_int64(1, &tv) == CDD_C_SUCCESS)
        g_cdd_last_alloc_err = cdd_json_value_free(tv);
      g_custom_alloc_cnt = 0;
      if (cdd_json_value_init_uint64(1u, &tv) == CDD_C_SUCCESS)
        g_cdd_last_alloc_err = cdd_json_value_free(tv);
      g_custom_alloc_cnt = 0;
      i128.low = 1u;
      i128.high = 5;
      if (cdd_json_value_init_int128(i128, &tv) == CDD_C_SUCCESS)
        g_cdd_last_alloc_err = cdd_json_value_free(tv);
      g_custom_alloc_cnt = 0;
      u128.low = 1u;
      u128.high = 5u;
      if (cdd_json_value_init_uint128(u128, &tv) == CDD_C_SUCCESS)
        g_cdd_last_alloc_err = cdd_json_value_free(tv);
      g_custom_alloc_cnt = 0;
      if (cdd_json_parse_string_with_options("//c\n{}", &popts, &tv) ==
          CDD_C_SUCCESS)
        g_cdd_last_alloc_err = cdd_json_value_free(tv);
      g_custom_alloc_cnt = 0;
      if (cdd_json_ndjson_parse_string("{\"a\":1}\n{\"b\":2}\n", &tv) ==
          CDD_C_SUCCESS) {
        if (cdd_json_ndjson_serialize_array(tv->array_val, &ts) ==
            CDD_C_SUCCESS)
          g_cdd_last_alloc_err = cdd_json_free_serialized_string(ts);
        g_cdd_last_alloc_err = cdd_json_value_free(tv);
      }

      /* Mutators with OOM at step fi */
      g_custom_fail_at = -1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_object(&tv));
      to = tv->object_val;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_array(&tv2));
      ta = tv2->array_val;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_array_append_int64(ta, 1));

      g_custom_alloc_cnt = 0;
      g_custom_fail_at = fi;
      g_cdd_last_alloc_err = cdd_json_object_set_string(to, "s", "v");
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_object_set_number(to, "n", 1.0);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_object_set_int64(to, "i", 1);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_object_set_uint64(to, "u", 1u);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_object_set_int128(to, "i128", i128);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_object_set_uint128(to, "u128", u128);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_object_set_boolean(to, "b", 1);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_object_set_null(to, "nil");
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_object_dotset_string(to, "d.s", "v");
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_object_dotset_number(to, "d.n", 1.0);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_object_dotset_boolean(to, "d.b", 1);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_object_dotset_null(to, "d.nil");

      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_array_append_int64(ta, 1);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_array_append_uint64(ta, 1u);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_array_append_int128(ta, i128);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_array_append_uint128(ta, u128);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_array_append_string(ta, "v");
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_array_append_number(ta, 1.0);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_array_append_boolean(ta, 1);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_array_append_null(ta);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_array_replace_string(ta, 0, "v");
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_array_replace_number(ta, 0, 1.0);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_array_replace_boolean(ta, 0, 1);
      g_custom_alloc_cnt = 0;
      g_cdd_last_alloc_err = cdd_json_array_replace_null(ta, 0);

      g_custom_fail_at = -1;
      g_cdd_last_alloc_err = cdd_json_value_free(tv2);
      g_cdd_last_alloc_err = cdd_json_value_free(tv);
    }

    /* OOM on merge_patch, apply_patch, pointer_set, jsonpath_get */
    {
      JSON_Value *base_doc = NULL;
      JSON_Value *mp_doc = NULL;
      JSON_Value *jp_doc = NULL;
      g_custom_fail_at = -1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_parse_string(
                    "{\"a\":{\"x\":1},\"arr\":[{\"k\":\"v\"},2],\"b\":2}",
                    &base_doc));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_parse_string("{\"a\":{\"y\":2},\"c\":3}", &mp_doc));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_parse_string(
                    "[{\"op\":\"add\",\"path\":\"/a/z\",\"value\":1},"
                    "{\"op\":\"replace\",\"path\":\"/a/x\",\"value\":9},"
                    "{\"op\":\"copy\",\"from\":\"/a/x\",\"path\":\"/b\"},"
                    "{\"op\":\"move\",\"from\":\"/b\",\"path\":\"/d\"}]",
                    &jp_doc));
      for (fi = 0; fi < 25; ++fi) {
        JSON_Value *out_doc = NULL;
        const JSON_Value *found = NULL;
        g_custom_alloc_cnt = 0;
        g_custom_fail_at = fi;
        if (cdd_json_merge_patch(base_doc, mp_doc, &out_doc) == CDD_C_SUCCESS)
          g_cdd_last_alloc_err = cdd_json_value_free(out_doc);
        g_custom_alloc_cnt = 0;
        if (cdd_json_apply_patch(base_doc, jp_doc, &out_doc) == CDD_C_SUCCESS)
          g_cdd_last_alloc_err = cdd_json_value_free(out_doc);
        g_custom_alloc_cnt = 0;
        g_cdd_last_alloc_err =
            cdd_json_jsonpath_get(base_doc, "$.arr[?(@.k == 'v')].k", &found);
        g_custom_alloc_cnt = 0;
        if (cdd_json_jsonpath_query(base_doc,
                                    "$.arr[?(match(@.k, '^v$'))]['k']",
                                    &out_doc) == CDD_C_SUCCESS)
          g_cdd_last_alloc_err = cdd_json_value_free(out_doc);
      }
      g_custom_fail_at = -1;
      g_cdd_last_alloc_err = cdd_json_value_free(jp_doc);
      g_cdd_last_alloc_err = cdd_json_value_free(mp_doc);
      g_cdd_last_alloc_err = cdd_json_value_free(base_doc);
    }

    g_custom_fail_at = -1;
    ASSERT_EQ(JSONSuccess, json_set_allocation_functions(NULL, NULL));

    /* Additional non-OOM branch coverage:
     * - json_free_serialized_string(NULL) and
     * cdd_json_free_serialized_string(NULL)
     * - json_object_has_value
     * - cdd_json_value_equals on Null, Boolean, Array, Object, raw_num_str, max
     * depth
     * - cdd_json_validate with Null schema
     * - NDJSON empty array, whitespace lines, single line without trailing \n
     * - JSON Pointer ~0 / ~1 escape buffer boundary
     * - I-Regexp dot (.), \b \f in jp_quoted, [\a-\z], [abc], ^ at non-zero
     * pos, * / + / ? match
     * - JSONPath filter existence (@.k), $.arr.*, $[*] on object
     * - JSON Patch replace existing object key, replace array elem,
     * remove/replace on primitive parent
     */
    ASSERT_EQ(CDD_C_SUCCESS, json_free_serialized_string(NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(NULL));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string(
                  "{\"a\":null,\"b\":true,\"arr\":[1,2],\"obj\":{\"x\":1},"
                  "\"big\":340282366920938463463374607431768211455}",
                  &v));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string(
                  "{\"a\":null,\"b\":true,\"arr\":[1,2],\"obj\":{\"x\":1},"
                  "\"big\":340282366920938463463374607431768211455}",
                  &v2));
    ASSERT_EQ(CDD_JSON_TRUE, json_value_equals(v, v2));
    o = v->object_val;
    ASSERT_EQ(CDD_JSON_TRUE, json_object_has_value(o, "a"));
    ASSERT_EQ(CDD_JSON_FALSE, json_object_has_value(o, "nope"));
    /* Validate with JSONNull schema */
    {
      JSON_Value *null_schema = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_null(&null_schema));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_validate(null_schema, v));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(null_schema));
    }
    /* Modify v2 to test unequal array count, unequal array elem, unequal object
     * count, missing key, unequal val */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_get_array(v2->object_val, "arr", &a));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_array_append_int64(a, 3));
    ASSERT_EQ(CDD_JSON_FALSE, json_value_equals(v, v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v2));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string(
                  "{\"a\":null,\"b\":true,\"arr\":[1,99],\"obj\":{\"x\":1},"
                  "\"big\":340282366920938463463374607431768211454}",
                  &v2));
    ASSERT_EQ(CDD_JSON_FALSE, json_value_equals(v, v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v2));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("{\"a\":null}", &v2));
    ASSERT_EQ(CDD_JSON_FALSE, json_value_equals(v, v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v2));

    /* Serialization buffer > 256 bytes growth */
    {
      char long_str[300];
      memset(long_str, 'A', sizeof(long_str) - 1);
      long_str[sizeof(long_str) - 1] = '\0';
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_object_set_string(v->object_val, "long", long_str));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_serialize_to_string(v, &s));
      ASSERT_EQ(CDD_C_SUCCESS, json_free_serialized_string(s));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_serialization_size(v, 0, &len));
      ASSERT(len > 256u);
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* NDJSON empty line, whitespace line, no trailing newline, empty array
     * serialize */
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_ndjson_parse_line("\r\n", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_ndjson_parse_string(
                                 "  \t \n{\"a\":1}\n   \n{\"b\":2}", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_array(&v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_ndjson_serialize_array(v->array_val, &s));
    ASSERT_STR_EQ("", s);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(s));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* Pointer escape ~ overflow & ~0 / ~1 unescape */
    {
      char ebuf[3];
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_pointer_escape("~", ebuf, 2));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_pointer_escape(NULL, ebuf, 3));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_pointer_escape("a", NULL, 3));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_pointer_escape("a", ebuf, 0));
    }

    /* I-Regexp dot (.), \b \f, [\a-\z], [abc], ^ at pos > 0, + / ? quantifiers,
     * filter existence (@.k), value(@.k), $.arr.*, $[*] in jsonpath_query */
    {
      JSON_Value *nl = NULL;
      const JSON_Value *fnd = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_parse_string(
                    "{\"arr\":[{\"k\":\"abc\\b\\f\",\"n\":1},{\"k\":\"xyz\"}],"
                    "\"mat\":[[1,2],[3,4]]}",
                    &v));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_query(v, "$.mat.*", &nl));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nl));
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_json_jsonpath_query(
              v,
              "$.arr[?(@.n && value(@.n) && @.k == 'abc\\b\\f' || "
              "search(@.k, '^xyz') || match(@.k, '.+[\\\\a-\\\\z][xyz]?'))]",
              &nl));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nl));
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                cdd_json_jsonpath_get(v, "$.arr[?(@.n == 999)]", &fnd));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
    }

    /* JSON Patch replace existing object key, replace array item, invalid
     * parent/index */
    {
      JSON_Value *pdoc = NULL;
      JSON_Value *pres = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_parse_string("{\"k\":1,\"arr\":[10,20]}", &v));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_parse_string(
                    "[{\"op\":\"replace\",\"path\":\"/k\",\"value\":2},"
                    "{\"op\":\"replace\",\"path\":\"/arr/0\",\"value\":99},"
                    "{\"op\":\"remove\",\"path\":\"/arr/1\"}]",
                    &pdoc));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_apply_patch(v, pdoc, &pres));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(pres));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(pdoc));

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_parse_string(
                    "[{\"op\":\"replace\",\"path\":\"/arr/bad\",\"value\":1}]",
                    &pdoc));
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_json_apply_patch(v, pdoc, &pres));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(pdoc));

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_json_parse_string(
              "[{\"op\":\"replace\",\"path\":\"/k/sub\",\"value\":1}]", &pdoc));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_apply_patch(v, pdoc, &pres));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(pdoc));

      /* Add at non-slash path, leading zero index, out-of-range index,
       * primitive parent */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_parse_string(
                    "[{\"op\":\"add\",\"path\":\"bad\",\"value\":1}]", &pdoc));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_apply_patch(v, pdoc, &pres));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(pdoc));

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_json_parse_string(
              "[{\"op\":\"add\",\"path\":\"/arr/01\",\"value\":1}]", &pdoc));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_apply_patch(v, pdoc, &pres));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(pdoc));

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_json_parse_string(
              "[{\"op\":\"add\",\"path\":\"/arr/99\",\"value\":1}]", &pdoc));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_apply_patch(v, pdoc, &pres));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(pdoc));

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_json_parse_string(
              "[{\"op\":\"add\",\"path\":\"/k/sub\",\"value\":1}]", &pdoc));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_apply_patch(v, pdoc, &pres));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(pdoc));

      /* Patch missing path, test missing target, apply_patch NULL out */
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_apply_patch(v, v, NULL));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_parse_string("[{\"op\":\"remove\"}]", &pdoc));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_apply_patch(v, pdoc, &pres));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(pdoc));

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_json_parse_string(
              "[{\"op\":\"test\",\"path\":\"/missing\",\"value\":1}]", &pdoc));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_apply_patch(v, pdoc, &pres));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(pdoc));

      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
    }

    /* 14. Remaining parser, equals, depth limit, UTF-16 surrogate & filter
     * edges */
    {
      JSON_Value *va = NULL;
      JSON_Value *vb = NULL;
      JSON_Value dummy_err;
      char *tok = NULL;
      char *ser_out = NULL;
      size_t sz_out = 0;
      char sbuf[16];
      memset(&dummy_err, 0, sizeof(dummy_err));
      dummy_err.type = JSONError;

      /* Serialize JSONError to trigger error path in cdd_json_ser_value, size,
       * buffer, file_pretty */
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_serialize_to_string(&dummy_err, &ser_out));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_serialization_size(&dummy_err, 0, &sz_out));
      ASSERT_EQ(
          CDD_C_ERROR_INVALID_ARGUMENT,
          cdd_json_serialize_to_buffer(&dummy_err, sbuf, sizeof(sbuf), 0));
      {
        const char *tmp_fn = "tmp_json_err_test.json";
        ASSERT_EQ(JSONFailure,
                  json_serialize_to_file_pretty(&dummy_err, tmp_fn));
        remove(tmp_fn);
      }

      /* cdd_json_pointer_unescape invalid arguments */
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_pointer_unescape("a", 1, NULL));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                cdd_json_pointer_unescape(NULL, 1, &tok));

      /* Unclosed string, missing colon in object, invalid separator in
       * object/array */
      ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("\"unclosed", &va));
      ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("{\"k\" 1}", &va));
      ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("{\"k\":1 2}", &va));
      ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("[1 2]", &va));

      /* Equals with different types, empty strings, unequal strings, missing
       * key in b, unequal child in b */
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int64(1, &va));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_string("", &vb));
      ASSERT_EQ(CDD_JSON_FALSE, json_value_equals(va, vb));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_string("", &va));
      ASSERT_EQ(CDD_JSON_TRUE, json_value_equals(va, vb));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(vb));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_string("diff", &vb));
      ASSERT_EQ(CDD_JSON_FALSE, json_value_equals(va, vb));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(vb));

      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("{\"k1\":1}", &va));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("{\"k2\":1}", &vb));
      ASSERT_EQ(CDD_JSON_FALSE, json_value_equals(va, vb));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(vb));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("{\"k1\":2}", &vb));
      ASSERT_EQ(CDD_JSON_FALSE, json_value_equals(va, vb));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(vb));

      /* Surrogate pair comparison in canonical JCS (two different 4-byte UTF-8
       * keys) */
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_object(&va));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_object_set_int64(
                                   va->object_val, "\xF0\x9F\x98\x81", 1));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_object_set_int64(
                                   va->object_val, "\xF0\x9F\x98\x80", 2));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_object_set_int64(va->object_val, "z", 3));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_object_set_int64(va->object_val, "za", 4));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_serialize_to_string_canonical(va, &ser_out));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(ser_out));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));

      /* Large > 512 byte single string to trigger while (ncap < b->len + n + 1)
       * ncap *= 2 */
      {
        char big_s[600];
        memset(big_s, 'B', sizeof(big_s) - 1);
        big_s[sizeof(big_s) - 1] = '\0';
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_string(big_s, &va));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_serialize_to_string(va, &ser_out));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(ser_out));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));
      }

      /* Deep nesting > CDD_JSON_MAX_DEPTH (512) for equals, deep_copy, and
       * serialize */
      {
        int di;
        JSON_Value *root_a = NULL;
        JSON_Value *cur_a = NULL;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_array(&root_a));
        cur_a = root_a;
        for (di = 0; di < 2052; ++di) {
          JSON_Value *next_a = NULL;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_array(&next_a));
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_array_append_value(cur_a->array_val, next_a));
          cur_a = next_a;
        }
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_array_append_int64(cur_a->array_val, 1));
        ASSERT_EQ(CDD_C_ERROR_PARSE,
                  cdd_json_serialize_to_string(root_a, &ser_out));
        ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_value_deep_copy(root_a, &vb));
        {
          JSON_Value *root_b = NULL;
          JSON_Value *cur_b = NULL;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_array(&root_b));
          cur_b = root_b;
          for (di = 0; di < 2052; ++di) {
            JSON_Value *next_b = NULL;
            ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_array(&next_b));
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_json_array_append_value(cur_b->array_val, next_b));
            cur_b = next_b;
          }
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_array_append_int64(cur_b->array_val, 1));
          ASSERT_EQ(CDD_JSON_FALSE, json_value_equals(root_a, root_b));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(root_b));
        }
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(root_a));
      }

      /* Filter and I-Regexp remaining branches:
       * - \r, \t, and literal escape in cdd_json_iregexp_atom
       * - trailing backslash inside character class `[a\]`
       * - filter index on non-array `@.k[0]`
       * - match/search with unsupported path `match(@.fn(), 'a')` and unclosed
       * string `match(@.k, 'a)`
       * - `$` root path returning NULL (`$.missing`) or null value (`$.nil`),
       * and invalid `$` path (`$.`)
       * - `||` in existence check `@.k || @.n`
       * - compound filter error on RHS `@.k == 'a' && bad`
       */
      {
        const JSON_Value *fnd = NULL;
        JSON_Value *nl = NULL;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_json_parse_string(
                "{\"arr\":[{\"k\":\"\\r\\t-\",\"n\":1}],\"nil\":null}", &va));
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_json_jsonpath_query(
                va,
                "$.arr[?(match(@.k, '^\\\\r\\\\t\\\\-$') || @.k[0] == 1 || "
                "@.k || @.n == $.nil || @.n == $.missing)]",
                &nl));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nl));

        ASSERT_EQ(
            CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_jsonpath_get(va, "$.arr[?(match(@.k, '[a\\\\'))]", &fnd));
        ASSERT_EQ(
            CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_jsonpath_get(va, "$.arr[?(match(@[bad], 'a'))]", &fnd));
        ASSERT_EQ(
            CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_jsonpath_get(va, "$.arr[?(length(@[bad]) == 1)]", &fnd));
        ASSERT_EQ(
            CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_jsonpath_get(va, "$.arr[?(match(@.k, 'unclosed))]", &fnd));
        ASSERT_EQ(CDD_C_ERROR_NOT_SUPPORTED,
                  cdd_json_jsonpath_get(va, "$.arr[?(@.n == $.)]", &fnd));
        ASSERT_EQ(CDD_C_ERROR_NOT_SUPPORTED,
                  cdd_json_jsonpath_get(va, "$.arr[?(@.n == 1 && bad)]", &fnd));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_json_jsonpath_query(va, "$.arr[bad]", &nl));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));
      }

      /* 15. Final branch sweep:
       * - cdd_json_value_get_string_len on non-string
       * - cdd_json_value_init_int128 with high==-1, low < 2^63 (-(2^63 + 5))
       * - json_value_get_string on non-string
       * - cdd_json_object_set_value(obj, NULL, v)
       * - cdd_json_value_equals(a, NULL, &bval)
       * - cdd_json_value_equals on object where nested value is > MAX_DEPTH
       * - surrogate escapes with invalid 2nd backslash/u/hex or low < 0xDC00 or
       * low > 0xDFFF
       * - exponent with >5 digits (1e000001) and uppercase 'E' (1E+2, 1E)
       * - partial BOM (\xEF\x00, \xEF\xBB\x00) in parse_string_ex &
       * parse_string_with_options
       * - comment edge cases: escaped char at end of string, single `/` at end
       * or followed by non-comment
       * - parse_file OOM and serialize_to_fp write error (read-only FILE*)
       * - canonical number with int64 > 2^53 or < -2^53, truncated UTF-8 in JCS
       * keys
       * - canonical object sort OOM, ndjson_serialize_array OOM on 2nd element
       * - I-Regexp: empty `[]`, `\n` / `\r` against `.`, `\d` on `/` and `:`,
       * `\w` / `\W` on `@`, `[`, `` ` ``, `{`, `/`, `:`, `$a`
       * - Filter: tab whitespace `\t`, identifier with `A-Z`, `0-9`, `_`, `-`,
       * double-quoted `["k"]`, `$["k"]`, `$[0]`, `length(@.k) == "s"` (freeing
       * rhs_str_owned), `match(@.n, 'a')` on non-string/missing field,
       * `search(@.k, 'z')` non-matching
       * - JSONPath: `$..*` on empty array, `$..k` inside array, `$[:1]`,
       * `$[::2]`, `$[1:1]` in jsonpath_get, `$.a` on non-object in
       * jsonpath_query, `[?(@.a)]` on non-array in jsonpath_query, union
       * `["k"]` on non-object or missing key, union `[0]` / `[0:1]` on
       * non-array, union `[1, 2]` with comma
       * - Merge patch on non-object target, OOM during merge_patch set, OOM
       * during patch_resolve_parent strndup, pointer_remove OOM
       */
      {
        const JSON_Value *fnd = NULL;
        JSON_Value *nl = NULL;
        struct cdd_json_parse_error perr;
        struct cdd_json_parse_options popts;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int64(1, &va));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_json_value_get_string_len(va, &sz_out));
        ASSERT_EQ(NULL, json_value_get_string(va));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_equals(va, NULL, &bval));
        ASSERT_EQ(0, bval);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_object(&vb));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_json_object_set_value(vb->object_val, NULL, va));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(vb));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));

        /* int128 with high == -1 and bit 63 of low == 0 */
        i128.low = 5u;
        i128.high = -1;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int128(i128, &va));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));

        /* Surrogate pair failure branches */
        ASSERT_EQ(CDD_C_ERROR_PARSE,
                  cdd_json_parse_string("\"\\uD800x\"", &va));
        ASSERT_EQ(CDD_C_ERROR_PARSE,
                  cdd_json_parse_string("\"\\uD800\\x\"", &va));
        ASSERT_EQ(CDD_C_ERROR_PARSE,
                  cdd_json_parse_string("\"\\uD800\\uZZZZ\"", &va));
        ASSERT_EQ(CDD_C_ERROR_PARSE,
                  cdd_json_parse_string("\"\\uD800\\uE000\"", &va));

        /* Exponent branches: uppercase E, E without digits, >5 exponent digits
         */
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("1E2", &va));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));
        ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("1E", &va));
        ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("1e/", &va));
        ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("1e:", &va));
        ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("1./", &va));
        ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("1.:", &va));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("1e000001", &va));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));

        /* Partial BOM & comment edge cases */
        ASSERT_EQ(CDD_C_ERROR_PARSE,
                  cdd_json_parse_string_ex("\xEF\x01", &va, &perr));
        ASSERT_EQ(CDD_C_ERROR_PARSE,
                  cdd_json_parse_string_ex("\xEF\xBB\x01", &va, &perr));
        memset(&popts, 0, sizeof(popts));
        popts.allow_comments = 1;
        ASSERT_EQ(CDD_C_ERROR_PARSE,
                  cdd_json_parse_string_with_options("\xEF\x01", &popts, &va));
        ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string_with_options(
                                         "\xEF\xBB\x01", &popts, &va));
        ASSERT_EQ(CDD_C_ERROR_PARSE,
                  cdd_json_parse_string_with_options("\"\\", &popts, &va));
        ASSERT_EQ(CDD_C_ERROR_PARSE,
                  cdd_json_parse_string_with_options("/", &popts, &va));
        ASSERT_EQ(CDD_C_ERROR_PARSE,
                  cdd_json_parse_string_with_options("/x", &popts, &va));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_parse_string_with_options("{}//eof", &popts, &va));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));

        /* parse_file OOM and serialize_to_fp write failure (read-only stream)
         */
        {
          const char *tmp_fn = "tmp_json_file_oom.json";
          FILE *rfp = NULL;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("{\"a\":1}", &va));
          ASSERT_EQ(JSONSuccess, json_serialize_to_file_pretty(va, tmp_fn));
          ASSERT_EQ(JSONSuccess, json_set_allocation_functions(
                                     test_custom_malloc, test_custom_free));
          g_custom_alloc_cnt = 0;
          g_custom_fail_at = 0;
          ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_json_parse_file(tmp_fn, &vb));
          g_custom_fail_at = -1;
          ASSERT_EQ(JSONSuccess, json_set_allocation_functions(NULL, NULL));
#if defined(_MSC_VER)
          fopen_s(&rfp, tmp_fn, "rb");
#else
          rfp = fopen(tmp_fn, "rb");
#endif
          if (rfp) {
            /* Writing to a "rb" stream fails fwrite/fflush or triggers error */
            g_cdd_last_alloc_err = cdd_json_serialize_to_fp(va, rfp, 0);
            fclose(rfp);
          }
          remove(tmp_fn);
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));
        }

        /* Canonical JCS: int64 outside +/-2^53, negative exponent with leading
         * 0, truncated UTF-8 in key, OOM in order alloc */
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_object(&va));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_object_set_int64(va->object_val, "big_pos",
                                            (((int64_t)1) << 55)));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_object_set_int64(va->object_val, "big_neg",
                                            -(((int64_t)1) << 55)));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_object_set_number(va->object_val, "\xC3", 1e-9));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_object_set_number(va->object_val,
                                                            "\xE2\x82", 1e100));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_object_set_number(
                                     va->object_val, "\xF0\x9F\x98", 1.5));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_serialize_to_string_canonical(va, &ser_out));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(ser_out));
        ASSERT_EQ(JSONSuccess, json_set_allocation_functions(test_custom_malloc,
                                                             test_custom_free));
        g_custom_alloc_cnt = 0;
        g_custom_fail_at = 0;
        ASSERT_EQ(CDD_C_ERROR_MEMORY,
                  cdd_json_serialize_to_string_canonical(va, &ser_out));
        g_custom_fail_at = -1;
        ASSERT_EQ(JSONSuccess, json_set_allocation_functions(NULL, NULL));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));

        /* I-Regexp & Filter comprehensive character & operator coverage */
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_parse_string(
                      "{\"arr\":["
                      "{\"K_1-a\":\"a0_/"
                      ":@[`{\\n\\r\",\"n\":5,\"b\":true,\"nil\":null},"
                      "{\"K_1-a\":\"B\",\"n\":10,\"b\":false,\"nil\":1}"
                      "],\"obj\":{\"x\":1},\"empty_a\":[]}",
                      &va));
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_json_jsonpath_query(
                va,
                "$.arr[?(\t@['K_1-a'] != 'z' && @[\"K_1-a\"] == "
                "$.arr[0]['K_1-a'] "
                "|| length(@.K_1-a) > 0 || length(@.K_1-a) == 'str' "
                "|| match(@.n, 'a') || search(@['K_1-a'], 'nomatch') "
                "|| match(@['K_1-a'], '[]a-z].*\\\\d.*\\\\w.*\\\\W.*') "
                "|| search(@['K_1-a'], 'a$') || (@.b) || (@.b && @.n == 5))]",
                &nl));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nl));

        /* JSONPath remaining branches in get and query */
        ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                  cdd_json_jsonpath_get(va, "$.empty_a..*", &fnd));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_get(va, "$..x", &fnd));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_get(va, "$.arr[:1]", &fnd));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_get(va, "$.arr[::2]", &fnd));
        ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
                  cdd_json_jsonpath_get(va, "$.arr[1:1]", &fnd));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_json_jsonpath_get(va, "$.arr[0:/]", &fnd));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_json_jsonpath_get(va, "$.arr[0:a]", &fnd));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_json_jsonpath_get(va, "$.arr[0:1:/]", &fnd));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_json_jsonpath_get(va, "$.arr[0:1:a]", &fnd));

        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_jsonpath_query(
                      va, "$.arr[0, 1, 99, -99]['K_1-a', \"missing\"]", &nl));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nl));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_jsonpath_query(va, "$.obj.missing", &nl));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nl));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_jsonpath_query(va, "$.obj[?(@.x == 1)]", &nl));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nl));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_jsonpath_query(va, "$.obj[0, 0:1]", &nl));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nl));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_jsonpath_query(va, "$.arr['k']", &nl));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nl));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_json_jsonpath_query(va, "$.arr[0:/]", &nl));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_json_jsonpath_query(va, "$.arr[0:a]", &nl));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_json_jsonpath_query(va, "$.arr[0:1:/]", &nl));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_json_jsonpath_query(va, "$.arr[0:1:a]", &nl));

        /* Merge patch with non-object target */
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int64(5, &vb));
        {
          JSON_Value *mp_out = NULL;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_merge_patch(vb, va, &mp_out));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(mp_out));
        }
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(vb));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));

        /* 16. Precision branch hits for remaining conditions */
        /* Deep object > CDD_JSON_MAX_DEPTH in equals */
        {
          int di;
          JSON_Value *ro_a = NULL, *co_a = NULL;
          JSON_Value *ro_b = NULL, *co_b = NULL;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_object(&ro_a));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_object(&ro_b));
          co_a = ro_a;
          co_b = ro_b;
          for (di = 0; di < 2052; ++di) {
            JSON_Value *na = NULL, *nb = NULL;
            ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_object(&na));
            ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_object(&nb));
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_json_object_set_value(co_a->object_val, "k", na));
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_json_object_set_value(co_b->object_val, "k", nb));
            co_a = na;
            co_b = nb;
          }
          ASSERT_EQ(CDD_JSON_FALSE, json_value_equals(ro_a, ro_b));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(ro_a));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(ro_b));
        }

        /* Hex escapes below '0' (\u000/), between '9' and 'A' (\u000:), between
         * 'F' and 'a' (\u000G), and trailing comma in object with
         * allow_trailing_commas=1 */
        ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("\"\\u000/\"", &va));
        ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("\"\\u000:\"", &va));
        ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("\"\\u000G\"", &va));
        popts.allow_comments = 0;
        popts.allow_trailing_commas = 1;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string_with_options(
                                     "{\"a\":1,}", &popts, &va));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));

        /* 128-bit exact boundary: u128 == u128_max_div10 with digit == 4 (<5)
         * vs digit == 6 (>5), and negative 128-bit with u128.high == 2^63 and
         * u128.low == 1 */
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_parse_string(
                      "340282366920938463463374607431768211454", &va));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_parse_string(
                      "340282366920938463463374607431768211454", &vb));
        /* Compare number with raw_num_str vs number without raw_num_str */
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(vb));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_number(1.0, &vb));
        ASSERT_EQ(CDD_JSON_FALSE, json_value_equals(va, vb));
        ASSERT_EQ(CDD_JSON_FALSE, json_value_equals(vb, va));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(vb));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_parse_string(
                      "-170141183460469231731687303715884105729", &va));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));

        /* NDJSON OOM on 2nd element in cdd_json_ndjson_serialize_array */
        {
          char long_s[300];
          memset(long_s, 'X', sizeof(long_s) - 1);
          long_s[sizeof(long_s) - 1] = '\0';
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_array(&va));
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_array_append_int64(va->array_val, 1));
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_array_append_string(va->array_val, long_s));
          ASSERT_EQ(JSONSuccess, json_set_allocation_functions(
                                     test_custom_malloc, test_custom_free));
          g_custom_alloc_cnt = 0;
          g_custom_fail_at = 1;
          ASSERT_EQ(CDD_C_ERROR_MEMORY,
                    cdd_json_ndjson_serialize_array(va->array_val, &ser_out));
          g_custom_fail_at = -1;
          ASSERT_EQ(JSONSuccess, json_set_allocation_functions(NULL, NULL));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));
        }

        /* Filter & JSONPath edge cases:
         * - `@./` (char < '0' in property name)
         * - `@[0` with char < '0' (`@[/]`)
         * - `match(@.k, 'a'x)` (missing `)` after quoted pattern)
         * - `@a` (starts with `@` but not `.` or `[`)
         * - `$a` on RHS (starts with `$` but not `.` or `[`)
         * - `$[0]` on RHS
         * - `$..*` on primitive root in jsonpath_get
         * - `$.a:` in jsonpath_get (has_start=0 and not `:`)
         * - `[?(...)]extra` in jsonpath_query
         * - union `[:, 0:1]` in jsonpath_query
         * - OOM in jsonpath_query init_array, key alloc, filter quote alloc,
         * union quote alloc
         * - OOM in pointer_remove
         */
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_parse_string(
                      "{\"arr\":[{\"k\":\" "
                      "\\t\\n\\raZ09_/:@[`{\",\"n\":1}],\"prim\":1}",
                      &va));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_jsonpath_query(
                      va,
                      "$.arr[?(match(@.k, '^\\\\s+\\\\w+\\\\W+$') || "
                      "@.k == $[0] || @.n == 1)]",
                      &nl));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nl));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_json_jsonpath_query(va, "$.arr[:1, 0:1:1]", &nl));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nl));

        ASSERT_EQ(CDD_C_ERROR_NOT_SUPPORTED,
                  cdd_json_jsonpath_get(va, "$.arr[?(@. == 1)]", &fnd));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_json_jsonpath_get(va, "$.arr[?(@[/] == 1)]", &fnd));
        ASSERT_EQ(
            CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_jsonpath_get(va, "$.arr[?(match(@.k, 'a'x))]", &fnd));
        ASSERT_EQ(CDD_C_ERROR_NOT_SUPPORTED,
                  cdd_json_jsonpath_get(va, "$.arr[?(@a == 1)]", &fnd));
        ASSERT_EQ(CDD_C_ERROR_NOT_SUPPORTED,
                  cdd_json_jsonpath_get(va, "$.arr[?(@.n == $a)]", &fnd));
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cdd_json_jsonpath_get(va, "$.arr[0x]", &fnd));
        ASSERT_EQ(CDD_C_ERROR_NOT_SUPPORTED,
                  cdd_json_jsonpath_query(va, "$.arr[?(@.n == 1)extra]", &nl));

        /* OOM in jsonpath_query and pointer_remove */
        {
          int qi;
          ASSERT_EQ(JSONSuccess, json_set_allocation_functions(
                                     test_custom_malloc, test_custom_free));
          for (qi = 0; qi < 12; ++qi) {
            g_custom_alloc_cnt = 0;
            g_custom_fail_at = qi;
            if (cdd_json_jsonpath_query(va, "$.arr[?(@['k'] == 'a')].k", &nl) ==
                CDD_C_SUCCESS)
              g_cdd_last_alloc_err = cdd_json_value_free(nl);
            g_custom_alloc_cnt = 0;
            if (cdd_json_jsonpath_query(va, "$.arr['k']", &nl) == CDD_C_SUCCESS)
              g_cdd_last_alloc_err = cdd_json_value_free(nl);
            g_custom_alloc_cnt = 0;
            g_cdd_last_alloc_err = cdd_json_pointer_remove(va, "/arr/0/k");
          }
          g_custom_fail_at = -1;
          ASSERT_EQ(JSONSuccess, json_set_allocation_functions(NULL, NULL));
        }
        ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));

        /* 17. Final 40 untaken branch completions */
        {
          JSON_Value *n1 = NULL;
          JSON_Value *n2 = NULL;
          /* 1) json_value_get_string(NULL) */
          ASSERT_EQ(NULL, json_value_get_string(NULL));
          /* 2) dotget_value where intermediate key is missing */
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_object(&va));
          ASSERT_EQ(
              CDD_C_ERROR_NOT_FOUND,
              cdd_json_object_dotget_value(va->object_val, "missing.sub", &vb));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));
          /* 3) json_array_get_boolean(NULL, 0) */
          ASSERT_EQ(CDD_JSON_ERR_BOOL, json_array_get_boolean(NULL, 0));
          /* 4) memcmp != 0 on equal-length strings in cdd_json_value_equals */
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_string("abc", &n1));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_string("abd", &n2));
          ASSERT_EQ(CDD_JSON_FALSE, json_value_equals(n1, n2));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(n1));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(n2));
          /* 5) hex escape > 'f' (\u000g) */
          ASSERT_EQ(CDD_C_ERROR_PARSE,
                    cdd_json_parse_string("\"\\u000g\"", &n1));
          /* 6) 128-bit positive with u128 == u128_max_div10 and digit == 5, and
           * negative with high > max_neg_hi */
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_parse_string(
                        "340282366920938463463374607431768211455", &n1));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(n1));
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_parse_string(
                        "-200000000000000000000000000000000000000", &n1));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(n1));
          /* 7) exponent followed by char < '0' (1e2,) and >5 digits (1e100000)
           */
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_parse_string("[1e2, 1e100000]", &n1));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(n1));
          /* 8) block comment containing '*' not followed by '/' */
          popts.allow_comments = 1;
          popts.allow_trailing_commas = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string_with_options(
                                       "/* a * b */{}", &popts, &n1));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(n1));
          /* 9) canonical number with e* where exponent is 2 digits vs 3 digits,
           * and e followed by neither + nor - */
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_number(1e-12, &n1));
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_serialize_to_string_canonical(n1, &ser_out));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(ser_out));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(n1));
          /* 10) NDJSON OOM on first element */
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("[1]", &n1));
          ASSERT_EQ(JSONSuccess, json_set_allocation_functions(
                                     test_custom_malloc, test_custom_free));
          g_custom_alloc_cnt = 0;
          g_custom_fail_at = 0;
          ASSERT_EQ(CDD_C_ERROR_MEMORY,
                    cdd_json_ndjson_serialize_array(n1->array_val, &ser_out));
          g_custom_fail_at = -1;
          ASSERT_EQ(JSONSuccess, json_set_allocation_functions(NULL, NULL));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(n1));

          /* 11) I-Regexp & Filter remaining branches:
           * - `$` not at end of pattern (`$a`)
           * - `match(@.k, "pat")` with double quotes
           * - `search(@.missing, 'a')` where fval == NULL
           * - `value(@.k)` followed by `]` (`[?value(@.k)]`)
           * - RHS string with double quotes `@.k == "v"`
           * - RHS comparison where fval is wrong type (`@.n == 'str'`, `@.k ==
           * 5`, `@.n == true`)
           * - Slice in union `[0:1:, 0::]` and `[-1:1]` in jsonpath_get
           * - pointer_set with parent != NULL
           * - apply_patch where op_val has op but no path (`[{"op":"add"}]`
           * already tested, test `[{"path":"/a"}]`)
           */
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_json_parse_string(
                  "{\"arr\":[{\"k\":\"v\",\"n\":1}],\"obj\":{\"a\":1}}", &va));
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_json_jsonpath_query(
                  va,
                  "$.arr[?(match(@.k, \"^v$\") || search(@.missing, 'a') || "
                  "match(@.k, '$a') || @.k == \"v\" || @.n == 's' || "
                  "@.k == 1 || @.n == true)]",
                  &nl));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nl));
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_jsonpath_query(va, "$.arr[?value(@.k)]", &nl));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nl));
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_jsonpath_query(
                        va, "$.arr[0:1:, 0::, :1:1, :-1:1, :1]", &nl));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nl));
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_jsonpath_get(va, "$.arr[-1:1]", &fnd));
          ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                    cdd_json_jsonpath_get(va, "$.arr[:x]", &fnd));
          ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                    cdd_json_jsonpath_query(va, "$.arr[0:1, bad]", &nl));

          /* OOM on quoted key inside filter `@['k']` and OOM on
           * nodelist_append_sticky and merge_patch */
          ASSERT_EQ(JSONSuccess, json_set_allocation_functions(
                                     test_custom_malloc, test_custom_free));
          g_custom_alloc_cnt = 0;
          g_custom_fail_at = 0;
          ASSERT_EQ(CDD_C_ERROR_MEMORY,
                    cdd_json_jsonpath_get(va, "$.arr[?(@['k'] == 'v')]", &fnd));
          {
            int mi;
            JSON_Value *mp_patch = NULL;
            g_custom_fail_at = -1;
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_json_parse_string(
                          "{\"k1\":1,\"k2\":2,\"k3\":3,\"k4\":4,\"k5\":5,"
                          "\"k6\":6,\"k7\":7,\"k8\":8,\"k9\":{\"s\":9}}",
                          &mp_patch));
            for (mi = 0; mi < 35; ++mi) {
              JSON_Value *mp_res = NULL;
              g_custom_alloc_cnt = 0;
              g_custom_fail_at = mi;
              if (cdd_json_merge_patch(va, mp_patch, &mp_res) == CDD_C_SUCCESS)
                g_cdd_last_alloc_err = cdd_json_value_free(mp_res);
              g_custom_alloc_cnt = 0;
              if (cdd_json_jsonpath_query(va, "$..*", &mp_res) == CDD_C_SUCCESS)
                g_cdd_last_alloc_err = cdd_json_value_free(mp_res);
            }
            g_custom_fail_at = -1;
            ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(mp_patch));
          }
          g_custom_fail_at = -1;
          ASSERT_EQ(JSONSuccess, json_set_allocation_functions(NULL, NULL));

          /* pointer_set with val->parent != NULL */
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_object_get_value(va->object_val, "obj", &vb));
          ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                    cdd_json_pointer_set(va, "/x", vb));

          /* apply_patch where op is missing (`[{"path":"/a"}]`) */
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_parse_string("[{\"path\":\"/a\"}]", &vb));
          ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                    cdd_json_apply_patch(va, vb, &n1));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(vb));

          /* Final 7 branches:
           * - cdd_json_value_get_string(va, &cs) where va is non-string
           * - parse_string_with_options("[1,2]", &popts, &vb) with
           * allow_trailing_commas=0
           * - 340282366920938463463374607431768211450 (u128 == max_div10, digit
           * == 0)
           * - trailing backslash in jp_quoted "$['\\x00" ("$['\\")
           * - unclosed quote inside filter "$.arr[?(@['k)]"
           * - invalid filter inside jsonpath_query "$.arr[?(bad)]"
           * - unclosed quote in union selector "$.arr['k]" in jsonpath_query
           */
          ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                    cdd_json_value_get_string(va, &cs));
          popts.allow_comments = 0;
          popts.allow_trailing_commas = 0;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_parse_string_with_options("[1,2]", &popts, &vb));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(vb));
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_parse_string(
                        "340282366920938463463374607431768211450", &vb));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(vb));
          ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                    cdd_json_jsonpath_get(va, "$['\\", &fnd));
          ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                    cdd_json_jsonpath_get(va, "$.arr[?(@['k)]", &fnd));
          ASSERT_EQ(CDD_C_ERROR_NOT_SUPPORTED,
                    cdd_json_jsonpath_query(va, "$.arr[?(bad)]", &nl));
          ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                    cdd_json_jsonpath_query(va, "$.arr['k]", &nl));

          /* 1) [1,2,] with opts == NULL (cdd_json_parse_string)
           * 2) 340282366920938463463374607431768211450 (39 digits:
           * u128==max_div10, digit==0) 3) OOM on cdd_json_apply_patch with
           * single add op failing on 2nd allocation (v_copy)
           */
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("[1,2,]", &vb));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(vb));
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_json_parse_string(
                        "340282366920938463463374607431768211450", &vb));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(vb));
          {
            JSON_Value *add_patch = NULL;
            int pi;
            ASSERT_EQ(
                CDD_C_SUCCESS,
                cdd_json_parse_string(
                    "[{\"op\":\"add\",\"path\":\"/z\",\"value\":{\"x\":1}}]",
                    &add_patch));
            ASSERT_EQ(JSONSuccess, json_set_allocation_functions(
                                       test_custom_malloc, test_custom_free));
            for (pi = 0; pi < 40; ++pi) {
              g_custom_alloc_cnt = 0;
              g_custom_fail_at = pi;
              if (cdd_json_apply_patch(va, add_patch, &vb) == CDD_C_SUCCESS)
                g_cdd_last_alloc_err = cdd_json_value_free(vb);
            }
            g_custom_fail_at = -1;
            ASSERT_EQ(JSONSuccess, json_set_allocation_functions(NULL, NULL));
            ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(add_patch));
          }

          /* 4) int128 < INT64_MIN (val.high == -1, high bit of val.low == 0) */
          {
            JSON_Value *v_neg128 = NULL;
            cdd_int128_t i128_lt_min;
            i128_lt_min.high = -1;
            i128_lt_min.low = 1u;
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_json_value_init_int128(i128_lt_min, &v_neg128));
            ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v_neg128));
          }

          ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(va));
        }
      }
    }
  }

  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_JSON_DOM_EDGES_P2_H */
