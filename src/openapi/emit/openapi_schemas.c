/**
 * @file openapi_schemas.c
 * @brief OpenAPI emitter schema generation.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_cdd/json_dom.h"
#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include "classes/parse/code2schema.h"
#include "functions/parse/str.h"
#include "openapi/emit/openapi.h"
/* clang-format on */

/**
 * @brief Checks if a schema reference structure contains any data.
 *
 * @param[in] ref The schema reference to check.
 * @param[out] out_has_data Set to 1 if populated, 0 if empty.
 * @return CDD_C_SUCCESS on success, or error code on invalid argument.
 */
C_CDD_EXPORT cdd_c_error_t
schema_ref_has_data(const struct OpenAPI_SchemaRef *ref, int *out_has_data) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_has_data)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_has_data = 0;
  if (!ref)
    return CDD_C_SUCCESS;
  *out_has_data =
      (ref->schema_is_boolean || ref->ref_name || ref->ref ||
       ref->inline_type || ref->n_type_union > 0 || ref->is_array ||
       ref->format || ref->content_media_type || ref->content_encoding ||
       ref->items_format || ref->n_items_type_union > 0 ||
       ref->items_content_media_type || ref->items_content_encoding ||
       ref->n_multipart_fields > 0 || ref->nullable || ref->items_nullable ||
       ref->default_value_set || ref->n_enum_values > 0 ||
       ref->n_items_enum_values > 0 || ref->summary || ref->description ||
       ref->deprecated_set || ref->read_only_set || ref->write_only_set ||
       ref->const_value_set || ref->n_examples > 0 || ref->example_set ||
       ref->has_min || ref->has_max || ref->has_min_len || ref->has_max_len ||
       ref->pattern || ref->has_min_items || ref->has_max_items ||
       ref->unique_items || ref->items_has_min || ref->items_has_max ||
       ref->items_has_min_len || ref->items_has_max_len || ref->items_pattern ||
       ref->items_has_min_items || ref->items_has_max_items ||
       ref->items_unique_items || ref->items_example_set ||
       ref->n_items_examples > 0 || ref->items_schema_is_boolean ||
       ref->schema_extra_json || ref->external_docs_set ||
       ref->discriminator_set || ref->xml_set || ref->items_extra_json ||
       ref->items_const_value_set || ref->items_default_value_set)
          ? 1
          : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if a type union contains a specific string value.
 *
 * @param[in] types Array of type strings.
 * @param[in] n_types Number of elements in types array.
 * @param[in] value The string value to search for.
 * @param[out] out_contains Set to 1 if found, 0 if not found.
 * @return CDD_C_SUCCESS on success, or error code on invalid argument.
 */
C_CDD_EXPORT cdd_c_error_t type_union_contains(char **types, size_t n_types,
                                               const char *value,
                                               int *out_contains) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_contains)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_contains = 0;
  if (!types || !value)
    return CDD_C_SUCCESS;
  for (i = 0; i < n_types; ++i) {
    if (types[i] && strcmp(types[i], value) == 0) {
      *out_contains = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Writes schema type field to JSON object.
 *
 * @param[in,out] obj The JSON object to populate.
 * @param[in] type The type name string.
 * @param[in] nullable Non-zero if the type is nullable.
 * @return CDD_C_SUCCESS on success.
 */
C_CDD_EXPORT cdd_c_error_t write_schema_type(JSON_Object *obj, const char *type,
                                             int nullable) {
  cdd_c_error_t rc;
  if (!obj || !type)
    return CDD_C_SUCCESS;
  if (nullable && strcmp(type, "null") != 0) {
    JSON_Value *type_val = NULL;
    JSON_Array *type_arr = NULL;
    rc = oa_emit_new_array(&type_val, &type_arr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_json_array_append_string(type_arr, type);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_value_free(type_val));
    }
    rc = cdd_json_array_append_string(type_arr, "null");
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_value_free(type_val));
    }
    return cdd_json_object_set_value_safe(obj, "type", type_val);
  }
  return cdd_json_object_set_string(obj, "type", type);
}

/**
 * @brief Writes schema type union field to JSON object.
 *
 * @param[in,out] obj The JSON object to populate.
 * @param[in] type The default type name string.
 * @param[in] nullable Non-zero if the type is nullable.
 * @param[in] type_union Array of union type strings.
 * @param[in] n_type_union Number of elements in type_union array.
 * @return CDD_C_SUCCESS on success.
 */
C_CDD_EXPORT cdd_c_error_t write_schema_type_union(JSON_Object *obj,
                                                   const char *type,
                                                   int nullable,
                                                   char **type_union,
                                                   size_t n_type_union) {
  size_t i;
  cdd_c_error_t rc;
  if (!obj)
    return CDD_C_SUCCESS;
  if (type_union && n_type_union > 0) {
    JSON_Value *type_val = NULL;
    JSON_Array *type_arr = NULL;
    int has_null = 0;
    rc = oa_emit_new_array(&type_val, &type_arr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    for (i = 0; i < n_type_union; ++i) {
      if (type_union[i]) {
        rc = cdd_json_array_append_string(type_arr, type_union[i]);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_json_value_free(type_val));
        }
      }
    }
    if (nullable) {
      rc = type_union_contains(type_union, n_type_union, "null", &has_null);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_json_value_free(type_val));
      }
      if (!has_null) {
        rc = cdd_json_array_append_string(type_arr, "null");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cdd_json_value_free(type_val));
        }
      }
    }
    return cdd_json_object_set_value_safe(obj, "type", type_val);
  }
  if (type) {
    return write_schema_type(obj, type, nullable);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Writes enum any values array to JSON object.
 *
 * @param[in,out] obj The JSON object to populate.
 * @param[in] key The JSON key name.
 * @param[in] values Array of any values.
 * @param[in] n_values Number of values.
 * @return CDD_C_SUCCESS on success.
 */
C_CDD_EXPORT cdd_c_error_t
write_enum_any_values(JSON_Object *obj, const char *key,
                      const struct OpenAPI_Any *values, size_t n_values) {
  JSON_Value *enum_val = NULL;
  JSON_Array *enum_arr = NULL;
  size_t i;
  cdd_c_error_t rc;

  if (!obj || !key || !values || n_values == 0)
    return CDD_C_SUCCESS;

  rc = oa_emit_new_array(&enum_val, &enum_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i < n_values; ++i) {
    JSON_Value *val = NULL;
    rc = any_to_json_value(&values[i], &val);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_value_free(enum_val));
    }
    if (val) {
      rc = cdd_json_array_append_value_safe(enum_arr, val);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_json_value_free(enum_val));
      }
    }
  }

  return cdd_json_object_set_value_safe(obj, key, enum_val);
}

/**
 * @brief Writes any array values to JSON object.
 *
 * @param[in,out] obj The JSON object to populate.
 * @param[in] key The JSON key name.
 * @param[in] values Array of any values.
 * @param[in] n_values Number of values.
 * @return CDD_C_SUCCESS on success.
 */
C_CDD_EXPORT cdd_c_error_t
write_any_array_values(JSON_Object *obj, const char *key,
                       const struct OpenAPI_Any *values, size_t n_values) {
  return write_enum_any_values(obj, key, values, n_values);
}

/**
 * @brief Converts an OpenAPI_Any value to a Parson JSON_Value.
 *
 * @param[in] val The OpenAPI_Any value.
 * @param[out] _out_val Pointer to the allocated JSON_Value.
 * @return CDD_C_SUCCESS on success, CDD_C_ERROR_MEMORY on allocation failure.
 */
C_CDD_EXPORT cdd_c_error_t any_to_json_value(const struct OpenAPI_Any *val,
                                             JSON_Value **_out_val) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!val) {
    *_out_val = NULL;
    return CDD_C_SUCCESS;
  }
  switch (val->type) {
  case OA_ANY_STRING: {
    return cdd_json_value_init_string(val->string ? val->string : "", _out_val);
  }
  case OA_ANY_NUMBER: {
    return cdd_json_value_init_number(val->number, _out_val);
  }
  case OA_ANY_BOOL: {
    return cdd_json_value_init_boolean(val->boolean ? 1 : 0, _out_val);
  }
  case OA_ANY_NULL: {
    return cdd_json_value_init_null(_out_val);
  }
  case OA_ANY_JSON: {
    if (val->json) {
      JSON_Value *parsed = NULL;
      cdd_c_error_t rc_p = cdd_json_parse_string(val->json, &parsed);
      if (rc_p == CDD_C_SUCCESS) {
        *_out_val = parsed;
        return rc_p;
      }
      if (rc_p == CDD_C_ERROR_MEMORY)
        return rc_p;
    }
    return cdd_json_value_init_string(val->json ? val->json : "", _out_val);
  }
  default:
    break;
  }
  *_out_val = NULL;
  return CDD_C_SUCCESS;
}

/**
 * @brief Construct an inline schema definition for Multipart fields.
 *
 * @param[in,out] parent The parent JSON object.
 * @param[in] key The property key name.
 * @param[in] ref The schema reference holding multipart fields.
 * @return CDD_C_SUCCESS on success.
 */
static cdd_c_error_t
write_multipart_schema(JSON_Object *parent, const char *key,
                       const struct OpenAPI_SchemaRef *ref) {
  JSON_Value *sch_val = NULL;
  JSON_Object *sch_obj = NULL;
  JSON_Value *props_val = NULL;
  JSON_Object *props_obj = NULL;
  size_t i;
  cdd_c_error_t rc;

  rc = oa_emit_new_object(&sch_val, &sch_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = oa_emit_new_object(&props_val, &props_obj);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(sch_val));
  }

  rc = cdd_json_object_set_string(sch_obj, "type", "object");
  if (rc != CDD_C_SUCCESS) {
    cdd_c_error_t f1 = cdd_json_value_free(props_val);
    cdd_c_error_t f2 = cdd_json_value_free(sch_val);
    return cdd_c_keep_err(rc, cdd_c_keep_err(f1, f2));
  }

  for (i = 0; i < ref->n_multipart_fields; ++i) {
    const struct OpenAPI_MultipartField *f = &ref->multipart_fields[i];
    JSON_Value *prop_val = NULL;
    JSON_Object *prop_obj = NULL;

    rc = oa_emit_new_object(&prop_val, &prop_obj);
    if (rc != CDD_C_SUCCESS) {
      cdd_c_error_t f1 = cdd_json_value_free(props_val);
      cdd_c_error_t f2 = cdd_json_value_free(sch_val);
      return cdd_c_keep_err(rc, cdd_c_keep_err(f1, f2));
    }

    if (f->is_binary) {
      rc = cdd_json_object_set_string(prop_obj, "type", "string");
      if (rc != CDD_C_SUCCESS) {
        cdd_c_error_t f0 = cdd_json_value_free(prop_val);
        cdd_c_error_t f1 = cdd_json_value_free(props_val);
        cdd_c_error_t f2 = cdd_json_value_free(sch_val);
        return cdd_c_keep_err(rc, cdd_c_keep_err(f0, cdd_c_keep_err(f1, f2)));
      }
      rc = cdd_json_object_set_string(prop_obj, "format", "binary");
      if (rc != CDD_C_SUCCESS) {
        cdd_c_error_t f0 = cdd_json_value_free(prop_val);
        cdd_c_error_t f1 = cdd_json_value_free(props_val);
        cdd_c_error_t f2 = cdd_json_value_free(sch_val);
        return cdd_c_keep_err(rc, cdd_c_keep_err(f0, cdd_c_keep_err(f1, f2)));
      }
    } else {
      rc = cdd_json_object_set_string(prop_obj, "type",
                                      f->type ? f->type : "string");
      if (rc != CDD_C_SUCCESS) {
        cdd_c_error_t f0 = cdd_json_value_free(prop_val);
        cdd_c_error_t f1 = cdd_json_value_free(props_val);
        cdd_c_error_t f2 = cdd_json_value_free(sch_val);
        return cdd_c_keep_err(rc, cdd_c_keep_err(f0, cdd_c_keep_err(f1, f2)));
      }
    }
    rc = cdd_json_object_set_value_safe(
        props_obj, f->name ? f->name : "unknown", prop_val);
    if (rc != CDD_C_SUCCESS) {
      cdd_c_error_t f1 = cdd_json_value_free(props_val);
      cdd_c_error_t f2 = cdd_json_value_free(sch_val);
      return cdd_c_keep_err(rc, cdd_c_keep_err(f1, f2));
    }
  }

  rc = cdd_json_object_set_value_safe(sch_obj, "properties", props_val);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(sch_val));
  }
  return cdd_json_object_set_value_safe(parent, key, sch_val);
}

/**
 * @brief Serializes the OpenAPI schema example into the target JSON object.
 *
 * @param[in,out] obj The target JSON object.
 * @param[in] example The example value structure.
 * @param[in] example_set Non-zero if the example is set.
 * @return CDD_C_SUCCESS on success.
 */
static cdd_c_error_t write_schema_example(JSON_Object *obj,
                                          const struct OpenAPI_Any *example,
                                          int example_set) {
  JSON_Value *ex_val = NULL;
  cdd_c_error_t rc;
  if (!example_set)
    return CDD_C_SUCCESS;
  rc = any_to_json_value(example, &ex_val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (ex_val) {
    return cdd_json_object_set_value_safe(obj, "example", ex_val);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Writes numeric constraint fields to a JSON schema object.
 *
 * @param[in,out] obj The JSON schema object.
 * @param[in] has_min Non-zero if minimum is set.
 * @param[in] min_val Minimum numeric value.
 * @param[in] exclusive_min Non-zero if minimum is exclusive.
 * @param[in] has_max Non-zero if maximum is set.
 * @param[in] max_val Maximum numeric value.
 * @param[in] exclusive_max Non-zero if maximum is exclusive.
 * @return CDD_C_SUCCESS on success.
 */
C_CDD_EXPORT cdd_c_error_t write_numeric_constraints(
    JSON_Object *obj, int has_min, double min_val, int exclusive_min,
    int has_max, double max_val, int exclusive_max) {
  cdd_c_error_t rc;
  if (!obj)
    return CDD_C_SUCCESS;
  if (has_min) {
    rc = cdd_json_object_set_number(
        obj, exclusive_min ? "exclusiveMinimum" : "minimum", min_val);
    if (rc != CDD_C_SUCCESS)
      return rc;
  } else if (exclusive_min) {
    rc = cdd_json_object_set_boolean(obj, "exclusiveMinimum", 1);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (has_max) {
    return cdd_json_object_set_number(
        obj, exclusive_max ? "exclusiveMaximum" : "maximum", max_val);
  }
  if (exclusive_max) {
    return cdd_json_object_set_boolean(obj, "exclusiveMaximum", 1);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Writes string constraint fields to a JSON schema object.
 *
 * @param[in,out] obj The JSON schema object.
 * @param[in] has_min_len Non-zero if minLength is set.
 * @param[in] min_len Minimum string length.
 * @param[in] has_max_len Non-zero if maxLength is set.
 * @param[in] max_len Maximum string length.
 * @param[in] pattern Optional regex pattern string.
 * @return CDD_C_SUCCESS on success.
 */
C_CDD_EXPORT cdd_c_error_t
write_string_constraints(JSON_Object *obj, int has_min_len, size_t min_len,
                         int has_max_len, size_t max_len, const char *pattern) {
  cdd_c_error_t rc;
  if (!obj)
    return CDD_C_SUCCESS;
  if (has_min_len) {
    rc = cdd_json_object_set_number(obj, "minLength", (double)min_len);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (has_max_len) {
    rc = cdd_json_object_set_number(obj, "maxLength", (double)max_len);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (pattern) {
    return cdd_json_object_set_string(obj, "pattern", pattern);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Writes array constraint fields to a JSON schema object.
 *
 * @param[in,out] obj The JSON schema object.
 * @param[in] has_min_items Non-zero if minItems is set.
 * @param[in] min_items Minimum item count.
 * @param[in] has_max_items Non-zero if maxItems is set.
 * @param[in] max_items Maximum item count.
 * @param[in] unique_items Non-zero if uniqueItems is true.
 * @return CDD_C_SUCCESS on success.
 */
C_CDD_EXPORT cdd_c_error_t
write_array_constraints(JSON_Object *obj, int has_min_items, size_t min_items,
                        int has_max_items, size_t max_items, int unique_items) {
  cdd_c_error_t rc;
  if (!obj)
    return CDD_C_SUCCESS;
  if (has_min_items) {
    rc = cdd_json_object_set_number(obj, "minItems", (double)min_items);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (has_max_items) {
    rc = cdd_json_object_set_number(obj, "maxItems", (double)max_items);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (unique_items) {
    return cdd_json_object_set_boolean(obj, "uniqueItems", 1);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Writes items schema fields for an array schema.
 *
 * @param[in,out] item_obj The items JSON schema object.
 * @param[in] ref The OpenAPI schema reference holding item constraints.
 * @return CDD_C_SUCCESS on success.
 */
C_CDD_EXPORT cdd_c_error_t write_items_schema_fields(
    JSON_Object *item_obj, const struct OpenAPI_SchemaRef *ref) {
  cdd_c_error_t rc;
  if (!item_obj || !ref)
    return CDD_C_SUCCESS;

  rc = write_numeric_constraints(item_obj, ref->items_has_min,
                                 ref->items_min_val, ref->items_exclusive_min,
                                 ref->items_has_max, ref->items_max_val,
                                 ref->items_exclusive_max);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = write_string_constraints(item_obj, ref->items_has_min_len,
                                ref->items_min_len, ref->items_has_max_len,
                                ref->items_max_len, ref->items_pattern);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = write_array_constraints(item_obj, ref->items_has_min_items,
                               ref->items_min_items, ref->items_has_max_items,
                               ref->items_max_items, ref->items_unique_items);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = write_schema_example(item_obj, &ref->items_example,
                            ref->items_example_set);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (ref->n_items_examples > 0) {
    rc = write_any_array_values(item_obj, "examples", ref->items_examples,
                                ref->n_items_examples);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (ref->items_format) {
    rc = cdd_json_object_set_string(item_obj, "format", ref->items_format);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (ref->items_collection_format) {
    rc = cdd_json_object_set_string(item_obj, "collectionFormat",
                                    ref->items_collection_format);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (ref->items_content_media_type) {
    rc = cdd_json_object_set_string(item_obj, "contentMediaType",
                                    ref->items_content_media_type);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (ref->items_content_schema) {
    rc = write_schema_ref(item_obj, "contentSchema", ref->items_content_schema);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (ref->items_content_encoding) {
    rc = cdd_json_object_set_string(item_obj, "contentEncoding",
                                    ref->items_content_encoding);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (ref->n_items_enum_values > 0) {
    rc = write_enum_any_values(item_obj, "enum", ref->items_enum_values,
                               ref->n_items_enum_values);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (ref->items_const_value_set) {
    JSON_Value *const_val = NULL;
    rc = any_to_json_value(&ref->items_const_value, &const_val);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (const_val) {
      rc = cdd_json_object_set_value_safe(item_obj, "const", const_val);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  if (ref->items_default_value_set) {
    JSON_Value *def_val = NULL;
    rc = any_to_json_value(&ref->items_default_value, &def_val);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (def_val) {
      rc = cdd_json_object_set_value_safe(item_obj, "default", def_val);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  if (ref->items_extra_json) {
    return merge_schema_extras_object_openapi(item_obj, ref->items_extra_json);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Resolves the schema ref keyword string ($ref or $dynamicRef).
 *
 * @param[in] is_dynamic Flag indicating if dynamic ref is used.
 * @param[out] _out_val Pointer to the keyword string output.
 * @return CDD_C_SUCCESS on success.
 */
C_CDD_EXPORT cdd_c_error_t schema_ref_keyword(int is_dynamic,
                                              const char **_out_val) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *_out_val = is_dynamic ? "$dynamicRef" : "$ref";
  return CDD_C_SUCCESS;
}

/**
 * @brief Writes a composition sub-schema array (`allOf`, `anyOf`, `oneOf`) onto
 * `sch_obj`.
 *
 * @param[in,out] sch_obj Target schema JSON object.
 * @param[in] key Keyword name (`"allOf"`, `"anyOf"`, `"oneOf"`).
 * @param[in] items Array of sub-schema references.
 * @param[in] n_items Number of sub-schema references.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static cdd_c_error_t
write_schema_comp_array(JSON_Object *sch_obj, const char *key,
                        const struct OpenAPI_SchemaRef *items, size_t n_items) {
  JSON_Value *arr_val = NULL;
  JSON_Array *arr = NULL;
  size_t i;
  cdd_c_error_t rc;

  if (!items || n_items == 0)
    return CDD_C_SUCCESS;

  rc = oa_emit_new_array(&arr_val, &arr);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i < n_items; ++i) {
    JSON_Value *temp_val = NULL;
    JSON_Object *temp_obj = NULL;
    JSON_Value *sub_val = NULL;
    JSON_Value *copied_val = NULL;
    rc = oa_emit_new_object(&temp_val, &temp_obj);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_value_free(arr_val));
    }
    rc = write_schema_ref(temp_obj, "schema", &items[i]);
    if (rc != CDD_C_SUCCESS) {
      cdd_c_error_t f1 = cdd_json_value_free(temp_val);
      cdd_c_error_t f2 = cdd_json_value_free(arr_val);
      return cdd_c_keep_err(rc, cdd_c_keep_err(f1, f2));
    }
    rc = cdd_json_object_get_value(temp_obj, "schema", &sub_val);
    if (rc != CDD_C_SUCCESS) {
      cdd_c_error_t f1 = cdd_json_value_free(temp_val);
      cdd_c_error_t f2 = cdd_json_value_free(arr_val);
      return cdd_c_keep_err(rc, cdd_c_keep_err(f1, f2));
    }
    rc = cdd_json_value_deep_copy(sub_val, &copied_val);
    if (rc != CDD_C_SUCCESS) {
      cdd_c_error_t f1 = cdd_json_value_free(temp_val);
      cdd_c_error_t f2 = cdd_json_value_free(arr_val);
      return cdd_c_keep_err(rc, cdd_c_keep_err(f1, f2));
    }
    rc = cdd_c_keep_err(cdd_json_value_free(temp_val),
                        cdd_json_array_append_value_safe(arr, copied_val));
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_json_value_free(arr_val));
    }
  }
  return cdd_json_object_set_value_safe(sch_obj, key, arr_val);
}

/**
 * @brief Writes the `items` sub-schema object onto an array schema object.
 *
 * @param[in,out] sch_obj Target array schema JSON object.
 * @param[in] ref Source schema reference.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static cdd_c_error_t
write_array_items_object(JSON_Object *sch_obj,
                         const struct OpenAPI_SchemaRef *ref) {
  JSON_Value *item_val = NULL;
  JSON_Object *item_obj = NULL;
  char ref_path[256];
  cdd_c_error_t rc;

  rc = oa_emit_new_object(&item_val, &item_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (ref->inline_type) {
    rc =
        write_schema_type_union(item_obj, ref->inline_type, ref->items_nullable,
                                ref->items_type_union, ref->n_items_type_union);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_item;
  } else if (ref->items_ref) {
    const char *kw = NULL;
    rc = schema_ref_keyword(ref->items_ref_is_dynamic, &kw);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_item;
    rc = cdd_json_object_set_string(item_obj, kw, ref->items_ref);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_item;
  } else {
    int is_prim = 0;
    rc = is_schema_primitive_openapi(ref->ref_name, &is_prim);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_item;
    if (is_prim) {
      rc = write_schema_type_union(item_obj, ref->ref_name, ref->items_nullable,
                                   ref->items_type_union,
                                   ref->n_items_type_union);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_item;
    } else {
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
      sprintf_s(ref_path, sizeof(ref_path), "#/components/schemas/%s",
                ref->ref_name);
#else
      CDD_SNPRINTF(ref_path, sizeof(ref_path), "#/components/schemas/%s",
                   ref->ref_name);
#endif
      rc = cdd_json_object_set_string(item_obj, "$ref", ref_path);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_item;
    }
  }
  rc = write_items_schema_fields(item_obj, ref);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_item;
  return cdd_json_object_set_value_safe(sch_obj, "items", item_val);

cleanup_item: { return cdd_c_keep_err(rc, cdd_json_value_free(item_val)); }
}

/**
 * @brief Writes schema reference or inline definition to parent object.
 *
 * @param[in,out] parent The parent JSON object.
 * @param[in] key Property key name.
 * @param[in] ref The schema reference structure.
 * @return CDD_C_SUCCESS on success.
 */
C_CDD_EXPORT cdd_c_error_t write_schema_ref(
    JSON_Object *parent, const char *key, const struct OpenAPI_SchemaRef *ref) {
  JSON_Value *sch_val = NULL;
  JSON_Object *sch_obj = NULL;
  char ref_path[256];
  cdd_c_error_t rc;

  if (!parent || !key || !ref)
    return CDD_C_SUCCESS;

  if (ref->schema_is_boolean) {
    return cdd_json_object_set_boolean(parent, key,
                                       ref->schema_boolean_value ? 1 : 0);
  }

  /* Case 1: Built-in Multipart Fields (Inline Schema) */
  if (ref->n_multipart_fields > 0) {
    return write_multipart_schema(parent, key, ref);
  }

  rc = oa_emit_new_object(&sch_val, &sch_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* Case 2: Array */
  if (ref->is_array) {
    rc = write_schema_type_union(sch_obj, "array", ref->nullable,
                                 ref->type_union, ref->n_type_union);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
    if (ref->items_schema_is_boolean) {
      rc = cdd_json_object_set_boolean(sch_obj, "items",
                                       ref->items_schema_boolean_value ? 1 : 0);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_sch;
    } else if (ref->inline_type || ref->items_ref || ref->ref_name) {
      rc = write_array_items_object(sch_obj, ref);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_sch;
    }
  } else if (ref->inline_type) {
    rc = write_schema_type_union(sch_obj, ref->inline_type, ref->nullable,
                                 ref->type_union, ref->n_type_union);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  } else if (ref->ref) {
    const char *kw = NULL;
    rc = schema_ref_keyword(ref->ref_is_dynamic, &kw);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
    rc = cdd_json_object_set_string(sch_obj, kw, ref->ref);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  } else if (ref->ref_name) {
    int is_prim = 0;
    rc = is_schema_primitive_openapi(ref->ref_name, &is_prim);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
    if (is_prim) {
      rc = write_schema_type_union(sch_obj, ref->ref_name, ref->nullable,
                                   ref->type_union, ref->n_type_union);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_sch;
    } else {
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
      sprintf_s(ref_path, sizeof(ref_path), "#/components/schemas/%s",
                ref->ref_name);
#else
      CDD_SNPRINTF(ref_path, sizeof(ref_path), "#/components/schemas/%s",
                   ref->ref_name);
#endif
      rc = cdd_json_object_set_string(sch_obj, "$ref", ref_path);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_sch;
    }
  } else if (ref->n_type_union > 0) {
    rc = write_schema_type_union(sch_obj, NULL, ref->nullable, ref->type_union,
                                 ref->n_type_union);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }

  if (ref->format) {
    rc = cdd_json_object_set_string(sch_obj, "format", ref->format);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->collection_format) {
    rc = cdd_json_object_set_string(sch_obj, "collectionFormat",
                                    ref->collection_format);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  rc = write_numeric_constraints(sch_obj, ref->has_min, ref->min_val,
                                 ref->exclusive_min, ref->has_max, ref->max_val,
                                 ref->exclusive_max);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_sch;
  rc = write_string_constraints(sch_obj, ref->has_min_len, ref->min_len,
                                ref->has_max_len, ref->max_len, ref->pattern);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_sch;
  rc = write_array_constraints(sch_obj, ref->has_min_items, ref->min_items,
                               ref->has_max_items, ref->max_items,
                               ref->unique_items);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_sch;

  if (ref->has_multiple_of) {
    rc = cdd_json_object_set_number(sch_obj, "multipleOf", ref->multiple_of);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->has_min_properties) {
    rc = cdd_json_object_set_number(sch_obj, "minProperties",
                                    (double)ref->min_properties);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->has_max_properties) {
    rc = cdd_json_object_set_number(sch_obj, "maxProperties",
                                    (double)ref->max_properties);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }

  rc = write_schema_comp_array(sch_obj, "allOf", ref->all_of, ref->n_all_of);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_sch;
  rc = write_schema_comp_array(sch_obj, "anyOf", ref->any_of, ref->n_any_of);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_sch;
  rc = write_schema_comp_array(sch_obj, "oneOf", ref->one_of, ref->n_one_of);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_sch;

  if (ref->not_schema) {
    rc = write_schema_ref(sch_obj, "not", ref->not_schema);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->if_schema) {
    rc = write_schema_ref(sch_obj, "if", ref->if_schema);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->then_schema) {
    rc = write_schema_ref(sch_obj, "then", ref->then_schema);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->else_schema) {
    rc = write_schema_ref(sch_obj, "else", ref->else_schema);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->content_media_type) {
    rc = cdd_json_object_set_string(sch_obj, "contentMediaType",
                                    ref->content_media_type);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->content_schema) {
    rc = write_schema_ref(sch_obj, "contentSchema", ref->content_schema);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->content_encoding) {
    rc = cdd_json_object_set_string(sch_obj, "contentEncoding",
                                    ref->content_encoding);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->summary && (ref->ref_name || ref->ref)) {
    rc = cdd_json_object_set_string(sch_obj, "summary", ref->summary);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->description) {
    rc = cdd_json_object_set_string(sch_obj, "description", ref->description);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->external_docs_set) {
    rc = write_external_docs(sch_obj, "externalDocs", &ref->external_docs);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  rc = write_discriminator_object(sch_obj, &ref->discriminator,
                                  ref->discriminator_set);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_sch;
  rc = write_xml_object(sch_obj, &ref->xml, ref->xml_set);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_sch;
  if (ref->deprecated_set) {
    rc = cdd_json_object_set_boolean(sch_obj, "deprecated",
                                     ref->deprecated ? 1 : 0);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->read_only_set) {
    rc = cdd_json_object_set_boolean(sch_obj, "readOnly",
                                     ref->read_only ? 1 : 0);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->write_only_set) {
    rc = cdd_json_object_set_boolean(sch_obj, "writeOnly",
                                     ref->write_only ? 1 : 0);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->const_value_set) {
    JSON_Value *const_val = NULL;
    rc = any_to_json_value(&ref->const_value, &const_val);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
    if (const_val) {
      rc = cdd_json_object_set_value_safe(sch_obj, "const", const_val);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_sch;
    }
  }
  rc = write_schema_example(sch_obj, &ref->example, ref->example_set);
  if (rc != CDD_C_SUCCESS)
    goto cleanup_sch;
  if (ref->n_examples > 0 && ref->examples) {
    rc = write_enum_any_values(sch_obj, "examples", ref->examples,
                               ref->n_examples);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->n_enum_values > 0) {
    rc = write_enum_any_values(sch_obj, "enum", ref->enum_values,
                               ref->n_enum_values);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }
  if (ref->default_value_set) {
    JSON_Value *def_val = NULL;
    rc = any_to_json_value(&ref->default_value, &def_val);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
    if (def_val) {
      rc = cdd_json_object_set_value_safe(sch_obj, "default", def_val);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_sch;
    }
  }
  if (ref->schema_extra_json) {
    rc = merge_schema_extras_object_openapi(sch_obj, ref->schema_extra_json);
    if (rc != CDD_C_SUCCESS)
      goto cleanup_sch;
  }

  return cdd_json_object_set_value_safe(parent, key, sch_val);

cleanup_sch: { return cdd_c_keep_err(rc, cdd_json_value_free(sch_val)); }
}

/**
 * @brief Constructs and writes schema from simple type and items type strings.
 *
 * @param[in,out] parent The parent JSON object.
 * @param[in] key Property key name.
 * @param[in] type Type name string.
 * @param[in] is_array Non-zero if array type.
 * @param[in] items_type Items type string for arrays.
 * @return CDD_C_SUCCESS on success.
 */
C_CDD_EXPORT cdd_c_error_t write_schema_from_type_fields(
    JSON_Object *parent, const char *key, const char *type, int is_array,
    const char *items_type) {
  JSON_Value *sch_val = NULL;
  JSON_Object *sch_obj = NULL;
  char ref_path[128];
  cdd_c_error_t rc;

  rc = oa_emit_new_object(&sch_val, &sch_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (is_array) {
    rc = cdd_json_object_set_string(sch_obj, "type", "array");
    if (rc != CDD_C_SUCCESS)
      goto cleanup_type_sch;
    if (items_type) {
      JSON_Value *item_val = NULL;
      JSON_Object *item_obj = NULL;
      int is_prim = 0;
      rc = oa_emit_new_object(&item_val, &item_obj);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_type_sch;
      rc = is_schema_primitive_openapi(items_type, &is_prim);
      if (rc != CDD_C_SUCCESS) {
        cdd_c_error_t f1 = cdd_json_value_free(item_val);
        cdd_c_error_t f2 = cdd_json_value_free(sch_val);
        return cdd_c_keep_err(rc, cdd_c_keep_err(f1, f2));
      }
      if (is_prim) {
        rc = cdd_json_object_set_string(item_obj, "type", items_type);
        if (rc != CDD_C_SUCCESS) {
          cdd_c_error_t f1 = cdd_json_value_free(item_val);
          cdd_c_error_t f2 = cdd_json_value_free(sch_val);
          return cdd_c_keep_err(rc, cdd_c_keep_err(f1, f2));
        }
      } else {
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
        sprintf_s(ref_path, sizeof(ref_path), "#/components/schemas/%s",
                  items_type);
#else
        CDD_SNPRINTF(ref_path, sizeof(ref_path), "#/components/schemas/%s",
                     items_type);
#endif
        rc = cdd_json_object_set_string(item_obj, "$ref", ref_path);
        if (rc != CDD_C_SUCCESS) {
          cdd_c_error_t f1 = cdd_json_value_free(item_val);
          cdd_c_error_t f2 = cdd_json_value_free(sch_val);
          return cdd_c_keep_err(rc, cdd_c_keep_err(f1, f2));
        }
      }
      rc = cdd_json_object_set_value_safe(sch_obj, "items", item_val);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_type_sch;
    }
    return cdd_json_object_set_value_safe(parent, key, sch_val);
  }

  {
    int is_prim = 0;
    if (type) {
      rc = is_schema_primitive_openapi(type, &is_prim);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_type_sch;
    }
    if (type && (is_prim || strcmp(type, "array") == 0)) {
      rc = cdd_json_object_set_string(sch_obj, "type", type);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_type_sch;
    } else if (type) {
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
      sprintf_s(ref_path, sizeof(ref_path), "#/components/schemas/%s", type);
#else
      CDD_SNPRINTF(ref_path, sizeof(ref_path), "#/components/schemas/%s", type);
#endif
      rc = cdd_json_object_set_string(sch_obj, "$ref", ref_path);
      if (rc != CDD_C_SUCCESS)
        goto cleanup_type_sch;
    } else {
      rc = cdd_json_object_set_string(sch_obj, "type", "string");
      if (rc != CDD_C_SUCCESS)
        goto cleanup_type_sch;
    }
  }

  return cdd_json_object_set_value_safe(parent, key, sch_val);

cleanup_type_sch: { return cdd_c_keep_err(rc, cdd_json_value_free(sch_val)); }
}
