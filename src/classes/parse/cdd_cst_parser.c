/**
 * @file cdd_cst_parser.c
 * @brief Concrete Syntax Tree (CST) parser implementation and utilities.
 */
/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "classes/emit/cdd_cst_emit.h"
#include "cdd_cst_parser_internal.h"
#include "cdd_cst_scope.h"
#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include "cdd_lexer.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/*
 * @brief Allocate a new CST node.
 *
 * @param[in] kind CST node kind to allocate.
 * @param[in] parent Optional parent CST node.
 * @param[out] out_node Output pointer receiving the allocated CST node.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t alloc_node(enum cdd_cst_node_kind_t kind, cdd_cst_node_t *parent,
                         cdd_cst_node_t **out_node) {
  cdd_cst_node_t *n = (cdd_cst_node_t *)C_CDD_CALLOC(1, sizeof(cdd_cst_node_t));
  if (!n) {
    C_CDD_LOG_DEBUG("ENOMEM: OOM");
    return CDD_C_ERROR_MEMORY;
  }
  n->kind = kind;
  n->parent = parent;
  *out_node = n;
  return CDD_C_SUCCESS;
}

/*
 * @brief Append a child token to a node.
 *
 * @param[in,out] node Parent CST node.
 * @param[in] tok Lexical token to append.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t append_child_token(cdd_cst_node_t *node, cdd_token_t *tok) {
  size_t new_cap = node->num_children + 1;
  cdd_cst_child_t *new_arr = (cdd_cst_child_t *)C_CDD_REALLOC(
      node->children, new_cap * sizeof(cdd_cst_child_t));
  if (!new_arr) {
    C_CDD_LOG_DEBUG("ENOMEM: OOM");
    return CDD_C_ERROR_MEMORY;
  }
  node->children = new_arr;
  node->capacity = new_cap;
  node->children[node->num_children].kind = CDD_CST_CHILD_TOKEN;
  node->children[node->num_children].val.token = tok;
  node->num_children++;
  return CDD_C_SUCCESS;
}

/*
 * @brief Consume the current token from parser state and append it to `node`.
 *
 * @param[in,out] s Active parser state.
 * @param[in,out] node Target CST node receiving the consumed token.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t consume_token(parser_state_t *s, cdd_cst_node_t *node) {
  cdd_token_t *t = &s->list->tokens[s->pos++];
  return append_child_token(node, t);
}

/*
 * @brief Append a child node to a node.
 *
 * @param[in,out] node Parent CST node.
 * @param[in,out] child Child CST node to append.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t append_child_node(cdd_cst_node_t *node, cdd_cst_node_t *child) {
  size_t new_cap = node->num_children + 1;
  cdd_cst_child_t *new_arr = (cdd_cst_child_t *)C_CDD_REALLOC(
      node->children, new_cap * sizeof(cdd_cst_child_t));
  if (!new_arr) {
    C_CDD_LOG_DEBUG("ENOMEM: OOM");
    return CDD_C_ERROR_MEMORY;
  }
  node->children = new_arr;
  node->capacity = new_cap;
  node->children[node->num_children].kind = CDD_CST_CHILD_NODE;
  node->children[node->num_children].val.node = child;
  node->num_children++;
  return CDD_C_SUCCESS;
}

/*
 * @brief Free a node and all of its descendants recursively.
 *
 * @param[in,out] node Root CST node to free.
 * @return CDD_C_SUCCESS.
 */
cdd_c_error_t cst_node_free(cdd_cst_node_t *node) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (!node)
    return CDD_C_SUCCESS;
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_NODE) {
      rc = CDD_C_FIRST_ERR(rc, cst_node_free(node->children[i].val.node));
    }
  }
  if (node->children)
    C_CDD_FREE(node->children);
  C_CDD_FREE(node);
  return rc;
}

/*
 * @brief Peek next token from parser state without advancing.
 *
 * @param[in] s Active parser state.
 * @param[out] out_tok Output pointer receiving the current token.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT cdd_c_error_t peek(parser_state_t *s, cdd_token_t **out_tok) {
  if (!s || !out_tok)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (s->pos < s->list->size) {
    *out_tok = &s->list->tokens[s->pos];
    return CDD_C_SUCCESS;
  }
  *out_tok = NULL;
  return CDD_C_ERROR_NOT_FOUND;
}

/*
 * @brief Advance parser state and return current token.
 *
 * @param[in,out] s Active parser state.
 * @param[out] out_tok Output pointer receiving the consumed token.
 * @return CDD_C_SUCCESS or error code.
 */
C_CDD_EXPORT cdd_c_error_t advance(parser_state_t *s, cdd_token_t **out_tok) {
  if (!s || !out_tok)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  if (s->pos < s->list->size) {
    *out_tok = &s->list->tokens[s->pos++];
    return CDD_C_SUCCESS;
  }
  *out_tok = NULL;
  return CDD_C_ERROR_NOT_FOUND;
}

static cdd_c_error_t parse_declaration_or_statement(parser_state_t *s,
                                                    cdd_cst_node_t *parent,
                                                    cdd_cst_node_t **out_node);

/**
 * @brief Checks whether `{` at `lbrace_pos` opens a C `struct` or `union`
 * member declaration list.
 *
 * @param[in] list Token list.
 * @param[in] lbrace_pos Index of `{` token.
 * @param[out] out_is_rec Receives 1 if `struct`/`union` body block, else 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t cst_check_is_record_lbrace(const cdd_token_list_t *list,
                                                size_t lbrace_pos,
                                                int *out_is_rec) {
  size_t k = lbrace_pos;
  int saw_tag = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_rec = 0;
  while (k >= 1) {
    if (!saw_tag && list->tokens[k - 1].kind == CDD_TOKEN_IDENTIFIER) {
      saw_tag = 1;
      k--;
      continue;
    }
    if (k >= 2 && list->tokens[k - 1].kind == CDD_TOKEN_RPAREN) {
      int pd = 0;
      size_t p = k;
      while (p > 0) {
        p--;
        if (list->tokens[p].kind == CDD_TOKEN_RPAREN)
          pd++;
        else if (list->tokens[p].kind == CDD_TOKEN_LPAREN && --pd == 0)
          break;
      }
      if (p > 0 &&
          ((list->tokens[p - 1].length == 13 &&
            memcmp(list->tokens[p - 1].start, "__attribute__", 13) == 0) ||
           (list->tokens[p - 1].length == 10 &&
            memcmp(list->tokens[p - 1].start, "__declspec", 10) == 0))) {
        k = p - 1;
        continue;
      }
    }
    break;
  }
  if (k >= 1 && (list->tokens[k - 1].kind == CDD_TOKEN_KEYWORD_STRUCT ||
                 (list->tokens[k - 1].length == 5 &&
                  memcmp(list->tokens[k - 1].start, "union", 5) == 0))) {
    *out_is_rec = 1;
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `cst_check_is_record_lbrace`. */
#define cst_check_is_record_lbrace(list, lbrace_pos, out_is_rec)               \
  CDD_STEP_CALL(0x610000 ^ __LINE__, cst_check_is_record_lbrace(               \
                                         (list), (lbrace_pos), (out_is_rec)))
#endif

/**
 * @brief Parses a brace-delimited block (`{ ... }`) and its inner statements.
 *
 * @param[in,out] s Active parser state.
 * @param[in] parent Parent CST node.
 * @param[out] out_node Pointer to receive the parsed block node.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t parse_block_internal(parser_state_t *s,
                                          cdd_cst_node_t *parent,
                                          cdd_cst_node_t **out_node) {
  cdd_cst_node_t *b = NULL;
  cdd_token_t *t = NULL;
  int is_rec = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS, app_rc;

  *out_node = NULL;
  rc = cst_check_is_record_lbrace(s->list, s->pos, &is_rec);
  if (rc != CDD_C_SUCCESS)
    return rc;
  s->in_record_block = is_rec;

  rc = alloc_node(CDD_CST_BLOCK, parent, &b);
  if (rc != CDD_C_SUCCESS)
    return rc;
  *out_node = b;

  rc = consume_token(s, b);
  if (rc != CDD_C_SUCCESS) {
    *out_node = NULL;
    return cdd_c_keep_err(rc, cst_node_free(b));
  }

  while (s->pos < s->list->size &&
         s->list->tokens[s->pos].kind != CDD_TOKEN_RBRACE) {
    cdd_cst_node_t *child = NULL;
    if (s->in_record_block &&
        s->list->tokens[s->pos].kind == CDD_TOKEN_SEMICOLON) {
      if (s->list->tokens[s->pos - 1].kind != CDD_TOKEN_RBRACE) {
        s->list->tokens[s->pos].length = 0;
      }
      rc = consume_token(s, b);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }
    rc = parse_declaration_or_statement(s, b, &child);
    if (rc != CDD_C_SUCCESS)
      return rc;
    app_rc = append_child_node(b, child);

    if (app_rc != CDD_C_SUCCESS) {
      cdd_c_error_t f_rc = cst_node_free(child);
      f_rc = CDD_C_FIRST_ERR(f_rc, cst_node_free(b));
      f_rc = CDD_C_FIRST_ERR(app_rc, f_rc);
      s->err = (int)f_rc;
      *out_node = NULL;
      return cdd_c_keep_err(app_rc, f_rc);
    }
    if (s->closed_parent_block) {
      s->closed_parent_block = 0;
      *out_node = b;
      return CDD_C_SUCCESS;
    }
  }

  rc = advance(s, &t);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = append_child_token(b, t);
  if (rc != CDD_C_SUCCESS)
    return rc;

  *out_node = b;
  return CDD_C_SUCCESS;
}

/*
 * @brief Parse a block delimited by braces.
 *
 * @param[in,out] s Active parser state.
 * @param[in] parent Parent CST node.
 * @param[out] out_node Output pointer receiving the parsed block node.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t parse_block(parser_state_t *s, cdd_cst_node_t *parent,
                          cdd_cst_node_t **out_node) {
  int prev_rec = s->in_record_block;
  cdd_c_error_t rc = parse_block_internal(s, parent, out_node);
  if (rc != CDD_C_SUCCESS) {
    cdd_c_error_t f_rc = CDD_C_FIRST_ERR(rc, cst_node_free(*out_node));
    s->in_record_block = prev_rec;
    *out_node = NULL;
    s->err = (int)f_rc;
    return cdd_c_keep_err(rc, f_rc);
  }
  s->in_record_block = prev_rec;
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up the identifier token of the nearest enclosing class/struct
 * declaration, setting `*out_tok` to `NULL` when not inside a class.
 *
 * @param[in] node Starting CST node to search upward from.
 * @param[out] out_tok Pointer to receive the class identifier token or `NULL`.
 * @return CDD_C_SUCCESS on success, or error code.
 */
cdd_c_error_t find_class_name_tok(cdd_cst_node_t *node, cdd_token_t **out_tok) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_tok = NULL;

  while (node) {
    if (node->kind == CDD_CST_CLASS_DECLARATION) {
      size_t i;
      for (i = 0; i < node->num_children; i++) {
        if (node->children[i].val.token->kind == CDD_TOKEN_IDENTIFIER) {
          *out_tok = node->children[i].val.token;
          return CDD_C_SUCCESS;
        }
      }
    }
    node = node->parent;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Finds the identifier token of the nearest enclosing class/struct
 * declaration.
 *
 * @param[in] node Starting CST node to search upward from.
 * @param[out] out_tok Output pointer receiving the class identifier token.
 * @return CDD_C_SUCCESS if found, CDD_C_ERROR_NOT_FOUND if not in a class, or
 * CDD_C_ERROR_INVALID_ARGUMENT if `out_tok` is `NULL`.
 */
C_CDD_EXPORT cdd_c_error_t get_class_name(cdd_cst_node_t *node,
                                          cdd_token_t **out_tok) {
  cdd_c_error_t rc;
  if (!out_tok)
    return CDD_C_ERROR_INVALID_ARGUMENT;
  rc = find_class_name_tok(node, out_tok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  return *out_tok ? CDD_C_SUCCESS : CDD_C_ERROR_NOT_FOUND;
}

static cdd_c_error_t parse_declaration_or_statement_internal(
    parser_state_t *s, cdd_cst_node_t *parent, cdd_cst_node_t **out_node);

/**
 * @brief Wrapper around `parse_declaration_or_statement_internal` that frees
 * partial nodes on error.
 *
 * @param[in,out] s Active parser state.
 * @param[in] parent Parent CST node.
 * @param[out] out_node Pointer to receive the parsed declaration or statement
 * node.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t parse_declaration_or_statement(parser_state_t *s,
                                                    cdd_cst_node_t *parent,
                                                    cdd_cst_node_t **out_node) {
  cdd_c_error_t rc =
      parse_declaration_or_statement_internal(s, parent, out_node);
  if (rc != CDD_C_SUCCESS) {
    cdd_c_error_t f_rc = CDD_C_FIRST_ERR(rc, cst_node_free(*out_node));
    *out_node = NULL;
    s->err = (int)f_rc;
    return cdd_c_keep_err(rc, f_rc);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether token at `open_pos` has a matching `}` outside nested
 * preprocessor conditionals before any enclosing `#else`/`#elif`/`#endif`.
 *
 * @param[in] list Token list.
 * @param[in] open_pos Index of `{` (or `#endif` opening a split-header tail).
 * @param[out] out_has Receives 1 if a matching unguarded `}` exists, else 0.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t cst_has_unguarded_rbrace(const cdd_token_list_t *list,
                                              size_t open_pos, int *out_has) {
  size_t la = open_pos + 1;
  int bd = 1;
  int la_pp = 0;
  int la_save[16];
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has = 0;
  while (la < list->size) {
    enum cdd_token_kind_t lk = list->tokens[la].kind;
    if (lk == CDD_TOKEN_PREPROC_IFDEF || lk == CDD_TOKEN_PREPROC_IFNDEF) {
      la_save[la_pp & 15] = bd;
      la_pp++;
    } else if (lk == CDD_TOKEN_PREPROC_ENDIF) {
      if (la_pp == 0)
        break;
      la_pp--;
    } else if (lk == CDD_TOKEN_PREPROC_ELSE || lk == CDD_TOKEN_PREPROC_ELIF) {
      if (la_pp == 0)
        break;
      bd = la_save[(la_pp - 1) & 15];
    } else if (lk == CDD_TOKEN_LBRACE) {
      bd++;
    } else if (lk == CDD_TOKEN_RBRACE && --bd == 0) {
      *out_has = (la_pp == 0) ? 1 : 0;
      return CDD_C_SUCCESS;
    }
    la++;
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `cst_has_unguarded_rbrace`. */
#define cst_has_unguarded_rbrace(list, open_pos, out_has)                      \
  CDD_STEP_CALL(0x610000 ^ __LINE__,                                           \
                cst_has_unguarded_rbrace((list), (open_pos), (out_has)))
#endif

/**
 * @brief Parses a single declaration, preprocessor directive, or statement from
 * the token stream.
 *
 * @param[in,out] s Active parser state.
 * @param[in] parent Parent CST node.
 * @param[out] out_node Pointer to receive the parsed CST node.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
static cdd_c_error_t parse_declaration_or_statement_internal(
    parser_state_t *s, cdd_cst_node_t *parent, cdd_cst_node_t **out_node) {
  cdd_c_error_t rc = CDD_C_SUCCESS, app_rc;
  cdd_token_t *t = NULL;
  cdd_cst_node_t *n = NULL;
  *out_node = NULL;

  rc = peek(s, &t);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if ((t->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
       t->kind <= CDD_TOKEN_PREPROC_PRAGMA) ||
      (t->kind == CDD_TOKEN_OTHER && t->start[0] == '#')) {
    int is_cond = (t->kind >= CDD_TOKEN_PREPROC_IFDEF &&
                   t->kind <= CDD_TOKEN_PREPROC_IFNDEF);
    rc = alloc_node(is_cond ? CDD_CST_PREPROC_CONDITIONAL
                            : CDD_CST_PREPROC_DIRECTIVE,
                    parent, &n);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_node = n;

    rc = consume_token(s, n);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (is_cond) {
      cdd_token_t *nxt = NULL;
      int pp_depth = 1;
      int cur_lb = 0;
      int min_lb = -1;
      int cur_bd = 0;
      int max_bd = 0;
      int has_prev_br = 0;
      int saw_else = 0;
      int prev_was_semi = 0;
      while (s->pos < s->list->size) {
        int use_blk = 0;
        nxt = &s->list->tokens[s->pos];
        if (nxt->kind == CDD_TOKEN_PREPROC_IFDEF ||
            nxt->kind == CDD_TOKEN_PREPROC_IFNDEF) {
          pp_depth++;
          rc = consume_token(s, n);
          if (rc != CDD_C_SUCCESS)
            return rc;
          continue;
        }
        if (pp_depth == 1 && (nxt->kind == CDD_TOKEN_PREPROC_ELSE ||
                              nxt->kind == CDD_TOKEN_PREPROC_ELIF)) {
          if (min_lb < 0 || cur_lb < min_lb)
            min_lb = cur_lb;
          cur_lb = 0;
          if (!has_prev_br || cur_bd > max_bd) {
            max_bd = cur_bd;
            has_prev_br = 1;
          }
          cur_bd = 0;
          if (nxt->kind == CDD_TOKEN_PREPROC_ELSE)
            saw_else = 1;
        }
        if (nxt->kind == CDD_TOKEN_PREPROC_ENDIF) {
          int has_tail_rb = 0;
          pp_depth--;
          if (pp_depth == 0 && saw_else && cur_lb > 0 && min_lb > 0) {
            rc = cst_has_unguarded_rbrace(s->list, s->pos, &has_tail_rb);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (pp_depth == 0 && saw_else && cur_bd < 0 && max_bd < 0) {
            s->closed_parent_block = 1;
          }
          if (has_tail_rb) {
            use_blk = 1;
          } else {
            rc = consume_token(s, n);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (pp_depth == 0)
              break;
            continue;
          }
        }
        if (nxt->kind == CDD_TOKEN_LBRACE) {
          rc = cst_has_unguarded_rbrace(s->list, s->pos, &use_blk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!use_blk && pp_depth == 1) {
            cur_lb++;
            cur_bd++;
          }
        } else if (nxt->kind == CDD_TOKEN_RBRACE && pp_depth == 1) {
          cur_bd--;
        }
        if (use_blk) {
          cdd_cst_node_t *child = NULL;
          prev_was_semi = 0;
          rc = parse_block(s, n, &child);
          if (rc != CDD_C_SUCCESS)
            return rc;
          app_rc = append_child_node(n, child);

          if (app_rc != CDD_C_SUCCESS) {
            cdd_c_error_t f_rc = cst_node_free(child);
            f_rc = CDD_C_FIRST_ERR(f_rc, cst_node_free(n));
            f_rc = CDD_C_FIRST_ERR(app_rc, f_rc);
            s->err = (int)f_rc;
            *out_node = NULL;
            return cdd_c_keep_err(app_rc, f_rc);
          }
          if (pp_depth == 0)
            break;
        } else {
          if (s->in_record_block) {
            if (nxt->kind == CDD_TOKEN_SEMICOLON) {
              if (prev_was_semi)
                nxt->length = 0;
              prev_was_semi = 1;
            } else if (nxt->kind < CDD_TOKEN_PREPROC_INCLUDE ||
                       nxt->kind > CDD_TOKEN_PREPROC_PRAGMA) {
              prev_was_semi = 0;
            }
          }
          rc = consume_token(s, n);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
    *out_node = n;
    return CDD_C_SUCCESS;
  }

  if (t->length == 6 && memcmp(t->start, "extern", 6) == 0 &&
      s->pos + 1 < s->list->size &&
      s->list->tokens[s->pos + 1].kind == CDD_TOKEN_STRING &&
      s->list->tokens[s->pos + 1].length == 5 &&
      memcmp(s->list->tokens[s->pos + 1].start, "\"C++\"", 5) == 0) {
    int bd = 0;
    int has_brace = 0;
    rc = alloc_node(CDD_CST_UNKNOWN, parent, &n);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_node = n;
    rc = consume_token(s, n);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = consume_token(s, n);
    if (rc != CDD_C_SUCCESS)
      return rc;
    while (s->pos < s->list->size) {
      cdd_token_t *nxt = &s->list->tokens[s->pos];
      if (nxt->kind == CDD_TOKEN_LBRACE) {
        has_brace = 1;
        bd++;
      } else if (nxt->kind == CDD_TOKEN_RBRACE) {
        if (!has_brace)
          break;
        bd--;
      }
      rc = consume_token(s, n);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if ((has_brace && bd == 0) ||
          (!has_brace && nxt->kind == CDD_TOKEN_SEMICOLON)) {
        break;
      }
    }
    return CDD_C_SUCCESS;
  }

  if (t->kind == CDD_TOKEN_LBRACE) {
    return parse_block(s, parent, out_node);
  }

  if (t->kind == CDD_TOKEN_KEYWORD_TEMPLATE) {
    rc = alloc_node(CDD_CST_TEMPLATE_DECLARATION, parent, &n);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_node = n;

    rc = consume_token(s, n);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (s->pos < s->list->size &&
        s->list->tokens[s->pos].kind == CDD_TOKEN_LT) {
      cdd_cst_node_t *param_list;
      rc = alloc_node(CDD_CST_TEMPLATE_PARAMETER_LIST, n, &param_list);
      if (rc != CDD_C_SUCCESS)
        return rc;
      app_rc = append_child_node(n, param_list);
      if (app_rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(app_rc, cst_node_free(param_list));
      }

      rc = consume_token(s, param_list);
      if (rc != CDD_C_SUCCESS)
        return rc;

      while (s->pos < s->list->size) {
        t = &s->list->tokens[s->pos];
        if (t->kind == CDD_TOKEN_GT) {
          rc = consume_token(s, param_list);
          if (rc != CDD_C_SUCCESS)
            return rc;
          break;
        }
        if (t->kind == CDD_TOKEN_COMMA) {
          rc = consume_token(s, param_list);
          if (rc != CDD_C_SUCCESS)
            return rc;
          continue;
        }

        if (t->kind == CDD_TOKEN_KEYWORD_CLASS ||
            t->kind == CDD_TOKEN_KEYWORD_TYPENAME ||
            t->kind == CDD_TOKEN_IDENTIFIER) {
          cdd_cst_node_t *param;
          rc = alloc_node(CDD_CST_TEMPLATE_PARAMETER, param_list, &param);
          if (rc != CDD_C_SUCCESS)
            return rc;
          app_rc = append_child_node(param_list, param);
          if (app_rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(app_rc, cst_node_free(param));
          }

          rc = consume_token(s, param);
          if (rc != CDD_C_SUCCESS)
            return rc;

          if (s->pos < s->list->size &&
              s->list->tokens[s->pos].kind == CDD_TOKEN_IDENTIFIER) {
            rc = consume_token(s, param);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        } else {
          rc = consume_token(s, param_list);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }

    {
      cdd_cst_node_t *child = NULL;
      rc = parse_declaration_or_statement(s, n, &child);
      if (rc != CDD_C_SUCCESS)
        return rc;
      app_rc = append_child_node(n, child);

      if (app_rc != CDD_C_SUCCESS) {
        cdd_c_error_t f_rc = cst_node_free(child);
        f_rc = CDD_C_FIRST_ERR(f_rc, cst_node_free(n));
        f_rc = CDD_C_FIRST_ERR(app_rc, f_rc);
        s->err = (int)f_rc;
        *out_node = NULL;
        return cdd_c_keep_err(app_rc, f_rc);
      }
    }

    *out_node = n;
    return CDD_C_SUCCESS;
  }

  if (t->kind == CDD_TOKEN_KEYWORD_NAMESPACE) {
    rc = alloc_node(CDD_CST_NAMESPACE_DECLARATION, parent, &n);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_node = n;

    rc = consume_token(s, n);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (s->pos < s->list->size &&
        s->list->tokens[s->pos].kind == CDD_TOKEN_IDENTIFIER) {
      rc = consume_token(s, n);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }

    if (s->pos < s->list->size &&
        s->list->tokens[s->pos].kind == CDD_TOKEN_LBRACE) {
      cdd_cst_node_t *child = NULL;
      rc = parse_block(s, n, &child);
      if (rc != CDD_C_SUCCESS)
        return rc;
      app_rc = append_child_node(n, child);

      if (app_rc != CDD_C_SUCCESS) {
        cdd_c_error_t f_rc = cst_node_free(child);
        f_rc = CDD_C_FIRST_ERR(f_rc, cst_node_free(n));
        f_rc = CDD_C_FIRST_ERR(app_rc, f_rc);
        s->err = (int)f_rc;
        *out_node = NULL;
        return cdd_c_keep_err(app_rc, f_rc);
      }
    }
    *out_node = n;
    return CDD_C_SUCCESS;
  }

  if (t->kind == CDD_TOKEN_KEYWORD_USING) {
    cdd_token_t *nxt = NULL;
    rc = alloc_node(CDD_CST_USING_DIRECTIVE, parent, &n);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_node = n;
    while (s->pos < s->list->size) {
      nxt = &s->list->tokens[s->pos];
      rc = consume_token(s, n);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (nxt->kind == CDD_TOKEN_SEMICOLON)
        break;
    }
    *out_node = n;
    return CDD_C_SUCCESS;
  }

  if (t->kind == CDD_TOKEN_KEYWORD_TRY) {
    rc = alloc_node(CDD_CST_TRY_BLOCK, parent, &n);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_node = n;

    rc = consume_token(s, n);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (s->pos < s->list->size &&
        s->list->tokens[s->pos].kind == CDD_TOKEN_LBRACE) {
      cdd_cst_node_t *child = NULL;
      rc = parse_block(s, n, &child);
      if (rc != CDD_C_SUCCESS)
        return rc;
      app_rc = append_child_node(n, child);

      if (app_rc != CDD_C_SUCCESS) {
        cdd_c_error_t f_rc = cst_node_free(child);
        f_rc = CDD_C_FIRST_ERR(f_rc, cst_node_free(n));
        f_rc = CDD_C_FIRST_ERR(app_rc, f_rc);
        s->err = (int)f_rc;
        *out_node = NULL;
        return cdd_c_keep_err(app_rc, f_rc);
      }
    }

    while (s->pos < s->list->size &&
           s->list->tokens[s->pos].kind == CDD_TOKEN_KEYWORD_CATCH) {
      cdd_cst_node_t *catch_node = NULL;

      rc = alloc_node(CDD_CST_CATCH_BLOCK, n, &catch_node);
      if (rc != CDD_C_SUCCESS)
        return rc;
      app_rc = append_child_node(n, catch_node);
      if (app_rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(app_rc, cst_node_free(catch_node));
      }

      rc = consume_token(s, catch_node);
      if (rc != CDD_C_SUCCESS)
        return rc;

      if (s->pos < s->list->size &&
          s->list->tokens[s->pos].kind == CDD_TOKEN_LPAREN) {
        while (s->pos < s->list->size) {
          t = &s->list->tokens[s->pos];
          rc = consume_token(s, catch_node);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (t->kind == CDD_TOKEN_RPAREN)
            break;
        }
      }

      if (s->pos < s->list->size &&
          s->list->tokens[s->pos].kind == CDD_TOKEN_LBRACE) {
        cdd_cst_node_t *child = NULL;
        rc = parse_block(s, catch_node, &child);
        if (rc != CDD_C_SUCCESS)
          return rc;
        app_rc = append_child_node(catch_node, child);

        if (app_rc != CDD_C_SUCCESS) {
          s->err = (int)app_rc;
          return cdd_c_keep_err(app_rc, cst_node_free(child));
        }
      }
    }

    *out_node = n;
    return CDD_C_SUCCESS;
  }

  if (t->kind == CDD_TOKEN_KEYWORD_THROW) {
    rc = alloc_node(CDD_CST_THROW_EXPRESSION, parent, &n);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_node = n;

    rc = consume_token(s, n);
    if (rc != CDD_C_SUCCESS)
      return rc;

    while (s->pos < s->list->size) {
      t = &s->list->tokens[s->pos];
      rc = consume_token(s, n);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (t->kind == CDD_TOKEN_SEMICOLON)
        break;
    }
    *out_node = n;
    return CDD_C_SUCCESS;
  }

  return parse_class_or_statement(s, parent, t, out_node);
}

/*
 * @brief Parses a C/C++ source span into a full-fidelity Concrete Syntax Tree
 * (CST).
 *
 * @param[in] source Input C/C++ source span to parse.
 * @param[out] out_tree Output pointer receiving the newly allocated CST tree.
 * @return CDD_C_SUCCESS on success, or an error code.
 */
cdd_c_error_t cdd_cst_parse(az_span source, cdd_cst_tree_t **out_tree) {
  cdd_c_error_t rc = CDD_C_SUCCESS, app_rc = CDD_C_SUCCESS;
  parser_state_t state = {0};
  cdd_cst_tree_t *tree;
  cdd_token_t *t = NULL;

  if (!out_tree)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  tree = (cdd_cst_tree_t *)C_CDD_CALLOC(1, sizeof(cdd_cst_tree_t));
  if (!tree) {
    C_CDD_LOG_DEBUG("ENOMEM: OOM");
    return CDD_C_ERROR_MEMORY;
  }

  rc = cdd_lexer_tokenize(source, &tree->base_tokens);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(tree);
    return rc;
  }

  state.list = tree->base_tokens;
  state.pos = 0;
  state.err = 0;

  rc = alloc_node(CDD_CST_TRANSLATION_UNIT, NULL, &tree->root);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
  }

  while (state.pos < state.list->size) {
    t = &state.list->tokens[state.pos];
    if (t->kind == CDD_TOKEN_EOF) {
      rc = consume_token(&state, tree->root);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
      }
      break;
    }
    {
      cdd_cst_node_t *child = NULL;
      rc = parse_declaration_or_statement(&state, tree->root, &child);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
      }
      app_rc = append_child_node(tree->root, child);

      if (app_rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(cdd_c_keep_err(app_rc, cst_node_free(child)),
                              cdd_cst_tree_free(tree));
      }
    }
  }

  *out_tree = tree;
  return CDD_C_SUCCESS;
}

/*
 * @brief Frees a CST tree, its root node hierarchy, base tokens, synthesized
 * tokens, and string pool.
 *
 * @param[in,out] tree Pointer to the CST tree to free.
 * @return CDD_C_SUCCESS.
 */
cdd_c_error_t cdd_cst_tree_free(cdd_cst_tree_t *tree) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_token_list_t *base_tokens;
  if (!tree)
    return CDD_C_SUCCESS;
  if (tree->active_sem_env && tree->active_sem_env->bound_tree == tree) {
    tree->active_sem_env->bound_tree = NULL;
  }
  if (tree->root) {
    rc = CDD_C_FIRST_ERR(rc, cst_node_free(tree->root));
  }
  base_tokens = tree->base_tokens;
  if (tree->synthesized_tokens) {
    for (i = 0; i < tree->num_synthesized; i++) {
      if (tree->synthesized_tokens[i]) {
        cdd_trivia_t *t = tree->synthesized_tokens[i]->leading_trivia;
        while (t) {
          cdd_trivia_t *n = t->next;
          C_CDD_FREE(t);
          t = n;
        }
        t = tree->synthesized_tokens[i]->trailing_trivia;
        while (t) {
          cdd_trivia_t *n = t->next;
          C_CDD_FREE(t);
          t = n;
        }
        C_CDD_FREE(tree->synthesized_tokens[i]);
      }
    }
    C_CDD_FREE(tree->synthesized_tokens);
  }
  if (tree->string_pool) {
    for (i = 0; i < tree->num_strings; i++) {
      C_CDD_FREE(tree->string_pool[i]);
    }
    C_CDD_FREE(tree->string_pool);
  }
  C_CDD_FREE(tree);
  return base_tokens
             ? cdd_c_keep_err(rc, cdd_lexer_free_token_list(base_tokens))
             : rc;
}

/*
 * @brief Emits and re-parses a CST tree in-place so `base_tokens` and child
 * nodes reflect all prior token mutations and node splices.
 *
 * @param[in,out] tree Tree to synchronize in place.
 * @return CDD_C_SUCCESS on success, or error code on OOM/invalid argument.
 */
cdd_c_error_t cdd_cst_reparse_in_place(cdd_cst_tree_t *tree) {
  char *emitted = NULL;
  cdd_cst_tree_t *new_tree = NULL;
  char **new_pool;
  cdd_cst_tree_t tmp;
  cdd_c_error_t rc;

  if (!tree)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  rc = cdd_cst_emit(tree, &emitted);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = cdd_cst_parse(az_span_create_from_str(emitted), &new_tree);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(emitted);
    return rc;
  }

  new_pool = (char **)C_CDD_REALLOC(
      new_tree->string_pool, (new_tree->num_strings + 1) * sizeof(char *));
  if (!new_pool) {
    C_CDD_FREE(emitted);
    return cdd_c_keep_err(CDD_C_ERROR_MEMORY, cdd_cst_tree_free(new_tree));
  }
  new_tree->string_pool = new_pool;
  new_tree->string_capacity = new_tree->num_strings + 1;
  new_tree->string_pool[new_tree->num_strings++] = emitted;
  new_tree->source_dir = tree->source_dir;
  new_tree->parent_preproc_ctx = tree->parent_preproc_ctx;
  new_tree->parent_preproc_dir = tree->parent_preproc_dir;

  tmp = *tree;
  *tree = *new_tree;
  *new_tree = tmp;
  return cdd_cst_tree_free(new_tree);
}
