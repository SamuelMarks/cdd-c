/**
 * @file openapi_schema_registry.c
 * @brief Inline schema registration and naming utilities.
 * @author Samuel Marks
 */

/* clang-format off */
#include "c_cdd/memory.h"
#include "openapi/parse/openapi_internal.h"
/* clang-format on */

/**
 * @brief Applies type/items information from a SchemaRef to an
 * OpenAPI_Parameter.
 *
 * @param[in,out] out_param Parameter to update.
 * @param[in] schema_ref Source schema reference.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
cdd_c_error_t
apply_schema_ref_to_param(struct OpenAPI_Parameter *out_param,
                          const struct OpenAPI_SchemaRef *schema_ref) {
  cdd_c_error_t rc;
  if (!out_param || !schema_ref)
    return CDD_C_SUCCESS;
  if (!schema_ref->ref_name && !schema_ref->inline_type &&
      !schema_ref->is_array)
    return CDD_C_SUCCESS;

  if (out_param->type) {
    C_CDD_FREE(out_param->type);
    out_param->type = NULL;
  }
  if (out_param->items_type) {
    C_CDD_FREE(out_param->items_type);
    out_param->items_type = NULL;
  }

  if (schema_ref->is_array) {
    out_param->is_array = 1;
    rc = c_cdd_strdup("array", &out_param->type);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (schema_ref->inline_type) {
      rc = c_cdd_strdup(schema_ref->inline_type, &out_param->items_type);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(out_param->type);
        out_param->type = NULL;
        return rc;
      }
    }
    if (schema_ref->ref_name) {
      if (out_param->items_type) {
        C_CDD_FREE(out_param->items_type);
        out_param->items_type = NULL;
      }
      rc = c_cdd_strdup(schema_ref->ref_name, &out_param->items_type);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(out_param->type);
        out_param->type = NULL;
        return rc;
      }
    }
    return CDD_C_SUCCESS;
  }

  out_param->is_array = 0;
  if (schema_ref->inline_type) {
    rc = c_cdd_strdup(schema_ref->inline_type, &out_param->type);
    if (rc != CDD_C_SUCCESS)
      return rc;
  } else {
    rc = c_cdd_strdup(schema_ref->ref_name, &out_param->type);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Applies type/items information from a SchemaRef to an OpenAPI_Header.
 *
 * @param[in,out] out_hdr Header to update.
 * @param[in] schema_ref Source schema reference.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
cdd_c_error_t
apply_schema_ref_to_header(struct OpenAPI_Header *out_hdr,
                           const struct OpenAPI_SchemaRef *schema_ref) {
  cdd_c_error_t rc;
  if (!out_hdr || !schema_ref)
    return CDD_C_SUCCESS;
  if (!schema_ref->ref_name && !schema_ref->inline_type &&
      !schema_ref->is_array)
    return CDD_C_SUCCESS;

  if (out_hdr->type) {
    C_CDD_FREE(out_hdr->type);
    out_hdr->type = NULL;
  }
  if (out_hdr->items_type) {
    C_CDD_FREE(out_hdr->items_type);
    out_hdr->items_type = NULL;
  }

  if (schema_ref->is_array) {
    out_hdr->is_array = 1;
    rc = c_cdd_strdup("array", &out_hdr->type);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (schema_ref->inline_type) {
      rc = c_cdd_strdup(schema_ref->inline_type, &out_hdr->items_type);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(out_hdr->type);
        out_hdr->type = NULL;
        return rc;
      }
    }
    if (schema_ref->ref_name) {
      if (out_hdr->items_type) {
        C_CDD_FREE(out_hdr->items_type);
        out_hdr->items_type = NULL;
      }
      rc = c_cdd_strdup(schema_ref->ref_name, &out_hdr->items_type);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(out_hdr->type);
        out_hdr->type = NULL;
        return rc;
      }
    }
    return CDD_C_SUCCESS;
  }

  out_hdr->is_array = 0;
  if (schema_ref->inline_type) {
    rc = c_cdd_strdup(schema_ref->inline_type, &out_hdr->type);
    if (rc != CDD_C_SUCCESS)
      return rc;
  } else {
    rc = c_cdd_strdup(schema_ref->ref_name, &out_hdr->type);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if a schema name is already registered in an OpenAPI_Spec.
 *
 * @param[in] spec OpenAPI specification to inspect.
 * @param[in] name Schema name to check.
 * @param[out] out_in_use Set to 1 if in use, 0 if free.
 * @return CDD_C_SUCCESS on success, or error code on invalid argument.
 */
cdd_c_error_t schema_name_in_use(const struct OpenAPI_Spec *spec,
                                 const char *name, int *out_in_use) {
  size_t i;
  if (!out_in_use)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_in_use = 0;
  if (!spec || !name)
    return CDD_C_SUCCESS;
  for (i = 0; i < spec->n_defined_schemas; ++i) {
    if (spec->defined_schema_names && spec->defined_schema_names[i] &&
        strcmp(spec->defined_schema_names[i], name) == 0) {
      *out_in_use = 1;
      return CDD_C_SUCCESS;
    }
  }
  for (i = 0; i < spec->n_raw_schemas; ++i) {
    if (spec->raw_schema_names && spec->raw_schema_names[i] &&
        strcmp(spec->raw_schema_names[i], name) == 0) {
      *out_in_use = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Sanitizes a string into a valid OpenAPI component key
 * (`[A-Za-z0-9._-]`).
 *
 * @param[in] name Raw name string.
 * @param[out] _out_val Newly allocated sanitized component name.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
cdd_c_error_t sanitize_component_name(const char *name, char **_out_val) {
  size_t i, len;
  char *out;

  if (!_out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (!name || !*name) {
    return c_cdd_strdup("InlineSchema", _out_val);
  }
  len = strlen(name);
  out = (char *)C_CDD_CALLOC(len + 1, sizeof(char));
  if (!out) {
    *_out_val = NULL;
    return CDD_C_ERROR_MEMORY;
  }
  for (i = 0; i < len; ++i) {
    const char c = name[i];
    if (((c >= 'a') & (c <= 'z')) | ((c >= 'A') & (c <= 'Z')) |
        ((c >= '0') & (c <= '9')) | (c == '.') | (c == '_') | (c == '-')) {
      out[i] = c;
    } else {
      out[i] = '_';
    }
  }
  *_out_val = out;
  return CDD_C_SUCCESS;
}

/**
 * @brief Generates a unique schema name in `spec` based on `base`.
 *
 * @param[in] spec OpenAPI specification context.
 * @param[in] base Base schema name.
 * @param[out] _out_val Newly allocated unique schema name.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t make_unique_schema_name(const struct OpenAPI_Spec *spec,
                                      const char *base, char **_out_val) {
  size_t attempt = 0;
  int in_use = 0;
  cdd_c_error_t rc;

  if (!_out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (!base) {
    *_out_val = NULL;
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  rc = schema_name_in_use(spec, base, &in_use);
  if (!in_use) {
    return cdd_c_keep_err(c_cdd_strdup(base, _out_val), rc);
  }
  for (attempt = 1; attempt < 5; ++attempt) {
    char buf[256];
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
    sprintf_s(buf, sizeof(buf), "%s_%lu", base, (unsigned long)attempt);
#else
    CDD_SNPRINTF(buf, sizeof(buf), "%s_%lu", base, (unsigned long)attempt);
#endif
    rc = schema_name_in_use(spec, buf, &in_use);
    if (!in_use) {
      return cdd_c_keep_err(c_cdd_strdup(buf, _out_val), rc);
    }
  }
  *_out_val = NULL;
  return CDD_C_ERROR_NOT_FOUND;
}

/**
 * @brief Checks if a JSON array of type strings contains `type`.
 *
 * @param[in] arr JSON array of type strings.
 * @param[in] type Target type string to find.
 * @param[out] out_includes Set to 1 if present, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on invalid argument.
 */
cdd_c_error_t schema_type_array_includes(const JSON_Array *arr,
                                         const char *type, int *out_includes) {
  size_t i;
  if (!out_includes)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_includes = 0;
  if (!arr || !type)
    return CDD_C_SUCCESS;
  for (i = 0; i < arr->count; ++i) {
    const JSON_Value *elem = arr->items[i];
    if (elem->type == JSONString && strcmp(elem->string_val, type) == 0) {
      *out_includes = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if a JSON schema object represents an object-like structure.
 *
 * @param[in] schema_obj JSON object representing the schema.
 * @param[out] out_is_obj Set to 1 if object-like, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on invalid argument.
 */
cdd_c_error_t schema_object_is_object_like(const JSON_Object *schema_obj,
                                           int *out_is_obj) {
  const char *type = NULL;
  JSON_Array *type_arr = NULL;
  JSON_Object *props_obj = NULL;
  JSON_Array *comb = NULL;
  int inc = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_is_obj)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_is_obj = 0;
  if (!schema_obj)
    return CDD_C_SUCCESS;
  rc = cdd_json_object_get_string(schema_obj, "type", &type);
  if (rc == CDD_C_SUCCESS && strcmp(type, "object") == 0) {
    *out_is_obj = 1;
    return rc;
  }
  rc = cdd_json_object_get_array(schema_obj, "type", &type_arr);
  if (rc == CDD_C_SUCCESS) {
    cdd_c_error_t rc_inc = schema_type_array_includes(type_arr, "object", &inc);
    if (inc) {
      *out_is_obj = 1;
      return cdd_c_keep_err(rc_inc, rc);
    }
  }
  rc = cdd_json_object_get_object(schema_obj, "properties", &props_obj);
  if (rc == CDD_C_SUCCESS) {
    *out_is_obj = 1;
    return rc;
  }
  rc = cdd_json_object_get_array(schema_obj, "allOf", &comb);
  if (rc == CDD_C_SUCCESS) {
    *out_is_obj = 1;
    return rc;
  }
  rc = cdd_json_object_get_array(schema_obj, "anyOf", &comb);
  if (rc == CDD_C_SUCCESS) {
    *out_is_obj = 1;
    return rc;
  }
  rc = cdd_json_object_get_array(schema_obj, "oneOf", &comb);
  if (rc == CDD_C_SUCCESS) {
    *out_is_obj = 1;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a parsed struct schema definition to `spec->defined_schemas`.
 *
 * @param[in,out] spec Target OpenAPI specification.
 * @param[in] schema_name Owned schema name string (ownership transferred on
 * success).
 * @param[in] schema_fields Parsed struct fields (ownership transferred on
 * success).
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t append_defined_schema(struct OpenAPI_Spec *spec,
                                    char *schema_name,
                                    struct StructFields *schema_fields) {
  size_t i;
  size_t new_count;
  char **new_names = NULL;
  char **new_ids = NULL;
  char **new_anchors = NULL;
  char **new_dyn_anchors = NULL;
  struct StructFields *new_schemas = NULL;

  if (!spec || !schema_name || !schema_fields)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  new_count = spec->n_defined_schemas + 1;
  new_names = (char **)C_CDD_CALLOC(new_count, sizeof(char *));
  new_ids = (char **)C_CDD_CALLOC(new_count, sizeof(char *));
  new_anchors = (char **)C_CDD_CALLOC(new_count, sizeof(char *));
  new_dyn_anchors = (char **)C_CDD_CALLOC(new_count, sizeof(char *));
  new_schemas = (struct StructFields *)C_CDD_CALLOC(
      new_count, sizeof(struct StructFields));
  if (!new_names || !new_ids || !new_anchors || !new_dyn_anchors ||
      !new_schemas) {
    C_CDD_FREE(new_names);
    C_CDD_FREE(new_ids);
    C_CDD_FREE(new_anchors);
    C_CDD_FREE(new_dyn_anchors);
    C_CDD_FREE(new_schemas);
    return CDD_C_ERROR_MEMORY;
  }

  if (spec->defined_schema_names) {
    for (i = 0; i < spec->n_defined_schemas; ++i)
      new_names[i] = spec->defined_schema_names[i];
  }
  if (spec->defined_schema_ids) {
    for (i = 0; i < spec->n_defined_schemas; ++i)
      new_ids[i] = spec->defined_schema_ids[i];
  }
  if (spec->defined_schema_anchors) {
    for (i = 0; i < spec->n_defined_schemas; ++i)
      new_anchors[i] = spec->defined_schema_anchors[i];
  }
  if (spec->defined_schema_dynamic_anchors) {
    for (i = 0; i < spec->n_defined_schemas; ++i)
      new_dyn_anchors[i] = spec->defined_schema_dynamic_anchors[i];
  }
  if (spec->defined_schemas) {
    for (i = 0; i < spec->n_defined_schemas; ++i)
      new_schemas[i] = spec->defined_schemas[i];
  }

  new_names[new_count - 1] = schema_name;
  new_ids[new_count - 1] = NULL;
  new_anchors[new_count - 1] = NULL;
  new_dyn_anchors[new_count - 1] = NULL;
  new_schemas[new_count - 1] = *schema_fields;

  C_CDD_FREE(spec->defined_schema_names);
  C_CDD_FREE(spec->defined_schema_ids);
  C_CDD_FREE(spec->defined_schema_anchors);
  C_CDD_FREE(spec->defined_schema_dynamic_anchors);
  C_CDD_FREE(spec->defined_schemas);
  spec->defined_schema_names = new_names;
  spec->defined_schema_ids = new_ids;
  spec->defined_schema_anchors = new_anchors;
  spec->defined_schema_dynamic_anchors = new_dyn_anchors;
  spec->defined_schemas = new_schemas;
  spec->n_defined_schemas = new_count;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if a raw JSON schema name already exists in `spec`.
 *
 * @param[in] spec OpenAPI specification to inspect.
 * @param[in] name Schema name to check.
 * @param[out] out_exists Set to 1 if exists, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on invalid argument.
 */
cdd_c_error_t raw_schema_name_exists(const struct OpenAPI_Spec *spec,
                                     const char *name, int *out_exists) {
  size_t i;
  if (!out_exists)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_exists = 0;
  if (!spec || !name)
    return CDD_C_SUCCESS;
  for (i = 0; i < spec->n_raw_schemas; ++i) {
    if (spec->raw_schema_names && spec->raw_schema_names[i] &&
        strcmp(spec->raw_schema_names[i], name) == 0) {
      *out_exists = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Frees a serialized JSON string (`*_free` destructor alias).
 *
 * @param[in,out] s Heap string returned by JSON serialization.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t reg_serialized_str_free(char *s) {
  return cdd_json_free_serialized_string(s);
}

/**
 * @brief Frees `p` and returns `err`.
 *
 * @param[in,out] p Heap pointer to free.
 * @param[in] err Error code to return.
 * @return `err`.
 */
static cdd_c_error_t reg_free_and_return(void *p, cdd_c_error_t err) {
  C_CDD_FREE(p);
  return err;
}

/**
 * @brief Serializes `schema_val` to a JSON string (supporting test fault
 * injection via `g_cdd_fail_raw_schema_serialize`).
 *
 * @param[in] schema_val Schema JSON value to serialize.
 * @param[out] out_raw_json Allocated serialized JSON string.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static cdd_c_error_t serialize_raw_schema_val(const JSON_Value *schema_val,
                                              char **out_raw_json) {
#ifdef CDD_BUILD_TESTS
  extern C_CDD_EXPORT int g_cdd_fail_raw_schema_serialize;
  if (g_cdd_fail_raw_schema_serialize &&
      --g_cdd_fail_raw_schema_serialize == 0) {
    *out_raw_json = NULL;
    return CDD_C_ERROR_MEMORY;
  }
#endif
  return cdd_json_serialize_to_string(schema_val, out_raw_json);
}

/**
 * @brief Serializes and appends a raw JSON schema value to
 * `spec->raw_schema_json`.
 *
 * @param[in,out] spec Target OpenAPI specification.
 * @param[in] name Schema name.
 * @param[in] schema_val JSON value of the schema.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t append_raw_schema(struct OpenAPI_Spec *spec, const char *name,
                                const JSON_Value *schema_val) {
  size_t i;
  size_t new_count;
  char **new_names = NULL;
  char **new_json = NULL;
  char *dup_name = NULL;
  char *dup_json = NULL;
  char *raw_json = NULL;
  int exists = 0;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free;

  if (!spec || !name || !schema_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = raw_schema_name_exists(spec, name, &exists);
  if (exists)
    return rc;

  rc = serialize_raw_schema_val(schema_val, &raw_json);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_cdd_strdup(raw_json, &dup_json);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, reg_serialized_str_free(raw_json));
  }
  rc_free = reg_serialized_str_free(raw_json);

  rc = c_cdd_strdup(name, &dup_name);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(dup_json);
    return rc;
  }

  new_count = spec->n_raw_schemas + 1;
  new_names = (char **)C_CDD_CALLOC(new_count, sizeof(char *));
  new_json = (char **)C_CDD_CALLOC(new_count, sizeof(char *));
  if (!new_names || !new_json) {
    C_CDD_FREE(new_names);
    C_CDD_FREE(new_json);
    C_CDD_FREE(dup_name);
    C_CDD_FREE(dup_json);
    return CDD_C_ERROR_MEMORY;
  }

  if (spec->raw_schema_names) {
    for (i = 0; i < spec->n_raw_schemas; ++i)
      new_names[i] = spec->raw_schema_names[i];
  }
  if (spec->raw_schema_json) {
    for (i = 0; i < spec->n_raw_schemas; ++i)
      new_json[i] = spec->raw_schema_json[i];
  }
  new_names[new_count - 1] = dup_name;
  new_json[new_count - 1] = dup_json;

  C_CDD_FREE(spec->raw_schema_names);
  C_CDD_FREE(spec->raw_schema_json);
  spec->raw_schema_names = new_names;
  spec->raw_schema_json = new_json;
  spec->n_raw_schemas = new_count;
  return rc_free;
}

/**
 * @brief Registers an inline object schema into `spec` and outputs its
 * registered name.
 *
 * @param[in,out] spec Target OpenAPI specification.
 * @param[in] base_name Suggested base name for the inline schema.
 * @param[in] schema_obj JSON object of the inline schema.
 * @param[in] schema_val Wrapping JSON value of the inline schema.
 * @param[out] out_name Borrowed pointer to the registered schema name in
 * `spec`.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t register_inline_schema(struct OpenAPI_Spec *spec,
                                     const char *base_name,
                                     const JSON_Object *schema_obj,
                                     const JSON_Value *schema_val,
                                     char **out_name) {
  struct StructFields tmp;
  char *sanitized = NULL;
  char *unique = NULL;
  int has_comp = 0;
  cdd_c_error_t rc;

  if (!spec || !base_name || !schema_obj || !out_name)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = struct_fields_init(&tmp);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = json_object_to_struct_fields_ex(schema_obj, &tmp, NULL, base_name);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, struct_fields_free(&tmp));
  }

  rc = sanitize_component_name(base_name, &sanitized);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, struct_fields_free(&tmp));
  }

  rc = make_unique_schema_name(spec, sanitized, &unique);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(sanitized);
    return cdd_c_keep_err(rc, struct_fields_free(&tmp));
  }
  C_CDD_FREE(sanitized);

  rc = schema_has_composition(schema_obj, &has_comp);
  if (rc != CDD_C_SUCCESS) {
    return reg_free_and_return(unique,
                               cdd_c_keep_err(rc, struct_fields_free(&tmp)));
  }
  if (has_comp && schema_val) {
    rc = append_raw_schema(spec, unique, schema_val);
    if (rc != CDD_C_SUCCESS) {
      return reg_free_and_return(unique,
                                 cdd_c_keep_err(rc, struct_fields_free(&tmp)));
    }
  }

  rc = append_defined_schema(spec, unique, &tmp);
  if (rc != CDD_C_SUCCESS) {
    return reg_free_and_return(unique,
                               cdd_c_keep_err(rc, struct_fields_free(&tmp)));
  }

  *out_name = unique;
  return CDD_C_SUCCESS;
}

/**
 * @brief Replaces `schema_ref->ref_name` with a duplicate of `name`.
 *
 * @param[in,out] schema_ref Target schema reference.
 * @param[in] name Schema reference name to assign.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t assign_schema_ref_name(struct OpenAPI_SchemaRef *schema_ref,
                                     const char *name) {
  char *dup;
  cdd_c_error_t rc;

  if (!schema_ref || !name)
    return CDD_C_ERROR_INVALID_ARGUMENT;
#ifdef CDD_BUILD_TESTS
  {
    extern C_CDD_EXPORT int g_cdd_fail_assign_ref_name;
    if (g_cdd_fail_assign_ref_name && --g_cdd_fail_assign_ref_name == 0)
      return CDD_C_ERROR_MEMORY;
  }
#endif
  rc = c_cdd_strdup(name, &dup);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (schema_ref->ref_name)
    C_CDD_FREE(schema_ref->ref_name);
  schema_ref->ref_name = dup;
  return CDD_C_SUCCESS;
}

/**
 * @brief Builds a synthetic inline request body schema name
 * (`Inline_<op>_Request`).
 *
 * @param[in] op_id Operation identifier.
 * @param[in] is_item Non-zero if naming an item schema.
 * @param[out] _out_val Newly allocated inline request schema name.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
cdd_c_error_t build_inline_request_name(const char *op_id, int is_item,
                                        char **_out_val) {
  const char *op;
  const char *suffix;
  size_t len;
  char *out;

  if (!_out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  op = (op_id && *op_id) ? op_id : "unnamed";
  suffix = is_item ? "Request_Item" : "Request";
  len = strlen("Inline_") + strlen(op) + 1 + strlen(suffix) + 1;
  out = (char *)C_CDD_MALLOC(len);
  if (!out) {
    *_out_val = NULL;
    return CDD_C_ERROR_MEMORY;
  }
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
  sprintf_s(out, len, "Inline_%s_%s", op, suffix);
#else
  CDD_SNPRINTF(out, len, "Inline_%s_%s", op, suffix);
#endif
  *_out_val = out;
  return CDD_C_SUCCESS;
}

/**
 * @brief Builds a synthetic inline response schema name
 * (`Inline_{op}_Response_{code}`).
 *
 * @param[in] op_id Operation identifier.
 * @param[in] code HTTP status code string.
 * @param[in] is_item Non-zero if naming an item schema.
 * @param[out] _out_val Newly allocated inline response schema name.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
cdd_c_error_t build_inline_response_name(const char *op_id, const char *code,
                                         int is_item, char **_out_val) {
  const char *op;
  const char *resp;
  const char *suffix;
  size_t len;
  char *out;

  if (!_out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  op = (op_id && *op_id) ? op_id : "unnamed";
  resp = (code && *code) ? code : "default";
  suffix = is_item ? "Item" : "";
  len = strlen("Inline_") + strlen(op) + strlen("_Response_") + strlen(resp) +
        (suffix[0] ? 1 + strlen(suffix) : 0) + 1;
  out = (char *)C_CDD_MALLOC(len);
  if (!out) {
    *_out_val = NULL;
    return CDD_C_ERROR_MEMORY;
  }
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
  if (suffix[0]) {
    sprintf_s(out, len, "Inline_%s_Response_%s_%s", op, resp, suffix);
  } else {
    sprintf_s(out, len, "Inline_%s_Response_%s", op, resp);
  }
#else
  if (suffix[0]) {
    CDD_SNPRINTF(out, len, "Inline_%s_Response_%s_%s", op, resp, suffix);
  } else {
    CDD_SNPRINTF(out, len, "Inline_%s_Response_%s", op, resp);
  }
#endif
  *_out_val = out;
  return CDD_C_SUCCESS;
}

/**
 * @brief Builds a synthetic inline querystring parameter schema name.
 *
 * @param[in] param_name Parameter name.
 * @param[out] _out_val Newly allocated inline parameter schema name.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
cdd_c_error_t build_inline_param_name(const char *param_name, char **_out_val) {
  const char *p;
  size_t len;
  char *out;

  if (!_out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  p = (param_name && *param_name) ? param_name : "param";
  len = strlen("Inline_Querystring_") + strlen(p) + 1;
  out = (char *)C_CDD_MALLOC(len);
  if (!out) {
    *_out_val = NULL;
    return CDD_C_ERROR_MEMORY;
  }
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
  sprintf_s(out, len, "Inline_Querystring_%s", p);
#else
  CDD_SNPRINTF(out, len, "Inline_Querystring_%s", p);
#endif
  *_out_val = out;
  return CDD_C_SUCCESS;
}
