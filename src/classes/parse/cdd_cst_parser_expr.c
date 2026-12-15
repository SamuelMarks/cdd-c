/**
 * @file cdd_cst_parser_expr.c
 * @brief CST parser rules for expressions, declarations, classes, and
 * statements.
 *
 * @author Samuel Marks
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"

#include "cdd_cst_parser_internal.h"
#include "c_cdd/log.h"
#include "c_cdd/memory.h"
#include "cdd_lexer.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

/**
 * @brief Internal implementation for parsing a class, struct, access specifier,
 * asm, or expression/statement.
 *
 * @param[in,out] s Parser state.
 * @param[in] parent Parent node.
 * @param[in] t Current token.
 * @param[out] out_node Parsed node.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
parse_class_or_statement_internal(parser_state_t *s, cdd_cst_node_t *parent,
                                  cdd_token_t *t, cdd_cst_node_t **out_node) {
  cdd_c_error_t rc = CDD_C_SUCCESS, app_rc;
  cdd_cst_node_t *n = NULL;
  *out_node = NULL;
  if (t->kind == CDD_TOKEN_KEYWORD_CLASS ||
      t->kind == CDD_TOKEN_KEYWORD_STRUCT) {
    cdd_token_t *nxt = NULL;
    rc = alloc_node(CDD_CST_CLASS_DECLARATION, parent, &n);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_node = n;
    while (s->pos < s->list->size) {
      nxt = &s->list->tokens[s->pos];
      if (nxt->kind == CDD_TOKEN_LBRACE) {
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
      } else if (nxt->kind == CDD_TOKEN_COLON) {
        cdd_cst_node_t *base_list;
        rc = alloc_node(CDD_CST_BASE_CLASS_LIST, n, &base_list);
        if (rc != CDD_C_SUCCESS)
          return rc;
        app_rc = append_child_node(n, base_list);
        if (app_rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(app_rc, cst_node_free(base_list));
        }

        rc = consume_token(s, base_list);
        if (rc != CDD_C_SUCCESS)
          return rc;

        while (s->pos < s->list->size) {
          cdd_cst_node_t *base_spec;
          rc = alloc_node(CDD_CST_BASE_CLASS_SPECIFIER, base_list, &base_spec);
          if (rc != CDD_C_SUCCESS)
            return rc;
          app_rc = append_child_node(base_list, base_spec);
          if (app_rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(app_rc, cst_node_free(base_spec));
          }

          while (s->pos < s->list->size &&
                 (s->list->tokens[s->pos].kind == CDD_TOKEN_KEYWORD_PUBLIC ||
                  s->list->tokens[s->pos].kind == CDD_TOKEN_KEYWORD_PRIVATE ||
                  s->list->tokens[s->pos].kind == CDD_TOKEN_KEYWORD_PROTECTED ||
                  s->list->tokens[s->pos].kind == CDD_TOKEN_KEYWORD_VIRTUAL)) {
            rc = consume_token(s, base_spec);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }

          if (s->pos < s->list->size &&
              s->list->tokens[s->pos].kind == CDD_TOKEN_IDENTIFIER) {
            rc = consume_token(s, base_spec);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }

          if (s->pos < s->list->size &&
              s->list->tokens[s->pos].kind == CDD_TOKEN_COMMA) {
            rc = consume_token(s, base_list);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else {
            break;
          }
        }
      } else if (nxt->kind == CDD_TOKEN_SEMICOLON) {
        rc = consume_token(s, n);
        if (rc != CDD_C_SUCCESS)
          return rc;
        break;
      } else {
        rc = consume_token(s, n);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
    *out_node = n;
    return CDD_C_SUCCESS;
  }

  if ((t->kind == CDD_TOKEN_KEYWORD_PUBLIC ||
       t->kind == CDD_TOKEN_KEYWORD_PRIVATE ||
       t->kind == CDD_TOKEN_KEYWORD_PROTECTED)) {
    rc = alloc_node(CDD_CST_ACCESS_SPECIFIER, parent, &n);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_node = n;

    rc = consume_token(s, n);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (s->pos < s->list->size &&
        s->list->tokens[s->pos].kind == CDD_TOKEN_COLON) {
      rc = consume_token(s, n);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    *out_node = n;
    return CDD_C_SUCCESS;
  }

  if (t->kind == CDD_TOKEN_IDENTIFIER &&
      ((t->length == 7 && memcmp(t->start, "__asm__", 7) == 0) ||
       (t->length == 3 && memcmp(t->start, "asm", 3) == 0))) {
    cdd_token_t *nxt = NULL;
    rc = alloc_node(CDD_CST_ASM_STATEMENT, parent, &n);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_node = n;
    while (s->pos < s->list->size &&
           s->list->tokens[s->pos].kind != CDD_TOKEN_RBRACE) {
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

  {
    size_t i;
    int is_func = 0;
    int is_destructor = 0;
    int is_operator = 0;
    int scan_paren_depth = 0;
    int scan_brace_depth = 0;
    int scan_pp_depth = 0;
    int saved_scan_pd = 0;
    int saw_expr_lead = (s->list->tokens[s->pos].kind == CDD_TOKEN_LPAREN);
    enum cdd_cst_node_kind_t node_kind = CDD_CST_UNKNOWN;
    cdd_token_t *class_name_tok = NULL;

    for (i = s->pos; i < s->list->size; i++) {
      enum cdd_token_kind_t sk = s->list->tokens[i].kind;
      if (sk == CDD_TOKEN_PREPROC_IFDEF || sk == CDD_TOKEN_PREPROC_IFNDEF) {
        if (scan_pp_depth == 0)
          saved_scan_pd = scan_paren_depth;
        scan_pp_depth++;
      } else if ((sk == CDD_TOKEN_PREPROC_ELIF ||
                  sk == CDD_TOKEN_PREPROC_ELSE) &&
                 scan_pp_depth == 1) {
        scan_paren_depth = saved_scan_pd;
      } else if (sk == CDD_TOKEN_PREPROC_ENDIF && scan_pp_depth > 0) {
        scan_pp_depth--;
      } else if (scan_pp_depth == 0 ||
                 (scan_pp_depth == 1 && saved_scan_pd > 0)) {
        if (sk == CDD_TOKEN_LPAREN) {
          scan_paren_depth++;
        } else if (sk == CDD_TOKEN_RPAREN && scan_paren_depth > 0) {
          scan_paren_depth--;
        } else if (scan_pp_depth == 0 && scan_paren_depth == 0 &&
                   scan_brace_depth == 0 &&
                   (sk == CDD_TOKEN_KEYWORD_RETURN ||
                    (sk == CDD_TOKEN_ASSIGN &&
                     !(i > s->pos && s->list->tokens[i - 1].kind ==
                                         CDD_TOKEN_KEYWORD_OPERATOR)))) {
          saw_expr_lead = 1;
        } else if (scan_pp_depth == 0 && sk == CDD_TOKEN_SEMICOLON &&
                   scan_paren_depth == 0 && scan_brace_depth == 0) {
          break;
        } else if (scan_pp_depth == 0 && sk == CDD_TOKEN_LBRACE) {
          int is_cl_lbrace = 0;
          if (s->list->tokens[i - 1].kind == CDD_TOKEN_RPAREN &&
              (saw_expr_lead || scan_paren_depth > 0)) {
            size_t ck;
            int cbd = 1;
            for (ck = i + 1; ck < s->list->size; ck++) {
              enum cdd_token_kind_t ck_k = s->list->tokens[ck].kind;
              if (ck_k == CDD_TOKEN_LBRACE) {
                cbd++;
              } else if (ck_k == CDD_TOKEN_RBRACE) {
                cbd--;
                if (cbd == 0)
                  break;
              } else if (cbd == 1 && ck_k == CDD_TOKEN_SEMICOLON) {
                break;
              }
            }
            if (cbd == 0) {
              is_cl_lbrace = 1;
            }
          }
          if (!is_cl_lbrace && scan_brace_depth == 0) {
            is_func = 1;
            break;
          }
          scan_brace_depth++;
        } else if (scan_pp_depth == 0 && sk == CDD_TOKEN_RBRACE) {
          if (scan_brace_depth > 0) {
            scan_brace_depth--;
          } else if (scan_paren_depth == 0) {
            break;
          }
        }
      }
    }

    for (i = s->pos; i < s->list->size; i++) {
      enum cdd_token_kind_t dk = s->list->tokens[i].kind;
      if (dk == CDD_TOKEN_TILDE) {
        if (i + 2 < s->list->size &&
            s->list->tokens[i + 1].kind == CDD_TOKEN_IDENTIFIER &&
            s->list->tokens[i + 2].kind == CDD_TOKEN_LPAREN) {
          is_destructor = 1;
        }
        break;
      }
      if (dk == CDD_TOKEN_KEYWORD_OPERATOR) {
        size_t ok;
        for (ok = i + 1; ok < s->list->size; ok++) {
          enum cdd_token_kind_t okk = s->list->tokens[ok].kind;
          if (okk == CDD_TOKEN_LPAREN) {
            is_operator = 1;
            break;
          }
          if (okk == CDD_TOKEN_SEMICOLON || okk == CDD_TOKEN_LBRACE ||
              okk == CDD_TOKEN_RBRACE) {
            break;
          }
        }
        break;
      }
      if (dk == CDD_TOKEN_SEMICOLON || dk == CDD_TOKEN_LBRACE ||
          dk == CDD_TOKEN_RBRACE || dk == CDD_TOKEN_ASSIGN ||
          dk == CDD_TOKEN_COMMA || dk == CDD_TOKEN_LPAREN ||
          dk == CDD_TOKEN_RPAREN || dk == CDD_TOKEN_KEYWORD_RETURN) {
        break;
      }
    }

    node_kind = is_func ? CDD_CST_FUNCTION_DEFINITION : CDD_CST_UNKNOWN;
    if (is_destructor) {
      node_kind = CDD_CST_DESTRUCTOR;
    } else if (is_operator) {
      node_kind = CDD_CST_OPERATOR_OVERLOAD;
    } else {
      rc = find_class_name_tok(parent, &class_name_tok);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (class_name_tok) {
        size_t paren_idx = 0;
        for (i = s->pos; i < s->list->size; i++) {
          if (s->list->tokens[i].kind == CDD_TOKEN_LPAREN) {
            paren_idx = i;
            break;
          }
          if (s->list->tokens[i].kind == CDD_TOKEN_SEMICOLON ||
              s->list->tokens[i].kind == CDD_TOKEN_LBRACE ||
              s->list->tokens[i].kind == CDD_TOKEN_RBRACE)
            break;
        }
        if (paren_idx > s->pos &&
            s->list->tokens[paren_idx - 1].kind == CDD_TOKEN_IDENTIFIER) {
          cdd_token_t *name_tok = &s->list->tokens[paren_idx - 1];
          if (name_tok->length == class_name_tok->length &&
              memcmp(name_tok->start, class_name_tok->start,
                     name_tok->length) == 0) {
            node_kind = CDD_CST_CONSTRUCTOR;
          }
        }
      }
    }

    if (is_func || node_kind != CDD_CST_UNKNOWN) {
      cdd_token_t *nxt = NULL;
      rc = alloc_node(node_kind, parent, &n);
      if (rc != CDD_C_SUCCESS)
        return rc;
      *out_node = n;
      while (s->pos < s->list->size) {
        nxt = &s->list->tokens[s->pos];
        if (nxt->kind == CDD_TOKEN_KEYWORD_NOEXCEPT) {
          cdd_cst_node_t *noexcept_node = NULL;
          rc = alloc_node(CDD_CST_NOEXCEPT_SPECIFIER, n, &noexcept_node);
          if (rc != CDD_C_SUCCESS)
            return rc;
          app_rc = append_child_node(n, noexcept_node);
          if (app_rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(app_rc, cst_node_free(noexcept_node));
          }

          rc = consume_token(s, noexcept_node);
          if (rc != CDD_C_SUCCESS)
            return rc;

          if (s->list->tokens[s->pos].kind == CDD_TOKEN_LPAREN) {
            int noexcept_paren = 0;
            while (s->pos < s->list->size) {
              nxt = &s->list->tokens[s->pos];
              if (nxt->kind == CDD_TOKEN_LPAREN)
                noexcept_paren++;
              else if (nxt->kind == CDD_TOKEN_RPAREN)
                noexcept_paren--;

              rc = consume_token(s, noexcept_node);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (noexcept_paren == 0)
                break;
            }
          }
          continue;
        }

        if (nxt->kind == CDD_TOKEN_LBRACE) {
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
          break;
        }

        if (!is_func && nxt->kind == CDD_TOKEN_RBRACE)
          break;

        rc = consume_token(s, n);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_func && nxt->kind == CDD_TOKEN_SEMICOLON)
          break;
      }
      *out_node = n;
      return CDD_C_SUCCESS;
    } else {
      cdd_token_t *nxt = NULL;
      int paren_depth = 0;
      int brace_depth = 0;
      int pp_depth = 0;
      int saved_pd = 0;
      int cur_lb = 0;
      int min_lb = -1;
      int saw_else = 0;
      rc = alloc_node(CDD_CST_UNKNOWN, parent, &n);
      if (rc != CDD_C_SUCCESS)
        return rc;
      *out_node = n;
      while (s->pos < s->list->size) {
        nxt = &s->list->tokens[s->pos];
        if (pp_depth > 0 || paren_depth > 0) {
          if (nxt->kind == CDD_TOKEN_PREPROC_IFDEF ||
              nxt->kind == CDD_TOKEN_PREPROC_IFNDEF) {
            if (pp_depth == 0) {
              saved_pd = paren_depth;
              cur_lb = 0;
              min_lb = -1;
              saw_else = 0;
            }
            pp_depth++;
            rc = consume_token(s, n);
            if (rc != CDD_C_SUCCESS)
              return rc;
            continue;
          }
          if (pp_depth == 1 && (nxt->kind == CDD_TOKEN_PREPROC_ELIF ||
                                nxt->kind == CDD_TOKEN_PREPROC_ELSE)) {
            if (min_lb < 0 || cur_lb < min_lb)
              min_lb = cur_lb;
            cur_lb = 0;
            paren_depth = saved_pd;
            if (nxt->kind == CDD_TOKEN_PREPROC_ELSE)
              saw_else = 1;
            rc = consume_token(s, n);
            if (rc != CDD_C_SUCCESS)
              return rc;
            continue;
          }
          if (pp_depth > 0 && nxt->kind == CDD_TOKEN_PREPROC_ENDIF) {
            pp_depth--;
            if (pp_depth == 0 && saw_else && cur_lb > 0 && min_lb > 0) {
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
              break;
            }
            rc = consume_token(s, n);
            if (rc != CDD_C_SUCCESS)
              return rc;
            continue;
          }
        }
        if (nxt->kind == CDD_TOKEN_LPAREN) {
          paren_depth++;
        } else if (nxt->kind == CDD_TOKEN_RPAREN) {
          paren_depth--;
        } else if (pp_depth == 0 && nxt->kind == CDD_TOKEN_LBRACE) {
          brace_depth++;
        } else if (pp_depth == 1 && nxt->kind == CDD_TOKEN_LBRACE) {
          cur_lb++;
        } else if (pp_depth == 1 && nxt->kind == CDD_TOKEN_RBRACE &&
                   cur_lb > 0) {
          cur_lb--;
        }
        if (pp_depth == 0 && nxt->kind == CDD_TOKEN_RBRACE &&
            paren_depth <= 0) {
          if (brace_depth > 0) {
            brace_depth--;
          } else {
            if (n->num_children == 0) {
              *out_node = NULL;
              return cdd_c_keep_err(CDD_C_ERROR_MEMORY, cst_node_free(n));
            }
            break;
          }
        } else if (pp_depth == 0 && nxt->kind == CDD_TOKEN_RBRACE &&
                   brace_depth > 0) {
          brace_depth--;
        }
        if (pp_depth == 0 && paren_depth <= 0 && brace_depth == 0 &&
            n->num_children > 0 &&
            ((nxt->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
              nxt->kind <= CDD_TOKEN_PREPROC_PRAGMA) ||
             (nxt->kind == CDD_TOKEN_OTHER && nxt->start[0] == '#'))) {
          break;
        }

        rc = consume_token(s, n);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (pp_depth == 0 && nxt->kind == CDD_TOKEN_SEMICOLON &&
            paren_depth <= 0 && brace_depth == 0)
          break;
      }
      *out_node = n;
      return CDD_C_SUCCESS;
    }
  }
}

/*
 * @brief Parse a class, struct, access specifier, asm, or expression/statement,
 * freeing any partially constructed subtree on error.
 *
 * @param[in,out] s Parser state.
 * @param[in] parent Parent node.
 * @param[in] t Current token.
 * @param[out] out_node Parsed node.
 * @return CDD_C_SUCCESS or error code.
 */
cdd_c_error_t parse_class_or_statement(parser_state_t *s,
                                       cdd_cst_node_t *parent, cdd_token_t *t,
                                       cdd_cst_node_t **out_node) {
  cdd_c_error_t rc;
  *out_node = NULL;
  rc = parse_class_or_statement_internal(s, parent, t, out_node);
  if (rc != CDD_C_SUCCESS) {
    cdd_c_error_t f_rc = CDD_C_FIRST_ERR(rc, cst_node_free(*out_node));
    *out_node = NULL;
    s->err = (int)f_rc;
    return cdd_c_keep_err(rc, f_rc);
  }
  return CDD_C_SUCCESS;
}
