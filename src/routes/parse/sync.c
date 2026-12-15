/**
 * @file sync.c
 * @brief Implementation of sync parsing.
 *
 * Scans C source files to find functions corresponding to OpenAPI operations,
 * and updates signatures, query parameters, header parameters, and URL
 * construction.
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include "functions/emit/client_sig.h"
#include "functions/emit/patcher.h"
#include "functions/parse/cst.h"
#include "functions/parse/fs.h"
#include "functions/parse/str.h"
#include "functions/parse/tokenizer.h"
#include "routes/emit/url.h"
#include "routes/parse/sync.h"
#include "routes/parse/sync_gen.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
extern C_CDD_EXPORT int g_cdd_fail_make_tmpfile;
extern C_CDD_EXPORT int g_cdd_fail_find_function_node;
extern C_CDD_EXPORT int g_cdd_fail_generate_expected_sig;
extern C_CDD_EXPORT int g_cdd_fail_extract_current_sig;
extern C_CDD_EXPORT int g_cdd_fail_apply_query_sync;
extern C_CDD_EXPORT int g_cdd_fail_apply_header_sync;
extern C_CDD_EXPORT int g_cdd_fail_generate_expected_url;
extern C_CDD_EXPORT int g_cdd_fail_codegen_write;
#endif

/**
 * @brief Finds a function node in the CST matching the given function name.
 *
 * @param[in] cst CST list.
 * @param[in] tokens Token list.
 * @param[in] func_name Target function name.
 * @param[out] _out_val Pointer to receive found CstNode or NULL.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t find_function_node(struct CstNodeList *cst,
                                        struct TokenList *tokens,
                                        const char *func_name,
                                        struct CstNode **_out_val) {
  size_t i;

  if (!_out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *_out_val = NULL;

  if (!cst || !tokens || !func_name)
    return CDD_C_ERROR_INVALID_ARGUMENT;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_fail_find_function_node) {
    g_cdd_fail_find_function_node = 0;
    return CDD_C_ERROR_UNKNOWN;
  }
#endif

  for (i = 0; i < cst->size; ++i) {
    if (cst->nodes[i].kind == CST_NODE_FUNCTION) {
      struct CstNode *node = &cst->nodes[i];
      size_t k;
      for (k = node->start_token; k < node->end_token; ++k) {
        if (tokens->tokens[k].kind == TOKEN_LPAREN) {
          if (k > node->start_token) {
            int matched = 0;
            size_t id_idx = k - 1;
            cdd_c_error_t rc;
            while (id_idx > node->start_token &&
                   tokens->tokens[id_idx].kind == TOKEN_WHITESPACE)
              id_idx--;
            if (tokens->tokens[id_idx].kind == TOKEN_IDENTIFIER) {
              rc = token_matches_string(&tokens->tokens[id_idx], func_name,
                                        &matched);
              if (matched) {
                *_out_val = node;
                return rc;
              }
            }
          }
          break;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Extracts the current function signature tokens from a CST node.
 *
 * @param[in] tokens Token list.
 * @param[in] node Function CST node.
 * @param[out] out_end_idx Pointer to receive token index after signature.
 * @param[out] _out_val Pointer to receive allocated signature string.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t extract_current_sig(struct TokenList *tokens,
                                         struct CstNode *node,
                                         size_t *out_end_idx, char **_out_val) {
  size_t i;
  size_t start;
  size_t args_end = 0;
  int found_start = 0;
  int depth = 0;

  if (!_out_val)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  *_out_val = NULL;

  if (!tokens || !node)
    return CDD_C_ERROR_INVALID_ARGUMENT;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_fail_extract_current_sig) {
    g_cdd_fail_extract_current_sig = 0;
    return CDD_C_ERROR_UNKNOWN;
  }
#endif

  start = node->start_token;
  for (i = start; i < node->end_token; ++i) {
    if (tokens->tokens[i].kind == TOKEN_LPAREN) {
      if (!found_start)
        depth = 0;
      found_start = 1;
      depth++;
    } else if (tokens->tokens[i].kind == TOKEN_RPAREN) {
      depth--;
      if (found_start && depth == 0) {
        args_end = i;
        break;
      }
    } else if (tokens->tokens[i].kind == TOKEN_LBRACE) {
      break;
    }
  }

  if (args_end > start) {
    size_t length = 0;
    size_t k;
    char *buf, *p;
    for (k = start; k <= args_end; ++k)
      length += tokens->tokens[k].length;
    buf = (char *)C_CDD_MALLOC(length + 1);
    if (!buf)
      return CDD_C_ERROR_MEMORY;
    p = buf;
    for (k = start; k <= args_end; ++k) {
      memcpy(p, tokens->tokens[k].start, tokens->tokens[k].length);
      p += tokens->tokens[k].length;
    }
    *p = '\0';
    if (out_end_idx)
      *out_end_idx = args_end + 1;
    *_out_val = buf;
    return CDD_C_SUCCESS;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Applies query synchronization patches to function body.
 *
 * @param[in] op Operation specification.
 * @param[in] tokens Token list.
 * @param[in] node Function CST node.
 * @param[in,out] patches Patch list to populate.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t apply_query_sync(const struct OpenAPI_Operation *op,
                                      struct TokenList *tokens,
                                      struct CstNode *node,
                                      struct PatchList *patches) {
  size_t k;
  size_t init_idx = 0;
  size_t build_idx = 0;
  size_t body_start = 0;
  cdd_c_error_t rc;

  if (!op || !tokens || !node || !patches)
    return CDD_C_ERROR_INVALID_ARGUMENT;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_fail_apply_query_sync) {
    g_cdd_fail_apply_query_sync = 0;
    return CDD_C_ERROR_UNKNOWN;
  }
#endif

  for (k = node->start_token; k < node->end_token; k++) {
    if (tokens->tokens[k].kind == TOKEN_LBRACE) {
      body_start = k + 1;
      break;
    }
  }
  if (!body_start)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  for (k = body_start; k < node->end_token; k++) {
    if (tokens->tokens[k].kind == TOKEN_IDENTIFIER) {
      if (!init_idx) {
        int matched = 0;
        rc = token_matches_string(&tokens->tokens[k], "url_query_init",
                                  &matched);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (matched)
          init_idx = k;
      }
      if (!build_idx) {
        int matched = 0;
        rc = token_matches_string(&tokens->tokens[k], "url_query_build",
                                  &matched);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (matched)
          build_idx = k;
      }
    }
  }

  if (init_idx > 0 && build_idx > 0) {
    size_t start_stmt = init_idx;
    size_t end_stmt = build_idx;
    char *new_blk = NULL;

    while (start_stmt > body_start &&
           tokens->tokens[start_stmt - 1].kind != TOKEN_SEMICOLON &&
           tokens->tokens[start_stmt - 1].kind != TOKEN_RBRACE) {
      start_stmt--;
    }

    while (end_stmt < node->end_token &&
           tokens->tokens[end_stmt].kind != TOKEN_SEMICOLON) {
      end_stmt++;
    }
    end_stmt++;

    rc = generate_expected_query(op, &new_blk);
    if (rc != CDD_C_SUCCESS)
      return rc;

    rc = patch_list_add(patches, start_stmt, end_stmt, new_blk);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Applies header synchronization patches to function body.
 *
 * @param[in] op Operation specification.
 * @param[in] tokens Token list.
 * @param[in] node Function CST node.
 * @param[in,out] patches Patch list to populate.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t apply_header_sync(const struct OpenAPI_Operation *op,
                                       struct TokenList *tokens,
                                       struct CstNode *node,
                                       struct PatchList *patches) {
  size_t i, k;
  cdd_c_error_t rc;

  if (!op || !tokens || !node || !patches)
    return CDD_C_ERROR_INVALID_ARGUMENT;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_fail_apply_header_sync) {
    g_cdd_fail_apply_header_sync = 0;
    return CDD_C_ERROR_UNKNOWN;
  }
#endif

  for (i = 0; i < op->n_parameters; ++i) {
    if (op->parameters[i].in == OA_PARAM_IN_HEADER) {
      char comment_text[256];
      size_t found_idx = 0;

      if (!op->parameters[i].name)
        continue;

#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
      sprintf_s(comment_text, sizeof(comment_text),
                "/* Header Parameter: %s */", op->parameters[i].name);
#else
      CDD_SNPRINTF(comment_text, sizeof(comment_text),
                   "/* Header Parameter: %s */", op->parameters[i].name);
#endif

      for (k = node->start_token; k < node->end_token; ++k) {
        if (tokens->tokens[k].kind == TOKEN_COMMENT) {
          int matched = 0;
          rc = token_matches_string(&tokens->tokens[k], comment_text, &matched);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (matched) {
            found_idx = k;
            break;
          }
        }
      }

      if (found_idx > 0) {
        size_t end_logic = found_idx + 1;
        int depth = 0;
        int entered = 0;
        while (end_logic < node->end_token) {
          if (tokens->tokens[end_logic].kind == TOKEN_LBRACE) {
            depth++;
            entered = 1;
          } else if (tokens->tokens[end_logic].kind == TOKEN_RBRACE) {
            depth--;
            if (entered && depth == 0) {
              end_logic++;
              break;
            }
          }
          end_logic++;
        }

        if (entered) {
          char *new_hdr = NULL;
          rc = generate_expected_header_line(&op->parameters[i], &new_hdr);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = patch_list_add(patches, found_idx, end_logic, new_hdr);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Applies all updates to functions in source file matching the OpenAPI
 * spec.
 *
 * @param[in] filename Target source filename.
 * @param[in] tokens Token list.
 * @param[in] cst CST list.
 * @param[in] spec OpenAPI spec.
 * @param[in] cfg Synchronization configuration.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t apply_updates(const char *filename,
                                   struct TokenList *tokens,
                                   struct CstNodeList *cst,
                                   const struct OpenAPI_Spec *spec,
                                   const struct ApiSyncConfig *cfg) {
  struct PatchList patches;
  size_t i, j;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  char *result = NULL;

  if (!filename || !tokens || !cst || !spec || !cfg)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = patch_list_init(&patches);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (i = 0; i < spec->n_paths; ++i) {
    const struct OpenAPI_Path *p = &spec->paths[i];
    for (j = 0; j < p->n_operations; ++j) {
      struct OpenAPI_Operation *op = &p->operations[j];
      char func_name[256];
      struct CstNode *node = NULL;

      if (!op->operation_id)
        continue;

#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
      sprintf_s(func_name, sizeof(func_name), "%s%s",
                cfg->func_prefix ? cfg->func_prefix : "", op->operation_id);
#else
      CDD_SNPRINTF(func_name, sizeof(func_name), "%s%s",
                   cfg->func_prefix ? cfg->func_prefix : "", op->operation_id);
#endif

      rc = find_function_node(cst, tokens, func_name, &node);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, patch_list_free(&patches));
      }

      if (node) {
        char *expected_sig = NULL;
        char *actual_sig = NULL;
        size_t sig_end_idx = 0;
        size_t body_start = 0;
        size_t k;

        for (k = node->start_token; k < node->end_token; ++k) {
          if (tokens->tokens[k].kind == TOKEN_LBRACE) {
            body_start = k + 1;
            break;
          }
        }
        if (!body_start)
          continue;

        rc = generate_expected_sig(op, cfg, &expected_sig);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, patch_list_free(&patches));
        }

        rc = extract_current_sig(tokens, node, &sig_end_idx, &actual_sig);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(expected_sig);
          return cdd_c_keep_err(rc, patch_list_free(&patches));
        }

        if (actual_sig) {
          if (strcmp(expected_sig, actual_sig) != 0) {
            char *sig_copy = NULL;
            rc = c_cdd_strdup(expected_sig, &sig_copy);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(expected_sig);
              C_CDD_FREE(actual_sig);
              return cdd_c_keep_err(rc, patch_list_free(&patches));
            }
            rc = patch_list_add(&patches, node->start_token, sig_end_idx,
                                sig_copy);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(expected_sig);
              C_CDD_FREE(actual_sig);
              return cdd_c_keep_err(rc, patch_list_free(&patches));
            }
          }
          C_CDD_FREE(actual_sig);
        }
        C_CDD_FREE(expected_sig);

        rc = apply_query_sync(op, tokens, node, &patches);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, patch_list_free(&patches));
        }

        rc = apply_header_sync(op, tokens, node, &patches);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, patch_list_free(&patches));
        }

        /* 4. Sync URL Builder */
        {
          size_t asprintf_idx = 0;
          size_t stmt_end_idx = 0;
          const char *var = cfg->url_var_name ? cfg->url_var_name : "url";

          for (k = body_start; k < node->end_token; ++k) {
            if (tokens->tokens[k].kind == TOKEN_IDENTIFIER) {
              int match_asprintf = 0;
              int match_snprintf = 0;
              rc = token_matches_string(&tokens->tokens[k], "asprintf",
                                        &match_asprintf);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, patch_list_free(&patches));
              }
              rc = token_matches_string(&tokens->tokens[k], "snprintf",
                                        &match_snprintf);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, patch_list_free(&patches));
              }
              if (match_asprintf || match_snprintf) {
                asprintf_idx = k;
                while (k < node->end_token &&
                       tokens->tokens[k].kind != TOKEN_SEMICOLON)
                  k++;
                stmt_end_idx = k + 1;
                break;
              }
            }
          }

          if (asprintf_idx > 0) {
            int matches_var = 0;
            size_t m;
            for (m = asprintf_idx; m < stmt_end_idx; ++m) {
              int matched = 0;
              rc = token_matches_string(&tokens->tokens[m], var, &matched);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, patch_list_free(&patches));
              }
              if (matched) {
                matches_var = 1;
                break;
              }
            }
            if (matches_var) {
              char *new_block = NULL;
              rc = generate_expected_url(p->route, op, cfg, &new_block);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, patch_list_free(&patches));
              }
              rc = patch_list_add(&patches, asprintf_idx, stmt_end_idx,
                                  new_block);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, patch_list_free(&patches));
              }
            }
          }
        }
      }
    }
  }

  rc = patch_list_apply(&patches, tokens, &result);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, patch_list_free(&patches));
  }
  rc = patch_list_free(&patches);

  {
    FILE *f = NULL;
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
    if (fopen_s(&f, filename, "w") == 0 && f) {
#else
    f = fopen(filename, "w");
    if (f) {
#endif
      fputs(result, f);
      fclose(f);
    } else {
      C_CDD_FREE(result);
      return cdd_c_keep_err(rc, CDD_C_ERROR_IO);
    }
    C_CDD_FREE(result);
  }

  return rc;
}

/**
 * @brief Synchronize a C source file with an OpenAPI
 * specification.
 *
 * Reads `filename`, parses it into a CST, and iterates through
 * all operations defined in `spec`.
 *
 * For each operation found in the source:
 * 1. **Signature Sync**: Updates parameter list to match Spec.
 * 2. **Query Logic Sync**: Identifies existing
 * `url_query_init`...`build` blocks and replaces them with
 * generated logic handling Arrays/Explode. If no block exists but
 * params do, attempts partial insertion.
 * 3. **Header Sync**: Scans for markers like `Header Parameter: name` and
 *    updates the associated logic statements.
 * 4. **URL Sync**: Updates the `asprintf` call to use correct path variables.
 *
 * @param[in] filename Path to the C source file to update.
 * @param[in] spec The parsed OpenAPI specification.
 * @param[in] config Configuration options.
 * @return 0 on success, error code on failure.
 */
cdd_c_error_t api_sync_file(const char *filename,
                            const struct OpenAPI_Spec *spec,
                            const struct ApiSyncConfig *config) {
  char *content = NULL;
  size_t sz = 0;
  struct TokenList *tokens = NULL;
  struct CstNodeList cst;
  cdd_c_error_t rc;
  struct ApiSyncConfig default_cfg;
  const struct ApiSyncConfig *cfg;

  if (!filename || !spec)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  default_cfg.func_prefix = NULL;
  default_cfg.url_var_name = NULL;
  cfg = config ? config : &default_cfg;

  memset(&cst, 0, sizeof(cst));

  rc = read_to_file(filename, "r", &content, &sz);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = tokenize(az_span_create_from_str(content), &tokens);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(content);
    return rc;
  }

  rc = parse_tokens(tokens, &cst);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(content);
    return cdd_c_keep_err(rc, token_list_free(tokens));
  }

  rc = apply_updates(filename, tokens, &cst, spec, cfg);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(content);
    return cdd_c_keep_err(
        rc, cdd_c_keep_err(cst_node_list_free(&cst), token_list_free(tokens)));
  }

  C_CDD_FREE(content);
  return cdd_c_keep_err(cst_node_list_free(&cst), token_list_free(tokens));
}

#ifdef CDD_BUILD_TESTS
cdd_c_error_t cdd_test_sync_find_function_node(struct CstNodeList *cst,
                                               struct TokenList *tokens,
                                               const char *func_name,
                                               struct CstNode **out_val) {
  return find_function_node(cst, tokens, func_name, out_val);
}

cdd_c_error_t cdd_test_sync_extract_current_sig(struct TokenList *tokens,
                                                struct CstNode *node,
                                                size_t *out_end_idx,
                                                char **out_val) {
  return extract_current_sig(tokens, node, out_end_idx, out_val);
}

cdd_c_error_t cdd_test_sync_apply_query_sync(const struct OpenAPI_Operation *op,
                                             struct TokenList *tokens,
                                             struct CstNode *node,
                                             struct PatchList *patches) {
  return apply_query_sync(op, tokens, node, patches);
}

cdd_c_error_t
cdd_test_sync_apply_header_sync(const struct OpenAPI_Operation *op,
                                struct TokenList *tokens, struct CstNode *node,
                                struct PatchList *patches) {
  return apply_header_sync(op, tokens, node, patches);
}

cdd_c_error_t cdd_test_sync_apply_updates(const char *filename,
                                          struct TokenList *tokens,
                                          struct CstNodeList *cst,
                                          const struct OpenAPI_Spec *spec,
                                          const struct ApiSyncConfig *cfg) {
  return apply_updates(filename, tokens, cst, spec, cfg);
}
#endif /* CDD_BUILD_TESTS */
