/**
 * @file gnu_standardizer_unroll.c
 * @brief Statement unrolling and VLA standardization pass for GNU standardizer.
 */

/* clang-format off */
#include "gnu_standardizer_internal.h"
/* clang-format on */

/**
 * @brief Frees a CST node subtree (`*_free` destructor alias).
 *
 * @param[in,out] n CST node subtree to free.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t unroll_node_free(cdd_cst_node_t *n) {
  return cdd_cst_free_node(n);
}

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

/** @brief Recorded local scalar variable inside a statement expression */
struct unroll_local_var_t {
  char name[64];  /**< Original variable identifier */
  char fresh[64]; /**< Alpha-renamed hoisted variable identifier */
  char type[160]; /**< Hoisted C type string */
};

/**
 * @brief Checks if a token matches a keyword string.
 *
 * @param[in] tok Token to inspect.
 * @param[in] kw Null-terminated keyword.
 * @param[out] out_eq Receives 1 if equal, 0 otherwise.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t unroll_tok_eq(const cdd_token_t *tok, const char *kw,
                                   int *out_eq) {
  size_t l = strlen(kw);
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_eq = 0;
  if (tok->length == l && memcmp(tok->start, kw, l) == 0)
    *out_eq = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `tok` is a preprocessor directive token (`#...`).
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_is_pp Receives 1 if preprocessor directive token, 0
 * otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t unroll_is_preproc_tok(const cdd_token_t *tok,
                                           int *out_is_pp) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (tok->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
      tok->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
    *out_is_pp = 1;
    return CDD_C_SUCCESS;
  }
  *out_is_pp = (tok->start[0] == '#') ? 1 : 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `prev_tok` immediately preceding `(` makes `({` a
 * function or macro call argument rather than a GNU statement expression (`3`).
 *
 * @param[in] prev_tok Non-empty token immediately preceding `(`.
 * @param[out] out_is_call_arg Receives 1 if `({` is a call/macro brace
 * argument, 0 if statement expression.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t unroll_is_call_brace_arg(const cdd_token_t *prev_tok,
                                              int *out_is_call_arg) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (prev_tok->kind == CDD_TOKEN_IDENTIFIER) {
    if ((prev_tok->length == 2 && memcmp(prev_tok->start, "do", 2) == 0) ||
        (prev_tok->length == 6 && memcmp(prev_tok->start, "sizeof", 6) == 0)) {
      *out_is_call_arg = 0;
      return CDD_C_SUCCESS;
    }
    *out_is_call_arg = 1;
    return CDD_C_SUCCESS;
  }
  *out_is_call_arg = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends `suffix` onto `tok` in `tree` while preserving `tok->kind`.
 *
 * @param[in,out] tree CST tree.
 * @param[in,out] tok Target token.
 * @param[in] suffix Null-terminated suffix string.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t unroll_append_tok(cdd_cst_tree_t *tree, cdd_token_t *tok,
                                       const char *suffix) {
  size_t slen = strlen(suffix);
  char *buf = NULL;
  const char *pooled = NULL;
  cdd_c_error_t rc;
  rc = gnu_malloc(tok->length + slen + 1, (void **)&buf);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memcpy(buf, tok->start, tok->length);
  memcpy(buf + tok->length, suffix, slen);
  buf[tok->length + slen] = '\0';
  rc = cdd_pool_string_safe(tree, buf, &pooled);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(buf);
    return rc;
  }
  C_CDD_FREE(buf);
  return replace_token_with_text(tree, tok, tok->kind, pooled,
                                 tok->length + slen);
}

/**
 * @brief Recursively counts and copies non-empty CST leaf tokens inside `node`.
 *
 * @param[in] node CST node to traverse.
 * @param[out] out_arr Optional destination token array.
 * @param[in,out] io_cnt Incremented by number of non-empty leaf tokens.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t unroll_gather_leaves_rec(const cdd_cst_node_t *node,
                                              cdd_token_t *out_arr,
                                              size_t *io_cnt) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      const cdd_token_t *tk = node->children[i].val.token;
      if (tk->length > 0) {
        if (out_arr)
          out_arr[*io_cnt] = *tk;
        (*io_cnt)++;
      }
    } else {
      rc =
          unroll_gather_leaves_rec(node->children[i].val.node, out_arr, io_cnt);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Collects all non-empty leaf tokens inside `inner_block` (excluding its
 * outermost `{` and `}` tokens) into a newly allocated array.
 *
 * @param[in] inner_block Statement-expression `CDD_CST_BLOCK` node.
 * @param[out] out_toks Receives heap-allocated token copy array (or NULL if 0).
 * @param[out] out_cnt Receives number of tokens in `*out_toks`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
unroll_collect_inner_tokens(const cdd_cst_node_t *inner_block,
                            cdd_token_t **out_toks, size_t *out_cnt) {
  size_t total_cnt = 0;
  size_t fill_cnt = 0;
  cdd_token_t *arr = NULL;
  cdd_c_error_t rc;

  *out_toks = NULL;
  *out_cnt = 0;
  rc = unroll_gather_leaves_rec(inner_block, NULL, &total_cnt);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = gnu_malloc(total_cnt * sizeof(cdd_token_t), (void **)&arr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = unroll_gather_leaves_rec(inner_block, arr, &fill_cnt);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(arr);
    return rc;
  }
  if (fill_cnt <= 2) {
    C_CDD_FREE(arr);
    return CDD_C_SUCCESS;
  }
  memmove(arr, arr + 1, (fill_cnt - 2) * sizeof(cdd_token_t));
  *out_toks = arr;
  *out_cnt = fill_cnt - 2;
  return CDD_C_SUCCESS;
}

/**
 * @brief Parses a single-declarator scalar local variable declaration
 * `Type [*quals] name [= init]` from `toks[0..cnt)` if valid.
 *
 * @param[in] gctx GNU standardizer context.
 * @param[in] scope_node Enclosing CST node for typedef lookup.
 * @param[in] toks Statement token slice (excluding trailing `;`).
 * @param[in] cnt Token count in `toks`.
 * @param[out] out_is_decl Set to 1 if `toks` is a declaration (even if
 * non-scalar).
 * @param[out] out_is_scalar Set to 1 if `toks` is a pure scalar single
 * declarator.
 * @param[out] out_var Populated variable name and type when `out_is_scalar ==
 * 1`.
 * @param[out] out_has_init Set to 1 if `= init` is present.
 * @param[out] out_init_s Receives start index of `init` inside `toks`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t unroll_parse_scalar_decl(
    struct gnu_standardizer_ctx_t *gctx, cdd_cst_node_t *scope_node,
    const cdd_token_t *toks, size_t cnt, int *out_is_decl, int *out_is_scalar,
    struct unroll_local_var_t *out_var, int *out_has_init, size_t *out_init_s) {
  int starts_with_type = 0;
  size_t eq_idx = cnt;
  size_t k;
  int pd = 0;
  size_t decl_name_idx;
  cdd_c_error_t rc;

  *out_is_decl = 0;
  *out_is_scalar = 0;
  *out_has_init = 0;
  *out_init_s = 0;
  if (cnt < 2)
    return CDD_C_SUCCESS;

  rc = gnu_is_type_kw_tok(&toks[0], &starts_with_type);
  if (rc != CDD_C_SUCCESS)
    return rc;

  for (k = 0; k < cnt; k++) {
    if (toks[k].kind == CDD_TOKEN_LPAREN || toks[k].kind == CDD_TOKEN_LBRACKET)
      pd++;
    else if (toks[k].kind == CDD_TOKEN_RPAREN ||
             toks[k].kind == CDD_TOKEN_RBRACKET) {
      if (pd > 0)
        pd--;
    } else if (pd == 0 && toks[k].kind == CDD_TOKEN_ASSIGN && eq_idx == cnt) {
      eq_idx = k;
    }
  }

  if (!starts_with_type && toks[0].kind == CDD_TOKEN_IDENTIFIER) {
    if (toks[1].kind == CDD_TOKEN_IDENTIFIER) {
      starts_with_type = 1;
    } else if (toks[1].kind == CDD_TOKEN_STAR) {
      if (eq_idx < cnt) {
        starts_with_type = 1;
      } else if (gctx->sem_env && toks[0].length < 120) {
        char tnm[128];
        cdd_cst_scope_t *sc = gctx->sem_env->global_scope;
        cdd_cst_symbol_t *tsym = NULL;
        memcpy(tnm, toks[0].start, toks[0].length);
        tnm[toks[0].length] = '\0';
        rc = gnu_opt_scope_for_node(gctx->sem_env, scope_node, &sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = gnu_opt_scope_lookup(sc, tnm, CDD_CST_SYMBOL_TYPEDEF, &tsym);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (tsym)
          starts_with_type = 1;
      }
    }
  }

  if (!starts_with_type)
    return CDD_C_SUCCESS;
  *out_is_decl = 1;

  /* Reject `static`, `extern`, `typedef`, arrays `[...]`, braces `{...}`,
     multi-declarator `,`, or function-pointer declarators `(*fp)` from scalar
     inline lowering. */
  for (k = 0; k < eq_idx; k++) {
    if ((toks[k].length == 6 && memcmp(toks[k].start, "static", 6) == 0) ||
        (toks[k].length == 6 && memcmp(toks[k].start, "extern", 6) == 0) ||
        (toks[k].length == 7 && memcmp(toks[k].start, "typedef", 7) == 0) ||
        toks[k].kind == CDD_TOKEN_LBRACKET ||
        toks[k].kind == CDD_TOKEN_LPAREN || toks[k].kind == CDD_TOKEN_COMMA) {
      return CDD_C_SUCCESS;
    }
  }
  for (k = eq_idx + 1; k < cnt; k++) {
    if (toks[k].kind == CDD_TOKEN_LBRACE)
      return CDD_C_SUCCESS;
    if (toks[k].kind == CDD_TOKEN_COMMA) {
      /* Check if comma is at top level (multi-declarator `int a = 1, b = 2;`)
       */
      size_t ck;
      int cpd = 0;
      for (ck = eq_idx + 1; ck < k; ck++) {
        if (toks[ck].kind == CDD_TOKEN_LPAREN ||
            toks[ck].kind == CDD_TOKEN_LBRACKET)
          cpd++;
        else if ((toks[ck].kind == CDD_TOKEN_RPAREN ||
                  toks[ck].kind == CDD_TOKEN_RBRACKET) &&
                 cpd > 0)
          cpd--;
      }
      if (cpd == 0)
        return CDD_C_SUCCESS;
    }
  }

  if (eq_idx < 2 || toks[eq_idx - 1].kind != CDD_TOKEN_IDENTIFIER ||
      toks[eq_idx - 1].length >= sizeof(out_var->name)) {
    return CDD_C_SUCCESS;
  }
  decl_name_idx = eq_idx - 1;

  /* Assemble `<type>` from `toks[0 .. decl_name_idx)` (stripping
   * `register`/`auto`) */
  {
    size_t ts = 0;
    while (
        ts < decl_name_idx &&
        ((toks[ts].length == 8 && memcmp(toks[ts].start, "register", 8) == 0) ||
         (toks[ts].length == 4 && memcmp(toks[ts].start, "auto", 4) == 0))) {
      ts++;
    }
    if (ts >= decl_name_idx)
      return CDD_C_SUCCESS;
    rc = gnu_tokens_to_str(&toks[ts], decl_name_idx - ts, out_var->type,
                           sizeof(out_var->type));
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  memcpy(out_var->name, toks[decl_name_idx].start, toks[decl_name_idx].length);
  out_var->name[toks[decl_name_idx].length] = '\0';
  out_var->fresh[0] = '\0';
  if (eq_idx < cnt && eq_idx + 1 < cnt) {
    *out_has_init = 1;
    *out_init_s = eq_idx + 1;
  }
  *out_is_scalar = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Formats `toks[0..cnt)` into `out_buf`, alpha-renaming any identifier
 * matching `vars[0..num_vars)` (when not a `.` or `->` member access).
 *
 * @param[in] toks Source token slice.
 * @param[in] cnt Token count.
 * @param[in] vars Recorded local variables with `fresh` names.
 * @param[in] num_vars Number of active variables in `vars`.
 * @param[out] out_buf Destination string buffer.
 * @param[in] cap Buffer capacity.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t
unroll_format_renamed_tokens(const cdd_token_t *toks, size_t cnt,
                             const struct unroll_local_var_t *vars,
                             size_t num_vars, char *out_buf, size_t cap) {
  cdd_token_t *tmp = NULL;
  size_t k;
  cdd_c_error_t rc;
  rc = gnu_malloc(cnt * sizeof(cdd_token_t), (void **)&tmp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memcpy(tmp, toks, cnt * sizeof(cdd_token_t));
  for (k = 0; k < cnt; k++) {
    size_t vi;
    if (tmp[k].kind != CDD_TOKEN_IDENTIFIER)
      continue;
    if (k > 0 && (tmp[k - 1].kind == CDD_TOKEN_DOT ||
                  tmp[k - 1].kind == CDD_TOKEN_ARROW)) {
      continue;
    }
    for (vi = 0; vi < num_vars; vi++) {
      size_t nl = strlen(vars[vi].name);
      if (tmp[k].length == nl && memcmp(tmp[k].start, vars[vi].name, nl) == 0) {
        tmp[k].start = (const uint8_t *)vars[vi].fresh;
        tmp[k].length = strlen(vars[vi].fresh);
        break;
      }
    }
  }
  rc = gnu_tokens_to_str(tmp, cnt, out_buf, cap);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(tmp);
    return rc;
  }
  C_CDD_FREE(tmp);
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tokens[start..end)` inside a statement expression starts
 * with a control statement or declaration rather than a value expression, and
 * infers the exact result type (`4f`).
 *
 * @param[in] gctx Optional GNU standardizer context.
 * @param[in] scope_node CST block node of the statement expression.
 * @param[in] tokens Token array (`val_toks` or `base_tokens`).
 * @param[in] start Inclusive start token index of final statement.
 * @param[in] end Exclusive end token index (before `;`).
 * @param[in] vars Optional recorded inner local variables.
 * @param[in] num_vars Number of entries in `vars`.
 * @param[in] base_toks Full TU base token array for enclosing context fallback.
 * @param[in] lp_idx Index of `(` of `({ ... })` in `base_toks`.
 * @param[out] out_is_void Receives 1 if void/non-value statement, 0 otherwise.
 * @param[out] out_type Buffer receiving evaluated value type when non-void.
 * @param[in] type_cap Capacity of `out_type`.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t unroll_classify_final_stmt(
    struct gnu_standardizer_ctx_t *gctx, cdd_cst_node_t *scope_node,
    const cdd_token_t *tokens, size_t start, size_t end,
    const struct unroll_local_var_t *vars, size_t num_vars,
    const cdd_token_t *base_toks, size_t lp_idx, int *out_is_void,
    char *out_type, size_t type_cap) {
  static const char *const k_non_expr[] = {
      "if",     "for",      "while",    "do",      "switch", "return",
      "goto",   "break",    "continue", "typedef", "static", "extern",
      "struct", "union",    "enum",     "void",    "char",   "short",
      "int",    "long",     "float",    "double",  "signed", "unsigned",
      "const",  "volatile", "asm",      "__asm",   "__asm__"};
  size_t w;
  int is_tn = 0;
  int ev_ok = 0;
  size_t fs;
  size_t fe;
  cdd_c_error_t rc;

  *out_is_void = 1;
  out_type[0] = '\0';
  if (start >= end)
    return CDD_C_SUCCESS;

  if ((tokens[start].length >= 17 &&
       memcmp(tokens[start].start, "_ReadWriteBarrier", 17) == 0) ||
      (tokens[start].length >= 9 &&
       memcmp(tokens[start].start, "_mm_pause", 9) == 0) ||
      (tokens[start].length >= 7 &&
       memcmp(tokens[start].start, "((void)", 7) == 0)) {
    return CDD_C_SUCCESS;
  }

  if (tokens[start].kind == CDD_TOKEN_KEYWORD_RETURN ||
      tokens[start].kind == CDD_TOKEN_KEYWORD_GOTO ||
      tokens[start].kind == CDD_TOKEN_KEYWORD_INT ||
      tokens[start].kind == CDD_TOKEN_KEYWORD_STRUCT ||
      tokens[start].kind == CDD_TOKEN_KEYWORD___INT128) {
    return CDD_C_SUCCESS;
  }
  for (w = 0; w < sizeof(k_non_expr) / sizeof(k_non_expr[0]); w++) {
    int m = 0;
    rc = unroll_tok_eq(&tokens[start], k_non_expr[w], &m);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (m) {
      return CDD_C_SUCCESS;
    }
  }
  {
    int tkw0 = 0;
    rc = gnu_is_type_kw_tok(&tokens[start], &tkw0);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (tkw0)
      return CDD_C_SUCCESS;
  }
  /* Label `lbl:` with nothing after `:` */
  if (end == start + 2 && tokens[start].kind == CDD_TOKEN_IDENTIFIER &&
      tokens[start + 1].kind == CDD_TOKEN_COLON) {
    return CDD_C_SUCCESS;
  }
  /* Typedef-named variable declaration `my_t x = ...` */
  if (end > start + 1 && tokens[start].kind == CDD_TOKEN_IDENTIFIER &&
      (tokens[start + 1].kind == CDD_TOKEN_IDENTIFIER ||
       (tokens[start + 1].kind == CDD_TOKEN_STAR && gctx->sem_env)) &&
      tokens[start].length < 120) {
    if (tokens[start + 1].kind == CDD_TOKEN_IDENTIFIER) {
      return CDD_C_SUCCESS;
    }
    {
      char tname[128];
      cdd_cst_scope_t *sc = gctx->sem_env->global_scope;
      cdd_cst_symbol_t *tsym = NULL;
      memcpy(tname, tokens[start].start, tokens[start].length);
      tname[tokens[start].length] = '\0';
      rc = gnu_opt_scope_for_node(gctx->sem_env, scope_node, &sc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = gnu_opt_scope_lookup(sc, tname, CDD_CST_SYMBOL_TYPEDEF, &tsym);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (tsym && tsym->kind == CDD_CST_SYMBOL_TYPEDEF) {
        return CDD_C_SUCCESS;
      }
    }
  }

  /* Strip outer grouping parentheses around final value expression */
  fs = start;
  fe = end;
  while (fe > fs + 1 && tokens[fs].kind == CDD_TOKEN_LPAREN &&
         tokens[fe - 1].kind == CDD_TOKEN_RPAREN) {
    size_t pk;
    int pd = 0;
    int wraps = 1;
    for (pk = fs; pk < fe; pk++) {
      if (tokens[pk].kind == CDD_TOKEN_LPAREN)
        pd++;
      else if (tokens[pk].kind == CDD_TOKEN_RPAREN) {
        pd--;
        if (pd == 0 && pk + 1 < fe) {
          wraps = 0;
          break;
        }
      }
    }
    if (!wraps)
      break;
    fs++;
    fe--;
  }

  /* 1. Single local variable reference declared inside `({ ... })` (including
        `__typeof` / `size_t` / `intptr_t` / pointer locals) */
  if (fe == fs + 1 && tokens[fs].kind == CDD_TOKEN_IDENTIFIER) {
    size_t vi;
    for (vi = 0; vi < num_vars; vi++) {
      if (strlen(vars[vi].name) == tokens[fs].length &&
          memcmp(vars[vi].name, tokens[fs].start, tokens[fs].length) == 0) {
        CDD_SNPRINTF(out_type, type_cap, "%s", vars[vi].type);
        *out_is_void = 0;
        return CDD_C_SUCCESS;
      }
    }
  }

  /* 2. Top-level relational / equality / logical boolean expression -> `int` */
  {
    size_t pk;
    int pd = 0;
    int has_bool_op = 0;
    int has_qmark = 0;
    for (pk = fs; pk < fe; pk++) {
      enum cdd_token_kind_t kk = tokens[pk].kind;
      if (kk == CDD_TOKEN_LPAREN || kk == CDD_TOKEN_LBRACKET)
        pd++;
      else if ((kk == CDD_TOKEN_RPAREN || kk == CDD_TOKEN_RBRACKET) && pd > 0)
        pd--;
      else if (pd == 0) {
        if (tokens[pk].length == 1 && tokens[pk].start[0] == '?') {
          has_qmark = 1;
          break;
        }
        if (kk == CDD_TOKEN_EQ || kk == CDD_TOKEN_NEQ || kk == CDD_TOKEN_LT ||
            kk == CDD_TOKEN_GT ||
            (pk + 1 < fe && tokens[pk].length == 1 &&
             tokens[pk + 1].length == 1 &&
             tokens[pk + 1].offset == tokens[pk].offset + 1 &&
             ((tokens[pk].start[0] == '&' && tokens[pk + 1].start[0] == '&') ||
              (tokens[pk].start[0] == '|' &&
               tokens[pk + 1].start[0] == '|')))) {
          has_bool_op = 1;
        }
      }
    }
    if (has_bool_op && !has_qmark) {
      CDD_SNPRINTF(out_type, type_cap, "int");
      *out_is_void = 0;
      return CDD_C_SUCCESS;
    }
  }

  /* 3. Leading C cast `(Type)expr` */
  if (fe > fs + 3 && tokens[fs].kind == CDD_TOKEN_LPAREN) {
    size_t pk;
    int pd = 0;
    size_t rp_c = 0;
    for (pk = fs; pk < fe; pk++) {
      if (tokens[pk].kind == CDD_TOKEN_LPAREN)
        pd++;
      else if (tokens[pk].kind == CDD_TOKEN_RPAREN) {
        pd--;
        if (pd == 0) {
          rp_c = pk;
          break;
        }
      }
    }
    if (rp_c > fs + 1) {
      int has_tkw = 0;
      size_t tk_i;
      for (tk_i = fs + 1; tk_i < rp_c; tk_i++) {
        int kw = 0;
        if (tokens[tk_i].kind == CDD_TOKEN_STAR)
          has_tkw = 1;
        rc = gnu_is_type_kw_tok(&tokens[tk_i], &kw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (kw)
          has_tkw = 1;
      }
      if (has_tkw) {
        char cty[160];
        rc = gnu_tokens_to_str(&tokens[fs + 1], rp_c - (fs + 1), cty,
                               sizeof(cty));
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (strcmp(cty, "void") == 0) {
          *out_is_void = 1;
          return CDD_C_SUCCESS;
        }
        CDD_SNPRINTF(out_type, type_cap, "%s", cty);
        *out_is_void = 0;
        return CDD_C_SUCCESS;
      }
    }
  }

  /* 4. Scoped semantic type evaluator */
  CDD_SNPRINTF(out_type, type_cap, "int");
  rc = gnu_opt_eval_type_scoped(gctx, scope_node, &tokens[fs], fe - fs,
                                CDD_CST_TYPE_MODE_RVALUE, out_type, type_cap,
                                &is_tn, &ev_ok);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (strcmp(out_type, "void") == 0) {
    *out_is_void = 1;
    return CDD_C_SUCCESS;
  }

  /* 5. Fallback promotion from inner local variables or enclosing declaration
   */
  if (!ev_ok || strcmp(out_type, "int") == 0) {
    size_t pk;
    int pd = 0;
    int found_var = 0;
    for (pk = fs; pk < fe; pk++) {
      if (tokens[pk].kind == CDD_TOKEN_LPAREN ||
          tokens[pk].kind == CDD_TOKEN_LBRACKET)
        pd++;
      else if ((tokens[pk].kind == CDD_TOKEN_RPAREN ||
                tokens[pk].kind == CDD_TOKEN_RBRACKET) &&
               pd > 0)
        pd--;
      else if (pd == 0 && tokens[pk].kind == CDD_TOKEN_IDENTIFIER) {
        size_t vi;
        if (pk + 1 < fe && tokens[pk + 1].kind == CDD_TOKEN_LPAREN)
          continue;
        if (pk > fs && (tokens[pk - 1].kind == CDD_TOKEN_DOT ||
                        tokens[pk - 1].kind == CDD_TOKEN_ARROW))
          continue;
        for (vi = 0; vi < num_vars; vi++) {
          if (strlen(vars[vi].name) == tokens[pk].length &&
              memcmp(vars[vi].name, tokens[pk].start, tokens[pk].length) == 0 &&
              strcmp(vars[vi].type, "int") != 0 &&
              strcmp(vars[vi].type, "short") != 0 &&
              strcmp(vars[vi].type, "char") != 0 &&
              strcmp(vars[vi].type, "signed char") != 0 &&
              strcmp(vars[vi].type, "unsigned char") != 0) {
            CDD_SNPRINTF(out_type, type_cap, "%s", vars[vi].type);
            found_var = 1;
            break;
          }
        }
        if (found_var)
          break;
      }
    }
    if (!found_var && lp_idx >= 3) {
      size_t eq_k = lp_idx;
      while (eq_k > 0 && base_toks[eq_k - 1].length == 0)
        eq_k--;
      if (eq_k >= 2 && base_toks[eq_k - 1].kind == CDD_TOKEN_ASSIGN) {
        size_t vk = eq_k - 1;
        if (base_toks[vk - 1].kind == CDD_TOKEN_IDENTIFIER) {
          size_t ds = vk - 1;
          size_t ts = ds;
          while (ts > 0) {
            const cdd_token_t *dt = &base_toks[ts - 1];
            int is_pp = 0;
            if (dt->length == 0) {
              ts--;
              continue;
            }
            if (dt->kind == CDD_TOKEN_SEMICOLON ||
                dt->kind == CDD_TOKEN_LBRACE || dt->kind == CDD_TOKEN_RBRACE) {
              break;
            }
            rc = unroll_is_preproc_tok(dt, &is_pp);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_pp) {
              break;
            }
            ts--;
          }
          if (ts < ds) {
            size_t fk = ts;
            char dty[160];
            while (fk < ds &&
                   (base_toks[fk].length == 0 ||
                    (base_toks[fk].length == 6 &&
                     memcmp(base_toks[fk].start, "static", 6) == 0) ||
                    (base_toks[fk].length == 8 &&
                     memcmp(base_toks[fk].start, "register", 8) == 0))) {
              fk++;
            }
            if (fk < ds) {
              int valid_decl_lhs = 1;
              size_t tk_i;
              for (tk_i = fk; tk_i < ds; tk_i++) {
                enum cdd_token_kind_t qk = base_toks[tk_i].kind;
                if (base_toks[tk_i].length == 0)
                  continue;
                if (qk != CDD_TOKEN_STAR && qk != CDD_TOKEN_IDENTIFIER &&
                    qk != CDD_TOKEN_KEYWORD_INT &&
                    qk != CDD_TOKEN_KEYWORD_STRUCT &&
                    qk != CDD_TOKEN_KEYWORD___INT128 &&
                    qk != CDD_TOKEN_KEYWORD_TYPEOF) {
                  valid_decl_lhs = 0;
                  break;
                }
              }
              if (valid_decl_lhs) {
                rc = gnu_tokens_to_str(&base_toks[fk], ds - fk, dty,
                                       sizeof(dty));
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (dty[0] != '\0') {
                  CDD_SNPRINTF(out_type, type_cap, "%s", dty);
                }
              }
            }
          }
        }
      }
    }
  }

  {
    size_t otl = strlen(out_type);
    if (strchr(out_type, '*') == NULL && strncmp(out_type, "const ", 6) == 0) {
      memmove(out_type, out_type + 6, otl - 5);
    } else if (otl >= 7 && strcmp(out_type + otl - 7, "* const") == 0) {
      out_type[otl - 6] = '\0';
    } else if (otl >= 6 && strcmp(out_type + otl - 6, "*const") == 0) {
      out_type[otl - 5] = '\0';
    }
  }

  *out_is_void = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Finds the last non-empty lexical token inside a CST child entry.
 *
 * @param[in] ch CST child entry.
 * @param[out] out_tok Receives pointer to last non-empty token, or NULL if
 * none.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t unroll_last_nonempty_tok(const cdd_cst_child_t *ch,
                                              const cdd_token_t **out_tok) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_tok = NULL;
  if (ch->kind == CDD_CST_CHILD_TOKEN) {
    if (ch->val.token->length > 0)
      *out_tok = ch->val.token;
    return CDD_C_SUCCESS;
  }
  for (i = ch->val.node->num_children; i > 0; i--) {
    rc = unroll_last_nonempty_tok(&ch->val.node->children[i - 1], out_tok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*out_tok)
      return CDD_C_SUCCESS;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Finds the first lexical token (including empty tokens carrying trivia)
 * inside a CST child entry.
 *
 * @param[in] ch CST child entry.
 * @param[out] out_tok Receives pointer to first token, or NULL if none.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t unroll_first_tok(const cdd_cst_child_t *ch,
                                      cdd_token_t **out_tok) {
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_tok = NULL;
  if (ch->kind == CDD_CST_CHILD_TOKEN) {
    *out_tok = ch->val.token;
    return CDD_C_SUCCESS;
  }
  for (i = 0; i < ch->val.node->num_children; i++) {
    rc = unroll_first_tok(&ch->val.node->children[i], out_tok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*out_tok)
      return CDD_C_SUCCESS;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Wraps a detached `inner_block` between an optional header snippet and
 * trailing whitespace/newline token, splicing the resulting children into
 * `*enc_container` at `enc_stmt_idx`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] wrap_kind CST node kind for the temporary wrapper.
 * @param[in] hdr_snip Optional C prefix snippet (may be NULL).
 * @param[in,out] inner_block Detached inner `CDD_CST_BLOCK` node (consumed).
 * @param[in] is_newline 1 to emit trailing newline, 0 to emit trailing space.
 * @param[in,out] enc_container Enclosing block or translation unit pointer.
 * @param[in] enc_stmt_idx Child index at which to splice.
 * @return CDD_C_SUCCESS on success, or error code on OOM/fault injection.
 */
static cdd_c_error_t unroll_splice_wrapped_block(
    cdd_cst_tree_t *tree, enum cdd_cst_node_kind_t wrap_kind,
    const char *hdr_snip, cdd_cst_node_t *inner_block, int is_newline,
    cdd_cst_node_t **enc_container, size_t enc_stmt_idx) {
  cdd_cst_node_t *wrap = NULL;
  cdd_cst_builder_t bld;
  cdd_c_error_t rc;

  rc = gnu_alloc_node(wrap_kind, &wrap);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cst_free_node(inner_block));
  }
  rc = cdd_cst_builder_init(&bld, tree, wrap);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_free_node_only(wrap),
                                             cdd_cst_free_node(inner_block)));
  }
  if (hdr_snip) {
    rc = cdd_cst_bld_snippet(&bld, hdr_snip);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                             cdd_c_keep_err(cdd_cst_free_node(wrap),
                                            cdd_cst_free_node(inner_block))));
    }
  }
  rc = cdd_cst_append_child_node(wrap, inner_block);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(
        rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                           cdd_c_keep_err(cdd_cst_free_node(wrap),
                                          cdd_cst_free_node(inner_block))));
  }
  rc = is_newline ? cdd_cst_bld_newline(&bld) : cdd_cst_bld_space(&bld);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                                             cdd_cst_free_node(wrap)));
  }

  /* Transfer leading trivia (such as `\n` after `#endif`, `4b`) from the
     target sibling onto the first spliced token so `#endifint` never forms. */
  {
    cdd_token_t *w_first = NULL;
    cdd_token_t *t_first = NULL;
    rc = unroll_first_tok(&wrap->children[0], &w_first);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                                               cdd_cst_free_node(wrap)));
    }
    rc = unroll_first_tok(&(*enc_container)->children[enc_stmt_idx], &t_first);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                                               cdd_cst_free_node(wrap)));
    }
    if (t_first->leading_trivia) {
      cdd_trivia_t *tr_tail = t_first->leading_trivia;
      while (tr_tail->next)
        tr_tail = tr_tail->next;
      tr_tail->next = w_first->leading_trivia;
      w_first->leading_trivia = t_first->leading_trivia;
      t_first->leading_trivia = NULL;
    }
  }

  rc = cdd_cst_splice_children(tree, enc_container, enc_stmt_idx, 0,
                               wrap->children, wrap->num_children);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_c_keep_err(cdd_cst_builder_free(&bld),
                                             cdd_cst_free_node(wrap)));
  }
  return cdd_c_keep_err(cdd_cst_builder_free(&bld),
                        cdd_cst_free_node_only(wrap));
}

/**
 * @brief Scans forward from `*io_sk` to the terminating `;` of an unbraced
 * sub-statement while tracking balanced parentheses, brackets, and braces.
 *
 * @param[in] tokens Base token array.
 * @param[in] total Total base token count.
 * @param[in,out] io_sk Start token index; updated to index after `;` if found.
 * @param[out] out_semi Receives terminating `;` token pointer, or NULL if none.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t unroll_scan_substmt_end(cdd_token_t *tokens, size_t total,
                                             size_t *io_sk,
                                             cdd_token_t **out_semi) {
  size_t sk = *io_sk;
  int spd = 0;
  int sbd = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_semi = NULL;
  while (sk < total) {
    enum cdd_token_kind_t etk = tokens[sk].kind;
    if (spd == 0 && sbd == 0) {
      int is_pp = 0;
      cdd_c_error_t rc = unroll_is_preproc_tok(&tokens[sk], &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pp)
        break;
    }
    if (etk == CDD_TOKEN_LPAREN || etk == CDD_TOKEN_LBRACKET)
      spd++;
    else if (etk == CDD_TOKEN_RPAREN || etk == CDD_TOKEN_RBRACKET) {
      if (spd == 0)
        break;
      spd--;
    } else if (etk == CDD_TOKEN_LBRACE)
      sbd++;
    else if (etk == CDD_TOKEN_RBRACE) {
      if (sbd == 0)
        break;
      sbd--;
    } else if (spd == 0 && sbd == 0 && etk == CDD_TOKEN_SEMICOLON) {
      *out_semi = &tokens[sk];
      sk++;
      break;
    }
    sk++;
  }
  *io_sk = sk;
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends a null statement `;` after any bare label `label:` immediately
 * preceding a preprocessor directive (`alloc:\n#endif\n\tINTOFF;`) so the label
 * remains valid inside its conditional branch while lowered blocks stay
 * strictly after `#endif`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] tokens Base token array.
 * @param[in] lp_idx Index of `(` of `({ ... })`.
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t unroll_guard_label_before_preproc(
    cdd_cst_tree_t *tree, cdd_token_t *tokens, size_t lp_idx) {
  size_t k;
  cdd_c_error_t rc;
  for (k = lp_idx - 1;; k--) {
    int is_pp = 0;
    if (tokens[k].length == 0)
      continue;
    if (tokens[k].kind == CDD_TOKEN_SEMICOLON ||
        tokens[k].kind == CDD_TOKEN_LBRACE ||
        tokens[k].kind == CDD_TOKEN_RBRACE) {
      break;
    }
    rc = unroll_is_preproc_tok(&tokens[k], &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp) {
      size_t c = k - 1;
      while (tokens[c].length == 0)
        c--;
      if (tokens[c].kind == CDD_TOKEN_COLON) {
        rc = replace_token_with_text(tree, &tokens[c], CDD_TOKEN_COLON, ": ;",
                                     3);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Locates the opening `{` token index of the enclosing
 * compound-statement block (or outermost function block when `force_fn_top` is
 * non-zero) for hoisting uninitialized `T __cdd_stmt_expr_N;` declarations.
 *
 * @param[in] tokens Base token array.
 * @param[in] lp_idx Index of `(` of `({ ... })`.
 * @param[in] force_fn_top 1 to hoist to the outermost function `{`.
 * @param[out] out_lb_idx Receives `{` token index, or `(size_t)-1` if none.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
unroll_find_hoist_lbrace(const cdd_token_t *tokens, size_t lp_idx,
                         int force_fn_top, size_t *out_lb_idx) {
  size_t bk = lp_idx;
  int bd = 0;
  size_t first_lb = (size_t)-1;
  size_t fn_lb = (size_t)-1;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (bk > 0) {
    bk--;
    if (tokens[bk].length == 0)
      continue;
    if (tokens[bk].kind == CDD_TOKEN_RBRACE) {
      bd++;
    } else if (tokens[bk].kind == CDD_TOKEN_LBRACE) {
      if (bd > 0) {
        bd--;
      } else {
        int is_init_or_sw = 0;
        int is_ctrl_rp = 0;
        enum cdd_token_kind_t prev_k =
            (bk > 0) ? tokens[bk - 1].kind : CDD_TOKEN_WHITESPACE;
        if (prev_k == CDD_TOKEN_ASSIGN || prev_k == CDD_TOKEN_COMMA) {
          is_init_or_sw = 1;
        } else if (prev_k == CDD_TOKEN_RPAREN) {
          size_t pk = bk - 1;
          int pd = 1;
          const cdd_token_t *kw;
          while (pd > 0) {
            pk--;
            if (tokens[pk].kind == CDD_TOKEN_RPAREN)
              pd++;
            else if (tokens[pk].kind == CDD_TOKEN_LPAREN)
              pd--;
          }
          kw = &tokens[pk - 1];
          if (kw->length == 6 && memcmp(kw->start, "switch", 6) == 0) {
            is_init_or_sw = 1;
          } else if (kw->kind == CDD_TOKEN_KEYWORD_IF ||
                     (kw->length == 5 && memcmp(kw->start, "while", 5) == 0) ||
                     (kw->length == 3 && memcmp(kw->start, "for", 3) == 0)) {
            is_ctrl_rp = 1;
          } else if (kw->kind != CDD_TOKEN_IDENTIFIER &&
                     kw->kind != CDD_TOKEN_RPAREN) {
            /* C99 compound literal `(struct S){ ... }` initializer brace */
            is_init_or_sw = 1;
          }
        }
        if (!is_init_or_sw) {
          if (first_lb == (size_t)-1)
            first_lb = bk;
          if (prev_k == CDD_TOKEN_RPAREN && !is_ctrl_rp) {
            fn_lb = bk;
            break;
          }
        }
      }
    }
  }
  *out_lb_idx = (!force_fn_top && first_lb != (size_t)-1)
                    ? first_lb
                    : (fn_lb != (size_t)-1 ? fn_lb : first_lb);
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `({ ... })` at `lp_idx .. rparen_idx` is the sole
 * expression of a void-context expression statement (`({ ... });`).
 *
 * @param[in] tokens Base token array.
 * @param[in] lp_idx Index of `(` of `({ ... })`.
 * @param[in] rparen_idx Index of `)` of `({ ... })`.
 * @param[out] out_outer_lp Outermost grouping `(` index to elide.
 * @param[out] out_outer_rp Outermost grouping `)` index to elide.
 * @param[out] out_semi_idx Statement-terminating `;` index to elide.
 * @param[out] out_is_void_ctx Set to 1 if void-context expression statement.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t unroll_is_void_stmt_context(
    const cdd_token_t *tokens, size_t lp_idx, size_t rparen_idx,
    size_t *out_outer_lp, size_t *out_outer_rp, size_t *out_semi_idx,
    int *out_is_void_ctx) {
  size_t olp = lp_idx;
  size_t orp = rparen_idx;
  size_t sk;
  size_t prev_k;
  int is_pp = 0;
  cdd_c_error_t rc;

  *out_is_void_ctx = 0;
  *out_outer_lp = lp_idx;
  *out_outer_rp = rparen_idx;
  *out_semi_idx = 0;

  for (;;) {
    size_t pl = olp;
    size_t nr = orp + 1;
    size_t bpl;
    while (tokens[pl - 1].length == 0)
      pl--;
    if (tokens[pl - 1].kind != CDD_TOKEN_LPAREN ||
        tokens[nr].kind != CDD_TOKEN_RPAREN) {
      break;
    }
    bpl = pl - 1;
    while (tokens[bpl - 1].length == 0)
      bpl--;
    {
      const cdd_token_t *bt = &tokens[bpl - 1];
      if (bt->kind == CDD_TOKEN_IDENTIFIER ||
          bt->kind == CDD_TOKEN_KEYWORD_IF) {
        break;
      }
    }
    olp = pl - 1;
    orp = nr;
  }

  sk = orp + 1;
  if (tokens[sk].kind != CDD_TOKEN_SEMICOLON)
    return CDD_C_SUCCESS;

  prev_k = olp;
  while (tokens[prev_k - 1].length == 0)
    prev_k--;

  {
    const cdd_token_t *pt = &tokens[prev_k - 1];
    rc = unroll_is_preproc_tok(pt, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp || pt->kind == CDD_TOKEN_SEMICOLON ||
        pt->kind == CDD_TOKEN_LBRACE || pt->kind == CDD_TOKEN_RBRACE ||
        pt->kind == CDD_TOKEN_COLON || pt->kind == CDD_TOKEN_KEYWORD_ELSE ||
        (pt->length == 2 && memcmp(pt->start, "do", 2) == 0)) {
      *out_outer_lp = olp;
      *out_outer_rp = orp;
      *out_semi_idx = sk;
      *out_is_void_ctx = 1;
      return CDD_C_SUCCESS;
    }
    if (pt->kind == CDD_TOKEN_RPAREN) {
      size_t bk = prev_k - 1;
      int pd = 1;
      const cdd_token_t *kw;
      while (pd > 0) {
        bk--;
        if (tokens[bk].length == 0)
          continue;
        if (tokens[bk].kind == CDD_TOKEN_RPAREN)
          pd++;
        else if (tokens[bk].kind == CDD_TOKEN_LPAREN)
          pd--;
      }
      kw = &tokens[bk - 1];
      if (kw->kind == CDD_TOKEN_KEYWORD_IF ||
          (kw->length == 5 && memcmp(kw->start, "while", 5) == 0) ||
          (kw->length == 3 && memcmp(kw->start, "for", 3) == 0)) {
        *out_outer_lp = olp;
        *out_outer_rp = orp;
        *out_semi_idx = sk;
        *out_is_void_ctx = 1;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Classifies whether a final value expression `toks[s..e)` inside a
 * void-context statement expression already has a top-level side effect (`=`,
 * `++`, `--`, or call) vs. is a pure constant or variable expression.
 *
 * @param[in] toks Inner statement-expression token array.
 * @param[in] s Inclusive start index of final expression.
 * @param[in] e Exclusive end index of final expression.
 * @param[out] out_has_top_sfx Set to 1 if safe as standalone C statement.
 * @param[out] out_has_ident Set to 1 if expression references any identifier.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t
unroll_classify_void_final_expr(const cdd_token_t *toks, size_t s, size_t e,
                                int *out_has_top_sfx, int *out_has_ident) {
  size_t k;
  int pd = 0;
  int in_top_call = 0;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_has_top_sfx = 0;
  *out_has_ident = 0;
  for (k = s; k < e; k++) {
    enum cdd_token_kind_t tk = toks[k].kind;
    if (tk == CDD_TOKEN_IDENTIFIER)
      *out_has_ident = 1;
    if (tk == CDD_TOKEN_LPAREN || tk == CDD_TOKEN_LBRACKET) {
      if (pd == 0 && tk == CDD_TOKEN_LPAREN && k > s &&
          toks[k - 1].kind == CDD_TOKEN_IDENTIFIER) {
        in_top_call = 1;
      }
      pd++;
    } else if (tk == CDD_TOKEN_RPAREN || tk == CDD_TOKEN_RBRACKET) {
      pd--;
      if (pd == 0 && in_top_call) {
        if (k + 1 == e)
          *out_has_top_sfx = 1;
        in_top_call = 0;
      }
    } else if (pd == 0) {
      if (tk == CDD_TOKEN_ASSIGN) {
        int is_rel_eq = ((toks[k - 1].kind == CDD_TOKEN_LT ||
                          toks[k - 1].kind == CDD_TOKEN_GT) &&
                         toks[k - 2].kind != toks[k - 1].kind);
        if (!is_rel_eq)
          *out_has_top_sfx = 1;
      } else if ((tk == CDD_TOKEN_PLUS || tk == CDD_TOKEN_MINUS) && k + 1 < e &&
                 toks[k + 1].kind == tk &&
                 toks[k + 1].offset == toks[k].offset + 1) {
        *out_has_top_sfx = 1;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Hoists a GNU statement expression `({ s_1; ... s_k; })` starting at
 * `tokens[lp_idx]` (`(`) and `tokens[lp_idx + 1]` (`{`) before its enclosing
 * statement in CST.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] gctx GNU standardizer context.
 * @param[in] lp_idx Token index of `(` in `tree->base_tokens`.
 * @param[in] lbrace_idx Token index of `{` in `tree->base_tokens`.
 * @param[in] current_depth Current function/block brace nesting depth.
 * @param[out] out_rbrace_idx Receives token index of matching `}` if lowered.
 * @param[out] out_rparen_skip Receives `rparen_idx` when inner tokens were
 * detached inline (0 when `inner_block` remains in CST for inner traversal).
 * @return CDD_C_SUCCESS on success, or error code on OOM.
 */
static cdd_c_error_t unroll_hoist_stmt_expr(cdd_cst_tree_t *tree,
                                            struct gnu_standardizer_ctx_t *gctx,
                                            size_t lp_idx, size_t lbrace_idx,
                                            int current_depth,
                                            size_t *out_rbrace_idx,
                                            size_t *out_rparen_skip) {
  cdd_token_t *tokens = tree->base_tokens->tokens;
  size_t total = tree->base_tokens->size;
  size_t rbrace_idx = 0;
  size_t rparen_idx;
  int br_depth = 0;
  size_t k;
  size_t lb_cidx = 0;
  size_t lp_cidx = 0;
  cdd_cst_node_t *lbrace_owner = NULL;
  cdd_cst_node_t *lp_parent = NULL;
  cdd_cst_node_t *inner_block = NULL;
  size_t blk_pos_in_lp = 0;
  cdd_cst_node_t *enc_container = NULL;
  size_t enc_stmt_idx = 0;
  size_t last_semi = 0;
  size_t last_stmt_start;
  int is_void_final = 1;
  char val_type[160];
  int in_preproc_or_split = 0;
  int in_while_cond = 0;
  size_t while_idx = 0;
  size_t while_lp_idx = 0;
  size_t while_rp_idx = 0;
  int in_for_cond_or_step = 0;
  int in_else_if_cond = 0;
  int in_short_circuit_or_ternary = 0;
  int in_ternary = 0;
  int has_sibling_se = 0;
  int is_split_cont = 0;
  int try_pure_inline = 0;
  cdd_token_t *inner_toks = NULL;
  size_t inner_cnt = 0;
  struct unroll_local_var_t inner_vars[16];
  size_t num_inner_vars = 0;
  size_t stmt_starts[32];
  size_t stmt_ends[32];
  size_t num_stmts = 0;
  int all_stmts_semi = 0;
  int has_nested_brace_or_pp = 0;
  int has_child_block = 0;
  cdd_c_error_t rc;

  *out_rbrace_idx = 0;
  *out_rparen_skip = 0;

  for (k = lbrace_idx; k < total; k++) {
    if (tokens[k].length == 0)
      continue;
    if (tokens[k].kind == CDD_TOKEN_LBRACE)
      br_depth++;
    else if (tokens[k].kind == CDD_TOKEN_RBRACE) {
      br_depth--;
      if (br_depth == 0) {
        rbrace_idx = k;
        break;
      }
    }
  }
  if (rbrace_idx == 0)
    return CDD_C_SUCCESS;
  rparen_idx = rbrace_idx + 1;
  if (rparen_idx >= total || tokens[rparen_idx].kind != CDD_TOKEN_RPAREN) {
    return CDD_C_SUCCESS;
  }

  rc = gnu_find_node(tree->root, &tokens[lbrace_idx], &lb_cidx, &lbrace_owner);
  if (rc != CDD_C_SUCCESS)
    return rc;
  inner_block = lbrace_owner;

  rc = gnu_find_node(tree->root, &tokens[lp_idx], &lp_cidx, &lp_parent);
  if (rc != CDD_C_SUCCESS)
    return rc;

  /* Locate enclosing block or translation unit statement slot, and check if we
     crossed a `CDD_CST_PREPROC_CONDITIONAL` (`#if` / `#ifdef`, `4b`) */
  {
    cdd_cst_node_t *cur = lp_parent;
    while (cur->parent->kind != CDD_CST_BLOCK &&
           cur->parent->kind != CDD_CST_TRANSLATION_UNIT) {
      cur = cur->parent;
    }
    enc_container = cur->parent;
    if (cur->kind == CDD_CST_PREPROC_CONDITIONAL ||
        (current_depth > 0 && enc_container->kind != CDD_CST_BLOCK))
      in_preproc_or_split = 1;
    while (enc_container->children[enc_stmt_idx].kind != CDD_CST_CHILD_NODE ||
           enc_container->children[enc_stmt_idx].val.node != cur) {
      enc_stmt_idx++;
    }
  }

  /* Detect enclosing `while (...)`, `for (...; cond; step)`, `else if (...)`,
     short-circuit `&&` / `||` / `?:`, and sibling `({ ... })` (`4b`–`4e`) */
  {
    size_t bk = lp_idx;
    int pd = 0;
    size_t stmt_floor = 0;
    size_t first_semi_floor = 0;
    while (bk > 0) {
      const cdd_token_t *bt;
      int is_pp = 0;
      bk--;
      bt = &tokens[bk];
      if (bt->length == 0)
        continue;
      rc = unroll_is_preproc_tok(bt, &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pp)
        continue;
      if (bt->kind == CDD_TOKEN_RPAREN || bt->kind == CDD_TOKEN_RBRACKET) {
        pd++;
        continue;
      }
      if (bt->kind == CDD_TOKEN_LPAREN || bt->kind == CDD_TOKEN_LBRACKET) {
        if (pd > 0) {
          pd--;
          continue;
        }
        if (bt->kind == CDD_TOKEN_LPAREN) {
          size_t kw_k = bk;
          if (kw_k > 0) {
            const cdd_token_t *kwt = &tokens[kw_k - 1];
            if (kwt->length == 5 && memcmp(kwt->start, "while", 5) == 0) {
              size_t wrp = bk;
              int wpd = 0;
              for (; wrp < total; wrp++) {
                if (tokens[wrp].kind == CDD_TOKEN_LPAREN)
                  wpd++;
                else if (tokens[wrp].kind == CDD_TOKEN_RPAREN) {
                  wpd--;
                  if (wpd == 0)
                    break;
                }
              }
              if (wrp < total) {
                size_t af_w = wrp + 1;
                if (af_w < total && tokens[af_w].kind != CDD_TOKEN_SEMICOLON) {
                  in_while_cond = 1;
                  while_idx = kw_k - 1;
                  while_lp_idx = bk;
                  while_rp_idx = wrp;
                } else {
                  in_for_cond_or_step = 1;
                }
                stmt_floor = bk + 1;
                first_semi_floor = 0;
                break;
              }
            } else if (kwt->length == 3 && memcmp(kwt->start, "for", 3) == 0) {
              size_t frp = bk;
              int fpd = 0;
              size_t semis_before = 0;
              for (; frp < total; frp++) {
                if (tokens[frp].kind == CDD_TOKEN_LPAREN)
                  fpd++;
                else if (tokens[frp].kind == CDD_TOKEN_RPAREN) {
                  fpd--;
                  if (fpd == 0)
                    break;
                } else if (fpd == 1 && frp < lp_idx &&
                           tokens[frp].kind == CDD_TOKEN_SEMICOLON) {
                  semis_before++;
                }
              }
              if (frp < total) {
                if (semis_before >= 1)
                  in_for_cond_or_step = 1;
                stmt_floor =
                    (first_semi_floor > bk + 1) ? first_semi_floor : (bk + 1);
                first_semi_floor = 0;
                break;
              }
            } else if (kwt->kind == CDD_TOKEN_KEYWORD_IF) {
              size_t irp = bk;
              int ipd = 0;
              for (; irp < total; irp++) {
                if (tokens[irp].kind == CDD_TOKEN_LPAREN)
                  ipd++;
                else if (tokens[irp].kind == CDD_TOKEN_RPAREN) {
                  ipd--;
                  if (ipd == 0)
                    break;
                }
              }
              if (irp < total) {
                size_t el_k = kw_k - 1;
                if (el_k > 0 &&
                    tokens[el_k - 1].kind == CDD_TOKEN_KEYWORD_ELSE) {
                  in_else_if_cond = 1;
                }
                stmt_floor = bk + 1;
                first_semi_floor = 0;
                break;
              }
            }
          }
        }
        continue;
      }
      if (pd == 0) {
        if (bt->kind == CDD_TOKEN_SEMICOLON) {
          if (first_semi_floor == 0)
            first_semi_floor = bk + 1;
        } else if (bt->kind == CDD_TOKEN_LBRACE ||
                   bt->kind == CDD_TOKEN_RBRACE) {
          stmt_floor = (first_semi_floor > 0) ? first_semi_floor : (bk + 1);
          first_semi_floor = 0;
          break;
        }
      }
    }
    if (first_semi_floor > stmt_floor)
      stmt_floor = first_semi_floor;

    /* Check for `&&`, `||`, or `?` between `stmt_floor` and `lp_idx` */
    {
      size_t sk;
      for (sk = stmt_floor; sk < lp_idx; sk++) {
        const cdd_token_t *st = &tokens[sk];
        if (st->length == 0)
          continue;
        if (st->kind == CDD_TOKEN_LPAREN || st->kind == CDD_TOKEN_LBRACKET) {
          /* Check if `(` encloses `lp_idx` */
          size_t mrp = sk;
          int mpd = 0;
          for (; mrp < total; mrp++) {
            if (tokens[mrp].length == 0)
              continue;
            if (tokens[mrp].kind == CDD_TOKEN_LPAREN ||
                tokens[mrp].kind == CDD_TOKEN_LBRACKET)
              mpd++;
            else if (tokens[mrp].kind == CDD_TOKEN_RPAREN ||
                     tokens[mrp].kind == CDD_TOKEN_RBRACKET) {
              mpd--;
              if (mpd == 0)
                break;
            }
          }
          if (mrp < lp_idx) {
            sk = mrp;
          }
          continue;
        }
        if (st->length == 1 && st->start[0] == '?') {
          in_short_circuit_or_ternary = 1;
          in_ternary = 1;
          break;
        }
        if (sk + 1 < lp_idx && st->length == 1 && tokens[sk + 1].length == 1 &&
            tokens[sk + 1].offset == st->offset + 1 &&
            ((st->start[0] == '&' && tokens[sk + 1].start[0] == '&') ||
             (st->start[0] == '|' && tokens[sk + 1].start[0] == '|'))) {
          in_short_circuit_or_ternary = 1;
          break;
        }
      }
    }

    /* Check forward for a sibling `({ ... })` in the same statement (`4c`) */
    {
      size_t fk;
      int fpd = 0;
      int fbd = 0;
      for (fk = rparen_idx + 1; fk < total; fk++) {
        const cdd_token_t *ft = &tokens[fk];
        if (fbd == 0 && ft->kind == CDD_TOKEN_SEMICOLON && !in_for_cond_or_step)
          break;
        if (ft->kind == CDD_TOKEN_LPAREN) {
          size_t nb = fk + 1;
          if (nb < total && tokens[nb].kind == CDD_TOKEN_LBRACE) {
            size_t pv = fk;
            int is_cba = 0;
            if (tokens[pv - 1].length == 13 &&
                memcmp(tokens[pv - 1].start, "__extension__", 13) == 0) {
              pv--;
            }
            rc = unroll_is_call_brace_arg(&tokens[pv - 1], &is_cba);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!is_cba) {
              has_sibling_se = 1;
              break;
            }
          }
          fpd++;
        } else if (ft->kind == CDD_TOKEN_RPAREN) {
          if (fpd > 0)
            fpd--;
        } else if (ft->kind == CDD_TOKEN_LBRACE) {
          if (fpd == 0)
            break;
          fbd++;
        } else if (ft->kind == CDD_TOKEN_RBRACE) {
          if (fbd == 0)
            break;
          fbd--;
        }
      }
    }

    /* Check if `enc_stmt_idx` is a CST fragment split after an earlier `{...}`
       (`4c`) */
    if (enc_container->kind == CDD_CST_BLOCK) {
      for (;;) {
        const cdd_token_t *pl = NULL;
        int pl_is_pp = 0;
        rc = unroll_last_nonempty_tok(
            &enc_container->children[enc_stmt_idx - 1], &pl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!pl || pl->kind == CDD_TOKEN_SEMICOLON ||
            pl->kind == CDD_TOKEN_LBRACE || pl->kind == CDD_TOKEN_RBRACE ||
            (pl->kind == CDD_TOKEN_COLON && !in_short_circuit_or_ternary)) {
          break;
        }
        rc = unroll_is_preproc_tok(pl, &pl_is_pp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (pl_is_pp) {
          break;
        }
        is_split_cont = 1;
        enc_stmt_idx--;
      }
    }
  }

  try_pure_inline = (in_preproc_or_split || in_while_cond ||
                     in_for_cond_or_step || in_short_circuit_or_ternary ||
                     in_else_if_cond || has_sibling_se || is_split_cont);

  /* If `try_pure_inline` and there are nested `({ ... })` inside `[lbrace_idx +
     1 .. rbrace_idx)`, lower them inline from inside out first! */
  if (try_pure_inline) {
    size_t nk;
    for (nk = lbrace_idx + 1; nk + 1 < rbrace_idx; nk++) {
      if (tokens[nk].length > 0 && tokens[nk].kind == CDD_TOKEN_LPAREN) {
        size_t nlb = nk + 1;
        if (tokens[nlb].kind == CDD_TOKEN_LBRACE) {
          size_t pv = nk;
          int is_cba = 0;
          while (pv > lbrace_idx + 1 && tokens[pv - 1].length == 0)
            pv--;
          if (pv > lbrace_idx + 1 && tokens[pv - 1].length == 13 &&
              memcmp(tokens[pv - 1].start, "__extension__", 13) == 0) {
            rc = replace_token_with_text(tree, &tokens[pv - 1], CDD_TOKEN_OTHER,
                                         "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
            pv--;
          }
          if (pv != lbrace_idx + 1) {
            rc = unroll_is_call_brace_arg(&tokens[pv - 1], &is_cba);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (!is_cba) {
            size_t sub_rb = 0;
            size_t sub_skip = 0;
            rc = unroll_hoist_stmt_expr(tree, gctx, nk, nlb, current_depth + 1,
                                        &sub_rb, &sub_skip);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (sub_skip > nk)
              nk = sub_skip;
          }
        }
      }
    }
  }

  /* Re-find `blk_pos_in_lp` after any inner mutation */
  blk_pos_in_lp = 0;
  while (blk_pos_in_lp < lp_parent->num_children &&
         (lp_parent->children[blk_pos_in_lp].kind != CDD_CST_CHILD_NODE ||
          lp_parent->children[blk_pos_in_lp].val.node != inner_block)) {
    blk_pos_in_lp++;
  }
  has_child_block = (blk_pos_in_lp < lp_parent->num_children);
  if (!has_child_block) {
    in_preproc_or_split = 1;
    try_pure_inline = 1;
  }

  /* Collect CST leaf tokens of `inner_block` (captures lowered `__typeof`!) or
     flat slice `(lbrace_idx + 1 .. rbrace_idx)` when parsed inside a
     preprocessor conditional / split-brace node, and split into top-level
     statements + local variable table (`4f`) */
  if (has_child_block) {
    rc = unroll_collect_inner_tokens(inner_block, &inner_toks, &inner_cnt);
    if (rc != CDD_C_SUCCESS)
      return rc;
  } else {
    size_t flat_cnt = 0;
    for (k = lbrace_idx + 1; k < rbrace_idx; k++) {
      if (tokens[k].length > 0)
        flat_cnt++;
    }
    if (flat_cnt > 0) {
      size_t fw = 0;
      rc = gnu_malloc(flat_cnt * sizeof(cdd_token_t), (void **)&inner_toks);
      if (rc != CDD_C_SUCCESS)
        return rc;
      for (k = lbrace_idx + 1; k < rbrace_idx; k++) {
        if (tokens[k].length > 0)
          inner_toks[fw++] = tokens[k];
      }
    }
    inner_cnt = flat_cnt;
  }
  {
    int p_d = 0;
    int b_d = 0;
    size_t prev_s = 0;
    for (k = 0; k < inner_cnt; k++) {
      enum cdd_token_kind_t tk = inner_toks[k].kind;
      int is_pp = 0;
      rc = unroll_is_preproc_tok(&inner_toks[k], &is_pp);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(inner_toks);
        return rc;
      }
      if (is_pp)
        has_nested_brace_or_pp = 1;
      if (tk == CDD_TOKEN_LPAREN || tk == CDD_TOKEN_LBRACKET)
        p_d++;
      else if ((tk == CDD_TOKEN_RPAREN || tk == CDD_TOKEN_RBRACKET) && p_d > 0)
        p_d--;
      else if (tk == CDD_TOKEN_LBRACE) {
        b_d++;
        has_nested_brace_or_pp = 1;
      } else if (tk == CDD_TOKEN_RBRACE) {
        b_d--;
        if (b_d == 0 && p_d == 0 && k + 1 < inner_cnt)
          prev_s = k + 1;
      } else if (p_d == 0 && b_d == 0 && tk == CDD_TOKEN_SEMICOLON) {
        if (num_stmts < 32) {
          stmt_starts[num_stmts] = prev_s;
          stmt_ends[num_stmts] = k;
        }
        num_stmts++;
        prev_s = k + 1;
      }
    }
    if (inner_cnt > 0 &&
        inner_toks[inner_cnt - 1].kind == CDD_TOKEN_SEMICOLON && p_d == 0 &&
        num_stmts <= 32) {
      all_stmts_semi = 1;
      for (k = 0; k < num_stmts && num_inner_vars < 16; k++) {
        int is_d = 0;
        int is_sc = 0;
        int has_in = 0;
        size_t in_s = 0;
        struct unroll_local_var_t vtmp;
        if (stmt_ends[k] > stmt_starts[k]) {
          rc = unroll_parse_scalar_decl(gctx, inner_block,
                                        &inner_toks[stmt_starts[k]],
                                        stmt_ends[k] - stmt_starts[k], &is_d,
                                        &is_sc, &vtmp, &has_in, &in_s);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(inner_toks);
            return rc;
          }
          if (is_sc) {
            inner_vars[num_inner_vars++] = vtmp;
          }
        }
      }
    }
  }

  /* Also scan `base_tokens` inside `{ ... }` for `last_stmt_start` /
     `last_semi` used by CST in-place `inner_block` assignment splicing */
  last_stmt_start = lbrace_idx + 1;
  {
    int p_d = 0;
    int b_d = 0;
    size_t prev_boundary = lbrace_idx + 1;
    for (k = lbrace_idx + 1; k < rbrace_idx; k++) {
      enum cdd_token_kind_t tk = tokens[k].kind;
      if (tokens[k].length == 0)
        continue;
      if (tk == CDD_TOKEN_LPAREN || tk == CDD_TOKEN_LBRACKET)
        p_d++;
      else if ((tk == CDD_TOKEN_RPAREN || tk == CDD_TOKEN_RBRACKET) && p_d > 0)
        p_d--;
      else if (tk == CDD_TOKEN_LBRACE)
        b_d++;
      else if (tk == CDD_TOKEN_RBRACE) {
        b_d--;
        if (b_d == 0 && p_d == 0 && k + 1 < rbrace_idx) {
          prev_boundary = k + 1;
        }
      } else if (p_d == 0 && b_d == 0 && tk == CDD_TOKEN_SEMICOLON) {
        last_stmt_start = prev_boundary;
        last_semi = k;
        prev_boundary = k + 1;
      }
    }
  }

  if (all_stmts_semi) {
    rc = unroll_classify_final_stmt(
        gctx, inner_block, inner_toks, stmt_starts[num_stmts - 1],
        stmt_ends[num_stmts - 1], inner_vars, num_inner_vars, tokens, lp_idx,
        &is_void_final, val_type, sizeof(val_type));
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(inner_toks);
      return rc;
    }
  }

  if (current_depth > 0) {
    rc = unroll_guard_label_before_preproc(tree, tokens, lp_idx);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(inner_toks);
      return rc;
    }
  }

  /* Direct Void-Context Statement-Expression Lowering (`5.1`):
     When `({ ... });` is the sole expression of an expression statement
     (including `INTOFF;`, `INTON;`, `#ifdef` blocks, and unbraced
     `if`/`else`/`while`/`do`/`for`/`case`/`default` bodies), lower directly
     in-place to `{ ... }` with zero `__cdd_stmt_expr_N` variables and zero
     `(void)` discards or `-Wunused-value` / `C4555` diagnostics. */
  if (current_depth > 0 && !in_while_cond && !in_for_cond_or_step &&
      !in_short_circuit_or_ternary && !in_else_if_cond && !has_sibling_se) {
    size_t outer_lp = lp_idx;
    size_t outer_rp = rparen_idx;
    size_t semi_idx = 0;
    int is_void_ctx = 0;
    rc = unroll_is_void_stmt_context(tokens, lp_idx, rparen_idx, &outer_lp,
                                     &outer_rp, &semi_idx, &is_void_ctx);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(inner_toks);
      return rc;
    }
    if (is_void_ctx) {
      if (!is_void_final) {
        int has_top_sfx = 0;
        int has_ident = 0;
        rc = unroll_classify_void_final_expr(
            inner_toks, stmt_starts[num_stmts - 1], stmt_ends[num_stmts - 1],
            &has_top_sfx, &has_ident);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(inner_toks);
          return rc;
        }
        if (!has_top_sfx) {
          if (!has_ident) {
            for (k = last_stmt_start; k <= last_semi; k++) {
              rc = replace_token_with_text(tree, &tokens[k], CDD_TOKEN_OTHER,
                                           "", 0);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(inner_toks);
                return rc;
              }
            }
          } else {
            size_t expr_cidx = 0;
            cdd_cst_node_t *expr_owner = NULL;
            rc = gnu_find_node(has_child_block ? inner_block : tree->root,
                               &tokens[last_stmt_start], &expr_cidx,
                               &expr_owner);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(inner_toks);
              return rc;
            }
            rc = gnu_splice_snippet_at(tree, &expr_owner, expr_cidx, 0, "if (");
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(inner_toks);
              return rc;
            }
            rc = replace_token_with_text(tree, &tokens[last_semi],
                                         CDD_TOKEN_SEMICOLON, ") {}", 4);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(inner_toks);
              return rc;
            }
          }
        }
      }
      C_CDD_FREE(inner_toks);
      for (k = outer_lp; k < lbrace_idx; k++) {
        rc = replace_token_with_text(tree, &tokens[k], CDD_TOKEN_OTHER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      for (k = rparen_idx; k <= outer_rp; k++) {
        rc = replace_token_with_text(tree, &tokens[k], CDD_TOKEN_OTHER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = replace_token_with_text(tree, &tokens[semi_idx], CDD_TOKEN_OTHER, "",
                                   0);
      if (rc != CDD_C_SUCCESS)
        return rc;
      *out_rbrace_idx = rbrace_idx;
      return CDD_C_SUCCESS;
    }
  }

  /* Mode 1: Pure Inline Comma-Expression Lowering (`((tmp = (init)), (expr))`)
     with block-top uninitialized `Type tmp;` for `#if`/`#ifdef`, `&&`/`||`,
     `?:`, `while`/`for` conditions, `else if`, and multi-`({...})` statements
     (`4b`–`4f`). */
  if (try_pure_inline && current_depth > 0 && all_stmts_semi &&
      !has_nested_brace_or_pp && num_stmts <= 16) {
    static const char *const k_impure_kw[] = {
        "if",      "else", "for",   "while",    "do",       "switch",
        "return",  "goto", "break", "continue", "case",     "default",
        "typedef", "asm",  "__asm", "__asm__",  "__label__"};
    int is_pure = 1;
    struct unroll_local_var_t pvars[16];
    size_t npvars = 0;
    size_t hoist_lb_idx = (size_t)-1;
    size_t si;

    for (si = 0; si < num_stmts; si++) {
      size_t ss = stmt_starts[si];
      size_t se = stmt_ends[si];
      size_t ti = ss;
      int is_braceless_if = 0;
      int qmarks = 0;
      if (ss >= se)
        continue;
      if (in_ternary && inner_toks[ss].kind == CDD_TOKEN_KEYWORD_IF &&
          ss + 3 < se && inner_toks[ss + 1].kind == CDD_TOKEN_LPAREN) {
        size_t irp = ss + 1;
        int ipd = 0;
        for (; irp < se; irp++) {
          if (inner_toks[irp].kind == CDD_TOKEN_LPAREN)
            ipd++;
          else if (inner_toks[irp].kind == CDD_TOKEN_RPAREN) {
            ipd--;
            if (ipd == 0)
              break;
          }
        }
        if (irp > ss + 2 && irp + 1 < se) {
          is_braceless_if = 1;
          ti = ss + 1;
        }
      }
      for (; ti < se && is_pure; ti++) {
        size_t kw_i;
        for (kw_i = 0; kw_i < sizeof(k_impure_kw) / sizeof(k_impure_kw[0]);
             kw_i++) {
          size_t kl = strlen(k_impure_kw[kw_i]);
          if (inner_toks[ti].length == kl &&
              memcmp(inner_toks[ti].start, k_impure_kw[kw_i], kl) == 0) {
            is_pure = 0;
            break;
          }
        }
        if ((inner_toks[ti].length == 13 &&
             memcmp(inner_toks[ti].start, "__attribute__", 13) == 0) ||
            (inner_toks[ti].length == 11 &&
             memcmp(inner_toks[ti].start, "__attribute", 11) == 0)) {
          is_pure = 0;
        } else if (inner_toks[ti].length == 1 &&
                   inner_toks[ti].start[0] == '?') {
          qmarks++;
        } else if (inner_toks[ti].kind == CDD_TOKEN_COLON) {
          if (qmarks > 0)
            qmarks--;
          else
            is_pure = 0;
        }
      }
      if (!is_pure)
        break;
      if (!is_braceless_if) {
        int is_d = 0;
        int is_sc = 0;
        int has_in = 0;
        size_t in_s = 0;
        struct unroll_local_var_t vtmp;
        rc = unroll_parse_scalar_decl(gctx, inner_block, &inner_toks[ss],
                                      se - ss, &is_d, &is_sc, &vtmp, &has_in,
                                      &in_s);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(inner_toks);
          return rc;
        }
        if (is_d && !is_sc) {
          is_pure = 0;
          break;
        }
        if (is_sc) {
          pvars[npvars++] = vtmp;
        }
      }
    }

    /* Locate target `{` token in `tree->base_tokens` if `npvars > 0` */
    if (is_pure && npvars > 0) {
      rc = unroll_find_hoist_lbrace(
          tokens, lp_idx,
          !(enc_container->kind == CDD_CST_BLOCK && !in_preproc_or_split),
          &hoist_lb_idx);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(inner_toks);
        return rc;
      }
    }

    if (is_pure) {
      size_t comma_cap = inner_cnt * 32 + 256;
      char *comma_buf = NULL;
      size_t cw = 0;
      size_t item_cnt = 0;
      size_t active_vars = 0;
      const char *pooled_c = NULL;
      cdd_c_error_t rc_nf = CDD_C_SUCCESS;

      for (si = 0; si < inner_cnt; si++)
        comma_cap += inner_toks[si].length + 4;
      rc = gnu_malloc(comma_cap, (void **)&comma_buf);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(inner_toks);
        return rc;
      }
      comma_buf[cw++] = '(';

      for (si = 0; si < num_stmts; si++) {
        size_t ss = stmt_starts[si];
        size_t se = stmt_ends[si];
        int is_d = 0;
        int is_sc = 0;
        int has_in = 0;
        size_t in_s = 0;
        struct unroll_local_var_t vtmp;
        if (ss >= se)
          continue;
        if (inner_toks[ss].kind != CDD_TOKEN_KEYWORD_IF) {
          rc = unroll_parse_scalar_decl(gctx, inner_block, &inner_toks[ss],
                                        se - ss, &is_d, &is_sc, &vtmp, &has_in,
                                        &in_s);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(comma_buf);
            C_CDD_FREE(inner_toks);
            return rc;
          }
        }
        if (is_sc) {
          int vid = gctx->stmt_expr_idx++;
          char decl_sfx[256];
          CDD_SNPRINTF(pvars[active_vars].fresh,
                       sizeof(pvars[active_vars].fresh), "__cdd_stmt_expr_%d",
                       vid);
          CDD_SNPRINTF(decl_sfx, sizeof(decl_sfx), " %s %s;",
                       pvars[active_vars].type, pvars[active_vars].fresh);
          rc = unroll_append_tok(tree, &tokens[hoist_lb_idx], decl_sfx);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(comma_buf);
            C_CDD_FREE(inner_toks);
            return rc;
          }
          if (has_in) {
            size_t icap = (se - (ss + in_s)) * 32 + 128;
            char *istr = NULL;
            size_t ti;
            for (ti = ss + in_s; ti < se; ti++)
              icap += inner_toks[ti].length + 4;
            rc = gnu_malloc(icap, (void **)&istr);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(comma_buf);
              C_CDD_FREE(inner_toks);
              return rc;
            }
            /* Initializer evaluates in outer scope BEFORE `active_vars + 1`
               shadows same-named outer variable (`int x = x + 1;`)! */
            rc = unroll_format_renamed_tokens(&inner_toks[ss + in_s],
                                              se - (ss + in_s), pvars,
                                              active_vars, istr, icap);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(istr);
              C_CDD_FREE(comma_buf);
              C_CDD_FREE(inner_toks);
              return rc;
            }
            if (item_cnt > 0) {
              comma_buf[cw++] = ',';
              comma_buf[cw++] = ' ';
            }
            cw += (size_t)CDD_SNPRINTF(comma_buf + cw, comma_cap - cw,
                                       "(%s = (%s))", pvars[active_vars].fresh,
                                       istr);
            item_cnt++;
            C_CDD_FREE(istr);
          }
          active_vars++;
        } else if (inner_toks[ss].kind == CDD_TOKEN_KEYWORD_IF) {
          size_t irp = ss + 1;
          int ipd = 0;
          size_t ccap = (se - ss) * 32 + 128;
          char *cstr = NULL;
          char *tstr = NULL;
          size_t ti;
          for (;; irp++) {
            if (inner_toks[irp].kind == CDD_TOKEN_LPAREN)
              ipd++;
            else if (inner_toks[irp].kind == CDD_TOKEN_RPAREN) {
              ipd--;
              if (ipd == 0)
                break;
            }
          }
          for (ti = ss; ti < se; ti++)
            ccap += inner_toks[ti].length + 4;
          rc = gnu_malloc(ccap, (void **)&cstr);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(comma_buf);
            C_CDD_FREE(inner_toks);
            return rc;
          }
          rc = gnu_malloc(ccap, (void **)&tstr);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(cstr);
            C_CDD_FREE(comma_buf);
            C_CDD_FREE(inner_toks);
            return rc;
          }
          rc = unroll_format_renamed_tokens(&inner_toks[ss + 2], irp - (ss + 2),
                                            pvars, active_vars, cstr, ccap);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(tstr);
            C_CDD_FREE(cstr);
            C_CDD_FREE(comma_buf);
            C_CDD_FREE(inner_toks);
            return rc;
          }
          rc =
              unroll_format_renamed_tokens(&inner_toks[irp + 1], se - (irp + 1),
                                           pvars, active_vars, tstr, ccap);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(tstr);
            C_CDD_FREE(cstr);
            C_CDD_FREE(comma_buf);
            C_CDD_FREE(inner_toks);
            return rc;
          }
          if (item_cnt > 0) {
            comma_buf[cw++] = ',';
            comma_buf[cw++] = ' ';
          }
          cw +=
              (size_t)CDD_SNPRINTF(comma_buf + cw, comma_cap - cw,
                                   "((%s) ? (void)(%s) : (void)0)", cstr, tstr);
          item_cnt++;
          C_CDD_FREE(tstr);
          C_CDD_FREE(cstr);
        } else {
          size_t ecap = (se - ss) * 32 + 128;
          char *estr = NULL;
          size_t ti;
          for (ti = ss; ti < se; ti++)
            ecap += inner_toks[ti].length + 4;
          rc = gnu_malloc(ecap, (void **)&estr);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(comma_buf);
            C_CDD_FREE(inner_toks);
            return rc;
          }
          rc = unroll_format_renamed_tokens(&inner_toks[ss], se - ss, pvars,
                                            active_vars, estr, ecap);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(estr);
            C_CDD_FREE(comma_buf);
            C_CDD_FREE(inner_toks);
            return rc;
          }
          if (item_cnt > 0) {
            comma_buf[cw++] = ',';
            comma_buf[cw++] = ' ';
          }
          cw += (size_t)CDD_SNPRINTF(comma_buf + cw, comma_cap - cw, "(%s)",
                                     estr);
          item_cnt++;
          C_CDD_FREE(estr);
        }
      }

      if (item_cnt == 0 || is_void_final) {
        if (item_cnt > 0) {
          comma_buf[cw++] = ',';
          comma_buf[cw++] = ' ';
        }
        cw += (size_t)CDD_SNPRINTF(comma_buf + cw, comma_cap - cw, "((void)0)");
      }
      comma_buf[cw++] = ')';
      comma_buf[cw] = '\0';
      C_CDD_FREE(inner_toks);

      if (has_child_block) {
        rc = cdd_cst_remove_child(lp_parent, blk_pos_in_lp);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(comma_buf);
          return rc;
        }
        rc_nf = unroll_node_free(inner_block);
      }
      rc = cdd_pool_string_safe(tree, comma_buf, &pooled_c);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(comma_buf);
        return cdd_c_keep_err(rc, rc_nf);
      }
      C_CDD_FREE(comma_buf);

      rc = replace_token_with_text(tree, &tokens[lp_idx], CDD_TOKEN_IDENTIFIER,
                                   pooled_c, strlen(pooled_c));
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_nf);
      }
      for (k = lp_idx + 1; k <= rbrace_idx; k++) {
        if (!has_child_block && tokens[k].length > 0) {
          rc =
              replace_token_with_text(tree, &tokens[k], CDD_TOKEN_OTHER, "", 0);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_nf);
          }
        } else {
          tokens[k].kind = CDD_TOKEN_OTHER;
          tokens[k].start = (const uint8_t *)"";
          tokens[k].length = 0;
        }
      }
      rc = replace_token_with_text(tree, &tokens[rparen_idx], CDD_TOKEN_OTHER,
                                   "", 0);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_nf);
      }

      *out_rbrace_idx = rbrace_idx;
      *out_rparen_skip = rparen_idx;
      return rc_nf;
    }
  }

  /* Mode 2b: Impure multi-statement `({ ... })` inside `while (cond) body` ->
     `for (;;) { <hoisted>; if (!(cond)) break; body }` (`4e`). */
  if (in_while_cond && !is_void_final) {
    size_t body_s = while_rp_idx + 1;
    size_t body_end = 0;
    if (tokens[body_s].kind == CDD_TOKEN_LBRACE) {
      int bbd = 0;
      size_t bk;
      for (bk = body_s; bk < total && body_end == 0; bk++) {
        if (tokens[bk].kind == CDD_TOKEN_LBRACE)
          bbd++;
        else if (tokens[bk].kind == CDD_TOKEN_RBRACE) {
          bbd--;
          if (bbd == 0)
            body_end = bk;
        }
      }
    } else {
      int spd = 0;
      size_t bk;
      for (bk = body_s; bk < total && body_end == 0; bk++) {
        if (tokens[bk].kind == CDD_TOKEN_LPAREN ||
            tokens[bk].kind == CDD_TOKEN_LBRACKET)
          spd++;
        else if ((tokens[bk].kind == CDD_TOKEN_RPAREN ||
                  tokens[bk].kind == CDD_TOKEN_RBRACKET) &&
                 spd > 0)
          spd--;
        else if (spd == 0 && tokens[bk].kind == CDD_TOKEN_SEMICOLON)
          body_end = bk;
      }
    }
    if (body_end >= body_s) {
      int se_idx = gctx->stmt_expr_idx++;
      char tmp_nm[64];
      size_t pre_cnt = stmt_starts[num_stmts - 1];
      size_t fin_s = stmt_starts[num_stmts - 1];
      size_t fin_e = stmt_ends[num_stmts - 1];
      size_t pre_cap = 32;
      size_t fin_cap = 32;
      size_t cond_cap = 32;
      char *pre_str = NULL;
      char *fin_str = NULL;
      char *cond_str = NULL;
      char *for_hdr = NULL;
      const char *pooled_tmp = NULL;
      const char *pooled_hdr = NULL;
      size_t hdr_cap;
      cdd_c_error_t rc_nf = CDD_C_SUCCESS;

      CDD_SNPRINTF(tmp_nm, sizeof(tmp_nm), "__cdd_stmt_expr_%d", se_idx);
      for (k = 0; k < pre_cnt; k++)
        pre_cap += inner_toks[k].length + 2;
      for (k = fin_s; k < fin_e; k++)
        fin_cap += inner_toks[k].length + 2;
      rc = gnu_malloc(pre_cap, (void **)&pre_str);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(inner_toks);
        return rc;
      }
      rc = gnu_tokens_to_str(inner_toks, pre_cnt, pre_str, pre_cap);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(pre_str);
        C_CDD_FREE(inner_toks);
        return rc;
      }
      rc = gnu_malloc(fin_cap, (void **)&fin_str);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(pre_str);
        C_CDD_FREE(inner_toks);
        return rc;
      }
      rc = gnu_tokens_to_str(&inner_toks[fin_s], fin_e - fin_s, fin_str,
                             fin_cap);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(inner_toks);
        C_CDD_FREE(fin_str);
        C_CDD_FREE(pre_str);
        return rc;
      }
      C_CDD_FREE(inner_toks);
      inner_toks = NULL;

      if (has_child_block) {
        rc = cdd_cst_remove_child(lp_parent, blk_pos_in_lp);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(fin_str);
          C_CDD_FREE(pre_str);
          return rc;
        }
        rc_nf = unroll_node_free(inner_block);
      }
      rc = cdd_pool_string_safe(tree, tmp_nm, &pooled_tmp);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(fin_str);
        C_CDD_FREE(pre_str);
        return cdd_c_keep_err(rc, rc_nf);
      }
      rc = replace_token_with_text(tree, &tokens[lp_idx], CDD_TOKEN_IDENTIFIER,
                                   pooled_tmp, strlen(pooled_tmp));
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(fin_str);
        C_CDD_FREE(pre_str);
        return cdd_c_keep_err(rc, rc_nf);
      }
      for (k = lp_idx + 1; k <= rbrace_idx; k++) {
        if (!has_child_block && tokens[k].length > 0) {
          rc =
              replace_token_with_text(tree, &tokens[k], CDD_TOKEN_OTHER, "", 0);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(fin_str);
            C_CDD_FREE(pre_str);
            return cdd_c_keep_err(rc, rc_nf);
          }
        } else {
          tokens[k].kind = CDD_TOKEN_OTHER;
          tokens[k].start = (const uint8_t *)"";
          tokens[k].length = 0;
        }
      }
      rc = replace_token_with_text(tree, &tokens[rparen_idx], CDD_TOKEN_OTHER,
                                   "", 0);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(fin_str);
        C_CDD_FREE(pre_str);
        return cdd_c_keep_err(rc, rc_nf);
      }

      for (k = while_lp_idx + 1; k < while_rp_idx; k++)
        cond_cap += tokens[k].length + 2;
      rc = gnu_malloc(cond_cap, (void **)&cond_str);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(fin_str);
        C_CDD_FREE(pre_str);
        return cdd_c_keep_err(rc, rc_nf);
      }
      rc = gnu_tokens_to_str(&tokens[while_lp_idx + 1],
                             while_rp_idx - (while_lp_idx + 1), cond_str,
                             cond_cap);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(cond_str);
        C_CDD_FREE(fin_str);
        C_CDD_FREE(pre_str);
        return cdd_c_keep_err(rc, rc_nf);
      }
      hdr_cap = strlen(val_type) + strlen(tmp_nm) * 2 + strlen(pre_str) +
                strlen(fin_str) + strlen(cond_str) + 96;
      rc = gnu_malloc(hdr_cap, (void **)&for_hdr);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(cond_str);
        C_CDD_FREE(fin_str);
        C_CDD_FREE(pre_str);
        return cdd_c_keep_err(rc, rc_nf);
      }
      CDD_SNPRINTF(for_hdr, hdr_cap,
                   "for (;;) { %s %s; { %s %s = (%s); } if (!(%s)) break;",
                   val_type, tmp_nm, pre_str, tmp_nm, fin_str, cond_str);
      C_CDD_FREE(cond_str);
      C_CDD_FREE(fin_str);
      C_CDD_FREE(pre_str);

      rc = cdd_pool_string_safe(tree, for_hdr, &pooled_hdr);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(for_hdr);
        return cdd_c_keep_err(rc, rc_nf);
      }
      C_CDD_FREE(for_hdr);
      rc = replace_token_with_text(tree, &tokens[while_idx],
                                   CDD_TOKEN_IDENTIFIER, pooled_hdr,
                                   strlen(pooled_hdr));
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_nf);
      }
      for (k = while_idx + 1; k <= while_rp_idx; k++) {
        if (tokens[k].length > 0) {
          rc =
              replace_token_with_text(tree, &tokens[k], CDD_TOKEN_OTHER, "", 0);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, rc_nf);
          }
        }
      }
      rc = unroll_append_tok(tree, &tokens[body_end], " }");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_nf);
      }
      *out_rbrace_idx = rbrace_idx;
      *out_rparen_skip = rparen_idx;
      return rc_nf;
    }
  }

  C_CDD_FREE(inner_toks);
  inner_toks = NULL;

  if (!has_child_block) {
    *out_rbrace_idx = rbrace_idx;
    *out_rparen_skip = rparen_idx;
    return CDD_C_SUCCESS;
  }

  /* Never hoist to file-scope `static __cdd_stmt_fn_N(void)` when inside a
     function body (`current_depth > 0`, `4e`). */
  if (enc_container->kind == CDD_CST_BLOCK || current_depth > 0) {
    char tmp_name[64];
    char decl_hdr[280];
    int se_idx = gctx->stmt_expr_idx++;
    cdd_cst_node_t *stmt_node = enc_container->children[enc_stmt_idx].val.node;
    int wrap_substmt = 0;
    size_t sub_insert_cidx = 0;
    size_t after_preproc_cidx = (size_t)-1;
    cdd_token_t *sub_end_semi = NULL;
    size_t hoist_lb_idx = (size_t)-1;

    /* Check if `lp_parent == stmt_node` starts with `else`, `do`, `case ... :`,
       `default :`, or an unbraced `if`/`while`/`for` header before `lp_cidx`,
       and stop immediately at any intervening preprocessor directive (`#endif`)
       so synthesized `{ ... }` blocks never cross preprocessor boundaries. */
    if (lp_parent == stmt_node && lp_cidx > 0) {
      size_t ck = lp_cidx;
      int pd = 0;
      while (ck > 0) {
        const cdd_cst_child_t *ch = &stmt_node->children[ck - 1];
        if (ch->kind == CDD_CST_CHILD_TOKEN) {
          enum cdd_token_kind_t tk = ch->val.token->kind;
          int tok_is_pp = 0;
          if (ch->val.token->length == 0) {
            ck--;
            continue;
          }
          rc = unroll_is_preproc_tok(ch->val.token, &tok_is_pp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (tok_is_pp) {
            after_preproc_cidx = ck;
            break;
          }
          if (tk == CDD_TOKEN_RPAREN || tk == CDD_TOKEN_RBRACKET) {
            if (pd == 0) {
              /* Check if `)` closes `if (...)` / `while (...)` / `for (...)` */
              size_t pk = ck - 1;
              int ppd = 1;
              while (pk > 0 && ppd > 0) {
                pk--;
                if (stmt_node->children[pk].kind == CDD_CST_CHILD_TOKEN &&
                    stmt_node->children[pk].val.token->length > 0) {
                  if (stmt_node->children[pk].val.token->kind ==
                      CDD_TOKEN_RPAREN)
                    ppd++;
                  else if (stmt_node->children[pk].val.token->kind ==
                           CDD_TOKEN_LPAREN)
                    ppd--;
                }
              }
              if (ppd == 0 && pk > 0 &&
                  stmt_node->children[pk - 1].kind == CDD_CST_CHILD_TOKEN) {
                const cdd_token_t *kwt = stmt_node->children[pk - 1].val.token;
                if (kwt->kind == CDD_TOKEN_KEYWORD_IF ||
                    (kwt->length == 5 && memcmp(kwt->start, "while", 5) == 0) ||
                    (kwt->length == 3 && memcmp(kwt->start, "for", 3) == 0)) {
                  sub_insert_cidx = ck;
                  wrap_substmt = 1;
                  break;
                }
              }
            }
            pd++;
          } else if (tk == CDD_TOKEN_LPAREN || tk == CDD_TOKEN_LBRACKET) {
            if (pd == 0)
              break;
            pd--;
          } else if (pd == 0 &&
                     (tk == CDD_TOKEN_KEYWORD_ELSE || tk == CDD_TOKEN_COLON ||
                      (ch->val.token->length == 2 &&
                       memcmp(ch->val.token->start, "do", 2) == 0))) {
            sub_insert_cidx = ck;
            wrap_substmt = 1;
            break;
          }
        }
        ck--;
      }
      if (!wrap_substmt && after_preproc_cidx == (size_t)-1 &&
          stmt_node->children[0].kind == CDD_CST_CHILD_TOKEN &&
          stmt_node->children[0].val.token->kind == CDD_TOKEN_KEYWORD_ELSE) {
        sub_insert_cidx = 1;
        wrap_substmt = 1;
      }
      if (wrap_substmt) {
        size_t sk = rparen_idx + 1;
        if (sub_insert_cidx == 1 &&
            stmt_node->children[1].kind == CDD_CST_CHILD_TOKEN &&
            stmt_node->children[1].val.token->kind == CDD_TOKEN_KEYWORD_IF) {
          /* `else if ( ... ({ ... }) ... ) <stmt> [else <stmt>]*`: count exact
             open parens between `if` and `lp_idx` (`4d`!) so nested calls like
             `else if (f(({ ... })))` close the full `if (...)` header! */
          int hpd = 0;
          size_t if_tok_idx = lp_idx;
          while (tokens[if_tok_idx].kind != CDD_TOKEN_KEYWORD_IF) {
            if_tok_idx--;
          }
          {
            size_t hk;
            for (hk = if_tok_idx + 1; hk < lp_idx; hk++) {
              if (tokens[hk].kind == CDD_TOKEN_LPAREN)
                hpd++;
              else if (tokens[hk].kind == CDD_TOKEN_RPAREN && hpd > 0)
                hpd--;
            }
          }
          while (sk < total && hpd > 0) {
            if (tokens[sk].kind == CDD_TOKEN_LPAREN)
              hpd++;
            else if (tokens[sk].kind == CDD_TOKEN_RPAREN)
              hpd--;
            sk++;
          }
          for (;;) {
            if (sk + 1 < total && tokens[sk].kind == CDD_TOKEN_KEYWORD_IF &&
                tokens[sk + 1].kind == CDD_TOKEN_LPAREN) {
              int ipd = 1;
              sk += 2;
              while (sk < total && ipd > 0) {
                if (tokens[sk].kind == CDD_TOKEN_LPAREN)
                  ipd++;
                else if (tokens[sk].kind == CDD_TOKEN_RPAREN)
                  ipd--;
                sk++;
              }
            }
            if (sk < total && tokens[sk].kind == CDD_TOKEN_LBRACE) {
              int bbd = 1;
              sk++;
              while (sk < total) {
                if (tokens[sk].kind == CDD_TOKEN_LBRACE)
                  bbd++;
                else if (tokens[sk].kind == CDD_TOKEN_RBRACE) {
                  bbd--;
                  if (bbd == 0) {
                    sub_end_semi = &tokens[sk];
                    sk++;
                    break;
                  }
                }
                sk++;
              }
            } else {
              rc = unroll_scan_substmt_end(tokens, total, &sk, &sub_end_semi);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (sub_end_semi && sk < total &&
                tokens[sk].kind == CDD_TOKEN_KEYWORD_ELSE) {
              sk++;
              continue;
            }
            break;
          }
        } else {
          rc = unroll_scan_substmt_end(tokens, total, &sk, &sub_end_semi);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!sub_end_semi) {
          wrap_substmt = 0;
        }
      }
    }

    CDD_SNPRINTF(tmp_name, sizeof(tmp_name), "__cdd_stmt_expr_%d", se_idx);

    if (!is_void_final) {
      size_t expr_cidx = 0;
      cdd_cst_node_t *expr_owner = NULL;
      char assign_snip[96];
      rc = unroll_find_hoist_lbrace(
          tokens, lp_idx,
          !(enc_container->kind == CDD_CST_BLOCK && !in_preproc_or_split),
          &hoist_lb_idx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (hoist_lb_idx != (size_t)-1) {
        /* If `val_type` references a block-local `struct`/`union`/`typedef`
           declared between `hoist_lb_idx` and `lp_idx`, hoist immediately after
           that type's `;` so `val_type` is in scope while remaining before
           subsequent executable statements. */
        size_t tk_s;
        const char *ty_id = val_type;
        size_t ty_id_len;
        if (strncmp(ty_id, "struct ", 7) == 0)
          ty_id += 7;
        else if (strncmp(ty_id, "union ", 6) == 0)
          ty_id += 6;
        else if (strncmp(ty_id, "enum ", 5) == 0)
          ty_id += 5;
        ty_id_len = 0;
        while (ty_id[ty_id_len] != '\0' && ty_id[ty_id_len] != ' ') {
          ty_id_len++;
        }
        {
          int local_bd = 0;
          for (tk_s = hoist_lb_idx + 1; tk_s < lp_idx; tk_s++) {
            if (tokens[tk_s].kind == CDD_TOKEN_LBRACE)
              local_bd++;
            else if (tokens[tk_s].kind == CDD_TOKEN_RBRACE)
              local_bd--;
            else if (local_bd == 0 &&
                     tokens[tk_s].kind == CDD_TOKEN_IDENTIFIER &&
                     tokens[tk_s].length == ty_id_len &&
                     memcmp(tokens[tk_s].start, ty_id, ty_id_len) == 0) {
              size_t sm = tk_s + 1;
              int sm_bd = 0;
              while (sm < lp_idx) {
                if (tokens[sm].kind == CDD_TOKEN_LBRACE)
                  sm_bd++;
                else if (tokens[sm].kind == CDD_TOKEN_RBRACE)
                  sm_bd--;
                else if (sm_bd == 0 && tokens[sm].kind == CDD_TOKEN_SEMICOLON) {
                  hoist_lb_idx = sm;
                  break;
                }
                sm++;
              }
            }
          }
        }
        CDD_SNPRINTF(decl_hdr, sizeof(decl_hdr), " %s %s;", val_type, tmp_name);
        rc = unroll_append_tok(tree, &tokens[hoist_lb_idx], decl_hdr);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      rc = gnu_find_node(inner_block, &tokens[last_stmt_start], &expr_cidx,
                         &expr_owner);
      if (rc != CDD_C_SUCCESS)
        return rc;
      CDD_SNPRINTF(assign_snip, sizeof(assign_snip), "%s = (", tmp_name);
      rc = gnu_splice_snippet_at(tree, &expr_owner, expr_cidx, 0, assign_snip);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, &tokens[last_semi],
                                   CDD_TOKEN_SEMICOLON, ");", 2);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }

    rc = cdd_cst_remove_child(lp_parent, blk_pos_in_lp);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (wrap_substmt) {
      char close_b[32];
      const char *pooled_cb = NULL;
      rc = unroll_splice_wrapped_block(tree, CDD_CST_UNKNOWN, "{ ", inner_block,
                                       0, &lp_parent, sub_insert_cidx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      CDD_SNPRINTF(close_b, sizeof(close_b), "%.*s }",
                   (int)(sub_end_semi->length & 15u),
                   (const char *)sub_end_semi->start);
      rc = cdd_pool_string_safe(tree, close_b, &pooled_cb);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, sub_end_semi, sub_end_semi->kind,
                                   pooled_cb, strlen(pooled_cb));
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else if (after_preproc_cidx != (size_t)-1) {
      rc = unroll_splice_wrapped_block(tree, CDD_CST_UNKNOWN, NULL, inner_block,
                                       0, &lp_parent, after_preproc_cidx);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      rc = unroll_splice_wrapped_block(tree, CDD_CST_UNKNOWN, NULL, inner_block,
                                       0, &enc_container, enc_stmt_idx);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }

    if (!is_void_final) {
      const char *pooled_tmp = NULL;
      rc = cdd_pool_string_safe(tree, tmp_name, &pooled_tmp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, &tokens[lp_idx], CDD_TOKEN_IDENTIFIER,
                                   pooled_tmp, strlen(pooled_tmp));
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, &tokens[rparen_idx], CDD_TOKEN_OTHER,
                                   "", 0);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      rc = replace_token_with_text(tree, &tokens[lp_idx], CDD_TOKEN_LPAREN,
                                   "((void)0", 8);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  } else {
    /* Global / translation-unit scope: synthesize static helper function */
    char fn_name[64];
    char call_open[72];
    char fn_hdr[256];
    const char *pooled_call = NULL;
    int se_idx = gctx->stmt_expr_idx++;

    CDD_SNPRINTF(fn_name, sizeof(fn_name), "__cdd_stmt_fn_%d", se_idx);
    CDD_SNPRINTF(call_open, sizeof(call_open), "%s(", fn_name);
    CDD_SNPRINTF(fn_hdr, sizeof(fn_hdr), "static %s %s(void) ",
                 !is_void_final ? val_type : "void", fn_name);

    if (!is_void_final) {
      size_t expr_cidx = 0;
      cdd_cst_node_t *expr_owner = NULL;
      rc = gnu_find_node(inner_block, &tokens[last_stmt_start], &expr_cidx,
                         &expr_owner);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = gnu_splice_snippet_at(tree, &expr_owner, expr_cidx, 0, "return (");
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, &tokens[last_semi],
                                   CDD_TOKEN_SEMICOLON, ");", 2);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }

    rc = cdd_cst_remove_child(lp_parent, blk_pos_in_lp);
    if (rc != CDD_C_SUCCESS)
      return rc;

    rc = unroll_splice_wrapped_block(tree, CDD_CST_FUNCTION_DEFINITION, fn_hdr,
                                     inner_block, 1, &enc_container,
                                     enc_stmt_idx);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_pool_string_safe(tree, call_open, &pooled_call);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = replace_token_with_text(tree, &tokens[lp_idx], CDD_TOKEN_IDENTIFIER,
                                 pooled_call, strlen(pooled_call));
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  *out_rbrace_idx = rbrace_idx;
  return CDD_C_SUCCESS;
}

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
static cdd_c_error_t unroll_is_addr_label_site(const cdd_token_t *toks,
                                               size_t k, int *out_is_addr) {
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

/**
 * @brief Standardizes GNU scope/statement extensions
 * (`__attribute__((cleanup))`, `__label__` local labels, statement expressions
 * `({...})`, VLAs, and zero-length arrays) using semantic context.
 *
 * @param[in,out] tree CST tree to transform.
 * @param[in,out] gctx Optional GNU standardizer context.
 * @return CDD_C_SUCCESS on success, or error code on failure.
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
          rc = unroll_is_call_brace_arg(&tree->base_tokens->tokens[prev_ne - 1],
                                        &is_cba);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!is_cba) {
          size_t hoisted_rb = 0;
          size_t rp_skip = 0;
          rc = unroll_hoist_stmt_expr(tree, ctx_p, i, lb_i, current_depth,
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

/**
 * @brief Standardizes GNU scope/statement extensions without pre-built context.
 *
 * @param[in,out] tree CST tree to transform.
 * @param[in] config Optional transformation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
cdd_c_error_t gnu_standardize_unroll(cdd_cst_tree_t *tree,
                                     const cdd_transform_config_t *config) {
  struct gnu_standardizer_ctx_t local_ctx;
  memset(&local_ctx, 0, sizeof(local_ctx));
  local_ctx.config = config;
  return gnu_standardize_unroll_ctx(tree, &local_ctx);
}
