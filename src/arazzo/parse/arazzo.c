/**
 * @file arazzo.c
 * @brief Implementation of Arazzo Specification v1.1.0 parser and reflection
 * descriptors.
 *
 * Parses Arazzo v1.1.0 JSON trees and strings into `struct Arazzo_Spec`,
 * extracts `^x-` specification extensions, resolves `$components.*` reusable
 * references, and validates semantic invariants in strict C89.
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "arazzo/parse/arazzo_parse_internal.h"
/* clang-format on */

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

/* Table-driven helper delegating to `cdd_reflect_from_json_object`. */
cdd_c_error_t arazzo_parse_reflected_strings(const JSON_Object *obj,
                                             const struct cdd_type_info *ti,
                                             void *target) {
  return cdd_reflect_from_json_object(obj, ti, target);
}

/* Parses a single `Source Description Object` from `sd_obj`. */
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
  rc = arazzo_parse_extensions(sd_obj, &out_sd->extensions);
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

/* Deserializes an `Arazzo_Info` structure from a `JSON_Object`. */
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
  rc = arazzo_parse_extensions(info_obj, &out_info->extensions);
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

/* Parses an Arazzo v1.1.0 specification from a Parson `JSON_Value`. */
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

  rc = arazzo_dup_opt_json_str(root_obj, "$self", &out_spec->self_uri);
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
    rc = arazzo_parse_components_object(comp_obj, &out_spec->components);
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
    rc = arazzo_parse_workflow_object(ev->object_val, &out_spec->workflows[i]);
    if (rc != CDD_C_SUCCESS)
      goto err_spec;
  }

  rc = arazzo_parse_extensions(root_obj, &out_spec->extensions);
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
  return rc == CDD_C_ERROR_MEMORY ? rc : CDD_C_SUCCESS;
}

/* Parses an Arazzo v1.1.0 specification from a JSON string. */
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
