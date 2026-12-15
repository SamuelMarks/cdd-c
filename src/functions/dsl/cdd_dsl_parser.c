/**
 * @file cdd_dsl_parser.c
 * @brief CDD FFI Domain-Specific Language (DSL) parser.
 */
/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "dsl/cdd_dsl_parser.h"
#include "c_cdd/memory.h"
#include "../ffi/cdd_ffi_ir_internal.h"
#include "c_cdd/safe_crt.h"
#include "functions/ffi/cdd_ffi_ir_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/**
 * @brief Internal state for the CDD DSL recursive-descent parser.
 */
typedef struct {
  const cdd_dsl_token_list_t *tokens; /**< Input token stream */
  size_t current;                     /**< Current token index */
  cdd_ffi_trivia_t *pending_trivia;   /**< Accumulated leading trivia list */
} parser_state_t;

/**
 * @brief Peeks at the raw token at `state->current` without consuming trivia.
 *
 * @param[in] state Current parser state.
 * @param[out] out_tok Pointer to receive the current DSL token.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t peek_raw(const parser_state_t *state,
                              cdd_dsl_token_t *out_tok) {
#ifdef CDD_BUILD_TESTS
  extern C_CDD_EXPORT int g_ffi_extractor_alloc_fail;
  if (g_ffi_extractor_alloc_fail && --g_ffi_extractor_alloc_fail == 0)
    return CDD_C_ERROR_MEMORY;
#endif
  if (state->current >= state->tokens->count) {
    *out_tok = state->tokens->tokens[state->tokens->count - 1];
    return CDD_C_SUCCESS;
  }
  *out_tok = state->tokens->tokens[state->current];
  return CDD_C_SUCCESS;
}

static cdd_c_error_t collect_trivia(parser_state_t *state);

/**
 * @brief Collects any pending trivia and peeks at the next non-trivia DSL
 * token.
 *
 * @param[in,out] state Current parser state.
 * @param[out] out_tok Pointer to receive the peeked DSL token.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t peek(parser_state_t *state, cdd_dsl_token_t *out_tok) {
  cdd_c_error_t rc;
  rc = collect_trivia(state);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return peek_raw(state, out_tok);
}

/**
 * @brief Consumes and returns the raw token at `state->current` without
 * collecting trivia.
 *
 * @param[in,out] state Current parser state.
 * @param[out] out_tok Pointer to receive the consumed DSL token.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t advance_raw(parser_state_t *state,
                                 cdd_dsl_token_t *out_tok) {
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  extern C_CDD_EXPORT int g_ffi_extractor_alloc_fail;
  if (g_ffi_extractor_alloc_fail && --g_ffi_extractor_alloc_fail == 0)
    return CDD_C_ERROR_MEMORY;
#endif
  rc = peek_raw(state, out_tok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  state->current++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Consumes and returns the current DSL token, advancing the cursor.
 *
 * @param[in,out] state Current parser state.
 * @param[out] out_tok Pointer to receive the consumed DSL token.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t advance(parser_state_t *state, cdd_dsl_token_t *out_tok) {
  cdd_c_error_t rc;
  rc = peek_raw(state, out_tok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  state->current++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if the next non-trivia token matches `kind` and consumes it if
 * so.
 *
 * @param[in,out] state Current parser state.
 * @param[in] kind Expected token kind to match.
 * @param[out] out_match Pointer to receive 1 if matched and consumed, 0
 * otherwise.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t match(parser_state_t *state, cdd_dsl_token_kind_t kind,
                           int *out_match) {
  cdd_dsl_token_t tok;
  cdd_c_error_t rc;
  rc = peek(state, &tok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (tok.kind == kind) {
    cdd_dsl_token_t advanced;
    rc = advance_raw(state, &advanced);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_match = 1;
    return CDD_C_SUCCESS;
  }
  *out_match = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Consumes consecutive whitespace, comment, and escape trivia tokens
 * into `state->pending_trivia`.
 *
 * @param[in,out] state Current parser state.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t collect_trivia(parser_state_t *state) {
  cdd_dsl_token_t tok;
  cdd_c_error_t rc;
  rc = peek_raw(state, &tok);
  if (rc != CDD_C_SUCCESS)
    return rc;

  while (tok.kind == CDD_DSL_TOKEN_WHITESPACE ||
         tok.kind == CDD_DSL_TOKEN_COMMENT_LINE ||
         tok.kind == CDD_DSL_TOKEN_COMMENT_BLOCK ||
         tok.kind == CDD_DSL_TOKEN_ESCAPE_WS ||
         tok.kind == CDD_DSL_TOKEN_ESCAPE_COMMENT) {
    cdd_ffi_trivia_t *node;
    cdd_dsl_token_t advanced;
    rc = advance_raw(state, &advanced);
    if (rc != CDD_C_SUCCESS)
      return rc;

    node = (cdd_ffi_trivia_t *)CDD_CALLOC(1, sizeof(cdd_ffi_trivia_t));
    if (!node)
      return CDD_C_ERROR_MEMORY;

    if (tok.kind == CDD_DSL_TOKEN_WHITESPACE ||
        tok.kind == CDD_DSL_TOKEN_ESCAPE_WS) {
      node->kind = CDD_FFI_TRIVIA_WHITESPACE;
    } else if (tok.kind == CDD_DSL_TOKEN_COMMENT_LINE) {
      node->kind = CDD_FFI_TRIVIA_COMMENT_LINE;
    } else {
      node->kind = CDD_FFI_TRIVIA_COMMENT_BLOCK;
    }

    if (tok.kind == CDD_DSL_TOKEN_ESCAPE_WS ||
        tok.kind == CDD_DSL_TOKEN_ESCAPE_COMMENT) {
      cdd_dsl_token_t p_tok;
      rc = peek(state, &p_tok);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(node);
        return rc;
      }
      if (p_tok.kind == CDD_DSL_TOKEN_STRING) {
        cdd_dsl_token_t s;
        rc = advance_raw(state, &s);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(node);
          return rc;
        }
        if (s.length >= 2) {
          node->text = (char *)CDD_CALLOC(1, s.length - 1);
          if (!node->text) {
            C_CDD_FREE(node);
            return CDD_C_ERROR_MEMORY;
          }
          memcpy(node->text, s.text_copy + 1, s.length - 2);
        }
      }
    } else {
      node->text = CDD_STRDUP(tok.text_copy);
      if (!node->text) {
        C_CDD_FREE(node);
        return CDD_C_ERROR_MEMORY;
      }
    }

    if (!state->pending_trivia) {
      state->pending_trivia = node;
    } else {
      cdd_ffi_trivia_t *tail = state->pending_trivia;
      while (tail->next)
        tail = tail->next;
      tail->next = node;
    }

    rc = peek_raw(state, &tok);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Detaches and returns accumulated leading trivia from `state`.
 *
 * @param[in,out] state Current parser state.
 * @param[out] out_trivia Pointer to receive the detached trivia list.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t take_pending_trivia(parser_state_t *state,
                                         cdd_ffi_trivia_t **out_trivia) {
#ifdef CDD_BUILD_TESTS
  extern C_CDD_EXPORT int g_ffi_extractor_alloc_fail;
  if (g_ffi_extractor_alloc_fail && --g_ffi_extractor_alloc_fail == 0)
    return CDD_C_ERROR_MEMORY;
#endif
  *out_trivia = state->pending_trivia;
  state->pending_trivia = NULL;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a numeric literal token into a `cdd_ffi_number_t` descriptor.
 *
 * @param[in,out] state Current parser state.
 * @param[out] out_num Pointer to receive the allocated number descriptor.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t parse_number(parser_state_t *state,
                                  struct cdd_ffi_number_t **out_num) {
  struct cdd_ffi_number_t *num;
  cdd_dsl_token_t tok;
  cdd_c_error_t rc;

  rc = peek(state, &tok);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (tok.kind != CDD_DSL_TOKEN_NUMBER) {
    return CDD_C_ERROR_PARSE;
  }
  rc = advance_raw(state, &tok);
  if (rc != CDD_C_SUCCESS)
    return rc;

  num =
      (struct cdd_ffi_number_t *)CDD_CALLOC(1, sizeof(struct cdd_ffi_number_t));
  if (!num)
    return CDD_C_ERROR_MEMORY;

  num->raw_spelling = CDD_STRDUP(tok.text_copy);
  if (!num->raw_spelling) {
    C_CDD_FREE(num);
    return CDD_C_ERROR_MEMORY;
  }

  if (tok.length >= 2 && tok.text_copy[0] == '0') {
    if (tok.text_copy[1] == 'x' || tok.text_copy[1] == 'X')
      num->prefix = CDD_FFI_NUM_PREFIX_HEX;
    else if (tok.text_copy[1] == 'b' || tok.text_copy[1] == 'B')
      num->prefix = CDD_FFI_NUM_PREFIX_BINARY;
    else
      num->prefix = CDD_FFI_NUM_PREFIX_OCTAL;
  } else {
    num->prefix = CDD_FFI_NUM_PREFIX_NONE;
  }

  if (strchr(tok.text_copy, 39)) { /* 39 is single quote */
    num->has_separators = 1;
  }

  *out_num = num;
  return CDD_C_SUCCESS;
}

/*
 * @brief Parses a single DSL function parameter or struct field declaration.
 *
 * @param[in,out] state Current parser state.
 * @param[out] out_field Pointer to the `cdd_ffi_field_t` structure to populate.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t parse_field(parser_state_t *state,
                                 cdd_ffi_field_t *out_field);

/**
 * @brief Frees nested allocations inside a partially parsed `cdd_ffi_type_t`.
 *
 * @param[in,out] root_t Type structure to clean up.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t cleanup_parsed_type(cdd_ffi_type_t *root_t) {
  cdd_ffi_type_t *type_stack[64];
  void *free_stack[64];
  size_t sp = 0;

  type_stack[0] = root_t;
  free_stack[0] = NULL;
  sp = 1;

  while (sp > 0) {
    cdd_ffi_type_t *t;
    void *ptr_to_free;
    size_t k;

    sp--;
    t = type_stack[sp];
    ptr_to_free = free_stack[sp];
    if (t) {
      C_CDD_FREE(t->ref_name);
      t->ref_name = NULL;
      if (t->fn_return_type) {
        type_stack[sp] = t->fn_return_type;
        free_stack[sp] = t->fn_return_type;
        sp++;
        t->fn_return_type = NULL;
      }
      if (t->fn_params) {
        cdd_ffi_field_t *params = t->fn_params;
        size_t n_params = t->fn_params_count;
        t->fn_params = NULL;
        t->fn_params_count = 0;
        type_stack[sp] = NULL;
        free_stack[sp] = params;
        sp++;
        for (k = 0; k < n_params; k++) {
          C_CDD_FREE(params[k].name);
          C_CDD_FREE(params[k].array_length_ref);
          type_stack[sp] = &params[k].type;
          free_stack[sp] = NULL;
          sp++;
        }
      }
    }
    if (ptr_to_free) {
      C_CDD_FREE(ptr_to_free);
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a CDD DSL type specification (pointers, fixed arrays,
 * primitives, struct references, and `func(...) ret` function pointers).
 *
 * @param[in,out] state Current parser state.
 * @param[out] out_type Pointer to the `cdd_ffi_type_t` structure to populate.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t parse_type(parser_state_t *state,
                                cdd_ffi_type_t *out_type) {
  cdd_c_error_t rc;
  int is_match;
  cdd_dsl_token_t tok;

  memset(out_type, 0, sizeof(*out_type));

  while (1) {
    rc = match(state, CDD_DSL_TOKEN_TYPE_MUT_PTR, &is_match);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_match) {
      out_type->pointer_depth++;
      continue;
    }

    rc = match(state, CDD_DSL_TOKEN_TYPE_CONST_PTR, &is_match);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_match) {
      out_type->pointer_depth++;
      out_type->is_const = 1;
      continue;
    }

    break;
  }

  rc = match(state, CDD_DSL_TOKEN_LBRACKET, &is_match);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (is_match) {
    rc = peek(state, &tok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (tok.kind == CDD_DSL_TOKEN_NUMBER) {
      out_type->array_size = atol(tok.text_copy);
      rc = advance_raw(state, &tok);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      out_type->array_size = -1;
    }
    rc = match(state, CDD_DSL_TOKEN_RBRACKET, &is_match);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_match)
      return CDD_C_ERROR_PARSE;
  } else {
    out_type->array_size = 0;
  }

  rc = peek(state, &tok);
  if (rc != CDD_C_SUCCESS)
    return rc;

  switch (tok.kind) {
  case CDD_DSL_TOKEN_TYPE_I32:
    out_type->kind = CDD_FFI_KIND_INT32;
    return advance(state, &tok);
  case CDD_DSL_TOKEN_TYPE_U8:
    out_type->kind = CDD_FFI_KIND_UINT8;
    return advance(state, &tok);
  case CDD_DSL_TOKEN_TYPE_VOID:
    out_type->kind = CDD_FFI_KIND_VOID;
    return advance(state, &tok);
  case CDD_DSL_TOKEN_TYPE_I8:
  case CDD_DSL_TOKEN_TYPE_CHAR:
    out_type->kind = CDD_FFI_KIND_INT8;
    return advance(state, &tok);
  case CDD_DSL_TOKEN_TYPE_I16:
    out_type->kind = CDD_FFI_KIND_INT16;
    return advance(state, &tok);
  case CDD_DSL_TOKEN_TYPE_U16:
    out_type->kind = CDD_FFI_KIND_UINT16;
    return advance(state, &tok);
  case CDD_DSL_TOKEN_TYPE_U32:
    out_type->kind = CDD_FFI_KIND_UINT32;
    return advance(state, &tok);
  case CDD_DSL_TOKEN_TYPE_I64:
  case CDD_DSL_TOKEN_TYPE_ISIZE:
    out_type->kind = CDD_FFI_KIND_INT64;
    return advance(state, &tok);
  case CDD_DSL_TOKEN_TYPE_U64:
  case CDD_DSL_TOKEN_TYPE_USIZE:
  case CDD_DSL_TOKEN_TYPE_SIZE_T:
    out_type->kind = CDD_FFI_KIND_UINT64;
    return advance(state, &tok);
  case CDD_DSL_TOKEN_TYPE_F32:
    out_type->kind = CDD_FFI_KIND_FLOAT32;
    return advance(state, &tok);
  case CDD_DSL_TOKEN_TYPE_F64:
    out_type->kind = CDD_FFI_KIND_FLOAT64;
    return advance(state, &tok);
  case CDD_DSL_TOKEN_TYPE_BOOL:
    out_type->kind = CDD_FFI_KIND_BOOL;
    return advance(state, &tok);
  case CDD_DSL_TOKEN_IDENTIFIER:
    out_type->kind = CDD_FFI_KIND_STRUCT_REF;
    rc = advance(state, &tok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    out_type->ref_name = CDD_STRDUP(tok.text_copy);
    if (!out_type->ref_name)
      return CDD_C_ERROR_MEMORY;
    return CDD_C_SUCCESS;
  case CDD_DSL_TOKEN_KW_FUNC: {
    rc = advance(state, &tok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    out_type->kind = CDD_FFI_KIND_FUNCTION_PTR;
    rc = match(state, CDD_DSL_TOKEN_LPAREN, &is_match);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_match)
      return CDD_C_ERROR_PARSE;

    while (1) {
      rc = match(state, CDD_DSL_TOKEN_RPAREN, &is_match);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cleanup_parsed_type(out_type));
      }
      if (is_match)
        break;
      rc = peek(state, &tok);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cleanup_parsed_type(out_type));
      }
      if (tok.kind == CDD_DSL_TOKEN_EOF) {
        return cdd_c_keep_err(CDD_C_ERROR_PARSE, cleanup_parsed_type(out_type));
      }
      if (tok.kind == CDD_DSL_TOKEN_IDENTIFIER &&
          strcmp(tok.text_copy, "va_list") == 0) {
        out_type->fn_is_variadic = 1;
        rc = advance(state, &tok);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cleanup_parsed_type(out_type));
        }
        rc = match(state, CDD_DSL_TOKEN_COMMA, &is_match);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cleanup_parsed_type(out_type));
        }
        continue;
      }
      {
        cdd_ffi_field_t param_f;
        cdd_ffi_field_t *new_params;
        rc = parse_field(state, &param_f);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, cleanup_parsed_type(out_type));
        }
        new_params = (cdd_ffi_field_t *)CDD_REALLOC(
            out_type->fn_params,
            (out_type->fn_params_count + 1) * sizeof(cdd_ffi_field_t));
        if (!new_params) {
          C_CDD_FREE(param_f.name);
          C_CDD_FREE(param_f.array_length_ref);
          return cdd_c_keep_err(
              cdd_c_keep_err(CDD_C_ERROR_MEMORY,
                             cleanup_parsed_type(&param_f.type)),
              cleanup_parsed_type(out_type));
        }
        out_type->fn_params = new_params;
        out_type->fn_params[out_type->fn_params_count++] = param_f;
      }
    }

    out_type->fn_return_type =
        (cdd_ffi_type_t *)CDD_CALLOC(1, sizeof(cdd_ffi_type_t));
    if (!out_type->fn_return_type) {
      return cdd_c_keep_err(CDD_C_ERROR_MEMORY, cleanup_parsed_type(out_type));
    }
    rc = parse_type(state, out_type->fn_return_type);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cleanup_parsed_type(out_type));
    }
    return CDD_C_SUCCESS;
  }
  default:
    return CDD_C_ERROR_PARSE;
  }
}

/**
 * @brief Parses a single DSL function parameter or struct field declaration.
 *
 * @param[in,out] state Current parser state.
 * @param[out] out_field Pointer to the `cdd_ffi_field_t` structure to populate.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t parse_field(parser_state_t *state,
                                 cdd_ffi_field_t *out_field) {
  cdd_c_error_t rc;
  int is_match;
  cdd_dsl_token_t tok;

  memset(out_field, 0, sizeof(*out_field));

  /* Attributes */
  rc = match(state, CDD_DSL_TOKEN_LBRACKET, &is_match);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  if (is_match) {
    while (1) {
      rc = match(state, CDD_DSL_TOKEN_RBRACKET, &is_match);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (is_match)
        break;

      rc = peek(state, &tok);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (tok.kind == CDD_DSL_TOKEN_EOF)
        break;

      rc = match(state, CDD_DSL_TOKEN_KW_IN, &is_match);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (is_match) {
        out_field->intent = CDD_FFI_INTENT_IN;
      } else {
        rc = match(state, CDD_DSL_TOKEN_KW_OUT, &is_match);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (is_match) {
          out_field->intent = CDD_FFI_INTENT_OUT;
        } else {
          rc = match(state, CDD_DSL_TOKEN_KW_INOUT, &is_match);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (is_match) {
            out_field->intent = CDD_FFI_INTENT_INOUT;
          } else {
            rc = match(state, CDD_DSL_TOKEN_KW_LEN, &is_match);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (is_match) {
              rc = match(state, CDD_DSL_TOKEN_EQUALS, &is_match);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (!is_match) {
                rc = CDD_C_ERROR_PARSE;
                goto cleanup;
              }

              rc = peek(state, &tok);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (tok.kind == CDD_DSL_TOKEN_IDENTIFIER) {
                rc = advance(state, &tok);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                C_CDD_FREE(out_field->array_length_ref);
                out_field->array_length_ref = CDD_STRDUP(tok.text_copy);
                if (!out_field->array_length_ref) {
                  rc = CDD_C_ERROR_MEMORY;
                  goto cleanup;
                }
              }
            } else {
              rc = advance_raw(state, &tok); /* skip unknown attr */
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
          }
        }
      }
      rc = match(state, CDD_DSL_TOKEN_COMMA, &is_match);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

  rc = parse_type(state, &out_field->type);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = peek(state, &tok);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (tok.kind == CDD_DSL_TOKEN_IDENTIFIER) {
    rc = advance(state, &tok);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    out_field->name = CDD_STRDUP(tok.text_copy);
    if (!out_field->name) {
      rc = CDD_C_ERROR_MEMORY;
      goto cleanup;
    }
  }

  if (!out_field->name) {
    rc = CDD_C_ERROR_PARSE;
    goto cleanup;
  }

  rc = match(state, CDD_DSL_TOKEN_SEMICOLON, &is_match);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (!is_match) {
    rc = match(state, CDD_DSL_TOKEN_COMMA, &is_match);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  return CDD_C_SUCCESS;

cleanup:
  C_CDD_FREE(out_field->array_length_ref);
  out_field->array_length_ref = NULL;
  C_CDD_FREE(out_field->name);
  out_field->name = NULL;
  return cdd_c_keep_err(rc, cleanup_parsed_type(&out_field->type));
}

static cdd_c_error_t parse_func_decl(parser_state_t *state, cdd_ffi_ir_t *ir);
static cdd_c_error_t parse_enum_decl(parser_state_t *state, cdd_ffi_ir_t *ir);
static cdd_c_error_t parse_macro_decl(parser_state_t *state, cdd_ffi_ir_t *ir);
static cdd_c_error_t parse_namespace_decl(parser_state_t *state,
                                          cdd_ffi_ir_t *ir);

/**
 * @brief Parses a DSL `namespace <name> { ... }` declaration block into the FFI
 * IR.
 *
 * @param[in,out] state Current parser state.
 * @param[in,out] ir Target FFI IR structure to populate.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t parse_namespace_decl(parser_state_t *state,
                                          cdd_ffi_ir_t *ir) {
  cdd_c_error_t rc;
  cdd_dsl_token_t name_tok;
  cdd_ffi_trivia_t *trivia = NULL;
  int is_match;
  cdd_dsl_token_t tok;

  rc = collect_trivia(state);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = take_pending_trivia(state, &trivia);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = advance(state, &tok);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = peek(state, &tok);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (tok.kind != CDD_DSL_TOKEN_IDENTIFIER) {
    rc = CDD_C_ERROR_PARSE;
    goto cleanup;
  }
  rc = advance_raw(state, &name_tok);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = match(state, CDD_DSL_TOKEN_LBRACE, &is_match);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (!is_match) {
    rc = CDD_C_ERROR_PARSE;
    goto cleanup;
  }

  if (ir->module_name)
    C_CDD_FREE(ir->module_name);
  ir->module_name = CDD_STRDUP(name_tok.text_copy);
  if (!ir->module_name) {
    rc = CDD_C_ERROR_MEMORY;
    goto cleanup;
  }

  if (trivia) {
    cdd_ffi_trivia_t *tmp;
    while (trivia) {
      tmp = trivia->next;
      C_CDD_FREE(trivia->text);
      C_CDD_FREE(trivia);
      trivia = tmp;
    }
    trivia = NULL;
  }

  while (1) {
    rc = match(state, CDD_DSL_TOKEN_RBRACE, &is_match);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_match)
      break;

    rc = peek(state, &tok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (tok.kind == CDD_DSL_TOKEN_EOF)
      break;

    rc = collect_trivia(state);
    if (rc != CDD_C_SUCCESS)
      return rc;

    rc = peek(state, &tok);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (tok.kind == CDD_DSL_TOKEN_KW_NAMESPACE) {
      rc = parse_namespace_decl(state, ir);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (tok.kind == CDD_DSL_TOKEN_KW_FUNC ||
               tok.kind == CDD_DSL_TOKEN_KW_VIRTUAL ||
               tok.kind == CDD_DSL_TOKEN_KW_PURE) {
      rc = parse_func_decl(state, ir);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      rc = advance_raw(state, &tok);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  return CDD_C_SUCCESS;

cleanup:
  if (trivia) {
    cdd_ffi_trivia_t *tmp;
    while (trivia) {
      tmp = trivia->next;
      C_CDD_FREE(trivia->text);
      C_CDD_FREE(trivia);
      trivia = tmp;
    }
  }
  return rc;
}

/**
 * @brief Parses a DSL `enum <name> { ... }` declaration into the FFI IR.
 *
 * @param[in,out] state Current parser state.
 * @param[in,out] ir Target FFI IR structure to populate.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t parse_enum_decl(parser_state_t *state, cdd_ffi_ir_t *ir) {
  cdd_ffi_ir_node_t *node;
  cdd_c_error_t rc;
  cdd_dsl_token_t name_tok;
  int is_match;
  cdd_dsl_token_t tok;

  rc = collect_trivia(state);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = advance(state, &tok);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = peek(state, &tok);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (tok.kind != CDD_DSL_TOKEN_IDENTIFIER) {
    rc = CDD_C_ERROR_PARSE;
    goto cleanup;
  }
  rc = advance_raw(state, &name_tok);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = ir_add_node(ir, CDD_FFI_NODE_ENUM, name_tok.text_copy, &node);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = take_pending_trivia(state, &node->leading_trivia);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = match(state, CDD_DSL_TOKEN_LBRACE, &is_match);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (!is_match) {
    rc = CDD_C_ERROR_PARSE;
    goto cleanup;
  }

  while (1) {
    cdd_ffi_enum_variant_t variant;

    rc = match(state, CDD_DSL_TOKEN_RBRACE, &is_match);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (is_match)
      break;

    rc = peek(state, &tok);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (tok.kind == CDD_DSL_TOKEN_EOF)
      break;

    memset(&variant, 0, sizeof(variant));

    rc = collect_trivia(state);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    rc = peek(state, &tok);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (tok.kind != CDD_DSL_TOKEN_IDENTIFIER) {
      rc = CDD_C_ERROR_PARSE;
      goto cleanup;
    }

    rc = advance(state, &tok);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    variant.name = CDD_STRDUP(tok.text_copy);
    if (!variant.name) {
      rc = CDD_C_ERROR_MEMORY;
      goto cleanup;
    }

    rc = match(state, CDD_DSL_TOKEN_EQUALS, &is_match);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(variant.name);
      goto cleanup;
    }
    if (is_match) {
      rc = parse_number(state, &variant.number_details);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(variant.name);
        goto cleanup;
      }
    }

    {
      cdd_ffi_enum_variant_t *nv = (cdd_ffi_enum_variant_t *)CDD_REALLOC(
          node->variants,
          (node->variants_count + 1) * sizeof(cdd_ffi_enum_variant_t));
      if (!nv) {
        C_CDD_FREE(variant.name);
        if (variant.number_details) {
          C_CDD_FREE(variant.number_details->raw_spelling);
          C_CDD_FREE(variant.number_details);
        }
        rc = CDD_C_ERROR_MEMORY;
        goto cleanup;
      }
      node->variants = nv;
      node->variants[node->variants_count++] = variant;
    }

    rc = match(state, CDD_DSL_TOKEN_COMMA, &is_match);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  rc = CDD_C_SUCCESS;
cleanup:
  return rc;
}

/**
 * @brief Parses a DSL `macro_const`, `macro_expr`, or `macro_stmt` declaration
 * into the FFI IR.
 *
 * @param[in,out] state Current parser state.
 * @param[in,out] ir Target FFI IR structure to populate.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t parse_macro_decl(parser_state_t *state, cdd_ffi_ir_t *ir) {
  cdd_ffi_ir_node_t *node;
  cdd_c_error_t rc;
  cdd_dsl_token_kind_t kind;
  cdd_dsl_token_t name_tok;
  int is_match;
  cdd_dsl_token_t tok;

  rc = collect_trivia(state);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = peek(state, &tok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  kind = tok.kind;
  /* checked by caller */
  rc = advance_raw(state, &tok);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = peek(state, &tok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (tok.kind != CDD_DSL_TOKEN_IDENTIFIER)
    return CDD_C_ERROR_PARSE;
  rc = advance_raw(state, &name_tok);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = ir_add_node(ir, CDD_FFI_NODE_MACRO, name_tok.text_copy, &node);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = take_pending_trivia(state, &node->leading_trivia);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (kind == CDD_DSL_TOKEN_KW_MACRO_EXPR ||
      kind == CDD_DSL_TOKEN_KW_MACRO_STMT) {
    rc = match(state, CDD_DSL_TOKEN_LPAREN, &is_match);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_match) {
      while (1) {
        rc = match(state, CDD_DSL_TOKEN_RPAREN, &is_match);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_match)
          break;

        rc = peek(state, &tok);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (tok.kind == CDD_DSL_TOKEN_EOF)
          break;

        rc = match(state, CDD_DSL_TOKEN_IDENTIFIER, &is_match);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_match)
          continue;

        rc = match(state, CDD_DSL_TOKEN_COMMA, &is_match);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_match)
          continue;

        return CDD_C_ERROR_PARSE;
      }
    }
  }

  rc = match(state, CDD_DSL_TOKEN_EQUALS, &is_match);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (!is_match) {
    return CDD_C_ERROR_PARSE;
  }

  if (kind == CDD_DSL_TOKEN_KW_MACRO_CONST) {
    struct cdd_ffi_number_t *num;
    rc = parse_number(state, &num);
    if (rc != CDD_C_SUCCESS)
      return rc;
    node->evaluated_value = CDD_STRDUP(num->raw_spelling);
    C_CDD_FREE(num->raw_spelling);
    C_CDD_FREE(num);
    if (!node->evaluated_value)
      return CDD_C_ERROR_MEMORY;
  } else {
    rc = match(state, CDD_DSL_TOKEN_KW_BODY, &is_match);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_match)
      return CDD_C_ERROR_PARSE;

    rc = match(state, CDD_DSL_TOKEN_RAW_START, &is_match);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_match)
      return CDD_C_ERROR_PARSE;

    rc = peek(state, &tok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (tok.kind == CDD_DSL_TOKEN_RAW_TEXT) {
      rc = advance(state, &tok);
      if (rc != CDD_C_SUCCESS)
        return rc;
      node->raw_body = CDD_STRDUP(tok.text_copy);
      if (!node->raw_body)
        return CDD_C_ERROR_MEMORY;
    }
    rc = match(state, CDD_DSL_TOKEN_RAW_END, &is_match);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!is_match)
      return CDD_C_ERROR_PARSE;
  }

  rc = match(state, CDD_DSL_TOKEN_SEMICOLON, &is_match);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a DSL `func` declaration (and optional raw body) into the FFI
 * IR.
 *
 * @param[in,out] state Current parser state.
 * @param[in,out] ir Target FFI IR structure to populate.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t parse_func_decl(parser_state_t *state, cdd_ffi_ir_t *ir) {
  cdd_ffi_ir_node_t *node;
  cdd_ffi_field_t field;
  cdd_c_error_t rc;
  cdd_dsl_token_t name_tok;
  int is_match;
  cdd_dsl_token_t tok;

  memset(&field, 0, sizeof(field));

  rc = collect_trivia(state);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  while (1) {
    rc = match(state, CDD_DSL_TOKEN_KW_VIRTUAL, &is_match);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (is_match)
      continue;

    rc = match(state, CDD_DSL_TOKEN_KW_PURE, &is_match);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (is_match)
      continue;

    break;
  }

  rc = match(state, CDD_DSL_TOKEN_KW_FUNC, &is_match);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (!is_match) {
    rc = CDD_C_ERROR_PARSE;
    goto cleanup;
  }

  rc = peek(state, &tok);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (tok.kind != CDD_DSL_TOKEN_IDENTIFIER) {
    rc = CDD_C_ERROR_PARSE;
    goto cleanup;
  }

  rc = advance_raw(state, &name_tok);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = ir_add_node(ir, CDD_FFI_NODE_FUNCTION, name_tok.text_copy, &node);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = take_pending_trivia(state, &node->leading_trivia);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = match(state, CDD_DSL_TOKEN_LPAREN, &is_match);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (!is_match) {
    rc = CDD_C_ERROR_PARSE;
    goto cleanup;
  }

  while (1) {
    rc = match(state, CDD_DSL_TOKEN_RPAREN, &is_match);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (is_match)
      break;

    rc = peek(state, &tok);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (tok.kind == CDD_DSL_TOKEN_EOF)
      break;

    rc = parse_field(state, &field);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    {
      cdd_ffi_field_t *nf = (cdd_ffi_field_t *)CDD_REALLOC(
          node->fields, (node->fields_count + 1) * sizeof(cdd_ffi_field_t));
      if (!nf) {
        rc = CDD_C_ERROR_MEMORY;
        goto cleanup;
      }
      node->fields = nf;
    }
    node->fields[node->fields_count++] = field;
    memset(&field, 0, sizeof(field));
  }

  rc = peek(state, &tok);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (tok.kind != CDD_DSL_TOKEN_EQUALS && tok.kind != CDD_DSL_TOKEN_LBRACE &&
      tok.kind != CDD_DSL_TOKEN_SEMICOLON && tok.kind != CDD_DSL_TOKEN_EOF) {
    rc = parse_type(state, &node->return_or_base_type);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  rc = match(state, CDD_DSL_TOKEN_EQUALS, &is_match);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (is_match) {
    rc = peek(state, &tok);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (tok.kind == CDD_DSL_TOKEN_NUMBER) {
      rc = advance_raw(state, &tok);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

  /* Body */
  rc = match(state, CDD_DSL_TOKEN_LBRACE, &is_match);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  if (is_match) {
    while (1) {
      rc = match(state, CDD_DSL_TOKEN_RBRACE, &is_match);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (is_match)
        break;

      rc = peek(state, &tok);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (tok.kind == CDD_DSL_TOKEN_EOF)
        break;

      rc = match(state, CDD_DSL_TOKEN_KW_BODY, &is_match);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (is_match) {
        rc = match(state, CDD_DSL_TOKEN_RAW_START, &is_match);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (is_match) {
          rc = peek(state, &tok);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (tok.kind == CDD_DSL_TOKEN_RAW_TEXT) {
            rc = advance(state, &tok);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            C_CDD_FREE(node->raw_body);
            node->raw_body = CDD_STRDUP(tok.text_copy);
            if (!node->raw_body) {
              rc = CDD_C_ERROR_MEMORY;
              goto cleanup;
            }
          }
          rc = match(state, CDD_DSL_TOKEN_RAW_END, &is_match);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      } else {
        rc = advance_raw(state, &tok);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
    }
  } else {
    rc = match(state, CDD_DSL_TOKEN_SEMICOLON, &is_match);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (!is_match) {
      rc = CDD_C_ERROR_PARSE;
      goto cleanup;
    }
  }

  rc = CDD_C_SUCCESS;

cleanup:
  C_CDD_FREE(field.name);
  C_CDD_FREE(field.array_length_ref);
  return cdd_c_keep_err(rc, cleanup_parsed_type(&field.type));
}

/*
 * @brief Parses a CDD DSL token stream into a newly allocated FFI Intermediate
 * Representation (`cdd_ffi_ir_t`).
 *
 * @param[in] tokens Tokenized CDD DSL token list.
 * @param[out] out_ir Output pointer receiving the newly allocated FFI IR
 * structure.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
C_CDD_EXPORT cdd_c_error_t cdd_dsl_parse(const cdd_dsl_token_list_t *tokens,
                                         cdd_ffi_ir_t **out_ir) {
  parser_state_t state;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_dsl_token_t tok;

  if (!tokens || !out_ir || tokens->count == 0)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  *out_ir = (cdd_ffi_ir_t *)CDD_CALLOC(1, sizeof(cdd_ffi_ir_t));
  if (!*out_ir)
    return CDD_C_ERROR_MEMORY;

  memset(&state, 0, sizeof(state));
  state.tokens = tokens;
  state.current = 0;

  while (1) {
    rc = peek_raw(&state, &tok);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (tok.kind == CDD_DSL_TOKEN_EOF)
      break;

    rc = collect_trivia(&state);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    rc = peek(&state, &tok);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    if (tok.kind == CDD_DSL_TOKEN_KW_FUNC ||
        tok.kind == CDD_DSL_TOKEN_KW_VIRTUAL ||
        tok.kind == CDD_DSL_TOKEN_KW_PURE) {
      rc = parse_func_decl(&state, *out_ir);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (tok.kind == CDD_DSL_TOKEN_KW_ENUM) {
      rc = parse_enum_decl(&state, *out_ir);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (tok.kind == CDD_DSL_TOKEN_KW_MACRO_CONST ||
               tok.kind == CDD_DSL_TOKEN_KW_MACRO_EXPR ||
               tok.kind == CDD_DSL_TOKEN_KW_MACRO_STMT) {
      rc = parse_macro_decl(&state, *out_ir);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else if (tok.kind == CDD_DSL_TOKEN_KW_NAMESPACE) {
      rc = parse_namespace_decl(&state, *out_ir);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else {
      rc = advance(&state, &tok);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

  while (state.pending_trivia) {
    cdd_ffi_trivia_t *next = state.pending_trivia->next;
    C_CDD_FREE(state.pending_trivia->text);
    C_CDD_FREE(state.pending_trivia);
    state.pending_trivia = next;
  }
  return CDD_C_SUCCESS;

cleanup:
  while (state.pending_trivia) {
    cdd_ffi_trivia_t *next = state.pending_trivia->next;
    C_CDD_FREE(state.pending_trivia->text);
    C_CDD_FREE(state.pending_trivia);
    state.pending_trivia = next;
  }
  {
    cdd_ffi_ir_t ir_copy = **out_ir;
    C_CDD_FREE(*out_ir);
    *out_ir = NULL;
    return cdd_c_keep_err(rc, cdd_ffi_ir_free(&ir_copy));
  }
}
