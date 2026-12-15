/**
 * @file cli.c
 * @brief C to OpenAPI CLI routes parser and generator main entry points.
 *
 * Provides command line interfaces and helper functions for:
 * - Parsing C source/header files into OpenAPI 3.x specifications
 * (`c2openapi`).
 * - Emitting documentation JSON structures (`to_docs_json`).
 * - Generating multi-language bindings (`cdd-c bind`).
 * - Converting between C code signatures, docstrings, and OpenAPI models.
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_cdd/memory.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../win_compat_sym.h"

#include "../../cdd_api.h"
#include "classes/emit/cli_struct.h"
#include "classes/emit/schema.h"
#include "classes/parse/code2schema.h"
#include "classes/parse/inspector.h"
#include "docstrings/parse/doc.h"
#include "functions/parse/cst.h"
#include "functions/parse/fs.h"
#include "functions/parse/str.h"
#include "functions/parse/tokenizer.h"
#include "openapi/emit/openapi.h"
#include "openapi/parse/openapi.h"
#include "openapi/parse/openapi_internal.h"
#include "routes/emit/aggregator.h"
#include "routes/emit/operation.h"
#include "routes/parse/cli_internal.h"
#include "routes/parse/cli.h"
/* clang-format on */

#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
#ifndef strdup
#define strdup _strdup
#endif
#endif

/**
 * @brief Frees the memory associated with parsed sig (`*_free` alias).
 *
 * @param[in,out] sig Parsed signature structure to clean.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t parsed_sig_free(struct C2OpenAPI_ParsedSig *sig) {
  return free_parsed_sig(sig);
}

/**
 * @brief Frees an OpenAPI_Operation structure (`*_free` alias).
 *
 * @param[in,out] op Operation structure to clean.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t cli_operation_free(struct OpenAPI_Operation *op) {
  return free_operation(op);
}

/**
 * @brief Simple signature parser to split "int foo(int x, char
 * *y)" Populates `out`. Caller must free internals.
 *
 * @param[in] sig_str C function signature string.
 * @param[out] out Output parsed signature structure.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t parse_c_signature_string(const char *sig_str,
                                       struct C2OpenAPI_ParsedSig *out) {
  struct TokenList *tl = NULL;
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  size_t lp = 0, rp = 0;

  if (!sig_str || !out)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  memset(out, 0, sizeof(*out));

  rc = tokenize(az_span_create_from_str(sig_str), &tl);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* Naive extraction: Name is identifier before LPAREN */
  for (i = 0; i < tl->size; ++i) {
    if (tl->tokens[i].kind == TOKEN_LPAREN) {
      lp = i;
      break;
    }
  }

  /* Need at least name and parens */
  if (lp < 1) {
    rc = CDD_C_ERROR_INVALID_ARGUMENT;
    goto cleanup;
  }

  /* Extract Name (token before lparen, ignoring WS) */
  {
    size_t k = lp - 1;
    while (k > 0 && tl->tokens[k].kind == TOKEN_WHITESPACE)
      k--;
    if (tl->tokens[k].kind == TOKEN_IDENTIFIER) {
      size_t len = tl->tokens[k].length;
      char *n = C_CDD_MALLOC(len + 1);
      if (!n) {
        rc = CDD_C_ERROR_MEMORY;
        goto cleanup;
      }
      memcpy(n, tl->tokens[k].start, len);
      n[len] = '\0';
      out->name = n;
    }
  }

  if (!out->name) {
    rc = CDD_C_ERROR_INVALID_ARGUMENT;
    goto cleanup;
  }

  /* Extract Args between ( and ) */
  rc = token_find_next(tl, lp, tl->size, TOKEN_RPAREN, &rp);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }
  if (rp >= tl->size) {
    rc = CDD_C_ERROR_INVALID_ARGUMENT;
    goto cleanup;
  }

  if (rp > lp + 1) {
    size_t start = lp + 1;
    size_t end = start;

    while (end < rp) {
      size_t seg_end = end;
      while (seg_end < rp && tl->tokens[seg_end].kind != TOKEN_COMMA)
        seg_end++;

      {
        size_t k = seg_end;
        size_t name_idx = 0;
        int found_name = 0;

        while (k > start) {
          k--;
          if (tl->tokens[k].kind == TOKEN_IDENTIFIER) {
            name_idx = k;
            found_name = 1;
            break;
          }
        }

        if (found_name) {
          const struct Token *nt = &tl->tokens[name_idx];
          size_t t_end = name_idx;
          size_t t_len = 0;
          char *t_str;
          size_t m;
          char *n_str = C_CDD_MALLOC(nt->length + 1);
          if (!n_str) {
            rc = CDD_C_ERROR_MEMORY;
            goto cleanup;
          }
          memcpy(n_str, nt->start, nt->length);
          n_str[nt->length] = '\0';

          for (m = start; m < t_end; m++)
            t_len += tl->tokens[m].length;
          for (m = name_idx + 1; m < seg_end; m++)
            t_len += tl->tokens[m].length;

          t_str = C_CDD_MALLOC(t_len + 1);
          if (!t_str) {
            C_CDD_FREE(n_str);
            rc = CDD_C_ERROR_MEMORY;
            goto cleanup;
          }
          {
            char *p = t_str;
            for (m = start; m < t_end; m++) {
              memcpy(p, tl->tokens[m].start, tl->tokens[m].length);
              p += tl->tokens[m].length;
            }
            for (m = name_idx + 1; m < seg_end; m++) {
              memcpy(p, tl->tokens[m].start, tl->tokens[m].length);
              p += tl->tokens[m].length;
            }
            *p = '\0';
          }
          rc = c_cdd_str_trim_trailing_whitespace(t_str);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(n_str);
            C_CDD_FREE(t_str);
            goto cleanup;
          }
          {
            char *tp = t_str;
            while (*tp == ' ' || *tp == '\t')
              tp++;
            if (tp > t_str)
              memmove(t_str, tp, strlen(tp) + 1);
          }

          {
            struct C2OpenAPI_ParsedArg *new_arr = C_CDD_REALLOC(
                out->args,
                (out->n_args + 1) * sizeof(struct C2OpenAPI_ParsedArg));
            if (!new_arr) {
              C_CDD_FREE(n_str);
              C_CDD_FREE(t_str);
              rc = CDD_C_ERROR_MEMORY;
              goto cleanup;
            }
            out->args = new_arr;
            out->args[out->n_args].name = n_str;
            out->args[out->n_args].type = t_str;
            out->n_args++;
          }
        }
      }

      start = seg_end + 1;
      end = start;
    }
  }

  rc = CDD_C_SUCCESS;

cleanup: {
  cdd_c_error_t rc_f1 = token_list_free(tl);
  cdd_c_error_t rc_f2 = CDD_C_SUCCESS;
  if (rc != CDD_C_SUCCESS) {
    rc_f2 = parsed_sig_free(out);
  }
  return cdd_c_keep_err(rc, cdd_c_keep_err(rc_f1, rc_f2));
}
}

/**
 * @brief Frees the memory associated with parsed sig.
 *
 * @param[in,out] sig Parsed signature structure to clean.
 * @return CDD_C_SUCCESS.
 */
cdd_c_error_t free_parsed_sig(struct C2OpenAPI_ParsedSig *sig) {
  size_t i;
  if (!sig)
    return CDD_C_SUCCESS;
  if (sig->name)
    C_CDD_FREE(sig->name);
  if (sig->return_type)
    C_CDD_FREE(sig->return_type);
  if (sig->args) {
    for (i = 0; i < sig->n_args; ++i) {
      C_CDD_FREE(sig->args[i].name);
      C_CDD_FREE(sig->args[i].type);
    }
    C_CDD_FREE(sig->args);
  }
  memset(sig, 0, sizeof(*sig));
  return CDD_C_SUCCESS;
}

/**
 * @brief Infers an HTTP verb and route path from a C client function CST node.
 *
 * @param[in] func_node CST function node to inspect.
 * @param[in] tokens Token list containing the function tokens.
 * @param[out] out_route Output allocated route string (e.g. "GET /pets"), or
 * NULL.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t
c2openapi_infer_client_route(const struct CstNode *func_node,
                             const struct TokenList *tokens, char **out_route) {
  static const char *const k_verbs[][2] = {
      {"HTTP_GET", "GET"},       {"HTTP_POST", "POST"},   {"HTTP_PUT", "PUT"},
      {"HTTP_DELETE", "DELETE"}, {"HTTP_PATCH", "PATCH"},
  };
  size_t k;
  size_t v_idx;
  const char *verb = NULL;
  char *path_str = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (!func_node || !tokens || !out_route) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  *out_route = NULL;

  for (k = func_node->start_token;
       (k < func_node->end_token) & (k < tokens->size); ++k) {
    const struct Token *tok = &tokens->tokens[k];
    if (tok->kind == TOKEN_IDENTIFIER) {
      if (!verb) {
        for (v_idx = 0; v_idx < 5; ++v_idx) {
          int m = 0;
          rc = token_matches_string(tok, k_verbs[v_idx][0], &m);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(path_str);
            return rc;
          }
          if (m) {
            verb = k_verbs[v_idx][1];
            break;
          }
        }
      }
    } else if (tok->kind == TOKEN_STRING_LITERAL) {
      if (!path_str && tok->length >= 3 && tok->start[1] == '/') {
        size_t len = tok->length - 2;
        path_str = (char *)C_CDD_MALLOC(len + 1);
        if (!path_str) {
          return CDD_C_ERROR_MEMORY;
        }
        memcpy(path_str, tok->start + 1, len);
        path_str[len] = '\0';
      }
    }
  }

  if (verb && path_str) {
    size_t r_len;
    char *route;
    r_len = strlen(verb) + 1 + strlen(path_str) + 1;
    route = (char *)C_CDD_MALLOC(r_len);
    if (!route) {
      C_CDD_FREE(path_str);
      return CDD_C_ERROR_MEMORY;
    }
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
    sprintf_s(route, r_len, "%s %s", verb, path_str);
#else
    CDD_SNPRINTF(route, r_len, "%s %s", verb, path_str);
#endif
    C_CDD_FREE(path_str);
    *out_route = route;
    return CDD_C_SUCCESS;
  }
  if (path_str) {
    C_CDD_FREE(path_str);
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Scans a token list for `c_rest_router_add` calls and registers server
 * routes.
 *
 * @param[in] tokens Token list to scan.
 * @param[in,out] spec Target OpenAPI specification.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t
c2openapi_scan_server_routes(const struct TokenList *tokens,
                             struct OpenAPI_Spec *spec) {
  size_t i;
  cdd_c_error_t rc;

  if (!tokens || !spec) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  for (i = 0; i < tokens->size; ++i) {
    if (tokens->tokens[i].kind == TOKEN_IDENTIFIER) {
      int matches = 0;
      rc = token_matches_string(&tokens->tokens[i], "c_rest_router_add",
                                &matches);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (matches) {
        size_t j = i + 1;
        char verb_str[16];
        char path_str[256];
        char handler_str[128];
        char route_str[300];
        int arg_idx = 0;

        verb_str[0] = '\0';
        path_str[0] = '\0';
        handler_str[0] = '\0';

        while (j < tokens->size && tokens->tokens[j].kind != TOKEN_LPAREN) {
          j++;
        }
        if (j < tokens->size) {
          j++;
          while (j < tokens->size &&
                 !((tokens->tokens[j].kind == TOKEN_RPAREN) |
                   (tokens->tokens[j].kind == TOKEN_SEMICOLON))) {
            if (tokens->tokens[j].kind == TOKEN_COMMA) {
              arg_idx++;
            } else if (arg_idx == 1 &&
                       tokens->tokens[j].kind == TOKEN_STRING_LITERAL) {
              size_t len = tokens->tokens[j].length - 2;
              if (len > 0 && len < sizeof(verb_str)) {
                memcpy(verb_str, tokens->tokens[j].start + 1, len);
                verb_str[len] = '\0';
              }
            } else if (arg_idx == 2 &&
                       tokens->tokens[j].kind == TOKEN_STRING_LITERAL) {
              size_t len = tokens->tokens[j].length - 2;
              if ((len > 0) & (len < sizeof(path_str))) {
                memcpy(path_str, tokens->tokens[j].start + 1, len);
                path_str[len] = '\0';
              }
            } else if (arg_idx == 3 &&
                       tokens->tokens[j].kind == TOKEN_IDENTIFIER) {
              size_t len = tokens->tokens[j].length;
              if (len < sizeof(handler_str)) {
                memcpy(handler_str, tokens->tokens[j].start, len);
                handler_str[len] = '\0';
              }
            }
            j++;
          }
        }

        if (verb_str[0] && path_str[0]) {
          struct OpenAPI_Operation op;
          const char *op_id = handler_str;
          memset(&op, 0, sizeof(op));
          if (strncmp(op_id, "handle_", 7) == 0) {
            op_id += 7;
          }
          if (op_id[0]) {
            rc = c_cdd_strdup(op_id, &op.operation_id);
            if (rc != CDD_C_SUCCESS) {
              return rc;
            }
          }
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
          sprintf_s(route_str, sizeof(route_str), "%s %s", verb_str, path_str);
#else
          CDD_SNPRINTF(route_str, sizeof(route_str), "%s %s", verb_str,
                       path_str);
#endif
          rc = openapi_aggregator_add_operation(spec, route_str, &op);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(op.operation_id);
            return rc;
          }
          C_CDD_FREE(op.operation_id);
        }
      }
    }
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Scans a token list for `render_<op>_view` identifiers and registers
 * GUI routes.
 *
 * @param[in] tokens Token list to scan.
 * @param[in,out] spec Target OpenAPI specification.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t c2openapi_scan_gui_views(const struct TokenList *tokens,
                                              struct OpenAPI_Spec *spec) {
  size_t i;
  cdd_c_error_t rc;

  if (!tokens || !spec) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  for (i = 0; i < tokens->size; ++i) {
    if (tokens->tokens[i].kind == TOKEN_IDENTIFIER) {
      const char *ident = (const char *)tokens->tokens[i].start;
      size_t len = tokens->tokens[i].length;
      if (len > 12 && strncmp(ident, "render_", 7) == 0 &&
          strncmp(ident + len - 5, "_view", 5) == 0) {
        size_t op_len = len - 12;
        char op_id[128];
        char route_str[256];
        struct OpenAPI_Operation op;

        if (op_len < sizeof(op_id)) {
          memcpy(op_id, ident + 7, op_len);
          op_id[op_len] = '\0';

          memset(&op, 0, sizeof(op));
          rc = c_cdd_strdup(op_id, &op.operation_id);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
          sprintf_s(route_str, sizeof(route_str), "GET /gui/%s", op_id);
#else
          CDD_SNPRINTF(route_str, sizeof(route_str), "GET /gui/%s", op_id);
#endif
          rc = openapi_aggregator_add_operation(spec, route_str, &op);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(op.operation_id);
            return rc;
          }
          C_CDD_FREE(op.operation_id);
        }
      }
    }
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Scans a token list for MCP `tool_obj` registrations and adds them to
 * the OpenAPI specification.
 *
 * @param[in] tokens Token list to scan.
 * @param[in,out] spec Target OpenAPI specification.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
static cdd_c_error_t c2openapi_scan_mcp_tools(const struct TokenList *tokens,
                                              struct OpenAPI_Spec *spec) {
  size_t i;
  cdd_c_error_t rc;

  if (!tokens || !spec) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  for (i = 0; i < tokens->size; ++i) {
    if (tokens->tokens[i].kind == TOKEN_IDENTIFIER) {
      int is_tool_obj = 0;
      rc = token_matches_string(&tokens->tokens[i], "tool_obj", &is_tool_obj);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_tool_obj && i + 4 < tokens->size &&
          tokens->tokens[i + 1].kind == TOKEN_COMMA &&
          tokens->tokens[i + 2].kind == TOKEN_STRING_LITERAL &&
          tokens->tokens[i + 3].kind == TOKEN_COMMA &&
          tokens->tokens[i + 4].kind == TOKEN_STRING_LITERAL) {
        const struct Token *key_tok = &tokens->tokens[i + 2];
        const struct Token *val_tok = &tokens->tokens[i + 4];
        if (key_tok->length == 6 &&
            strncmp((const char *)key_tok->start, "\"name\"", 6) == 0 &&
            val_tok->length > 2 && val_tok->length - 2 < 128) {
          char op_id[128];
          char route_str[160];
          struct OpenAPI_Operation op;
          size_t name_len = val_tok->length - 2;
          memcpy(op_id, val_tok->start + 1, name_len);
          op_id[name_len] = '\0';
          memset(&op, 0, sizeof(op));
          rc = c_cdd_strdup(op_id, &op.operation_id);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
          sprintf_s(route_str, sizeof(route_str), "POST /mcp/tools/%s", op_id);
#else
          CDD_SNPRINTF(route_str, sizeof(route_str), "POST /mcp/tools/%s",
                       op_id);
#endif
          rc = openapi_aggregator_add_operation(spec, route_str, &op);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(op.operation_id);
            return rc;
          }
          C_CDD_FREE(op.operation_id);
        }
      }
    }
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a single C source/header file and extracts schemas and route
 * operations.
 *
 * @param[in] path Path to the C source or header file.
 * @param[in,out] spec Target OpenAPI specification to populate.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t process_file(const char *path, struct OpenAPI_Spec *spec) {
  char *content = NULL;
  size_t sz = 0;
  struct TokenList *tokens = NULL;
  struct CstNodeList cst = {0};
  struct DocMetadata meta;
  struct C2OpenAPI_ParsedSig psig;
  struct OpenAPI_Operation op;
  int *comment_used = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  size_t i;

  if (!path || !spec)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  memset(&meta, 0, sizeof(meta));
  memset(&psig, 0, sizeof(psig));
  memset(&op, 0, sizeof(op));

  /* 1. Register Types (Structs/Enums) */
  {
    struct TypeDefList types;
    cdd_c_error_t rc_tf;
    rc = type_def_list_init(&types);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_inspector_scan_file_types(path, &types);
    if (rc != CDD_C_SUCCESS) {
      rc_tf = type_def_list_free(&types);
      return cdd_c_keep_err(rc, rc_tf);
    }
    rc = c2openapi_register_types(spec, &types);
    if (rc != CDD_C_SUCCESS) {
      rc_tf = type_def_list_free(&types);
      return cdd_c_keep_err(rc, rc_tf);
    }
    rc_free = CDD_C_FIRST_ERR(rc_free, type_def_list_free(&types));
  }

  /* 2. Parse Code for Functions & Docs */
  rc = read_to_file(path, "r", &content, &sz);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, rc_free);
  }

  rc = tokenize(az_span_create_from_str(content), &tokens);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(content);
    return cdd_c_keep_err(rc, rc_free);
  }

  rc = parse_tokens(tokens, &cst);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  if (cst.size > 0) {
    comment_used = (int *)C_CDD_CALLOC(cst.size, sizeof(int));
    if (!comment_used) {
      rc = CDD_C_ERROR_MEMORY;
      goto cleanup;
    }
  }

  for (i = 0; i < cst.size; ++i) {
    if (cst.nodes[i].kind == CST_NODE_FUNCTION) {
      struct CstNode *func_node = &cst.nodes[i];
      struct CstNode *doc_node = NULL;
      size_t doc_index = 0;

      if (i > 0 && cst.nodes[i - 1].kind == CST_NODE_COMMENT) {
        doc_node = &cst.nodes[i - 1];
        doc_index = i - 1;
      }

      rc = doc_metadata_init(&meta);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }

      if (doc_node) {
        char *doc_text = C_CDD_MALLOC(doc_node->length + 1);
        if (!doc_text) {
          rc = CDD_C_ERROR_MEMORY;
          goto cleanup;
        }
        memcpy(doc_text, doc_node->start, doc_node->length);
        doc_text[doc_node->length] = '\0';

        rc = doc_parse_block(doc_text, &meta);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(doc_text);
          goto cleanup;
        }
        C_CDD_FREE(doc_text);

        rc = apply_all_doc_meta(spec, &meta);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        comment_used[doc_index] = 1;
      }

      if (!meta.route) {
        rc = c2openapi_infer_client_route(func_node, tokens, &meta.route);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      }

      if (meta.route) {
        size_t sig_len = func_node->length;
        char *sig_raw = (char *)C_CDD_MALLOC(sig_len + 1);
        const uint8_t *brace = memchr(func_node->start, '{', sig_len);
        size_t effective_len;
        struct OpBuilderContext ctx;

        if (!sig_raw) {
          rc = CDD_C_ERROR_MEMORY;
          goto cleanup;
        }
        effective_len = (size_t)(brace - func_node->start);
        memcpy(sig_raw, func_node->start, effective_len);
        sig_raw[effective_len] = '\0';

        rc = parse_c_signature_string(sig_raw, &psig);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(sig_raw);
          goto cleanup;
        }
        C_CDD_FREE(sig_raw);

        ctx.sig = &psig;
        ctx.doc = &meta;
        ctx.func_name = psig.name;

        rc = c2openapi_build_operation(&ctx, &op);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }

        if (meta.is_webhook) {
          rc = openapi_aggregator_add_webhook_operation(spec, meta.route, &op);
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
        } else {
          rc = openapi_aggregator_add_operation(spec, meta.route, &op);
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
        }
        memset(&op, 0, sizeof(op));
        rc_free = CDD_C_FIRST_ERR(rc_free, parsed_sig_free(&psig));
      }

      rc_free = CDD_C_FIRST_ERR(rc_free, doc_metadata_free(&meta));
    }
  }

  /* Parse standalone comment blocks for global metadata. */
  if (comment_used) {
    for (i = 0; i < cst.size; ++i) {
      if (cst.nodes[i].kind == CST_NODE_COMMENT && !comment_used[i]) {
        char *doc_text = C_CDD_MALLOC(cst.nodes[i].length + 1);
        if (!doc_text) {
          rc = CDD_C_ERROR_MEMORY;
          goto cleanup;
        }
        memcpy(doc_text, cst.nodes[i].start, cst.nodes[i].length);
        doc_text[cst.nodes[i].length] = '\0';

        rc = doc_metadata_init(&meta);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(doc_text);
          goto cleanup;
        }
        rc = doc_parse_block(doc_text, &meta);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(doc_text);
          goto cleanup;
        }
        C_CDD_FREE(doc_text);
        rc = apply_all_doc_meta(spec, &meta);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        rc_free = CDD_C_FIRST_ERR(rc_free, doc_metadata_free(&meta));
      }
    }
  }

  /* Scan for server router registrations */
  rc = c2openapi_scan_server_routes(tokens, spec);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  /* Scan for client GUI views */
  rc = c2openapi_scan_gui_views(tokens, spec);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  /* Scan for MCP tool definitions if no routes were registered yet */
  if (spec->n_paths == 0) {
    rc = c2openapi_scan_mcp_tools(tokens, spec);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
  }

  rc = CDD_C_SUCCESS;

cleanup: {
  cdd_c_error_t rc_f1 = cli_operation_free(&op);
  cdd_c_error_t rc_f2 = parsed_sig_free(&psig);
  cdd_c_error_t rc_f3 = doc_metadata_free(&meta);
  cdd_c_error_t rc_f4 = cst_node_list_free(&cst);
  cdd_c_error_t rc_f5 = token_list_free(tokens);
  C_CDD_FREE(content);
  C_CDD_FREE(comment_used);
  return cdd_c_keep_err(
      rc,
      cdd_c_keep_err(
          rc_free,
          cdd_c_keep_err(
              rc_f1, cdd_c_keep_err(
                         rc_f2, cdd_c_keep_err(
                                    rc_f3, cdd_c_keep_err(rc_f4, rc_f5))))));
}
}

/**
 * @brief Directory traversal callback that processes C source and header files
 * for c2openapi.
 *
 * @param[in] path File path encountered during traversal.
 * @param[in,out] user_data Pointer to target `OpenAPI_Spec` structure.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t walker_cb(const char *path, void *user_data) {
  struct OpenAPI_Spec *spec = (struct OpenAPI_Spec *)user_data;
  if (!path || !user_data)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  {
    int is_src = 0;
    cdd_c_error_t rc_s = is_source_file(path, &is_src);
    if (!is_src)
      return rc_s;
  }
  printf("Scanning: %s\n", path);
  {

    cdd_c_error_t rc = process_file(path, spec);

    if (rc == CDD_C_ERROR_MEMORY)
      return rc;
    if (rc != CDD_C_SUCCESS) {
      fprintf(stderr, "Warning: Failed to process %s (error %d), skipping.\n",
              path, rc);
    }
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Loads an existing base OpenAPI JSON file to merge extracted C routes
 * into.
 *
 * @param[in] path Path to the base OpenAPI JSON file.
 * @param[out] spec Target OpenAPI specification to populate.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
cdd_c_error_t load_base_spec(const char *path, struct OpenAPI_Spec *spec) {
  JSON_Value *root = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free;

  if (!path || !spec)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = cdd_json_parse_file(path, &root);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = openapi_load_from_json(root, spec);
  if (rc != CDD_C_SUCCESS) {
    rc_free = cdd_json_value_free(root);
    return cdd_c_keep_err(rc, rc_free);
  }
  return cdd_json_value_free(root);
}

/**
 * @brief Generates an OpenAPI specification from C source code using a typed
 * configuration struct.
 *
 * @param[in] config Configuration struct.
 * @return CDD_C_SUCCESS on success, or error code.
 */
C_CDD_EXPORT cdd_c_error_t
c2openapi_generate(const cdd_to_openapi_config_t *config) {
  struct OpenAPI_Spec spec;
  const char *src_dir;
  const char *out_file;
  const char *base_file;
  const char *self_uri;
  const char *dialect_uri;
  char *json = NULL;
  cdd_c_error_t rc;

  if (!config || !config->input || !config->output) {
    fprintf(stderr, "Usage: c2openapi [--base <openapi.json>] "
                    "[--self <uri>] "
                    "[--dialect <uri>] "
                    "<src_dir> <out.json>\n");
    return CDD_C_ERROR_UNKNOWN;
  }

  src_dir = config->input;
  out_file = config->output;
  base_file = config->base_file;
  self_uri = config->self_uri;
  dialect_uri = config->dialect_uri;

  rc = openapi_spec_init(&spec);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (base_file) {
    rc = load_base_spec(base_file, &spec);
    if (rc != CDD_C_SUCCESS) {
      fprintf(stderr, "Failed to load base OpenAPI spec %s: %d\n", base_file,
              rc);
      goto cleanup;
    }
  }

  if (self_uri && *self_uri) {
    C_CDD_FREE(spec.self_uri);
    spec.self_uri = NULL;
    rc = c_cdd_strdup(self_uri, &spec.self_uri);
    if (rc != CDD_C_SUCCESS) {
      fprintf(stderr, "Failed to set $self URI\n");
      goto cleanup;
    }
  }
  if (dialect_uri && *dialect_uri) {
    C_CDD_FREE(spec.json_schema_dialect);
    spec.json_schema_dialect = NULL;
    rc = c_cdd_strdup(dialect_uri, &spec.json_schema_dialect);
    if (rc != CDD_C_SUCCESS) {
      fprintf(stderr, "Failed to set jsonSchemaDialect\n");
      goto cleanup;
    }
  }

  /* 1. Walk & Process */
  rc = walk_directory(src_dir, walker_cb, &spec);
  if (rc != CDD_C_SUCCESS) {
    fprintf(stderr, "Error walking directory %s: %d\n", src_dir, rc);
    goto cleanup;
  }

  /* Derive top-level tags from operation tags */
  rc = collect_spec_tags(&spec);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  /* 2. Write */
  rc = openapi_write_spec_to_json(&spec, &json);
  if (rc != CDD_C_SUCCESS) {
    fprintf(stderr, "Error serializing spec: %d\n", rc);
    goto cleanup;
  }

  rc = fs_write_to_file(out_file, json);
  if (rc != CDD_C_SUCCESS) {
    fprintf(stderr, "Failed to write %s\n", out_file);
    goto cleanup;
  }
  printf("Written %s\n", out_file);
  rc = CDD_C_SUCCESS;

cleanup: {
  cdd_c_error_t rc_free = openapi_spec_free(&spec);
  C_CDD_FREE(json);
  return cdd_c_keep_err(rc, rc_free);
}
}

/**
 * @brief Main CLI entry point for c2openapi command.
 *
 * @param[in] argc Argument count.
 * @param[in] argv Argument vector.
 * @return CDD_C_SUCCESS on success, or error code.
 */
C_CDD_EXPORT cdd_c_error_t c2openapi_cli_main(int argc, char **argv) {
  cdd_to_openapi_config_t cfg;
  int first_unk = -1;
  cdd_c_error_t rc;

  memset(&cfg, 0, sizeof(cfg));

  if (!argv || argc < 3) {
    fprintf(stderr, "Usage: c2openapi [--base <openapi.json>] "
                    "[--self <uri>] "
                    "[--dialect <uri>] "
                    "<src_dir> <out.json>\n");
    return CDD_C_ERROR_UNKNOWN;
  }

  rc = cdd_cli_parse_reflected_argv(
      argc, argv, 1, &cdd_to_openapi_config_type_info, &cfg, NULL, &first_unk);
  if (rc != CDD_C_SUCCESS) {
    fprintf(stderr, "Usage: c2openapi [--base <openapi.json>] "
                    "[--self <uri>] "
                    "[--dialect <uri>] "
                    "<src_dir> <out.json>\n");
    return rc;
  }
  if (!cfg.output) {
    fprintf(stderr, "Usage: c2openapi [--base <openapi.json>] "
                    "[--self <uri>] "
                    "[--dialect <uri>] "
                    "<src_dir> <out.json>\n");
    return CDD_C_ERROR_UNKNOWN;
  }

  return c2openapi_generate(&cfg);
}

/**
 * @brief Main CLI entry point for to_docs_json command.
 *
 * @param[in] argc Argument count.
 * @param[in] argv Argument vector.
 * @return CDD_C_SUCCESS on success, or error code.
 */
C_CDD_EXPORT cdd_c_error_t to_docs_json_cli_main(int argc, char **argv) {
  cdd_docs_json_config_t cfg;
  const char *env_val;
  int is_help = 0;
  cdd_c_error_t rc;

  memset(&cfg, 0, sizeof(cfg));
  env_val = getenv("CDD_INPUT");
  cfg.input = env_val ? env_val : getenv("INPUT_FILE");
  env_val = getenv("CDD_OUTPUT");
  cfg.output = env_val ? env_val : getenv("OUT_FILE");
  cfg.no_imports = getenv("CDD_NO_IMPORTS") ? 1 : 0;
  cfg.no_wrapping = getenv("CDD_NO_WRAPPING") ? 1 : 0;

  rc = cdd_cli_parse_reflected_argv(
      argc, argv, 1, &cdd_docs_json_config_type_info, &cfg, &is_help, NULL);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_help) {
    puts("Usage: cdd-c to_docs_json [args]");
    puts("");
    puts("Options:");
    puts("  -i, --input <spec.json>   Input OpenAPI spec file");
    puts("  -o, --output <docs.json>  Output docs JSON file (default: "
         "stdout)");
    puts("  --no-imports              Omit #include statements from "
         "generated snippets");
    puts("  --no-wrapping             Omit main() wrapper from generated "
         "snippets");
    return CDD_C_SUCCESS;
  }

  return cdd_generate_docs_json(&cfg);
}

/**
 * @brief Main CLI entry point for generate_bindings command.
 *
 * @param[in] argc Argument count.
 * @param[in] argv Argument vector.
 * @return CDD_C_SUCCESS on success, or error code.
 */
C_CDD_EXPORT cdd_c_error_t generate_bindings_cli_main(int argc, char **argv) {
  cdd_generate_bindings_config_t config = {0};
  int is_help = 0;
  cdd_c_error_t rc;

  rc = cdd_cli_parse_reflected_argv(argc, argv, 1,
                                    &cdd_generate_bindings_config_type_info,
                                    &config, &is_help, NULL);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_help) {
    puts("Usage: cdd-c bind [OPTIONS]\n\n"
         "Options:\n"
         "  -i, --input <file|dir>    Input C header/source "
         "or directory\n"
         "  -o, --output-dir <dir>    Output directory for "
         "bindings\n"
         "  -l, --lang <langs>        Comma-separated list "
         "of languages or "
         "'*' "
         "(e.g., python,rust)");
    puts("  -n, --lib-name <name>     Name of the shared "
         "library (e.g., "
         "sqlite3)\n"
         "  -m, --module-name <name>  Name of the generated "
         "namespace/module\n"
         "  --skip-static             Skip static inline "
         "functions\n"
         "  --opaque-pointers         Treat unknown structs "
         "as void* "
         "(opaque)\n"
         "  -r, --recursive           Recursively extract "
         "included headers\n"
         "  --generate-tests          Generate basic "
         "sanity-check tests\n"
         "  -h, --help                Show this help "
         "message");
    return CDD_C_SUCCESS;
  }

  if (!config.input || !config.output_dir || !config.target_langs) {
    fprintf(stderr, "Error: --input, --output-dir, and --lang "
                    "are required.\n");
    return CDD_C_ERROR_UNKNOWN;
  }

  rc = cdd_generate_bindings(&config);
  if (rc != CDD_C_SUCCESS) {
    fprintf(stderr, "Error: Binding generation failed with code %d\n", rc);
    return rc;
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Reserves and zero-initializes a new defined schema slot in `spec`.
 *
 * Resizes `defined_schema_names`, `defined_schemas`, and any active optional
 * parallel arrays (`defined_schema_ids`, `defined_schema_anchors`,
 * `defined_schema_dynamic_anchors`) to `spec->n_defined_schemas + 1` using
 * temporary pointers so existing buffers are never lost on OOM. Does not
 * increment `spec->n_defined_schemas` until the caller finishes populating
 * the reserved slot.
 *
 * @param[in,out] spec OpenAPI specification to grow.
 * @param[out] out_idx Output index of the newly reserved slot.
 * @return CDD_C_SUCCESS on success, or CDD_C_ERROR_MEMORY on OOM.
 */
static cdd_c_error_t reserve_defined_schema_slot(struct OpenAPI_Spec *spec,
                                                 size_t *out_idx) {
  size_t new_idx = spec->n_defined_schemas;
  size_t new_count = new_idx + 1;
  char **new_names;
  struct StructFields *new_schemas;

  new_names = (char **)C_CDD_REALLOC(spec->defined_schema_names,
                                     new_count * sizeof(char *));
  if (!new_names)
    return CDD_C_ERROR_MEMORY;
  spec->defined_schema_names = new_names;

  new_schemas = (struct StructFields *)C_CDD_REALLOC(
      spec->defined_schemas, new_count * sizeof(struct StructFields));
  if (!new_schemas)
    return CDD_C_ERROR_MEMORY;
  spec->defined_schemas = new_schemas;

  if (spec->defined_schema_ids) {
    char **new_ids = (char **)C_CDD_REALLOC(spec->defined_schema_ids,
                                            new_count * sizeof(char *));
    if (!new_ids)
      return CDD_C_ERROR_MEMORY;
    spec->defined_schema_ids = new_ids;
    spec->defined_schema_ids[new_idx] = NULL;
  }
  if (spec->defined_schema_anchors) {
    char **new_anchors = (char **)C_CDD_REALLOC(spec->defined_schema_anchors,
                                                new_count * sizeof(char *));
    if (!new_anchors)
      return CDD_C_ERROR_MEMORY;
    spec->defined_schema_anchors = new_anchors;
    spec->defined_schema_anchors[new_idx] = NULL;
  }
  if (spec->defined_schema_dynamic_anchors) {
    char **new_dyn = (char **)C_CDD_REALLOC(
        spec->defined_schema_dynamic_anchors, new_count * sizeof(char *));
    if (!new_dyn)
      return CDD_C_ERROR_MEMORY;
    spec->defined_schema_dynamic_anchors = new_dyn;
    spec->defined_schema_dynamic_anchors[new_idx] = NULL;
  }

  spec->defined_schema_names[new_idx] = NULL;
  memset(&spec->defined_schemas[new_idx], 0, sizeof(struct StructFields));
  *out_idx = new_idx;
  return CDD_C_SUCCESS;
}

/**
 * @brief Registers parsed C types into an OpenAPI specification schemas list.
 *
 * @param[in,out] spec OpenAPI specification to populate.
 * @param[in] types List of parsed C type definitions.
 * @return CDD_C_SUCCESS on success, or error code.
 */
C_CDD_EXPORT cdd_c_error_t c2openapi_register_types(
    struct OpenAPI_Spec *spec, const struct TypeDefList *types) {
  size_t i, j;
  size_t new_idx = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!spec || !types)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  for (i = 0; i < types->size; i++) {
    const struct TypeDefinition *def = &types->items[i];

    /* Skip duplicates */
    int is_duplicate = 0;
    for (j = 0; j < spec->n_defined_schemas; j++) {
      if (strcmp(spec->defined_schema_names[j], def->name) == 0) {
        is_duplicate = 1;
        break;
      }
    }
    if (is_duplicate)
      continue;

    if (def->kind == KIND_STRUCT && def->name && def->details.struct_fields) {
      rc = reserve_defined_schema_slot(spec, &new_idx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      spec->defined_schema_names[new_idx] = C_CDD_STRDUP(def->name);
      if (!spec->defined_schema_names[new_idx]) {
        rc = CDD_C_ERROR_MEMORY;
        goto slot_cleanup;
      }

      rc = struct_fields_init(&spec->defined_schemas[new_idx]);
      if (rc != CDD_C_SUCCESS)
        goto slot_cleanup;
      for (j = 0; j < def->details.struct_fields->size; j++) {
        struct StructField *f = &def->details.struct_fields->fields[j];
        struct StructField *new_f;
        size_t k;
        rc = struct_fields_add(&spec->defined_schemas[new_idx], f->name,
                               f->type, f->ref, f->default_val, f->bit_width);
        if (rc != CDD_C_SUCCESS)
          goto slot_cleanup;

        new_f = &spec->defined_schemas[new_idx]
                     .fields[spec->defined_schemas[new_idx].size - 1];
        if (f->n_type_union > 0) {
          new_f->type_union =
              (char **)C_CDD_CALLOC(f->n_type_union, sizeof(char *));
          if (!new_f->type_union) {
            rc = CDD_C_ERROR_MEMORY;
            goto slot_cleanup;
          }
          new_f->n_type_union = f->n_type_union;
          for (k = 0; k < f->n_type_union; k++) {
            new_f->type_union[k] = C_CDD_STRDUP(f->type_union[k]);
            if (!new_f->type_union[k]) {
              rc = CDD_C_ERROR_MEMORY;
              goto slot_cleanup;
            }
          }
        }
        if (f->n_items_type_union > 0) {
          new_f->items_type_union =
              (char **)C_CDD_CALLOC(f->n_items_type_union, sizeof(char *));
          if (!new_f->items_type_union) {
            rc = CDD_C_ERROR_MEMORY;
            goto slot_cleanup;
          }
          new_f->n_items_type_union = f->n_items_type_union;
          for (k = 0; k < f->n_items_type_union; k++) {
            new_f->items_type_union[k] = C_CDD_STRDUP(f->items_type_union[k]);
            if (!new_f->items_type_union[k]) {
              rc = CDD_C_ERROR_MEMORY;
              goto slot_cleanup;
            }
          }
        }
      }
      spec->n_defined_schemas++;
    } else if (def->kind == KIND_ENUM && def->name &&
               def->details.enum_members) {
      rc = reserve_defined_schema_slot(spec, &new_idx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      spec->defined_schema_names[new_idx] = C_CDD_STRDUP(def->name);
      if (!spec->defined_schema_names[new_idx]) {
        rc = CDD_C_ERROR_MEMORY;
        goto slot_cleanup;
      }

      rc = struct_fields_init(&spec->defined_schemas[new_idx]);
      if (rc != CDD_C_SUCCESS)
        goto slot_cleanup;
      spec->defined_schemas[new_idx].is_enum = 1;
      rc = enum_members_init(&spec->defined_schemas[new_idx].enum_members);
      if (rc != CDD_C_SUCCESS)
        goto slot_cleanup;
      for (j = 0; j < def->details.enum_members->size; j++) {
        rc = enum_members_add(&spec->defined_schemas[new_idx].enum_members,
                              def->details.enum_members->members[j]);
        if (rc != CDD_C_SUCCESS)
          goto slot_cleanup;
      }
      spec->n_defined_schemas++;
    }
  }
  return CDD_C_SUCCESS;

slot_cleanup:
  C_CDD_FREE(spec->defined_schema_names[new_idx]);
  spec->defined_schema_names[new_idx] = NULL;
  return cdd_c_keep_err(rc,
                        struct_fields_free(&spec->defined_schemas[new_idx]));
}

/**
 * @brief Sets custom JSON memory allocation functions in the library.
 *
 * @param[in] malloc_fun Custom memory allocation function.
 * @param[in] free_fun Custom memory deallocation function.
 * @return CDD_C_SUCCESS on success.
 */
C_CDD_EXPORT cdd_c_error_t c2openapi_set_json_allocators(
    void *(*malloc_fun)(size_t), void (*free_fun)(void *)) {
  return cdd_json_set_allocation_functions(malloc_fun, free_fun);
}

#ifdef CDD_BUILD_TESTS
C_CDD_EXPORT cdd_c_error_t cdd_test_c2openapi_infer_client_route(
    const struct CstNode *func_node, const struct TokenList *tokens,
    char **out_route) {
  return c2openapi_infer_client_route(func_node, tokens, out_route);
}

C_CDD_EXPORT cdd_c_error_t cdd_test_c2openapi_scan_server_routes(
    const struct TokenList *tokens, struct OpenAPI_Spec *spec) {
  return c2openapi_scan_server_routes(tokens, spec);
}

C_CDD_EXPORT cdd_c_error_t cdd_test_c2openapi_scan_gui_views(
    const struct TokenList *tokens, struct OpenAPI_Spec *spec) {
  return c2openapi_scan_gui_views(tokens, spec);
}

/**
 * @brief Helper function cdd_test_c2openapi_scan_mcp_tools.
 *
 * @param[in] tokens Token list to scan for MCP tool registrations.
 * @param[in,out] spec Target OpenAPI specification.
 * @return CDD_C_SUCCESS on success, error code on failure.
 */
C_CDD_EXPORT cdd_c_error_t cdd_test_c2openapi_scan_mcp_tools(
    const struct TokenList *tokens, struct OpenAPI_Spec *spec) {
  return c2openapi_scan_mcp_tools(tokens, spec);
}
#endif /* CDD_BUILD_TESTS */
