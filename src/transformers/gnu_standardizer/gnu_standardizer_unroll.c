/**
 * @file gnu_standardizer_unroll.c
 * @brief Statement unrolling, cleanup unwinding, local labels, computed goto,
 * and VLA standardization pass for GNU standardizer.
 */

/* clang-format off */
#include "gnu_standardizer_unroll_internal.h"
/* clang-format on */

/** @brief Local `__label__` alpha-renaming entry */
typedef struct {
  const uint8_t *name; /**< Original label identifier bytes */
  size_t length;       /**< Byte length of `name` */
  char rename[64];     /**< Generated unique label identifier */
  int depth;           /**< Brace depth where declared */
} local_label_t;

/** @brief Active heap-lowered VLA entry */
typedef struct {
  const uint8_t *name; /**< VLA variable identifier bytes */
  size_t length;       /**< Byte length of `name` */
  int depth;           /**< Brace depth where declared */
} vla_t;

/** @brief Active `__attribute__((cleanup(fn)))` handler entry */
typedef struct {
  const uint8_t *var_name;  /**< Variable identifier bytes */
  size_t var_length;        /**< Byte length of `var_name` */
  const uint8_t *func_name; /**< Cleanup function identifier bytes */
  size_t func_length;       /**< Byte length of `func_name` */
  int depth;                /**< Brace depth where declared */
} cleanup_t;

/** @brief Loop/switch boundary entry for `break`/`continue` cleanup unwinding
 */
typedef struct {
  int depth;     /**< Brace depth of loop or switch body */
  int is_switch; /**< 1 if `switch`, 0 if `for`/`while`/`do` */
} ctrl_scope_t;

/**
 * @brief Checks whether `toks[k..k+2]` forms a GNU unary `&&label` address-of-
 * label expression (not a binary logical `lhs && rhs` operator).
 *
 * @param[in] toks Base token array.
 * @param[in] k Index of first `&` token (`k >= 1`, `k + 2` valid).
 * @param[out] out_is_addr Receives 1 if `toks[k..k+2]` is a unary `&&label`
 * site, else 0.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
unroll_is_addr_label_site(const cdd_token_t *toks, size_t k, int *out_is_addr) {
  const cdd_token_t *t0 = &toks[k];
  const cdd_token_t *t1 = &toks[k + 1];
  const cdd_token_t *t2 = &toks[k + 2];
  enum cdd_token_kind_t pk = toks[k - 1].kind;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_addr = (t0->length == 1 && t0->start[0] == '&' && t1->length == 1 &&
                  t1->start[0] == '&' && t1->offset == t0->offset + 1 &&
                  t2->kind == CDD_TOKEN_IDENTIFIER && t2->length < 127 &&
                  pk != CDD_TOKEN_IDENTIFIER && pk != CDD_TOKEN_NUMBER &&
                  pk != CDD_TOKEN_CHAR && pk != CDD_TOKEN_STRING &&
                  pk != CDD_TOKEN_RBRACKET && pk != CDD_TOKEN_RPAREN)
                     ? 1
                     : 0;
  return CDD_C_SUCCESS;
}

/*
 * @brief Standardizes GNU scope/statement extensions
 * (`__attribute__((cleanup))`, `__label__` local labels, statement expressions
 * `({...})`, VLAs, and zero-length arrays) using semantic context.
 */
cdd_c_error_t gnu_standardize_unroll_ctx(cdd_cst_tree_t *tree,
                                         struct gnu_standardizer_ctx_t *gctx) {
  local_label_t local_labels[MAX_LOCAL_LABELS];
  vla_t vlas[MAX_VLAS];
  cleanup_t cleanups[MAX_CLEANUPS];
  ctrl_scope_t ctrl_stack[32];
  size_t num_local_labels = 0;
  size_t num_vlas = 0;
  size_t num_cleanups = 0;
  size_t num_ctrl = 0;
  int pending_ctrl = -1; /* -1: none, 0: loop, 1: switch */
  int pending_paren_depth = 0;
  int current_depth = 0;
  int pp_entry_depth[16];
  size_t pp_sp = 0;
  int label_counter = 0;
  char enclosing_fn_ret[128];
  struct gnu_standardizer_ctx_t local_ctx;
  struct gnu_standardizer_ctx_t *ctx_p = gctx;
  const cdd_transform_config_t *config;
  size_t i;
  size_t last_uncond_ret_rbrace = (size_t)-1;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (!ctx_p) {
    memset(&local_ctx, 0, sizeof(local_ctx));
    ctx_p = &local_ctx;
  }
  config = ctx_p->config;
  enclosing_fn_ret[0] = '\0';

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length > 16 && memcmp(t->start, "__cdd_stmt_expr_", 16) == 0) {
      int ex_id = atoi((const char *)t->start + 16);
      if (ex_id >= ctx_p->stmt_expr_idx)
        ctx_p->stmt_expr_idx = ex_id + 1;
    }
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
        t->kind == CDD_TOKEN_PREPROC_IFNDEF) {
      if (pp_sp < 16)
        pp_entry_depth[pp_sp++] = current_depth;
      continue;
    }
    if (t->kind == CDD_TOKEN_PREPROC_ELIF ||
        t->kind == CDD_TOKEN_PREPROC_ELSE) {
      if (pp_sp > 0)
        current_depth = pp_entry_depth[pp_sp - 1];
      continue;
    }
    if (t->kind == CDD_TOKEN_PREPROC_ENDIF) {
      if (pp_sp > 0)
        pp_sp--;
      continue;
    }
    if (pending_ctrl >= 0) {
      if (t->kind == CDD_TOKEN_LPAREN)
        pending_paren_depth++;
      else if (t->kind == CDD_TOKEN_RPAREN && pending_paren_depth > 0)
        pending_paren_depth--;
      else if (pending_paren_depth == 0 && t->kind == CDD_TOKEN_SEMICOLON)
        pending_ctrl = -1;
    }

    /* Hoist statement expressions `({ ... })` before processing `{`, excluding
       function/macro brace arguments `IDENT({ ... })` (`3`) and stripping any
       optional `__extension__` prefix (`4a`). */
    if (t->length > 0 && t->kind == CDD_TOKEN_LPAREN) {
      size_t lb_i = i + 1;
      while (lb_i < tree->base_tokens->size &&
             tree->base_tokens->tokens[lb_i].length == 0) {
        lb_i++;
      }
      if (lb_i < tree->base_tokens->size &&
          tree->base_tokens->tokens[lb_i].kind == CDD_TOKEN_LBRACE) {
        size_t prev_ne = i;
        int is_cba = 0;
        while (prev_ne > 0 &&
               tree->base_tokens->tokens[prev_ne - 1].length == 0) {
          prev_ne--;
        }
        if (prev_ne > 0 &&
            tree->base_tokens->tokens[prev_ne - 1].length == 13 &&
            memcmp(tree->base_tokens->tokens[prev_ne - 1].start,
                   "__extension__", 13) == 0) {
          rc = replace_token_with_text(tree,
                                       &tree->base_tokens->tokens[prev_ne - 1],
                                       CDD_TOKEN_OTHER, "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
          prev_ne--;
        }
        if (prev_ne != 0) {
          rc = gnu_unroll_is_call_brace_arg(
              &tree->base_tokens->tokens[prev_ne - 1], &is_cba);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!is_cba) {
          size_t hoisted_rb = 0;
          size_t rp_skip = 0;
          rc = gnu_unroll_hoist_stmt_expr(tree, ctx_p, i, lb_i, current_depth,
                                          &hoisted_rb, &rp_skip);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (hoisted_rb == 0) {
            /* Fallback for malformed unterminated `({ ...` fragments */
            rc = replace_token_with_text(tree, t, CDD_TOKEN_OTHER, "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, &tree->base_tokens->tokens[lb_i],
                                         CDD_TOKEN_OTHER, "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (rp_skip > i) {
            i = rp_skip;
          }
          continue;
        }
      }
    }

    if (t->kind == CDD_TOKEN_LBRACE) {
      if (current_depth == 0) {
        size_t rp_scan = i;
        enclosing_fn_ret[0] = '\0';
        while (rp_scan > 0 &&
               (tree->base_tokens->tokens[rp_scan - 1].length == 0 ||
                tree->base_tokens->tokens[rp_scan - 1].kind ==
                    CDD_TOKEN_IDENTIFIER)) {
          rp_scan--;
        }
        if (rp_scan >= 2 &&
            tree->base_tokens->tokens[rp_scan - 1].kind == CDD_TOKEN_RPAREN) {
          /* Identify function name before parameter list */
          int pd = 0;
          size_t back = rp_scan;
          while (back > 0) {
            back--;
            if (tree->base_tokens->tokens[back].kind == CDD_TOKEN_RPAREN)
              pd++;
            else if (tree->base_tokens->tokens[back].kind == CDD_TOKEN_LPAREN) {
              pd--;
              if (pd == 0) {
                size_t fn_idx = back;
                while (fn_idx > 0 &&
                       tree->base_tokens->tokens[fn_idx - 1].length == 0) {
                  fn_idx--;
                }
                if (fn_idx > 0 &&
                    tree->base_tokens->tokens[fn_idx - 1].kind ==
                        CDD_TOKEN_IDENTIFIER &&
                    tree->base_tokens->tokens[fn_idx - 1].length < 120) {
                  int saw_void = 0;
                  int saw_star = 0;
                  int dpd = 0;
                  size_t ds = fn_idx - 1;
                  while (ds > 0) {
                    const cdd_token_t *dt;
                    ds--;
                    dt = &tree->base_tokens->tokens[ds];
                    if (dt->length == 0)
                      continue;
                    if (dt->kind == CDD_TOKEN_SEMICOLON ||
                        dt->kind == CDD_TOKEN_RBRACE ||
                        (dt->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
                         dt->kind <= CDD_TOKEN_PREPROC_PRAGMA)) {
                      break;
                    }
                    if (dt->kind == CDD_TOKEN_RPAREN)
                      dpd++;
                    else if (dt->kind == CDD_TOKEN_LPAREN)
                      dpd--;
                    else if (dt->kind == CDD_TOKEN_STAR && dpd <= 1)
                      saw_star = 1;
                    else if (dpd <= 0 && dt->length == 4 &&
                             memcmp(dt->start, "void", 4) == 0)
                      saw_void = 1;
                  }
                  if (saw_void && !saw_star) {
                    CDD_SNPRINTF(enclosing_fn_ret, sizeof(enclosing_fn_ret),
                                 "void");
                  } else if (ctx_p->sem_env) {
                    char fn_id[128];
                    cdd_cst_symbol_t *fsym = NULL;
                    memcpy(fn_id, tree->base_tokens->tokens[fn_idx - 1].start,
                           tree->base_tokens->tokens[fn_idx - 1].length);
                    fn_id[tree->base_tokens->tokens[fn_idx - 1].length] = '\0';
                    rc = gnu_opt_scope_lookup(ctx_p->sem_env->global_scope,
                                              fn_id, CDD_CST_SYMBOL_FUNCTION,
                                              &fsym);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    if (fsym && fsym->type_str &&
                        strcmp(fsym->type_str, "void") != 0) {
                      CDD_SNPRINTF(enclosing_fn_ret, sizeof(enclosing_fn_ret),
                                   "%s", fsym->type_str);
                    }
                  }
                }
                break;
              }
            }
          }
        }
      }
      current_depth++;
      if (pending_ctrl >= 0 && pending_paren_depth == 0 && num_ctrl < 32) {
        ctrl_stack[num_ctrl].depth = current_depth;
        ctrl_stack[num_ctrl].is_switch = pending_ctrl;
        num_ctrl++;
        pending_ctrl = -1;
      }
    } else if (t->kind == CDD_TOKEN_IDENTIFIER &&
               ((t->length == 3 && memcmp(t->start, "for", 3) == 0) ||
                (t->length == 5 && memcmp(t->start, "while", 5) == 0) ||
                (t->length == 2 && memcmp(t->start, "do", 2) == 0))) {
      pending_ctrl = 0;
      pending_paren_depth = 0;
    } else if (t->kind == CDD_TOKEN_IDENTIFIER && t->length == 6 &&
               memcmp(t->start, "switch", 6) == 0) {
      pending_ctrl = 1;
      pending_paren_depth = 0;
    } else if (t->kind == CDD_TOKEN_IDENTIFIER &&
               ((t->length == 13 &&
                 memcmp(t->start, "__attribute__", 13) == 0) ||
                (t->length == 11 &&
                 memcmp(t->start, "__attribute", 11) == 0))) {
      if (i + 8 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 4].kind == CDD_TOKEN_LPAREN &&
          tree->base_tokens->tokens[i + 8].kind == CDD_TOKEN_RPAREN) {
        cdd_token_t *attr = &tree->base_tokens->tokens[i + 3];
        if ((attr->length == 7 && memcmp(attr->start, "cleanup", 7) == 0) ||
            (attr->length == 11 &&
             memcmp(attr->start, "__cleanup__", 11) == 0)) {
          cdd_token_t *func_val = &tree->base_tokens->tokens[i + 5];
          cdd_token_t *var_tok = NULL;
          size_t k;
          for (k = i + 9; k < tree->base_tokens->size; k++) {
            if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_SEMICOLON ||
                tree->base_tokens->tokens[k].kind == CDD_TOKEN_ASSIGN ||
                tree->base_tokens->tokens[k].kind == CDD_TOKEN_COMMA) {
              size_t back;
              for (back = k; back > i + 8; back--) {
                if (tree->base_tokens->tokens[back].kind ==
                    CDD_TOKEN_IDENTIFIER) {
                  var_tok = &tree->base_tokens->tokens[back];
                  break;
                }
              }
              break;
            }
          }
          if (var_tok && num_cleanups < MAX_CLEANUPS) {
            cleanups[num_cleanups].var_name = var_tok->start;
            cleanups[num_cleanups].var_length = var_tok->length;
            cleanups[num_cleanups].func_name = func_val->start;
            cleanups[num_cleanups].func_length = func_val->length;
            cleanups[num_cleanups].depth = current_depth;
            num_cleanups++;
          }

          {
            size_t tk_idx;
            for (tk_idx = 0; tk_idx <= 8; tk_idx++) {
              rc = replace_token_with_text(
                  tree, &tree->base_tokens->tokens[i + tk_idx],
                  tree->base_tokens->tokens[i + tk_idx].kind, "", 0);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
          i += 8;
        }
      }
    } else if (t->kind == CDD_TOKEN_RBRACE) {
      while (num_local_labels > 0 &&
             local_labels[num_local_labels - 1].depth == current_depth) {
        num_local_labels--;
      }
      while (num_ctrl > 0 && ctrl_stack[num_ctrl - 1].depth == current_depth) {
        num_ctrl--;
      }
      if (i == last_uncond_ret_rbrace) {
        while (num_cleanups > 0 &&
               cleanups[num_cleanups - 1].depth == current_depth) {
          num_cleanups--;
        }
        if (config && config->fallback_vla_to_malloc) {
          while (num_vlas > 0 && vlas[num_vlas - 1].depth == current_depth) {
            num_vlas--;
          }
        }
      }
      {
        char buf[4096] = {0};
        char *p = buf;
        int appended = 0;
        size_t child_idx;
        cdd_cst_node_t *owning_node = NULL;
        rc = gnu_find_node(tree->root, t, &child_idx, &owning_node);
        if (rc != CDD_C_SUCCESS)
          return rc;

        /* Run cleanups in reverse order */
        while (num_cleanups > 0 &&
               cleanups[num_cleanups - 1].depth == current_depth) {
          char snip[256];
          CDD_SNPRINTF(snip, sizeof(snip), "%.*s(&%.*s);",
                       (int)cleanups[num_cleanups - 1].func_length,
                       (const char *)cleanups[num_cleanups - 1].func_name,
                       (int)cleanups[num_cleanups - 1].var_length,
                       (const char *)cleanups[num_cleanups - 1].var_name);
          rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 0, snip);
          if (rc != CDD_C_SUCCESS)
            return rc;
          num_cleanups--;
          appended = 1;
        }

        if (config && config->fallback_vla_to_malloc) {
          while (num_vlas > 0 && vlas[num_vlas - 1].depth == current_depth) {
            char snip[192];
            CDD_SNPRINTF(snip, sizeof(snip), "free(%.*s);",
                         (int)vlas[num_vlas - 1].length,
                         (const char *)vlas[num_vlas - 1].name);
            rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 0, snip);
            if (rc != CDD_C_SUCCESS)
              return rc;
            num_vlas--;
            appended = 1;
          }
        }

        if (appended) {
          char *heap_buf;
          const char *pooled = NULL;
          size_t hlen;
#if defined(_MSC_VER)
          strcat_s(p, sizeof(buf) - (size_t)(p - buf), " }");
#else
          strcat(p, " }");
#endif
          hlen = strlen(buf);
          rc = gnu_malloc(hlen + 1, (void **)&heap_buf);
          if (rc != CDD_C_SUCCESS)
            return rc;
#if defined(_MSC_VER)
          strcpy_s(heap_buf, hlen + 1, buf);
#else
          strcpy(heap_buf, buf);
#endif
          rc = cdd_pool_string_safe(tree, heap_buf, &pooled);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(heap_buf);
            return rc;
          }
          C_CDD_FREE(heap_buf);
          rc = replace_token_with_text(tree, t, t->kind, pooled, hlen);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
        }
      }
      current_depth--;
      if (current_depth == 0) {
        enclosing_fn_ret[0] = '\0';
      }
    } else if (t->kind == CDD_TOKEN_IDENTIFIER &&
               ((t->length == 5 && memcmp(t->start, "break", 5) == 0) ||
                (t->length == 8 && memcmp(t->start, "continue", 8) == 0)) &&
               i + 1 < tree->base_tokens->size &&
               tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_SEMICOLON &&
               num_ctrl > 0 &&
               (num_cleanups > 0 ||
                (config && config->fallback_vla_to_malloc && num_vlas > 0))) {
      int is_cont = (t->length == 8);
      int target_depth = -1;
      size_t m;
      for (m = num_ctrl; m > 0; m--) {
        if (is_cont && ctrl_stack[m - 1].is_switch)
          continue;
        target_depth = ctrl_stack[m - 1].depth;
        break;
      }
      if (target_depth > 0) {
        char ubuf[4096];
        char *up = ubuf;
        int any_unwind = 0;
        size_t c_idx;
        size_t v_idx;
        ubuf[0] = '\0';
        up += CDD_SNPRINTF(up, sizeof(ubuf), "{ ");
        for (c_idx = num_cleanups; c_idx > 0; c_idx--) {
          if (cleanups[c_idx - 1].depth >= target_depth) {
            up += CDD_SNPRINTF(up, sizeof(ubuf) - (size_t)(up - ubuf),
                               "%.*s(&%.*s); ",
                               (int)cleanups[c_idx - 1].func_length,
                               cleanups[c_idx - 1].func_name,
                               (int)cleanups[c_idx - 1].var_length,
                               cleanups[c_idx - 1].var_name);
            any_unwind = 1;
          }
        }
        if (config && config->fallback_vla_to_malloc) {
          for (v_idx = num_vlas; v_idx > 0; v_idx--) {
            if (vlas[v_idx - 1].depth >= target_depth) {
              up += CDD_SNPRINTF(up, sizeof(ubuf) - (size_t)(up - ubuf),
                                 "free(%.*s); ", (int)vlas[v_idx - 1].length,
                                 vlas[v_idx - 1].name);
              any_unwind = 1;
            }
          }
        }
        if (any_unwind) {
          const char *pooled_kw = NULL;
          up += CDD_SNPRINTF(up, sizeof(ubuf) - (size_t)(up - ubuf), "%s",
                             is_cont ? "continue" : "break");
          rc = cdd_pool_string_safe(tree, ubuf, &pooled_kw);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, t, t->kind, pooled_kw,
                                       strlen(pooled_kw));
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 1],
                                       CDD_TOKEN_SEMICOLON, "; }", 3);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    } else if (t->kind == CDD_TOKEN_KEYWORD_RETURN) {
      if (num_cleanups > 0 ||
          (config && config->fallback_vla_to_malloc && num_vlas > 0)) {
        size_t k;
        for (k = i + 1; k < tree->base_tokens->size; k++) {
          if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_SEMICOLON) {
            int has_expr = (k > i + 1);
            char buf[4096] = {0};
            char *p = buf;
            size_t c_idx, v_idx;

            if (has_expr) {
              char rtype[160];
              char open_ret[224];
              const char *pooled_open = NULL;
              rtype[0] = '\0';
              if (enclosing_fn_ret[0] != '\0' &&
                  strcmp(enclosing_fn_ret, "void") != 0) {
                CDD_SNPRINTF(rtype, sizeof(rtype), "%s", enclosing_fn_ret);
              } else {
                size_t rc_cidx = 0;
                cdd_cst_node_t *ret_owner = NULL;
                int ev_ok = 0;
                rc = gnu_opt_find_node(tree->root, t, &rc_cidx, &ret_owner);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                rc = gnu_opt_eval_type_scoped(
                    ctx_p, ret_owner, &tree->base_tokens->tokens[i + 1],
                    k - (i + 1), CDD_CST_TYPE_MODE_RVALUE, rtype, sizeof(rtype),
                    NULL, &ev_ok);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (!ev_ok || rtype[0] == '\0' || strcmp(rtype, "void") == 0) {
                  CDD_SNPRINTF(rtype, sizeof(rtype), "int");
                }
              }
              CDD_SNPRINTF(open_ret, sizeof(open_ret), "{ %s __cdd_ret = (",
                           rtype);
              rc = cdd_pool_string_safe(tree, open_ret, &pooled_open);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = replace_token_with_text(tree, t, t->kind, pooled_open,
                                           strlen(pooled_open));
              if (rc != CDD_C_SUCCESS)
                return rc;
#if defined(_MSC_VER)
              strcpy_s(p, sizeof(buf) - (size_t)(p - buf), "); ");
#else
              strcpy(p, "); ");
#endif
              p += 3;
            } else {
              rc = replace_token_with_text(tree, t, t->kind, "{ ", 2);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }

            for (c_idx = num_cleanups; c_idx > 0; c_idx--) {
              p += CDD_SNPRINTF(p, sizeof(buf) - (size_t)(p - buf),
                                "%.*s(&%.*s); ",
                                (int)cleanups[c_idx - 1].func_length,
                                cleanups[c_idx - 1].func_name,
                                (int)cleanups[c_idx - 1].var_length,
                                cleanups[c_idx - 1].var_name);
            }
            if (config && config->fallback_vla_to_malloc) {
              for (v_idx = num_vlas; v_idx > 0; v_idx--) {
                p += CDD_SNPRINTF(p, sizeof(buf) - (size_t)(p - buf),
                                  "free(%.*s); ", (int)vlas[v_idx - 1].length,
                                  vlas[v_idx - 1].name);
              }
            }

            if (has_expr) {
#if defined(_MSC_VER)
              strcpy_s(p, sizeof(buf) - (size_t)(p - buf),
                       "return __cdd_ret; }");
#else
              strcpy(p, "return __cdd_ret; }");
#endif
              p += 19;
            } else {
#if defined(_MSC_VER)
              strcpy_s(p, sizeof(buf) - (size_t)(p - buf), "return; }");
#else
              strcpy(p, "return; }");
#endif
              p += 9;
            }
            {
              char *dup;
              const char *pooled = NULL;
              rc = gnu_malloc(strlen(buf) + 1, (void **)&dup);
              if (rc != CDD_C_SUCCESS)
                return rc;
#if defined(_MSC_VER)
              strcpy_s(dup, strlen(buf) + 1, buf);
#else
              strcpy(dup, buf);
#endif
              rc = cdd_pool_string_safe(tree, dup, &pooled);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(dup);
                return rc;
              }
              C_CDD_FREE(dup);
              rc = replace_token_with_text(tree, &tree->base_tokens->tokens[k],
                                           tree->base_tokens->tokens[k].kind,
                                           pooled, strlen(buf));
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (k + 1 < tree->base_tokens->size &&
                  tree->base_tokens->tokens[k + 1].kind == CDD_TOKEN_RBRACE &&
                  (tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_LBRACE ||
                   tree->base_tokens->tokens[i - 1].kind ==
                       CDD_TOKEN_SEMICOLON ||
                   tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_RBRACE)) {
                last_uncond_ret_rbrace = k + 1;
              }
            }
            break;
          }
        }
      } else if (current_depth > 0 && strcmp(enclosing_fn_ret, "void") == 0) {
        size_t k;
        int pd = 0;
        int has_void_expr = 0;
        for (k = i + 1; k < tree->base_tokens->size; k++) {
          enum cdd_token_kind_t tk = tree->base_tokens->tokens[k].kind;
          if (tk == CDD_TOKEN_LPAREN || tk == CDD_TOKEN_LBRACKET ||
              tk == CDD_TOKEN_LBRACE) {
            pd++;
            has_void_expr = 1;
          } else if (tk == CDD_TOKEN_RPAREN || tk == CDD_TOKEN_RBRACKET) {
            if (pd > 0)
              pd--;
          } else if (tk == CDD_TOKEN_RBRACE) {
            if (pd == 0)
              break;
            pd--;
          } else if (pd == 0 && tk == CDD_TOKEN_SEMICOLON) {
            if (has_void_expr) {
              rc = replace_token_with_text(tree, t, CDD_TOKEN_OTHER, "{ ", 2);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = replace_token_with_text(tree, &tree->base_tokens->tokens[k],
                                           CDD_TOKEN_SEMICOLON, "; return; }",
                                           11);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            break;
          } else if (tree->base_tokens->tokens[k].length > 0) {
            has_void_expr = 1;
          }
        }
      }
    } else if (t->kind == CDD_TOKEN_KEYWORD_GOTO) {
      if (num_cleanups > 0) {
        rc = replace_token_with_text(
            tree, t, t->kind,
            "/* warning: goto cross-scope cleanups unsupported */ goto", 57);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }

      if (num_vlas > 0) {
        rc = replace_token_with_text(
            tree, t, t->kind,
            "/* warning: goto crossing VLA scopes unsupported */ goto", 56);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    } else if (t->kind == CDD_TOKEN_IDENTIFIER && t->length == 7 &&
               memcmp(t->start, "longjmp", 7) == 0) {
      if (num_cleanups > 0) {
        rc = replace_token_with_text(
            tree, t, t->kind,
            "/* warning: longjmp bypasses cleanups */ longjmp", 48);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    } else if (t->kind == CDD_TOKEN_KEYWORD___LABEL__) {
      rc = replace_token_with_text(tree, t, t->kind, "", 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
      i++;
      while (i < tree->base_tokens->size) {
        cdd_token_t *nt = &tree->base_tokens->tokens[i];
        if (nt->kind == CDD_TOKEN_IDENTIFIER) {
          if (num_local_labels < MAX_LOCAL_LABELS) {
            local_labels[num_local_labels].name = nt->start;
            local_labels[num_local_labels].length = nt->length;
            local_labels[num_local_labels].depth = current_depth;
            {
              char *p = local_labels[num_local_labels].rename;
#if defined(_MSC_VER)
              strcpy_s(p, sizeof(local_labels[num_local_labels].rename),
                       "__cdd_ll_");
#else
              strcpy(p, "__cdd_ll_");
#endif
              p += 9;
              memcpy(p, nt->start, nt->length);
              p += nt->length;
              *p++ = '_';
              rc = cdd_append_int(p, ++label_counter, &p);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            num_local_labels++;
          }
          rc = replace_token_with_text(tree, nt, nt->kind, "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (nt->kind == CDD_TOKEN_COMMA) {
          rc = replace_token_with_text(tree, nt, nt->kind, "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (nt->kind == CDD_TOKEN_SEMICOLON) {
          rc = replace_token_with_text(tree, nt, nt->kind, "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
          break;
        } else {
          break;
        }
        i++;
      }
    } else if (t->kind == CDD_TOKEN_IDENTIFIER && num_local_labels > 0) {
      int is_label_ref = 0;
      if (tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_KEYWORD_GOTO) {
        is_label_ref = 1;
      } else if (tree->base_tokens->tokens[i - 1].length == 1 &&
                 tree->base_tokens->tokens[i - 1].start[0] == '&' &&
                 tree->base_tokens->tokens[i - 2].length == 1 &&
                 tree->base_tokens->tokens[i - 2].start[0] == '&') {
        is_label_ref = 1;
      } else if (i + 1 < tree->base_tokens->size &&
                 tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_COLON) {
        is_label_ref = 1;
      }

      if (is_label_ref) {
        size_t j;
        for (j = num_local_labels; j-- > 0;) {
          if (local_labels[j].length == t->length &&
              memcmp(local_labels[j].name, t->start, t->length) == 0) {
            char *dup;
            const char *pooled = NULL;
            rc = gnu_malloc(strlen(local_labels[j].rename) + 1, (void **)&dup);
            if (rc != CDD_C_SUCCESS)
              return rc;
#if defined(_MSC_VER)
            strcpy_s(dup, strlen(local_labels[j].rename) + 1,
                     local_labels[j].rename);
#else
            strcpy(dup, local_labels[j].rename);
#endif
            rc = cdd_pool_string_safe(tree, dup, &pooled);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(dup);
              return rc;
            }
            C_CDD_FREE(dup);
            rc = replace_token_with_text(tree, t, t->kind, pooled,
                                         strlen(local_labels[j].rename));
            if (rc != CDD_C_SUCCESS)
              return rc;
            break;
          }
        }
      }
    }

    if (t->kind == CDD_TOKEN_LBRACKET && i > 0 &&
        i + 2 < tree->base_tokens->size) {
      cdd_token_t *prev = &tree->base_tokens->tokens[i - 1];
      cdd_token_t *next = &tree->base_tokens->tokens[i + 1];
      cdd_token_t *semi = &tree->base_tokens->tokens[i + 2];
      if (!(config && (config->with_auto_win_msvc ||
                       config->target_profile != CDD_TARGET_PROFILE_DEFAULT)) &&
          prev->kind == CDD_TOKEN_IDENTIFIER &&
          next->kind == CDD_TOKEN_IDENTIFIER) {
        int dims = 0;
        size_t k = i;
        char size_expr[256] = {0};
        char *p_sz = size_expr;
        while (k + 2 < tree->base_tokens->size &&
               tree->base_tokens->tokens[k].kind == CDD_TOKEN_LBRACKET &&
               tree->base_tokens->tokens[k + 1].kind == CDD_TOKEN_IDENTIFIER &&
               tree->base_tokens->tokens[k + 2].kind == CDD_TOKEN_RBRACKET) {
          if (dims > 0) {
            *p_sz++ = ' ';
            *p_sz++ = '*';
            *p_sz++ = ' ';
          }
          memcpy(p_sz, tree->base_tokens->tokens[k + 1].start,
                 tree->base_tokens->tokens[k + 1].length);
          p_sz += tree->base_tokens->tokens[k + 1].length;
          dims++;
          k += 3;
        }
        *p_sz = '\0';
        if (dims > 0 && k < tree->base_tokens->size) {
          cdd_token_t *end_tok = &tree->base_tokens->tokens[k];
          if (end_tok->kind == CDD_TOKEN_SEMICOLON) {
            size_t child_idx;
            cdd_cst_node_t *owning_node = NULL;
            int use_malloc = (config && config->fallback_vla_to_malloc) ? 1 : 0;
            char snip[640];
            rc = gnu_find_node(tree->root, prev, &child_idx, &owning_node);
            if (rc != CDD_C_SUCCESS)
              return rc;
            CDD_SNPRINTF(snip, sizeof(snip),
                         "*%.*s = %s((%s) * sizeof(*%.*s));", (int)prev->length,
                         (const char *)prev->start,
                         use_malloc ? "malloc" : "alloca", size_expr,
                         (int)prev->length, (const char *)prev->start);
            rc = gnu_splice_snippet_at(tree, &owning_node, child_idx, 0, snip);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (use_malloc && num_vlas < MAX_VLAS) {
              vlas[num_vlas].name = prev->start;
              vlas[num_vlas].length = prev->length;
              vlas[num_vlas].depth = current_depth;
              num_vlas++;
            }
            rc = replace_token_with_text(tree, prev, prev->kind, "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(tree, end_tok, end_tok->kind, "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
            {
              size_t wipe;
              for (wipe = i; wipe < k; wipe++) {
                tree->base_tokens->tokens[wipe].length = 0;
              }
            }
          } else if (end_tok->kind == CDD_TOKEN_COMMA ||
                     end_tok->kind == CDD_TOKEN_RPAREN) {
            /* VLA parameter */
            size_t wipe;
            for (wipe = i; wipe < k; wipe++) {
              if (tree->base_tokens->tokens[wipe].kind ==
                  CDD_TOKEN_IDENTIFIER) {
                tree->base_tokens->tokens[wipe].length = 0;
              }
            }
          }
        }
      } else if (i >= 2 && prev->kind == CDD_TOKEN_IDENTIFIER &&
                 (tree->base_tokens->tokens[i - 2].kind == CDD_TOKEN_STAR ||
                  tree->base_tokens->tokens[i - 2].kind ==
                      CDD_TOKEN_IDENTIFIER ||
                  tree->base_tokens->tokens[i - 2].kind ==
                      CDD_TOKEN_KEYWORD_INT) &&
                 next->kind == CDD_TOKEN_NUMBER && next->length == 1 &&
                 next->start[0] == '0' && semi->kind == CDD_TOKEN_RBRACKET &&
                 i + 3 < tree->base_tokens->size &&
                 tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_SEMICOLON) {
        int found_rbrace =
            (i + 4 < tree->base_tokens->size &&
             tree->base_tokens->tokens[i + 4].kind == CDD_TOKEN_RBRACE);
        if (found_rbrace) {
          rc = replace_token_with_text(tree, next, next->kind, "1", 1);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          rc = replace_token_with_text(
              tree, next, next->kind,
              "-1 /* zero-length array in middle of struct */", 46);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    }
  }

  /* Lower GNU `&&label` and `goto *expr` per function body */
  {
    size_t fi = 0;
    while (fi < tree->base_tokens->size) {
      if (tree->base_tokens->tokens[fi].kind == CDD_TOKEN_LBRACE && fi > 0 &&
          tree->base_tokens->tokens[fi - 1].kind == CDD_TOKEN_RPAREN) {
        size_t fn_lb = fi;
        size_t fn_rb = 0;
        int bd = 0;
        size_t k;
        for (k = fn_lb; k < tree->base_tokens->size; k++) {
          if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_LBRACE)
            bd++;
          else if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_RBRACE) {
            bd--;
            if (bd == 0) {
              fn_rb = k;
              break;
            }
          }
        }
        if (fn_rb > fn_lb) {
          char lbl_names[64][128];
          size_t num_lbls = 0;
          int has_cgoto = 0;
          int has_addr_lbl = 0;

          /* Collect defined labels & detect `goto *` / `&&lbl` */
          for (k = fn_lb + 1; k < fn_rb; k++) {
            cdd_token_t *tk = &tree->base_tokens->tokens[k];
            if (tk->kind == CDD_TOKEN_KEYWORD_GOTO && k + 1 < fn_rb &&
                tree->base_tokens->tokens[k + 1].kind == CDD_TOKEN_STAR) {
              has_cgoto = 1;
            }
            if (tk->kind == CDD_TOKEN_IDENTIFIER && k + 1 < fn_rb &&
                tree->base_tokens->tokens[k + 1].kind == CDD_TOKEN_COLON &&
                (tree->base_tokens->tokens[k - 1].kind == CDD_TOKEN_LBRACE ||
                 tree->base_tokens->tokens[k - 1].kind == CDD_TOKEN_RBRACE ||
                 tree->base_tokens->tokens[k - 1].kind == CDD_TOKEN_SEMICOLON ||
                 tree->base_tokens->tokens[k - 1].kind == CDD_TOKEN_COLON ||
                 tree->base_tokens->tokens[k - 1].kind == CDD_TOKEN_RPAREN ||
                 tree->base_tokens->tokens[k - 1].kind ==
                     CDD_TOKEN_KEYWORD_ELSE ||
                 (tree->base_tokens->tokens[k - 1].kind >=
                      CDD_TOKEN_PREPROC_INCLUDE &&
                  tree->base_tokens->tokens[k - 1].kind <=
                      CDD_TOKEN_PREPROC_PRAGMA)) &&
                !(tk->length == 7 && memcmp(tk->start, "default", 7) == 0) &&
                num_lbls < 64 && tk->length < 127) {
              size_t li;
              int exists = 0;
              for (li = 0; li < num_lbls; li++) {
                if (strlen(lbl_names[li]) == tk->length &&
                    memcmp(lbl_names[li], tk->start, tk->length) == 0) {
                  exists = 1;
                  break;
                }
              }
              if (!exists) {
                memcpy(lbl_names[num_lbls], tk->start, tk->length);
                lbl_names[num_lbls][tk->length] = '\0';
                num_lbls++;
              }
            }
          }

          for (k = fn_lb + 1; k + 2 < fn_rb; k++) {
            cdd_token_t *t2 = &tree->base_tokens->tokens[k + 2];
            int is_addr_lbl = 0;
            rc = unroll_is_addr_label_site(tree->base_tokens->tokens, k,
                                           &is_addr_lbl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_addr_lbl) {
              size_t li;
              int is_lbl = 0;
              for (li = 0; li < num_lbls; li++) {
                if (strlen(lbl_names[li]) == t2->length &&
                    memcmp(lbl_names[li], t2->start, t2->length) == 0) {
                  is_lbl = 1;
                  break;
                }
              }
              if (!is_lbl) {
                enum cdd_token_kind_t pk =
                    tree->base_tokens->tokens[k - 1].kind;
                if (pk == CDD_TOKEN_ASSIGN || pk == CDD_TOKEN_COMMA ||
                    pk == CDD_TOKEN_LBRACE || pk == CDD_TOKEN_LBRACKET ||
                    pk == CDD_TOKEN_COLON || pk == CDD_TOKEN_KEYWORD_RETURN) {
                  if (num_lbls < 64) {
                    memcpy(lbl_names[num_lbls], t2->start, t2->length);
                    lbl_names[num_lbls][t2->length] = '\0';
                    num_lbls++;
                    is_lbl = 1;
                  }
                }
              }
              if (is_lbl)
                has_addr_lbl = 1;
            }
          }

          if (has_addr_lbl) {
            for (k = fn_lb + 1; k + 2 < fn_rb; k++) {
              cdd_token_t *t0 = &tree->base_tokens->tokens[k];
              cdd_token_t *t1 = &tree->base_tokens->tokens[k + 1];
              cdd_token_t *t2 = &tree->base_tokens->tokens[k + 2];
              int is_addr_lbl = 0;
              rc = unroll_is_addr_label_site(tree->base_tokens->tokens, k,
                                             &is_addr_lbl);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (is_addr_lbl) {
                size_t li;
                for (li = 0; li < num_lbls; li++) {
                  if (strlen(lbl_names[li]) == t2->length &&
                      memcmp(lbl_names[li], t2->start, t2->length) == 0) {
                    char id_buf[64];
                    const char *pooled_id = NULL;
                    CDD_SNPRINTF(id_buf, sizeof(id_buf), "((void *)(size_t)%u)",
                                 (unsigned int)(li + 1));
                    rc = cdd_pool_string_safe(tree, id_buf, &pooled_id);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    rc = replace_token_with_text(tree, t0, CDD_TOKEN_IDENTIFIER,
                                                 pooled_id, strlen(pooled_id));
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    rc = replace_token_with_text(tree, t1, t1->kind, "", 0);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    rc = replace_token_with_text(tree, t2, t2->kind, "", 0);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    k += 2;
                    break;
                  }
                }
              }
            }
          }

          if (has_cgoto) {
            char *sw_buf = NULL;
            size_t sw_cap = num_lbls * 160 + 256;
            size_t sw_len = 0;
            size_t li;
            const char *pooled_lb = NULL;
            const char *pooled_rb = NULL;
            char lb_buf[128];

            for (k = fn_lb + 1; k + 1 < fn_rb; k++) {
              cdd_token_t *gk = &tree->base_tokens->tokens[k];
              if (gk->kind == CDD_TOKEN_KEYWORD_GOTO &&
                  tree->base_tokens->tokens[k + 1].kind == CDD_TOKEN_STAR) {
                size_t semi_k = k + 2;
                while (semi_k < fn_rb &&
                       tree->base_tokens->tokens[semi_k].kind !=
                           CDD_TOKEN_SEMICOLON) {
                  semi_k++;
                }
                if (semi_k < fn_rb) {
                  rc = replace_token_with_text(
                      tree, gk, CDD_TOKEN_IDENTIFIER,
                      "{ __cdd_cgoto_target = (int)(size_t)(", 37);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = replace_token_with_text(
                      tree, &tree->base_tokens->tokens[k + 1], CDD_TOKEN_STAR,
                      "", 0);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = replace_token_with_text(
                      tree, &tree->base_tokens->tokens[semi_k],
                      CDD_TOKEN_SEMICOLON, "); goto __cdd_cgoto_dispatch; }",
                      31);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  k = semi_k;
                }
              }
            }

            CDD_SNPRINTF(lb_buf, sizeof(lb_buf),
                         "%.*s int __cdd_cgoto_target = 0;",
                         (int)tree->base_tokens->tokens[fn_lb].length,
                         (const char *)tree->base_tokens->tokens[fn_lb].start);
            rc = cdd_pool_string_safe(tree, lb_buf, &pooled_lb);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = replace_token_with_text(
                tree, &tree->base_tokens->tokens[fn_lb], CDD_TOKEN_LBRACE,
                pooled_lb, strlen(pooled_lb));
            if (rc != CDD_C_SUCCESS)
              return rc;

            rc = gnu_malloc(sw_cap, (void **)&sw_buf);
            if (rc != CDD_C_SUCCESS)
              return rc;
            sw_len += (size_t)CDD_SNPRINTF(
                sw_buf, sw_cap,
                "if (0) { __cdd_cgoto_dispatch: switch (__cdd_cgoto_target) "
                "{ ");
            for (li = 0; li < num_lbls; li++) {
              sw_len += (size_t)CDD_SNPRINTF(
                  sw_buf + sw_len, sw_cap - sw_len, "case %u: goto %s; ",
                  (unsigned int)(li + 1), lbl_names[li]);
            }
            sw_len += (size_t)CDD_SNPRINTF(
                sw_buf + sw_len, sw_cap - sw_len, "default: break; } } %.*s",
                (int)tree->base_tokens->tokens[fn_rb].length,
                (const char *)tree->base_tokens->tokens[fn_rb].start);
            rc = cdd_pool_string_safe(tree, sw_buf, &pooled_rb);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(sw_buf);
              return rc;
            }
            C_CDD_FREE(sw_buf);
            rc = replace_token_with_text(
                tree, &tree->base_tokens->tokens[fn_rb], CDD_TOKEN_RBRACE,
                pooled_rb, strlen(pooled_rb));
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          fi = fn_rb + 1;
          continue;
        }
      }
      fi++;
    }
  }

  return CDD_C_SUCCESS;
}

/*
 * @brief Standardizes GNU scope/statement extensions without pre-built context.
 */
cdd_c_error_t gnu_standardize_unroll(cdd_cst_tree_t *tree,
                                     const cdd_transform_config_t *config) {
  struct gnu_standardizer_ctx_t local_ctx;
  memset(&local_ctx, 0, sizeof(local_ctx));
  local_ctx.config = config;
  return gnu_standardize_unroll_ctx(tree, &local_ctx);
}
