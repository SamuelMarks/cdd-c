/**
 * @file cli_security.c
 * @brief Security scheme and OAuth flow routines for C to OpenAPI CLI routes
 * parser.
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_cdd/memory.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "functions/parse/str.h"
#include "openapi/parse/openapi.h"
#include "openapi/parse/openapi_internal.h"
#include "routes/parse/cli_internal.h"
#include "routes/parse/cli.h"
/* clang-format on */

#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
#ifndef strdup
#define strdup _strdup
#endif
#endif

/**
 * @brief Maps DocSecurityType enumeration to OpenAPI_SecurityType.
 *
 * @param[in] type Input doc security type.
 * @param[out] out_val Output OpenAPI security type.
 * @return CDD_C_SUCCESS on success.
 */
cdd_c_error_t
c2openapi_map_doc_security_type(enum DocSecurityType type,
                                enum OpenAPI_SecurityType *out_val) {
  if (!out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  switch (type) {
  case DOC_SEC_APIKEY: {
    *out_val = OA_SEC_APIKEY;
    return CDD_C_SUCCESS;
  }
  case DOC_SEC_HTTP: {
    *out_val = OA_SEC_HTTP;
    return CDD_C_SUCCESS;
  }
  case DOC_SEC_MUTUALTLS: {
    *out_val = OA_SEC_MUTUALTLS;
    return CDD_C_SUCCESS;
  }
  case DOC_SEC_OAUTH2: {
    *out_val = OA_SEC_OAUTH2;
    return CDD_C_SUCCESS;
  }
  case DOC_SEC_OPENID: {
    *out_val = OA_SEC_OPENID;
    return CDD_C_SUCCESS;
  }
  case DOC_SEC_UNSET:
  default: {
    *out_val = OA_SEC_UNKNOWN;
    return CDD_C_SUCCESS;
  }
  }
}

/**
 * @brief Maps a docstring security location enum to OpenAPI_SecurityIn.
 *
 * @param[in] in Input doc security location.
 * @param[out] _out_val Output OpenAPI security location.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t map_doc_security_in(enum DocSecurityIn in,
                                  enum OpenAPI_SecurityIn *_out_val) {
  if (!_out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  switch (in) {
  case DOC_SEC_IN_QUERY: {
    *_out_val = OA_SEC_IN_QUERY;
    return CDD_C_SUCCESS;
  }
  case DOC_SEC_IN_HEADER: {
    *_out_val = OA_SEC_IN_HEADER;
    return CDD_C_SUCCESS;
  }
  case DOC_SEC_IN_COOKIE: {
    *_out_val = OA_SEC_IN_COOKIE;
    return CDD_C_SUCCESS;
  }
  case DOC_SEC_IN_UNSET:
  default: {
    *_out_val = OA_SEC_IN_UNKNOWN;
    return CDD_C_SUCCESS;
  }
  }
}

/**
 * @brief Maps a docstring OAuth2 flow type to an OpenAPI_OAuthFlowType enum.
 *
 * @param[in] type Input doc OAuth flow type.
 * @param[out] _out_val Output OpenAPI OAuth flow type.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t map_doc_flow_type(enum DocOAuthFlowType type,
                                enum OpenAPI_OAuthFlowType *_out_val) {
  if (!_out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  switch (type) {
  case DOC_OAUTH_FLOW_IMPLICIT: {
    *_out_val = OA_OAUTH_FLOW_IMPLICIT;
    return CDD_C_SUCCESS;
  }
  case DOC_OAUTH_FLOW_PASSWORD: {
    *_out_val = OA_OAUTH_FLOW_PASSWORD;
    return CDD_C_SUCCESS;
  }
  case DOC_OAUTH_FLOW_CLIENT_CREDENTIALS: {
    *_out_val = OA_OAUTH_FLOW_CLIENT_CREDENTIALS;
    return CDD_C_SUCCESS;
  }
  case DOC_OAUTH_FLOW_AUTHORIZATION_CODE: {
    *_out_val = OA_OAUTH_FLOW_AUTHORIZATION_CODE;
    return CDD_C_SUCCESS;
  }
  case DOC_OAUTH_FLOW_DEVICE_AUTHORIZATION: {
    *_out_val = OA_OAUTH_FLOW_DEVICE_AUTHORIZATION;
    return CDD_C_SUCCESS;
  }
  case DOC_OAUTH_FLOW_UNSET:
  default: {
    *_out_val = OA_OAUTH_FLOW_UNKNOWN;
    return CDD_C_ERROR_UNKNOWN;
  }
  }
}

/**
 * @brief Finds a security scheme by name in an OpenAPI specification.
 *
 * @param[in] spec Target OpenAPI specification.
 * @param[in] name Name of security scheme to find.
 * @param[out] _out_val Pointer to receive matched scheme pointer.
 * @return CDD_C_SUCCESS on success or CDD_C_ERROR_UNKNOWN if not found.
 */
cdd_c_error_t
spec_find_security_scheme(struct OpenAPI_Spec *spec, const char *name,
                          struct OpenAPI_SecurityScheme **_out_val) {
  size_t i;
  for (i = 0; i < spec->n_security_schemes; ++i) {
    if (strcmp(spec->security_schemes[i].name, name) == 0) {
      *_out_val = &spec->security_schemes[i];
      return CDD_C_SUCCESS;
    }
  }
  {
    *_out_val = NULL;
    return CDD_C_SUCCESS;
  }
}

/**
 * @brief Merges scopes into an OpenAPI OAuth flow.
 *
 * @param[in,out] dst Destination OpenAPI OAuth flow.
 * @param[in] src Source docstring OAuth flow.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t merge_scopes(struct OpenAPI_OAuthFlow *dst,
                           const struct DocOAuthFlow *src) {
  size_t i;
  cdd_c_error_t rc;

  if (!dst || !src)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  for (i = 0; i < src->n_scopes; ++i) {
    const char *name = src->scopes[i].name;
    const char *desc = src->scopes[i].description;
    size_t j;
    int found = 0;
    for (j = 0; j < dst->n_scopes; ++j) {
      if (dst->scopes[j].name && name &&
          strcmp(dst->scopes[j].name, name) == 0) {
        found = 1;
        break;
      }
    }
    if (!found) {
      struct OpenAPI_OAuthScope *new_scopes =
          (struct OpenAPI_OAuthScope *)C_CDD_REALLOC(
              dst->scopes, (dst->n_scopes + 1) * sizeof(*dst->scopes));
      if (!new_scopes)
        return CDD_C_ERROR_MEMORY;
      dst->scopes = new_scopes;
      memset(&dst->scopes[dst->n_scopes], 0, sizeof(*dst->scopes));
      rc = c_cdd_strdup(name ? name : "", &dst->scopes[dst->n_scopes].name);
      if (rc != CDD_C_SUCCESS) {
        if (dst->n_scopes == 0) {
          C_CDD_FREE(dst->scopes);
          dst->scopes = NULL;
        }
        return rc;
      }
      if (desc) {
        rc = c_cdd_strdup(desc, &dst->scopes[dst->n_scopes].description);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(dst->scopes[dst->n_scopes].name);
          dst->scopes[dst->n_scopes].name = NULL;
          if (dst->n_scopes == 0) {
            C_CDD_FREE(dst->scopes);
            dst->scopes = NULL;
          }
          return rc;
        }
      }
      dst->n_scopes++;
    }
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Retrieves the oauth flow of a given type from a security scheme.
 *
 * @param[in] scheme Security scheme to search.
 * @param[in] type OAuth flow type to find.
 * @param[out] _out_val Output pointer to matching OAuth flow, or NULL.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t find_oauth_flow(struct OpenAPI_SecurityScheme *scheme,
                              enum OpenAPI_OAuthFlowType type,
                              struct OpenAPI_OAuthFlow **_out_val) {
  size_t i;
  if (!_out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (!scheme || !scheme->flows) {
    *_out_val = NULL;
    return CDD_C_SUCCESS;
  }
  for (i = 0; i < scheme->n_flows; ++i) {
    if (scheme->flows[i].type == type) {
      *_out_val = &scheme->flows[i];
      return CDD_C_SUCCESS;
    }
  }
  {
    *_out_val = NULL;
    return CDD_C_SUCCESS;
  }
}

/**
 * @brief Merges oauth flow URLs and scopes.
 *
 * @param[in,out] dst Destination OpenAPI OAuth flow.
 * @param[in] src Source docstring OAuth flow.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t merge_oauth_flow(struct OpenAPI_OAuthFlow *dst,
                               const struct DocOAuthFlow *src) {
  cdd_c_error_t rc;
  rc = set_str_if_missing(&dst->authorization_url, src->authorization_url);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = set_str_if_missing(&dst->token_url, src->token_url);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = set_str_if_missing(&dst->refresh_url, src->refresh_url);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = set_str_if_missing(&dst->device_authorization_url,
                          src->device_authorization_url);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return merge_scopes(dst, src);
}

/**
 * @brief Validates required URLs on a docstring-extracted OAuth2 flow.
 *
 * @param[in] flow Docstring OAuth flow to validate.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t validate_doc_oauth_flow(const struct DocOAuthFlow *flow) {
  if (!flow)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (flow->type == DOC_OAUTH_FLOW_UNSET)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  switch (flow->type) {
  case DOC_OAUTH_FLOW_IMPLICIT:
    if (!flow->authorization_url)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    break;
  case DOC_OAUTH_FLOW_PASSWORD:
    if (!flow->token_url)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    break;
  case DOC_OAUTH_FLOW_CLIENT_CREDENTIALS:
    if (!flow->token_url)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    break;
  case DOC_OAUTH_FLOW_AUTHORIZATION_CODE:
    if (!flow->authorization_url || !flow->token_url)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    break;
  case DOC_OAUTH_FLOW_DEVICE_AUTHORIZATION:
    if (!flow->device_authorization_url || !flow->token_url)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    break;
  default:
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Adds or sets oauth flows on a security scheme.
 *
 * @param[in,out] scheme Target OpenAPI security scheme.
 * @param[in] doc Source docstring security scheme.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t add_oauth_flows(struct OpenAPI_SecurityScheme *scheme,
                              const struct DocSecurityScheme *doc) {
  size_t i;
  cdd_c_error_t rc;
  cdd_c_error_t rc_fn = CDD_C_SUCCESS;

  if (!scheme || !doc)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  for (i = 0; i < doc->n_flows; ++i) {
    enum OpenAPI_OAuthFlowType flow_type;
    struct OpenAPI_OAuthFlow *dst_flow = NULL;
    cdd_c_error_t rc_map;

    rc_map = map_doc_flow_type(doc->flows[i].type, &flow_type);
    if (rc_map != CDD_C_SUCCESS)
      return CDD_C_ERROR_INVALID_ARGUMENT;
    rc_fn =
        CDD_C_FIRST_ERR(rc_fn, find_oauth_flow(scheme, flow_type, &dst_flow));
    if (dst_flow) {
      rc = merge_oauth_flow(dst_flow, &doc->flows[i]);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    {
      struct OpenAPI_OAuthFlow *new_flows =
          (struct OpenAPI_OAuthFlow *)C_CDD_REALLOC(
              scheme->flows,
              (scheme->n_flows + 1) * sizeof(struct OpenAPI_OAuthFlow));
      if (!new_flows)
        return CDD_C_ERROR_MEMORY;
      scheme->flows = new_flows;
      dst_flow = &scheme->flows[scheme->n_flows];
      memset(dst_flow, 0, sizeof(*dst_flow));
      dst_flow->type = flow_type;
      if (doc->flows[i].authorization_url) {
        rc = c_cdd_strdup(doc->flows[i].authorization_url,
                          &dst_flow->authorization_url);
        if (rc != CDD_C_SUCCESS) {
          if (scheme->n_flows == 0) {
            C_CDD_FREE(scheme->flows);
            scheme->flows = NULL;
          }
          return rc;
        }
      }
      if (doc->flows[i].token_url) {
        rc = c_cdd_strdup(doc->flows[i].token_url, &dst_flow->token_url);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(dst_flow->authorization_url);
          dst_flow->authorization_url = NULL;
          if (scheme->n_flows == 0) {
            C_CDD_FREE(scheme->flows);
            scheme->flows = NULL;
          }
          return rc;
        }
      }
      if (doc->flows[i].refresh_url) {
        rc = c_cdd_strdup(doc->flows[i].refresh_url, &dst_flow->refresh_url);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(dst_flow->authorization_url);
          C_CDD_FREE(dst_flow->token_url);
          memset(dst_flow, 0, sizeof(*dst_flow));
          if (scheme->n_flows == 0) {
            C_CDD_FREE(scheme->flows);
            scheme->flows = NULL;
          }
          return rc;
        }
      }
      if (doc->flows[i].device_authorization_url) {
        rc = c_cdd_strdup(doc->flows[i].device_authorization_url,
                          &dst_flow->device_authorization_url);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(dst_flow->authorization_url);
          C_CDD_FREE(dst_flow->token_url);
          C_CDD_FREE(dst_flow->refresh_url);
          memset(dst_flow, 0, sizeof(*dst_flow));
          if (scheme->n_flows == 0) {
            C_CDD_FREE(scheme->flows);
            scheme->flows = NULL;
          }
          return rc;
        }
      }
      if (doc->flows[i].scopes && doc->flows[i].n_scopes > 0) {
        size_t s;
        dst_flow->scopes = (struct OpenAPI_OAuthScope *)C_CDD_CALLOC(
            doc->flows[i].n_scopes, sizeof(struct OpenAPI_OAuthScope));
        if (!dst_flow->scopes) {
          C_CDD_FREE(dst_flow->authorization_url);
          C_CDD_FREE(dst_flow->token_url);
          C_CDD_FREE(dst_flow->refresh_url);
          C_CDD_FREE(dst_flow->device_authorization_url);
          memset(dst_flow, 0, sizeof(*dst_flow));
          if (scheme->n_flows == 0) {
            C_CDD_FREE(scheme->flows);
            scheme->flows = NULL;
          }
          return CDD_C_ERROR_MEMORY;
        }
        dst_flow->n_scopes = doc->flows[i].n_scopes;
        for (s = 0; s < doc->flows[i].n_scopes; ++s) {
          const char *name = doc->flows[i].scopes[s].name;
          const char *desc = doc->flows[i].scopes[s].description;
          rc = c_cdd_strdup(name ? name : "", &dst_flow->scopes[s].name);
          if (rc != CDD_C_SUCCESS) {
            size_t prev_s;
            for (prev_s = 0; prev_s < s; ++prev_s) {
              C_CDD_FREE(dst_flow->scopes[prev_s].name);
              C_CDD_FREE(dst_flow->scopes[prev_s].description);
            }
            C_CDD_FREE(dst_flow->scopes);
            C_CDD_FREE(dst_flow->authorization_url);
            C_CDD_FREE(dst_flow->token_url);
            C_CDD_FREE(dst_flow->refresh_url);
            C_CDD_FREE(dst_flow->device_authorization_url);
            memset(dst_flow, 0, sizeof(*dst_flow));
            if (scheme->n_flows == 0) {
              C_CDD_FREE(scheme->flows);
              scheme->flows = NULL;
            }
            return rc;
          }
          if (desc) {
            rc = c_cdd_strdup(desc, &dst_flow->scopes[s].description);
            if (rc != CDD_C_SUCCESS) {
              size_t prev_s;
              for (prev_s = 0; prev_s < s; ++prev_s) {
                C_CDD_FREE(dst_flow->scopes[prev_s].name);
                C_CDD_FREE(dst_flow->scopes[prev_s].description);
              }
              C_CDD_FREE(dst_flow->scopes[s].name);
              C_CDD_FREE(dst_flow->scopes);
              C_CDD_FREE(dst_flow->authorization_url);
              C_CDD_FREE(dst_flow->token_url);
              C_CDD_FREE(dst_flow->refresh_url);
              C_CDD_FREE(dst_flow->device_authorization_url);
              memset(dst_flow, 0, sizeof(*dst_flow));
              if (scheme->n_flows == 0) {
                C_CDD_FREE(scheme->flows);
                scheme->flows = NULL;
              }
              return rc;
            }
          }
        }
      }
      scheme->n_flows++;
    }
  }

  return rc_fn;
}

/**
 * @brief Adds or merges a SecurityScheme definition into an OpenAPI_Spec.
 *
 * @param[in,out] spec Target OpenAPI specification.
 * @param[in] doc Source docstring security scheme definition.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t spec_add_security_scheme(struct OpenAPI_Spec *spec,
                                       const struct DocSecurityScheme *doc) {
  struct OpenAPI_SecurityScheme *scheme = NULL;
  struct OpenAPI_SecurityScheme *target = NULL;
  struct OpenAPI_SecurityScheme tmp;
  enum OpenAPI_SecurityType type = OA_SEC_UNKNOWN;
  int is_new = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t rc_fn = CDD_C_SUCCESS;

  if (!spec || !doc || !doc->name || !*doc->name)
    return CDD_C_SUCCESS;

  memset(&tmp, 0, sizeof(tmp));

  rc_fn =
      cdd_c_keep_err(rc_fn, c2openapi_map_doc_security_type(doc->type, &type));
  if (type == OA_SEC_UNKNOWN) {
    fprintf(stderr, "Warning: Unknown security scheme type ignored: %s\n",
            doc->name);
    return rc_fn;
  }

  if (type == OA_SEC_OAUTH2 && doc->n_flows > 0) {
    size_t i;
    for (i = 0; i < doc->n_flows; ++i) {
      rc = validate_doc_oauth_flow(&doc->flows[i]);
      if (rc != CDD_C_SUCCESS) {
        fprintf(stderr, "Warning: Invalid OAuth flow ignored: %s\n", doc->name);
        return rc_fn;
      }
    }
  }

  rc_fn = cdd_c_keep_err(rc_fn,
                         spec_find_security_scheme(spec, doc->name, &scheme));
  if (!scheme) {
    is_new = 1;
    rc = c_cdd_strdup(doc->name, &tmp.name);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    tmp.type = type;
    target = &tmp;
  } else if (scheme->type != type) {
    fprintf(stderr, "Warning: Security scheme type collision ignored: %s\n",
            doc->name);
    return rc_fn;
  } else {
    target = scheme;
  }

  if (doc->description) {
    rc = set_str_if_missing(&target->description, doc->description);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }
  if (doc->deprecated_set) {
    if (!target->deprecated_set) {
      target->deprecated_set = 1;
      target->deprecated = doc->deprecated;
    } else if (target->deprecated != doc->deprecated) {
      rc = CDD_C_ERROR_INVALID_ARGUMENT;
      goto cleanup;
    }
  }

  if (type == OA_SEC_APIKEY) {
    enum OpenAPI_SecurityIn in = OA_SEC_IN_UNKNOWN;
    rc_fn = cdd_c_keep_err(rc_fn, map_doc_security_in(doc->in, &in));
    if (!doc->param_name || !*doc->param_name || in == OA_SEC_IN_UNKNOWN) {
      rc = CDD_C_ERROR_INVALID_ARGUMENT;
      goto cleanup;
    }
    target->in = in;
    rc = set_str_if_missing(&target->key_name, doc->param_name);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  } else if (type == OA_SEC_HTTP) {
    if (!doc->scheme || !*doc->scheme) {
      rc = CDD_C_ERROR_INVALID_ARGUMENT;
      goto cleanup;
    }
    rc = set_str_if_missing(&target->scheme, doc->scheme);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (doc->bearer_format) {
      rc = set_str_if_missing(&target->bearer_format, doc->bearer_format);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  } else if (type == OA_SEC_OAUTH2) {
    if (doc->oauth2_metadata_url) {
      rc = set_str_if_missing(&target->oauth2_metadata_url,
                              doc->oauth2_metadata_url);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (doc->n_flows > 0) {
      rc = add_oauth_flows(target, doc);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (target->n_flows == 0) {
      rc = CDD_C_ERROR_INVALID_ARGUMENT;
      goto cleanup;
    }
  } else if (type == OA_SEC_OPENID) {
    if (!doc->open_id_connect_url || !*doc->open_id_connect_url) {
      rc = CDD_C_ERROR_INVALID_ARGUMENT;
      goto cleanup;
    }
    rc = set_str_if_missing(&target->open_id_connect_url,
                            doc->open_id_connect_url);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (is_new) {
    struct OpenAPI_SecurityScheme *new_schemes =
        (struct OpenAPI_SecurityScheme *)C_CDD_REALLOC(
            spec->security_schemes, (spec->n_security_schemes + 1) *
                                        sizeof(struct OpenAPI_SecurityScheme));
    if (!new_schemes) {
      rc = CDD_C_ERROR_MEMORY;
      goto cleanup;
    }
    spec->security_schemes = new_schemes;
    spec->security_schemes[spec->n_security_schemes] = tmp;
    spec->n_security_schemes++;
    memset(&tmp, 0, sizeof(tmp));
  }

  return rc_fn;

cleanup: {
  size_t fi;
  C_CDD_FREE(tmp.name);
  C_CDD_FREE(tmp.description);
  C_CDD_FREE(tmp.scheme);
  C_CDD_FREE(tmp.bearer_format);
  C_CDD_FREE(tmp.key_name);
  C_CDD_FREE(tmp.open_id_connect_url);
  C_CDD_FREE(tmp.oauth2_metadata_url);
  C_CDD_FREE(tmp.extensions_json);
  for (fi = 0; fi < tmp.n_flows; ++fi) {
    size_t si;
    C_CDD_FREE(tmp.flows[fi].authorization_url);
    C_CDD_FREE(tmp.flows[fi].token_url);
    C_CDD_FREE(tmp.flows[fi].refresh_url);
    C_CDD_FREE(tmp.flows[fi].device_authorization_url);
    C_CDD_FREE(tmp.flows[fi].extensions_json);
    for (si = 0; si < tmp.flows[fi].n_scopes; ++si) {
      C_CDD_FREE(tmp.flows[fi].scopes[si].name);
      C_CDD_FREE(tmp.flows[fi].scopes[si].description);
    }
    C_CDD_FREE(tmp.flows[fi].scopes);
  }
  C_CDD_FREE(tmp.flows);
  return cdd_c_keep_err(rc, rc_fn);
}
}

/**
 * @brief Applies doc security schemes to an OpenAPI_Spec.
 *
 * @param[in,out] spec Target OpenAPI specification.
 * @param[in] meta Docstring metadata containing security schemes.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t apply_doc_security_schemes(struct OpenAPI_Spec *spec,
                                         const struct DocMetadata *meta) {
  size_t i;
  cdd_c_error_t rc;
  if (!spec || !meta || meta->n_security_schemes == 0)
    return CDD_C_SUCCESS;
  for (i = 0; i < meta->n_security_schemes; ++i) {
    rc = spec_add_security_scheme(spec, &meta->security_schemes[i]);
    if (rc == CDD_C_ERROR_MEMORY)
      return rc;
    if (rc != CDD_C_SUCCESS) {
      fprintf(stderr, "Warning: Failed to add security scheme, ignoring.\n");
    }
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Appends docstring-extracted global security requirements to an
 * OpenAPI_Spec.
 *
 * @param[in,out] spec Target OpenAPI specification.
 * @param[in] meta Docstring metadata containing security requirements.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t append_root_security(struct OpenAPI_Spec *spec,
                                   const struct DocMetadata *meta) {
  size_t i;
  struct OpenAPI_SecurityRequirementSet tmp_set;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (!spec || !meta || meta->n_security == 0)
    return CDD_C_SUCCESS;

  memset(&tmp_set, 0, sizeof(tmp_set));

  {
    struct OpenAPI_SecurityRequirementSet *new_sets =
        (struct OpenAPI_SecurityRequirementSet *)C_CDD_REALLOC(
            spec->security, (spec->n_security + meta->n_security) *
                                sizeof(struct OpenAPI_SecurityRequirementSet));
    if (!new_sets)
      return CDD_C_ERROR_MEMORY;
    spec->security = new_sets;
  }
  for (i = 0; i < meta->n_security; ++i) {
    const struct DocSecurityRequirement *src = &meta->security[i];
    memset(&tmp_set, 0, sizeof(tmp_set));
    tmp_set.requirements = (struct OpenAPI_SecurityRequirement *)C_CDD_CALLOC(
        1, sizeof(struct OpenAPI_SecurityRequirement));
    if (!tmp_set.requirements) {
      rc = CDD_C_ERROR_MEMORY;
      goto cleanup;
    }
    tmp_set.n_requirements = 1;
    rc = c_cdd_strdup(src->scheme ? src->scheme : "",
                      &tmp_set.requirements[0].scheme);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (src->n_scopes > 0) {
      size_t s;
      tmp_set.requirements[0].scopes =
          (char **)C_CDD_CALLOC(src->n_scopes, sizeof(char *));
      if (!tmp_set.requirements[0].scopes) {
        rc = CDD_C_ERROR_MEMORY;
        goto cleanup;
      }
      tmp_set.requirements[0].n_scopes = src->n_scopes;
      for (s = 0; s < src->n_scopes; ++s) {
        rc = c_cdd_strdup(src->scopes[s] ? src->scopes[s] : "",
                          &tmp_set.requirements[0].scopes[s]);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }
    spec->security[spec->n_security] = tmp_set;
    spec->n_security++;
    memset(&tmp_set, 0, sizeof(tmp_set));
  }
  spec->security_set = 1;

cleanup: {
  return cdd_c_keep_err(rc, openapi_security_requirement_set_free(&tmp_set));
}
}
