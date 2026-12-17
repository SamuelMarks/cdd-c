/**
 * @file test_json_dom_edges_p1.h
 * @brief Exhaustive coverage tests for json_dom.c (part 1: accessors, mutators,
 * pointer, JSONPath, patch).
 *
 * @author Samuel Marks
 */

#ifndef TEST_JSON_DOM_EDGES_P1_H
#define TEST_JSON_DOM_EDGES_P1_H

/* clang-format off */
#include "emit/test_standalone_json.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/** @brief Allocation index at which test_custom_malloc should fail. */
static int g_custom_fail_at = -1;
/** @brief Running allocation counter for test_custom_malloc. */
static int g_custom_alloc_cnt = 0;

/**
 * @brief Custom test allocator that fails when g_custom_alloc_cnt ==
 * g_custom_fail_at.
 * @param[in] sz Number of bytes to allocate.
 * @return Allocated pointer or NULL on simulated failure.
 */
static void *test_custom_malloc(size_t sz) {
  if (g_custom_fail_at >= 0 && g_custom_alloc_cnt++ == g_custom_fail_at) {
    return NULL;
  }
  return malloc(sz);
}

/**
 * @brief Custom test deallocator.
 * @param[in] p Pointer to free.
 */
static void test_custom_free(void *p) { free(p); }

/**
 * @brief Exhaustive coverage test for json_dom.c (128-bit math, accessors,
 * mutators, parser, serializer, JSON Pointer, JSONPath, I-Regexp, Merge Patch,
 * JSON Patch, and OOM paths).
 * @return Greatest test result.
 */
TEST test_json_dom_exhaustive_edges(void) {
  JSON_Value *v = NULL;
  JSON_Value *v2 = NULL;
  JSON_Object *o = NULL;
  JSON_Array *a = NULL;
  char *s = NULL;
  const char *cs = NULL;
  size_t len = 0;
  double d = 0.0;
  int bval = 0;
  int64_t i64 = 0;
  uint64_t u64 = 0;
  cdd_int128_t i128;
  cdd_uint128_t u128;
  JSON_Value_Type vtype;

  /* 1. Custom allocation functions & ctx_dealloc coverage */
  ASSERT_EQ(JSONSuccess, json_set_allocation_functions(test_custom_malloc,
                                                       test_custom_free));
  g_custom_fail_at = -1;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_json_parse_string("{\"k\":\"v\",\"arr\":[1,2]}", &v));
  {
    const JSON_Value *found = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_pointer_get(v, "/k", &found));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_get(v, "$.k", &found));
  }
  ASSERT_EQ(CDD_C_SUCCESS, cdd_json_serialize_to_string(v, &s));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(s));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
  ASSERT_EQ(JSONSuccess, json_set_allocation_functions(malloc, free));
  ASSERT_EQ(JSONSuccess, json_set_allocation_functions(NULL, NULL));

  /* 2. Init & getter edge cases, NaN/Inf, 64/128-bit conversions */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_init_string(NULL, &v));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_value_init_string("x", NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_value_init_string_with_len(NULL, 1, &v));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_value_init_string_with_len("x", 1, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_string_with_len("", 0, &v));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_value_get_string_len(NULL, &len));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_value_get_string_len(v, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_string_len(v, &len));
  ASSERT_EQ(0u, len);
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_value_get_type(NULL, &vtype));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_type(v, NULL));
  ASSERT_EQ(JSONError, json_value_get_type(NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_value_get_boolean(NULL, &bval));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_boolean(v, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_boolean(v, &bval));
  ASSERT_EQ(CDD_JSON_ERR_BOOL, json_value_get_boolean(NULL));
  ASSERT_EQ(CDD_JSON_ERR_BOOL, json_value_get_boolean(v));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_number(NULL, &d));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_number(v, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_object(v, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_array(v, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_array(v, &a));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_string(v, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_string(NULL, &cs));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_int64(NULL, &i64));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_int64(v, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_int64(v, &i64));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_value_get_uint64(NULL, &u64));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_uint64(v, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_uint64(v, &u64));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_value_get_int128(NULL, &i128));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_int128(v, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_int128(v, &i128));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_json_value_get_uint128(NULL, &u128));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_uint128(v, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_uint128(v, &u128));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

  /* NaN and Infinity in init_number */
  {
    double zero_d = 0.0;
    double nan_d = zero_d / zero_d;
    double inf_d = 1.0 / zero_d;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_value_init_number(nan_d, &v));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_value_init_number(inf_d, &v));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_init_int64(0, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_value_init_uint64(0, NULL));
    i128.low = 0;
    i128.high = 0;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_value_init_int128(i128, NULL));
    u128.low = 0;
    u128.high = 0;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_value_init_uint128(u128, NULL));
  }

  /* 128-bit & 64-bit cross-kind conversions and carry/borrow branches */
  {
    /* init_uint128 with 0 */
    u128.low = 0u;
    u128.high = 0u;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_uint128(u128, &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int64(v, &i64));
    ASSERT_EQ(0, i64);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_uint64(v, &u64));
    ASSERT_EQ(0u, u64);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int128(v, &i128));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_uint128(v, &u128));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* init_uint128 with high=0, low > INT64_MAX (num_kind == 2) */
    u128.low = (((uint64_t)1u) << 63) + 5u;
    u128.high = 0u;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_uint128(u128, &v));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_int64(v, &i64));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_uint64(v, &u64));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int128(v, &i128));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_uint128(v, &u128));
    /* Artificially set uint64_val <= INT64_MAX with num_kind==2 to cover branch
     */
    v->uint64_val = 42u;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int64(v, &i64));
    ASSERT_EQ(42, i64);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* init_int128 with small positive (num_kind == 1), small negative (num_kind
     * == 1), high==0 && low > INT64_MAX (num_kind == 2), and lo==0 negative
     * (hi++ carry) */
    i128.low = 123u;
    i128.high = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int128(i128, &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int128(v, &i128));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_uint128(v, &u128));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    i128.low = (uint64_t)(-50);
    i128.high = -1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int128(i128, &v));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_uint64(v, &u64));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_value_get_uint128(v, &u128));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int128(v, &i128));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    i128.low = (((uint64_t)1u) << 63) + 9u;
    i128.high = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int128(i128, &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* Negative 128-bit with low == 0 -> triggers ++lo == 0u => hi++ in
     * i128_to_double */
    i128.low = 0u;
    i128.high = -2;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int128(i128, &v));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_int64(v, &i64));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_uint64(v, &u64));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* init_uint128 with high > 0 but bit 63 == 0 (num_kind == 4) -> get_int128
     * succeeds */
    u128.low = 7u;
    u128.high = 3u;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_uint128(u128, &v));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_int64(v, &i64));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_uint64(v, &u64));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int128(v, &i128));
    ASSERT_EQ(3, i128.high);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* num_kind == 0 (floating point number_val) -> get_int64, get_uint64,
     * get_int128, get_uint128 */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_number(12345.0, &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int64(v, &i64));
    ASSERT_EQ(12345, i64);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_uint64(v, &u64));
    ASSERT_EQ(12345u, u64);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int128(v, &i128));
    ASSERT_EQ(12345u, i128.low);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_uint128(v, &u128));
    ASSERT_EQ(12345u, u128.low);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_number(-12345.0, &v));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_get_uint64(v, &u64));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_value_get_uint128(v, &u128));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int128(v, &i128));
    ASSERT_EQ(-1, i128.high);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
  }

  /* 3. Parser number edge cases: 128-bit carry/overflow, large exponents, hex
   * escapes */
  {
    /* 38-digit number that triggers u128_add carry and mid2 < mid1 in u128_mul
     */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string("340282366920938463463374607431768211455", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_uint128(v, &u128));
    ASSERT_EQ(~((uint64_t)0u), u128.low);
    ASSERT_EQ(~((uint64_t)0u), u128.high);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* 128-bit overflow on high > max_div10, low > max_div10, and digit > 5 */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string("340282366920938463463374607431768211456", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string("340282366920938463463374607431768211460", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string("9999999999999999999999999999999999999999", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* Negative 128-bit boundaries: -(2^63), -(2^63 + 1), -(2^127), -(2^127 + 1)
     */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("-9223372036854775808", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int64(v, &i64));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("-9223372036854775809", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int128(v, &i128));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string("-170141183460469231731687303715884105728", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int128(v, &i128));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string("-170141183460469231731687303715884105729", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* Positive > 2^64 but < 2^127 (num_kind == 3) */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("18446744073709551616", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_int128(v, &i128));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_get_uint128(v, &u128));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* Fractional & exponent edge cases: 0.000123, >19 fractional digits, e-400,
     * e+400 */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string("0.0001234567890123456789012345e-400", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("1e50000", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("-", &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("01", &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("1.", &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("1e", &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("1e+", &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("tru", &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("fals", &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("nul", &v));

    /* UTF-8 escapes: 1-byte (\u0041), 2-byte (\u00e9), 3-byte (\u20ac),
     * 4-byte surrogate pair (\uD83D\uDE00), and invalid surrogates/escapes */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string(
            "\"\\b\\f\\n\\r\\t\\/\\\\\\\"\\u0041\\u00e9\\u20AC\\uD83D\\uDE00\"",
            &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("\"\\u123G\"", &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("\"\\uD800\"", &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE,
              cdd_json_parse_string("\"\\uD800\\u0041\"", &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("\"\\uDC00\"", &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("\"\\x\"", &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("\"\x01\"", &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE, cdd_json_parse_string("\"\\", &v));
  }

  /* 4. Object & Array hash table rebuilds (>16 keys), getters, mutators */
  {
    int ki;
    char kname[16];
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_object(&v));
    o = json_value_get_object(v);
    for (ki = 0; ki < 20; ++ki) {
#if defined(_MSC_VER)
      sprintf_s(kname, sizeof(kname), "key_%d", ki);
#else
      sprintf(kname, "key_%d", ki);
#endif
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_object_set_int64(o, kname, ki));
    }
    /* Overwrite key in hash table */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_object_set_int64(o, "key_5", 500));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_object_get_int64(o, "key_5", &i64));
    ASSERT_EQ(500, i64);
    /* Remove key and trigger rebuild_hash with existing hash_buckets */
    ASSERT_EQ(JSONSuccess, json_object_remove(o, "key_3"));
    ASSERT_EQ(JSONFailure, json_object_remove(o, "nonexistent"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_object_remove(NULL, "a"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_object_remove(o, NULL));

    /* Clear object with hash_buckets */
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_object_clear(NULL));
    ASSERT_EQ(JSONFailure, json_object_clear(NULL));
    ASSERT_EQ(JSONSuccess, json_object_clear(o));

    /* Object getters & mutators invalid args and types */
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_value(o, "k", NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_value(o, NULL, &v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_string(o, "k", NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_object(o, "k", NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_array(o, "k", NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_boolean(o, "k", NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_number(o, "k", NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_int64(o, "k", NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_uint64(o, "k", NULL));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_object_get_int64(o, "missing", &i64));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_object_get_uint64(o, "missing", &u64));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_int128(o, "k", NULL));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_object_get_int128(o, "missing", &i128));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_uint128(o, "k", NULL));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_object_get_uint128(o, "missing", &u128));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_object_get_count(o, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_name(NULL, 0, &cs));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_name(o, 0, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_name(o, 99, &cs));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_value_at(NULL, 0, &v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_value_at(o, 0, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_get_value_at(o, 99, &v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_dotget_value(o, "a.b", NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_dotget_value(NULL, "a.b", &v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_dotget_value(o, NULL, &v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_dothas_value(NULL, "a.b", &bval));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_dothas_value(o, NULL, &bval));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_dothas_value(o, "a.b", NULL));
    ASSERT_EQ(CDD_JSON_FALSE, json_object_dothas_value(NULL, "a.b"));
    ASSERT_EQ(CDD_JSON_ERR_BOOL, json_object_get_boolean(o, "missing"));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_object_set_boolean(o, "flag", 1));
    ASSERT_EQ(CDD_JSON_TRUE, json_object_get_boolean(o, "flag"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_has_value(o, NULL, &bval));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_has_value(o, "flag", NULL));
    ASSERT_EQ(
        CDD_C_ERROR_INVALID_ARGUMENT,
        cdd_json_object_has_value_of_type(NULL, "flag", JSONBoolean, &bval));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_has_value_of_type(o, NULL, JSONBoolean, &bval));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_has_value_of_type(o, "flag", JSONBoolean, NULL));
    ASSERT_EQ(CDD_JSON_FALSE,
              json_object_has_value_of_type(o, "missing", JSONBoolean));
    ASSERT_EQ(CDD_JSON_TRUE,
              json_object_has_value_of_type(o, "flag", JSONBoolean));

    /* dotset / dotget / dotremove when intermediate key is non-object */
    ASSERT_EQ(JSONSuccess, json_object_dotset_string(o, "flag.sub", "val"));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_object_dotget_value(o, "flag.sub.deep", &v2));
    ASSERT_EQ(JSONFailure, json_object_dotremove(NULL, "flag.sub"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_object_dotremove(o, NULL));
    ASSERT_EQ(JSONFailure, json_object_dotremove(o, "flag.sub.deep"));
    ASSERT_EQ(JSONFailure, json_object_dotremove(o, "missing.sub"));
    ASSERT_EQ(JSONSuccess, json_object_dotremove(o, "flag.sub"));

    /* parent != NULL rejection */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_object_get_value(o, "flag", &v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_set_value(o, "dup_parent", v2));
    ASSERT_EQ(JSONFailure, json_object_set_value(NULL, "k", v2));
    ASSERT_EQ(JSONFailure, json_object_set_string(NULL, "k", "v"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_set_string(o, NULL, "v"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_set_string(o, "k", NULL));
    ASSERT_EQ(JSONFailure, json_object_set_number(NULL, "k", 1.0));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_set_number(o, NULL, 1.0));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_set_int64(NULL, "k", 1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_set_int64(o, NULL, 1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_set_uint64(NULL, "k", 1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_set_uint64(o, NULL, 1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_set_int128(NULL, "k", i128));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_set_int128(o, NULL, i128));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_set_uint128(NULL, "k", u128));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_set_uint128(o, NULL, u128));
    ASSERT_EQ(JSONFailure, json_object_set_boolean(NULL, "k", 1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_set_boolean(o, NULL, 1));
    ASSERT_EQ(JSONFailure, json_object_set_null(NULL, "k"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_object_set_null(o, NULL));
    ASSERT_EQ(JSONFailure, json_object_dotset_value(NULL, "a.b", v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_dotset_value(o, NULL, v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_dotset_value(o, "a.b", NULL));
    ASSERT_EQ(JSONFailure, json_object_dotset_string(NULL, "a.b", "s"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_dotset_string(o, NULL, "s"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_dotset_string(o, "a.b", NULL));
    ASSERT_EQ(JSONFailure, json_object_dotset_number(NULL, "a.b", 1.0));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_dotset_number(o, NULL, 1.0));
    ASSERT_EQ(JSONFailure, json_object_dotset_boolean(NULL, "a.b", 1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_dotset_boolean(o, NULL, 1));
    ASSERT_EQ(JSONFailure, json_object_dotset_null(NULL, "a.b"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_object_dotset_null(o, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
  }

  /* 5. Array getters, mutators, resize (>16 items), replace, remove, clear */
  {
    int ai;
    JSON_Array *sub_a = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_array(&v));
    a = json_value_get_array(v);
    for (ai = 0; ai < 20; ++ai) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_json_array_append_int64(a, ai));
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_array(&v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_array_append_value(a, v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_array(a, 20, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_array(a, 99, &sub_a));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_array(a, 0, &sub_a));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_array_get_array(a, 20, &sub_a));
    ASSERT(sub_a == v2->array_val);

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_number(a, 0, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_number(a, 99, &d));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_array_get_number(a, 1, &d));
    ASSERT_EQ(1.0, d);

    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_array_replace_boolean(a, 0, 1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_boolean(a, 0, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_boolean(a, 99, &bval));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_array_get_boolean(a, 0, &bval));
    ASSERT_EQ(1, bval);

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_array_get_count(a, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_value(NULL, 0, &v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_value(a, 0, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_value(a, 99, &v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_string(a, 0, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_string(a, 99, &cs));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_object(a, 0, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_object(a, 99, &o));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_int64(a, 0, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_int64(a, 99, &i64));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_uint64(a, 0, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_uint64(a, 99, &u64));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_int128(a, 0, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_int128(a, 99, &i128));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_uint128(a, 0, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_get_uint128(a, 99, &u128));

    ASSERT_EQ(JSONFailure, json_array_append_value(a, v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_append_int64(NULL, 1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_append_uint64(NULL, 1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_append_int128(NULL, i128));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_append_uint128(NULL, u128));
    ASSERT_EQ(JSONFailure, json_array_append_string(NULL, "s"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_append_string(a, NULL));
    ASSERT_EQ(JSONFailure, json_array_append_number(NULL, 1.0));
    ASSERT_EQ(JSONFailure, json_array_append_boolean(NULL, 1));
    ASSERT_EQ(JSONFailure, json_array_append_null(NULL));

    ASSERT_EQ(JSONFailure, json_array_replace_value(NULL, 0, v2));
    ASSERT_EQ(JSONFailure, json_array_replace_value(a, 99, v2));
    ASSERT_EQ(JSONFailure, json_array_replace_value(a, 0, NULL));
    ASSERT_EQ(JSONFailure, json_array_replace_value(a, 0, v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_null(&v2));
    ASSERT_EQ(JSONSuccess, json_array_replace_value(a, 0, v2));
    ASSERT_EQ(JSONFailure, json_array_replace_string(NULL, 0, "s"));
    ASSERT_EQ(JSONFailure, json_array_replace_string(a, 0, NULL));
    ASSERT_EQ(JSONFailure, json_array_replace_string(a, 99, "s"));
    ASSERT_EQ(JSONFailure, json_array_replace_number(NULL, 0, 1.0));
    ASSERT_EQ(JSONFailure, json_array_replace_number(a, 99, 1.0));
    ASSERT_EQ(JSONFailure, json_array_replace_boolean(NULL, 0, 1));
    ASSERT_EQ(JSONFailure, json_array_replace_boolean(a, 99, 1));
    ASSERT_EQ(JSONFailure, json_array_replace_null(NULL, 0));

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_insert_value(NULL, 0, v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_insert_value(a, 99, v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_insert_value(a, 0, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_array_insert_value(a, 0, v2));

    ASSERT_EQ(JSONFailure, json_array_remove(NULL, 0));
    ASSERT_EQ(JSONFailure, json_array_remove(a, 99));
    ASSERT_EQ(JSONSuccess, json_array_remove(a, 0));
    ASSERT_EQ(JSONFailure, json_array_clear(NULL));
    ASSERT_EQ(JSONSuccess, json_array_clear(a));
    /* Insert into empty array with existing capacity */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_null(&v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_array_insert_value(a, 0, v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* Insert into newly initialized empty array (capacity == 0) */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_array(&v));
    a = json_value_get_array(v);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_null(&v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_array_insert_value(a, 0, v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
  }

  /* 6. Equals, Validate, Deep Copy edge cases (depth limits, raw_num_str,
   * JSONError) */
  {
    JSON_Value dummy_err;
    memset(&dummy_err, 0, sizeof(dummy_err));
    dummy_err.type = JSONError;

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_value_equals(NULL, NULL, NULL));
    ASSERT_EQ(CDD_JSON_FALSE, json_value_equals(NULL, NULL));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_value_equals(&dummy_err, &dummy_err, &bval));
    ASSERT_EQ(1, bval);
    {
      JSON_Value dummy_err2;
      memset(&dummy_err2, 0, sizeof(dummy_err2));
      dummy_err2.type = JSONError;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_json_value_equals(&dummy_err, &dummy_err2, &bval));
      ASSERT_EQ(0, bval);
    }
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_value_deep_copy(&dummy_err, &v));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_value_deep_copy(NULL, &v));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_value_deep_copy(&dummy_err, NULL));

    /* Validate array schema with empty schema vs non-empty schema, object
     * schema mismatch */
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_validate(NULL, &dummy_err));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_validate(&dummy_err, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("[]", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("[1,2]", &v2));
    ASSERT_EQ(JSONSuccess, json_validate(v, v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("[\"str\"]", &v));
    ASSERT_EQ(JSONFailure, json_validate(v, v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v2));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("{\"a\":1}", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("{\"a\":\"wrong\"}", &v2));
    ASSERT_EQ(JSONFailure, json_validate(v, v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("{\"b\":1}", &v2));
    ASSERT_EQ(JSONFailure, json_validate(v, v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v2));
  }

  /* 7. Parse options, BOM, comments, trailing commas, parse_file,
   * serialize_to_file */
  {
    struct cdd_json_parse_options popts;
    struct cdd_json_parse_error perr;
    /* UTF-8 BOM in parse_string_ex and parse_string_with_options */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string_ex("\xEF\xBB\xBF{\"a\":1,}", &v, &perr));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
    ASSERT_EQ(CDD_C_ERROR_PARSE,
              cdd_json_parse_string_ex("{\n\"a\": 1\n} extra", &v, &perr));
    ASSERT_EQ(3u, perr.line);
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_parse_string_ex(NULL, &v, &perr));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_parse_string_ex("{}", NULL, &perr));

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_parse_string_with_options(NULL, NULL, &v));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_parse_string_with_options("{}", NULL, NULL));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string_with_options("{}", NULL, &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    memset(&popts, 0, sizeof(popts));
    popts.allow_comments = 1;
    popts.allow_trailing_commas = 0;
    /* Trailing comma rejected when allow_trailing_commas == 0 */
    ASSERT_EQ(CDD_C_ERROR_PARSE,
              cdd_json_parse_string_with_options("{\"a\":1,}", &popts, &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE,
              cdd_json_parse_string_with_options("[1,]", &popts, &v));
    /* Comments inside and outside strings, multiline block comments, unclosed
     * block comment */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string_with_options(
                                 "\xEF\xBB\xBF// line comment\n/* multi\nline "
                                 "*/{\"s\":\"a\\\"//b/*c*/\"}\n",
                                 &popts, &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
    ASSERT_EQ(CDD_C_ERROR_PARSE,
              cdd_json_parse_string_with_options("/* unclosed", &popts, &v));
    ASSERT_EQ(CDD_C_ERROR_PARSE,
              cdd_json_parse_string_with_options("{} trailing", &popts, &v));

    popts.allow_comments = 0;
    popts.allow_trailing_commas = 1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string_with_options(
                                 "\xEF\xBB\xBF[1, 2, ]", &popts, &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
  }

  /* 8. Canonical JCS (RFC 8785) UTF-16 sorting & canonical numbers & serializer
   * edges */
  {
    char buf[64];
    /* Keys with 1-byte, 2-byte (\u00e9), 3-byte (\u20ac), 4-byte
     * (\uD83D\uDE00), prefix keys ("ab" vs "a"), and invalid UTF-8 byte (0xFF)
     */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_object(&v));
    o = json_value_get_object(v);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_object_set_int64(o, "ab", -42));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_object_set_uint64(o, "a", 42u));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_set_number(o, "\xC3\xA9", 1.2345678901234568));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_set_number(o, "\xE2\x82\xAC", 1e-7));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_set_number(o, "\xF0\x9F\x98\x80", 1e25));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_object_set_string(o, "\xFF", "\b\f\n\r\t\"\\/\x05"));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_serialize_to_string_canonical(v, &s));
    ASSERT(s != NULL);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_free_serialized_string(s));

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_string_canonical(NULL, &s));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_string_canonical(v, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_string(NULL, &s));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_string(v, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_string_pretty(NULL, &s));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_string_pretty(v, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialization_size(NULL, 0, &len));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialization_size(v, 0, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_buffer(NULL, buf, sizeof(buf), 0));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_buffer(v, NULL, sizeof(buf), 0));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_buffer(v, buf, 0, 0));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_buffer(v, buf, 4, 1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_fp(NULL, stdout, 0));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_fp(v, NULL, 0));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_file_pretty(NULL, "x.json"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_serialize_to_file_pretty(v, NULL));
    ASSERT_EQ(CDD_C_ERROR_IO, cdd_json_serialize_to_file_pretty(
                                  v, "/nonexistent_dir_xyz/a.json"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_parse_file(NULL, &v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_parse_file("x.json", NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));

    /* serialize_to_buffer success (compact and pretty) */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("[true,false,null]", &v));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_serialize_to_buffer(v, buf, sizeof(buf), 0));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_serialize_to_buffer(v, buf, sizeof(buf), 1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
  }

  /* 9. NDJSON edge cases */
  {
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_ndjson_parse_line("{}", NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_ndjson_parse_string(NULL, &v));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_ndjson_parse_string("{}", NULL));
    ASSERT_EQ(CDD_C_ERROR_PARSE,
              cdd_json_ndjson_parse_string("{\"a\":1}\n{bad}\n", &v));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_ndjson_serialize_array(NULL, &s));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_ndjson_serialize_array(a, NULL));
  }

  /* 10. JSON Pointer (RFC 6901) edge cases */
  {
    const JSON_Value *found = NULL;
    char esc_buf[16];
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_escape("a/b", esc_buf, 2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_escape("abc", esc_buf, 2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_get(NULL, "", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_get(v, NULL, &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_pointer_get(v, "", NULL));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string("{\"a\":[10,20],\"b\":5}", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_pointer_get(v, "", &found));
    ASSERT(found == v);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_pointer_get(v, "#", &found));
    ASSERT(found == v);
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_get(v, "no_slash", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_get(v, "/a~", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_get(v, "/a~2", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_pointer_get(v, "/missing", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_json_pointer_get(v, "/a/", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_json_pointer_get(v, "/a/01", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_json_pointer_get(v, "/a/xy", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_json_pointer_get(v, "/a/99", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_json_pointer_get(v, "/b/sub", &found));

    /* pointer_set & pointer_remove edge cases */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int64(7, &v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_set(NULL, "/x", v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_pointer_set(v, NULL, v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_set(v, "/x", NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_pointer_set(v, "", v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_pointer_set(v, "bad", v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_set(v, "/a/~2", v2));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_json_pointer_set(v, "/missing/x", v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_set(v, "/b/x", v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_pointer_set(v, "/a/", v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_set(v, "/a/01", v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_set(v, "/a/xy", v2));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_set(v, "/a/99", v2));
    /* append via /a/- and insert at index */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_pointer_set(v, "#/a/-", v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_init_int64(8, &v2));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_pointer_set(v, "/a/3", v2));

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_remove(NULL, "/b"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_pointer_remove(v, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_pointer_remove(v, ""));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_pointer_remove(v, "bad"));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_json_pointer_remove(v, "/missing/x"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_pointer_remove(v, "/b/x"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_json_pointer_remove(v, "/a/"));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_pointer_remove(v, "/a/01"));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_json_pointer_remove(v, "/a/xy"));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_json_pointer_remove(v, "/a/99"));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_pointer_remove(v, "#/b"));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
  }

  /* 11. RFC 9535 JSONPath & I-Regexp comprehensive branch coverage */
  {
    const JSON_Value *found = NULL;
    JSON_Value *nodelist = NULL;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string(
            "{\"arr\":[{\"k\":\"v1\\r\\n\\t\",\"n\":5,\"b\":true,\"nil\":null,"
            "\"sub\":[10,20,30],\"obj\":{\"p\":1}},"
            "{\"k\":\"v2_9\",\"n\":15,\"b\":false,\"nil\":1,"
            "\"sub\":[],\"obj\":{}}],\"prim\":42,\"empty_obj\":{},\"empty_"
            "arr\":[]}",
            &v));

    /* Invalid arguments */
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr", NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(NULL, "$.arr", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, NULL, &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "arr", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_query(v, "$.arr", NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_query(NULL, "$.arr", &nodelist));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_query(v, NULL, &nodelist));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_query(v, "arr", &nodelist));

    /* Wildcard .*, ..*, [*], ..key on objects, arrays, empty, primitives */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_get(v, "$.*", &found));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_get(v, "$.arr.*", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.prim.*", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.empty_obj.*", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.empty_arr.*", &found));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_get(v, "$..*", &found));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_get(v, "$.arr..*", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.prim..*", &found));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_get(v, "$..p", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$..missing_key", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.prim.sub", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.missing", &found));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_get(v, "$[*]", &found));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_get(v, "$.arr[*]", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.prim[*]", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.empty_arr[*]", &found));

    /* Quoted bracket selectors & escapes */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_jsonpath_get(v, "$[\"arr\"][0]['k']", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$['unclosed]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$['a\\']", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$['arr'bad]", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.prim['k']", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$['missing']", &found));

    /* Array index & slice selectors in jsonpath_get and jsonpath_query */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_get(v, "$.arr[-1]", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.arr[-99]", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.arr[99]", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.prim[0]", &found));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_jsonpath_get(v, "$.arr[0].sub[0:2:1]", &found));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_jsonpath_get(v, "$.arr[0].sub[-5:10:]", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.arr[0].sub[2:1]", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.prim[0:1]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[0:x]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[0:1:x]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[0:1:0]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[0:1extra]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[@]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$!bad", &found));

    /* Filter expressions: length/count/value, operators == != <= < >= >,
     * types (string, number, bool, null, $root), unary !, parenthesized, &&, ||
     */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_jsonpath_query(
            v,
            "$.arr[?(!!(@.n > 1 && @.n >= 5 && @.n < 10 && @.n <= 5 && "
            "@.n != 99 && @.b == true && @.b != false && @.nil == null && "
            "@.k != null && @.k == 'v1\\r\\n\\t' && @.k != 'other'))]",
            &nodelist));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_jsonpath_query(
                  v,
                  "$.arr[?(count(@.sub) >= 3 && length(@.obj) <= 1 && "
                  "length(@.obj) < 2 && length(@.obj) > 0 && length(@.k) != 99 "
                  "&& length(@.n) == 0 || length(@.k) == 'bad_rhs')]",
                  &nodelist));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));

    /* $ root comparisons with string, bool, number, and sub-array index
     * @.sub[-1] */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_jsonpath_query(
            v,
            "$.arr[?(@.sub[-1] == 30 && @.sub[99] == 1 || "
            "@.n == $.arr[0].n || @.k == $.arr[0].k || @.b == $.arr[0].b)]",
            &nodelist));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));

    /* I-Regexp character classes, ranges, escapes (\d \D \s \S \w \W \n \r \t
     * \-), quantifiers (*, +, ?), anchors (^, $), alternation (|) */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_jsonpath_query(
            v,
            "$.arr[?(match(@.k, '^[^0-9][0-9a-z\\\\-]+\\\\s*$') || "
            "search(@.k, '\\\\D+\\\\d?\\\\w*\\\\W?\\\\S+\\\\n\\\\r\\\\t') || "
            "search(@.k, '') || match(@.k, '[]a-z]+'))]",
            &nodelist));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));

    /* Invalid I-Regexp patterns & filter syntax errors */
    ASSERT_EQ(
        CDD_C_ERROR_INVALID_ARGUMENT,
        cdd_json_jsonpath_get(v, "$.arr[?(match(@.k, '[unclosed'))]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[?(match(@.k, '\\\\'))]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[?(length(@) == 1)]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[?(length(@.k == 1)]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[?(match(@) )]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[?(match(@.k) )]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[?(match(@.k, 123))]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[?(match(@.k, 'a' )]", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_SUPPORTED,
              cdd_json_jsonpath_get(v, "$.arr[?(@.fn() == 1)]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[?(@['k' == 'v')]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[?(@[0 == 1)]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[?(@[- == 1)]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[?(@[bad] == 1)]", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_SUPPORTED,
              cdd_json_jsonpath_get(v, "$.arr[?(unknown == 1)]", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_SUPPORTED,
              cdd_json_jsonpath_get(v, "$.arr[?(@.n ~= 1)]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[?(@.n == -)]", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_SUPPORTED,
              cdd_json_jsonpath_get(v, "$.arr[?(@.n == @bad)]", &found));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_get(v, "$.arr[?((@.n == 1)]", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_SUPPORTED,
              cdd_json_jsonpath_get(v, "$.arr[?(@.n == 1)extra]", &found));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND,
              cdd_json_jsonpath_get(v, "$.prim[?(@.n == 1)]", &found));

    /* jsonpath_query union selectors, negative slices, wildcards */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_query(v, "$.*", &nodelist));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_query(v, "$..*", &nodelist));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_jsonpath_query(v, "$[*]", &nodelist));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_jsonpath_query(v, "$.arr[0].sub[:2:1]", &nodelist));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_jsonpath_query(v, "$.arr[0].sub[:-1:]", &nodelist));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_jsonpath_query(v, "$.arr[0].sub[-10:10:2]", &nodelist));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_jsonpath_query(v, "$.arr[0].sub[0:-1:]", &nodelist));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_jsonpath_query(v, "$.arr[-1, 0]", &nodelist));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(nodelist));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_query(v, "$.", &nodelist));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_query(v, "$.arr[0:1:0]", &nodelist));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_query(v, "$.arr[:1:0]", &nodelist));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_query(v, "$.arr[0:x]", &nodelist));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_query(v, "$.arr[0:1:x]", &nodelist));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_query(v, "$.arr[:x]", &nodelist));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_query(v, "$.arr[0 extra]", &nodelist));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_jsonpath_query(v, "$!bad", &nodelist));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
  }

  /* 12. RFC 7396 Merge Patch & RFC 6902 JSON Patch edge cases */
  {
    JSON_Value *patch = NULL;
    JSON_Value *patched = NULL;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_merge_patch(v, patch, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_merge_patch(v, NULL, &patched));

    /* Merge patch when patch is non-object, or target is NULL/non-object, or
     * nested object */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("42", &patch));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_merge_patch(NULL, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string("{\"a\":{\"x\":1},\"b\":null}", &patch));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_merge_patch(NULL, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patched));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string("{\"a\":{\"y\":2},\"c\":3}", &v));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_merge_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    /* JSON Patch (RFC 6902) root replacement, self-move, array
     * replace/copy/move, errors */
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(v, NULL, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(NULL, v, &patched));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(v, v, &patched));

    /* Root add/replace and self move */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string(
            "[{\"op\":\"add\",\"path\":\"\",\"value\":{\"arr\":[1,2],\"k\":1}},"
            "{\"op\":\"replace\",\"path\":\"\",\"value\":{\"arr\":[10,20],"
            "\"k\":2}},"
            "{\"op\":\"move\",\"from\":\"/k\",\"path\":\"/k\"},"
            "{\"op\":\"move\",\"from\":\"/arr/0\",\"path\":\"/arr/1\"}]",
            &patch));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    /* Patch failure cases: non-object op, missing op/path, test mismatch, bad
     * remove/replace/move/copy, unknown op */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string("[123]", &patch));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string("[{\"op\":\"add\"}]", &patch));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string(
                  "[{\"op\":\"test\",\"path\":\"/c\",\"value\":999}]", &patch));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string("[{\"op\":\"test\",\"path\":\"/c\"}]", &patch));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string("[{\"op\":\"remove\",\"path\":\"/nope\"}]",
                                    &patch));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_parse_string(
                                 "[{\"op\":\"add\",\"path\":\"/x\"}]", &patch));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string("[{\"op\":\"replace\",\"path\":\"/x\"}]",
                                    &patch));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string(
            "[{\"op\":\"replace\",\"path\":\"/nope\",\"value\":1}]", &patch));
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string("[{\"op\":\"move\",\"path\":\"/x\"}]", &patch));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string(
            "[{\"op\":\"move\",\"from\":\"/nope\",\"path\":\"/x\"}]", &patch));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string(
                  "[{\"op\":\"move\",\"from\":\"\",\"path\":\"/x\"}]", &patch));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string("[{\"op\":\"copy\",\"path\":\"/x\"}]", &patch));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_json_parse_string(
            "[{\"op\":\"copy\",\"from\":\"/nope\",\"path\":\"/x\"}]", &patch));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_json_parse_string("[{\"op\":\"unknown\",\"path\":\"/c\"}]",
                                    &patch));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_json_apply_patch(v, patch, &patched));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(patch));

    ASSERT_EQ(CDD_C_SUCCESS, cdd_json_value_free(v));
  }

  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_JSON_DOM_EDGES_P1_H */
