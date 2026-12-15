/**
 * @file openapi_paths.c
 * @brief Path item and operation parsing and routing.
 * @author Samuel Marks
 */

/* clang-format off */
#include "openapi/parse/openapi_internal.h"
#include "c_cdd/memory.h"
/* clang-format on */

/**
 * @brief Frees an `OpenAPI_Path` item via a `*_free` wrapper.
 *
 * @param[in,out] p Path item to release.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t oa_path_item_free(struct OpenAPI_Path *p) {
  return free_path_item(p);
}

/**
 * @brief Frees an allocated string list via a `*_free` wrapper.
 *
 * @param[in,out] names String array to release.
 * @param[in] count Number of strings.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t oa_name_list_free(char **names, size_t count) {
  return free_name_list(names, count);
}

/**
 * @brief Frees an `OpenAPI_RequestBody` item via a `*_free` wrapper.
 *
 * @param[in,out] rb Request body structure to release.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t oa_request_body_free(struct OpenAPI_RequestBody *rb) {
  return free_request_body(rb);
}

/**
 * @brief Frees an `OpenAPI_Operation` item via a `*_free` wrapper.
 *
 * @param[in,out] op Operation structure to release.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t oa_operation_free(struct OpenAPI_Operation *op) {
  return free_operation(op);
}

/**
 * @brief Internal helper to parse a Paths map JSON object.
 *
 * @param[in] paths_obj The source paths map JSON object.
 * @param[out] out_paths Output array of OpenAPI_Path structures.
 * @param[out] out_count Output count of paths.
 * @param[in,out] spec The parent OpenAPI specification.
 * @param[in] require_leading_slash Non-zero if routes must begin with '/'.
 * @param[in] resolve_refs Non-zero to resolve component references.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t parse_paths_object_inner(const JSON_Object *paths_obj,
                                              struct OpenAPI_Path **out_paths,
                                              size_t *out_count,
                                              struct OpenAPI_Spec *spec,
                                              int require_leading_slash,
                                              int resolve_refs) {
  size_t i, n_paths;
  size_t raw_count = 0;
  size_t out_idx;
  cdd_c_error_t rc;

  if (!paths_obj || !out_paths || !out_count)
    return CDD_C_SUCCESS;

  rc = cdd_json_object_get_count(paths_obj, &raw_count);
  if (rc != CDD_C_SUCCESS)
    return rc;
  n_paths = 0;
  for (i = 0; i < raw_count; ++i) {
    const char *name = NULL;
    rc = cdd_json_object_get_name(paths_obj, i, &name);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (strncmp(name, "x-", 2) == 0)
      continue;
    n_paths++;
  }
  if (n_paths == 0) {
    *out_paths = NULL;
    *out_count = 0;
    return CDD_C_SUCCESS;
  }

  *out_paths =
      (struct OpenAPI_Path *)C_CDD_CALLOC(n_paths, sizeof(struct OpenAPI_Path));
  if (!*out_paths)
    return CDD_C_ERROR_MEMORY;
  *out_count = n_paths;

  out_idx = 0;
  for (i = 0; i < raw_count; ++i) {
    const char *route = NULL;
    JSON_Value *p_val = NULL;
    JSON_Object *p_obj = NULL;
    struct OpenAPI_Path *curr_path;
    size_t n_ops_in_obj = 0;
    size_t k, valid_ops = 0;

    rc = cdd_json_object_get_name(paths_obj, i, &route);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_json_object_get_value_at(paths_obj, i, &p_val);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = oa_json_val_opt_object(p_val, &p_obj);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (p_obj) {
      rc = cdd_json_object_get_count(p_obj, &n_ops_in_obj);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }

    if (strncmp(route, "x-", 2) == 0)
      continue;
    curr_path = &(*out_paths)[out_idx++];

    if (require_leading_slash && route[0] != '/')
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = c_cdd_strdup(route, &curr_path->route);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (p_obj) {
      const char *path_ref = NULL;
      const char *path_summary = NULL;
      const char *path_description = NULL;
      JSON_Array *path_params = NULL;

      rc = oa_json_opt_string(p_obj, "$ref", &path_ref);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = oa_json_opt_string(p_obj, "summary", &path_summary);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = oa_json_opt_string(p_obj, "description", &path_description);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = oa_json_opt_array(p_obj, "parameters", &path_params);
      if (rc != CDD_C_SUCCESS)
        return rc;

      if (path_ref) {
        rc = c_cdd_strdup(path_ref, &curr_path->ref);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (resolve_refs && spec) {
          struct OpenAPI_Path *comp = NULL;
          rc = find_component_path_item(spec, path_ref, &comp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (comp) {
            rc = copy_path_fields(curr_path, comp);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        if (path_summary) {
          if (curr_path->summary) {
            C_CDD_FREE(curr_path->summary);
            curr_path->summary = NULL;
          }
          rc = c_cdd_strdup(path_summary, &curr_path->summary);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (path_description) {
          if (curr_path->description) {
            C_CDD_FREE(curr_path->description);
            curr_path->description = NULL;
          }
          rc = c_cdd_strdup(path_description, &curr_path->description);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        /* Path Item refs do not process sibling fields */
        continue;
      }
      if (path_summary) {
        rc = c_cdd_strdup(path_summary, &curr_path->summary);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (path_description) {
        rc = c_cdd_strdup(path_description, &curr_path->description);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = collect_extensions(p_obj, &curr_path->extensions_json);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = parse_parameters_array(path_params, &curr_path->parameters,
                                  &curr_path->n_parameters, spec);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = parse_servers_array(p_obj, "servers", &curr_path->servers,
                               &curr_path->n_servers);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = parse_additional_operations(p_obj, curr_path, spec);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }

    if (n_ops_in_obj > 0) {
      curr_path->operations = (struct OpenAPI_Operation *)C_CDD_CALLOC(
          n_ops_in_obj, sizeof(struct OpenAPI_Operation));

      curr_path->n_operations = n_ops_in_obj;
      if (!curr_path->operations)
        return CDD_C_ERROR_MEMORY;

      for (k = 0; k < n_ops_in_obj; ++k) {
        const char *verb = NULL;
        JSON_Value *op_val = NULL;
        JSON_Object *op_obj = NULL;
        rc = cdd_json_object_get_name(p_obj, k, &verb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = cdd_json_object_get_value_at(p_obj, k, &op_val);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = oa_json_val_opt_object(op_val, &op_obj);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (strcmp(verb, "parameters") == 0 || strcmp(verb, "servers") == 0 ||
            strcmp(verb, "summary") == 0 || strcmp(verb, "description") == 0 ||
            strcmp(verb, "additionalOperations") == 0 ||
            strncmp(verb, "x-", 2) == 0) {
          continue;
        }
        rc = parse_operation(verb, op_obj, &curr_path->operations[valid_ops],
                             spec, 0, curr_path->route);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (curr_path->operations[valid_ops].verb != OA_VERB_UNKNOWN) {
          valid_ops++;
        }
      }
      curr_path->n_operations = valid_ops;
    }
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Parses paths object from the given input.
 *
 * @param[in] paths_obj The source paths map JSON object.
 * @param[out] out_paths Output array of OpenAPI_Path structures.
 * @param[out] out_count Output count of paths.
 * @param[in,out] spec The parent OpenAPI specification.
 * @param[in] require_leading_slash Non-zero if routes must begin with '/'.
 * @param[in] resolve_refs Non-zero to resolve component references.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t parse_paths_object(const JSON_Object *paths_obj,
                                 struct OpenAPI_Path **out_paths,
                                 size_t *out_count, struct OpenAPI_Spec *spec,
                                 int require_leading_slash, int resolve_refs) {
  cdd_c_error_t rc =
      parse_paths_object_inner(paths_obj, out_paths, out_count, spec,
                               require_leading_slash, resolve_refs);
  if (rc != CDD_C_SUCCESS && *out_paths) {
    size_t i;
    cdd_c_error_t clean_rc = CDD_C_SUCCESS;
    for (i = 0; i < *out_count; ++i) {
      clean_rc = CDD_C_FIRST_ERR(clean_rc, oa_path_item_free(&(*out_paths)[i]));
    }
    C_CDD_FREE(*out_paths);
    *out_paths = NULL;
    *out_count = 0;
    return cdd_c_keep_err(rc, clean_rc);
  }
  return rc;
}

/**
 * @brief Checks if `name` is present in a string array `names`.
 *
 * @param[in] name Target string to find.
 * @param[in] names Array of strings.
 * @param[in] count Number of strings.
 * @param[out] out_in_list Set to 1 if present, 0 otherwise.
 * @return CDD_C_SUCCESS on success, or error code on invalid argument.
 */
cdd_c_error_t name_in_list(const char *name, char **names, size_t count,
                           int *out_in_list) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!out_in_list)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *out_in_list = 0;
  if (!name || !names)
    return CDD_C_SUCCESS;
  for (i = 0; i < count; ++i) {
    if (names[i] && strcmp(names[i], name) == 0) {
      *out_in_list = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Extracts `{param}` template parameter names from a route path.
 *
 * @param[in] route Route path template string.
 * @param[out] out_names Output array of allocated parameter names.
 * @param[out] out_count Output number of extracted names.
 * @return CDD_C_SUCCESS on success, or error code on malformed template/OOM.
 */
cdd_c_error_t collect_path_template_names(const char *route, char ***out_names,
                                          size_t *out_count) {
  size_t i;
  size_t cap = 0;
  size_t count = 0;
  char **names = NULL;
  cdd_c_error_t rc;

  if (!out_names || !out_count)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  *out_names = NULL;
  *out_count = 0;

  if (!route)
    return CDD_C_SUCCESS;

  for (i = 0; route[i]; ++i) {
    if (route[i] == '{') {
      size_t start = i + 1;
      size_t end = start;
      while (route[end] && route[end] != '}')
        ++end;
      if (!route[end]) {
        return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                              oa_name_list_free(names, count));
      }
      if (end == start) {
        return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                              oa_name_list_free(names, count));
      }
      {
        size_t len = end - start;
        int in_list = 0;
        char *name = (char *)C_CDD_MALLOC(len + 1);
        if (!name) {
          return cdd_c_keep_err(CDD_C_ERROR_MEMORY,
                                oa_name_list_free(names, count));
        }
        memcpy(name, route + start, len);
        name[len] = '\0';
        rc = name_in_list(name, names, count, &in_list);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(name);
          return cdd_c_keep_err(rc, oa_name_list_free(names, count));
        }
        if (in_list) {
          C_CDD_FREE(name);
          return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                                oa_name_list_free(names, count));
        }
        if (count == cap) {
          size_t new_cap = cap ? cap * 2 : 4;
          char **tmp = (char **)C_CDD_REALLOC(names, new_cap * sizeof(char *));
          if (!tmp) {
            C_CDD_FREE(name);
            return cdd_c_keep_err(CDD_C_ERROR_MEMORY,
                                  oa_name_list_free(names, count));
          }
          names = tmp;
          cap = new_cap;
        }
        names[count++] = name;
      }
      i = end;
    } else if (route[i] == '}') {
      return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                            oa_name_list_free(names, count));
    }
  }

  *out_names = names;
  *out_count = count;
  return CDD_C_SUCCESS;
}

/**
 * @brief Finds a path parameter (`in: path`) by name in a parameter array.
 *
 * @param[in] params Array of parameters.
 * @param[in] n Number of parameters.
 * @param[in] name Path parameter name to look for.
 * @param[out] _out_val Matching parameter pointer, or NULL if not found.
 * @return CDD_C_SUCCESS on success.
 */
cdd_c_error_t find_path_param(const struct OpenAPI_Parameter *params, size_t n,
                              const char *name,
                              const struct OpenAPI_Parameter **_out_val) {
  size_t i;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!params || !name) {
    *_out_val = NULL;
    return CDD_C_SUCCESS;
  }
  for (i = 0; i < n; ++i) {
    if (params[i].in != OA_PARAM_IN_PATH)
      continue;
    if (!params[i].name)
      continue;
    if (strcmp(params[i].name, name) == 0) {
      *_out_val = &params[i];
      return CDD_C_SUCCESS;
    }
  }
  *_out_val = NULL;
  return CDD_C_SUCCESS;
}

/**
 * @brief Validates that all `in: path` parameters in `params` are required and
 * appear in `template_names`.
 *
 * @param[in] params Array of parameters.
 * @param[in] n_params Number of parameters.
 * @param[in] template_names Extracted template parameter names.
 * @param[in] n_template_names Number of template parameter names.
 * @return CDD_C_SUCCESS if valid, or CDD_C_ERROR_INVALID_ARGUMENT.
 */
cdd_c_error_t validate_path_params_list(const struct OpenAPI_Parameter *params,
                                        size_t n_params, char **template_names,
                                        size_t n_template_names) {
  size_t i;
  cdd_c_error_t rc;
  if (!params)
    return CDD_C_SUCCESS;
  for (i = 0; i < n_params; ++i) {
    const struct OpenAPI_Parameter *p = &params[i];
    int in_list = 0;
    if (p->in != OA_PARAM_IN_PATH)
      continue;
    if (!p->name)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = name_in_list(p->name, template_names, n_template_names, &in_list);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!in_list)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    if (!p->required)
      return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Validates path template parameter coverage for a single operation.
 *
 * @param[in] path Parent path item.
 * @param[in] op Operation to validate.
 * @param[in] template_names Extracted template parameter names.
 * @param[in] n_template_names Number of template parameter names.
 * @return CDD_C_SUCCESS if valid, or CDD_C_ERROR_INVALID_ARGUMENT.
 */
cdd_c_error_t validate_path_template_for_operation(
    const struct OpenAPI_Path *path, const struct OpenAPI_Operation *op,
    char **template_names, size_t n_template_names) {
  size_t i;
  cdd_c_error_t rc;
  if (!path || !template_names || n_template_names == 0)
    return CDD_C_SUCCESS;

  rc = validate_path_params_list(op ? op->parameters : NULL,
                                 op ? op->n_parameters : 0, template_names,
                                 n_template_names);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i < n_template_names; ++i) {
    const struct OpenAPI_Parameter *p = NULL;
    if (op) {
      rc = find_path_param(op->parameters, op->n_parameters, template_names[i],
                           &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (!p) {
      rc = find_path_param(path->parameters, path->n_parameters,
                           template_names[i], &p);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (!p)
      return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Validates path template syntax and parameter definitions across
 * `paths`.
 *
 * @param[in] paths Array of path items.
 * @param[in] n_paths Number of path items.
 * @return CDD_C_SUCCESS if valid, or error code on invalid template/missing
 * param.
 */
cdd_c_error_t validate_path_templates(const struct OpenAPI_Path *paths,
                                      size_t n_paths) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  for (i = 0; i < n_paths; ++i) {
    const struct OpenAPI_Path *path = &paths[i];
    char **template_names = NULL;
    size_t n_template_names = 0;
    size_t op_idx;
    int has_ops;

    if (!path->route)
      continue;
    if (path->route[0] != '/')
      continue;
    if (path->ref)
      continue;

    rc = collect_path_template_names(path->route, &template_names,
                                     &n_template_names);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, rc_free);
    }

    rc = validate_path_params_list(path->parameters, path->n_parameters,
                                   template_names, n_template_names);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(rc_free, oa_name_list_free(template_names,
                                                        n_template_names)));
    }

    has_ops = (path->n_operations + path->n_additional_operations) > 0;
    if (!has_ops) {
      rc_free = CDD_C_FIRST_ERR(
          rc_free, oa_name_list_free(template_names, n_template_names));
      continue;
    }

    for (op_idx = 0; op_idx < path->n_operations; ++op_idx) {
      rc = validate_path_template_for_operation(
          path, &path->operations[op_idx], template_names, n_template_names);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            rc, cdd_c_keep_err(rc_free, oa_name_list_free(template_names,
                                                          n_template_names)));
      }
    }

    for (op_idx = 0; op_idx < path->n_additional_operations; ++op_idx) {
      rc = validate_path_template_for_operation(
          path, &path->additional_operations[op_idx], template_names,
          n_template_names);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            rc, cdd_c_keep_err(rc_free, oa_name_list_free(template_names,
                                                          n_template_names)));
      }
    }

    rc_free = CDD_C_FIRST_ERR(
        rc_free, oa_name_list_free(template_names, n_template_names));
  }

  return rc_free;
}

/**
 * @brief Normalizes a path template by replacing `{...}` segments with `{}` for
 * collision detection.
 *
 * @param[in] route Route path string.
 * @param[out] _out_val Newly allocated normalized signature string.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
cdd_c_error_t normalize_path_template_route(const char *route,
                                            char **_out_val) {
  size_t i = 0;
  size_t len = 0;
  char *out;
  size_t pos = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!_out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (!route) {
    *_out_val = NULL;
    return CDD_C_SUCCESS;
  }
  while (route[i]) {
    if (route[i] == '{') {
      size_t j = i + 1;
      while (route[j] && route[j] != '}')
        ++j;
      if (!route[j]) {
        *_out_val = NULL;
        return CDD_C_SUCCESS;
      }
      len += 2;
      i = j + 1;
    } else {
      ++len;
      ++i;
    }
  }
  out = (char *)C_CDD_CALLOC(len + 1, sizeof(char));
  if (!out) {
    *_out_val = NULL;
    return CDD_C_SUCCESS;
  }
  i = 0;
  while (route[i]) {
    if (route[i] == '{') {
      size_t j = i + 1;
      while (route[j] != '}')
        ++j;
      out[pos++] = '{';
      out[pos++] = '}';
      i = j + 1;
    } else {
      out[pos++] = route[i++];
    }
  }
  out[pos] = '\0';
  *_out_val = out;
  return CDD_C_SUCCESS;
}

/**
 * @brief Validates that no path template collisions exist across `paths`.
 *
 * @param[in] paths Array of path items.
 * @param[in] n_paths Number of path items.
 * @return CDD_C_SUCCESS if valid, or error code on collision/OOM.
 */
cdd_c_error_t
validate_path_template_collisions(const struct OpenAPI_Path *paths,
                                  size_t n_paths) {
  size_t i;
  cdd_c_error_t rc;
  if (!paths)
    return CDD_C_SUCCESS;
  for (i = 0; i < n_paths; ++i) {
    const char *route_i = paths[i].route;
    char *norm_i = NULL;
    size_t j;
    if (!route_i || route_i[0] != '/' || !strchr(route_i, '{'))
      continue;
    rc = normalize_path_template_route(route_i, &norm_i);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!norm_i)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    for (j = i + 1; j < n_paths; ++j) {
      const char *route_j = paths[j].route;
      char *norm_j = NULL;
      if (!route_j || route_j[0] != '/' || !strchr(route_j, '{'))
        continue;
      rc = normalize_path_template_route(route_j, &norm_j);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(norm_i);
        return rc;
      }
      if (!norm_j) {
        C_CDD_FREE(norm_i);
        return CDD_C_ERROR_INVALID_ARGUMENT;
      }
      if (strcmp(norm_i, norm_j) == 0 && strcmp(route_i, route_j) != 0) {
        C_CDD_FREE(norm_j);
        C_CDD_FREE(norm_i);
        return CDD_C_ERROR_INVALID_ARGUMENT;
      }
      C_CDD_FREE(norm_j);
    }
    C_CDD_FREE(norm_i);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Internal helper to parse an OpenAPI Operation object.
 *
 * @param[in] verb_str The HTTP method string.
 * @param[in] op_obj The source operation JSON object.
 * @param[out] out_op Output OpenAPI_Operation structure.
 * @param[in,out] spec The parent OpenAPI specification.
 * @param[in] is_additional Non-zero if parsed from additionalOperations.
 * @param[in] route_hint Route path string used for fallback naming.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t parse_operation_inner(const char *verb_str,
                                           const JSON_Object *op_obj,
                                           struct OpenAPI_Operation *out_op,
                                           struct OpenAPI_Spec *spec,
                                           int is_additional,
                                           const char *route_hint) {
  const char *op_id = NULL;
  JSON_Array *params = NULL;
  JSON_Array *tags = NULL;
  JSON_Object *req_body = NULL, *responses = NULL;
  const char *summary = NULL;
  const char *description = NULL;
  JSON_Object *ext_docs = NULL;
  int deprecated_present = 0;
  int deprecated_val = 0;
  cdd_c_error_t rc;
  cdd_c_error_t rc_rb_free = CDD_C_SUCCESS;

  if (!verb_str || !op_obj || !out_op)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (route_hint && *route_hint) {
    /* Optional route hint */
  }

  rc = parse_verb(verb_str, &out_op->verb);
  if (rc != CDD_C_SUCCESS)
    return rc;
  out_op->is_additional = is_additional;
  if (out_op->verb == OA_VERB_UNKNOWN && !is_additional)
    return CDD_C_SUCCESS;
  rc = c_cdd_strdup(verb_str, &out_op->method);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = oa_json_opt_string(op_obj, "operationId", &op_id);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (op_id) {
    rc = c_cdd_strdup(op_id, &out_op->operation_id);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  rc = oa_json_opt_string(op_obj, "summary", &summary);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (summary) {
    rc = c_cdd_strdup(summary, &out_op->summary);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  rc = oa_json_opt_string(op_obj, "description", &description);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (description) {
    rc = c_cdd_strdup(description, &out_op->description);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  rc = oa_json_opt_object(op_obj, "externalDocs", &ext_docs);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (ext_docs) {
    rc = parse_external_docs(ext_docs, &out_op->external_docs);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  rc = oa_json_opt_bool(op_obj, "deprecated", &deprecated_present,
                        &deprecated_val);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (deprecated_present)
    out_op->deprecated = deprecated_val;
  rc = parse_security_field(op_obj, "security", &out_op->security,
                            &out_op->n_security, &out_op->security_set);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = collect_extensions(op_obj, &out_op->extensions_json);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* 1. Parameters */
  rc = oa_json_opt_array(op_obj, "parameters", &params);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = parse_parameters_array(params, &out_op->parameters,
                              &out_op->n_parameters, spec);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* 2. Request Body */
  rc = oa_json_opt_object(op_obj, "requestBody", &req_body);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (req_body) {
    struct OpenAPI_RequestBody rb;
    memset(&rb, 0, sizeof(rb));
    rc =
        parse_request_body_object(req_body, &rb, spec, 1, out_op->operation_id);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, oa_request_body_free(&rb));
    }
    if (rb.ref) {
      rc = c_cdd_strdup(rb.ref, &out_op->req_body_ref);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, oa_request_body_free(&rb));
      }
    }
    if (rb.description) {
      rc = c_cdd_strdup(rb.description, &out_op->req_body_description);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, oa_request_body_free(&rb));
      }
    }
    if (rb.required_set) {
      out_op->req_body_required_set = 1;
      out_op->req_body_required = rb.required;
    }
    if (rb.extensions_json) {
      rc = c_cdd_strdup(rb.extensions_json, &out_op->req_body_extensions_json);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, oa_request_body_free(&rb));
      }
    }
    rc = copy_schema_ref(&out_op->req_body, &rb.schema);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, oa_request_body_free(&rb));
    }
    if (rb.n_content_media_types > 0) {
      rc = copy_media_type_array(
          &out_op->req_body_media_types, &out_op->n_req_body_media_types,
          rb.content_media_types, rb.n_content_media_types);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, oa_request_body_free(&rb));
      }
    }
    rc_rb_free = oa_request_body_free(&rb);
  }

  /* 3. Responses */
  rc = oa_json_opt_object(op_obj, "responses", &responses);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, rc_rb_free);
  }
  rc = parse_responses(responses, out_op, spec, out_op->operation_id);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, rc_rb_free);
  }

  /* 4. Callbacks */
  {
    JSON_Object *callbacks_obj = NULL;
    rc = oa_json_opt_object(op_obj, "callbacks", &callbacks_obj);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = parse_callbacks_object(callbacks_obj, &out_op->callbacks,
                                &out_op->n_callbacks, spec, 1);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  /* 5. Tags */
  rc = oa_json_opt_array(op_obj, "tags", &tags);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (tags) {
    size_t t_count = 0;
    rc = cdd_json_array_get_count(tags, &t_count);
    if (rc != CDD_C_SUCCESS)
      return rc;
    out_op->n_tags = t_count;
    if (t_count > 0) {
      size_t k;
      out_op->tags = (char **)C_CDD_CALLOC(t_count, sizeof(char *));
      if (!out_op->tags)
        return CDD_C_ERROR_MEMORY;
      for (k = 0; k < t_count; ++k) {
        const char *t_val = NULL;
        rc = oa_json_array_opt_string(tags, k, &t_val);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_cdd_strdup(t_val ? t_val : "", &out_op->tags[k]);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }

  return cdd_c_keep_err(parse_servers_array(op_obj, "servers", &out_op->servers,
                                            &out_op->n_servers),
                        rc_rb_free);
}

/**
 * @brief Parses operation from the given input.
 *
 * @param[in] verb_str The HTTP method string.
 * @param[in] op_obj The source operation JSON object.
 * @param[out] out_op Output OpenAPI_Operation structure.
 * @param[in,out] spec The parent OpenAPI specification.
 * @param[in] is_additional Non-zero if parsed from additionalOperations.
 * @param[in] route_hint Route path string used for fallback naming.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t parse_operation(const char *verb_str, const JSON_Object *op_obj,
                              struct OpenAPI_Operation *out_op,
                              struct OpenAPI_Spec *spec, int is_additional,
                              const char *route_hint) {
  cdd_c_error_t rc = parse_operation_inner(verb_str, op_obj, out_op, spec,
                                           is_additional, route_hint);
  if (rc != CDD_C_SUCCESS && out_op) {
    return cdd_c_keep_err(rc, oa_operation_free(out_op));
  }
  return rc;
}

/**
 * @brief Internal helper to parse additionalOperations from a Path Item object.
 *
 * @param[in] path_obj The source path item JSON object.
 * @param[in,out] path The target OpenAPI_Path structure.
 * @param[in,out] spec The parent OpenAPI specification.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t
parse_additional_operations_inner(const JSON_Object *path_obj,
                                  struct OpenAPI_Path *path,
                                  struct OpenAPI_Spec *spec) {
  JSON_Object *add_ops = NULL;
  size_t count = 0, i;
  cdd_c_error_t rc;

  if (!path_obj || !path)
    return CDD_C_SUCCESS;

  rc = oa_json_opt_object(path_obj, "additionalOperations", &add_ops);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!add_ops)
    return CDD_C_SUCCESS;

  rc = cdd_json_object_get_count(add_ops, &count);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (count == 0)
    return CDD_C_SUCCESS;

  path->additional_operations = (struct OpenAPI_Operation *)C_CDD_CALLOC(
      count, sizeof(struct OpenAPI_Operation));
  if (!path->additional_operations)
    return CDD_C_ERROR_MEMORY;
  path->n_additional_operations = count;

  for (i = 0; i < count; ++i) {
    const char *method = NULL;
    JSON_Value *val_at = NULL;
    JSON_Object *op_obj = NULL;
    struct OpenAPI_Operation *curr = &path->additional_operations[i];
    int is_fixed = 0;
    rc = cdd_json_object_get_name(add_ops, i, &method);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_json_object_get_value_at(add_ops, i, &val_at);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = oa_json_val_opt_object(val_at, &op_obj);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = is_fixed_operation_method(method, &is_fixed);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_fixed)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc = parse_operation(method, op_obj, curr, spec, 1, path->route);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Parses additional operations from the given input.
 *
 * @param[in] path_obj The source path item JSON object.
 * @param[in,out] path The target OpenAPI_Path structure.
 * @param[in,out] spec The parent OpenAPI specification.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t parse_additional_operations(const JSON_Object *path_obj,
                                          struct OpenAPI_Path *path,
                                          struct OpenAPI_Spec *spec) {
  cdd_c_error_t rc = parse_additional_operations_inner(path_obj, path, spec);
  if (rc != CDD_C_SUCCESS && path->additional_operations) {
    size_t i;
    cdd_c_error_t clean_rc = CDD_C_SUCCESS;
    for (i = 0; i < path->n_additional_operations; ++i) {
      clean_rc = CDD_C_FIRST_ERR(
          clean_rc, oa_operation_free(&path->additional_operations[i]));
    }
    C_CDD_FREE(path->additional_operations);
    path->additional_operations = NULL;
    path->n_additional_operations = 0;
    return cdd_c_keep_err(rc, clean_rc);
  }
  return rc;
}
