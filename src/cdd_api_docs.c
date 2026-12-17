/**
 * @file cdd_api_docs.c
 * @brief OpenAPI and Arazzo documentation JSON and code-snippet generator API.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "cdd_api.h"
#include "c_cdd/memory.h"
#include "functions/parse/fs.h"
#include "functions/parse/str.h"
#include "arazzo/parse/arazzo.h"
#include "openapi/parse/openapi.h"
#include "routes/emit/arazzo_cli_gen.h"
#include "routes/emit/arazzo_client_gen.h"
#include "routes/emit/arazzo_server_gen.h"
#include "routes/emit/cli_gen.h"
#include "routes/emit/client_gen.h"
#include "routes/emit/server_gen.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/**
 * @brief Allocates a `JSON_Value` object and retrieves its inner `JSON_Object`.
 *
 * @param[out] out_val Output `JSON_Value` pointer.
 * @param[out] out_obj Output `JSON_Object` pointer.
 * @return `CDD_C_SUCCESS` on success, or `CDD_C_ERROR_MEMORY` on OOM.
 */
static cdd_c_error_t init_json_object_pair(JSON_Value **out_val,
                                           JSON_Object **out_obj) {
  JSON_Value *val = NULL;
  cdd_c_error_t rc = cdd_json_value_init_object(&val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_value_get_object(val, out_obj);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  *out_val = val;
  val = NULL;

cleanup: { return cdd_c_keep_err(rc, cdd_json_value_free(val)); }
}

/**
 * @brief Sets `key` on `obj` to newly created `val`, freeing `val` on failure.
 *
 * @param[in,out] obj Target `JSON_Object`.
 * @param[in] key Property name.
 * @param[in] val Newly created `JSON_Value` whose ownership is transferred.
 * @return `CDD_C_SUCCESS` on success, or error code on OOM.
 */
static cdd_c_error_t set_json_object_owned(JSON_Object *obj, const char *key,
                                           JSON_Value *val) {
  cdd_c_error_t rc = cdd_json_object_set_value(obj, key, val);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_value_free(val));
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Build a structured documentation code JSON object.
 *
 * @param[in] snippet Core C SDK invocation snippet string.
 * @param[in] no_imports Non-zero to omit the imports field.
 * @param[in] no_wrapping Non-zero to omit wrapper_start and wrapper_end fields.
 * @param[out] out_val Pointer to receive the constructed JSON_Value object.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
static cdd_c_error_t cdd_docs_build_code_val(const char *snippet,
                                             int no_imports, int no_wrapping,
                                             JSON_Value **out_val) {
  JSON_Value *code_val = NULL;
  JSON_Object *code_obj = NULL;
  cdd_c_error_t rc;

  rc = init_json_object_pair(&code_val, &code_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (!no_imports) {
    rc = cdd_json_object_set_string(
        code_obj, "imports",
        "#include \"generated_client.h\"\n#include <stdio.h>");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }
  if (!no_wrapping) {
    rc = cdd_json_object_set_string(
        code_obj, "wrapper_start",
        "int main(void) {\n  struct HttpClient client;\n  struct ApiError *err "
        "= NULL;\n  cdd_c_error_t rc;");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }
  rc = cdd_json_object_set_string(code_obj, "snippet", snippet);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (!no_wrapping) {
    rc = cdd_json_object_set_string(
        code_obj, "wrapper_end",
        "  api_cleanup(&client);\n  return (int)CDD_C_SUCCESS;\n}");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }
  *out_val = code_val;
  return CDD_C_SUCCESS;

cleanup: { return cdd_c_keep_err(rc, cdd_json_value_free(code_val)); }
}

/**
 * @brief Format the C SDK invocation snippet for an OpenAPI operation and
 * build its documentation JSON object.
 *
 * @param[in] op OpenAPI operation structure.
 * @param[in] no_imports Non-zero to omit the imports field.
 * @param[in] no_wrapping Non-zero to omit the 2-space leading indentation and
 * wrapper fields.
 * @param[out] out_val Output pointer receiving the constructed code JSON_Value.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
static cdd_c_error_t
cdd_docs_build_op_code_val(const struct OpenAPI_Operation *op, int no_imports,
                           int no_wrapping, JSON_Value **out_val) {
  const char *op_id = op->operation_id ? op->operation_id : "unknown";
  const char *ind = no_wrapping ? "" : "  ";
  char snippet[4096];
  char decls[2048];
  char call_args[1024];
  size_t k;

  decls[0] = '\0';
  call_args[0] = '\0';

  if (no_wrapping) {
    CDD_STRCAT(decls, sizeof(decls), "cdd_c_error_t rc;\n");
  }

  for (k = 0; k < op->n_parameters; k++) {
    const struct OpenAPI_Parameter *param = &op->parameters[k];
    const char *pname = param->name;
    const char *ptype = param->type;
    char decl_line[256];
    char arg_item[128];

    if (param->is_array) {
      CDD_SNPRINTF(decl_line, sizeof(decl_line),
                   "%sconst char *%s[] = {\"example\"};\n", ind, pname);
      CDD_SNPRINTF(arg_item, sizeof(arg_item), ", %s, 1", pname);
    } else if (strcmp(ptype, "integer") == 0) {
      CDD_SNPRINTF(decl_line, sizeof(decl_line), "%sint %s = 1;\n", ind, pname);
      CDD_SNPRINTF(arg_item, sizeof(arg_item), ", %s", pname);
    } else if (strcmp(ptype, "number") == 0) {
      CDD_SNPRINTF(decl_line, sizeof(decl_line), "%sdouble %s = 1.0;\n", ind,
                   pname);
      CDD_SNPRINTF(arg_item, sizeof(arg_item), ", %s", pname);
    } else {
      CDD_SNPRINTF(decl_line, sizeof(decl_line),
                   "%sconst char *%s = \"example\";\n", ind, pname);
      CDD_SNPRINTF(arg_item, sizeof(arg_item), ", %s", pname);
    }
    CDD_STRCAT(decls, sizeof(decls), decl_line);
    CDD_STRCAT(call_args, sizeof(call_args), arg_item);
  }

  if (op->req_body.ref_name) {
    char decl_line[256];
    CDD_SNPRINTF(decl_line, sizeof(decl_line), "%sstruct %s req_body = {0};\n",
                 ind, op->req_body.ref_name);
    CDD_STRCAT(decls, sizeof(decls), decl_line);
    CDD_STRCAT(call_args, sizeof(call_args), ", &req_body");
  } else if (op->req_body.content_type) {
    char decl_line[256];
    CDD_SNPRINTF(decl_line, sizeof(decl_line),
                 "%sconst char *req_body = \"{}\";\n", ind);
    CDD_STRCAT(decls, sizeof(decls), decl_line);
    CDD_STRCAT(call_args, sizeof(call_args), ", req_body");
  }

  if (no_wrapping) {
    CDD_SNPRINTF(snippet, sizeof(snippet),
                 "%s/* Call the %s API */\nrc = "
                 "api_%s(&client%s, &err);\nif (rc != CDD_C_SUCCESS) {\n  "
                 "fprintf(stderr, \"Error: %%d\\n\", rc);\n}",
                 decls, op_id, op_id, call_args);
  } else {
    CDD_SNPRINTF(snippet, sizeof(snippet),
                 "%s%sapi_init(&client, \"https://api.example.com\");\n"
                 "%s/* Call the %s API */\n%src = "
                 "api_%s(&client%s, &err);\n%sif (rc != CDD_C_SUCCESS) {\n%s  "
                 "fprintf(stderr, \"Error: %%d\\n\", rc);\n%s}",
                 decls, ind, ind, op_id, ind, op_id, call_args, ind, ind, ind);
  }
  return cdd_docs_build_code_val(snippet, no_imports, no_wrapping, out_val);
}

/**
 * @brief Populate a documentation JSON route map from an array of OpenAPI
 * paths.
 *
 * @param[in,out] target_obj Target JSON_Object (`endpoints` or `webhooks`).
 * @param[in] paths Array of OpenAPI_Path items.
 * @param[in] n_paths Number of path items.
 * @param[in] no_imports Non-zero to omit imports.
 * @param[in] no_wrapping Non-zero to omit main() wrapper.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
static cdd_c_error_t
cdd_docs_populate_path_map(JSON_Object *target_obj,
                           const struct OpenAPI_Path *paths, size_t n_paths,
                           int no_imports, int no_wrapping) {
  size_t p, op_idx;
  cdd_c_error_t rc;

  for (p = 0; p < n_paths; p++) {
    const struct OpenAPI_Path *pi = &paths[p];
    JSON_Value *path_val = NULL;
    JSON_Object *path_obj = NULL;
    rc = init_json_object_pair(&path_val, &path_obj);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = set_json_object_owned(target_obj, pi->route, path_val);
    if (rc != CDD_C_SUCCESS)
      return rc;

    for (op_idx = 0; op_idx < pi->n_operations; op_idx++) {
      const struct OpenAPI_Operation *op = &pi->operations[op_idx];
      const char *method = "";
      JSON_Value *code_val = NULL;

      switch (op->verb) {
      case OA_VERB_GET:
        method = "get";
        break;
      case OA_VERB_POST:
        method = "post";
        break;
      case OA_VERB_PUT:
        method = "put";
        break;
      case OA_VERB_DELETE:
        method = "delete";
        break;
      case OA_VERB_PATCH:
        method = "patch";
        break;
      case OA_VERB_HEAD:
        method = "head";
        break;
      case OA_VERB_OPTIONS:
        method = "options";
        break;
      case OA_VERB_TRACE:
        method = "trace";
        break;
      default:
        method = "custom";
        break;
      }

      rc = cdd_docs_build_op_code_val(op, no_imports, no_wrapping, &code_val);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = set_json_object_owned(path_obj, method, code_val);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Builds the root documentation `JSON_Value` for a loaded Arazzo spec.
 *
 * @param[in] az_spec Loaded Arazzo specification.
 * @param[in] no_imports Non-zero to omit imports.
 * @param[in] no_wrapping Non-zero to omit `main()` wrapper.
 * @param[out] out_root_val Output pointer receiving the root `JSON_Value`.
 * @return `CDD_C_SUCCESS` on success, or error code on OOM.
 */
static cdd_c_error_t build_arazzo_docs_root(const struct Arazzo_Spec *az_spec,
                                            int no_imports, int no_wrapping,
                                            JSON_Value **out_root_val) {
  size_t w;
  const char *ind = no_wrapping ? "" : "  ";
  JSON_Value *root_val = NULL;
  JSON_Object *root_obj = NULL;
  JSON_Value *endpoints_val = NULL;
  JSON_Value *workflows_val = NULL;
  JSON_Object *workflows_obj = NULL;
  cdd_c_error_t rc;

  rc = init_json_object_pair(&root_val, &root_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_json_value_init_object(&endpoints_val);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = set_json_object_owned(root_obj, "endpoints", endpoints_val);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = init_json_object_pair(&workflows_val, &workflows_obj);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = set_json_object_owned(root_obj, "workflows", workflows_val);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  for (w = 0; w < az_spec->n_workflows; w++) {
    const char *wf_id = az_spec->workflows[w].workflow_id;
    char snippet[1024];
    JSON_Value *code_val = NULL;

    if (no_wrapping) {
      CDD_SNPRINTF(snippet, sizeof(snippet),
                   "cdd_c_error_t rc;\n"
                   "struct arazzo_%s_inputs inputs = {0};\n"
                   "struct arazzo_%s_outputs outputs = {0};\n"
                   "rc = arazzo_run_workflow_%s(&clients, &inputs, "
                   "&outputs);\n"
                   "if (rc != CDD_C_SUCCESS) {\n"
                   "  fprintf(stderr, \"Error: %%d\\n\", rc);\n"
                   "}\n"
                   "arazzo_%s_outputs_free(&outputs);",
                   wf_id, wf_id, wf_id, wf_id);
    } else {
      CDD_SNPRINTF(snippet, sizeof(snippet),
                   "%sstruct arazzo_%s_inputs inputs = {0};\n"
                   "%sstruct arazzo_%s_outputs outputs = {0};\n"
                   "%sapi_init(&client, \"https://api.example.com\");\n"
                   "%src = arazzo_run_workflow_%s(&clients, &inputs, "
                   "&outputs);\n"
                   "%sif (rc != CDD_C_SUCCESS) {\n"
                   "%s  fprintf(stderr, \"Error: %%d\\n\", rc);\n"
                   "%s}\n"
                   "%sarazzo_%s_outputs_free(&outputs);",
                   ind, wf_id, ind, wf_id, ind, ind, wf_id, ind, ind, ind, ind,
                   wf_id);
    }
    rc = cdd_docs_build_code_val(snippet, no_imports, no_wrapping, &code_val);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = set_json_object_owned(workflows_obj, wf_id, code_val);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  *out_root_val = root_val;
  return CDD_C_SUCCESS;

cleanup: { return cdd_c_keep_err(rc, cdd_json_value_free(root_val)); }
}

/**
 * @brief Builds the root documentation `JSON_Value` for a loaded OpenAPI spec.
 *
 * @param[in] spec Loaded OpenAPI specification.
 * @param[in] no_imports Non-zero to omit imports.
 * @param[in] no_wrapping Non-zero to omit `main()` wrapper.
 * @param[out] out_root_val Output pointer receiving the root `JSON_Value`.
 * @return `CDD_C_SUCCESS` on success, or error code on OOM.
 */
static cdd_c_error_t build_openapi_docs_root(const struct OpenAPI_Spec *spec,
                                             int no_imports, int no_wrapping,
                                             JSON_Value **out_root_val) {
  JSON_Value *root_val = NULL;
  JSON_Object *root_obj = NULL;
  JSON_Value *endpoints_val = NULL;
  JSON_Object *endpoints_obj = NULL;
  cdd_c_error_t rc;

  rc = init_json_object_pair(&root_val, &root_obj);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = init_json_object_pair(&endpoints_val, &endpoints_obj);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = set_json_object_owned(root_obj, "endpoints", endpoints_val);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  rc = cdd_docs_populate_path_map(endpoints_obj, spec->paths, spec->n_paths,
                                  no_imports, no_wrapping);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  if (spec->n_webhooks > 0) {
    JSON_Value *webhooks_val = NULL;
    JSON_Object *webhooks_obj = NULL;
    rc = init_json_object_pair(&webhooks_val, &webhooks_obj);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = set_json_object_owned(root_obj, "webhooks", webhooks_val);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_docs_populate_path_map(webhooks_obj, spec->webhooks,
                                    spec->n_webhooks, no_imports, no_wrapping);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  *out_root_val = root_val;
  return CDD_C_SUCCESS;

cleanup: { return cdd_c_keep_err(rc, cdd_json_value_free(root_val)); }
}

/**
 * @brief Writes serialized documentation JSON once `is_dir` has been resolved.
 *
 * @param[in] output_target Non-NULL output file or directory path.
 * @param[in] serialized Null-terminated pretty-printed JSON string.
 * @param[in] is_dir_ptr Pointer to directory flag populated by caller.
 * @param[in] dir_rc Status from `fs_is_directory`.
 * @return `CDD_C_SUCCESS` on success, or error code on OOM/I/O failure.
 */
static cdd_c_error_t write_docs_json_target_resolved(const char *output_target,
                                                     const char *serialized,
                                                     const int *is_dir_ptr,
                                                     cdd_c_error_t dir_rc) {
  if (*is_dir_ptr) {
    char *out_file = NULL;
    cdd_c_error_t rc = fs_path_join(output_target, "docs.json", &out_file);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = fs_write_to_file(out_file, serialized);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(out_file);
      return rc;
    }
    C_CDD_FREE(out_file);
    return dir_rc;
  }
  return cdd_c_keep_err(fs_write_to_file(output_target, serialized), dir_rc);
}

/**
 * @brief Writes serialized documentation JSON to `output_target` (directory or
 * file path) or `stdout` if `output_target` is `NULL`.
 *
 * @param[in] output_target Optional output file or directory path.
 * @param[in] serialized Null-terminated pretty-printed JSON string.
 * @return `CDD_C_SUCCESS` on success, or error code on OOM/I/O failure.
 */
static cdd_c_error_t write_docs_json_output(const char *output_target,
                                            const char *serialized) {
  int is_dir = 0;

  if (!output_target) {
    printf("%s\n", serialized);
    return CDD_C_SUCCESS;
  }
  return write_docs_json_target_resolved(
      output_target, serialized, &is_dir,
      fs_is_directory(output_target, &is_dir));
}

/**
 * @brief Serializes `root_val` as pretty-printed JSON and writes it to
 * `output_target` (or `stdout`).
 *
 * @param[in] root_val Constructed documentation root `JSON_Value`.
 * @param[in] output_target Optional output file/directory path.
 * @return `CDD_C_SUCCESS` on success, or error code on OOM/I/O failure.
 */
static cdd_c_error_t serialize_and_write_docs_json(JSON_Value *root_val,
                                                   const char *output_target) {
  char *serialized = NULL;
  cdd_c_error_t rc = cdd_json_serialize_to_string_pretty(root_val, &serialized);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = write_docs_json_output(output_target, serialized);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_json_free_serialized_string(serialized));
  }
  return cdd_json_free_serialized_string(serialized);
}

/*
 * @brief Generate documentation JSON containing C code snippets for an OpenAPI
 * or Arazzo specification.
 *
 * @param[in] config Configuration parameters for documentation JSON generation.
 * @return CDD_C_SUCCESS on success, or an error code on failure.
 */
cdd_c_error_t cdd_generate_docs_json(const cdd_docs_json_config_t *config) {
  const char *input_file;
  int no_imports;
  int no_wrapping;
  struct OpenAPI_Spec spec = {0};
  struct Arazzo_Spec az_spec;
  cdd_c_error_t rc;
  cdd_c_error_t az_rc;
  JSON_Value *parsed_root = NULL;
  JSON_Value *root_val = NULL;

  if (!config || !config->input)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  input_file = config->input;
  no_imports = (int)config->no_imports;
  no_wrapping = (int)config->no_wrapping;

  rc = cdd_json_parse_file(input_file, &parsed_root);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(CDD_C_ERROR_PARSE, rc);
  }

  memset(&az_spec, 0, sizeof(az_spec));
  az_rc = arazzo_load_from_json_value(parsed_root, &az_spec);
  if (az_rc == CDD_C_SUCCESS) {
    rc = build_arazzo_docs_root(&az_spec, no_imports, no_wrapping, &root_val);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          cdd_c_keep_err(rc, cdd_json_value_free(parsed_root)),
          arazzo_spec_free(&az_spec));
    }
    rc = serialize_and_write_docs_json(root_val, config->output);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          cdd_c_keep_err(cdd_c_keep_err(rc, cdd_json_value_free(parsed_root)),
                         cdd_json_value_free(root_val)),
          arazzo_spec_free(&az_spec));
    }
    return cdd_c_keep_err(
        cdd_c_keep_err(cdd_c_keep_err(az_rc, cdd_json_value_free(parsed_root)),
                       cdd_json_value_free(root_val)),
        arazzo_spec_free(&az_spec));
  }

  rc = openapi_load_from_json(parsed_root, &spec);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(cdd_c_keep_err(rc, cdd_json_value_free(parsed_root)),
                          arazzo_spec_free(&az_spec));
  }
  rc = build_openapi_docs_root(&spec, no_imports, no_wrapping, &root_val);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(
        cdd_c_keep_err(cdd_c_keep_err(rc, cdd_json_value_free(parsed_root)),
                       openapi_spec_free(&spec)),
        arazzo_spec_free(&az_spec));
  }
  rc = serialize_and_write_docs_json(root_val, config->output);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(
        cdd_c_keep_err(
            cdd_c_keep_err(cdd_c_keep_err(rc, cdd_json_value_free(parsed_root)),
                           cdd_json_value_free(root_val)),
            openapi_spec_free(&spec)),
        arazzo_spec_free(&az_spec));
  }
  return cdd_c_keep_err(
      cdd_c_keep_err(cdd_json_value_free(parsed_root),
                     cdd_json_value_free(root_val)),
      cdd_c_keep_err(openapi_spec_free(&spec), arazzo_spec_free(&az_spec)));
}
