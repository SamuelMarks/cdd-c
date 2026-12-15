/**
 * @file arazzo.c
 * @brief Implementation of Arazzo Specification v1.1.0 parser and validator.
 *
 * Parses Arazzo v1.1.0 JSON trees and strings into `struct Arazzo_Spec`,
 * extracts `^x-` specification extensions, resolves `$components.*` reusable
 * references, and validates semantic invariants in strict C89.
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "arazzo/parse/arazzo.h"
#include "arazzo/parse/arazzo_expr.h"
#include "c_cdd/memory.h"
#include "openapi/parse/openapi_internal.h"
#include "openapi/parse/openapi_schema.h"
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/**
 * @brief Frees an `OpenAPI_Any` via a `*_free`-named helper.
 *
 * @param[in,out] val OpenAPI Any value.
 * @return `CDD_C_SUCCESS`.
 */
static cdd_c_error_t arazzo_any_val_free(struct OpenAPI_Any *val) {
  return free_any_value(val);
}

/**
 * @brief Looks up an optional JSON value property on `obj`, setting `*out_val`
 * to NULL when absent while percolating fault injection.
 *
 * @param[in] obj JSON object (may be NULL).
 * @param[in] key Property name.
 * @param[out] out_val Output JSON value pointer or NULL.
 * @return `CDD_C_SUCCESS` on completion, or error code on fault injection.
 */
static cdd_c_error_t arazzo_json_opt_value(const JSON_Object *obj,
                                           const char *key,
                                           JSON_Value **out_val) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_val = NULL;
  rc = cdd_json_object_get_value(obj, key, out_val);
  if (rc == CDD_C_SUCCESS)
    return rc;
  *out_val = NULL;
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up an optional JSON string property on `obj`, setting
 * `*out_str` to NULL when absent or non-string.
 *
 * @param[in] obj JSON object (may be NULL).
 * @param[in] key Property name.
 * @param[out] out_str Output string pointer or NULL.
 * @return `CDD_C_SUCCESS` on completion, or error code on fault injection.
 */
static cdd_c_error_t arazzo_json_opt_string(const JSON_Object *obj,
                                            const char *key,
                                            const char **out_str) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_str = NULL;
  rc = cdd_json_object_get_string(obj, key, out_str);
  if (rc == CDD_C_SUCCESS)
    return rc;
  *out_str = NULL;
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up an optional child `JSON_Object` property on `obj`, setting
 * `*out_obj` to NULL when absent or non-object.
 *
 * @param[in] obj JSON object (may be NULL).
 * @param[in] key Property name.
 * @param[out] out_obj Output child object pointer or NULL.
 * @return `CDD_C_SUCCESS` on completion, or error code on fault injection.
 */
static cdd_c_error_t arazzo_json_opt_object(const JSON_Object *obj,
                                            const char *key,
                                            JSON_Object **out_obj) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_obj = NULL;
  rc = cdd_json_object_get_object(obj, key, out_obj);
  if (rc == CDD_C_SUCCESS)
    return rc;
  *out_obj = NULL;
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up an optional child `JSON_Array` property on `obj`, setting
 * `*out_arr` to NULL when absent or non-array.
 *
 * @param[in] obj JSON object (may be NULL).
 * @param[in] key Property name.
 * @param[out] out_arr Output child array pointer or NULL.
 * @return `CDD_C_SUCCESS` on completion, or error code on fault injection.
 */
static cdd_c_error_t arazzo_json_opt_array(const JSON_Object *obj,
                                           const char *key,
                                           JSON_Array **out_arr) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_arr = NULL;
  rc = cdd_json_object_get_array(obj, key, out_arr);
  if (rc == CDD_C_SUCCESS)
    return rc;
  *out_arr = NULL;
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up an optional numeric property on `obj`, setting `*out_has` to
 * 1 and populating `*out_num` when present and numeric.
 *
 * @param[in] obj JSON object.
 * @param[in] key Property name.
 * @param[out] out_num Output numeric value.
 * @param[out] out_has Receives 1 if numeric property exists, 0 otherwise.
 * @return `CDD_C_SUCCESS` on completion, or error code on fault injection.
 */
static cdd_c_error_t arazzo_json_opt_number(const JSON_Object *obj,
                                            const char *key, double *out_num,
                                            int *out_has) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_num = 0.0;
  *out_has = 0;
  rc = cdd_json_object_get_number(obj, key, out_num);
  if (rc == CDD_C_SUCCESS) {
    *out_has = 1;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Extracts all `^x-` specification extensions from a `JSON_Object` into
 * `ext_list`.
 *
 * @param[in] obj Source JSON object.
 * @param[in,out] ext_list Destination extension list.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on OOM.
 */
static cdd_c_error_t
parse_arazzo_extensions(const JSON_Object *obj,
                        struct Arazzo_ExtensionList *ext_list) {
  size_t i;
  size_t count = 0;
  cdd_c_error_t rc;

  rc = cdd_json_object_get_count(obj, &count);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (i = 0; i < count; ++i) {
    const char *name = NULL;
    rc = cdd_json_object_get_name(obj, i, &name);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (strncmp(name, "x-", 2) == 0) {
      JSON_Value *val_at = NULL;
      struct OpenAPI_Any val;
      memset(&val, 0, sizeof(val));
      rc = cdd_json_object_get_value_at(obj, i, &val_at);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = parse_any_value(val_at, &val);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, arazzo_any_val_free(&val));
      }
      rc = arazzo_extension_list_append(ext_list, name, &val);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, arazzo_any_val_free(&val));
      }
      rc = arazzo_any_val_free(&val);
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Duplicates an optional string field from a `JSON_Object` into
 * `*out_str`.
 *
 * @param[in] obj Source JSON object.
 * @param[in] key Property name.
 * @param[out] out_str Destination string pointer.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on OOM.
 */
static cdd_c_error_t dup_opt_json_str(const JSON_Object *obj, const char *key,
                                      char **out_str) {
  const char *s = NULL;
  cdd_c_error_t rc = arazzo_json_opt_string(obj, key, &s);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!s)
    return CDD_C_SUCCESS;
  *out_str = C_CDD_STRDUP(s);
  return *out_str ? CDD_C_SUCCESS : CDD_C_ERROR_MEMORY;
}

/** @brief Reflected fields for `Arazzo_Info`. */
static const struct cdd_field_info g_arazzo_info_fields[] = {
    {"title",
     "title",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Info, title),
     sizeof(char *),
     0,
     0,
     1,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"summary",
     "summary",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Info, summary),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"description",
     "description",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Info, description),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"version",
     "version",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Info, version),
     sizeof(char *),
     0,
     0,
     1,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0}};

const struct cdd_type_info Arazzo_Info_type_info = {
    "Arazzo_Info",
    sizeof(struct Arazzo_Info),
    0,
    g_arazzo_info_fields,
    sizeof(g_arazzo_info_fields) / sizeof(g_arazzo_info_fields[0]),
    0};

/** @brief Reflected fields for `Arazzo_SourceDescription`. */
static const struct cdd_field_info g_arazzo_source_description_fields[] = {
    {"name",
     "name",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_SourceDescription, name),
     sizeof(char *),
     0,
     0,
     1,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"url",
     "url",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_SourceDescription, url),
     sizeof(char *),
     0,
     0,
     1,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0}};

const struct cdd_type_info Arazzo_SourceDescription_type_info = {
    "Arazzo_SourceDescription",
    sizeof(struct Arazzo_SourceDescription),
    0,
    g_arazzo_source_description_fields,
    sizeof(g_arazzo_source_description_fields) /
        sizeof(g_arazzo_source_description_fields[0]),
    0};

/** @brief Reflected fields for `Arazzo_Criterion`. */
static const struct cdd_field_info g_arazzo_criterion_fields[] = {
    {"condition",
     "condition",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Criterion, condition),
     sizeof(char *),
     0,
     0,
     1,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"context",
     "context",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Criterion, context),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0}};

const struct cdd_type_info Arazzo_Criterion_type_info = {
    "Arazzo_Criterion",
    sizeof(struct Arazzo_Criterion),
    0,
    g_arazzo_criterion_fields,
    sizeof(g_arazzo_criterion_fields) / sizeof(g_arazzo_criterion_fields[0]),
    0};

/** @brief Reflected fields for `Arazzo_Selector`. */
static const struct cdd_field_info g_arazzo_selector_fields[] = {
    {"context",
     "context",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Selector, context),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"selector",
     "selector",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Selector, selector),
     sizeof(char *),
     0,
     0,
     1,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0}};

const struct cdd_type_info Arazzo_Selector_type_info = {
    "Arazzo_Selector",
    sizeof(struct Arazzo_Selector),
    0,
    g_arazzo_selector_fields,
    sizeof(g_arazzo_selector_fields) / sizeof(g_arazzo_selector_fields[0]),
    0};

/** @brief Reflected fields for `Arazzo_Reusable`. */
static const struct cdd_field_info g_arazzo_reusable_fields[] = {
    {"reference",
     "reference",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Reusable, reference),
     sizeof(char *),
     0,
     0,
     1,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0}};

const struct cdd_type_info Arazzo_Reusable_type_info = {
    "Arazzo_Reusable",
    sizeof(struct Arazzo_Reusable),
    0,
    g_arazzo_reusable_fields,
    sizeof(g_arazzo_reusable_fields) / sizeof(g_arazzo_reusable_fields[0]),
    0};

/** @brief Reflected fields for `Arazzo_SuccessAction`. */
static const struct cdd_field_info g_arazzo_success_action_fields[] = {
    {"name",
     "name",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_SuccessAction, name),
     sizeof(char *),
     0,
     0,
     1,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"workflow_id",
     "workflowId",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_SuccessAction, workflow_id),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"step_id",
     "stepId",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_SuccessAction, step_id),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0}};

const struct cdd_type_info Arazzo_SuccessAction_type_info = {
    "Arazzo_SuccessAction",
    sizeof(struct Arazzo_SuccessAction),
    0,
    g_arazzo_success_action_fields,
    sizeof(g_arazzo_success_action_fields) /
        sizeof(g_arazzo_success_action_fields[0]),
    0};

/** @brief Reflected fields for `Arazzo_FailureAction`. */
static const struct cdd_field_info g_arazzo_failure_action_fields[] = {
    {"name",
     "name",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_FailureAction, name),
     sizeof(char *),
     0,
     0,
     1,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"workflow_id",
     "workflowId",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_FailureAction, workflow_id),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"step_id",
     "stepId",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_FailureAction, step_id),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0}};

const struct cdd_type_info Arazzo_FailureAction_type_info = {
    "Arazzo_FailureAction",
    sizeof(struct Arazzo_FailureAction),
    0,
    g_arazzo_failure_action_fields,
    sizeof(g_arazzo_failure_action_fields) /
        sizeof(g_arazzo_failure_action_fields[0]),
    0};

/** @brief Reflected fields for `Arazzo_Step`. */
static const struct cdd_field_info g_arazzo_step_fields[] = {
    {"step_id",
     "stepId",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Step, step_id),
     sizeof(char *),
     0,
     0,
     1,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"description",
     "description",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Step, description),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"operation_id",
     "operationId",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Step, operation_id),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"operation_path",
     "operationPath",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Step, operation_path),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"channel_path",
     "channelPath",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Step, channel_path),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"workflow_id",
     "workflowId",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Step, workflow_id),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"correlation_id",
     "correlationId",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Step, correlation_id),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0}};

const struct cdd_type_info Arazzo_Step_type_info = {
    "Arazzo_Step",
    sizeof(struct Arazzo_Step),
    0,
    g_arazzo_step_fields,
    sizeof(g_arazzo_step_fields) / sizeof(g_arazzo_step_fields[0]),
    0};

/** @brief Reflected fields for `Arazzo_Workflow`. */
static const struct cdd_field_info g_arazzo_workflow_fields[] = {
    {"workflow_id",
     "workflowId",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Workflow, workflow_id),
     sizeof(char *),
     0,
     0,
     1,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"summary",
     "summary",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Workflow, summary),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0},
    {"description",
     "description",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_Workflow, description),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0}};

const struct cdd_type_info Arazzo_Workflow_type_info = {
    "Arazzo_Workflow",
    sizeof(struct Arazzo_Workflow),
    0,
    g_arazzo_workflow_fields,
    sizeof(g_arazzo_workflow_fields) / sizeof(g_arazzo_workflow_fields[0]),
    0};

/** @brief Reflected fields for `Arazzo_RequestBody`. */
static const struct cdd_field_info g_arazzo_request_body_fields[] = {
    {"contentType",
     "contentType",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_RequestBody, content_type),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0}};

const struct cdd_type_info Arazzo_RequestBody_type_info = {
    "Arazzo_RequestBody",
    sizeof(struct Arazzo_RequestBody),
    0,
    g_arazzo_request_body_fields,
    sizeof(g_arazzo_request_body_fields) /
        sizeof(g_arazzo_request_body_fields[0]),
    0};

/** @brief Reflected fields for `Arazzo_PayloadReplacement`. */
static const struct cdd_field_info g_arazzo_payload_replacement_fields[] = {
    {"target",
     "target",
     "char *",
     NULL,
     CDD_FIELD_KIND_STRING,
     offsetof(struct Arazzo_PayloadReplacement, target),
     sizeof(char *),
     0,
     0,
     0,
     0,
     NULL,
     1,
     0,
     0,
     0,
     0,
     0,
     NULL,
     NULL,
     0,
     CDD_FIELD_KIND_UNKNOWN,
     NULL,
     0,
     NULL,
     NULL,
     NULL,
     NULL,
     0,
     0,
     0,
     0,
     0,
     0.0,
     0,
     0.0,
     0,
     0,
     0,
     0,
     0,
     0,
     0}};

const struct cdd_type_info Arazzo_PayloadReplacement_type_info = {
    "Arazzo_PayloadReplacement",
    sizeof(struct Arazzo_PayloadReplacement),
    0,
    g_arazzo_payload_replacement_fields,
    sizeof(g_arazzo_payload_replacement_fields) /
        sizeof(g_arazzo_payload_replacement_fields[0]),
    0};

/**
 * @brief Table-driven helper to populate reflected fields from a `JSON_Object`
 * using `cdd_reflect_from_json_object`.
 *
 * @param[in] obj Source JSON object.
 * @param[in] ti Runtime reflection descriptor.
 * @param[in,out] target Target C struct pointer.
 * @return `CDD_C_SUCCESS` on success, or error code on failure.
 */
static cdd_c_error_t
arazzo_parse_reflected_strings(const JSON_Object *obj,
                               const struct cdd_type_info *ti, void *target) {
  return cdd_reflect_from_json_object(obj, ti, target);
}

/**
 * @brief Parses a Criterion / ExpressionType `type` field (string or Expression
 * Type Object).
 *
 * @param[in] obj Parent JSON object (`Criterion` or `Selector` or
 * `PayloadReplacement`).
 * @param[in] type_key Key name (`"type"` or `"targetSelectorType"`).
 * @param[out] out_type Output criterion/selector type enum.
 * @param[out] out_et Output `Arazzo_ExpressionType` structure.
 * @return `CDD_C_SUCCESS` on success, `CDD_C_ERROR_INVALID_ARGUMENT` on bad
 * dialect, or `CDD_C_ERROR_MEMORY` on OOM.
 */
static cdd_c_error_t
parse_criterion_or_expr_type(const JSON_Object *obj, const char *type_key,
                             enum Arazzo_CriterionType *out_type,
                             struct Arazzo_ExpressionType *out_et) {
  JSON_Value *tval = NULL;
  cdd_c_error_t rc;

  rc = arazzo_json_opt_value(obj, type_key, &tval);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!tval) {
    *out_type = ARAZZO_CRITERION_SIMPLE;
    return CDD_C_SUCCESS;
  }

  if (tval->type == JSONString) {
    const char *tstr = NULL;
    rc = cdd_json_value_get_string(tval, &tstr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (strcmp(tstr, "simple") == 0)
      *out_type = ARAZZO_CRITERION_SIMPLE;
    else if (strcmp(tstr, "regex") == 0)
      *out_type = ARAZZO_CRITERION_REGEX;
    else if (strcmp(tstr, "jsonpath") == 0)
      *out_type = ARAZZO_CRITERION_JSONPATH;
    else if (strcmp(tstr, "xpath") == 0)
      *out_type = ARAZZO_CRITERION_XPATH;
    else
      return CDD_C_ERROR_INVALID_ARGUMENT;
    return CDD_C_SUCCESS;
  }

  if (tval->type == JSONObject) {
    JSON_Object *et_obj = NULL;
    const char *dtype = NULL;
    rc = cdd_json_value_get_object(tval, &et_obj);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = arazzo_json_opt_string(et_obj, "type", &dtype);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!dtype)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    *out_type = ARAZZO_CRITERION_EXPRESSION_TYPE;
    if (strcmp(dtype, "jsonpath") == 0)
      out_et->type = ARAZZO_DIALECT_JSONPATH;
    else if (strcmp(dtype, "xpath") == 0)
      out_et->type = ARAZZO_DIALECT_XPATH;
    else if (strcmp(dtype, "jsonpointer") == 0)
      out_et->type = ARAZZO_DIALECT_JSONPOINTER;
    else
      return CDD_C_ERROR_INVALID_ARGUMENT;

    rc = dup_opt_json_str(et_obj, "version", &out_et->version);
    if (rc != CDD_C_SUCCESS)
      return rc;
    return parse_arazzo_extensions(et_obj, &out_et->extensions);
  }

  return CDD_C_ERROR_INVALID_ARGUMENT;
}

cdd_c_error_t
Arazzo_Criterion_from_jsonObject(const JSON_Object *cobj,
                                 struct Arazzo_Criterion *out_crit) {
  const char *cond = NULL;
  cdd_c_error_t rc;
  if (!cobj || !out_crit)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  memset(out_crit, 0, sizeof(*out_crit));
  rc = arazzo_json_opt_string(cobj, "condition", &cond);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (!cond) {
    rc = CDD_C_ERROR_INVALID_ARGUMENT;
    goto cleanup;
  }
  rc = arazzo_parse_reflected_strings(cobj, &Arazzo_Criterion_type_info,
                                      out_crit);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = parse_criterion_or_expr_type(cobj, "type", &out_crit->type,
                                    &out_crit->expression_type);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = parse_arazzo_extensions(cobj, &out_crit->extensions);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  return CDD_C_SUCCESS;

cleanup:
  C_CDD_FREE(out_crit->context);
  C_CDD_FREE(out_crit->condition);
  C_CDD_FREE(out_crit->expression_type.version);
  rc = CDD_C_FIRST_ERR(
      rc, arazzo_extension_list_free(&out_crit->expression_type.extensions));
  rc = CDD_C_FIRST_ERR(rc, arazzo_extension_list_free(&out_crit->extensions));
  memset(out_crit, 0, sizeof(*out_crit));
  return rc;
}

/**
 * @brief Parses a `JSON_Array` of Criterion Objects.
 *
 * @param[in] arr Source JSON array (may be NULL).
 * @param[out] out_arr Output allocated array of `Arazzo_Criterion`.
 * @param[out] out_count Output count of criteria.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
static cdd_c_error_t parse_criteria_array(const JSON_Array *arr,
                                          struct Arazzo_Criterion **out_arr,
                                          size_t *out_count) {
  size_t i;
  size_t n = 0;
  struct Arazzo_Criterion *items;
  cdd_c_error_t rc;

  if (!arr)
    return CDD_C_SUCCESS;
  rc = cdd_json_array_get_count(arr, &n);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (n == 0)
    return CDD_C_SUCCESS;

  items = (struct Arazzo_Criterion *)C_CDD_CALLOC(
      n, sizeof(struct Arazzo_Criterion));
  if (!items)
    return CDD_C_ERROR_MEMORY;
  *out_arr = items;
  *out_count = n;

  for (i = 0; i < n; ++i) {
    JSON_Value *ev = NULL;
    rc = cdd_json_array_get_value(arr, i, &ev);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ev->type != JSONObject)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = Arazzo_Criterion_from_jsonObject(ev->object_val, &items[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a `Selector Object` from `sobj` into `sel`.
 *
 * @param[in] sobj Source JSON object.
 * @param[out] sel Destination selector structure.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
static cdd_c_error_t parse_selector_obj(const JSON_Object *sobj,
                                        struct Arazzo_Selector *sel) {
  cdd_c_error_t rc;
  rc = arazzo_parse_reflected_strings(sobj, &Arazzo_Selector_type_info, sel);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_criterion_or_expr_type(sobj, "type", &sel->type,
                                    &sel->expression_type);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return parse_arazzo_extensions(sobj, &sel->extensions);
}

/**
 * @brief Parses a single `Arazzo_Parameter` (or Reusable Parameter Object) from
 * `pobj`.
 *
 * @param[in] pobj Source JSON object.
 * @param[out] param Destination parameter structure.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
static cdd_c_error_t parse_arazzo_param_obj(const JSON_Object *pobj,
                                            struct Arazzo_Parameter *param) {
  const char *ref_str = NULL;
  const char *in_str = NULL;
  const char *name_str = NULL;
  const char *sel_str = NULL;
  JSON_Value *vval = NULL;
  cdd_c_error_t rc;

  rc = arazzo_json_opt_string(pobj, "reference", &ref_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (ref_str) {
    param->reusable.is_reusable = 1;
    rc = arazzo_parse_reflected_strings(pobj, &Arazzo_Reusable_type_info,
                                        &param->reusable);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = arazzo_json_opt_value(pobj, "value", &vval);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (vval) {
      param->reusable.has_value_override = 1;
      rc = parse_any_value(vval, &param->reusable.value);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    return CDD_C_SUCCESS;
  }

  rc = arazzo_json_opt_string(pobj, "name", &name_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = arazzo_json_opt_value(pobj, "value", &vval);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!name_str || !vval)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = dup_opt_json_str(pobj, "name", &param->name);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = arazzo_json_opt_string(pobj, "in", &in_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (in_str) {
    rc = arazzo_param_in_from_str(in_str, &param->in);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  if (vval->type == JSONObject) {
    rc = arazzo_json_opt_string(vval->object_val, "selector", &sel_str);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (sel_str) {
    param->is_selector = 1;
    rc = parse_selector_obj(vval->object_val, &param->selector);
    if (rc != CDD_C_SUCCESS)
      return rc;
  } else {
    rc = parse_any_value(vval, &param->value);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (param->value.type == OA_ANY_STRING) {
      rc = arazzo_runtime_expr_parse(param->value.string, &param->parsed_expr);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  return parse_arazzo_extensions(pobj, &param->extensions);
}

/**
 * @brief Parses a `JSON_Array` of Parameter Objects.
 *
 * @param[in] arr Source JSON array (may be NULL).
 * @param[out] out_arr Output allocated array of `Arazzo_Parameter`.
 * @param[out] out_count Output count of parameters.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
static cdd_c_error_t
parse_arazzo_params_array(const JSON_Array *arr,
                          struct Arazzo_Parameter **out_arr,
                          size_t *out_count) {
  size_t i;
  size_t n = 0;
  struct Arazzo_Parameter *items;
  cdd_c_error_t rc;

  if (!arr)
    return CDD_C_SUCCESS;
  rc = cdd_json_array_get_count(arr, &n);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (n == 0)
    return CDD_C_SUCCESS;

  items = (struct Arazzo_Parameter *)C_CDD_CALLOC(
      n, sizeof(struct Arazzo_Parameter));
  if (!items)
    return CDD_C_ERROR_MEMORY;
  *out_arr = items;
  *out_count = n;

  for (i = 0; i < n; ++i) {
    JSON_Value *ev = NULL;
    rc = cdd_json_array_get_value(arr, i, &ev);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ev->type != JSONObject)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = parse_arazzo_param_obj(ev->object_val, &items[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a single `Arazzo_SuccessAction` (or Reusable reference).
 *
 * @param[in] aobj Source JSON object.
 * @param[out] act Destination success action structure.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
static cdd_c_error_t
parse_success_action_object(const JSON_Object *aobj,
                            struct Arazzo_SuccessAction *act) {
  const char *ref_str = NULL;
  const char *type_str = NULL;
  const char *name_str = NULL;
  JSON_Array *params_arr = NULL;
  JSON_Array *crit_arr = NULL;
  cdd_c_error_t rc;

  rc = arazzo_json_opt_string(aobj, "reference", &ref_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (ref_str) {
    act->reusable.is_reusable = 1;
    return arazzo_parse_reflected_strings(aobj, &Arazzo_Reusable_type_info,
                                          &act->reusable);
  }

  rc = arazzo_json_opt_string(aobj, "type", &type_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = arazzo_json_opt_string(aobj, "name", &name_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!name_str || !type_str)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = arazzo_action_type_from_str(type_str, &act->type);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (act->type == ARAZZO_ACTION_RETRY)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = arazzo_parse_reflected_strings(aobj, &Arazzo_SuccessAction_type_info,
                                      act);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = arazzo_json_opt_array(aobj, "parameters", &params_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_arazzo_params_array(params_arr, &act->parameters,
                                 &act->n_parameters);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = arazzo_json_opt_array(aobj, "criteria", &crit_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_criteria_array(crit_arr, &act->criteria, &act->n_criteria);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return parse_arazzo_extensions(aobj, &act->extensions);
}

/**
 * @brief Parses a single `Arazzo_FailureAction` (or Reusable reference).
 *
 * @param[in] aobj Source JSON object.
 * @param[out] act Destination failure action structure.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
static cdd_c_error_t
parse_failure_action_object(const JSON_Object *aobj,
                            struct Arazzo_FailureAction *act) {
  const char *ref_str = NULL;
  const char *type_str = NULL;
  const char *name_str = NULL;
  JSON_Array *params_arr = NULL;
  JSON_Array *crit_arr = NULL;
  int hv = 0;
  double dv = 0.0;
  cdd_c_error_t rc;

  rc = arazzo_json_opt_string(aobj, "reference", &ref_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (ref_str) {
    act->reusable.is_reusable = 1;
    return arazzo_parse_reflected_strings(aobj, &Arazzo_Reusable_type_info,
                                          &act->reusable);
  }

  rc = arazzo_json_opt_string(aobj, "type", &type_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = arazzo_json_opt_string(aobj, "name", &name_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!name_str || !type_str)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = arazzo_action_type_from_str(type_str, &act->type);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = arazzo_json_opt_number(aobj, "retryAfter", &act->retry_after, &hv);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (hv)
    act->has_retry_after = 1;

  rc = arazzo_json_opt_number(aobj, "retryLimit", &dv, &hv);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (hv) {
    act->has_retry_limit = 1;
    act->retry_limit = (int)dv;
  }

  rc = arazzo_parse_reflected_strings(aobj, &Arazzo_FailureAction_type_info,
                                      act);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = arazzo_json_opt_array(aobj, "parameters", &params_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_arazzo_params_array(params_arr, &act->parameters,
                                 &act->n_parameters);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = arazzo_json_opt_array(aobj, "criteria", &crit_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_criteria_array(crit_arr, &act->criteria, &act->n_criteria);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return parse_arazzo_extensions(aobj, &act->extensions);
}

/**
 * @brief Parses an optional `JSON_Array` of `Arazzo_SuccessAction` objects.
 *
 * @param[in] arr Source JSON array (may be NULL).
 * @param[out] out_arr Output allocated array.
 * @param[out] out_count Output count.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
static cdd_c_error_t
parse_success_actions_array(const JSON_Array *arr,
                            struct Arazzo_SuccessAction **out_arr,
                            size_t *out_count) {
  size_t i;
  size_t n = 0;
  struct Arazzo_SuccessAction *items;
  cdd_c_error_t rc;
  if (!arr)
    return CDD_C_SUCCESS;
  rc = cdd_json_array_get_count(arr, &n);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (n == 0)
    return CDD_C_SUCCESS;
  items = (struct Arazzo_SuccessAction *)C_CDD_CALLOC(
      n, sizeof(struct Arazzo_SuccessAction));
  if (!items)
    return CDD_C_ERROR_MEMORY;
  *out_arr = items;
  *out_count = n;
  for (i = 0; i < n; ++i) {
    JSON_Value *ev = NULL;
    rc = cdd_json_array_get_value(arr, i, &ev);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ev->type != JSONObject)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = parse_success_action_object(ev->object_val, &items[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses an optional `JSON_Array` of `Arazzo_FailureAction` objects.
 *
 * @param[in] arr Source JSON array (may be NULL).
 * @param[out] out_arr Output allocated array.
 * @param[out] out_count Output count.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
static cdd_c_error_t
parse_failure_actions_array(const JSON_Array *arr,
                            struct Arazzo_FailureAction **out_arr,
                            size_t *out_count) {
  size_t i;
  size_t n = 0;
  struct Arazzo_FailureAction *items;
  cdd_c_error_t rc;
  if (!arr)
    return CDD_C_SUCCESS;
  rc = cdd_json_array_get_count(arr, &n);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (n == 0)
    return CDD_C_SUCCESS;
  items = (struct Arazzo_FailureAction *)C_CDD_CALLOC(
      n, sizeof(struct Arazzo_FailureAction));
  if (!items)
    return CDD_C_ERROR_MEMORY;
  *out_arr = items;
  *out_count = n;
  for (i = 0; i < n; ++i) {
    JSON_Value *ev = NULL;
    rc = cdd_json_array_get_value(arr, i, &ev);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ev->type != JSONObject)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = parse_failure_action_object(ev->object_val, &items[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses an `outputs` JSON object map (`key` -> expression or `Selector
 * Object`).
 *
 * @param[in] out_obj Source JSON object (may be NULL).
 * @param[out] out_arr Output allocated array of `Arazzo_OutputMapEntry`.
 * @param[out] out_count Output count of entries.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
static cdd_c_error_t parse_outputs_map(const JSON_Object *out_obj,
                                       struct Arazzo_OutputMapEntry **out_arr,
                                       size_t *out_count) {
  size_t i;
  size_t n = 0;
  struct Arazzo_OutputMapEntry *items;
  cdd_c_error_t rc;

  if (!out_obj)
    return CDD_C_SUCCESS;
  rc = cdd_json_object_get_count(out_obj, &n);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (n == 0)
    return CDD_C_SUCCESS;

  items = (struct Arazzo_OutputMapEntry *)C_CDD_CALLOC(
      n, sizeof(struct Arazzo_OutputMapEntry));
  if (!items)
    return CDD_C_ERROR_MEMORY;
  *out_arr = items;
  *out_count = n;

  for (i = 0; i < n; ++i) {
    const char *k = NULL;
    JSON_Value *v = NULL;
    rc = cdd_json_object_get_name(out_obj, i, &k);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_json_object_get_value_at(out_obj, i, &v);
    if (rc != CDD_C_SUCCESS)
      return rc;
    items[i].key = C_CDD_STRDUP(k);
    if (!items[i].key)
      return CDD_C_ERROR_MEMORY;

    if (v->type == JSONString) {
      const char *vs = NULL;
      rc = cdd_json_value_get_string(v, &vs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      items[i].expression_or_value = C_CDD_STRDUP(vs);
      if (!items[i].expression_or_value)
        return CDD_C_ERROR_MEMORY;
      rc = arazzo_runtime_expr_parse(items[i].expression_or_value,
                                     &items[i].parsed_expr);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (v->type == JSONObject) {
      items[i].is_selector = 1;
      rc = parse_selector_obj(v->object_val, &items[i].selector);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a single `Step Object` from `sobj`.
 *
 * @param[in] sobj Source JSON object.
 * @param[out] step Destination step structure.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
static cdd_c_error_t parse_step_object(const JSON_Object *sobj,
                                       struct Arazzo_Step *step) {
  int target_count = 0;
  JSON_Object *rb_obj = NULL;
  JSON_Object *out_obj = NULL;
  JSON_Array *dep_arr = NULL;
  JSON_Array *params_arr = NULL;
  JSON_Array *scrit_arr = NULL;
  JSON_Array *succ_arr = NULL;
  JSON_Array *fail_arr = NULL;
  const char *step_id_str = NULL;
  const char *act_str = NULL;
  int hv = 0;
  double dv = 0.0;
  size_t i;
  cdd_c_error_t rc;

  rc = arazzo_json_opt_string(sobj, "stepId", &step_id_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!step_id_str)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = arazzo_parse_reflected_strings(sobj, &Arazzo_Step_type_info, step);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (step->operation_id) {
    step->target_kind = ARAZZO_STEP_TARGET_OPERATION_ID;
    ++target_count;
  }
  if (step->operation_path) {
    step->target_kind = ARAZZO_STEP_TARGET_OPERATION_PATH;
    ++target_count;
  }
  if (step->channel_path) {
    step->target_kind = ARAZZO_STEP_TARGET_CHANNEL_PATH;
    ++target_count;
  }
  if (step->workflow_id) {
    step->target_kind = ARAZZO_STEP_TARGET_WORKFLOW_ID;
    ++target_count;
  }
  if (target_count != 1)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = arazzo_json_opt_number(sobj, "timeout", &dv, &hv);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (hv) {
    step->has_timeout = 1;
    step->timeout_ms = (int)dv;
  }

  rc = arazzo_json_opt_string(sobj, "action", &act_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (act_str) {
    if (strcmp(act_str, "send") == 0)
      step->action = ARAZZO_ASYNC_SEND;
    else if (strcmp(act_str, "receive") == 0)
      step->action = ARAZZO_ASYNC_RECEIVE;
    else
      return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  rc = arazzo_json_opt_array(sobj, "dependsOn", &dep_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (dep_arr) {
    rc = parse_string_enum_array(dep_arr, &step->depends_on,
                                 &step->n_depends_on);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  rc = arazzo_json_opt_array(sobj, "parameters", &params_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_arazzo_params_array(params_arr, &step->parameters,
                                 &step->n_parameters);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = arazzo_json_opt_object(sobj, "requestBody", &rb_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (rb_obj) {
    JSON_Array *rep_arr = NULL;
    JSON_Value *pay_val = NULL;
    size_t rcount = 0;
    rc = arazzo_json_opt_array(rb_obj, "replacements", &rep_arr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (rep_arr) {
      rc = cdd_json_array_get_count(rep_arr, &rcount);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    step->has_request_body = 1;
    rc = arazzo_parse_reflected_strings(rb_obj, &Arazzo_RequestBody_type_info,
                                        &step->request_body);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = arazzo_json_opt_value(rb_obj, "payload", &pay_val);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pay_val) {
      rc = parse_any_value(pay_val, &step->request_body.payload);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (rcount > 0) {
      step->request_body.replacements =
          (struct Arazzo_PayloadReplacement *)C_CDD_CALLOC(
              rcount, sizeof(struct Arazzo_PayloadReplacement));
      if (!step->request_body.replacements)
        return CDD_C_ERROR_MEMORY;
      step->request_body.n_replacements = rcount;
      for (i = 0; i < rcount; ++i) {
        JSON_Value *rev = NULL;
        JSON_Object *robj = NULL;
        const char *tgt_str = NULL;
        JSON_Value *rval = NULL;
        struct Arazzo_PayloadReplacement *rep =
            &step->request_body.replacements[i];
        rc = cdd_json_array_get_value(rep_arr, i, &rev);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rev->type != JSONObject)
          return CDD_C_ERROR_INVALID_ARGUMENT;
        robj = rev->object_val;
        rc = arazzo_json_opt_string(robj, "target", &tgt_str);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = arazzo_json_opt_value(robj, "value", &rval);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!tgt_str || !rval)
          return CDD_C_ERROR_INVALID_ARGUMENT;
        rc = arazzo_parse_reflected_strings(
            robj, &Arazzo_PayloadReplacement_type_info, rep);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = parse_criterion_or_expr_type(robj, "targetSelectorType",
                                          &rep->target_selector_type,
                                          &rep->target_expression_type);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = parse_any_value(rval, &rep->value);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = parse_arazzo_extensions(robj, &rep->extensions);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
    rc = parse_arazzo_extensions(rb_obj, &step->request_body.extensions);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  rc = arazzo_json_opt_array(sobj, "successCriteria", &scrit_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_criteria_array(scrit_arr, &step->success_criteria,
                            &step->n_success_criteria);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = arazzo_json_opt_array(sobj, "onSuccess", &succ_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_success_actions_array(succ_arr, &step->on_success,
                                   &step->n_on_success);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = arazzo_json_opt_array(sobj, "onFailure", &fail_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_failure_actions_array(fail_arr, &step->on_failure,
                                   &step->n_on_failure);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = arazzo_json_opt_object(sobj, "outputs", &out_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_outputs_map(out_obj, &step->outputs, &step->n_outputs);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return parse_arazzo_extensions(sobj, &step->extensions);
}

/*
 * @brief Parses a single `Source Description Object` from `sd_obj`.
 *
 * @param[in] sd_obj Source JSON object.
 * @param[out] out_sd Destination source description structure.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
cdd_c_error_t Arazzo_SourceDescription_from_jsonObject(
    const JSON_Object *sd_obj, struct Arazzo_SourceDescription *out_sd) {
  const char *tstr = NULL;
  const char *name_str = NULL;
  const char *url_str = NULL;
  cdd_c_error_t rc;

  if (!sd_obj || !out_sd)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  memset(out_sd, 0, sizeof(*out_sd));
  rc = arazzo_json_opt_string(sd_obj, "type", &tstr);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = arazzo_json_opt_string(sd_obj, "name", &name_str);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = arazzo_json_opt_string(sd_obj, "url", &url_str);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (!name_str || !url_str) {
    rc = CDD_C_ERROR_INVALID_ARGUMENT;
    goto cleanup;
  }

  if (tstr) {
    rc = arazzo_source_type_from_str(tstr, &out_sd->type);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  } else {
    out_sd->type = ARAZZO_SOURCE_OPENAPI;
  }

  rc = arazzo_parse_reflected_strings(
      sd_obj, &Arazzo_SourceDescription_type_info, out_sd);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = parse_arazzo_extensions(sd_obj, &out_sd->extensions);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  return CDD_C_SUCCESS;

cleanup:
  C_CDD_FREE(out_sd->name);
  C_CDD_FREE(out_sd->url);
  rc = CDD_C_FIRST_ERR(rc, arazzo_extension_list_free(&out_sd->extensions));
  memset(out_sd, 0, sizeof(*out_sd));
  return rc;
}

cdd_c_error_t Arazzo_Info_from_jsonObject(const JSON_Object *info_obj,
                                          struct Arazzo_Info *out_info) {
  cdd_c_error_t rc;
  if (!info_obj || !out_info)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  memset(out_info, 0, sizeof(*out_info));
  rc = arazzo_parse_reflected_strings(info_obj, &Arazzo_Info_type_info,
                                      out_info);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = parse_arazzo_extensions(info_obj, &out_info->extensions);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  return CDD_C_SUCCESS;

cleanup:
  C_CDD_FREE(out_info->title);
  C_CDD_FREE(out_info->summary);
  C_CDD_FREE(out_info->description);
  C_CDD_FREE(out_info->version);
  rc = CDD_C_FIRST_ERR(rc, arazzo_extension_list_free(&out_info->extensions));
  memset(out_info, 0, sizeof(*out_info));
  return rc;
}

/**
 * @brief Parses a single `Workflow Object` from `wobj`.
 *
 * @param[in] wobj Source JSON object.
 * @param[out] wf Destination workflow structure.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
static cdd_c_error_t parse_workflow_object(const JSON_Object *wobj,
                                           struct Arazzo_Workflow *wf) {
  const char *wf_id_str = NULL;
  JSON_Object *in_obj = NULL;
  JSON_Object *out_obj = NULL;
  JSON_Array *dep_arr = NULL;
  JSON_Array *params_arr = NULL;
  JSON_Array *steps_arr = NULL;
  JSON_Array *succ_arr = NULL;
  JSON_Array *fail_arr = NULL;
  size_t i;
  size_t n_steps = 0;
  cdd_c_error_t rc;

  rc = arazzo_json_opt_string(wobj, "workflowId", &wf_id_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!wf_id_str)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = arazzo_json_opt_array(wobj, "steps", &steps_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!steps_arr)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = cdd_json_array_get_count(steps_arr, &n_steps);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (n_steps == 0)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = arazzo_parse_reflected_strings(wobj, &Arazzo_Workflow_type_info, wf);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = arazzo_json_opt_object(wobj, "inputs", &in_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (in_obj) {
    wf->has_inputs = 1;
    rc = parse_schema_ref(in_obj, &wf->inputs, NULL);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  rc = arazzo_json_opt_array(wobj, "dependsOn", &dep_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (dep_arr) {
    rc = parse_string_enum_array(dep_arr, &wf->depends_on, &wf->n_depends_on);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  wf->steps =
      (struct Arazzo_Step *)C_CDD_CALLOC(n_steps, sizeof(struct Arazzo_Step));
  if (!wf->steps)
    return CDD_C_ERROR_MEMORY;
  wf->n_steps = n_steps;

  for (i = 0; i < n_steps; ++i) {
    JSON_Value *ev = NULL;
    rc = cdd_json_array_get_value(steps_arr, i, &ev);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ev->type != JSONObject)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = parse_step_object(ev->object_val, &wf->steps[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  rc = arazzo_json_opt_array(wobj, "successActions", &succ_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_success_actions_array(succ_arr, &wf->success_actions,
                                   &wf->n_success_actions);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = arazzo_json_opt_array(wobj, "failureActions", &fail_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_failure_actions_array(fail_arr, &wf->failure_actions,
                                   &wf->n_failure_actions);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = arazzo_json_opt_object(wobj, "outputs", &out_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_outputs_map(out_obj, &wf->outputs, &wf->n_outputs);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = arazzo_json_opt_array(wobj, "parameters", &params_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc =
      parse_arazzo_params_array(params_arr, &wf->parameters, &wf->n_parameters);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return parse_arazzo_extensions(wobj, &wf->extensions);
}

/**
 * @brief Parses the root `components` object into `spec->components`.
 *
 * @param[in] cobj Source `components` JSON object.
 * @param[in,out] comp Destination `Arazzo_Components` structure.
 * @return `CDD_C_SUCCESS` on success, or error code.
 */
static cdd_c_error_t parse_components_object(const JSON_Object *cobj,
                                             struct Arazzo_Components *comp) {
  JSON_Object *in_obj = NULL;
  JSON_Object *pm_obj = NULL;
  JSON_Object *sa_obj = NULL;
  JSON_Object *fa_obj = NULL;
  size_t i;
  size_t n = 0;
  cdd_c_error_t rc;

  rc = arazzo_json_opt_object(cobj, "inputs", &in_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = arazzo_json_opt_object(cobj, "parameters", &pm_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = arazzo_json_opt_object(cobj, "successActions", &sa_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = arazzo_json_opt_object(cobj, "failureActions", &fa_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (in_obj) {
    rc = cdd_json_object_get_count(in_obj, &n);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (n > 0) {
    comp->input_keys = (char **)C_CDD_CALLOC(n, sizeof(char *));
    if (!comp->input_keys)
      return CDD_C_ERROR_MEMORY;
    comp->inputs = (struct OpenAPI_SchemaRef *)C_CDD_CALLOC(
        n, sizeof(struct OpenAPI_SchemaRef));
    if (!comp->inputs)
      return CDD_C_ERROR_MEMORY;
    comp->n_inputs = n;
    for (i = 0; i < n; ++i) {
      JSON_Value *val_at = NULL;
      const char *kname = NULL;
      rc = cdd_json_object_get_value_at(in_obj, i, &val_at);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (val_at->type != JSONObject)
        return CDD_C_ERROR_INVALID_ARGUMENT;
      rc = cdd_json_object_get_name(in_obj, i, &kname);
      if (rc != CDD_C_SUCCESS)
        return rc;
      comp->input_keys[i] = C_CDD_STRDUP(kname);
      if (!comp->input_keys[i])
        return CDD_C_ERROR_MEMORY;
      rc = parse_schema_ref(val_at->object_val, &comp->inputs[i], NULL);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  n = 0;
  if (pm_obj) {
    rc = cdd_json_object_get_count(pm_obj, &n);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (n > 0) {
    comp->parameter_keys = (char **)C_CDD_CALLOC(n, sizeof(char *));
    if (!comp->parameter_keys)
      return CDD_C_ERROR_MEMORY;
    comp->parameters = (struct Arazzo_Parameter *)C_CDD_CALLOC(
        n, sizeof(struct Arazzo_Parameter));
    if (!comp->parameters)
      return CDD_C_ERROR_MEMORY;
    comp->n_parameters = n;
    for (i = 0; i < n; ++i) {
      JSON_Value *val_at = NULL;
      const char *kname = NULL;
      rc = cdd_json_object_get_name(pm_obj, i, &kname);
      if (rc != CDD_C_SUCCESS)
        return rc;
      comp->parameter_keys[i] = C_CDD_STRDUP(kname);
      if (!comp->parameter_keys[i])
        return CDD_C_ERROR_MEMORY;
      rc = cdd_json_object_get_value_at(pm_obj, i, &val_at);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (val_at->type != JSONObject)
        return CDD_C_ERROR_INVALID_ARGUMENT;
      rc = parse_arazzo_param_obj(val_at->object_val, &comp->parameters[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  n = 0;
  if (sa_obj) {
    rc = cdd_json_object_get_count(sa_obj, &n);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (n > 0) {
    comp->success_action_keys = (char **)C_CDD_CALLOC(n, sizeof(char *));
    if (!comp->success_action_keys)
      return CDD_C_ERROR_MEMORY;
    comp->success_actions = (struct Arazzo_SuccessAction *)C_CDD_CALLOC(
        n, sizeof(struct Arazzo_SuccessAction));
    if (!comp->success_actions)
      return CDD_C_ERROR_MEMORY;
    comp->n_success_actions = n;
    for (i = 0; i < n; ++i) {
      JSON_Value *val_at = NULL;
      const char *kname = NULL;
      rc = cdd_json_object_get_name(sa_obj, i, &kname);
      if (rc != CDD_C_SUCCESS)
        return rc;
      comp->success_action_keys[i] = C_CDD_STRDUP(kname);
      if (!comp->success_action_keys[i])
        return CDD_C_ERROR_MEMORY;
      rc = cdd_json_object_get_value_at(sa_obj, i, &val_at);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (val_at->type != JSONObject)
        return CDD_C_ERROR_INVALID_ARGUMENT;
      rc = parse_success_action_object(val_at->object_val,
                                       &comp->success_actions[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  n = 0;
  if (fa_obj) {
    rc = cdd_json_object_get_count(fa_obj, &n);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (n > 0) {
    comp->failure_action_keys = (char **)C_CDD_CALLOC(n, sizeof(char *));
    if (!comp->failure_action_keys)
      return CDD_C_ERROR_MEMORY;
    comp->failure_actions = (struct Arazzo_FailureAction *)C_CDD_CALLOC(
        n, sizeof(struct Arazzo_FailureAction));
    if (!comp->failure_actions)
      return CDD_C_ERROR_MEMORY;
    comp->n_failure_actions = n;
    for (i = 0; i < n; ++i) {
      JSON_Value *val_at = NULL;
      const char *kname = NULL;
      rc = cdd_json_object_get_name(fa_obj, i, &kname);
      if (rc != CDD_C_SUCCESS)
        return rc;
      comp->failure_action_keys[i] = C_CDD_STRDUP(kname);
      if (!comp->failure_action_keys[i])
        return CDD_C_ERROR_MEMORY;
      rc = cdd_json_object_get_value_at(fa_obj, i, &val_at);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (val_at->type != JSONObject)
        return CDD_C_ERROR_INVALID_ARGUMENT;
      rc = parse_failure_action_object(val_at->object_val,
                                       &comp->failure_actions[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  return parse_arazzo_extensions(cobj, &comp->extensions);
}

/**
 * @brief Validates a `$components.<section>.<key>` reusable reference against
 * a component key array.
 *
 * @param[in] ref Reusable reference string.
 * @param[in] prefix Expected prefix (e.g., `"$components.parameters."`).
 * @param[in] keys Component keys array.
 * @param[in] n_keys Number of component keys.
 * @return `CDD_C_SUCCESS` if found, `CDD_C_ERROR_INVALID_ARGUMENT` otherwise.
 */
static cdd_c_error_t validate_component_ref(const char *ref, const char *prefix,
                                            char *const *keys, size_t n_keys) {
  size_t plen = strlen(prefix);
  size_t m;
  if (strncmp(ref, prefix, plen) != 0)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  for (m = 0; m < n_keys; ++m) {
    if (strcmp(keys[m], ref + plen) == 0)
      return CDD_C_SUCCESS;
  }
  return CDD_C_ERROR_INVALID_ARGUMENT;
}

/*
 * @brief Validates structural and semantic invariants of an `Arazzo_Spec`.
 *
 * @param[in] spec Parsed Arazzo specification to validate.
 * @return `CDD_C_SUCCESS` if valid, `CDD_C_ERROR_INVALID_ARGUMENT` otherwise.
 */
cdd_c_error_t arazzo_validate_spec(const struct Arazzo_Spec *spec) {
  size_t i;
  size_t j;
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif

  if (!spec || !spec->arazzo || !spec->info.title || !spec->info.version ||
      spec->n_source_descriptions == 0 || spec->n_workflows == 0 ||
      (strncmp(spec->arazzo, "1.0.", 4) != 0 &&
       strncmp(spec->arazzo, "1.1.", 4) != 0))
    return CDD_C_ERROR_INVALID_ARGUMENT;

  for (i = 0; i < spec->n_workflows; ++i) {
    const struct Arazzo_Workflow *wf = &spec->workflows[i];
    if (!wf->workflow_id || wf->n_steps == 0)
      return CDD_C_ERROR_INVALID_ARGUMENT;

    for (j = i + 1; j < spec->n_workflows; ++j) {
      if (strcmp(wf->workflow_id, spec->workflows[j].workflow_id) == 0)
        return CDD_C_ERROR_INVALID_ARGUMENT;
    }

    for (j = 0; j < wf->n_depends_on; ++j) {
      int found_wf = 0;
      if (strcmp(wf->depends_on[j], wf->workflow_id) == 0)
        return CDD_C_ERROR_INVALID_ARGUMENT;
      for (k = 0; k < spec->n_workflows; ++k) {
        if (strcmp(spec->workflows[k].workflow_id, wf->depends_on[j]) == 0) {
          found_wf = 1;
          break;
        }
      }
      if (!found_wf)
        return CDD_C_ERROR_INVALID_ARGUMENT;
    }

    for (j = 0; j < wf->n_steps; ++j) {
      const struct Arazzo_Step *st = &wf->steps[j];
      if (!st->step_id || st->target_kind == ARAZZO_STEP_TARGET_NONE)
        return CDD_C_ERROR_INVALID_ARGUMENT;

      for (k = j + 1; k < wf->n_steps; ++k) {
        if (strcmp(st->step_id, wf->steps[k].step_id) == 0)
          return CDD_C_ERROR_INVALID_ARGUMENT;
      }

      for (k = 0; k < st->n_depends_on; ++k) {
        size_t m;
        int found_step = 0;
        if (strcmp(st->depends_on[k], st->step_id) == 0)
          return CDD_C_ERROR_INVALID_ARGUMENT;
        for (m = 0; m < wf->n_steps; ++m) {
          if (strcmp(wf->steps[m].step_id, st->depends_on[k]) == 0) {
            found_step = 1;
            break;
          }
        }
        if (!found_step)
          return CDD_C_ERROR_INVALID_ARGUMENT;
      }

      for (k = 0; k < st->n_parameters; ++k) {
        if (st->parameters[k].reusable.is_reusable) {
          rc = validate_component_ref(
              st->parameters[k].reusable.reference, "$components.parameters.",
              spec->components.parameter_keys, spec->components.n_parameters);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }

      for (k = 0; k < st->n_on_success; ++k) {
        if (st->on_success[k].reusable.is_reusable) {
          rc = validate_component_ref(st->on_success[k].reusable.reference,
                                      "$components.successActions.",
                                      spec->components.success_action_keys,
                                      spec->components.n_success_actions);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }

      for (k = 0; k < st->n_on_failure; ++k) {
        if (st->on_failure[k].reusable.is_reusable) {
          rc = validate_component_ref(st->on_failure[k].reusable.reference,
                                      "$components.failureActions.",
                                      spec->components.failure_action_keys,
                                      spec->components.n_failure_actions);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }

  return CDD_C_SUCCESS;
}

/*
 * @brief Parses an Arazzo v1.1.0 specification from a Parson `JSON_Value`.
 *
 * @param[in] root Root Parson JSON value representing the Arazzo document.
 * @param[out] out_spec Output Arazzo specification structure to populate.
 * @return `CDD_C_SUCCESS` on success, or error code on failure.
 */
cdd_c_error_t arazzo_load_from_json_value(const JSON_Value *root,
                                          struct Arazzo_Spec *out_spec) {
  JSON_Object *root_obj = NULL;
  JSON_Object *info_obj = NULL;
  JSON_Array *sd_arr = NULL;
  JSON_Array *wf_arr = NULL;
  JSON_Object *comp_obj = NULL;
  const char *ver_str = NULL;
  size_t i;
  size_t n_sd = 0;
  size_t n_wf = 0;
  cdd_c_error_t rc;

  if (!root || !out_spec || root->type != JSONObject)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  root_obj = root->object_val;

  rc = arazzo_json_opt_string(root_obj, "arazzo", &ver_str);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = arazzo_json_opt_object(root_obj, "info", &info_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = arazzo_json_opt_array(root_obj, "sourceDescriptions", &sd_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = arazzo_json_opt_array(root_obj, "workflows", &wf_arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!ver_str || !info_obj || !sd_arr || !wf_arr)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = cdd_json_array_get_count(sd_arr, &n_sd);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_array_get_count(wf_arr, &n_wf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (n_sd == 0 || n_wf == 0)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  memset(out_spec, 0, sizeof(*out_spec));
  out_spec->arazzo = C_CDD_STRDUP(ver_str);
  if (!out_spec->arazzo)
    return CDD_C_ERROR_MEMORY;

  if (strcmp(ver_str, "1.0.0") == 0)
    out_spec->version = ARAZZO_VER_1_0_0;
  else if (strcmp(ver_str, "1.0.1") == 0)
    out_spec->version = ARAZZO_VER_1_0_1;
  else if (strncmp(ver_str, "1.1.", 4) == 0)
    out_spec->version = ARAZZO_VER_1_1_0;
  else {
    rc = CDD_C_ERROR_INVALID_ARGUMENT;
    goto err_spec;
  }

  rc = dup_opt_json_str(root_obj, "$self", &out_spec->self_uri);
  if (rc != CDD_C_SUCCESS)
    goto err_spec;
  rc = Arazzo_Info_from_jsonObject(info_obj, &out_spec->info);
  if (rc != CDD_C_SUCCESS)
    goto err_spec;
  out_spec->source_descriptions =
      (struct Arazzo_SourceDescription *)C_CDD_CALLOC(
          n_sd, sizeof(struct Arazzo_SourceDescription));
  if (!out_spec->source_descriptions) {
    rc = CDD_C_ERROR_MEMORY;
    goto err_spec;
  }
  out_spec->n_source_descriptions = n_sd;
  for (i = 0; i < n_sd; ++i) {
    JSON_Value *ev = NULL;
    rc = cdd_json_array_get_value(sd_arr, i, &ev);
    if (rc != CDD_C_SUCCESS)
      goto err_spec;
    if (ev->type != JSONObject) {
      rc = CDD_C_ERROR_INVALID_ARGUMENT;
      goto err_spec;
    }
    rc = Arazzo_SourceDescription_from_jsonObject(
        ev->object_val, &out_spec->source_descriptions[i]);
    if (rc != CDD_C_SUCCESS)
      goto err_spec;
  }

  rc = arazzo_json_opt_object(root_obj, "components", &comp_obj);
  if (rc != CDD_C_SUCCESS)
    goto err_spec;
  if (comp_obj) {
    out_spec->has_components = 1;
    rc = parse_components_object(comp_obj, &out_spec->components);
    if (rc != CDD_C_SUCCESS)
      goto err_spec;
  }

  out_spec->workflows = (struct Arazzo_Workflow *)C_CDD_CALLOC(
      n_wf, sizeof(struct Arazzo_Workflow));
  if (!out_spec->workflows) {
    rc = CDD_C_ERROR_MEMORY;
    goto err_spec;
  }
  out_spec->n_workflows = n_wf;
  for (i = 0; i < n_wf; ++i) {
    JSON_Value *ev = NULL;
    rc = cdd_json_array_get_value(wf_arr, i, &ev);
    if (rc != CDD_C_SUCCESS)
      goto err_spec;
    if (ev->type != JSONObject) {
      rc = CDD_C_ERROR_INVALID_ARGUMENT;
      goto err_spec;
    }
    rc = parse_workflow_object(ev->object_val, &out_spec->workflows[i]);
    if (rc != CDD_C_SUCCESS)
      goto err_spec;
  }

  rc = parse_arazzo_extensions(root_obj, &out_spec->extensions);
  if (rc != CDD_C_SUCCESS)
    goto err_spec;
  rc = arazzo_validate_spec(out_spec);
  if (rc != CDD_C_SUCCESS)
    goto err_spec;

  return CDD_C_SUCCESS;

err_spec:;
  return cdd_c_keep_err(rc, arazzo_spec_free(out_spec));
}

/**
 * @brief Attempts to parse a JSON string into `*out_root`, setting `*out_ok` to
 * 1 on valid JSON or 0 on syntax error while percolating fault injection.
 *
 * @param[in] json_str Raw JSON string.
 * @param[out] out_root Parsed `JSON_Value *` on success, or NULL.
 * @param[out] out_ok Receives 1 on valid JSON, 0 on syntax error.
 * @return `CDD_C_SUCCESS` on completion, or error code on fault injection.
 */
static cdd_c_error_t arazzo_try_parse_json(const char *json_str,
                                           JSON_Value **out_root, int *out_ok) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_root = NULL;
  *out_ok = 0;
  rc = cdd_json_parse_string(json_str, out_root);
  if (rc == CDD_C_SUCCESS) {
    *out_ok = 1;
    return rc;
  }
  *out_root = NULL;
  return CDD_C_SUCCESS;
}

/*
 * @brief Parses an Arazzo v1.1.0 specification from a JSON string.
 *
 * @param[in] json_str Raw JSON string containing the Arazzo specification.
 * @param[out] out_spec Output Arazzo specification structure to populate.
 * @return `CDD_C_SUCCESS` on success, or error code on failure.
 */
cdd_c_error_t arazzo_load_from_json(const char *json_str,
                                    struct Arazzo_Spec *out_spec) {
  JSON_Value *root = NULL;
  int parse_ok = 0;
  cdd_c_error_t rc;

  if (!json_str || !out_spec)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = arazzo_try_parse_json(json_str, &root, &parse_ok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!parse_ok)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = arazzo_load_from_json_value(root, out_spec);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(root));
  }
  return cdd_json_value_free(root);
}
