/**
 * @file struct_reflect_json.c
 * @brief Runtime reflection JSON serialization, deserialization, and RFC 7396
 * JSON Merge Patch.
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "classes/emit/struct_reflect_json_internal.h"
#include "c_cdd/json_dom.h"
#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include "c_cdd_export.h"
#include "win_compat_sym.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

static cdd_c_error_t
serialize_struct_to_json_obj(const void *obj, const struct cdd_type_info *ti,
                             JSON_Object *jobj);

/**
 * @brief Frees a Parson serialized string via a `*_free`-named helper.
 *
 * @param[in,out] str Serialized JSON string (may be NULL).
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t reflect_serialized_str_free(char *str) {
  return cdd_json_free_serialized_string(str);
}

/**
 * @brief Frees a heap buffer `obj` and returns `err`.
 *
 * @param[in,out] obj Heap pointer to free.
 * @param[in] err Error code to return.
 * @return `err`.
 */
static cdd_c_error_t free_json_obj_and_return_err(void *obj,
                                                  cdd_c_error_t err) {
  C_CDD_FREE(obj);
  return err;
}

/* Shared helper `reflect_struct_cleanup_free` declared in
 * struct_reflect_json_internal.h. */
cdd_c_error_t reflect_struct_cleanup_free(void *obj,
                                          const struct cdd_type_info *ti) {
  return free_json_obj_and_return_err(obj, cdd_reflect_struct_cleanup(obj, ti));
}

/* Shared helper `reflect_json_opt_value` declared in
 * struct_reflect_json_internal.h. */
cdd_c_error_t reflect_json_opt_value(const JSON_Object *jobj, const char *key,
                                     JSON_Value **io_val) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *io_val = NULL;
  rc = cdd_json_object_get_value(jobj, key, io_val);
  if (rc == CDD_C_SUCCESS)
    return rc;
  *io_val = NULL;
  return CDD_C_SUCCESS;
}

/* Shared helper `reflect_json_opt_string` declared in
 * struct_reflect_json_internal.h. */
cdd_c_error_t reflect_json_opt_string(const JSON_Object *jobj, const char *key,
                                      const char **out_str) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_str = NULL;
  rc = cdd_json_object_get_string(jobj, key, out_str);
  if (rc == CDD_C_SUCCESS)
    return rc;
  *out_str = NULL;
  return CDD_C_SUCCESS;
}

/* Shared helper `reflect_parse_typed_json` declared in
 * struct_reflect_json_internal.h. */
cdd_c_error_t reflect_parse_typed_json(const char *json_str,
                                       JSON_Value_Type expected_type,
                                       JSON_Value **out_root, int *out_ok) {
  JSON_Value *root = NULL;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_root = NULL;
  *out_ok = 0;
  rc = cdd_json_parse_string(json_str, &root);
  if (rc == CDD_C_SUCCESS) {
    if (root->type != expected_type) {
      return cdd_json_value_free(root);
    }
    *out_root = root;
    *out_ok = 1;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/* Shared helper `reflect_find_field_opt` declared in
 * struct_reflect_json_internal.h. */
cdd_c_error_t reflect_find_field_opt(const struct cdd_type_info *ti,
                                     const char *name,
                                     const struct cdd_field_info **out_field) {
  cdd_c_error_t rc;
  *out_field = NULL;
  rc = cdd_reflect_find_field(ti, name, out_field);
  if (rc == CDD_C_SUCCESS)
    return rc;
  if (rc == CDD_C_ERROR_NOT_FOUND)
    return CDD_C_SUCCESS;
  return rc;
}

/* Shared helper `reflect_serialize_root_dup` declared in
 * struct_reflect_json_internal.h. */
cdd_c_error_t reflect_serialize_root_dup(JSON_Value *root, char **out_json) {
  char *parson_str = NULL;
  char *dup_str;
  size_t slen;
  cdd_c_error_t rc = cdd_json_serialize_to_string(root, &parson_str);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(root));
  }
  slen = strlen(parson_str);
  dup_str = (char *)C_CDD_MALLOC(slen + 1);
  if (!dup_str) {
    return cdd_c_keep_err(
        CDD_C_ERROR_MEMORY,
        cdd_c_keep_err(reflect_serialized_str_free(parson_str),
                       cdd_json_value_free(root)));
  }
  memcpy(dup_str, parson_str, slen + 1);
  *out_json = dup_str;
  return cdd_c_keep_err(reflect_serialized_str_free(parson_str),
                        cdd_json_value_free(root));
}

/* Shared helper `serialize_field_to_json` declared in
 * struct_reflect_json_internal.h. */
cdd_c_error_t serialize_field_to_json(const void *obj,
                                      const struct cdd_field_info *f,
                                      JSON_Object *parent_jobj) {
  const char *key = f->wire_name ? f->wire_name : f->name;
  cdd_c_error_t rc;
  if (f->skip || f->skip_serializing)
    return CDD_C_SUCCESS;

  if (f->is_pointer && f->kind != CDD_FIELD_KIND_ARRAY) {
    const void *p = *(const void *const *)((
        const void *)((const unsigned char *)obj + f->offset));
    if (!p) {
      if (f->is_nullable) {
        return cdd_json_object_set_null(parent_jobj, key);
      }
      return CDD_C_SUCCESS;
    }
  }

  if (f->kind == CDD_FIELD_KIND_INTEGER) {
    size_t width = 0;
    int is_unsigned = 0;
    rc = cdd_reflect_resolve_field_scalar_width(f, &width, &is_unsigned);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (width == 16) {
      const void *addr = (const void *)((const unsigned char *)obj + f->offset);
      if (is_unsigned) {
        return cdd_json_object_set_uint128(parent_jobj, key,
                                           *(const cdd_uint128_t *)addr);
      }
      return cdd_json_object_set_int128(parent_jobj, key,
                                        *(const cdd_int128_t *)addr);
    }
    if (width == 8 && is_unsigned) {
      uint64_t uv = 0;
      rc = cdd_reflect_get_uint64(obj, f, &uv);
      if (rc != CDD_C_SUCCESS)
        return rc;
      return cdd_json_object_set_uint64(parent_jobj, key, uv);
    }
    {
      int64_t v = 0;
      rc = cdd_reflect_get_int64(obj, f, &v);
      if (rc != CDD_C_SUCCESS)
        return rc;
      return cdd_json_object_set_int64(parent_jobj, key, v);
    }
  }
  if (f->kind == CDD_FIELD_KIND_NUMBER) {
    double d = 0.0;
    rc = cdd_reflect_get_double(obj, f, &d);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return cdd_json_object_set_number(parent_jobj, key, d);
  }
  if (f->kind == CDD_FIELD_KIND_BOOLEAN) {
    int b = 0;
    rc = cdd_reflect_get_bool(obj, f, &b);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return cdd_json_object_set_boolean(parent_jobj, key, b);
  }
  if (f->kind == CDD_FIELD_KIND_STRING) {
    const char *s = NULL;
    rc = cdd_reflect_get_string(obj, f, &s);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return cdd_json_object_set_string(parent_jobj, key, s);
  }
  if (f->kind == CDD_FIELD_KIND_ENUM) {
    int64_t ev = 0;
    const struct cdd_enum_info *ei = NULL;
    rc = cdd_reflect_get_int64(obj, f, &ev);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_reflect_lookup_enum_opt(f->ref_name, &ei);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ei) {
      const struct cdd_enum_variant_info *var = NULL;
      rc = cdd_reflect_lookup_enum_value_opt(ei, (int)ev, &var);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (var) {
        return cdd_json_object_set_string(
            parent_jobj, key, var->wire_name ? var->wire_name : var->name);
      }
    }
    return cdd_json_object_set_number(parent_jobj, key, (double)ev);
  }
  if (f->kind == CDD_FIELD_KIND_OBJECT) {
    const struct cdd_type_info *child_ti = NULL;
    const void *child_obj =
        f->is_pointer
            ? *(const void *const *)((const void *)((const unsigned char *)obj +
                                                    f->offset))
            : (const void *)((const unsigned char *)obj + f->offset);
    rc = cdd_reflect_type_by_name(f->ref_name, &child_ti);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (f->flatten) {
      return serialize_struct_to_json_obj(child_obj, child_ti, parent_jobj);
    }
    {
      JSON_Value *sub_val = NULL;
      JSON_Object *sub_obj = NULL;
      rc = cdd_json_value_init_object(&sub_val);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_json_value_get_object(sub_val, &sub_obj);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_json_value_free(sub_val));
      }
      rc = serialize_struct_to_json_obj(child_obj, child_ti, sub_obj);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_json_value_free(sub_val));
      }
      rc = cdd_json_object_set_value(parent_jobj, key, sub_val);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_json_value_free(sub_val));
      }
      return CDD_C_SUCCESS;
    }
  }
  if (f->kind == CDD_FIELD_KIND_ARRAY) {
    size_t alen = 0;
    size_t k;
    JSON_Value *arr_val = NULL;
    JSON_Array *jarr = NULL;
    if (f->is_pointer) {
      const void *arr_p = *(const void *const *)((
          const void *)((const unsigned char *)obj + f->offset));
      if (!arr_p)
        return CDD_C_SUCCESS;
    }
    rc = cdd_reflect_array_len(obj, f, &alen);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_json_value_init_array(&arr_val);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_json_value_get_array(arr_val, &jarr);
    if (rc != CDD_C_SUCCESS)
      goto err_arr;
    for (k = 0; k < alen; ++k) {
      const void *elem_ptr = NULL;
      rc = cdd_reflect_array_at(obj, f, k, &elem_ptr);
      if (rc != CDD_C_SUCCESS)
        goto err_arr;
      if (f->elem_kind == CDD_FIELD_KIND_INTEGER ||
          f->elem_kind == CDD_FIELD_KIND_ENUM) {
        struct cdd_field_info ef;
        int64_t ev = 0;
        memset(&ef, 0, sizeof(ef));
        ef.kind = f->elem_kind;
        ef.size = f->elem_size;
        rc = cdd_reflect_get_int64(elem_ptr, &ef, &ev);
        if (rc != CDD_C_SUCCESS)
          goto err_arr;
        if (f->elem_kind == CDD_FIELD_KIND_ENUM) {
          const struct cdd_enum_info *ei = NULL;
          rc = cdd_reflect_lookup_enum_opt(f->ref_name, &ei);
          if (rc != CDD_C_SUCCESS)
            goto err_arr;
          if (ei) {
            const struct cdd_enum_variant_info *var = NULL;
            rc = cdd_reflect_lookup_enum_value_opt(ei, (int)ev, &var);
            if (rc != CDD_C_SUCCESS)
              goto err_arr;
            if (var) {
              const char *wn = var->wire_name ? var->wire_name : var->name;
              rc = cdd_json_array_append_string(jarr, wn);
              if (rc != CDD_C_SUCCESS)
                goto err_arr;
              continue;
            }
          }
        }
        rc = cdd_json_array_append_number(jarr, (double)ev);
        if (rc != CDD_C_SUCCESS)
          goto err_arr;
      } else if (f->elem_kind == CDD_FIELD_KIND_NUMBER) {
        struct cdd_field_info ef;
        double dv = 0.0;
        memset(&ef, 0, sizeof(ef));
        ef.kind = CDD_FIELD_KIND_NUMBER;
        ef.size = f->elem_size;
        rc = cdd_reflect_get_double(elem_ptr, &ef, &dv);
        if (rc != CDD_C_SUCCESS)
          goto err_arr;
        rc = cdd_json_array_append_number(jarr, dv);
        if (rc != CDD_C_SUCCESS)
          goto err_arr;
      } else if (f->elem_kind == CDD_FIELD_KIND_BOOLEAN) {
        struct cdd_field_info ef;
        int bv = 0;
        memset(&ef, 0, sizeof(ef));
        ef.kind = CDD_FIELD_KIND_BOOLEAN;
        ef.size = f->elem_size;
        rc = cdd_reflect_get_bool(elem_ptr, &ef, &bv);
        if (rc != CDD_C_SUCCESS)
          goto err_arr;
        rc = cdd_json_array_append_boolean(jarr, bv);
        if (rc != CDD_C_SUCCESS)
          goto err_arr;
      } else if (f->elem_kind == CDD_FIELD_KIND_STRING) {
        const char *se = *(const char *const *)elem_ptr;
        if (se) {
          rc = cdd_json_array_append_string(jarr, se);
          if (rc != CDD_C_SUCCESS)
            goto err_arr;
        } else {
          rc = cdd_json_array_append_null(jarr);
          if (rc != CDD_C_SUCCESS)
            goto err_arr;
        }
      } else {
        const struct cdd_type_info *elem_ti = NULL;
        const void *elem_obj;
        int is_ptr = 0;
        JSON_Value *ev_obj = NULL;
        JSON_Object *ev_jobj = NULL;
        rc = cdd_reflect_type_by_name(f->ref_name, &elem_ti);
        if (rc != CDD_C_SUCCESS)
          goto err_arr;
        rc = cdd_reflect_is_obj_elem_ptr(f, elem_ti, &is_ptr);
        if (rc != CDD_C_SUCCESS)
          goto err_arr;
        elem_obj = is_ptr ? *(const void *const *)elem_ptr : elem_ptr;
        if (!elem_obj) {
          rc = cdd_json_array_append_null(jarr);
          if (rc != CDD_C_SUCCESS)
            goto err_arr;
          continue;
        }
        rc = cdd_json_value_init_object(&ev_obj);
        if (rc != CDD_C_SUCCESS)
          goto err_arr;
        rc = cdd_json_value_get_object(ev_obj, &ev_jobj);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc,
                                cdd_c_keep_err(cdd_json_value_free(ev_obj),
                                               cdd_json_value_free(arr_val)));
        }
        rc = serialize_struct_to_json_obj(elem_obj, elem_ti, ev_jobj);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc,
                                cdd_c_keep_err(cdd_json_value_free(ev_obj),
                                               cdd_json_value_free(arr_val)));
        }
        rc = cdd_json_array_append_value(jarr, ev_obj);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc,
                                cdd_c_keep_err(cdd_json_value_free(ev_obj),
                                               cdd_json_value_free(arr_val)));
        }
      }
    }
    rc = cdd_json_object_set_value(parent_jobj, key, arr_val);
    if (rc != CDD_C_SUCCESS)
      goto err_arr;
    return CDD_C_SUCCESS;
  err_arr:;
    return cdd_c_keep_err(rc, cdd_json_value_free(arr_val));
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Populates a Parson `JSON_Object` from a struct instance `obj` and its
 * runtime `cdd_type_info` table.
 *
 * @param[in] obj Struct instance.
 * @param[in] ti Runtime type descriptor.
 * @param[in,out] jobj Parson JSON object to populate.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static cdd_c_error_t
serialize_struct_to_json_obj(const void *obj, const struct cdd_type_info *ti,
                             JSON_Object *jobj) {
  size_t i;
  cdd_c_error_t rc;
  if (ti->is_union) {
    int active_tag = *(const int *)((const void *)((const unsigned char *)obj +
                                                   ti->tag_offset));
    if (active_tag > 0 && (size_t)active_tag <= ti->n_fields) {
      return serialize_field_to_json(obj, &ti->fields[(size_t)(active_tag - 1)],
                                     jobj);
    }
    return CDD_C_SUCCESS;
  }
  for (i = 0; i < ti->n_fields; ++i) {
    rc = serialize_field_to_json(obj, &ti->fields[i], jobj);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Serializes a reflected struct instance `obj` into a newly allocated
 * JSON string driven purely by its runtime `cdd_type_info` table.
 *
 * @param[in] obj Pointer to struct instance.
 * @param[in] ti Runtime type descriptor for `obj`.
 * @param[out] out_json Output pointer receiving the heap-allocated JSON string.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_MEMORY on allocation failure,
 * or CDD_C_ERROR_INVALID_ARGUMENT on invalid arguments.
 */
cdd_c_error_t cdd_reflect_to_json(const void *obj,
                                  const struct cdd_type_info *ti,
                                  char **out_json) {
  JSON_Value *root = NULL;
  JSON_Object *root_obj = NULL;
  cdd_c_error_t rc;

  if (!obj || !ti || !out_json)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_json = NULL;

  rc = cdd_json_value_init_object(&root);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_value_get_object(root, &root_obj);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(root));
  }
  rc = serialize_struct_to_json_obj(obj, ti, root_obj);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(root));
  }
  return reflect_serialize_root_dup(root, out_json);
}

/*
 * @brief Populates an existing `JSON_Object` in-place from a struct instance
 * `obj` driven purely by its runtime `cdd_type_info` table.
 *
 * @param[in] obj Pointer to struct instance.
 * @param[in] ti Runtime type descriptor for `obj`.
 * @param[in,out] jobj Target JSON object (as `void *` for header decoupling).
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t cdd_reflect_to_json_object(const void *obj,
                                         const struct cdd_type_info *ti,
                                         void *jobj) {
  if (!obj || !ti || !jobj)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  return serialize_struct_to_json_obj(obj, ti, (JSON_Object *)jobj);
}

/**
 * @brief Finds the JSON value corresponding to field `f` in `jobj` (checking
 * `de_wire_name`, `wire_name`, `name`, and `aliases`).
 *
 * @param[in] jobj Parson JSON object.
 * @param[in] f Field descriptor.
 * @param[out] out_jval Matching `JSON_Value *`, or NULL if absent.
 * @return CDD_C_SUCCESS on success.
 */
static cdd_c_error_t find_field_json_value(const JSON_Object *jobj,
                                           const struct cdd_field_info *f,
                                           JSON_Value **out_jval) {
  size_t k;
  JSON_Value *v = NULL;
  cdd_c_error_t rc;
  if (f->de_wire_name) {
    rc = reflect_json_opt_value(jobj, f->de_wire_name, &v);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (!v && f->wire_name) {
    rc = reflect_json_opt_value(jobj, f->wire_name, &v);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (!v) {
    rc = reflect_json_opt_value(jobj, f->name, &v);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (!v && f->aliases) {
    for (k = 0; k < f->n_aliases && !v; ++k) {
      rc = reflect_json_opt_value(jobj, f->aliases[k], &v);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  *out_jval = v;
  return CDD_C_SUCCESS;
}

static cdd_c_error_t
deserialize_struct_from_json_obj(const JSON_Object *jobj,
                                 const struct cdd_type_info *ti, void *obj);

/* Shared helper `deserialize_field_from_json` declared in
 * struct_reflect_json_internal.h. */
cdd_c_error_t deserialize_field_from_json(const JSON_Object *jobj,
                                          const struct cdd_field_info *f,
                                          void *obj) {
  JSON_Value *jval = NULL;
  JSON_Value_Type jtype;
  cdd_c_error_t rc;

  if (f->skip || f->skip_deserializing)
    return CDD_C_SUCCESS;

  if (f->kind == CDD_FIELD_KIND_OBJECT && f->flatten) {
    const struct cdd_type_info *child_ti = NULL;
    void *child_obj;
    rc = cdd_reflect_type_by_name(f->ref_name, &child_ti);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (f->is_pointer) {
      void **pptr = (void **)((void *)((unsigned char *)obj + f->offset));
      if (!*pptr) {
        rc = cdd_reflect_struct_default(child_ti, pptr);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      child_obj = *pptr;
    } else {
      child_obj = (void *)((unsigned char *)obj + f->offset);
    }
    return deserialize_struct_from_json_obj(jobj, child_ti, child_obj);
  }

  rc = find_field_json_value(jobj, f, &jval);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!jval) {
    if (f->required && !f->default_val)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    return CDD_C_SUCCESS;
  }

  jtype = jval->type;
  if (jtype == JSONNull) {
    if (f->is_pointer && (f->is_nullable || !f->required)) {
      return cdd_reflect_cleanup_single_field(obj, f);
    }
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  if (f->is_pointer && f->kind == CDD_FIELD_KIND_INTEGER) {
    void **pptr = (void **)((void *)((unsigned char *)obj + f->offset));
    if (!*pptr) {
      size_t width = 0;
      int is_u = 0;
      rc = cdd_reflect_resolve_field_scalar_width(f, &width, &is_u);
      if (rc != CDD_C_SUCCESS)
        return rc;
      *pptr = C_CDD_CALLOC(1, width);
      if (!*pptr)
        return CDD_C_ERROR_MEMORY;
    }
  }

  if (f->kind == CDD_FIELD_KIND_INTEGER) {
    size_t width = 0;
    int is_unsigned = 0;
    if (jtype != JSONNumber)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = cdd_reflect_resolve_field_scalar_width(f, &width, &is_unsigned);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (width == 16) {
      void *addr = (void *)((unsigned char *)obj + f->offset);
      if (is_unsigned) {
        return cdd_json_value_get_uint128(jval, (cdd_uint128_t *)addr);
      }
      return cdd_json_value_get_int128(jval, (cdd_int128_t *)addr);
    }
    if (width == 8 && is_unsigned) {
      uint64_t uval = 0;
      rc = cdd_json_value_get_uint64(jval, &uval);
      if (rc != CDD_C_SUCCESS)
        return rc;
      return cdd_reflect_set_uint64(obj, f, uval);
    }
    {
      int64_t ival = 0;
      rc = cdd_json_value_get_int64(jval, &ival);
      if (rc != CDD_C_SUCCESS)
        return rc;
      return cdd_reflect_set_int64(obj, f, ival);
    }
  }
  if (f->kind == CDD_FIELD_KIND_NUMBER) {
    double dnum = 0.0;
    if (jtype != JSONNumber)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = cdd_json_value_get_number(jval, &dnum);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return cdd_reflect_set_double(obj, f, dnum);
  }
  if (f->kind == CDD_FIELD_KIND_BOOLEAN) {
    int bval = 0;
    if (jtype != JSONBoolean)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = cdd_json_value_get_boolean(jval, &bval);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return cdd_reflect_set_bool(obj, f, bval);
  }
  if (f->kind == CDD_FIELD_KIND_STRING) {
    const char *sval = NULL;
    if (jtype != JSONString)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = cdd_json_value_get_string(jval, &sval);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return cdd_reflect_set_string(obj, f, sval);
  }
  if (f->kind == CDD_FIELD_KIND_ENUM) {
    if (jtype == JSONString) {
      const char *es = NULL;
      const struct cdd_enum_info *ei = NULL;
      const struct cdd_enum_variant_info *var = NULL;
      rc = cdd_json_value_get_string(jval, &es);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_reflect_enum_by_name(f->ref_name, &ei);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = cdd_reflect_lookup_enum_variant_opt(ei, es, &var);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (var) {
        return cdd_reflect_set_int64(obj, f, (int64_t)var->value);
      }
      if (ei->other_idx >= 0) {
        int ov = ei->variants[ei->other_idx].value;
        return cdd_reflect_set_int64(obj, f, (int64_t)ov);
      }
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    if (jtype == JSONNumber) {
      double dnum = 0.0;
      rc = cdd_json_value_get_number(jval, &dnum);
      if (rc != CDD_C_SUCCESS)
        return rc;
      return cdd_reflect_set_int64(obj, f, (int64_t)dnum);
    }
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (f->kind == CDD_FIELD_KIND_OBJECT) {
    const struct cdd_type_info *child_ti = NULL;
    void *child_obj;
    JSON_Object *sub_jobj = NULL;
    if (jtype != JSONObject)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = cdd_reflect_type_by_name(f->ref_name, &child_ti);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (f->is_pointer) {
      void **pptr = (void **)((void *)((unsigned char *)obj + f->offset));
      if (!*pptr) {
        rc = cdd_reflect_struct_default(child_ti, pptr);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      child_obj = *pptr;
    } else {
      child_obj = (void *)((unsigned char *)obj + f->offset);
    }
    rc = cdd_json_value_get_object(jval, &sub_jobj);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return deserialize_struct_from_json_obj(sub_jobj, child_ti, child_obj);
  }
  {
    JSON_Array *jarr = NULL;
    size_t count = 0;
    size_t k;
    if (jtype != JSONArray)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = cdd_json_value_get_array(jval, &jarr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_json_array_get_count(jarr, &count);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (f->fixed_array_len > 0) {
      if (count > f->fixed_array_len)
        return CDD_C_ERROR_INVALID_ARGUMENT;
    } else {
      rc = cdd_reflect_array_resize(obj, f, count);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    for (k = 0; k < count; ++k) {
      JSON_Value *ev = NULL;
      JSON_Value_Type et;
      void *elem_ptr = NULL;
      rc = cdd_json_array_get_value(jarr, k, &ev);
      if (rc != CDD_C_SUCCESS)
        return rc;
      et = ev->type;
      rc = cdd_reflect_array_at_mut(obj, f, k, &elem_ptr);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (f->elem_kind == CDD_FIELD_KIND_INTEGER) {
        struct cdd_field_info ef;
        double dnum = 0.0;
        if (et != JSONNumber)
          return CDD_C_ERROR_INVALID_ARGUMENT;
        rc = cdd_json_value_get_number(ev, &dnum);
        if (rc != CDD_C_SUCCESS)
          return rc;
        memset(&ef, 0, sizeof(ef));
        ef.kind = CDD_FIELD_KIND_INTEGER;
        ef.size = f->elem_size;
        rc = cdd_reflect_set_int64(elem_ptr, &ef, (int64_t)dnum);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (f->elem_kind == CDD_FIELD_KIND_NUMBER) {
        struct cdd_field_info ef;
        double dnum = 0.0;
        if (et != JSONNumber)
          return CDD_C_ERROR_INVALID_ARGUMENT;
        rc = cdd_json_value_get_number(ev, &dnum);
        if (rc != CDD_C_SUCCESS)
          return rc;
        memset(&ef, 0, sizeof(ef));
        ef.kind = CDD_FIELD_KIND_NUMBER;
        ef.size = f->elem_size;
        rc = cdd_reflect_set_double(elem_ptr, &ef, dnum);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (f->elem_kind == CDD_FIELD_KIND_BOOLEAN) {
        struct cdd_field_info ef;
        int bval = 0;
        if (et != JSONBoolean)
          return CDD_C_ERROR_INVALID_ARGUMENT;
        rc = cdd_json_value_get_boolean(ev, &bval);
        if (rc != CDD_C_SUCCESS)
          return rc;
        memset(&ef, 0, sizeof(ef));
        ef.kind = CDD_FIELD_KIND_BOOLEAN;
        ef.size = f->elem_size;
        rc = cdd_reflect_set_bool(elem_ptr, &ef, bval);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (f->elem_kind == CDD_FIELD_KIND_ENUM) {
        struct cdd_field_info ef;
        memset(&ef, 0, sizeof(ef));
        ef.kind = CDD_FIELD_KIND_ENUM;
        ef.size = f->elem_size;
        if (et == JSONString) {
          const struct cdd_enum_info *ei = NULL;
          const struct cdd_enum_variant_info *var = NULL;
          const char *es = NULL;
          rc = cdd_json_value_get_string(ev, &es);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = cdd_reflect_enum_by_name(f->ref_name, &ei);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = cdd_reflect_lookup_enum_variant_opt(ei, es, &var);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!var)
            return CDD_C_ERROR_INVALID_ARGUMENT;
          rc = cdd_reflect_set_int64(elem_ptr, &ef, (int64_t)var->value);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (et == JSONNumber) {
          double dnum = 0.0;
          rc = cdd_json_value_get_number(ev, &dnum);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = cdd_reflect_set_int64(elem_ptr, &ef, (int64_t)dnum);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          return CDD_C_ERROR_INVALID_ARGUMENT;
        }
      } else if (f->elem_kind == CDD_FIELD_KIND_STRING) {
        char **sp = (char **)elem_ptr;
        if (et == JSONNull) {
          if (*sp) {
            C_CDD_FREE(*sp);
            *sp = NULL;
          }
        } else if (et == JSONString) {
          const char *s = NULL;
          char *dup;
          rc = cdd_json_value_get_string(ev, &s);
          if (rc != CDD_C_SUCCESS)
            return rc;
          dup = C_CDD_STRDUP(s);
          if (!dup)
            return CDD_C_ERROR_MEMORY;
          if (*sp)
            C_CDD_FREE(*sp);
          *sp = dup;
        } else {
          return CDD_C_ERROR_INVALID_ARGUMENT;
        }
      } else {
        const struct cdd_type_info *elem_ti = NULL;
        JSON_Object *ev_jobj = NULL;
        int is_ptr = 0;
        rc = cdd_reflect_type_by_name(f->ref_name, &elem_ti);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = cdd_reflect_is_obj_elem_ptr(f, elem_ti, &is_ptr);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (et == JSONNull && is_ptr) {
          void **ep_ptr = (void **)elem_ptr;
          if (*ep_ptr) {
            rc = cdd_reflect_struct_cleanup(*ep_ptr, elem_ti);
            if (rc != CDD_C_SUCCESS)
              return rc;
            C_CDD_FREE(*ep_ptr);
            *ep_ptr = NULL;
          }
          continue;
        }
        if (et != JSONObject)
          return CDD_C_ERROR_INVALID_ARGUMENT;
        rc = cdd_json_value_get_object(ev, &ev_jobj);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_ptr) {
          void **ep_ptr = (void **)elem_ptr;
          if (!*ep_ptr) {
            rc = cdd_reflect_struct_default(elem_ti, ep_ptr);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          rc = deserialize_struct_from_json_obj(ev_jobj, elem_ti, *ep_ptr);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          rc = deserialize_struct_from_json_obj(ev_jobj, elem_ti, elem_ptr);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Populates an existing struct instance `obj` from a Parson
 * `JSON_Object` using `ti` and validates constraints.
 *
 * @param[in] jobj Source JSON object.
 * @param[in] ti Runtime type descriptor.
 * @param[in,out] obj Target struct instance.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static cdd_c_error_t
deserialize_struct_from_json_obj(const JSON_Object *jobj,
                                 const struct cdd_type_info *ti, void *obj) {
  size_t i;
  cdd_c_error_t rc;
  if (ti->is_union) {
    int *tag_ptr = (int *)((void *)((unsigned char *)obj + ti->tag_offset));
    for (i = 0; i < ti->n_fields; ++i) {
      JSON_Value *jv = NULL;
      rc = find_field_json_value(jobj, &ti->fields[i], &jv);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (jv) {
        *tag_ptr = (int)(i + 1);
        rc = deserialize_field_from_json(jobj, &ti->fields[i], obj);
        if (rc != CDD_C_SUCCESS)
          return rc;
        break;
      }
    }
    return cdd_reflect_validate(obj, ti);
  }
  for (i = 0; i < ti->n_fields; ++i) {
    rc = deserialize_field_from_json(jobj, &ti->fields[i], obj);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return cdd_reflect_validate(obj, ti);
}

cdd_c_error_t cdd_reflect_from_json_object(const void *jobj,
                                           const struct cdd_type_info *ti,
                                           void *obj) {
  if (!jobj || !ti || !obj)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  return deserialize_struct_from_json_obj((const JSON_Object *)jobj, ti, obj);
}

/*
 * @brief Deserializes a JSON string into a newly allocated struct instance
 * `*out_obj` driven purely by its runtime `cdd_type_info` table.
 *
 * @param[in] json_str NUL-terminated JSON string.
 * @param[in] ti Runtime type descriptor.
 * @param[out] out_obj Output pointer receiving the allocated struct instance.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_MEMORY on allocation failure,
 * or CDD_C_ERROR_INVALID_ARGUMENT on invalid JSON or constraint failure.
 */
cdd_c_error_t cdd_reflect_from_json(const char *json_str,
                                    const struct cdd_type_info *ti,
                                    void **out_obj) {
  JSON_Value *root = NULL;
  JSON_Object *jobj = NULL;
  void *obj = NULL;
  int parse_ok = 0;
  cdd_c_error_t rc;

  if (!json_str || !ti || !out_obj)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_obj = NULL;

  rc = reflect_parse_typed_json(json_str, JSONObject, &root, &parse_ok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!parse_ok)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = cdd_reflect_struct_default(ti, &obj);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(root));
  }
  rc = cdd_json_value_get_object(root, &jobj);
  if (rc != CDD_C_SUCCESS)
    goto err_from_json;
  rc = deserialize_struct_from_json_obj(jobj, ti, obj);
  if (rc != CDD_C_SUCCESS)
    goto err_from_json;
  *out_obj = obj;
  return cdd_json_value_free(root);

err_from_json:;
  return cdd_c_keep_err(rc, cdd_c_keep_err(reflect_struct_cleanup_free(obj, ti),
                                           cdd_json_value_free(root)));
}
