/**
 * @file json_dom.c
 * @brief Core C89 JSON DOM value lifecycle, custom allocators, deep copy, and
 * structural equality.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json_dom_internal.h"
/* clang-format on */

/**
 * @brief Converts a double to a 128-bit signed integer.
 *
 * @param[in] val Input double.
 * @param[out] out Output 128-bit signed integer.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_double_to_i128(double val, cdd_int128_t *out) {
  int sign = 0;
  double p2_32 = 4294967296.0;
  double p2_64 = p2_32 * p2_32;
  uint64_t hi;
  uint64_t lo;
  if (val < 0.0) {
    sign = 1;
    val = -val;
  }
  hi = (uint64_t)(val / p2_64);
  lo = (uint64_t)(val - ((double)hi * p2_64));
  if (sign) {
    uint64_t neg_lo = 0u - lo;
    uint64_t borrow = (lo | neg_lo) >> 63;
    out->low = neg_lo;
    out->high = (int64_t)(0u - hi - borrow);
  } else {
    out->low = lo;
    out->high = (int64_t)hi;
  }
  return CDD_C_SUCCESS;
}

/** @brief Active custom malloc function pointer (NULL uses default). */
static JSON_Malloc_Function g_json_malloc = NULL;
/** @brief Active custom free function pointer (NULL uses default). */
static JSON_Free_Function g_json_free = NULL;

/* Allocates sz bytes via custom allocator or malloc. */
cdd_c_error_t cdd_json_alloc_fn(size_t sz, void **out_ptr) {
  *out_ptr = g_json_malloc ? g_json_malloc(sz) : malloc(sz);
  return *out_ptr ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}

/* Allocates sz bytes via custom allocator or C_CDD_MALLOC. */
cdd_c_error_t cdd_json_ctx_alloc_fn(size_t sz, void **out_ptr) {
  *out_ptr = g_json_malloc ? g_json_malloc(sz) : C_CDD_MALLOC(sz);
  return *out_ptr ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}

/* Frees p via custom deallocator or free. */
cdd_c_error_t cdd_json_dealloc_free(void *p) {
  if (g_json_free)
    g_json_free(p);
  else
    free(p);
  return CDD_C_SUCCESS;
}

/* Frees p via custom deallocator or C_CDD_FREE. */
cdd_c_error_t cdd_json_ctx_dealloc_free(void *p) {
  if (g_json_free)
    g_json_free(p);
  else
    C_CDD_FREE(p);
  return CDD_C_SUCCESS;
}

/* Allocates a duplicate of a byte buffer of length n. */
cdd_c_error_t cdd_json_strndup(const char *str, size_t n, char **out) {
  char *copy = NULL;
  cdd_c_error_t rc = cdd_json_alloc_fn(n + 1, (void **)&copy);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (n > 0)
    memcpy(copy, str, n);
  copy[n] = "\0"[0];
  *out = copy;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_set_allocation_functions(JSON_Malloc_Function malloc_fun,
                                                JSON_Free_Function free_fun) {
  g_json_malloc = (malloc_fun && malloc_fun != malloc) ? malloc_fun : NULL;
  g_json_free = (free_fun && free_fun != free) ? free_fun : NULL;
  return CDD_C_SUCCESS;
}

JSON_Status json_set_allocation_functions(JSON_Malloc_Function malloc_fun,
                                          JSON_Free_Function free_fun) {
  return (JSON_Status)((int)JSONSuccess +
                       ((int)cdd_json_set_allocation_functions(malloc_fun,
                                                               free_fun) -
                        (int)CDD_C_SUCCESS));
}

cdd_c_error_t cdd_json_value_init_object(JSON_Value **out) {
  JSON_Value *val = NULL;
  JSON_Object *obj = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  rc = cdd_json_alloc_fn(sizeof(JSON_Value), (void **)&val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_alloc_fn(sizeof(JSON_Object), (void **)&obj);
  if (rc != CDD_C_SUCCESS) {
    return (cdd_c_error_t)((int)rc | (int)cdd_json_dealloc_free(val));
  }
  memset(val, 0, sizeof(JSON_Value));
  memset(obj, 0, sizeof(JSON_Object));
  val->type = JSONObject;
  val->object_val = obj;
  obj->wrapping_value = val;
  *out = val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_init_array(JSON_Value **out) {
  JSON_Value *val = NULL;
  JSON_Array *arr = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  rc = cdd_json_alloc_fn(sizeof(JSON_Value), (void **)&val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_alloc_fn(sizeof(JSON_Array), (void **)&arr);
  if (rc != CDD_C_SUCCESS) {
    return (cdd_c_error_t)((int)rc | (int)cdd_json_dealloc_free(val));
  }
  memset(val, 0, sizeof(JSON_Value));
  memset(arr, 0, sizeof(JSON_Array));
  val->type = JSONArray;
  val->array_val = arr;
  arr->wrapping_value = val;
  *out = val;
  return CDD_C_SUCCESS;
}

/* Initializes a JSONString value taking ownership of an allocated string. */
cdd_c_error_t cdd_json_value_init_string_no_copy_len(char *owned_str,
                                                     size_t str_len,
                                                     JSON_Value **out) {
  JSON_Value *val = NULL;
  cdd_c_error_t rc = cdd_json_alloc_fn(sizeof(JSON_Value), (void **)&val);
  if (rc != CDD_C_SUCCESS) {
    return (cdd_c_error_t)((int)rc | (int)cdd_json_dealloc_free(owned_str));
  }
  memset(val, 0, sizeof(JSON_Value));
  val->type = JSONString;
  val->string_val = owned_str;
  val->string_len = str_len;
  *out = val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_init_string_with_len(const char *str, size_t len,
                                                  JSON_Value **out) {
  char *copy = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (!str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_strndup(str, len, &copy);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_value_init_string_no_copy_len(copy, len, out);
}

cdd_c_error_t cdd_json_value_init_string(const char *str, JSON_Value **out) {
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (!str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  return cdd_json_value_init_string_with_len(str, strlen(str), out);
}

cdd_c_error_t cdd_json_value_get_string_len(const JSON_Value *val,
                                            size_t *out_len) {
  if (!val || !out_len || val->type != JSONString)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_len = val->string_len;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_init_number(double number, JSON_Value **out) {
  JSON_Value *val = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (number != number || (number * 0.0 != 0.0))
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_alloc_fn(sizeof(JSON_Value), (void **)&val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memset(val, 0, sizeof(JSON_Value));
  val->type = JSONNumber;
  val->number_val = number;
  val->num_kind = 0;
  *out = val;
  return CDD_C_SUCCESS;
}

/**
 * @brief Formats an unsigned 64-bit integer into a heap-allocated decimal
 * string.
 *
 * @param[in] uval Unsigned 64-bit integer.
 * @param[in] is_neg Non-zero to prefix with `-`.
 * @param[out] out_str Output heap-allocated decimal string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t cdd_json_strdup_u64(uint64_t uval, int is_neg,
                                         char **out_str) {
  char buf[32];
  char rev[32];
  size_t rlen = 0;
  size_t pos = 0;
  if (uval == 0) {
    rev[rlen++] = '0';
  } else {
    while (uval > 0) {
      rev[rlen++] = (char)('0' + (int)(uval % 10u));
      uval /= 10u;
    }
  }
  if (is_neg)
    buf[pos++] = '-';
  while (rlen > 0) {
    buf[pos++] = rev[--rlen];
  }
  buf[pos] = '\0';
  return cdd_json_strndup(buf, pos, out_str);
}

cdd_c_error_t cdd_json_value_init_int64(int64_t val, JSON_Value **out) {
  JSON_Value *jv = NULL;
  uint64_t mag;
  int is_neg = (val < 0);
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (is_neg) {
    mag = (uint64_t)(-(val + 1)) + 1u;
  } else {
    mag = (uint64_t)val;
  }
  rc = cdd_json_value_init_number((double)val, &jv);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_strdup_u64(mag, is_neg, &jv->raw_num_str);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, json_value_free(jv));
  }
  jv->int64_val = val;
  jv->uint64_val = is_neg ? 0u : (uint64_t)val;
  jv->int128_val.low = (uint64_t)val;
  jv->int128_val.high = is_neg ? -1 : 0;
  if (!is_neg) {
    jv->uint128_val.low = (uint64_t)val;
    jv->uint128_val.high = 0u;
  }
  jv->num_kind = 1;
  *out = jv;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_init_uint64(uint64_t val, JSON_Value **out) {
  JSON_Value *jv = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  rc = cdd_json_value_init_number((double)val, &jv);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_strdup_u64(val, 0, &jv->raw_num_str);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, json_value_free(jv));
  }
  jv->uint64_val = val;
  jv->int64_val = (int64_t)val;
  jv->uint128_val.low = val;
  jv->uint128_val.high = 0u;
  jv->int128_val.low = val;
  jv->int128_val.high = 0;
  jv->num_kind = 2;
  *out = jv;
  return CDD_C_SUCCESS;
}

/**
 * @brief Formats an unsigned 128-bit integer into a heap-allocated decimal
 * string.
 *
 * @param[in] uval Unsigned 128-bit integer.
 * @param[in] is_neg Non-zero to prefix with `-`.
 * @param[out] out_str Output heap-allocated decimal string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t cdd_json_strdup_u128(cdd_uint128_t uval, int is_neg,
                                          char **out_str) {
  char buf[48];
  char rev[48];
  size_t rlen = 0;
  size_t pos = 0;
  if (uval.high == 0u && uval.low == 0u) {
    rev[rlen++] = '0';
  } else {
    while (uval.high != 0u || uval.low != 0u) {
      cdd_uint128_t q;
      uint64_t r = 0u;
      int bit_i;
      q.low = 0u;
      q.high = 0u;
      for (bit_i = 127; bit_i >= 0; --bit_i) {
        uint64_t bit;
        r <<= 1u;
        if (bit_i >= 64) {
          bit = (uval.high >> (unsigned int)(bit_i - 64)) & 1u;
        } else {
          bit = (uval.low >> (unsigned int)bit_i) & 1u;
        }
        r |= bit;
        if (r >= 10u) {
          r -= 10u;
          if (bit_i >= 64) {
            q.high |= (((uint64_t)1u) << (unsigned int)(bit_i - 64));
          } else {
            q.low |= (((uint64_t)1u) << (unsigned int)bit_i);
          }
        }
      }
      rev[rlen++] = (char)('0' + (int)r);
      uval = q;
    }
  }
  if (is_neg)
    buf[pos++] = '-';
  while (rlen > 0) {
    buf[pos++] = rev[--rlen];
  }
  buf[pos] = '\0';
  return cdd_json_strndup(buf, pos, out_str);
}

cdd_c_error_t cdd_json_value_init_int128(cdd_int128_t val, JSON_Value **out) {
  JSON_Value *jv = NULL;
  cdd_uint128_t mag;
  double p2_32 = 4294967296.0;
  double p2_64 = p2_32 * p2_32;
  double dval;
  int is_neg = (val.high < 0);
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (is_neg) {
    uint64_t neg_lo = 0u - val.low;
    uint64_t borrow = (val.low | neg_lo) >> 63;
    mag.low = neg_lo;
    mag.high = 0u - (uint64_t)val.high - borrow;
  } else {
    mag.low = val.low;
    mag.high = (uint64_t)val.high;
  }
  dval = (double)mag.high * p2_64 + (double)mag.low;
  if (is_neg)
    dval = -dval;
  rc = cdd_json_value_init_number(dval, &jv);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_strdup_u128(mag, is_neg, &jv->raw_num_str);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, json_value_free(jv));
  }
  jv->int128_val = val;
  if (!is_neg) {
    jv->uint128_val = mag;
  }
  if ((val.high == 0 && (val.low & (((uint64_t)1u) << 63)) == 0) ||
      (val.high == -1 && (val.low & (((uint64_t)1u) << 63)) != 0)) {
    jv->int64_val = (int64_t)val.low;
    jv->uint64_val = is_neg ? 0u : val.low;
    jv->num_kind = 1;
  } else if (val.high == 0) {
    jv->uint64_val = val.low;
    jv->int64_val = (int64_t)val.low;
    jv->num_kind = 2;
  } else {
    jv->num_kind = 3;
  }
  *out = jv;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_init_uint128(cdd_uint128_t val, JSON_Value **out) {
  JSON_Value *jv = NULL;
  double dval;
  double p2_32 = 4294967296.0;
  double p2_64 = p2_32 * p2_32;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  dval = (double)val.high * p2_64 + (double)val.low;
  rc = cdd_json_value_init_number(dval, &jv);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_strdup_u128(val, 0, &jv->raw_num_str);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, json_value_free(jv));
  }
  jv->uint128_val = val;
  jv->int128_val.low = val.low;
  jv->int128_val.high = (int64_t)val.high;
  if (val.high == 0) {
    uint64_t max_i64 =
        (((uint64_t)0x7fffffffUL) << 32) | (uint64_t)0xffffffffUL;
    jv->uint64_val = val.low;
    jv->int64_val = (int64_t)val.low;
    jv->num_kind = (val.low <= max_i64) ? 1 : 2;
  } else {
    jv->num_kind = 4;
  }
  *out = jv;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_get_int64(const JSON_Value *val, int64_t *out) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!val || !out || val->type != JSONNumber)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (val->num_kind == 1) {
    *out = val->int64_val;
    return CDD_C_SUCCESS;
  }
  if (val->num_kind == 2) {
    uint64_t max_i64 =
        (((uint64_t)0x7fffffffUL) << 32) | (uint64_t)0xffffffffUL;
    if (val->uint64_val > max_i64)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    *out = (int64_t)val->uint64_val;
    return CDD_C_SUCCESS;
  }
  if (val->num_kind == 3 || val->num_kind == 4)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = (int64_t)val->number_val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_get_uint64(const JSON_Value *val, uint64_t *out) {
  if (!val || !out || val->type != JSONNumber)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (val->num_kind == 2) {
    *out = val->uint64_val;
    return CDD_C_SUCCESS;
  }
  if (val->num_kind == 1) {
    if (val->int64_val < 0)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    *out = (uint64_t)val->int64_val;
    return CDD_C_SUCCESS;
  }
  if (val->num_kind == 3 || val->num_kind == 4)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (val->number_val < 0.0)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = (uint64_t)val->number_val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_get_int128(const JSON_Value *val,
                                        cdd_int128_t *out) {
  if (!val || !out || val->type != JSONNumber)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (val->num_kind == 3) {
    *out = val->int128_val;
    return CDD_C_SUCCESS;
  }
  if (val->num_kind == 1) {
    out->low = (uint64_t)val->int64_val;
    out->high = (val->int64_val < 0) ? -1 : 0;
    return CDD_C_SUCCESS;
  }
  if (val->num_kind == 2) {
    out->low = val->uint64_val;
    out->high = 0;
    return CDD_C_SUCCESS;
  }
  if (val->num_kind == 4) {
    if ((val->uint128_val.high & (((uint64_t)1u) << 63)) != 0)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    out->low = val->uint128_val.low;
    out->high = (int64_t)val->uint128_val.high;
    return CDD_C_SUCCESS;
  }
  return cdd_json_double_to_i128(val->number_val, out);
}

cdd_c_error_t cdd_json_value_get_uint128(const JSON_Value *val,
                                         cdd_uint128_t *out) {
  double p2_32 = 4294967296.0;
  double p2_64 = p2_32 * p2_32;
  uint64_t hi;
  if (!val || !out || val->type != JSONNumber)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (val->num_kind == 4) {
    *out = val->uint128_val;
    return CDD_C_SUCCESS;
  }
  if (val->num_kind == 2) {
    out->low = val->uint64_val;
    out->high = 0u;
    return CDD_C_SUCCESS;
  }
  if (val->num_kind == 1) {
    if (val->int64_val < 0)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    out->low = (uint64_t)val->int64_val;
    out->high = 0u;
    return CDD_C_SUCCESS;
  }
  if (val->num_kind == 3) {
    if (val->int128_val.high < 0)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    out->low = val->int128_val.low;
    out->high = (uint64_t)val->int128_val.high;
    return CDD_C_SUCCESS;
  }
  if (val->number_val < 0.0)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  hi = (uint64_t)(val->number_val / p2_64);
  out->high = hi;
  out->low = (uint64_t)(val->number_val - ((double)hi * p2_64));
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_init_boolean(int boolean, JSON_Value **out) {
  JSON_Value *val = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  rc = cdd_json_alloc_fn(sizeof(JSON_Value), (void **)&val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memset(val, 0, sizeof(JSON_Value));
  val->type = JSONBoolean;
  val->boolean_val = boolean ? 1 : 0;
  *out = val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_init_null(JSON_Value **out) {
  JSON_Value *val = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  rc = cdd_json_alloc_fn(sizeof(JSON_Value), (void **)&val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memset(val, 0, sizeof(JSON_Value));
  val->type = JSONNull;
  *out = val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_free(JSON_Value *val) {
  JSON_Value *stack;
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (!val)
    return CDD_C_SUCCESS;
  val->parent = NULL;
  stack = val;
  while (stack) {
    JSON_Value *cur = stack;
    stack = cur->parent;
    if (cur->type == JSONString) {
      rc = cdd_json_dealloc_free(cur->string_val);
    } else if (cur->type == JSONNumber) {
      if (cur->raw_num_str)
        rc = cdd_json_dealloc_free(cur->raw_num_str);
    } else if (cur->type == JSONObject) {
      JSON_Object *obj = cur->object_val;
      for (i = 0; i < obj->count; ++i) {
        rc = cdd_json_dealloc_free(obj->names[i]);
        obj->values[i]->parent = stack;
        stack = obj->values[i];
      }
      if (obj->names) {
        rc = cdd_json_dealloc_free((void *)obj->names);
        rc = cdd_json_dealloc_free((void *)obj->name_lens);
        rc = cdd_json_dealloc_free((void *)obj->values);
      }
      if (obj->hash_buckets)
        rc = cdd_json_dealloc_free((void *)obj->hash_buckets);
      rc = cdd_json_dealloc_free(obj);
    } else if (cur->type == JSONArray) {
      JSON_Array *arr = cur->array_val;
      for (i = 0; i < arr->count; ++i) {
        arr->items[i]->parent = stack;
        stack = arr->items[i];
      }
      if (arr->items)
        rc = cdd_json_dealloc_free((void *)arr->items);
      rc = cdd_json_dealloc_free(arr);
    }
    rc = cdd_json_dealloc_free(cur);
  }
  return rc;
}

cdd_c_error_t json_value_free(JSON_Value *val) {
  return cdd_json_value_free(val);
}

cdd_c_error_t cdd_json_free_serialized_string(char *str) {
  if (str)
    return cdd_json_dealloc_free(str);
  return CDD_C_SUCCESS;
}

cdd_c_error_t json_free_serialized_string(char *str) {
  return cdd_json_free_serialized_string(str);
}

cdd_c_error_t cdd_json_value_get_type(const JSON_Value *val,
                                      JSON_Value_Type *out_type) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!val || !out_type)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_type = val->type;
  return CDD_C_SUCCESS;
}

JSON_Value_Type json_value_get_type(const JSON_Value *val) {
  return val ? val->type : JSONError;
}

cdd_c_error_t cdd_json_value_get_boolean(const JSON_Value *val, int *out_bool) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!val || !out_bool || val->type != JSONBoolean)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_bool = val->boolean_val ? 1 : 0;
  return CDD_C_SUCCESS;
}

cdd_json_bool_t json_value_get_boolean(const JSON_Value *val) {
  if (!val || val->type != JSONBoolean)
    return CDD_JSON_ERR_BOOL;
  return val->boolean_val ? CDD_JSON_TRUE : CDD_JSON_FALSE;
}

cdd_c_error_t cdd_json_value_get_number(const JSON_Value *val,
                                        double *out_num) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!val || !out_num || val->type != JSONNumber)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_num = val->number_val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_get_object(const JSON_Value *val,
                                        JSON_Object **out_obj) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_obj)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_obj = NULL;
  if (!val || val->type != JSONObject)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_obj = val->object_val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_get_array(const JSON_Value *val,
                                       JSON_Array **out_arr) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_arr)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_arr = NULL;
  if (!val || val->type != JSONArray)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_arr = val->array_val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_get_string(const JSON_Value *val,
                                        const char **out_str) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_str = NULL;
  if (!val || val->type != JSONString)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_str = val->string_val;
  return CDD_C_SUCCESS;
}

/**
 * @brief Explicit worklist frame for iterative JSON structural equality.
 */
struct cdd_json_eq_frame {
  /** @brief Left container value at this nesting level. */
  const JSON_Value *a;
  /** @brief Right container value at this nesting level. */
  const JSON_Value *b;
  /** @brief Next child index to compare. */
  size_t idx;
};

/**
 * @brief Pushes a container pair onto the iterative equality worklist.
 *
 * @param[in,out] stack_ptr Pointer to active frame array (inline or heap).
 * @param[in] inline_base Base address of inline stack buffer.
 * @param[in,out] cap_ptr Pointer to frame array capacity.
 * @param[in,out] sp_ptr Pointer to active stack depth.
 * @param[in] a Left container node.
 * @param[in] b Right container node.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t cdd_json_eq_push(struct cdd_json_eq_frame **stack_ptr,
                                      struct cdd_json_eq_frame *inline_base,
                                      size_t *cap_ptr, size_t *sp_ptr,
                                      const JSON_Value *a,
                                      const JSON_Value *b) {
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (*sp_ptr >= *cap_ptr) {
    size_t ncap = *cap_ptr * 2;
    struct cdd_json_eq_frame *nstack = NULL;
    rc = cdd_json_alloc_fn(ncap * sizeof(struct cdd_json_eq_frame),
                           (void **)&nstack);
    if (rc != CDD_C_SUCCESS)
      return rc;
    memcpy(nstack, *stack_ptr, *sp_ptr * sizeof(struct cdd_json_eq_frame));
    if (*stack_ptr != inline_base) {
      rc = cdd_json_dealloc_free(*stack_ptr);
    }
    *stack_ptr = nstack;
    *cap_ptr = ncap;
  }
  (*stack_ptr)[*sp_ptr].a = a;
  (*stack_ptr)[*sp_ptr].b = b;
  (*stack_ptr)[*sp_ptr].idx = 0;
  (*sp_ptr)++;
  return rc;
}

/**
 * @brief Compares two JSON_Value nodes shallowly without recursing into
 * children.
 *
 * @param[in] a First value.
 * @param[in] b Second value.
 * @param[out] out_eq Output 1 if shallowly equal, 0 otherwise.
 * @param[out] out_descend Output 1 if container children must be compared.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cdd_json_eq_node_shallow(const JSON_Value *a,
                                              const JSON_Value *b, int *out_eq,
                                              int *out_descend) {
  *out_eq = 0;
  *out_descend = 0;
  if (a == b) {
    *out_eq = (a != NULL) ? 1 : 0;
    return CDD_C_SUCCESS;
  }
  if (!b || a->type != b->type)
    return CDD_C_SUCCESS;
  switch (a->type) {
  case JSONNull:
    *out_eq = 1;
    break;
  case JSONBoolean:
    *out_eq = ((a->boolean_val ? 1 : 0) == (b->boolean_val ? 1 : 0)) ? 1 : 0;
    break;
  case JSONNumber:
    if (a->raw_num_str && b->raw_num_str &&
        strcmp(a->raw_num_str, b->raw_num_str) == 0) {
      *out_eq = 1;
    } else {
      *out_eq = (a->number_val == b->number_val) ? 1 : 0;
    }
    break;
  case JSONString:
    if (a->string_len == b->string_len &&
        memcmp(a->string_val, b->string_val, a->string_len) == 0) {
      *out_eq = 1;
    }
    break;
  case JSONArray:
    if (a->array_val->count == b->array_val->count) {
      *out_eq = 1;
      *out_descend = (a->array_val->count > 0) ? 1 : 0;
    }
    break;
  case JSONObject:
    if (a->object_val->count == b->object_val->count) {
      *out_eq = 1;
      *out_descend = (a->object_val->count > 0) ? 1 : 0;
    }
    break;
  default:
    break;
  }
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_equals(const JSON_Value *a, const JSON_Value *b,
                                    int *out_eq) {
  struct cdd_json_eq_frame inline_frames[32];
  struct cdd_json_eq_frame *stack = inline_frames;
  size_t cap = sizeof(inline_frames) / sizeof(inline_frames[0]);
  size_t sp = 0;
  int node_eq = 0;
  int descend = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t rc_get = CDD_C_SUCCESS;
  cdd_c_error_t rc_ign = CDD_C_SUCCESS;

  if (!out_eq)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_eq = 0;
  rc = cdd_json_eq_node_shallow(a, b, &node_eq, &descend);
  if (!node_eq || !descend) {
    *out_eq = node_eq;
    return rc;
  }
  inline_frames[0].a = a;
  inline_frames[0].b = b;
  inline_frames[0].idx = 0;
  sp = 1;

  while (sp > 0) {
    struct cdd_json_eq_frame *top = &stack[sp - 1];
    int is_arr = (top->a->type == JSONArray);
    size_t cnt = is_arr ? top->a->array_val->count : top->a->object_val->count;
    const JSON_Value *child_a = NULL;
    const JSON_Value *child_b = NULL;

    if (top->idx >= cnt) {
      sp--;
      continue;
    }
    if (sp > CDD_JSON_MAX_DEPTH) {
      rc = CDD_C_ERROR_PARSE;
      goto cleanup;
    }
    if (is_arr) {
      child_a = top->a->array_val->items[top->idx];
      child_b = top->b->array_val->items[top->idx];
    } else {
      JSON_Value *b_found = NULL;
      size_t klen = top->a->object_val->name_lens[top->idx];
      rc_get = cdd_json_object_getn_value(top->b->object_val,
                                          top->a->object_val->names[top->idx],
                                          klen, &b_found);
      if (rc_get == CDD_C_SUCCESS) {
        child_a = top->a->object_val->values[top->idx];
        child_b = b_found;
        goto compare_children;
      }
      rc_get = CDD_C_SUCCESS;
      goto cleanup;
    }
  compare_children:
    top->idx++;
    rc = cdd_json_eq_node_shallow(child_a, child_b, &node_eq, &descend);
    if (!node_eq) {
      goto cleanup;
    }
    if (descend) {
      rc = cdd_json_eq_push(&stack, inline_frames, &cap, &sp, child_a, child_b);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }
  *out_eq = 1;

cleanup:
  if (stack != inline_frames) {
    rc_ign = cdd_json_dealloc_free(stack);
  }
  return cdd_c_keep_err(rc, cdd_c_keep_err(rc_get, rc_ign));
}

cdd_json_bool_t json_value_equals(const JSON_Value *a, const JSON_Value *b) {
  int eq = 0;
  return (cdd_json_value_equals(a, b, &eq) == CDD_C_SUCCESS && eq)
             ? CDD_JSON_TRUE
             : CDD_JSON_FALSE;
}

cdd_c_error_t cdd_json_validate(const JSON_Value *schema,
                                const JSON_Value *value) {
  size_t i;
  if (!schema || !value)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (schema->type == JSONNull)
    return CDD_C_SUCCESS;
  if (schema->type != value->type)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (schema->type == JSONArray) {
    if (schema->array_val->count == 0)
      return CDD_C_SUCCESS;
    for (i = 0; i < value->array_val->count; ++i) {
      cdd_c_error_t rc = cdd_json_validate(schema->array_val->items[0],
                                           value->array_val->items[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    return CDD_C_SUCCESS;
  }
  if (schema->type == JSONObject) {
    for (i = 0; i < schema->object_val->count; ++i) {
      JSON_Value *v_child = NULL;
      cdd_c_error_t rc;
      size_t klen = schema->object_val->name_lens[i];
      rc = cdd_json_object_getn_value(
          value->object_val, schema->object_val->names[i], klen, &v_child);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT, rc);
      }
      rc = cdd_json_validate(schema->object_val->values[i], v_child);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    return CDD_C_SUCCESS;
  }
  return CDD_C_SUCCESS;
}

JSON_Status json_validate(const JSON_Value *schema, const JSON_Value *value) {
  return (cdd_json_validate(schema, value) == CDD_C_SUCCESS) ? JSONSuccess
                                                             : JSONFailure;
}

/**
 * @brief Allocates a shallow copy of a single `JSON_Value` node (initializing
 * empty `JSONArray` / `JSONObject` shells for containers).
 *
 * @param[in] val Source JSON_Value node.
 * @param[out] out Output shallow-copied JSON_Value node.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_copy_node_shallow(const JSON_Value *val,
                                                JSON_Value **out) {
  JSON_Value *copy = NULL;
  cdd_c_error_t rc;
  switch (val->type) {
  case JSONNull: {
    rc = cdd_json_value_init_null(&copy);
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case JSONBoolean: {
    rc = cdd_json_value_init_boolean(val->boolean_val, &copy);
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case JSONNumber: {
    rc = cdd_json_value_init_number(val->number_val, &copy);
    if (rc != CDD_C_SUCCESS)
      return rc;
    copy->int64_val = val->int64_val;
    copy->uint64_val = val->uint64_val;
    copy->int128_val = val->int128_val;
    copy->uint128_val = val->uint128_val;
    copy->num_kind = val->num_kind;
    if (val->raw_num_str) {
      rc = cdd_json_strndup(val->raw_num_str, strlen(val->raw_num_str),
                            &copy->raw_num_str);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_json_value_free(copy));
      }
    }
    break;
  }
  case JSONString: {
    rc = cdd_json_value_init_string_with_len(val->string_val, val->string_len,
                                             &copy);
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case JSONArray: {
    rc = cdd_json_value_init_array(&copy);
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  case JSONObject: {
    rc = cdd_json_value_init_object(&copy);
    if (rc != CDD_C_SUCCESS)
      return rc;
    break;
  }
  default:
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  copy->src_line = val->src_line;
  copy->src_col = val->src_col;
  copy->src_offset = val->src_offset;
  *out = copy;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_value_deep_copy(const JSON_Value *val,
                                       JSON_Value **out) {
  JSON_Value *root_copy = NULL;
  const JSON_Value *cur_src;
  JSON_Value *cur_dst;
  size_t depth = 0;
  cdd_c_error_t rc;

  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (!val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_copy_node_shallow(val, &root_copy);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (val->type != JSONArray && val->type != JSONObject) {
    *out = root_copy;
    return CDD_C_SUCCESS;
  }

  cur_src = val;
  cur_dst = root_copy;
  for (;;) {
    int is_arr = (cur_src->type == JSONArray);
    size_t cnt =
        is_arr ? cur_src->array_val->count : cur_src->object_val->count;
    size_t idx =
        is_arr ? cur_dst->array_val->count : cur_dst->object_val->count;
    const JSON_Value *child_src;
    JSON_Value *child_copy = NULL;

    if (idx >= cnt) {
      if (depth == 0)
        break;
      cur_src = cur_src->parent;
      cur_dst = cur_dst->parent;
      depth--;
      continue;
    }
    if (depth + 1 > CDD_JSON_MAX_DEPTH) {
      return cdd_c_keep_err(CDD_C_ERROR_PARSE, cdd_json_value_free(root_copy));
    }
    child_src = is_arr ? cur_src->array_val->items[idx]
                       : cur_src->object_val->values[idx];
    rc = cdd_json_copy_node_shallow(child_src, &child_copy);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_value_free(root_copy));
    }
    if (is_arr) {
      rc = cdd_json_array_append_value(cur_dst->array_val, child_copy);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc,
                              cdd_c_keep_err(cdd_json_value_free(child_copy),
                                             cdd_json_value_free(root_copy)));
      }
    } else {
      rc = cdd_json_object_setn_value(
          cur_dst->object_val, cur_src->object_val->names[idx],
          cur_src->object_val->name_lens[idx], child_copy);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc,
                              cdd_c_keep_err(cdd_json_value_free(child_copy),
                                             cdd_json_value_free(root_copy)));
      }
    }
    if (child_src->type == JSONArray || child_src->type == JSONObject) {
      cur_src = child_src;
      cur_dst = child_copy;
      depth++;
    }
  }

  *out = root_copy;
  return CDD_C_SUCCESS;
}
