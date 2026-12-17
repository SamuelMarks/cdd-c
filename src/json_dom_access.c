/**
 * @file json_dom_access.c
 * @brief JSON Object and JSON Array property/element accessors, dot-notation
 * helpers, and mutators.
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
 * @brief Rebuilds the open-addressing hash index of a JSON_Object.
 *
 * @param[in,out] obj Object whose hash index should be rebuilt.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cdd_json_object_rebuild_hash(JSON_Object *obj) {
  size_t i;
  size_t target_cap = 16;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t rc_dom = CDD_C_SUCCESS;
  if (obj->count < 8) {
    return CDD_C_SUCCESS;
  }
  while (target_cap < obj->count * 2) {
    target_cap *= 2;
  }
  if (target_cap > obj->hash_cap) {
    size_t *new_buckets = NULL;
    rc = cdd_json_alloc_fn(target_cap * sizeof(size_t), (void **)&new_buckets);
    if (rc == CDD_C_SUCCESS) {
      if (obj->hash_buckets) {
        rc_dom = cdd_json_dealloc_free((void *)obj->hash_buckets);
      }
      obj->hash_buckets = new_buckets;
      obj->hash_cap = target_cap;
      goto fill_buckets;
    }
    if (obj->hash_buckets) {
      rc_dom = cdd_json_dealloc_free((void *)obj->hash_buckets);
      obj->hash_buckets = NULL;
    }
    obj->hash_cap = 0;
    return rc_dom;
  }
fill_buckets:
  memset(obj->hash_buckets, 0, obj->hash_cap * sizeof(size_t));
  for (i = 0; i < obj->count; ++i) {
    size_t klen = obj->name_lens[i];
    size_t h = 2166136261u;
    size_t hi;
    size_t slot;
    for (hi = 0; hi < klen; ++hi) {
      h = (h ^ (size_t)(unsigned char)obj->names[i][hi]) * 16777619u;
    }
    slot = h & (obj->hash_cap - 1);
    while (obj->hash_buckets[slot] != 0) {
      slot = (slot + 1) & (obj->hash_cap - 1);
    }
    obj->hash_buckets[slot] = i + 1;
  }
  return cdd_c_keep_err(rc, rc_dom);
}

/* Looks up a child value by key in a JSON_Object with explicit key length. */
cdd_c_error_t cdd_json_object_getn_value(const JSON_Object *obj,
                                         const char *name, size_t name_len,
                                         JSON_Value **out) {
  size_t i;
  *out = NULL;
  if (obj->count >= 8 && obj->hash_buckets) {
    size_t h = 2166136261u;
    size_t hi;
    size_t slot;
    for (hi = 0; hi < name_len; ++hi) {
      h = (h ^ (size_t)(unsigned char)name[hi]) * 16777619u;
    }
    slot = h & (obj->hash_cap - 1);
    while (obj->hash_buckets[slot] != 0) {
      size_t idx = obj->hash_buckets[slot] - 1;
      size_t klen = obj->name_lens[idx];
      if (klen == name_len && memcmp(obj->names[idx], name, name_len) == 0) {
        *out = obj->values[idx];
        return CDD_C_SUCCESS;
      }
      slot = (slot + 1) & (obj->hash_cap - 1);
    }
    return CDD_C_ERROR_NOT_FOUND;
  }
  for (i = 0; i < obj->count; ++i) {
    size_t klen = obj->name_lens[i];
    if (klen == name_len && memcmp(obj->names[i], name, name_len) == 0) {
      *out = obj->values[i];
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_ERROR_NOT_FOUND;
}

cdd_c_error_t cdd_json_object_get_value(const JSON_Object *obj,
                                        const char *name, JSON_Value **out) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (!obj || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  return cdd_json_object_getn_value(obj, name, strlen(name), out);
}

cdd_c_error_t cdd_json_object_get_string(const JSON_Object *obj,
                                         const char *name, const char **out) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  rc = cdd_json_object_get_value(obj, name, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (v->type != JSONString)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = v->string_val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_object_get_object(const JSON_Object *obj,
                                         const char *name, JSON_Object **out) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  rc = cdd_json_object_get_value(obj, name, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (v->type != JSONObject)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = v->object_val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_object_get_array(const JSON_Object *obj,
                                        const char *name, JSON_Array **out) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  rc = cdd_json_object_get_value(obj, name, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (v->type != JSONArray)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = v->array_val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_object_get_boolean(const JSON_Object *obj,
                                          const char *name, int *out_bool) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out_bool)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_object_get_value(obj, name, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_value_get_boolean(v, out_bool);
}

cdd_c_error_t cdd_json_object_get_number(const JSON_Object *obj,
                                         const char *name, double *out_num) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out_num)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_object_get_value(obj, name, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_value_get_number(v, out_num);
}

cdd_c_error_t cdd_json_object_get_int64(const JSON_Object *obj,
                                        const char *name, int64_t *out) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_object_get_value(obj, name, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_value_get_int64(v, out);
}

cdd_c_error_t cdd_json_object_get_uint64(const JSON_Object *obj,
                                         const char *name, uint64_t *out) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_object_get_value(obj, name, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_value_get_uint64(v, out);
}

cdd_c_error_t cdd_json_object_get_int128(const JSON_Object *obj,
                                         const char *name, cdd_int128_t *out) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_object_get_value(obj, name, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_value_get_int128(v, out);
}

cdd_c_error_t cdd_json_object_get_uint128(const JSON_Object *obj,
                                          const char *name,
                                          cdd_uint128_t *out) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_object_get_value(obj, name, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_value_get_uint128(v, out);
}

cdd_c_error_t cdd_json_object_get_count(const JSON_Object *obj,
                                        size_t *out_count) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!obj || !out_count)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_count = obj->count;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_object_get_name(const JSON_Object *obj, size_t idx,
                                       const char **out_name) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!obj || !out_name || idx >= obj->count)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_name = obj->names[idx];
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_object_get_value_at(const JSON_Object *obj, size_t idx,
                                           JSON_Value **out_val) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!obj || !out_val || idx >= obj->count)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_val = obj->values[idx];
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_object_dotget_value(const JSON_Object *obj,
                                           const char *name, JSON_Value **out) {
  const char *dot;
  JSON_Value *next_val = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out = NULL;
  if (!obj || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  dot = strchr(name, 46);
  if (!dot) {
    return cdd_json_object_get_value(obj, name, out);
  }
  rc = cdd_json_object_getn_value(obj, name, (size_t)(dot - name), &next_val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (next_val->type != JSONObject)
    return CDD_C_ERROR_NOT_FOUND;
  return cdd_json_object_dotget_value(next_val->object_val, dot + 1, out);
}

cdd_c_error_t cdd_json_object_dothas_value(const JSON_Object *obj,
                                           const char *name, int *out_has) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out_has)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_has = 0;
  rc = cdd_json_object_dotget_value(obj, name, &v);
  if (rc != CDD_C_SUCCESS)
    return (CDD_C_ERROR_NOT_FOUND == rc) ? CDD_C_SUCCESS : rc;
  *out_has = 1;
  return CDD_C_SUCCESS;
}

cdd_json_bool_t json_object_dothas_value(const JSON_Object *obj,
                                         const char *name) {
  int has = 0;
  return (cdd_json_object_dothas_value(obj, name, &has) == CDD_C_SUCCESS && has)
             ? CDD_JSON_TRUE
             : CDD_JSON_FALSE;
}

cdd_json_bool_t json_object_get_boolean(const JSON_Object *obj,
                                        const char *name) {
  JSON_Value *v = NULL;
  return (cdd_json_object_get_value(obj, name, &v) == CDD_C_SUCCESS)
             ? json_value_get_boolean(v)
             : CDD_JSON_ERR_BOOL;
}

cdd_c_error_t cdd_json_object_has_value(const JSON_Object *obj,
                                        const char *name, int *out_has) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out_has)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_has = 0;
  rc = cdd_json_object_get_value(obj, name, &v);
  if (rc != CDD_C_SUCCESS)
    return (CDD_C_ERROR_NOT_FOUND == rc) ? CDD_C_SUCCESS : rc;
  *out_has = 1;
  return CDD_C_SUCCESS;
}

cdd_json_bool_t json_object_has_value(const JSON_Object *obj,
                                      const char *name) {
  JSON_Value *v = NULL;
  return (cdd_json_object_get_value(obj, name, &v) == CDD_C_SUCCESS)
             ? CDD_JSON_TRUE
             : CDD_JSON_FALSE;
}

cdd_c_error_t cdd_json_object_has_value_of_type(const JSON_Object *obj,
                                                const char *name,
                                                JSON_Value_Type type,
                                                int *out_has) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out_has)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_has = 0;
  rc = cdd_json_object_get_value(obj, name, &v);
  if (rc != CDD_C_SUCCESS)
    return (CDD_C_ERROR_NOT_FOUND == rc) ? CDD_C_SUCCESS : rc;
  *out_has = (v->type == type) ? 1 : 0;
  return CDD_C_SUCCESS;
}

cdd_json_bool_t json_object_has_value_of_type(const JSON_Object *obj,
                                              const char *name,
                                              JSON_Value_Type type) {
  JSON_Value *v = NULL;
  return (cdd_json_object_get_value(obj, name, &v) == CDD_C_SUCCESS &&
          v->type == type)
             ? CDD_JSON_TRUE
             : CDD_JSON_FALSE;
}

cdd_c_error_t cdd_json_array_get_count(const JSON_Array *arr,
                                       size_t *out_count) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!arr || !out_count)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_count = arr->count;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_array_get_value(const JSON_Array *arr, size_t idx,
                                       JSON_Value **out_val) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!arr || !out_val || idx >= arr->count)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_val = arr->items[idx];
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_array_get_string(const JSON_Array *arr, size_t idx,
                                        const char **out_str) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out_str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_str = NULL;
  rc = cdd_json_array_get_value(arr, idx, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (v->type != JSONString)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_str = v->string_val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_array_get_object(const JSON_Array *arr, size_t idx,
                                        JSON_Object **out_obj) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out_obj)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_obj = NULL;
  rc = cdd_json_array_get_value(arr, idx, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (v->type != JSONObject)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_obj = v->object_val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_array_get_array(const JSON_Array *arr, size_t idx,
                                       JSON_Array **out_arr) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out_arr)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_arr = NULL;
  rc = cdd_json_array_get_value(arr, idx, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (v->type != JSONArray)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_arr = v->array_val;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_array_get_number(const JSON_Array *arr, size_t idx,
                                        double *out_num) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out_num)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_array_get_value(arr, idx, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_value_get_number(v, out_num);
}

cdd_c_error_t cdd_json_array_get_boolean(const JSON_Array *arr, size_t idx,
                                         int *out_bool) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out_bool)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_array_get_value(arr, idx, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_value_get_boolean(v, out_bool);
}

cdd_json_bool_t json_array_get_boolean(const JSON_Array *arr, size_t idx) {
  if (!arr || idx >= arr->count)
    return CDD_JSON_ERR_BOOL;
  return json_value_get_boolean(arr->items[idx]);
}

cdd_c_error_t cdd_json_array_get_int64(const JSON_Array *arr, size_t idx,
                                       int64_t *out) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_array_get_value(arr, idx, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_value_get_int64(v, out);
}

cdd_c_error_t cdd_json_array_get_uint64(const JSON_Array *arr, size_t idx,
                                        uint64_t *out) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_array_get_value(arr, idx, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_value_get_uint64(v, out);
}

cdd_c_error_t cdd_json_array_get_int128(const JSON_Array *arr, size_t idx,
                                        cdd_int128_t *out) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_array_get_value(arr, idx, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_value_get_int128(v, out);
}

cdd_c_error_t cdd_json_array_get_uint128(const JSON_Array *arr, size_t idx,
                                         cdd_uint128_t *out) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!out)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_array_get_value(arr, idx, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_value_get_uint128(v, out);
}

/**
 * @brief Expands a JSON_Object internal arrays to new_cap.
 *
 * @param[in,out] obj Object to resize.
 * @param[in] new_cap Target capacity.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t cdd_json_object_resize(JSON_Object *obj, size_t new_cap) {
  char **new_names = NULL;
  size_t *new_lens = NULL;
  JSON_Value **new_vals = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t rc_dom = CDD_C_SUCCESS;
  rc = cdd_json_alloc_fn(new_cap * sizeof(char *), (void **)&new_names);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_alloc_fn(new_cap * sizeof(size_t), (void **)&new_lens);
  if (rc != CDD_C_SUCCESS) {
    return (cdd_c_error_t)((int)rc |
                           (int)cdd_json_dealloc_free((void *)new_names));
  }
  rc = cdd_json_alloc_fn(new_cap * sizeof(JSON_Value *), (void **)&new_vals);
  if (rc != CDD_C_SUCCESS) {
    return (cdd_c_error_t)((int)rc |
                           (int)cdd_json_dealloc_free((void *)new_names) |
                           (int)cdd_json_dealloc_free((void *)new_lens));
  }
  if (obj->count > 0) {
    memcpy((void *)new_names, (const void *)obj->names,
           obj->count * sizeof(char *));
    memcpy((void *)new_lens, (const void *)obj->name_lens,
           obj->count * sizeof(size_t));
    memcpy((void *)new_vals, (const void *)obj->values,
           obj->count * sizeof(JSON_Value *));
    rc_dom =
        (cdd_c_error_t)((int)rc_dom |
                        (int)cdd_json_dealloc_free((void *)obj->names) |
                        (int)cdd_json_dealloc_free((void *)obj->name_lens) |
                        (int)cdd_json_dealloc_free((void *)obj->values));
  }
  obj->names = new_names;
  obj->name_lens = new_lens;
  obj->values = new_vals;
  obj->capacity = new_cap;
  return rc_dom;
}

/* Sets a key-value pair in a JSON_Object with explicit key length. */
cdd_c_error_t cdd_json_object_setn_value(JSON_Object *obj, const char *name,
                                         size_t name_len, JSON_Value *val) {
  size_t i;
  char *key_copy = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t rc_dom = CDD_C_SUCCESS;
  if (val->parent != NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (obj->count >= 8 && obj->hash_buckets) {
    size_t h = 2166136261u;
    size_t hi;
    size_t slot;
    for (hi = 0; hi < name_len; ++hi) {
      h = (h ^ (size_t)(unsigned char)name[hi]) * 16777619u;
    }
    slot = h & (obj->hash_cap - 1);
    while (obj->hash_buckets[slot] != 0) {
      size_t idx = obj->hash_buckets[slot] - 1;
      size_t klen = obj->name_lens[idx];
      if (klen == name_len && memcmp(obj->names[idx], name, name_len) == 0) {
        rc_dom = cdd_json_value_free(obj->values[idx]);
        val->parent = obj->wrapping_value;
        obj->values[idx] = val;
        return rc_dom;
      }
      slot = (slot + 1) & (obj->hash_cap - 1);
    }
  } else {
    for (i = 0; i < obj->count; ++i) {
      size_t klen = obj->name_lens[i];
      if (klen == name_len && memcmp(obj->names[i], name, name_len) == 0) {
        rc_dom = cdd_json_value_free(obj->values[i]);
        val->parent = obj->wrapping_value;
        obj->values[i] = val;
        return rc_dom;
      }
    }
  }
  if (obj->count >= obj->capacity) {
    size_t ncap =
        (obj->capacity == 0) ? CDD_JSON_INIT_CAP : (obj->capacity * 2);
    rc = cdd_json_object_resize(obj, ncap);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  rc = cdd_json_strndup(name, name_len, &key_copy);
  if (rc != CDD_C_SUCCESS)
    return rc;
  obj->names[obj->count] = key_copy;
  obj->name_lens[obj->count] = name_len;
  val->parent = obj->wrapping_value;
  obj->values[obj->count] = val;
  obj->count++;
  if (obj->count >= 8) {
    if (obj->hash_buckets && obj->hash_cap >= obj->count * 2) {
      size_t h = 2166136261u;
      size_t hi;
      size_t slot;
      for (hi = 0; hi < name_len; ++hi) {
        h = (h ^ (size_t)(unsigned char)name[hi]) * 16777619u;
      }
      slot = h & (obj->hash_cap - 1);
      while (obj->hash_buckets[slot] != 0) {
        slot = (slot + 1) & (obj->hash_cap - 1);
      }
      obj->hash_buckets[slot] = obj->count;
    } else {
      return cdd_json_object_rebuild_hash(obj);
    }
  }
  return rc_dom;
}

cdd_c_error_t cdd_json_object_set_value(JSON_Object *obj, const char *name,
                                        JSON_Value *val) {
  if (!obj || !name || !val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  return cdd_json_object_setn_value(obj, name, strlen(name), val);
}

JSON_Status json_object_set_value(JSON_Object *obj, const char *name,
                                  JSON_Value *val) {
  return (cdd_json_object_set_value(obj, name, val) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

/* Sets name to newly allocated val on obj, freeing val on failure. */
cdd_c_error_t cdd_json_object_set_owned(JSON_Object *obj, const char *name,
                                        JSON_Value *val) {
  cdd_c_error_t rc = cdd_json_object_setn_value(obj, name, strlen(name), val);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(val));
  }
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_object_set_string(JSON_Object *obj, const char *name,
                                         const char *str) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!obj || !name || !str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_string(str, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_object_set_owned(obj, name, v);
}

JSON_Status json_object_set_string(JSON_Object *obj, const char *name,
                                   const char *str) {
  return (cdd_json_object_set_string(obj, name, str) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_object_set_number(JSON_Object *obj, const char *name,
                                         double number) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!obj || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_number(number, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_object_set_owned(obj, name, v);
}

cdd_c_error_t cdd_json_object_set_int64(JSON_Object *obj, const char *name,
                                        int64_t val) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!obj || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_int64(val, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_object_set_owned(obj, name, v);
}

cdd_c_error_t cdd_json_object_set_uint64(JSON_Object *obj, const char *name,
                                         uint64_t val) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!obj || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_uint64(val, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_object_set_owned(obj, name, v);
}

cdd_c_error_t cdd_json_object_set_int128(JSON_Object *obj, const char *name,
                                         cdd_int128_t val) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!obj || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_int128(val, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_object_set_owned(obj, name, v);
}

cdd_c_error_t cdd_json_object_set_uint128(JSON_Object *obj, const char *name,
                                          cdd_uint128_t val) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!obj || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_uint128(val, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_object_set_owned(obj, name, v);
}

JSON_Status json_object_set_number(JSON_Object *obj, const char *name,
                                   double number) {
  return (cdd_json_object_set_number(obj, name, number) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_object_set_boolean(JSON_Object *obj, const char *name,
                                          int boolean) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!obj || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_boolean(boolean, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_object_set_owned(obj, name, v);
}

JSON_Status json_object_set_boolean(JSON_Object *obj, const char *name,
                                    int boolean) {
  return (cdd_json_object_set_boolean(obj, name, boolean) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_object_set_null(JSON_Object *obj, const char *name) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!obj || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_null(&v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_object_set_owned(obj, name, v);
}

JSON_Status json_object_set_null(JSON_Object *obj, const char *name) {
  return (cdd_json_object_set_null(obj, name) == CDD_C_SUCCESS) ? JSONSuccess
                                                                : JSONFailure;
}

cdd_c_error_t cdd_json_object_dotset_value(JSON_Object *obj, const char *name,
                                           JSON_Value *val) {
  const char *dot;
  JSON_Value *sub_val = NULL;
  JSON_Object *sub_obj = NULL;
  size_t prefix_len;
  cdd_c_error_t rc;
  if (!obj || !name || !val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  dot = strchr(name, 46);
  if (!dot) {
    return cdd_json_object_set_value(obj, name, val);
  }
  prefix_len = (size_t)(dot - name);
  rc = cdd_json_object_getn_value(obj, name, prefix_len, &sub_val);
  if (rc == CDD_C_SUCCESS) {
    if (sub_val->type == JSONObject) {
      return cdd_c_keep_err(
          rc, cdd_json_object_dotset_value(sub_val->object_val, dot + 1, val));
    }
  }
  {
    JSON_Value *new_obj_val = NULL;
    rc = cdd_json_value_init_object(&new_obj_val);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_json_object_setn_value(obj, name, prefix_len, new_obj_val);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_value_free(new_obj_val));
    }
    sub_obj = new_obj_val->object_val;
  }
  return cdd_json_object_dotset_value(sub_obj, dot + 1, val);
}

JSON_Status json_object_dotset_value(JSON_Object *obj, const char *name,
                                     JSON_Value *val) {
  return (cdd_json_object_dotset_value(obj, name, val) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

/**
 * @brief Dot-sets `name` to newly allocated `val` on `obj`, freeing `val` on
 * failure.
 *
 * @param[in,out] obj Target JSON_Object (non-NULL).
 * @param[in] name Dot-separated property path (non-NULL).
 * @param[in] val Newly initialized JSON_Value.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t cdd_json_object_dotset_owned(JSON_Object *obj,
                                                  const char *name,
                                                  JSON_Value *val) {
  cdd_c_error_t rc = cdd_json_object_dotset_value(obj, name, val);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(val));
  }
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_object_dotset_string(JSON_Object *obj, const char *name,
                                            const char *str) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!obj || !name || !str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_string(str, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_object_dotset_owned(obj, name, v);
}

JSON_Status json_object_dotset_string(JSON_Object *obj, const char *name,
                                      const char *str) {
  return (cdd_json_object_dotset_string(obj, name, str) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_object_dotset_number(JSON_Object *obj, const char *name,
                                            double number) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!obj || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_number(number, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_object_dotset_owned(obj, name, v);
}

JSON_Status json_object_dotset_number(JSON_Object *obj, const char *name,
                                      double number) {
  return (cdd_json_object_dotset_number(obj, name, number) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_object_dotset_boolean(JSON_Object *obj, const char *name,
                                             int boolean) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!obj || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_boolean(boolean, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_object_dotset_owned(obj, name, v);
}

JSON_Status json_object_dotset_boolean(JSON_Object *obj, const char *name,
                                       int boolean) {
  return (cdd_json_object_dotset_boolean(obj, name, boolean) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_object_dotset_null(JSON_Object *obj, const char *name) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!obj || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_null(&v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_object_dotset_owned(obj, name, v);
}

JSON_Status json_object_dotset_null(JSON_Object *obj, const char *name) {
  return (cdd_json_object_dotset_null(obj, name) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_object_remove(JSON_Object *obj, const char *name) {
  size_t i, j;
  size_t name_len;
  cdd_c_error_t rc_dom = CDD_C_SUCCESS;
  cdd_c_error_t rc_val = CDD_C_SUCCESS;
  if (!obj || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  name_len = strlen(name);
  for (i = 0; i < obj->count; ++i) {
    size_t klen = obj->name_lens[i];
    if (klen == name_len && memcmp(obj->names[i], name, name_len) == 0) {
      rc_dom = cdd_json_dealloc_free(obj->names[i]);
      rc_val = cdd_json_value_free(obj->values[i]);
      for (j = i; j + 1 < obj->count; ++j) {
        obj->names[j] = obj->names[j + 1];
        obj->name_lens[j] = obj->name_lens[j + 1];
        obj->values[j] = obj->values[j + 1];
      }
      obj->count--;
      return cdd_c_keep_err(cdd_c_keep_err(rc_dom, rc_val),
                            cdd_json_object_rebuild_hash(obj));
    }
  }
  return CDD_C_ERROR_NOT_FOUND;
}

JSON_Status json_object_remove(JSON_Object *obj, const char *name) {
  return (cdd_json_object_remove(obj, name) == CDD_C_SUCCESS) ? JSONSuccess
                                                              : JSONFailure;
}

cdd_c_error_t cdd_json_object_dotremove(JSON_Object *obj, const char *name) {
  const char *dot;
  JSON_Value *sub_val = NULL;
  cdd_c_error_t rc;
  if (!obj || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  dot = strchr(name, 46);
  if (!dot) {
    return cdd_json_object_remove(obj, name);
  }
  rc = cdd_json_object_getn_value(obj, name, (size_t)(dot - name), &sub_val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (sub_val->type != JSONObject)
    return CDD_C_ERROR_NOT_FOUND;
  return cdd_json_object_dotremove(sub_val->object_val, dot + 1);
}

JSON_Status json_object_dotremove(JSON_Object *obj, const char *name) {
  return (cdd_json_object_dotremove(obj, name) == CDD_C_SUCCESS) ? JSONSuccess
                                                                 : JSONFailure;
}

cdd_c_error_t cdd_json_object_clear(JSON_Object *obj) {
  size_t i;
  cdd_c_error_t rc_dom = CDD_C_SUCCESS;
  if (!obj)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  for (i = 0; i < obj->count; ++i) {
    rc_dom = cdd_json_dealloc_free(obj->names[i]);
    rc_dom = cdd_json_value_free(obj->values[i]);
  }
  obj->count = 0;
  if (obj->hash_buckets) {
    memset(obj->hash_buckets, 0, obj->hash_cap * sizeof(size_t));
  }
  return rc_dom;
}

JSON_Status json_object_clear(JSON_Object *obj) {
  return (cdd_json_object_clear(obj) == CDD_C_SUCCESS) ? JSONSuccess
                                                       : JSONFailure;
}

/**
 * @brief Expands a JSON_Array internal items buffer to new_cap.
 *
 * @param[in,out] arr Array to resize.
 * @param[in] new_cap Target capacity.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t cdd_json_array_resize(JSON_Array *arr, size_t new_cap) {
  JSON_Value **new_items = NULL;
  cdd_c_error_t rc =
      cdd_json_alloc_fn(new_cap * sizeof(JSON_Value *), (void **)&new_items);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (arr->count > 0) {
    memcpy((void *)new_items, (const void *)arr->items,
           arr->count * sizeof(JSON_Value *));
    rc = cdd_json_dealloc_free((void *)arr->items);
  }
  arr->items = new_items;
  arr->capacity = new_cap;
  return rc;
}

cdd_c_error_t cdd_json_array_append_value(JSON_Array *arr, JSON_Value *val) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!arr)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  return cdd_json_array_insert_value(arr, arr->count, val);
}

JSON_Status json_array_append_value(JSON_Array *arr, JSON_Value *val) {
  return (cdd_json_array_append_value(arr, val) == CDD_C_SUCCESS) ? JSONSuccess
                                                                  : JSONFailure;
}

/* Appends newly allocated val to arr, freeing val on failure. */
cdd_c_error_t cdd_json_array_append_owned(JSON_Array *arr, JSON_Value *val) {
  cdd_c_error_t rc = cdd_json_array_insert_value(arr, arr->count, val);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(val));
  }
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_array_append_int64(JSON_Array *arr, int64_t val) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!arr)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_int64(val, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_array_append_owned(arr, v);
}

cdd_c_error_t cdd_json_array_append_uint64(JSON_Array *arr, uint64_t val) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!arr)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_uint64(val, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_array_append_owned(arr, v);
}

cdd_c_error_t cdd_json_array_append_int128(JSON_Array *arr, cdd_int128_t val) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!arr)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_int128(val, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_array_append_owned(arr, v);
}

cdd_c_error_t cdd_json_array_append_uint128(JSON_Array *arr,
                                            cdd_uint128_t val) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!arr)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_uint128(val, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_array_append_owned(arr, v);
}

cdd_c_error_t cdd_json_array_append_string(JSON_Array *arr, const char *str) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!arr || !str)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_string(str, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_array_append_owned(arr, v);
}

JSON_Status json_array_append_string(JSON_Array *arr, const char *str) {
  return (cdd_json_array_append_string(arr, str) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_array_append_number(JSON_Array *arr, double number) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!arr)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_number(number, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_array_append_owned(arr, v);
}

JSON_Status json_array_append_number(JSON_Array *arr, double number) {
  return (cdd_json_array_append_number(arr, number) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_array_append_boolean(JSON_Array *arr, int boolean) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!arr)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_boolean(boolean, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_array_append_owned(arr, v);
}

JSON_Status json_array_append_boolean(JSON_Array *arr, int boolean) {
  return (cdd_json_array_append_boolean(arr, boolean) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_array_append_null(JSON_Array *arr) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!arr)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_null(&v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_array_append_owned(arr, v);
}

JSON_Status json_array_append_null(JSON_Array *arr) {
  return (cdd_json_array_append_null(arr) == CDD_C_SUCCESS) ? JSONSuccess
                                                            : JSONFailure;
}

cdd_c_error_t cdd_json_array_replace_value(JSON_Array *arr, size_t i,
                                           JSON_Value *val) {
  cdd_c_error_t rc_dom;
  if (!arr || i >= arr->count || !val || val->parent != NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc_dom = cdd_json_value_free(arr->items[i]);
  val->parent = arr->wrapping_value;
  arr->items[i] = val;
  return rc_dom;
}

JSON_Status json_array_replace_value(JSON_Array *arr, size_t i,
                                     JSON_Value *val) {
  return (cdd_json_array_replace_value(arr, i, val) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_array_replace_string(JSON_Array *arr, size_t i,
                                            const char *str) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!arr || !str || i >= arr->count)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_string(str, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_array_replace_value(arr, i, v);
}

JSON_Status json_array_replace_string(JSON_Array *arr, size_t i,
                                      const char *str) {
  return (cdd_json_array_replace_string(arr, i, str) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_array_replace_number(JSON_Array *arr, size_t i,
                                            double number) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!arr || i >= arr->count)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_number(number, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_array_replace_value(arr, i, v);
}

JSON_Status json_array_replace_number(JSON_Array *arr, size_t i,
                                      double number) {
  return (cdd_json_array_replace_number(arr, i, number) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_array_replace_boolean(JSON_Array *arr, size_t i,
                                             int boolean) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!arr || i >= arr->count)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_boolean(boolean, &v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_array_replace_value(arr, i, v);
}

JSON_Status json_array_replace_boolean(JSON_Array *arr, size_t i, int boolean) {
  return (cdd_json_array_replace_boolean(arr, i, boolean) == CDD_C_SUCCESS)
             ? JSONSuccess
             : JSONFailure;
}

cdd_c_error_t cdd_json_array_replace_null(JSON_Array *arr, size_t i) {
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (!arr || i >= arr->count)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_value_init_null(&v);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return cdd_json_array_replace_value(arr, i, v);
}

JSON_Status json_array_replace_null(JSON_Array *arr, size_t i) {
  return (cdd_json_array_replace_null(arr, i) == CDD_C_SUCCESS) ? JSONSuccess
                                                                : JSONFailure;
}

cdd_c_error_t cdd_json_array_insert_value(JSON_Array *arr, size_t idx,
                                          JSON_Value *val) {
  size_t j;
  cdd_c_error_t rc;
  if (!arr || idx > arr->count || !val || val->parent != NULL)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (arr->count >= arr->capacity) {
    size_t ncap =
        (arr->capacity == 0) ? CDD_JSON_INIT_CAP : (arr->capacity * 2);
    rc = cdd_json_array_resize(arr, ncap);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  for (j = arr->count; j > idx; --j) {
    arr->items[j] = arr->items[j - 1];
  }
  val->parent = arr->wrapping_value;
  arr->items[idx] = val;
  arr->count++;
  return CDD_C_SUCCESS;
}

cdd_c_error_t cdd_json_array_remove(JSON_Array *arr, size_t idx) {
  size_t j;
  cdd_c_error_t rc_dom;
  if (!arr || idx >= arr->count)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc_dom = cdd_json_value_free(arr->items[idx]);
  for (j = idx; j + 1 < arr->count; ++j) {
    arr->items[j] = arr->items[j + 1];
  }
  arr->count--;
  return rc_dom;
}

JSON_Status json_array_remove(JSON_Array *arr, size_t idx) {
  return (cdd_json_array_remove(arr, idx) == CDD_C_SUCCESS) ? JSONSuccess
                                                            : JSONFailure;
}

cdd_c_error_t cdd_json_array_clear(JSON_Array *arr) {
  size_t i;
  cdd_c_error_t rc_dom = CDD_C_SUCCESS;
  if (!arr)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  for (i = 0; i < arr->count; ++i) {
    rc_dom =
        (cdd_c_error_t)((int)rc_dom | (int)cdd_json_value_free(arr->items[i]));
  }
  arr->count = 0;
  return rc_dom;
}

JSON_Status json_array_clear(JSON_Array *arr) {
  return (cdd_json_array_clear(arr) == CDD_C_SUCCESS) ? JSONSuccess
                                                      : JSONFailure;
}
