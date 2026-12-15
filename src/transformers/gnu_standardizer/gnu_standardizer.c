/**
 * @file gnu_standardizer.c
 * @brief Implementation of the GNU standardizer transformer orchestrator.
 */

/* clang-format off */
#include "gnu_standardizer_internal.h"
/* clang-format on */

/**
 * @brief Frees a shallow CST node shell (`*_free` destructor alias).
 *
 * @param[in,out] n CST node shell to free.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_node_only_free(cdd_cst_node_t *n) {
  return cdd_cst_free_node_only(n);
}

/**
 * @brief Name and C type pair for dynamically collected scope variables.
 */
struct gnu_var_entry_t {
  char name[96];  /**< Variable identifier */
  char type[128]; /**< Canonical C type string */
};

/**
 * @brief Dynamically grown inner and outer variable tables for nested-function
 * frame lifting.
 */
struct gnu_nested_vars_t {
  char (*inner_vars)[96];        /**< Heap array of inner variable names */
  size_t num_inner;              /**< Active inner variable count */
  size_t cap_inner;              /**< Allocated capacity of `inner_vars` */
  struct gnu_var_entry_t *outer; /**< Heap array of outer variables */
  size_t num_outer;              /**< Active outer variable count */
  size_t cap_outer;              /**< Allocated capacity of `outer` */
};

/**
 * @brief Appends a `(name, type)` pair to a dynamically grown `gnu_var_entry_t`
 * vector.
 *
 * @param[in,out] io_items Address of heap array pointer.
 * @param[in,out] io_num Address of active count.
 * @param[in,out] io_cap Address of allocated capacity.
 * @param[in] name Variable identifier.
 * @param[in] type Variable C type string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t
gnu_push_var_entry(struct gnu_var_entry_t **io_items, size_t *io_num,
                   size_t *io_cap, const char *name, const char *type) {
  if (*io_num >= *io_cap) {
    size_t new_cap = (*io_cap == 0) ? 8u : (*io_cap * 2u);
    void *raw = NULL;
    cdd_c_error_t rc =
        gnu_malloc(new_cap * sizeof(struct gnu_var_entry_t), &raw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*io_num > 0) {
      memcpy(raw, *io_items, (*io_num) * sizeof(struct gnu_var_entry_t));
    }
    C_CDD_FREE(*io_items);
    *io_items = (struct gnu_var_entry_t *)raw;
    *io_cap = new_cap;
  }
  CDD_SNPRINTF((*io_items)[*io_num].name, sizeof((*io_items)[0].name), "%.95s",
               name);
  CDD_SNPRINTF((*io_items)[*io_num].type, sizeof((*io_items)[0].type), "%.127s",
               type ? type : "int");
  (*io_num)++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a variable name to `nv->inner_vars`, growing the heap buffer
 * as needed.
 *
 * @param[in,out] nv Nested-variable accumulator.
 * @param[in] name Inner variable identifier.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t gnu_push_inner_var(struct gnu_nested_vars_t *nv,
                                                   const char *name) {
  if (nv->num_inner >= nv->cap_inner) {
    size_t new_cap = (nv->cap_inner == 0) ? 8u : (nv->cap_inner * 2u);
    void *raw = NULL;
    cdd_c_error_t rc = gnu_malloc(new_cap * sizeof(*nv->inner_vars), &raw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (nv->num_inner > 0) {
      memcpy(raw, nv->inner_vars, nv->num_inner * sizeof(*nv->inner_vars));
    }
    C_CDD_FREE(nv->inner_vars);
    nv->inner_vars = (char(*)[96])raw;
    nv->cap_inner = new_cap;
  }
  CDD_SNPRINTF(nv->inner_vars[nv->num_inner], 96, "%.95s", name);
  nv->num_inner++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Recursively collects `CDD_CST_SYMBOL_VARIABLE` names and types from
 * scope subtree `sc` into dynamically grown inner (`inside func`) and outer
 * (`inside parent_func` but outside `func`) vectors.
 *
 * @param[in] sc Current scope node.
 * @param[in] parent_func Enclosing outer function CST node.
 * @param[in] func Nested function CST node.
 * @param[in] in_p Non-zero when inside `parent_func`'s scope subtree.
 * @param[in] in_f Non-zero when inside `func`'s scope subtree.
 * @param[in,out] nv Dynamic nested-variable accumulator.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t gnu_collect_nested_scope_vars(
    const cdd_cst_scope_t *sc, const cdd_cst_node_t *parent_func,
    const cdd_cst_node_t *func, int in_p, int in_f,
    struct gnu_nested_vars_t *nv) {
  const cdd_cst_symbol_t *sym;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (sc->ast_node == parent_func)
    in_p = 1;
  if (sc->ast_node == func)
    in_f = 1;
  for (sym = sc->symbols; sym; sym = sym->next) {
    if (sym->kind == CDD_CST_SYMBOL_VARIABLE && strlen(sym->name) < 96) {
      if (in_f) {
        rc = gnu_push_inner_var(nv, sym->name);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (in_p) {
        rc = gnu_push_var_entry(&nv->outer, &nv->num_outer, &nv->cap_outer,
                                sym->name, sym->type_str);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  for (i = 0; i < sc->num_children; i++) {
    rc = gnu_collect_nested_scope_vars(sc->children[i], parent_func, func, in_p,
                                       in_f, nv);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `p` is a C++ `extern "C" { ... }` or
 * `extern "C++" { ... }` linkage specification node rather than a C function
 * definition.
 *
 * @param[in] p Candidate `CDD_CST_FUNCTION_DEFINITION` node.
 * @param[out] out_is_linkage Receives 1 if `p` is an `extern "C"`/`"C++"`
 * linkage node, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
gnu_is_extern_linkage_node(const cdd_cst_node_t *p, int *out_is_linkage) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_linkage = 0;
  if (p->kind == CDD_CST_FUNCTION_DEFINITION && p->num_children >= 3 &&
      p->children[1].kind == CDD_CST_CHILD_TOKEN &&
      p->children[1].val.token->kind == CDD_TOKEN_STRING) {
    *out_is_linkage = 1;
  }
  return CDD_C_SUCCESS;
}
/**
 * @brief Checks if `func` (`func->parent->kind == CDD_CST_BLOCK`) is a genuine
 * GNU nested function definition rather than a control-flow statement (`if`,
 * `while`, `switch`), label/case-prefixed macro block, or aggregate block.
 *
 * @param[in] func Candidate `CDD_CST_FUNCTION_DEFINITION` node.
 * @param[in] name_tok Identifier token immediately preceding `(`.
 * @param[in] lparen_child_idx Index of `(` child in `func->children`.
 * @param[out] out_is_nested_fn Receives 1 if genuine nested function.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_is_real_nested_fn(const cdd_cst_node_t *func,
                                           const cdd_token_t *name_tok,
                                           size_t lparen_child_idx,
                                           int *out_is_nested_fn) {
  static const char *const k_non_fn[] = {"if",
                                         "else",
                                         "for",
                                         "while",
                                         "do",
                                         "switch",
                                         "case",
                                         "default",
                                         "return",
                                         "goto",
                                         "break",
                                         "continue",
                                         "catch",
                                         "typedef",
                                         "sizeof",
                                         "typeof",
                                         "__typeof",
                                         "__typeof__",
                                         "typeof_unqual",
                                         "__typeof_unqual__",
                                         "__attribute__",
                                         "__attribute",
                                         "__declspec",
                                         "_Alignas",
                                         "_Alignof",
                                         "__alignof",
                                         "__alignof__",
                                         "__aligned",
                                         "__packed",
                                         "PACKED",
                                         "__unused",
                                         "__dead2",
                                         "__pure2",
                                         "__section"};
  size_t k;
  int has_body = 0;
  int has_ret_spec = 0;
  size_t rparen_child_idx = 0;
  int pd = 1;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_nested_fn = 0;
  if (name_tok->kind != CDD_TOKEN_IDENTIFIER || lparen_child_idx < 2) {
    return CDD_C_SUCCESS;
  }
  for (k = 0; k < sizeof(k_non_fn) / sizeof(k_non_fn[0]); k++) {
    size_t kl = strlen(k_non_fn[k]);
    if (name_tok->length == kl && memcmp(name_tok->start, k_non_fn[k], kl) == 0)
      return CDD_C_SUCCESS;
  }
  for (k = 0; k < lparen_child_idx; k++) {
    if (func->children[k].kind == CDD_CST_CHILD_TOKEN) {
      const cdd_token_t *tk = func->children[k].val.token;
      size_t nk;
      if (tk->kind == CDD_TOKEN_ASSIGN || tk->kind == CDD_TOKEN_SEMICOLON ||
          tk->kind == CDD_TOKEN_COLON ||
          (tk->kind >= CDD_TOKEN_KEYWORD_IF &&
           tk->kind <= CDD_TOKEN_KEYWORD_GOTO) ||
          tk->kind == CDD_TOKEN_NUMBER || tk->kind == CDD_TOKEN_STRING ||
          tk->kind == CDD_TOKEN_CHAR) {
        return CDD_C_SUCCESS;
      }
      for (nk = 0; nk < sizeof(k_non_fn) / sizeof(k_non_fn[0]); nk++) {
        size_t nkl = strlen(k_non_fn[nk]);
        if (tk->length == nkl && memcmp(tk->start, k_non_fn[nk], nkl) == 0)
          return CDD_C_SUCCESS;
      }
      if (k + 1 < lparen_child_idx) {
        int is_tkw = 0;
        rc = gnu_is_type_kw_tok(tk, &is_tkw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_tkw || tk->kind == CDD_TOKEN_IDENTIFIER)
          has_ret_spec = 1;
      }
    }
  }
  if (!has_ret_spec)
    return CDD_C_SUCCESS;

  for (k = lparen_child_idx + 1; k < func->num_children; k++) {
    if (func->children[k].kind == CDD_CST_CHILD_TOKEN) {
      const cdd_token_t *tk = func->children[k].val.token;
      if (tk->kind == CDD_TOKEN_LPAREN)
        pd++;
      else if (tk->kind == CDD_TOKEN_RPAREN) {
        pd--;
        if (pd == 0) {
          rparen_child_idx = k;
          break;
        }
      }
    }
  }

  /* Validate parameter list inside `( ... )`: accept `()`, `(void)`, or typed
     parameters with no expression operators/literals outside `[...]`. */
  {
    size_t total_ptoks = 0;
    const cdd_token_t *only_ptok = NULL;
    size_t seg_toks = 0;
    int seg_has_type_kw = 0;
    int seg_dots = 0;
    int inner_pd = 0;
    int inner_bd = 0;
    for (k = lparen_child_idx + 1; k < rparen_child_idx; k++) {
      const cdd_token_t *tk = func->children[k].val.token;
      int is_tkw = 0;
      total_ptoks++;
      only_ptok = tk;
      if (tk->kind == CDD_TOKEN_LPAREN)
        inner_pd++;
      else if (tk->kind == CDD_TOKEN_RPAREN)
        inner_pd--;
      else if (tk->kind == CDD_TOKEN_LBRACKET)
        inner_bd++;
      else if (tk->kind == CDD_TOKEN_RBRACKET)
        inner_bd--;
      else if (inner_pd == 0 && inner_bd == 0 && tk->kind == CDD_TOKEN_COMMA) {
        if (!(seg_dots == 3 || seg_toks >= 2 || seg_has_type_kw))
          return CDD_C_SUCCESS;
        seg_toks = 0;
        seg_has_type_kw = 0;
        seg_dots = 0;
        continue;
      }
      if (inner_bd == 0 &&
          (tk->kind == CDD_TOKEN_LT || tk->kind == CDD_TOKEN_GT ||
           tk->kind == CDD_TOKEN_EQ || tk->kind == CDD_TOKEN_NEQ ||
           tk->kind == CDD_TOKEN_PLUS || tk->kind == CDD_TOKEN_MINUS ||
           tk->kind == CDD_TOKEN_SLASH || tk->kind == CDD_TOKEN_ASSIGN ||
           tk->kind == CDD_TOKEN_COLON || tk->kind == CDD_TOKEN_STRING ||
           tk->kind == CDD_TOKEN_CHAR || tk->kind == CDD_TOKEN_NUMBER ||
           tk->kind == CDD_TOKEN_OTHER)) {
        return CDD_C_SUCCESS;
      }
      if (tk->kind == CDD_TOKEN_DOT) {
        seg_dots++;
      } else {
        rc = gnu_is_type_kw_tok(tk, &is_tkw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (is_tkw)
          seg_has_type_kw = 1;
        seg_toks++;
      }
    }
    if (total_ptoks == 1) {
      if (!(only_ptok->length == 4 &&
            memcmp(only_ptok->start, "void", 4) == 0)) {
        int is_tkw = 0;
        rc = gnu_is_type_kw_tok(only_ptok, &is_tkw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_tkw)
          return CDD_C_SUCCESS;
      }
    } else if (total_ptoks > 1) {
      if (!(seg_dots == 3 || seg_toks >= 2 || seg_has_type_kw))
        return CDD_C_SUCCESS;
    }
  }

  for (k = rparen_child_idx + 1; k < func->num_children && !has_body; k++) {
    if (func->children[k].kind == CDD_CST_CHILD_NODE &&
        func->children[k].val.node->kind == CDD_CST_BLOCK) {
      has_body = 1;
    }
  }
  *out_is_nested_fn = has_body;
  return CDD_C_SUCCESS;
}

/**
 * @brief Collects all base token indices belonging to the subtree rooted at
 * `node` (min and max indices in `tree->base_tokens`).
 *
 * @param[in] tree CST tree.
 * @param[in] node Subtree root.
 * @param[out] out_min Minimum base token index.
 * @param[out] out_max Maximum base token index.
 * @param[out] out_found Receives 1 if at least one base token was found.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t gnu_node_token_span(const cdd_cst_tree_t *tree,
                                         const cdd_cst_node_t *node,
                                         size_t *out_min, size_t *out_max,
                                         int *out_found) {
  size_t i;
  const cdd_token_t *base = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      const cdd_token_t *tk = node->children[i].val.token;
      size_t bi;
      for (bi = 0; bi < total; bi++) {
        if (&base[bi] == tk) {
          if (!*out_found) {
            *out_min = bi;
            *out_found = 1;
          }
          *out_max = bi;
          break;
        }
      }
    } else {
      rc = gnu_node_token_span(tree, node->children[i].val.node, out_min,
                               out_max, out_found);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lifts a non-trampoline nested function `func` to `static` file scope
 * before its top-level enclosing statement, synthesizing a frame struct when
 * outer local variables of `parent_func` are captured.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] gctx Optional GNU standardizer context.
 * @param[in,out] func Nested function CST node.
 * @param[in] parent_func Enclosing outer function definition (or NULL).
 * @param[in] name_tok Function name token.
 * @param[in] lparen_child_idx Child index of `(` in `func`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
gnu_lift_nested_function(cdd_cst_tree_t *tree,
                         struct gnu_standardizer_ctx_t *gctx,
                         cdd_cst_node_t *func, cdd_cst_node_t *parent_func,
                         cdd_token_t *name_tok, size_t lparen_child_idx) {
  cdd_cst_node_t *parent_blk = func->parent;
  cdd_cst_node_t *top_anc = func;
  size_t top_idx = 0;
  size_t nest_idx = 0;
  size_t k;
  char fn_name[128];
  struct gnu_var_entry_t *caps = NULL;
  size_t num_caps = 0;
  size_t cap_caps = 0;
  struct gnu_nested_vars_t nv;
  char *frame_def = NULL;
  char *call_pre = NULL;
  cdd_cst_node_t *fnode = NULL;
  cdd_cst_builder_t bld;
  int has_bld = 0;
  size_t f_min = 0, f_max = 0;
  int f_has_span = 0;
  size_t p_min = 0, p_max = 0;
  int p_has_span = 0;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

  memset(&nv, 0, sizeof(nv));
  if (name_tok->length >= sizeof(fn_name)) {
    return CDD_C_SUCCESS;
  }
  memcpy(fn_name, name_tok->start, name_tok->length);
  fn_name[name_tok->length] = '\0';

  while (top_anc->parent != tree->root) {
    top_anc = top_anc->parent;
  }

  while (tree->root->children[top_idx].kind != CDD_CST_CHILD_NODE ||
         tree->root->children[top_idx].val.node != top_anc) {
    top_idx++;
  }
  while (parent_blk->children[nest_idx].kind != CDD_CST_CHILD_NODE ||
         parent_blk->children[nest_idx].val.node != func) {
    nest_idx++;
  }

  rc = gnu_node_token_span(tree, func, &f_min, &f_max, &f_has_span);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (parent_func) {
    rc = gnu_node_token_span(tree, parent_func, &p_min, &p_max, &p_has_span);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  /* Identify outer local variables of `parent_func` captured inside `func` */
  if (parent_func && gctx && gctx->sem_env) {
    size_t body_lb = f_min;

    while (tree->base_tokens->tokens[body_lb].kind != CDD_TOKEN_LBRACE) {
      body_lb++;
    }

    rc = gnu_collect_nested_scope_vars(gctx->sem_env->global_scope, parent_func,
                                       func, 0, 0, &nv);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;

    if (nv.num_outer > 0) {
      size_t ti;
      for (ti = body_lb + 1; ti < f_max; ti++) {
        cdd_token_t *bt = &tree->base_tokens->tokens[ti];
        size_t iv;
        size_t ov;
        int shadowed = 0;
        if (bt->kind != CDD_TOKEN_IDENTIFIER || bt->length >= 96) {
          continue;
        }
        if (tree->base_tokens->tokens[ti - 1].kind == CDD_TOKEN_DOT ||
            tree->base_tokens->tokens[ti - 1].kind == CDD_TOKEN_ARROW) {
          continue;
        }
        for (iv = 0; iv < nv.num_inner; iv++) {
          if (strlen(nv.inner_vars[iv]) == bt->length &&
              memcmp(nv.inner_vars[iv], bt->start, bt->length) == 0) {
            shadowed = 1;
            break;
          }
        }
        if (shadowed)
          continue;

        for (ov = 0; ov < nv.num_outer; ov++) {
          if (strlen(nv.outer[ov].name) == bt->length &&
              memcmp(nv.outer[ov].name, bt->start, bt->length) == 0) {
            size_t ci;
            int seen = 0;
            char deref_buf[160];
            const char *pooled_deref = NULL;
            for (ci = 0; ci < num_caps; ci++) {
              if (strcmp(caps[ci].name, nv.outer[ov].name) == 0) {
                seen = 1;
                break;
              }
            }
            if (!seen) {
              rc = gnu_push_var_entry(&caps, &num_caps, &cap_caps,
                                      nv.outer[ov].name, nv.outer[ov].type);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
            CDD_SNPRINTF(deref_buf, sizeof(deref_buf), "(*__cdd_frame->%.95s)",
                         nv.outer[ov].name);
            rc = cdd_pool_string_safe(tree, deref_buf, &pooled_deref);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = replace_token_with_text(tree, bt, CDD_TOKEN_IDENTIFIER,
                                         pooled_deref, strlen(pooled_deref));
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            break;
          }
        }
      }
    }
  }

  /* Prepend `static ` to `func`'s first token and `\n` to its closing `}` */
  {
    cdd_token_t *ft0 = &tree->base_tokens->tokens[f_min];
    cdd_token_t *ft_end = &tree->base_tokens->tokens[f_max];
    if (!(ft0->length == 6 && memcmp(ft0->start, "static", 6) == 0)) {
      char sbuf[192];
      const char *ps = NULL;
      CDD_SNPRINTF(sbuf, sizeof(sbuf), "static %.*s", (int)ft0->length,
                   (const char *)ft0->start);
      rc = cdd_pool_string_safe(tree, sbuf, &ps);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = replace_token_with_text(tree, ft0, ft0->kind, ps, strlen(ps));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    {
      char ebuf[64];
      const char *pe = NULL;
      CDD_SNPRINTF(ebuf, sizeof(ebuf), "%.*s\n", (int)ft_end->length,
                   (const char *)ft_end->start);
      rc = cdd_pool_string_safe(tree, ebuf, &pe);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = replace_token_with_text(tree, ft_end, ft_end->kind, pe, strlen(pe));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

  /* If capturing outer variables, emit frame struct + rewrite signature/calls
   */
  if (num_caps > 0) {
    size_t frame_cap = num_caps * 256u + 256u;
    size_t call_cap = num_caps * 256u + 256u;
    void *raw_fdef = NULL;
    void *raw_cpre = NULL;
    size_t fpos = 0;
    size_t ci;
    const char *pooled_fdef = NULL;
    cdd_token_t *lp_tok = func->children[lparen_child_idx].val.token;
    size_t lp_i = (size_t)(lp_tok - tree->base_tokens->tokens);
    size_t rp_i = lp_i + 1;
    int pd = 1;

    rc = gnu_malloc(frame_cap, &raw_fdef);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    frame_def = (char *)raw_fdef;
    rc = gnu_malloc(call_cap, &raw_cpre);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    call_pre = (char *)raw_cpre;

    fpos += (size_t)CDD_SNPRINTF(frame_def, frame_cap,
                                 "struct __cdd_frame_%s { ", fn_name);
    for (ci = 0; ci < num_caps; ci++) {
      fpos += (size_t)CDD_SNPRINTF(frame_def + fpos, frame_cap - fpos,
                                   "%s *%s; ", caps[ci].type, caps[ci].name);
    }
    fpos += (size_t)CDD_SNPRINTF(frame_def + fpos, frame_cap - fpos, "};\n");

    rc = cdd_pool_string_safe(tree, frame_def, &pooled_fdef);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = gnu_alloc_node(CDD_CST_UNKNOWN, &fnode);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_cst_builder_init(&bld, tree, fnode);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    has_bld = 1;
    rc = cdd_cst_bld_snippet(&bld, pooled_fdef);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_cst_splice_children(tree, &tree->root, top_idx, 0, fnode->children,
                                 fnode->num_children);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    gctx->sem_env->global_scope->ast_node = tree->root;
    top_idx += fnode->num_children;
    rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_builder_free(&bld));
    has_bld = 0;
    rc_free = CDD_C_FIRST_ERR(rc_free, gnu_node_only_free(fnode));
    fnode = NULL;

    /* Update nested function parameter list to accept `__cdd_frame` */
    for (;; rp_i++) {
      if (tree->base_tokens->tokens[rp_i].kind == CDD_TOKEN_LPAREN)
        pd++;
      else if (tree->base_tokens->tokens[rp_i].kind == CDD_TOKEN_RPAREN) {
        pd--;
        if (pd == 0)
          break;
      }
    }
    {
      int is_void_params = 0;
      char p_hdr[256];
      const char *pooled_phdr = NULL;
      if (rp_i == lp_i + 1) {
        is_void_params = 1;
      } else if (rp_i == lp_i + 2 &&
                 tree->base_tokens->tokens[lp_i + 1].length == 4 &&
                 memcmp(tree->base_tokens->tokens[lp_i + 1].start, "void", 4) ==
                     0) {
        is_void_params = 1;
        rc = replace_token_with_text(tree, &tree->base_tokens->tokens[lp_i + 1],
                                     CDD_TOKEN_IDENTIFIER, "", 0);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      CDD_SNPRINTF(p_hdr, sizeof(p_hdr),
                   "(struct __cdd_frame_%s *__cdd_frame%s", fn_name,
                   is_void_params ? "" : ", ");
      rc = cdd_pool_string_safe(tree, p_hdr, &pooled_phdr);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = replace_token_with_text(tree, lp_tok, CDD_TOKEN_LPAREN, pooled_phdr,
                                   strlen(pooled_phdr));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    /* Declare `struct __cdd_frame_<fn> __cdd_f_<fn>;` at start of parent_func
     */
    {
      size_t plb = p_min;
      char decl_b[512];
      const char *pooled_db = NULL;
      int lb_len;
      while (tree->base_tokens->tokens[plb].kind != CDD_TOKEN_LBRACE) {
        plb++;
      }
      lb_len = (int)(tree->base_tokens->tokens[plb].length & 63u);
      CDD_SNPRINTF(decl_b, sizeof(decl_b),
                   "%.*s struct __cdd_frame_%s __cdd_f_%s;", lb_len,
                   (const char *)tree->base_tokens->tokens[plb].start, fn_name,
                   fn_name);
      rc = cdd_pool_string_safe(tree, decl_b, &pooled_db);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = replace_token_with_text(tree, &tree->base_tokens->tokens[plb],
                                   CDD_TOKEN_LBRACE, pooled_db,
                                   strlen(pooled_db));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }

    /* Rewrite direct calls `<fn>(args)` inside `parent_func` */
    {
      size_t ti;
      for (ti = p_min; ti + 1 <= p_max; ti++) {
        cdd_token_t *ct;
        if (ti >= f_min && ti <= f_max)
          continue;
        ct = &tree->base_tokens->tokens[ti];
        if (ct->kind == CDD_TOKEN_IDENTIFIER && ct->length == strlen(fn_name) &&
            memcmp(ct->start, fn_name, ct->length) == 0) {
          size_t clp = ti + 1;
          size_t crp = clp + 1;
          int cpd = 1;
          while (crp <= p_max) {
            if (tree->base_tokens->tokens[crp].kind == CDD_TOKEN_LPAREN)
              cpd++;
            else if (tree->base_tokens->tokens[crp].kind == CDD_TOKEN_RPAREN) {
              cpd--;
              if (cpd == 0)
                break;
            }
            crp++;
          }
          if (crp <= p_max) {
            char arg_pre[160];
            size_t cp_pos = 0;
            int no_args = (crp == clp + 1);
            const char *p_cpre = NULL;
            const char *p_apre = NULL;
            cp_pos += (size_t)CDD_SNPRINTF(call_pre, call_cap, "(");
            for (ci = 0; ci < num_caps; ci++) {
              cp_pos += (size_t)CDD_SNPRINTF(
                  call_pre + cp_pos, call_cap - cp_pos, "__cdd_f_%s.%s = &%s, ",
                  fn_name, caps[ci].name, caps[ci].name);
            }
            cp_pos += (size_t)CDD_SNPRINTF(call_pre + cp_pos, call_cap - cp_pos,
                                           "%s", fn_name);
            CDD_SNPRINTF(arg_pre, sizeof(arg_pre), "(&__cdd_f_%s%s", fn_name,
                         no_args ? "" : ", ");
            rc = cdd_pool_string_safe(tree, call_pre, &p_cpre);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = cdd_pool_string_safe(tree, arg_pre, &p_apre);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = replace_token_with_text(tree, ct, CDD_TOKEN_IDENTIFIER, p_cpre,
                                         strlen(p_cpre));
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = replace_token_with_text(tree, &tree->base_tokens->tokens[clp],
                                         CDD_TOKEN_LPAREN, p_apre,
                                         strlen(p_apre));
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            rc = replace_token_with_text(tree, &tree->base_tokens->tokens[crp],
                                         CDD_TOKEN_RPAREN, "))", 2);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            ti = crp;
          }
        }
      }
    }
  }

  /* Insert `func` into `tree->root` at `top_idx`, then detach from `parent_blk`
   */
  {
    cdd_cst_child_t moved_child;
    moved_child.kind = CDD_CST_CHILD_NODE;
    moved_child.val.node = func;
    rc =
        cdd_cst_splice_children(tree, &tree->root, top_idx, 0, &moved_child, 1);
    if (rc != CDD_C_SUCCESS) {
      func->parent = parent_blk;
      goto cleanup;
    }
    if (gctx && gctx->sem_env) {
      gctx->sem_env->global_scope->ast_node = tree->root;
    }
  }

  for (k = nest_idx; k + 1 < parent_blk->num_children; k++) {
    parent_blk->children[k] = parent_blk->children[k + 1];
  }
  parent_blk->num_children--;
  rc = rc_free;

cleanup:
  C_CDD_FREE(frame_def);
  C_CDD_FREE(call_pre);
  C_CDD_FREE(caps);
  C_CDD_FREE(nv.inner_vars);
  C_CDD_FREE(nv.outer);
  return cdd_c_keep_err(
      rc, cdd_c_keep_err(
              rc_free, cdd_c_keep_err(
                           has_bld ? cdd_cst_builder_free(&bld) : CDD_C_SUCCESS,
                           fnode ? cdd_cst_node_free(fnode) : CDD_C_SUCCESS)));
}

/**
 * @brief Verifies that a nested function described by `t_ctx` is not referenced
 * as a trampoline (address-taken without a call `(`) within `scope_root`.
 *
 * @param[in] scope_root Enclosing function or TU root CST node.
 * @param[in,out] t_ctx Trampoline visitor context.
 * @return CDD_C_SUCCESS if direct-call only, or CDD_C_ERROR_SYSTEM if a
 * trampoline reference is detected.
 */
static cdd_c_error_t gnu_check_no_trampoline(cdd_cst_node_t *scope_root,
                                             struct tramp_ctx *t_ctx) {
  cdd_c_error_t tr_rc =
      cdd_cst_traverse_preorder(scope_root, cdd_tramp_visitor, t_ctx);
  if (tr_rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(CDD_C_ERROR_SYSTEM, tr_rc);
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Standardizes GNU function-level extensions (inline assembly, magic
 * function name identifiers, control-flow graph verification, and nested
 * functions/trampolines) using semantic context.
 *
 * @param[in,out] tree CST tree to transform.
 * @param[in,out] gctx Optional GNU standardizer context.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t gnu_standardize_fn_ctx(cdd_cst_tree_t *tree,
                                     struct gnu_standardizer_ctx_t *gctx) {
  size_t i;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  cdd_cst_query_result_t res = {0};

  if (!tree || !tree->root)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  if (gctx && !gctx->tree)
    gctx->tree = tree;

  rc = cdd_cst_traverse_preorder(tree->root, cdd_asm_visitor, gctx);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc =
      cdd_cst_find_nodes_by_type(tree->root, CDD_CST_FUNCTION_DEFINITION, &res);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (i = 0; i < res.size; i++) {
    cdd_cst_node_t *func = res.nodes[i];
    size_t j;
    size_t lparen_j = 0;
    cdd_token_t *name_tok = NULL;
    for (j = 0; j < func->num_children; j++) {
      if (func->children[j].kind == CDD_CST_CHILD_TOKEN) {
        cdd_token_t *tok = func->children[j].val.token;
        if (tok->kind == CDD_TOKEN_LPAREN) {
          lparen_j = j;
          if (j > 0 && func->children[j - 1].kind == CDD_CST_CHILD_TOKEN) {
            struct magic_ctx ctx;
            name_tok = func->children[j - 1].val.token;
            ctx.tree = tree;
            ctx.func_name = name_tok->start;
            ctx.func_len = name_tok->length;
            rc = cdd_cst_traverse_preorder(func, cdd_magic_visitor, &ctx);
            if (rc != CDD_C_SUCCESS) {
              goto cleanup;
            }
          }
          break;
        }
      }
    }

    /* Build and validate function CFG when semantic context is active */
    if (gctx && gctx->sem_env && name_tok &&
        name_tok->kind == CDD_TOKEN_IDENTIFIER) {
      cdd_cst_cfg_t *cfg = NULL;
      rc = cdd_cst_cfg_build(func, &cfg);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_cfg_free(cfg));
    }

    /* Detect nested functions and trampolines, then lift direct-call nested
       functions to file scope (excluding `extern "C" { ... }` linkage blocks)
     */
    if (name_tok && func->parent->kind == CDD_CST_BLOCK) {
      int is_ext_linkage = 0;
      int is_real_nested = 0;
      rc = gnu_is_extern_linkage_node(func->parent->parent, &is_ext_linkage);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      if (!is_ext_linkage) {
        rc = gnu_is_real_nested_fn(func, name_tok, lparen_j, &is_real_nested);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      }
      if (is_real_nested) {
        struct tramp_ctx t_ctx;
        cdd_cst_node_t *parent_func = func->parent;
        t_ctx.name = name_tok->start;
        t_ctx.length = name_tok->length;
        t_ctx.is_tramp = 0;
        t_ctx.func_node = func;

        while (parent_func) {
          if (parent_func->kind == CDD_CST_FUNCTION_DEFINITION) {
            int p_is_ext = 0;
            rc = gnu_is_extern_linkage_node(parent_func, &p_is_ext);
            if (rc != CDD_C_SUCCESS) {
              goto cleanup;
            }
            if (!p_is_ext)
              break;
          }
          parent_func = parent_func->parent;
        }
        rc = gnu_check_no_trampoline(parent_func ? parent_func : tree->root,
                                     &t_ctx);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        rc = gnu_lift_nested_function(tree, gctx, func, parent_func, name_tok,
                                      lparen_j);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      }
    }
  }
  rc = CDD_C_SUCCESS;

cleanup:
  C_CDD_FREE(res.nodes);
  return cdd_c_keep_err(rc, rc_free);
}

/**
 * @brief Standardizes GNU function-level extensions without external context.
 *
 * @param[in,out] tree CST tree to transform.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t gnu_standardize_fn(cdd_cst_tree_t *tree) {
  return gnu_standardize_fn_ctx(tree, NULL);
}

/**
 * @brief Applies GNU extension standardization transformations to the CST.
 *
 * @param[in,out] tree CST tree to transform.
 * @param[in] config Optional transformation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t cdd_transform_gnu(cdd_cst_tree_t *tree,
                                const cdd_transform_config_t *config) {
  struct gnu_standardizer_ctx_t gctx;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

  if (!tree || !tree->root)
    return CDD_C_ERROR_INVALID_ARGUMENT;

  memset(&gctx, 0, sizeof(gctx));
  gctx.config = config;
  gctx.tree = tree;

  rc = cdd_cst_build_semantic_info_ex(
      tree, config ? config->include_dirs : NULL,
      config ? config->num_include_dirs : 0, &gctx.sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;

  rc = gnu_standardize_fn_ctx(tree, &gctx);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = gnu_standardize_types_ctx(tree, &gctx);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = gnu_standardize_expr_ctx(tree, &gctx);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = gnu_standardize_unroll_ctx(tree, &gctx);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = gnu_standardize_ranges_ctx(tree, &gctx);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  rc = gnu_standardize_builtins_ctx(tree, &gctx);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  if (gctx.used_int128) {
    cdd_cst_node_t *inc_node = NULL;
    cdd_cst_builder_t bld;
    rc = gnu_alloc_node(CDD_CST_UNKNOWN, &inc_node);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = cdd_cst_builder_init(&bld, tree, inc_node);
    if (rc != CDD_C_SUCCESS) {
      rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_node_free(inc_node));
      goto cleanup;
    }
    rc = cdd_cst_bld_snippet(
        &bld, "#ifndef C_CDD_INT128_MATH_H\n#include <cdd_int128.h>\n#endif\n");
    if (rc != CDD_C_SUCCESS) {
      rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_builder_free(&bld));
      rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_node_free(inc_node));
      goto cleanup;
    }
    rc = cdd_cst_splice_children(tree, &tree->root, 0, 0, inc_node->children,
                                 inc_node->num_children);
    if (rc != CDD_C_SUCCESS) {
      rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_builder_free(&bld));
      rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_node_free(inc_node));
      goto cleanup;
    }
    rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cst_builder_free(&bld));
    rc_free = CDD_C_FIRST_ERR(rc_free, gnu_node_only_free(inc_node));
  }

  return cdd_c_keep_err(rc_free, cdd_cst_scope_env_free(gctx.sem_env));

cleanup:;
  return cdd_c_keep_err(
      rc, cdd_c_keep_err(rc_free, cdd_cst_scope_env_free(gctx.sem_env)));
}
