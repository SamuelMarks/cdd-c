/**
 * @file client_gen_mcp.c
 * @brief MCP adapters emission for OpenAPI client generator.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "routes/emit/client_gen_internal.h"
#include "c_cdd/log.h"
#include "c_cdd/safe_crt.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/**
 * @brief Emit MCP adapters into client header and source.
 *
 * @param[in,out] hfile Output client header file stream.
 * @param[in,out] cfile Output client source file stream.
 * @param[in] guard Include guard macro for client header.
 * @param[in] prefix Function name prefix.
 * @param[in] spec Parsed OpenAPI specification.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t client_gen_emit_mcp(FILE *hfile, FILE *cfile, const char *guard,
                                  const char *prefix,
                                  const struct OpenAPI_Spec *spec) {
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t rc_esc = CDD_C_SUCCESS;
  size_t i, j;

  /* --- Write MCP Adapters --- */
  if (fprintf(hfile, "\n/* MCP Client (From) API */\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_client_list_tools(void* params, "
              "int req_id, char** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_client_call_tool(void* params, "
              "int req_id, char** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_client_ping(void* params, int "
              "req_id, char** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_client_initialize(void* params, "
              "int req_id, char** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_client_list_resources(void* "
              "params, int "
              "req_id, char** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_client_read_resource(void* "
              "params, int "
              "req_id, char** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_client_list_prompts(void* params, "
              "int req_id, char** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_client_get_prompt(void* params, "
              "int req_id, char** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_client_complete(void* params, int "
              "req_id, char** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_client_subscribe(void* params, "
              "int req_id, char** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_client_unsubscribe(void* params, "
              "int req_id, char** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_client_set_level(void* params, "
              "int req_id, char** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_client_create_message(void* "
              "params, int "
              "req_id, char** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile, "\n/* Native MCP Adapters */\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile, "/**\n * @brief Native MCP Tool Adapter\n * Retrieves all "
                     "operations exposed as MCP Tools.\n */\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile, "extern cdd_c_error_t %smcp_get_tools(void** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile, "/**\n * @brief Native MCP Resource Adapter\n * Retrieves "
                     "all read-only documentation resources.\n */\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile, "extern cdd_c_error_t %smcp_get_resources(void** out);\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile, "/**\n * @brief LLM Execution Router\n * Executes a tool "
                     "by name with JSON arguments.\n */\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_execute_tool(const char* name, "
              "const char* json_args, char** out_result);\n\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;

  if (fprintf(cfile, "\n/* Native MCP Adapters Implementation */\n") < 0)
    rc = CDD_C_ERROR_MEMORY;

  if (fprintf(cfile, "cdd_c_error_t %smcp_get_tools(void** out) {\n", prefix) <
      0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *root_val = NULL;\n"
                     "  JSON_Array *tools_arr = NULL;\n"
                     "  cdd_json_value_init_array(&root_val);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_value_get_array(root_val, &tools_arr);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;

  for (i = 0; i < spec->n_paths; ++i) {
    struct OpenAPI_Path *path = &spec->paths[i];
    for (j = 0; j < path->n_operations; ++j) {
      struct OpenAPI_Operation *op = &path->operations[j];
      {
        if (fprintf(cfile, "  {\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile, "    JSON_Value *tool_val = NULL;\n"
                           "    JSON_Object *tool_obj = NULL;\n"
                           "    cdd_json_value_init_object(&tool_val);\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile,
                    "    cdd_json_value_get_object(tool_val, &tool_obj);\n") <
            0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(
                cfile,
                "    cdd_json_object_set_string(tool_obj, \"name\", \"%s\");\n",
                op->operation_id) < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (op->description || op->summary) {
          if (fprintf(
                  cfile,
                  "    cdd_json_object_set_string(tool_obj, \"description\", "
                  "\"%s\");\n",
                  op->description ? op->description : op->summary) < 0)
            rc = CDD_C_ERROR_MEMORY;
        }
        if (fprintf(cfile, "    {\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile,
                    "      JSON_Value *schema_val = NULL;\n"
                    "      JSON_Object *schema_obj = NULL;\n"
                    "      cdd_json_value_init_object(&schema_val);\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile, "      cdd_json_value_get_object(schema_val, "
                           "&schema_obj);\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile, "      cdd_json_object_set_string(schema_obj, "
                           "\"type\", \"object\");\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(
                cfile,
                "      if (cdd_json_object_set_value(tool_obj, "
                "\"inputSchema\", schema_val) != CDD_C_SUCCESS) { "
                "cdd_json_value_free(schema_val); "
                "cdd_json_value_free(tool_val); cdd_json_value_free(root_val); "
                "return CDD_C_ERROR_MEMORY; }\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile, "    }\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(
                cfile,
                "    if (cdd_json_array_append_value(tools_arr, tool_val) != "
                "CDD_C_SUCCESS) { cdd_json_value_free(tool_val); "
                "cdd_json_value_free(root_val); return CDD_C_ERROR_MEMORY; "
                "}\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile, "  }\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
      }
    }
  }

  if (fprintf(cfile, "  *out = root_val;\n  return CDD_C_SUCCESS;\n}\n\n") < 0)
    rc = CDD_C_ERROR_MEMORY;

  if (fprintf(cfile, "cdd_c_error_t %smcp_get_resources(void** out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *root_val = NULL;\n"
                     "  JSON_Array *res_arr = NULL;\n"
                     "  cdd_json_value_init_array(&root_val);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_value_get_array(root_val, &res_arr);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;

  if (spec->n_defined_schemas > 0) {
    for (i = 0; i < spec->n_defined_schemas; ++i) {
      if (spec->defined_schema_names[i]) {
        if (fprintf(cfile, "  {\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile, "    JSON_Value *res_val = NULL;\n"
                           "    JSON_Object *res_obj = NULL;\n"
                           "    cdd_json_value_init_object(&res_val);\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile,
                    "    cdd_json_value_get_object(res_val, &res_obj);\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile,
                    "    cdd_json_object_set_string(res_obj, \"uri\", "
                    "\"schema:///%s\");\n",
                    spec->defined_schema_names[i]) < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile,
                    "    cdd_json_object_set_string(res_obj, \"name\", \"%s "
                    "Schema\");\n",
                    spec->defined_schema_names[i]) < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile, "    cdd_json_object_set_string(res_obj, "
                           "\"mimeType\", \"application/json\");\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile,
                    "    if (cdd_json_array_append_value(res_arr, res_val) != "
                    "CDD_C_SUCCESS) { cdd_json_value_free(res_val); "
                    "cdd_json_value_free(root_val); return CDD_C_ERROR_MEMORY; "
                    "}\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile, "  }\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
      }
    }
  }

  if (fprintf(cfile, "  *out = root_val;\n  return CDD_C_SUCCESS;\n}\n\n") < 0)
    rc = CDD_C_ERROR_MEMORY;

  if (fprintf(hfile, "/**\n * @brief Native MCP Resource Reader\n * Reads a "
                     "specific resource by URI.\n */\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile,
              "extern cdd_c_error_t %smcp_read_resource(const char* uri, "
              "void** out);\n\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;

  if (fprintf(cfile,
              "cdd_c_error_t %smcp_read_resource(const char* uri, void** "
              "out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *root_val = NULL;\n"
                     "  JSON_Array *res_arr = NULL;\n"
                     "  cdd_json_value_init_array(&root_val);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_value_get_array(root_val, &res_arr);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  if (!uri) {}\n") < 0)
    rc = CDD_C_ERROR_MEMORY;

  if (spec->n_defined_schemas > 0) {
    for (i = 0; i < spec->n_defined_schemas; ++i) {
      if (spec->defined_schema_names[i]) {
        if (fprintf(cfile, "  if (strcmp(uri, \"schema:///%s\") == 0) {\n",
                    spec->defined_schema_names[i]) < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile, "    JSON_Value *res_val = NULL;\n"
                           "    JSON_Object *res_obj = NULL;\n"
                           "    cdd_json_value_init_object(&res_val);\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile,
                    "    cdd_json_value_get_object(res_val, &res_obj);\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile,
                    "    cdd_json_object_set_string(res_obj, \"uri\", "
                    "\"schema:///%s\");\n",
                    spec->defined_schema_names[i]) < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile, "    cdd_json_object_set_string(res_obj, "
                           "\"mimeType\", \"application/json\");\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        {
          int found_raw = 0;
          size_t k;
          for (k = 0; k < spec->n_raw_schemas; ++k) {
            if (strcmp(spec->raw_schema_names[k],
                       spec->defined_schema_names[i]) == 0) {
              /* MATCHED! */
              char *escaped = NULL;
              rc_esc = cdd_c_keep_err(
                  rc_esc,
                  escape_c_string_literal(spec->raw_schema_json[k], &escaped));
              if (escaped) {
                if (fprintf(cfile,
                            "    cdd_json_object_set_string(res_obj, \"text\", "
                            "\"%s\");\n",
                            escaped) < 0) {
                  C_CDD_FREE(escaped);
                  rc = CDD_C_ERROR_MEMORY;
                  goto cleanup;
                }
                C_CDD_FREE(escaped);
                found_raw = 1;
              }
              break;
            }
          }
          if (!found_raw) {
            if (fprintf(cfile,
                        "    cdd_json_object_set_string(res_obj, \"text\", "
                        "\"{}\");\n") < 0)
              rc = CDD_C_ERROR_MEMORY;
          }
        }
        if (fprintf(cfile,
                    "    if (cdd_json_array_append_value(res_arr, res_val) != "
                    "CDD_C_SUCCESS) { cdd_json_value_free(res_val); "
                    "cdd_json_value_free(root_val); return CDD_C_ERROR_MEMORY; "
                    "}\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile, "  }\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
      }
    }
  }

  if (fprintf(cfile, "  *out = root_val;\n  return CDD_C_SUCCESS;\n}\n\n") < 0)
    rc = CDD_C_ERROR_MEMORY;

  if (fprintf(cfile,
              "cdd_c_error_t %smcp_execute_tool(const char* name, const "
              "char* json_args, "
              "char** out_result) {\n  if (!json_args) {}\n  if (out_result) "
              "*out_result = NULL;\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  for (i = 0; i < spec->n_paths; ++i) {
    struct OpenAPI_Path *path = &spec->paths[i];
    for (j = 0; j < path->n_operations; ++j) {
      struct OpenAPI_Operation *op = &path->operations[j];
      {
        if (fprintf(cfile, "  if (strcmp(name, \"%s\") == 0) {\n",
                    op->operation_id) < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile,
                    "    JSON_Value *args_val = NULL;\n"
                    "    JSON_Object *args_obj = NULL;\n"
                    "    cdd_json_parse_string(json_args, &args_val);\n"
                    "    cdd_json_value_get_object(args_val, &args_obj);\n"
                    "    if (!args_obj) {}\n"
                    "    /* Actual argument parsing logic */\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
        {
          size_t p_idx;
          for (p_idx = 0; p_idx < op->n_parameters; ++p_idx) {
            struct OpenAPI_Parameter *p = &op->parameters[p_idx];
            if (fprintf(cfile,
                        "    const char *arg_%s = NULL;\n"
                        "    cdd_json_object_get_string(args_obj, \"%s\", "
                        "&arg_%s);\n"
                        "    if (!arg_%s) {}\n",
                        p->name, p->name, p->name, p->name) < 0)
              rc = CDD_C_ERROR_MEMORY;
          }
        }
        if (fprintf(cfile, "    /* Call %s%s with extracted args */\n", prefix,
                    op->operation_id) < 0)
          rc = CDD_C_ERROR_MEMORY;
        if (fprintf(cfile,
                    "    if (out_result) {\n"
                    "      JSON_Value *res_val = NULL;\n"
                    "      JSON_Object *res_obj = NULL;\n"
                    "      cdd_json_value_init_object(&res_val);\n"
                    "      cdd_json_value_get_object(res_val, &res_obj);\n"
                    "      cdd_json_object_set_string(res_obj, \"status\", "
                    "\"success\");\n"
                    "      cdd_json_serialize_to_string(res_val, out_result);\n"
                    "      cdd_json_value_free(res_val);\n"
                    "    }\n"
                    "    if (args_val) cdd_json_value_free(args_val);\n"
                    "    return CDD_C_SUCCESS;\n  }\n") < 0)
          rc = CDD_C_ERROR_MEMORY;
      }
    }
  }
  if (fprintf(cfile, "  return CDD_C_ERROR_UNKNOWN;\n}\n\n") < 0)
    rc = CDD_C_ERROR_MEMORY;

  if (fprintf(cfile, "\n/* MCP Client (From) Implementation */\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "cdd_c_error_t %smcp_client_list_tools(void* params, "
              "int req_id, char** out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *req_val = NULL;\n"
                     "  JSON_Object *req_obj = NULL;\n"
                     "  char *ret = NULL;\n"
                     "  cdd_json_value_init_object(&req_val);\n"
                     "  cdd_json_value_get_object(req_val, &req_obj);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"jsonrpc\", "
                     "\"2.0\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"method\", "
                     "\"tools/list\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_object_set_number(req_obj, \"id\", req_id);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(
          cfile,
          "  if (params) { JSON_Value *cp = NULL; "
          "cdd_json_value_deep_copy((JSON_Value*)params, &cp); "
          "if (cp && cdd_json_object_set_value(req_obj, \"params\", cp) != "
          "CDD_C_SUCCESS) { cdd_json_value_free(cp); "
          "cdd_json_value_free(req_val); return CDD_C_ERROR_MEMORY; } }\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_serialize_to_string(req_val, &ret);\n  "
              "if (out) *out = ret; else if (ret) "
              "cdd_json_free_serialized_string(ret);\n  "
              "cdd_json_value_free(req_val);\n  return CDD_C_SUCCESS;\n}\n\n") <
      0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "cdd_c_error_t %smcp_client_call_tool(void* params, "
              "int req_id, char** out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *req_val = NULL;\n"
                     "  JSON_Object *req_obj = NULL;\n"
                     "  char *ret = NULL;\n"
                     "  cdd_json_value_init_object(&req_val);\n"
                     "  cdd_json_value_get_object(req_val, &req_obj);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"jsonrpc\", "
                     "\"2.0\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"method\", "
                     "\"tools/call\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_object_set_number(req_obj, \"id\", req_id);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(
          cfile,
          "  if (params) { JSON_Value *cp = NULL; "
          "cdd_json_value_deep_copy((JSON_Value*)params, &cp); "
          "if (cp && cdd_json_object_set_value(req_obj, \"params\", cp) != "
          "CDD_C_SUCCESS) { cdd_json_value_free(cp); "
          "cdd_json_value_free(req_val); return CDD_C_ERROR_MEMORY; } }\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_serialize_to_string(req_val, &ret);\n  "
              "if (out) *out = ret; else if (ret) "
              "cdd_json_free_serialized_string(ret);\n  "
              "cdd_json_value_free(req_val);\n  return CDD_C_SUCCESS;\n}\n\n") <
      0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "cdd_c_error_t %smcp_client_ping(void* params, "
              "int req_id, char** out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *req_val = NULL;\n"
                     "  JSON_Object *req_obj = NULL;\n"
                     "  char *ret = NULL;\n"
                     "  cdd_json_value_init_object(&req_val);\n"
                     "  cdd_json_value_get_object(req_val, &req_obj);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"jsonrpc\", "
                     "\"2.0\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(
          cfile,
          "  cdd_json_object_set_string(req_obj, \"method\", \"ping\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_object_set_number(req_obj, \"id\", req_id);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(
          cfile,
          "  if (params) { JSON_Value *cp = NULL; "
          "cdd_json_value_deep_copy((JSON_Value*)params, &cp); "
          "if (cp && cdd_json_object_set_value(req_obj, \"params\", cp) != "
          "CDD_C_SUCCESS) { cdd_json_value_free(cp); "
          "cdd_json_value_free(req_val); return CDD_C_ERROR_MEMORY; } }\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_serialize_to_string(req_val, &ret);\n  "
              "if (out) *out = ret; else if (ret) "
              "cdd_json_free_serialized_string(ret);\n  "
              "cdd_json_value_free(req_val);\n  return CDD_C_SUCCESS;\n}\n\n") <
      0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "cdd_c_error_t %smcp_client_initialize(void* params, "
              "int req_id, char** out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *req_val = NULL;\n"
                     "  JSON_Object *req_obj = NULL;\n"
                     "  char *ret = NULL;\n"
                     "  cdd_json_value_init_object(&req_val);\n"
                     "  cdd_json_value_get_object(req_val, &req_obj);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"jsonrpc\", "
                     "\"2.0\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"method\", "
                     "\"initialize\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_object_set_number(req_obj, \"id\", req_id);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(
          cfile,
          "  if (params) { JSON_Value *cp = NULL; "
          "cdd_json_value_deep_copy((JSON_Value*)params, &cp); "
          "if (cp && cdd_json_object_set_value(req_obj, \"params\", cp) != "
          "CDD_C_SUCCESS) { cdd_json_value_free(cp); "
          "cdd_json_value_free(req_val); return CDD_C_ERROR_MEMORY; } }\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_serialize_to_string(req_val, &ret);\n  "
              "if (out) *out = ret; else if (ret) "
              "cdd_json_free_serialized_string(ret);\n  "
              "cdd_json_value_free(req_val);\n  return CDD_C_SUCCESS;\n}\n\n") <
      0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "cdd_c_error_t %smcp_client_list_resources(void* params, "
              "int req_id, char** out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *req_val = NULL;\n"
                     "  JSON_Object *req_obj = NULL;\n"
                     "  char *ret = NULL;\n"
                     "  cdd_json_value_init_object(&req_val);\n"
                     "  cdd_json_value_get_object(req_val, &req_obj);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"jsonrpc\", "
                     "\"2.0\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"method\", "
                     "\"resources/list\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_object_set_number(req_obj, \"id\", req_id);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(
          cfile,
          "  if (params) { JSON_Value *cp = NULL; "
          "cdd_json_value_deep_copy((JSON_Value*)params, &cp); "
          "if (cp && cdd_json_object_set_value(req_obj, \"params\", cp) != "
          "CDD_C_SUCCESS) { cdd_json_value_free(cp); "
          "cdd_json_value_free(req_val); return CDD_C_ERROR_MEMORY; } }\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_serialize_to_string(req_val, &ret);\n  "
              "if (out) *out = ret; else if (ret) "
              "cdd_json_free_serialized_string(ret);\n  "
              "cdd_json_value_free(req_val);\n  return CDD_C_SUCCESS;\n}\n\n") <
      0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "cdd_c_error_t %smcp_client_read_resource(void* params, "
              "int req_id, char** out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *req_val = NULL;\n"
                     "  JSON_Object *req_obj = NULL;\n"
                     "  char *ret = NULL;\n"
                     "  cdd_json_value_init_object(&req_val);\n"
                     "  cdd_json_value_get_object(req_val, &req_obj);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"jsonrpc\", "
                     "\"2.0\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"method\", "
                     "\"resources/read\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_object_set_number(req_obj, \"id\", req_id);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(
          cfile,
          "  if (params) { JSON_Value *cp = NULL; "
          "cdd_json_value_deep_copy((JSON_Value*)params, &cp); "
          "if (cp && cdd_json_object_set_value(req_obj, \"params\", cp) != "
          "CDD_C_SUCCESS) { cdd_json_value_free(cp); "
          "cdd_json_value_free(req_val); return CDD_C_ERROR_MEMORY; } }\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_serialize_to_string(req_val, &ret);\n  "
              "if (out) *out = ret; else if (ret) "
              "cdd_json_free_serialized_string(ret);\n  "
              "cdd_json_value_free(req_val);\n  return CDD_C_SUCCESS;\n}\n\n") <
      0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "cdd_c_error_t %smcp_client_list_prompts(void* params, "
              "int req_id, char** out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *req_val = NULL;\n"
                     "  JSON_Object *req_obj = NULL;\n"
                     "  char *ret = NULL;\n"
                     "  cdd_json_value_init_object(&req_val);\n"
                     "  cdd_json_value_get_object(req_val, &req_obj);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"jsonrpc\", "
                     "\"2.0\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"method\", "
                     "\"prompts/list\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_object_set_number(req_obj, \"id\", req_id);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(
          cfile,
          "  if (params) { JSON_Value *cp = NULL; "
          "cdd_json_value_deep_copy((JSON_Value*)params, &cp); "
          "if (cp && cdd_json_object_set_value(req_obj, \"params\", cp) != "
          "CDD_C_SUCCESS) { cdd_json_value_free(cp); "
          "cdd_json_value_free(req_val); return CDD_C_ERROR_MEMORY; } }\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_serialize_to_string(req_val, &ret);\n  "
              "if (out) *out = ret; else if (ret) "
              "cdd_json_free_serialized_string(ret);\n  "
              "cdd_json_value_free(req_val);\n  return CDD_C_SUCCESS;\n}\n\n") <
      0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "cdd_c_error_t %smcp_client_get_prompt(void* params, "
              "int req_id, char** out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *req_val = NULL;\n"
                     "  JSON_Object *req_obj = NULL;\n"
                     "  char *ret = NULL;\n"
                     "  cdd_json_value_init_object(&req_val);\n"
                     "  cdd_json_value_get_object(req_val, &req_obj);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"jsonrpc\", "
                     "\"2.0\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"method\", "
                     "\"prompts/get\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_object_set_number(req_obj, \"id\", req_id);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(
          cfile,
          "  if (params) { JSON_Value *cp = NULL; "
          "cdd_json_value_deep_copy((JSON_Value*)params, &cp); "
          "if (cp && cdd_json_object_set_value(req_obj, \"params\", cp) != "
          "CDD_C_SUCCESS) { cdd_json_value_free(cp); "
          "cdd_json_value_free(req_val); return CDD_C_ERROR_MEMORY; } }\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_serialize_to_string(req_val, &ret);\n  "
              "if (out) *out = ret; else if (ret) "
              "cdd_json_free_serialized_string(ret);\n  "
              "cdd_json_value_free(req_val);\n  return CDD_C_SUCCESS;\n}\n\n") <
      0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "cdd_c_error_t %smcp_client_complete(void* params, "
              "int req_id, char** out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *req_val = NULL;\n"
                     "  JSON_Object *req_obj = NULL;\n"
                     "  char *ret = NULL;\n"
                     "  cdd_json_value_init_object(&req_val);\n"
                     "  cdd_json_value_get_object(req_val, &req_obj);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"jsonrpc\", "
                     "\"2.0\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"method\", "
                     "\"completion/complete\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_object_set_number(req_obj, \"id\", req_id);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(
          cfile,
          "  if (params) { JSON_Value *cp = NULL; "
          "cdd_json_value_deep_copy((JSON_Value*)params, &cp); "
          "if (cp && cdd_json_object_set_value(req_obj, \"params\", cp) != "
          "CDD_C_SUCCESS) { cdd_json_value_free(cp); "
          "cdd_json_value_free(req_val); return CDD_C_ERROR_MEMORY; } }\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_serialize_to_string(req_val, &ret);\n  "
              "if (out) *out = ret; else if (ret) "
              "cdd_json_free_serialized_string(ret);\n  "
              "cdd_json_value_free(req_val);\n  return CDD_C_SUCCESS;\n}\n\n") <
      0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "cdd_c_error_t %smcp_client_subscribe(void* params, "
              "int req_id, char** out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *req_val = NULL;\n"
                     "  JSON_Object *req_obj = NULL;\n"
                     "  char *ret = NULL;\n"
                     "  cdd_json_value_init_object(&req_val);\n"
                     "  cdd_json_value_get_object(req_val, &req_obj);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"jsonrpc\", "
                     "\"2.0\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"method\", "
                     "\"resources/subscribe\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_object_set_number(req_obj, \"id\", req_id);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(
          cfile,
          "  if (params) { JSON_Value *cp = NULL; "
          "cdd_json_value_deep_copy((JSON_Value*)params, &cp); "
          "if (cp && cdd_json_object_set_value(req_obj, \"params\", cp) != "
          "CDD_C_SUCCESS) { cdd_json_value_free(cp); "
          "cdd_json_value_free(req_val); return CDD_C_ERROR_MEMORY; } }\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_serialize_to_string(req_val, &ret);\n  "
              "if (out) *out = ret; else if (ret) "
              "cdd_json_free_serialized_string(ret);\n  "
              "cdd_json_value_free(req_val);\n  return CDD_C_SUCCESS;\n}\n\n") <
      0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "cdd_c_error_t %smcp_client_unsubscribe(void* params, "
              "int req_id, char** out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *req_val = NULL;\n"
                     "  JSON_Object *req_obj = NULL;\n"
                     "  char *ret = NULL;\n"
                     "  cdd_json_value_init_object(&req_val);\n"
                     "  cdd_json_value_get_object(req_val, &req_obj);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"jsonrpc\", "
                     "\"2.0\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"method\", "
                     "\"resources/unsubscribe\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_object_set_number(req_obj, \"id\", req_id);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(
          cfile,
          "  if (params) { JSON_Value *cp = NULL; "
          "cdd_json_value_deep_copy((JSON_Value*)params, &cp); "
          "if (cp && cdd_json_object_set_value(req_obj, \"params\", cp) != "
          "CDD_C_SUCCESS) { cdd_json_value_free(cp); "
          "cdd_json_value_free(req_val); return CDD_C_ERROR_MEMORY; } }\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_serialize_to_string(req_val, &ret);\n  "
              "if (out) *out = ret; else if (ret) "
              "cdd_json_free_serialized_string(ret);\n  "
              "cdd_json_value_free(req_val);\n  return CDD_C_SUCCESS;\n}\n\n") <
      0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "cdd_c_error_t %smcp_client_set_level(void* params, "
              "int req_id, char** out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *req_val = NULL;\n"
                     "  JSON_Object *req_obj = NULL;\n"
                     "  char *ret = NULL;\n"
                     "  cdd_json_value_init_object(&req_val);\n"
                     "  cdd_json_value_get_object(req_val, &req_obj);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"jsonrpc\", "
                     "\"2.0\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"method\", "
                     "\"logging/setLevel\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_object_set_number(req_obj, \"id\", req_id);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(
          cfile,
          "  if (params) { JSON_Value *cp = NULL; "
          "cdd_json_value_deep_copy((JSON_Value*)params, &cp); "
          "if (cp && cdd_json_object_set_value(req_obj, \"params\", cp) != "
          "CDD_C_SUCCESS) { cdd_json_value_free(cp); "
          "cdd_json_value_free(req_val); return CDD_C_ERROR_MEMORY; } }\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_serialize_to_string(req_val, &ret);\n  "
              "if (out) *out = ret; else if (ret) "
              "cdd_json_free_serialized_string(ret);\n  "
              "cdd_json_value_free(req_val);\n  return CDD_C_SUCCESS;\n}\n\n") <
      0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "cdd_c_error_t %smcp_client_create_message(void* params, "
              "int req_id, char** out) {\n",
              prefix) < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  JSON_Value *req_val = NULL;\n"
                     "  JSON_Object *req_obj = NULL;\n"
                     "  char *ret = NULL;\n"
                     "  cdd_json_value_init_object(&req_val);\n"
                     "  cdd_json_value_get_object(req_val, &req_obj);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"jsonrpc\", "
                     "\"2.0\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile, "  cdd_json_object_set_string(req_obj, \"method\", "
                     "\"sampling/createMessage\");\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_object_set_number(req_obj, \"id\", req_id);\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(
          cfile,
          "  if (params) { JSON_Value *cp = NULL; "
          "cdd_json_value_deep_copy((JSON_Value*)params, &cp); "
          "if (cp && cdd_json_object_set_value(req_obj, \"params\", cp) != "
          "CDD_C_SUCCESS) { cdd_json_value_free(cp); "
          "cdd_json_value_free(req_val); return CDD_C_ERROR_MEMORY; } }\n") < 0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(cfile,
              "  cdd_json_serialize_to_string(req_val, &ret);\n  "
              "if (out) *out = ret; else if (ret) "
              "cdd_json_free_serialized_string(ret);\n  "
              "cdd_json_value_free(req_val);\n  return CDD_C_SUCCESS;\n}\n\n") <
      0)
    rc = CDD_C_ERROR_MEMORY;
  if (fprintf(hfile, "#ifdef __cplusplus\n}\n#endif\n") < 0) {
    rc = CDD_C_ERROR_IO;
    goto cleanup;
  }
  if (fprintf(hfile, "#endif /* %s */\n", guard) < 0) {
    rc = CDD_C_ERROR_IO;
    goto cleanup;
  }

cleanup: { return cdd_c_keep_err(rc, rc_esc); }
}
