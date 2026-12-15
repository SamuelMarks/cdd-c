/**
 * @file openapi_copy_operations.c
 * @brief Deep copy routines for operations, paths, servers, and links.
 * @author Samuel Marks
 */

/* clang-format off */
#include "openapi/parse/openapi_internal.h"
/* clang-format on */

/**
 * @brief Frees nested allocations of a single OpenAPI_Server structure and
 * zeroes it.
 *
 * @param[in,out] srv Server structure whose fields are released.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t server_fields_free(struct OpenAPI_Server *srv) {
  size_t v, e;
  C_CDD_FREE(srv->url);
  C_CDD_FREE(srv->description);
  C_CDD_FREE(srv->name);
  C_CDD_FREE(srv->extensions_json);
  for (v = 0; v < srv->n_variables; ++v) {
    struct OpenAPI_ServerVariable *var = &srv->variables[v];
    C_CDD_FREE(var->name);
    C_CDD_FREE(var->default_value);
    C_CDD_FREE(var->description);
    C_CDD_FREE(var->extensions_json);
    for (e = 0; e < var->n_enum_values; ++e)
      C_CDD_FREE(var->enum_values[e]);
    C_CDD_FREE(var->enum_values);
  }
  C_CDD_FREE(srv->variables);
  memset(srv, 0, sizeof(*srv));
  return CDD_C_SUCCESS;
}

/**
 * @brief Internal helper to deep-copy server object fields without partial
 * output cleanup.
 *
 * @param[out] dst Destination OpenAPI_Server structure.
 * @param[in] src Source OpenAPI_Server structure.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t
copy_server_object_inner(struct OpenAPI_Server *dst,
                         const struct OpenAPI_Server *src) {
  size_t v, e;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (!dst || !src)
    return CDD_C_SUCCESS;
  if (src->url) {
    rc = c_cdd_strdup(src->url, &dst->url);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->description) {
    rc = c_cdd_strdup(src->description, &dst->description);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->name) {
    rc = c_cdd_strdup(src->name, &dst->name);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->extensions_json) {
    rc = c_cdd_strdup(src->extensions_json, &dst->extensions_json);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->n_variables > 0 && src->variables) {
    dst->variables = (struct OpenAPI_ServerVariable *)C_CDD_CALLOC(
        src->n_variables, sizeof(struct OpenAPI_ServerVariable));
    if (!dst->variables)
      return CDD_C_ERROR_MEMORY;
    dst->n_variables = src->n_variables;
    for (v = 0; v < src->n_variables; ++v) {
      const struct OpenAPI_ServerVariable *src_var = &src->variables[v];
      struct OpenAPI_ServerVariable *dst_var = &dst->variables[v];
      if (src_var->name) {
        rc = c_cdd_strdup(src_var->name, &dst_var->name);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (src_var->default_value) {
        rc = c_cdd_strdup(src_var->default_value, &dst_var->default_value);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (src_var->description) {
        rc = c_cdd_strdup(src_var->description, &dst_var->description);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (src_var->extensions_json) {
        rc = c_cdd_strdup(src_var->extensions_json, &dst_var->extensions_json);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (src_var->n_enum_values > 0 && src_var->enum_values) {
        dst_var->enum_values =
            (char **)C_CDD_CALLOC(src_var->n_enum_values, sizeof(char *));
        if (!dst_var->enum_values)
          return CDD_C_ERROR_MEMORY;
        dst_var->n_enum_values = src_var->n_enum_values;
        for (e = 0; e < src_var->n_enum_values; ++e) {
          if (src_var->enum_values[e]) {
            rc =
                c_cdd_strdup(src_var->enum_values[e], &dst_var->enum_values[e]);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
    }
  }
  return rc;
}

/**
 * @brief Creates a deep copy of server object.
 *
 * @param[out] dst Destination OpenAPI_Server structure.
 * @param[in] src Source OpenAPI_Server structure.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t copy_server_object(struct OpenAPI_Server *dst,
                                 const struct OpenAPI_Server *src) {
  cdd_c_error_t rc = copy_server_object_inner(dst, src);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, server_fields_free(dst));
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Internal helper to deep-copy link fields without partial output
 * cleanup.
 *
 * @param[out] dst Destination OpenAPI_Link structure.
 * @param[in] src Source OpenAPI_Link structure.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t copy_link_fields_inner(struct OpenAPI_Link *dst,
                                            const struct OpenAPI_Link *src) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (!dst || !src)
    return CDD_C_SUCCESS;
  if (src->summary) {
    rc = c_cdd_strdup(src->summary, &dst->summary);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->description) {
    rc = c_cdd_strdup(src->description, &dst->description);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->extensions_json) {
    rc = c_cdd_strdup(src->extensions_json, &dst->extensions_json);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->operation_ref) {
    rc = c_cdd_strdup(src->operation_ref, &dst->operation_ref);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->operation_id) {
    rc = c_cdd_strdup(src->operation_id, &dst->operation_id);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->n_parameters > 0 && src->parameters) {
    dst->parameters = (struct OpenAPI_LinkParam *)C_CDD_CALLOC(
        src->n_parameters, sizeof(struct OpenAPI_LinkParam));
    if (!dst->parameters)
      return CDD_C_ERROR_MEMORY;
    dst->n_parameters = src->n_parameters;
    for (i = 0; i < src->n_parameters; ++i) {
      if (src->parameters[i].name) {
        rc = c_cdd_strdup(src->parameters[i].name, &dst->parameters[i].name);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = copy_any_value(&dst->parameters[i].value, &src->parameters[i].value);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  if (src->request_body_set) {
    dst->request_body_set = 1;
    rc = copy_any_value(&dst->request_body, &src->request_body);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->server_set && src->server) {
    dst->server =
        (struct OpenAPI_Server *)C_CDD_CALLOC(1, sizeof(struct OpenAPI_Server));
    if (!dst->server)
      return CDD_C_ERROR_MEMORY;
    dst->server_set = 1;
    rc = copy_server_object(dst->server, src->server);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return rc;
}

/**
 * @brief Creates a deep copy of link fields.
 *
 * @param[out] dst Destination OpenAPI_Link structure.
 * @param[in] src Source OpenAPI_Link structure.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t copy_link_fields(struct OpenAPI_Link *dst,
                               const struct OpenAPI_Link *src) {
  cdd_c_error_t rc = copy_link_fields_inner(dst, src);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, free_link(dst));
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Creates a deep copy of security requirement sets.
 *
 * @param[out] dst Output array of OpenAPI_SecurityRequirementSet structures.
 * @param[out] dst_count Output count of security requirement sets.
 * @param[in] src Source array of OpenAPI_SecurityRequirementSet structures.
 * @param[in] src_count Number of elements in src.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t copy_security_requirement_sets(
    struct OpenAPI_SecurityRequirementSet **dst, size_t *dst_count,
    const struct OpenAPI_SecurityRequirementSet *src, size_t src_count) {
  size_t i, j, k;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (!dst || !dst_count)
    return CDD_C_SUCCESS;
  *dst = NULL;
  *dst_count = 0;
  if (!src || src_count == 0)
    return CDD_C_SUCCESS;
  *dst = (struct OpenAPI_SecurityRequirementSet *)C_CDD_CALLOC(
      src_count, sizeof(struct OpenAPI_SecurityRequirementSet));
  if (!*dst)
    return CDD_C_ERROR_MEMORY;
  *dst_count = src_count;
  for (i = 0; i < src_count; ++i) {
    struct OpenAPI_SecurityRequirementSet *dst_set = &(*dst)[i];
    const struct OpenAPI_SecurityRequirementSet *src_set = &src[i];
    if (src_set->extensions_json) {
      rc = c_cdd_strdup(src_set->extensions_json, &dst_set->extensions_json);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (src_set->n_requirements > 0 && src_set->requirements) {
      dst_set->requirements =
          (struct OpenAPI_SecurityRequirement *)C_CDD_CALLOC(
              src_set->n_requirements,
              sizeof(struct OpenAPI_SecurityRequirement));
      if (!dst_set->requirements) {
        rc = CDD_C_ERROR_MEMORY;
        goto cleanup;
      }
      dst_set->n_requirements = src_set->n_requirements;
      for (j = 0; j < src_set->n_requirements; ++j) {
        struct OpenAPI_SecurityRequirement *dst_req = &dst_set->requirements[j];
        const struct OpenAPI_SecurityRequirement *src_req =
            &src_set->requirements[j];
        if (src_req->scheme) {
          rc = c_cdd_strdup(src_req->scheme, &dst_req->scheme);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
        if (src_req->n_scopes > 0 && src_req->scopes) {
          dst_req->scopes =
              (char **)C_CDD_CALLOC(src_req->n_scopes, sizeof(char *));
          if (!dst_req->scopes) {
            rc = CDD_C_ERROR_MEMORY;
            goto cleanup;
          }
          dst_req->n_scopes = src_req->n_scopes;
          for (k = 0; k < src_req->n_scopes; ++k) {
            if (src_req->scopes[k]) {
              rc = c_cdd_strdup(src_req->scopes[k], &dst_req->scopes[k]);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;

cleanup: {
  size_t m;
  cdd_c_error_t clean_rc = CDD_C_SUCCESS;
  for (m = 0; m < src_count; ++m) {
    clean_rc =
        CDD_C_FIRST_ERR(clean_rc, free_security_requirement_set(&(*dst)[m]));
  }
  C_CDD_FREE(*dst);
  *dst = NULL;
  *dst_count = 0;
  return cdd_c_keep_err(rc, clean_rc);
}
}

/**
 * @brief Internal helper to deep-copy callback fields without partial output
 * cleanup.
 *
 * @param[out] dst Destination OpenAPI_Callback structure.
 * @param[in] src Source OpenAPI_Callback structure.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t
copy_callback_fields_inner(struct OpenAPI_Callback *dst,
                           const struct OpenAPI_Callback *src) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (!dst || !src)
    return CDD_C_SUCCESS;
  if (!dst->name && src->name) {
    rc = c_cdd_strdup(src->name, &dst->name);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (!dst->ref && src->ref) {
    rc = c_cdd_strdup(src->ref, &dst->ref);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (!dst->summary && src->summary) {
    rc = c_cdd_strdup(src->summary, &dst->summary);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (!dst->description && src->description) {
    rc = c_cdd_strdup(src->description, &dst->description);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (!dst->extensions_json && src->extensions_json) {
    rc = c_cdd_strdup(src->extensions_json, &dst->extensions_json);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->n_paths > 0 && src->paths && !dst->paths) {
    dst->paths = (struct OpenAPI_Path *)C_CDD_CALLOC(
        src->n_paths, sizeof(struct OpenAPI_Path));
    if (!dst->paths)
      return CDD_C_ERROR_MEMORY;
    dst->n_paths = src->n_paths;
    for (i = 0; i < src->n_paths; ++i) {
      rc = copy_path_fields(&dst->paths[i], &src->paths[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return rc;
}

/**
 * @brief Creates a deep copy of callback fields.
 *
 * @param[out] dst Destination OpenAPI_Callback structure.
 * @param[in] src Source OpenAPI_Callback structure.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t copy_callback_fields(struct OpenAPI_Callback *dst,
                                   const struct OpenAPI_Callback *src) {
  cdd_c_error_t rc = copy_callback_fields_inner(dst, src);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, free_callback(dst));
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Internal helper to deep-copy operation fields without partial output
 * cleanup.
 *
 * @param[out] dst Destination OpenAPI_Operation structure.
 * @param[in] src Source OpenAPI_Operation structure.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t
copy_operation_fields_inner(struct OpenAPI_Operation *dst,
                            const struct OpenAPI_Operation *src) {
  size_t i;
  cdd_c_error_t rc;
  if (!dst || !src)
    return CDD_C_SUCCESS;
  dst->verb = src->verb;
  dst->is_additional = src->is_additional;
  dst->deprecated = src->deprecated;
  dst->security_set = src->security_set;
  if (src->method) {
    rc = c_cdd_strdup(src->method, &dst->method);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->operation_id) {
    rc = c_cdd_strdup(src->operation_id, &dst->operation_id);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->summary) {
    rc = c_cdd_strdup(src->summary, &dst->summary);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->description) {
    rc = c_cdd_strdup(src->description, &dst->description);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->extensions_json) {
    rc = c_cdd_strdup(src->extensions_json, &dst->extensions_json);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->n_security > 0 && src->security) {
    rc = copy_security_requirement_sets(&dst->security, &dst->n_security,
                                        src->security, src->n_security);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->n_parameters > 0 && src->parameters) {
    dst->parameters = (struct OpenAPI_Parameter *)C_CDD_CALLOC(
        src->n_parameters, sizeof(struct OpenAPI_Parameter));
    if (!dst->parameters)
      return CDD_C_ERROR_MEMORY;
    dst->n_parameters = src->n_parameters;
    for (i = 0; i < src->n_parameters; ++i) {
      rc = copy_parameter_fields(&dst->parameters[i], &src->parameters[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  if (src->n_tags > 0 && src->tags) {
    dst->tags = (char **)C_CDD_CALLOC(src->n_tags, sizeof(char *));
    if (!dst->tags)
      return CDD_C_ERROR_MEMORY;
    dst->n_tags = src->n_tags;
    for (i = 0; i < src->n_tags; ++i) {
      if (src->tags[i]) {
        rc = c_cdd_strdup(src->tags[i], &dst->tags[i]);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  rc = copy_schema_ref(&dst->req_body, &src->req_body);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (src->n_req_body_media_types > 0 && src->req_body_media_types) {
    rc = copy_media_type_array(
        &dst->req_body_media_types, &dst->n_req_body_media_types,
        src->req_body_media_types, src->n_req_body_media_types);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  dst->req_body_required = src->req_body_required;
  dst->req_body_required_set = src->req_body_required_set;
  if (src->req_body_description) {
    rc = c_cdd_strdup(src->req_body_description, &dst->req_body_description);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->req_body_extensions_json) {
    rc = c_cdd_strdup(src->req_body_extensions_json,
                      &dst->req_body_extensions_json);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->req_body_ref) {
    rc = c_cdd_strdup(src->req_body_ref, &dst->req_body_ref);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->external_docs.description) {
    rc = c_cdd_strdup(src->external_docs.description,
                      &dst->external_docs.description);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->external_docs.url) {
    rc = c_cdd_strdup(src->external_docs.url, &dst->external_docs.url);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->external_docs.extensions_json) {
    rc = c_cdd_strdup(src->external_docs.extensions_json,
                      &dst->external_docs.extensions_json);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->n_servers > 0 && src->servers) {
    dst->servers = (struct OpenAPI_Server *)C_CDD_CALLOC(
        src->n_servers, sizeof(struct OpenAPI_Server));
    if (!dst->servers)
      return CDD_C_ERROR_MEMORY;
    dst->n_servers = src->n_servers;
    for (i = 0; i < src->n_servers; ++i) {
      rc = copy_server_object(&dst->servers[i], &src->servers[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  if (src->n_responses > 0 && src->responses) {
    dst->responses = (struct OpenAPI_Response *)C_CDD_CALLOC(
        src->n_responses, sizeof(struct OpenAPI_Response));
    if (!dst->responses)
      return CDD_C_ERROR_MEMORY;
    dst->n_responses = src->n_responses;
    for (i = 0; i < src->n_responses; ++i) {
      rc = copy_response_fields(&dst->responses[i], &src->responses[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  if (src->n_callbacks > 0 && src->callbacks) {
    dst->callbacks = (struct OpenAPI_Callback *)C_CDD_CALLOC(
        src->n_callbacks, sizeof(struct OpenAPI_Callback));
    if (!dst->callbacks)
      return CDD_C_ERROR_MEMORY;
    dst->n_callbacks = src->n_callbacks;
    for (i = 0; i < src->n_callbacks; ++i) {
      rc = copy_callback_fields(&dst->callbacks[i], &src->callbacks[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Creates a deep copy of operation fields.
 *
 * @param[out] dst Destination OpenAPI_Operation structure.
 * @param[in] src Source OpenAPI_Operation structure.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t copy_operation_fields(struct OpenAPI_Operation *dst,
                                    const struct OpenAPI_Operation *src) {
  cdd_c_error_t rc = copy_operation_fields_inner(dst, src);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, free_operation(dst));
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Internal helper to deep-copy path fields without partial output
 * cleanup.
 *
 * @param[out] dst Destination OpenAPI_Path structure.
 * @param[in] src Source OpenAPI_Path structure.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t copy_path_fields_inner(struct OpenAPI_Path *dst,
                                            const struct OpenAPI_Path *src) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (!dst || !src)
    return CDD_C_SUCCESS;
  if (!dst->route && src->route) {
    rc = c_cdd_strdup(src->route, &dst->route);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (!dst->ref && src->ref) {
    rc = c_cdd_strdup(src->ref, &dst->ref);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (!dst->summary && src->summary) {
    rc = c_cdd_strdup(src->summary, &dst->summary);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (!dst->description && src->description) {
    rc = c_cdd_strdup(src->description, &dst->description);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (!dst->extensions_json && src->extensions_json) {
    rc = c_cdd_strdup(src->extensions_json, &dst->extensions_json);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->n_parameters > 0 && src->parameters && !dst->parameters) {
    dst->parameters = (struct OpenAPI_Parameter *)C_CDD_CALLOC(
        src->n_parameters, sizeof(struct OpenAPI_Parameter));
    if (!dst->parameters)
      return CDD_C_ERROR_MEMORY;
    dst->n_parameters = src->n_parameters;
    for (i = 0; i < src->n_parameters; ++i) {
      rc = copy_parameter_fields(&dst->parameters[i], &src->parameters[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  if (src->n_servers > 0 && src->servers && !dst->servers) {
    dst->servers = (struct OpenAPI_Server *)C_CDD_CALLOC(
        src->n_servers, sizeof(struct OpenAPI_Server));
    if (!dst->servers)
      return CDD_C_ERROR_MEMORY;
    dst->n_servers = src->n_servers;
    for (i = 0; i < src->n_servers; ++i) {
      rc = copy_server_object(&dst->servers[i], &src->servers[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  if (src->n_operations > 0 && src->operations && !dst->operations) {
    dst->operations = (struct OpenAPI_Operation *)C_CDD_CALLOC(
        src->n_operations, sizeof(struct OpenAPI_Operation));
    if (!dst->operations)
      return CDD_C_ERROR_MEMORY;
    dst->n_operations = src->n_operations;
    for (i = 0; i < src->n_operations; ++i) {
      rc = copy_operation_fields(&dst->operations[i], &src->operations[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  if (src->n_additional_operations > 0 && src->additional_operations &&
      !dst->additional_operations) {
    dst->additional_operations = (struct OpenAPI_Operation *)C_CDD_CALLOC(
        src->n_additional_operations, sizeof(struct OpenAPI_Operation));
    if (!dst->additional_operations)
      return CDD_C_ERROR_MEMORY;
    dst->n_additional_operations = src->n_additional_operations;
    for (i = 0; i < src->n_additional_operations; ++i) {
      rc = copy_operation_fields(&dst->additional_operations[i],
                                 &src->additional_operations[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return rc;
}

/**
 * @brief Creates a deep copy of path fields.
 *
 * @param[out] dst Destination OpenAPI_Path structure.
 * @param[in] src Source OpenAPI_Path structure.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t copy_path_fields(struct OpenAPI_Path *dst,
                               const struct OpenAPI_Path *src) {
  cdd_c_error_t rc = copy_path_fields_inner(dst, src);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, free_path_item(dst));
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Internal helper to deep-copy request body fields without partial
 * output cleanup.
 *
 * @param[out] dst Destination OpenAPI_RequestBody structure.
 * @param[in] src Source OpenAPI_RequestBody structure.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t
copy_request_body_fields_inner(struct OpenAPI_RequestBody *dst,
                               const struct OpenAPI_RequestBody *src) {
  cdd_c_error_t rc;
  if (!dst || !src)
    return CDD_C_SUCCESS;
  if (src->ref && !dst->ref) {
    rc = c_cdd_strdup(src->ref, &dst->ref);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->description) {
    if (dst->description) {
      C_CDD_FREE(dst->description);
      dst->description = NULL;
    }
    rc = c_cdd_strdup(src->description, &dst->description);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->content_ref) {
    rc = c_cdd_strdup(src->content_ref, &dst->content_ref);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->extensions_json) {
    rc = c_cdd_strdup(src->extensions_json, &dst->extensions_json);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->content_media_types && src->n_content_media_types > 0) {
    rc = copy_media_type_array(
        &dst->content_media_types, &dst->n_content_media_types,
        src->content_media_types, src->n_content_media_types);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  if (src->example_set) {
    rc = copy_any_value(&dst->example, &src->example);
    if (rc != CDD_C_SUCCESS)
      return rc;
    dst->example_set = 1;
  }
  if (src->examples && src->n_examples > 0) {
    size_t i;
    dst->examples = (struct OpenAPI_Example *)C_CDD_CALLOC(
        src->n_examples, sizeof(struct OpenAPI_Example));
    if (!dst->examples)
      return CDD_C_ERROR_MEMORY;
    dst->n_examples = src->n_examples;
    for (i = 0; i < src->n_examples; ++i) {
      rc = copy_example_fields(&dst->examples[i], &src->examples[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  dst->required = src->required;
  dst->required_set = src->required_set;
  rc = copy_schema_ref(&dst->schema, &src->schema);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return CDD_C_SUCCESS;
}

/**
 * @brief Creates a deep copy of request body fields.
 *
 * @param[out] dst Destination OpenAPI_RequestBody structure.
 * @param[in] src Source OpenAPI_RequestBody structure.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t copy_request_body_fields(struct OpenAPI_RequestBody *dst,
                                       const struct OpenAPI_RequestBody *src) {
  cdd_c_error_t rc = copy_request_body_fields_inner(dst, src);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, free_request_body(dst));
  }
  return CDD_C_SUCCESS;
}
