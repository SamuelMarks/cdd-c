/**
 * @file c_lowering_modern_atomics.c
 * @brief C11 _Atomic type qualifier and <stdatomic.h> intrinsic lowering
 * passes.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_modern_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_modern_atomics.c`. */
#define C_LOW_FILE_SALT 0x17000
#endif

/**
 * @brief Scoped lowered `_Atomic` variable or shadowing non-atomic symbol.
 */
struct c_low_scoped_var_t {
  char name[96];     /**< Variable or enum constant identifier */
  char val_type[96]; /**< Unqualified value type for temporary hoisting */
  size_t scope_s;    /**< Inclusive start token index of lexical scope */
  size_t scope_e;    /**< Inclusive end token index of lexical scope */
};

/**
 * @brief Appends a scoped variable entry to a dynamically grown array.
 *
 * @param[in,out] arr Pointer to heap array pointer.
 * @param[in,out] cnt Current element count.
 * @param[in,out] cap Current allocated element capacity.
 * @param[in] name Identifier slice bytes.
 * @param[in] nlen Identifier byte length.
 * @param[in] vtype Null-terminated value type string (may be empty).
 * @param[in] sc_s Scope start token index.
 * @param[in] sc_e Scope end token index.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static cdd_c_error_t c_low_push_scoped_var(struct c_low_scoped_var_t **arr,
                                           size_t *cnt, size_t *cap,
                                           const uint8_t *name, size_t nlen,
                                           const char *vtype, size_t sc_s,
                                           size_t sc_e) {
  if (nlen >= 95)
    return CDD_C_SUCCESS;
  if (*cnt >= *cap) {
    size_t ncap = (*cap == 0) ? 16 : (*cap * 2);
    struct c_low_scoped_var_t *narr = NULL;
    cdd_c_error_t rc =
        gnu_malloc(ncap * sizeof(struct c_low_scoped_var_t), (void **)&narr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*cnt > 0) {
      memcpy(narr, *arr, *cnt * sizeof(struct c_low_scoped_var_t));
    }
    C_CDD_FREE(*arr);
    *arr = narr;
    *cap = ncap;
  }
  memcpy((*arr)[*cnt].name, name, nlen);
  (*arr)[*cnt].name[nlen] = '\0';
  CDD_SNPRINTF((*arr)[*cnt].val_type, sizeof((*arr)[0].val_type), "%s",
               vtype[0] != '\0' ? vtype : "long");
  (*arr)[*cnt].scope_s = sc_s;
  (*arr)[*cnt].scope_e = sc_e;
  (*cnt)++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Appends an `_Atomic` variable name to `ctx->atomic_vars` with dynamic
 * geometric growth.
 *
 * @param[in,out] ctx Lowering context owning `atomic_vars`.
 * @param[in] name Identifier slice bytes.
 * @param[in] nlen Identifier byte length.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t c_low_record_atomic_var(
    struct c_lowering_ctx_t *ctx, const uint8_t *name, size_t nlen) {
  if (nlen >= 95)
    return CDD_C_SUCCESS;
  if (ctx->num_atomic_vars >= ctx->cap_atomic_vars) {
    size_t ncap = (ctx->cap_atomic_vars == 0) ? 8 : (ctx->cap_atomic_vars * 2);
    char(*narr)[96] = NULL;
    cdd_c_error_t rc = gnu_malloc(ncap * sizeof(*narr), (void **)&narr);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ctx->num_atomic_vars > 0) {
      memcpy(narr, ctx->atomic_vars, ctx->num_atomic_vars * sizeof(*narr));
    }
    C_CDD_FREE(ctx->atomic_vars);
    ctx->atomic_vars = narr;
    ctx->cap_atomic_vars = ncap;
  }
  memcpy(ctx->atomic_vars[ctx->num_atomic_vars], name, nlen);
  ctx->atomic_vars[ctx->num_atomic_vars][nlen] = '\0';
  ctx->num_atomic_vars++;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `s[0..len)` at `tok_idx` resolves to an active lowered
 * `_Atomic` variable (and is not shadowed by an inner non-atomic declaration).
 *
 * @param[in] at_vars Lowered atomic variable table.
 * @param[in] num_at Number of entries in `at_vars`.
 * @param[in] sh_vars Inner non-atomic shadow table.
 * @param[in] num_sh Number of entries in `sh_vars`.
 * @param[in] s Identifier bytes.
 * @param[in] len Byte length.
 * @param[in] tok_idx Token index of the identifier occurrence.
 * @param[out] out_is_atomic Set to 1 if active atomic variable.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_lookup_scoped_atomic(
    const struct c_low_scoped_var_t *at_vars, size_t num_at,
    const struct c_low_scoped_var_t *sh_vars, size_t num_sh, const uint8_t *s,
    size_t len, size_t tok_idx, int *out_is_atomic) {
  size_t k;
  int found = 0;
  size_t best_s = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_atomic = 0;
  for (k = 0; k < num_at; k++) {
    if (tok_idx >= at_vars[k].scope_s && tok_idx <= at_vars[k].scope_e &&
        strlen(at_vars[k].name) == len &&
        memcmp(at_vars[k].name, s, len) == 0) {
      found = 1;
      best_s = at_vars[k].scope_s;
    }
  }
  if (!found)
    return CDD_C_SUCCESS;
  for (k = 0; k < num_sh; k++) {
    if (tok_idx >= sh_vars[k].scope_s && tok_idx <= sh_vars[k].scope_e &&
        sh_vars[k].scope_s > best_s && strlen(sh_vars[k].name) == len &&
        memcmp(sh_vars[k].name, s, len) == 0) {
      return CDD_C_SUCCESS;
    }
  }
  *out_is_atomic = 1;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_lookup_scoped_atomic`. */
#define c_low_lookup_scoped_atomic(at, nat, sh, nsh, s, l, ti, out_at)         \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_lookup_scoped_atomic((at), (nat), (sh), (nsh), (s), (l), \
                                           (ti), (out_at)))
#endif

/**
 * @brief Resolves the unqualified pointee value type for an atomic pointer
 * argument `toks[arg_s..arg_e)`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] at_vars Scoped atomic variable table.
 * @param[in] num_at Number of entries in `at_vars`.
 * @param[in] arg_s Start token index of pointer argument.
 * @param[in] arg_e Exclusive end token index of pointer argument.
 * @param[out] out_ty Destination buffer for resolved value type.
 * @param[in] cap Capacity of `out_ty`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_infer_atomic_pointee(
    struct c_lowering_ctx_t *ctx, const struct c_low_scoped_var_t *at_vars,
    size_t num_at, size_t arg_s, size_t arg_e, char *out_ty, size_t cap);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_infer_atomic_pointee`. */
#define c_low_infer_atomic_pointee(ctx, at, nat, as, ae, out_ty, cap)          \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_infer_atomic_pointee((ctx), (at), (nat), (as), (ae),     \
                                           (out_ty), (cap)))
#endif

/* Resolves the unqualified pointee value type for an atomic pointer arg. */
static cdd_c_error_t(c_low_infer_atomic_pointee)(
    struct c_lowering_ctx_t *ctx, const struct c_low_scoped_var_t *at_vars,
    size_t num_at, size_t arg_s, size_t arg_e, char *out_ty, size_t cap) {
  const cdd_token_t *toks = ctx->tree->base_tokens->tokens;
  size_t p = arg_s;
  char ev[128];
  int is_tn = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif

  CDD_SNPRINTF(out_ty, cap, "size_t");
  rc = c_low_next_nz(toks, arg_s, arg_e, &p);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (p < arg_e && toks[p].length == 1 && toks[p].start[0] == '&') {
    size_t q = 0;
    int q_is_id = 0;
    rc = c_low_next_nz(toks, p + 1, arg_e, &q);
    if (rc != CDD_C_SUCCESS)
      return rc;
    while (q < arg_e && toks[q].kind == CDD_TOKEN_LPAREN) {
      rc = c_low_next_nz(toks, q + 1, arg_e, &q);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (q < arg_e) {
      rc = c_low_is_ident_tok(&toks[q], &q_is_id);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    if (q_is_id) {
      size_t k;
      for (k = num_at; k-- > 0;) {
        if (q >= at_vars[k].scope_s && q <= at_vars[k].scope_e) {
          int eq_nm = 0;
          rc = c_low_tok_eq(&toks[q], at_vars[k].name, &eq_nm);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (eq_nm) {
            CDD_SNPRINTF(out_ty, cap, "%s", at_vars[k].val_type);
            return CDD_C_SUCCESS;
          }
        }
      }
    }
  }
  ev[0] = '\0';
  if (arg_e > arg_s) {
    const cdd_cst_scope_t *cur_sc = ctx->sem_env->global_scope;
    char *st;
    const char *s;
    rc = c_low_scope_at_tok(ctx, cur_sc, arg_s, &cur_sc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_cst_eval_tokens_type(ctx->sem_env, cur_sc, &toks[arg_s],
                                  arg_e - arg_s, CDD_CST_TYPE_MODE_RVALUE, ev,
                                  sizeof(ev), &is_tn);
    if (rc != CDD_C_SUCCESS)
      return rc;
    st = strrchr(ev, '*');
    s = ev;
    if (st != NULL) {
      *st = '\0';
      if (st[-1] == ' ')
        st[-1] = '\0';
      while (strncmp(s, "volatile ", 9) == 0 ||
             strncmp(s, "_Atomic ", 8) == 0) {
        s += (s[0] == 'v') ? 9 : 8;
      }
      CDD_SNPRINTF(out_ty, cap, "%s", s);
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` terminates a preceding statement/label so a following
 * `atomic_fetch_*` call returning unused value sits at statement start.
 *
 * @param[in] tok Preceding non-empty token.
 * @param[out] out_is_prev Receives 1 if statement boundary token, 0 otherwise.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static cdd_c_error_t c_low_is_stmt_prev_tok(const cdd_token_t *tok,
                                            int *out_is_prev) {
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (tok->kind == CDD_TOKEN_SEMICOLON || tok->kind == CDD_TOKEN_LBRACE ||
      tok->kind == CDD_TOKEN_RBRACE || tok->kind == CDD_TOKEN_COLON) {
    *out_is_prev = 1;
    return CDD_C_SUCCESS;
  }
  return c_low_is_pp_tok(tok, out_is_prev);
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_stmt_prev_tok`. */
#define c_low_is_stmt_prev_tok(tok, out_is_prev)                               \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_stmt_prev_tok((tok), (out_is_prev)))
#endif

/**
 * @brief Rewrites a single `<stdatomic.h>` call site `toks[call_i..rp]` when
 * sufficient arguments were parsed.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] at_vars Scoped atomic variable table.
 * @param[in] num_at Number of entries in `at_vars`.
 * @param[in] op_kind Classified intrinsic kind (1..5).
 * @param[in] op_sym Compound assignment operator for `op_kind == 4`.
 * @param[in] call_i Index of intrinsic identifier token.
 * @param[in] rp Index of closing `)` token.
 * @param[in] blk_lb_i Index of enclosing block `{` token.
 * @param[in] nargs Number of parsed arguments (1..3).
 * @param[in] arg_s Argument start token indices.
 * @param[in] arg_e Argument exclusive end token indices.
 * @param[out] out_replaced Set to 1 if `toks[call_i..rp]` was replaced.
 * @return CDD_C_SUCCESS or error code.
 */
static cdd_c_error_t c_low_emit_atomic_call_repl(
    struct c_lowering_ctx_t *ctx, const struct c_low_scoped_var_t *at_vars,
    size_t num_at, int op_kind, const char *op_sym, size_t call_i, size_t rp,
    size_t blk_lb_i, size_t nargs, const size_t *arg_s, const size_t *arg_e,
    int *out_replaced) {
  cdd_cst_tree_t *tree = ctx->tree;
  char *a0 = NULL;
  char *a1 = NULL;
  char *a2 = NULL;
  struct c_low_strbuf_t rsb;
  cdd_c_error_t rc;

  *out_replaced = 0;
  memset(&rsb, 0, sizeof(rsb));

  rc = c_low_slice_text_dup(tree->base_tokens->tokens, arg_s[0], arg_e[0], &a0);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;
  if (nargs >= 2) {
    rc = c_low_slice_text_dup(tree->base_tokens->tokens, arg_s[1], arg_e[1],
                              &a1);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }
  if (nargs >= 3) {
    rc = c_low_slice_text_dup(tree->base_tokens->tokens, arg_s[2], arg_e[2],
                              &a2);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (op_kind == 1) {
    rc = c_low_sb_append_n(&rsb, 3, "(*(", a0, "))");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  } else if (op_kind == 2 && a1 != NULL) {
    rc = c_low_sb_append_n(&rsb, 5, "(*(", a0, ") = (", a1, "))");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  } else if ((op_kind == 3 || op_kind == 4) && a1 != NULL) {
    size_t pk = 0;
    size_t nk = 0;
    int is_stmt = 0;
    rc = c_low_prev_nz(tree->base_tokens->tokens, call_i, &pk);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    rc = c_low_next_nz(tree->base_tokens->tokens, rp + 1,
                       tree->base_tokens->size, &nk);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (tree->base_tokens->tokens[nk].kind == CDD_TOKEN_SEMICOLON) {
      rc = c_low_is_stmt_prev_tok(&tree->base_tokens->tokens[pk - 1], &is_stmt);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (is_stmt) {
      rc = c_low_sb_append_n(&rsb, 7, "(*(", a0, ") ",
                             op_kind == 3 ? "=" : op_sym, " (", a1, "))");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    } else {
      char vty[128];
      char hdecl[200];
      char tnm[48];
      int tid = ++ctx->at_tmp_idx;
      rc = c_low_infer_atomic_pointee(ctx, at_vars, num_at, arg_s[0], arg_e[0],
                                      vty, sizeof(vty));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      CDD_SNPRINTF(tnm, sizeof(tnm), "__cdd_at_%d", tid);
      CDD_SNPRINTF(hdecl, sizeof(hdecl), " %s %s;", vty, tnm);
      rc = c_low_insert_after_lbrace(tree, &tree->base_tokens->tokens[blk_lb_i],
                                     hdecl);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = c_low_sb_append_n(&rsb, 13, "(", tnm, " = *(", a0, "), *(", a0, ") ",
                             op_kind == 3 ? "=" : op_sym, " (", a1, "), ", tnm,
                             ")");
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  } else if (op_kind == 5 && a1 != NULL && a2 != NULL) {
    ctx->used_atomic = 1;
    ctx->used_atomic_cas = 1;
    rc = c_low_sb_append_n(&rsb, 13, "__awm_atom_cas_ret(((*(", a0, ") == *(",
                           a1, ")) ? (*(", a0, ") = (", a2, "), 1) : (*(", a1,
                           ") = *(", a0, "), 0)))");
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
  }

  if (rsb.len > 0) {
    rc = c_low_replace_span(tree, call_i, rp, rsb.data);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    *out_replaced = 1;
  }

cleanup:
  C_CDD_FREE(a0);
  C_CDD_FREE(a1);
  C_CDD_FREE(a2);
  return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
}

/**
 * @brief Checks whether call argument `toks[as..ae)` evaluates to an
 * `_Atomic`-qualified pointer (`_Atomic(T) *`, `_Atomic T *`, `atomic_* *`)
 * that is not already explicitly cast to `(void *)` or `(const void *)`.
 *
 * @param[in] ctx Lowering context with `sem_env`.
 * @param[in] as Inclusive start token index of argument.
 * @param[in] ae Exclusive end token index of argument.
 * @param[out] out_is_at_ptr Set to 1 if argument needs `(void *)` / `(const
 * void *)` cast.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_is_atomic_ptr_arg(
    struct c_lowering_ctx_t *ctx, size_t as, size_t ae, int *out_is_at_ptr);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_atomic_ptr_arg`. */
#define c_low_is_atomic_ptr_arg(ctx, as, ae, out_is_at_ptr)                    \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_atomic_ptr_arg((ctx), (as), (ae), (out_is_at_ptr)))
#endif

/* Checks whether call argument `toks[as..ae)` evaluates to an `_Atomic`
   pointer. */
static NO_DISCARD
cdd_c_error_t(c_low_is_atomic_ptr_arg)(struct c_lowering_ctx_t *ctx, size_t as,
                                       size_t ae, int *out_is_at_ptr) {
  const cdd_token_t *toks = ctx->tree->base_tokens->tokens;
  char ety[160];
  int is_tn = 0;
  const char *last_star;
  const char *at_pos;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_at_ptr = 0;

  {
    const cdd_cst_scope_t *cur_sc = ctx->sem_env->global_scope;
    ety[0] = '\0';
    rc = c_low_scope_at_tok(ctx, cur_sc, as, &cur_sc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = cdd_cst_eval_tokens_type(ctx->sem_env, cur_sc, &toks[as], ae - as,
                                  CDD_CST_TYPE_MODE_RVALUE, ety, sizeof(ety),
                                  &is_tn);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  last_star = strrchr(ety, '*');
  if (last_star != NULL) {
    at_pos = strstr(ety, "_Atomic");
    if (at_pos == NULL)
      at_pos = strstr(ety, "atomic_");
    if (at_pos != NULL) {
      *out_is_at_ptr = 1;
      return CDD_C_SUCCESS;
    }
  }

  /* Fallback TU token scan for `<obj>-><fld>` / `<obj>.<fld>` or `<var>` when
     outer struct tag came from an unexpanded header */
  if (toks[as].kind != CDD_TOKEN_LPAREN) {
    const cdd_token_t *id_t = NULL;
    int is_member = 0;
    size_t k;
    if (ae == as + 1 && toks[as].kind == CDD_TOKEN_IDENTIFIER) {
      id_t = &toks[as];
    } else if (ae == as + 2 && toks[as].length == 1 &&
               toks[as].start[0] == '&') {
      id_t = &toks[as + 1];
    } else if (ae >= as + 3 && (toks[ae - 2].kind == CDD_TOKEN_ARROW ||
                                toks[ae - 2].kind == CDD_TOKEN_DOT)) {
      id_t = &toks[ae - 1];
      is_member = 1;
    }
    if (id_t != NULL) {
      for (k = 1; k < as; k++) {
        if (toks[k].kind == CDD_TOKEN_IDENTIFIER &&
            toks[k].length == id_t->length &&
            memcmp(toks[k].start, id_t->start, id_t->length) == 0 &&
            !(toks[k - 1].kind == CDD_TOKEN_DOT ||
              toks[k - 1].kind == CDD_TOKEN_ARROW)) {
          size_t b = k;
          int saw_at = 0;
          int saw_star = (as + 2 == ae);
          while (b > 0) {
            const cdd_token_t *bt = &toks[b - 1];
            if (bt->kind == CDD_TOKEN_SEMICOLON ||
                bt->kind == CDD_TOKEN_LBRACE || bt->kind == CDD_TOKEN_RBRACE ||
                (!is_member && bt->kind == CDD_TOKEN_COMMA)) {
              break;
            }
            if (bt->kind == CDD_TOKEN_STAR)
              saw_star = 1;
            if ((bt->length == 7 && memcmp(bt->start, "_Atomic", 7) == 0) ||
                (bt->length > 7 && memcmp(bt->start, "atomic_", 7) == 0)) {
              saw_at = 1;
            }
            b--;
          }
          if (saw_at && (saw_star || toks[k + 1].kind == CDD_TOKEN_LBRACKET)) {
            *out_is_at_ptr = 1;
            return CDD_C_SUCCESS;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Wraps `_Atomic(T) *` / `_Atomic T *` arguments passed to untyped
 * memory APIs (`free`, `zfree`, `zfree_usable`, `realloc`, `zrealloc`,
 * `ztryrealloc`, `extend_to_usable`, `memcpy`, `memmove`, `memset`, `memcmp`)
 * in explicit `(void *)` / `(const void *)` casts prior to fallback `volatile`
 * lowering (`C4090` / `-Wdiscarded-qualifiers` hygiene).
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_wrap_atomic_mem_args(struct c_lowering_ctx_t *ctx) {
  static const struct {
    const char *name;
    int arg0_mode; /* 1 = (void *), 2 = (const void *) */
    int arg1_mode; /* 0 = none, 2 = (const void *) */
  } k_mem_apis[] = {{"free", 1, 0},
                    {"zfree", 1, 0},
                    {"zfree_usable", 1, 0},
                    {"realloc", 1, 0},
                    {"zrealloc", 1, 0},
                    {"zrealloc_usable", 1, 0},
                    {"ztryrealloc", 1, 0},
                    {"ztryrealloc_usable", 1, 0},
                    {"extend_to_usable", 1, 0},
                    {"memset", 1, 0},
                    {"memcpy", 1, 2},
                    {"memmove", 1, 2},
                    {"memcmp", 2, 2}};
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (i = 0; i + 3 < tree->base_tokens->size; i++) {
    const cdd_token_t *t = &tree->base_tokens->tokens[i];
    size_t api_idx = sizeof(k_mem_apis) / sizeof(k_mem_apis[0]);
    size_t mi;
    if (t->kind != CDD_TOKEN_IDENTIFIER ||
        tree->base_tokens->tokens[i + 1].kind != CDD_TOKEN_LPAREN ||
        (i > 0 && (tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_DOT ||
                   tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_ARROW))) {
      continue;
    }
    for (mi = 0; mi < sizeof(k_mem_apis) / sizeof(k_mem_apis[0]); mi++) {
      if (strlen(k_mem_apis[mi].name) == t->length &&
          memcmp(t->start, k_mem_apis[mi].name, t->length) == 0) {
        api_idx = mi;
        break;
      }
    }
    if (api_idx < sizeof(k_mem_apis) / sizeof(k_mem_apis[0])) {
      size_t rp = 0;
      rc = c_low_find_matching_delim(tree->base_tokens->tokens, i + 1,
                                     tree->base_tokens->size, &rp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (rp < tree->base_tokens->size &&
          !(rp + 1 < tree->base_tokens->size &&
            tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_LBRACE)) {
        size_t arg_s[2];
        size_t arg_e[2];
        size_t nargs = 0;
        size_t cur_s = 0;
        size_t ai;
        rc = c_low_next_nz(tree->base_tokens->tokens, i + 2, rp, &cur_s);
        if (rc != CDD_C_SUCCESS)
          return rc;
        while (cur_s < rp && nargs < 2) {
          size_t ae = 0;
          rc = c_low_scan_init_item_end(tree->base_tokens->tokens, cur_s, rp, 0,
                                        &ae);
          if (rc != CDD_C_SUCCESS)
            return rc;
          arg_s[nargs] = cur_s;
          arg_e[nargs] = ae;
          nargs++;
          cur_s = (ae < rp) ? (ae + 1) : rp;
        }
        for (ai = 0; ai < nargs; ai++) {
          int mode = (ai == 0) ? k_mem_apis[api_idx].arg0_mode
                               : k_mem_apis[api_idx].arg1_mode;
          if (mode != 0) {
            int need_cast = 0;
            rc = c_low_is_atomic_ptr_arg(ctx, arg_s[ai], arg_e[ai], &need_cast);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (need_cast) {
              char *as_txt = NULL;
              struct c_low_strbuf_t csb;
              memset(&csb, 0, sizeof(csb));
              rc = c_low_slice_text_dup(tree->base_tokens->tokens, arg_s[ai],
                                        arg_e[ai], &as_txt);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = c_low_sb_append_n(
                  &csb, 3, (mode == 2) ? "(const void *)(" : "(void *)(",
                  as_txt, ")");
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(as_txt);
                return cdd_c_keep_err(rc, c_low_sb_free(&csb));
              }
              C_CDD_FREE(as_txt);
              rc = c_low_replace_span(tree, arg_s[ai], arg_e[ai] - 1, csb.data);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&csb));
              }
              rc = c_low_sb_free(&csb);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Lowers `_Atomic(T)` and `_Atomic` inside `#define` directives when
 * fallback `_Atomic` lowering is active (including `#define valkey_atomic
 * _Atomic` and upstream `#define _Atomic(T) ...` shims in `server.h:827`),
 * preserving exact 1-byte `volatile uint8_t` storage inside packed structs.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in,out] ptk Preprocessor `#define` token.
 * @param[out] out_used Set to 1 if `_Atomic` was lowered inside `ptk`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_rewrite_define_atomic(
    cdd_cst_tree_t *tree, cdd_token_t *ptk, int *out_used);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_rewrite_define_atomic`. */
#define c_low_rewrite_define_atomic(tree, ptk, out_used)                       \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_rewrite_define_atomic((tree), (ptk), (out_used)))
#endif

/* Lowers `_Atomic(T)` and `_Atomic` inside `#define` directives. */
static NO_DISCARD
cdd_c_error_t(c_low_rewrite_define_atomic)(cdd_cst_tree_t *tree,
                                           cdd_token_t *ptk, int *out_used) {
  const char *s = (const char *)ptk->start;
  size_t len = ptk->length;
  size_t pos = 0;
  size_t mn_s;
  size_t mn_l;
  int found_sub = 0;
  size_t si;
  struct c_low_strbuf_t sb;
  cdd_c_error_t rc = CDD_C_SUCCESS;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_used = 0;
  for (si = 0; si + 7 <= len; si++) {
    if (memcmp(s + si, "_Atomic", 7) == 0) {
      found_sub = 1;
      break;
    }
  }
  if (!found_sub)
    return CDD_C_SUCCESS;

  memset(&sb, 0, sizeof(sb));
  while (isspace((unsigned char)s[pos]) || s[pos] == '#')
    pos++;
  pos += 6;
  while (isspace((unsigned char)s[pos]))
    pos++;
  mn_s = pos;
  while (pos < len && (isalnum((unsigned char)s[pos]) || s[pos] == '_'))
    pos++;
  mn_l = pos - mn_s;

  /* Upstream fallback `#define _Atomic(T) ...` or `#define _Atomic ...` */
  if (mn_l == 7 && memcmp(s + mn_s, "_Atomic", 7) == 0) {
    const char *pooled = NULL;
    if (pos < len && s[pos] == '(') {
      size_t ps = pos + 1;
      size_t pe;
      while (ps < len && isspace((unsigned char)s[ps]))
        ps++;
      pe = ps;
      while (pe < len && (isalnum((unsigned char)s[pe]) || s[pe] == '_'))
        pe++;
      if (pe > ps) {
        char pnm[64];
        size_t pl = (pe - ps < 63) ? (pe - ps) : 63;
        memcpy(pnm, s + ps, pl);
        pnm[pl] = '\0';
        rc = c_low_sb_append_n(&sb, 4, "#define _Atomic(", pnm, ") volatile ",
                               pnm);
        if (rc != CDD_C_SUCCESS)
          goto fail;
      }
    }
    if (sb.len == 0) {
      rc = c_low_sb_append(&sb, "#define _Atomic volatile");
      if (rc != CDD_C_SUCCESS)
        goto fail;
    }
    rc = cdd_pool_string_safe(tree, sb.data, &pooled);
    if (rc != CDD_C_SUCCESS)
      goto fail;
    rc = replace_token_with_text(tree, ptk, ptk->kind, pooled, strlen(pooled));
    if (rc != CDD_C_SUCCESS)
      goto fail;
    *out_used = 1;
    goto fail;
  }

  /* Skip optional macro parameter list `(<params>)` */
  if (pos < len && s[pos] == '(') {
    pos++;
    while (pos < len && s[pos] != ')')
      pos++;
    if (pos < len)
      pos++;
  }

  /* Rewrite `_Atomic(<type>)` and `_Atomic` tokens inside macro body */
  {
    size_t last_cp = 0;
    int hits = 0;
    while (pos < len) {
      char c = s[pos];
      if (c == '"' || c == '\'') {
        char q = c;
        pos++;
        while (pos < len && s[pos] != q) {
          pos += (s[pos] == '\\' && pos + 1 < len) ? 2 : 1;
        }
        if (pos < len)
          pos++;
        continue;
      }
      if (c == '/' && pos + 1 < len && s[pos + 1] == '*') {
        pos += 2;
        while (pos + 1 < len && !(s[pos] == '*' && s[pos + 1] == '/'))
          pos++;
        pos = (pos + 1 < len) ? (pos + 2) : len;
        continue;
      }
      if (c == '_' && pos + 7 <= len && memcmp(s + pos, "_Atomic", 7) == 0 &&
          !(isalnum((unsigned char)s[pos - 1]) || s[pos - 1] == '_') &&
          !(pos + 7 < len &&
            (isalnum((unsigned char)s[pos + 7]) || s[pos + 7] == '_'))) {
        size_t lp = pos + 7;
        rc = c_low_sb_append_len(&sb, s + last_cp, pos - last_cp);
        if (rc != CDD_C_SUCCESS)
          goto fail;
        while (lp < len && (s[lp] == ' ' || s[lp] == '\t'))
          lp++;
        if (lp < len && s[lp] == '(') {
          size_t rp = lp + 1;
          int pd = 1;
          while (rp < len && pd > 0) {
            if (s[rp] == '(')
              pd++;
            else if (s[rp] == ')')
              pd--;
            rp++;
          }
          if (pd == 0) {
            size_t is = lp + 1;
            size_t ie = rp - 1;
            int has_par = 0;
            size_t ik;
            while (is < ie && isspace((unsigned char)s[is]))
              is++;
            while (ie > is && isspace((unsigned char)s[ie - 1]))
              ie--;
            for (ik = is; ik < ie; ik++) {
              if (s[ik] == '(')
                has_par = 1;
            }
            if (ie > is && s[ie - 1] == '*' && !has_par) {
              rc = c_low_sb_append_len(&sb, s + is, ie - is);
              if (rc != CDD_C_SUCCESS)
                goto fail;
              rc = c_low_sb_append_len(&sb, " volatile", 9);
              if (rc != CDD_C_SUCCESS)
                goto fail;
            } else {
              rc = c_low_sb_append_len(&sb, "volatile ", 9);
              if (rc != CDD_C_SUCCESS)
                goto fail;
              rc = c_low_sb_append_len(&sb, s + is, ie - is);
              if (rc != CDD_C_SUCCESS)
                goto fail;
            }
            last_cp = rp;
            pos = rp;
            hits++;
            continue;
          }
        }
        rc = c_low_sb_append_len(&sb, "volatile", 8);
        if (rc != CDD_C_SUCCESS)
          goto fail;
        last_cp = pos + 7;
        pos += 7;
        hits++;
        continue;
      }
      pos++;
    }
    if (hits > 0) {
      const char *pooled = NULL;
      rc = c_low_sb_append_len(&sb, s + last_cp, len - last_cp);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      rc = cdd_pool_string_safe(tree, sb.data, &pooled);
      if (rc != CDD_C_SUCCESS)
        goto fail;
      rc =
          replace_token_with_text(tree, ptk, ptk->kind, pooled, strlen(pooled));
      if (rc != CDD_C_SUCCESS)
        goto fail;
      *out_used = 1;
    }
  }
fail:;
  return cdd_c_keep_err(rc, c_low_sb_free(&sb));
}

/*
 * @brief Lowers C11 `_Atomic(T)` / `_Atomic T` declarations, `<stdatomic.h>`
 * `atomic_*_explicit` / `atomic_exchange*` / `atomic_compare_exchange_*`
 * intrinsics, and direct load, store, `++`, `--`, `+=`, `-=`, `|=`, `&=`, `^=`
 * operations with proper lexical scoping.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t c_lower_atomics(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  struct c_low_scoped_var_t *at_vars = NULL;
  size_t num_at = 0;
  size_t cap_at = 0;
  struct c_low_scoped_var_t *sh_vars = NULL;
  size_t num_sh = 0;
  size_t cap_sh = 0;
  size_t blk_lb[64];
  size_t blk_rb[64];
  int blk_agg[64];
  size_t i;
  int brace_d = 0;
  int paren_d = 0;
  size_t outer_lp = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  /* In `--target-msvc=iso-c99` / `iso-c11` (Host Clang/GCC), leave `_Atomic`
     and `<stdatomic.h>` untouched so native C11 `<stdatomic.h>` compiles
     cleanly */
  if (ctx->config &&
      (ctx->config->target_profile == CDD_TARGET_PROFILE_ISO_C99 ||
       ctx->config->target_profile == CDD_TARGET_PROFILE_ISO_C11) &&
      !ctx->config->target_c89) {
    return CDD_C_SUCCESS;
  }

  /* Modern MSVC (`/std:c11 /experimental:c11atomics`) with `auto-win-msvc`
     supports C11 `_Atomic` and `<stdatomic.h>` natively; keep real atomics. */
  if (ctx->config &&
      (ctx->config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) != 0 &&
      ctx->config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN &&
      !ctx->config->target_c89 && !ctx->config->target_c99) {
    return CDD_C_SUCCESS;
  }

  memset(blk_lb, 0, sizeof(blk_lb));
  memset(blk_rb, 0, sizeof(blk_rb));
  memset(blk_agg, 0, sizeof(blk_agg));

  rc = c_low_wrap_atomic_mem_args(ctx);
  if (rc != CDD_C_SUCCESS)
    goto cleanup;

  /* 1. Lower `<stdatomic.h>`, `_Atomic(T)`, and `_Atomic` qualifier + record
        lexically scoped atomic variables (excluding struct/union members and
        pointer-to-atomic `*p` variables) */
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    if (t->kind == CDD_TOKEN_PREPROC_DEFINE) {
      int def_used = 0;
      rc = c_low_rewrite_define_atomic(tree, t, &def_used);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (def_used)
        ctx->used_atomic = 1;
      continue;
    }

    if (t->kind == CDD_TOKEN_PREPROC_INCLUDE) {
      int has_stdat = 0;
      rc = c_low_tok_contains(t, "stdatomic.h", &has_stdat);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (has_stdat) {
        ctx->used_atomic = 1;
        ctx->used_atomic_hdr = 1;
        rc = replace_token_with_text(tree, t, t->kind,
                                     "/* <stdatomic.h> lowered */\n", 28);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        continue;
      }
    }

    if (t->kind == CDD_TOKEN_LPAREN) {
      if (paren_d == 0)
        outer_lp = i;
      paren_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RPAREN) {
      if (paren_d > 0)
        paren_d--;
      continue;
    }
    if (t->kind == CDD_TOKEN_LBRACE) {
      int is_agg = (brace_d > 0 && blk_agg[(brace_d - 1) & 63]);
      size_t rbi = tree->base_tokens->size;
      if (!is_agg) {
        rc =
            c_low_lbrace_is_agg(tree->base_tokens->tokens, i, 1, NULL, &is_agg);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, i,
                                      tree->base_tokens->size, &rbi);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      blk_lb[brace_d & 63] = i;
      blk_rb[brace_d & 63] = rbi;
      blk_agg[brace_d & 63] = is_agg;
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      continue;
    }

    if ((t->kind == CDD_TOKEN_IDENTIFIER ||
         t->kind == CDD_TOKEN_KEYWORD_ATOMIC) &&
        t->length == 7 && memcmp(t->start, "_Atomic", 7) == 0) {
      size_t after_spec = i + 1;
      int is_paren_form = 0;
      char val_ty[96];
      val_ty[0] = '\0';
      ctx->used_atomic = 1;
      if (i + 3 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t rp = i + 2;
        int pd = 1;
        while (rp < tree->base_tokens->size) {
          if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_RPAREN) {
            pd--;
            if (pd == 0)
              break;
          }
          rp++;
        }
        if (rp < tree->base_tokens->size) {
          char inner_t[96];
          char vspec[160];
          size_t ilen;
          is_paren_form = 1;
          rc = c_low_slice_text(tree->base_tokens->tokens, i + 2, rp, inner_t,
                                sizeof(inner_t));
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          CDD_SNPRINTF(val_ty, sizeof(val_ty), "%s", inner_t);
          ilen = strlen(inner_t);
          if (inner_t[ilen - 1] == '*' && strchr(inner_t, '(') == NULL) {
            CDD_SNPRINTF(vspec, sizeof(vspec), "%s volatile", inner_t);
          } else {
            CDD_SNPRINTF(vspec, sizeof(vspec), "volatile %s", inner_t);
          }
          rc = c_low_replace_span(tree, i, rp, vspec);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          /* Maintain `paren_d` unaffected since `( ... )` was consumed */
          after_spec = rp + 1;
        }
      } else {
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "volatile",
                                     8);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }

      /* Do NOT record struct/union fields as standalone atomic variables! */
      if (brace_d > 0 && blk_agg[(brace_d - 1) & 63])
        continue;

      /* Determine lexical scope end of this `_Atomic` declaration */
      {
        size_t sc_end = tree->base_tokens->size;
        int skip_proto = 0;
        if (brace_d == 0 && paren_d > 0) {
          /* Parameter declaration inside `fn( ... _Atomic int p ... )` */
          size_t prp = outer_lp + 1;
          int ppd = 1;
          while (prp < tree->base_tokens->size && ppd > 0) {
            if (tree->base_tokens->tokens[prp].kind == CDD_TOKEN_LPAREN)
              ppd++;
            else if (tree->base_tokens->tokens[prp].kind == CDD_TOKEN_RPAREN)
              ppd--;
            prp++;
          }
          rc = c_low_next_nz(tree->base_tokens->tokens, prp,
                             tree->base_tokens->size, &prp);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (prp < tree->base_tokens->size &&
              tree->base_tokens->tokens[prp].kind == CDD_TOKEN_LBRACE) {
            rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, prp,
                                            tree->base_tokens->size, &sc_end);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          } else {
            skip_proto = 1;
          }
        } else if (brace_d > 0) {
          sc_end = blk_rb[(brace_d - 1) & 63];
        }

        if (!skip_proto) {
          size_t k = after_spec;
          int saw_eq = 0;
          int saw_ptr_star = 0;
          int saw_fn_paren = 0;
          int dpd = 0;
          cdd_token_t *last_id = NULL;
          size_t last_id_idx = 0;
          if (!is_paren_form && k < tree->base_tokens->size) {
            int k_is_ty =
                (tree->base_tokens->tokens[k].kind == CDD_TOKEN_KEYWORD_INT);
            if (!k_is_ty) {
              rc = c_low_is_ident_tok(&tree->base_tokens->tokens[k], &k_is_ty);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
            if (k_is_ty) {
              CDD_SNPRINTF(val_ty, sizeof(val_ty), "%.*s",
                           (int)tree->base_tokens->tokens[k].length,
                           (const char *)tree->base_tokens->tokens[k].start);
            }
          }
          rc = c_low_next_nz(tree->base_tokens->tokens, after_spec,
                             tree->base_tokens->size, &k);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          while (k < tree->base_tokens->size) {
            cdd_token_t *dk = &tree->base_tokens->tokens[k];
            if (dpd == 0 && (dk->kind == CDD_TOKEN_SEMICOLON ||
                             dk->kind == CDD_TOKEN_RPAREN ||
                             dk->kind == CDD_TOKEN_LBRACE)) {
              if (last_id && !saw_ptr_star && !saw_fn_paren) {
                rc = c_low_push_scoped_var(&at_vars, &num_at, &cap_at,
                                           last_id->start, last_id->length,
                                           val_ty, last_id_idx + 1, sc_end);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = c_low_record_atomic_var(ctx, last_id->start,
                                             last_id->length);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
              }
              break;
            }
            if (dk->kind == CDD_TOKEN_LPAREN) {
              if (!saw_eq && dpd == 0 && last_id != NULL)
                saw_fn_paren = 1;
              dpd++;
            } else if (dk->kind == CDD_TOKEN_RPAREN) {
              dpd--;
            } else if (dpd == 0 && dk->kind == CDD_TOKEN_COMMA) {
              if (last_id && !saw_ptr_star && !saw_fn_paren) {
                rc = c_low_push_scoped_var(&at_vars, &num_at, &cap_at,
                                           last_id->start, last_id->length,
                                           val_ty, last_id_idx + 1, sc_end);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                rc = c_low_record_atomic_var(ctx, last_id->start,
                                             last_id->length);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
              }
              last_id = NULL;
              saw_eq = 0;
              saw_ptr_star = 0;
              saw_fn_paren = 0;
            } else if (dpd == 0 && dk->kind == CDD_TOKEN_ASSIGN) {
              saw_eq = 1;
            } else if (!saw_eq && dpd == 0 && dk->kind == CDD_TOKEN_STAR) {
              saw_ptr_star = 1;
            } else if (!saw_eq && dpd == 0) {
              int dk_id = 0;
              rc = c_low_is_ident_tok(dk, &dk_id);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (dk_id) {
                last_id = dk;
                last_id_idx = k;
              }
            }
            rc = c_low_next_nz(tree->base_tokens->tokens, k + 1,
                               tree->base_tokens->size, &k);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          }
        }
      }
    }
  }

  /* 2. Record inner non-atomic local declarations & enum constants that shadow
        outer atomic names, and lower `<stdatomic.h>` `atomic_*_explicit`,
        `atomic_exchange*`, and `atomic_compare_exchange_*` call sites */
  brace_d = 0;
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    int t_is_id = 0;
    int t_sw_at = 0;
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_LBRACE) {
      int is_en = 0;
      int own_agg = 0;
      int is_agg;
      size_t rbi = tree->base_tokens->size;
      rc = c_low_lbrace_is_agg(tree->base_tokens->tokens, i, 1, &is_en,
                               &own_agg);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      is_agg = (brace_d > 0 && blk_agg[(brace_d - 1) & 63]) || own_agg;
      rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, i,
                                      tree->base_tokens->size, &rbi);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      blk_lb[brace_d & 63] = i;
      blk_rb[brace_d & 63] = rbi;
      blk_agg[brace_d & 63] = is_agg;
      if (is_en && num_at > 0) {
        /* Record enum constants as shadows against outer `_Atomic` names */
        size_t ek = 0;
        int at_es = 1;
        rc = c_low_next_nz(tree->base_tokens->tokens, i + 1, rbi, &ek);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        while (ek < rbi) {
          const cdd_token_t *et = &tree->base_tokens->tokens[ek];
          if (et->kind == CDD_TOKEN_LPAREN) {
            rc = c_low_find_matching_delim(tree->base_tokens->tokens, ek, rbi,
                                           &ek);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
          } else if (et->kind == CDD_TOKEN_COMMA) {
            at_es = 1;
          } else if (at_es) {
            int et_id = 0;
            rc = c_low_is_ident_tok(et, &et_id);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (et_id) {
              size_t sc_e = (brace_d > 0) ? blk_rb[(brace_d - 1) & 63]
                                          : tree->base_tokens->size;
              rc = c_low_push_scoped_var(&sh_vars, &num_sh, &cap_sh, et->start,
                                         et->length, "int", ek, sc_e);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              at_es = 0;
            }
          }
          rc = c_low_next_nz(tree->base_tokens->tokens, ek + 1, rbi, &ek);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
        }
      }
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      continue;
    }
    if (brace_d == 0 || blk_agg[(brace_d - 1) & 63])
      continue;

    /* Record shadowing local non-atomic variable declarations inside blocks */
    if (num_at > 0) {
      rc = c_low_is_ident_tok(t, &t_is_id);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (t_is_id) {
      int k_at = 0;
      size_t ak;
      for (ak = 0; ak < num_at; ak++) {
        if (strlen(at_vars[ak].name) == t->length &&
            memcmp(at_vars[ak].name, t->start, t->length) == 0) {
          k_at = 1;
          break;
        }
      }
      if (k_at) {
        size_t pk = 0;
        const cdd_token_t *pt;
        int pt_ty = 0;
        int pt_vol = 0;
        rc = c_low_prev_nz(tree->base_tokens->tokens, i, &pk);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        pt = &tree->base_tokens->tokens[pk - 1];
        rc = c_low_is_builtin_type_or_qual(pt, &pt_ty);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (pt_ty || pt->kind == CDD_TOKEN_STAR) {
          rc = c_low_tok_starts_with(pt, "volatile", &pt_vol);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (!pt_vol) {
            size_t ds = 0;
            int is_d = (pt->kind != CDD_TOKEN_STAR);
            rc = c_low_prev_nz(tree->base_tokens->tokens, pk - 1, &ds);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            if (pt->kind == CDD_TOKEN_STAR) {
              int p2_ty = 0;
              rc = c_low_is_builtin_type_or_qual(
                  &tree->base_tokens->tokens[ds - 1], &p2_ty);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
              if (p2_ty) {
                int p2_vol = 0;
                rc = c_low_tok_starts_with(&tree->base_tokens->tokens[ds - 1],
                                           "volatile", &p2_vol);
                if (rc != CDD_C_SUCCESS)
                  goto cleanup;
                if (!p2_vol)
                  is_d = 1;
              }
            }
            if (is_d) {
              rc = c_low_push_scoped_var(&sh_vars, &num_sh, &cap_sh, t->start,
                                         t->length, "int", i,
                                         blk_rb[(brace_d - 1) & 63]);
              if (rc != CDD_C_SUCCESS)
                goto cleanup;
            }
          }
        }
      }
    }

    /* Lower explicit `<stdatomic.h>` calls on lowered `volatile` variables */
    if (t->kind == CDD_TOKEN_IDENTIFIER) {
      rc = c_low_tok_starts_with(t, "atomic_", &t_sw_at);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
    if (t_sw_at && i + 3 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      static const struct {
        const char *name;
        int kind;
        const char *sym;
      } k_at_ops[] = {{"atomic_load_explicit", 1, NULL},
                      {"atomic_load", 1, NULL},
                      {"atomic_store_explicit", 2, NULL},
                      {"atomic_store", 2, NULL},
                      {"atomic_exchange", 3, NULL},
                      {"atomic_exchange_explicit", 3, NULL},
                      {"atomic_fetch_add_explicit", 4, "+="},
                      {"atomic_fetch_sub_explicit", 4, "-="},
                      {"atomic_fetch_or_explicit", 4, "|="},
                      {"atomic_fetch_and_explicit", 4, "&="},
                      {"atomic_fetch_xor_explicit", 4, "^="},
                      {"atomic_compare_exchange_weak", 5, NULL},
                      {"atomic_compare_exchange_weak_explicit", 5, NULL},
                      {"atomic_compare_exchange_strong", 5, NULL},
                      {"atomic_compare_exchange_strong_explicit", 5, NULL}};
      int op_kind = 0;
      const char *op_sym = NULL;
      size_t oi;
      for (oi = 0; oi < sizeof(k_at_ops) / sizeof(k_at_ops[0]); oi++) {
        int eq_op = 0;
        rc = c_low_tok_eq(t, k_at_ops[oi].name, &eq_op);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (eq_op) {
          op_kind = k_at_ops[oi].kind;
          op_sym = k_at_ops[oi].sym;
          break;
        }
      }

      if (op_kind > 0) {
        size_t lp = i + 1;
        size_t rp = 0;
        size_t arg_s[3];
        size_t arg_e[3];
        size_t nargs = 0;
        rc = c_low_find_matching_delim(tree->base_tokens->tokens, lp,
                                       tree->base_tokens->size, &rp);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (rp < tree->base_tokens->size) {
          size_t cur_as = 0;
          rc = c_low_next_nz(tree->base_tokens->tokens, lp + 1, rp, &cur_as);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          while (cur_as < rp && nargs < 3) {
            size_t ae = 0;
            rc = c_low_scan_init_item_end(tree->base_tokens->tokens, cur_as, rp,
                                          0, &ae);
            if (rc != CDD_C_SUCCESS)
              goto cleanup;
            arg_s[nargs] = cur_as;
            arg_e[nargs] = ae;
            nargs++;
            cur_as = (ae < rp) ? (ae + 1) : rp;
          }
        }

        if (nargs >= 1) {
          int replaced = 0;
          rc = c_low_emit_atomic_call_repl(
              ctx, at_vars, num_at, op_kind, op_sym, i, rp,
              blk_lb[(brace_d - 1) & 63], nargs, arg_s, arg_e, &replaced);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          if (replaced) {
            i = rp;
            continue;
          }
        }
      }
    }
  }

  if (num_at == 0)
    goto cleanup;

  /* 3. Rewrite direct atomic loads, stores, increments, and compound
        assignments inside executable blocks only (never inside struct/union/
        enum definitions!) */
  brace_d = 0;
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    int is_at = 0;
    int t_id = 0;
    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_LBRACE) {
      int is_agg = (brace_d > 0 && blk_agg[(brace_d - 1) & 63]);
      if (!is_agg) {
        rc =
            c_low_lbrace_is_agg(tree->base_tokens->tokens, i, 1, NULL, &is_agg);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
      }
      blk_agg[brace_d & 63] = is_agg;
      brace_d++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d > 0)
        brace_d--;
      continue;
    }
    if (brace_d == 0 || blk_agg[(brace_d - 1) & 63])
      continue;

    /* Pre-inc/dec: `++avar` or `--avar` */
    if (i + 2 < tree->base_tokens->size &&
        ((t->kind == CDD_TOKEN_PLUS &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_PLUS) ||
         (t->kind == CDD_TOKEN_MINUS &&
          tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_MINUS)) &&
        tree->base_tokens->tokens[i + 1].offset == t->offset + 1) {
      int vt_id = 0;
      cdd_token_t *vt = &tree->base_tokens->tokens[i + 2];
      rc = c_low_is_ident_tok(vt, &vt_id);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      if (vt_id) {
        rc = c_low_lookup_scoped_atomic(at_vars, num_at, sh_vars, num_sh,
                                        vt->start, vt->length, i + 2, &is_at);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (is_at) {
          char repl[256];
          int is_add = (t->kind == CDD_TOKEN_PLUS);
          CDD_SNPRINTF(repl, sizeof(repl), "(atomic_fetch_%s(&(%.*s), 1) %c 1)",
                       is_add ? "add" : "sub", (int)vt->length,
                       (const char *)vt->start, is_add ? '+' : '-');
          rc = c_low_replace_span(tree, i, i + 2, repl);
          if (rc != CDD_C_SUCCESS)
            goto cleanup;
          i += 2;
          continue;
        }
      }
    }

    rc = c_low_is_ident_tok(t, &t_id);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (!t_id)
      continue;
    rc = c_low_lookup_scoped_atomic(at_vars, num_at, sh_vars, num_sh, t->start,
                                    t->length, i, &is_at);
    if (rc != CDD_C_SUCCESS)
      goto cleanup;
    if (!is_at)
      continue;

    /* Skip declaration site (preceded by non-wiped type specifier or `*`) or
       `&avar` / `.avar` / `->avar` */
    {
      size_t pk = 0;
      cdd_token_t *pt;
      rc = c_low_prev_nz(tree->base_tokens->tokens, i, &pk);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      pt = &tree->base_tokens->tokens[pk - 1];
      if (pt->kind == CDD_TOKEN_DOT || pt->kind == CDD_TOKEN_ARROW ||
          (pt->length == 1 && pt->start[0] == '&') ||
          pt->kind == CDD_TOKEN_IDENTIFIER) {
        continue;
      }
      if (pt->kind == CDD_TOKEN_STAR) {
        size_t pk2 = 0;
        rc = c_low_prev_nz(tree->base_tokens->tokens, pk - 1, &pk2);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        if (tree->base_tokens->tokens[pk2 - 1].kind == CDD_TOKEN_IDENTIFIER) {
          continue;
        }
      }
    }

    /* Post-inc/dec: `avar++` / `avar--` */
    if (i + 2 < tree->base_tokens->size &&
        ((tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_PLUS &&
          tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_PLUS) ||
         (tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_MINUS &&
          tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_MINUS)) &&
        tree->base_tokens->tokens[i + 2].offset ==
            tree->base_tokens->tokens[i + 1].offset + 1) {
      char repl[256];
      int is_add = (tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_PLUS);
      CDD_SNPRINTF(repl, sizeof(repl), "atomic_fetch_%s(&(%.*s), 1)",
                   is_add ? "add" : "sub", (int)t->length,
                   (const char *)t->start);
      rc = c_low_replace_span(tree, i, i + 2, repl);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      i += 2;
      continue;
    }

    /* Compound assignment: `avar += expr`, `-=`, `|=`, `&=`, `^=` */
    if (i + 2 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_ASSIGN &&
        tree->base_tokens->tokens[i + 2].offset ==
            tree->base_tokens->tokens[i + 1].offset + 1) {
      cdd_token_t *ot = &tree->base_tokens->tokens[i + 1];
      const char *fop = NULL;
      if (ot->kind == CDD_TOKEN_PLUS)
        fop = "add";
      else if (ot->kind == CDD_TOKEN_MINUS)
        fop = "sub";
      else if (ot->start[0] == '|')
        fop = "or";
      else if (ot->start[0] == '&')
        fop = "and";
      else if (ot->start[0] == '^')
        fop = "xor";
      if (fop) {
        size_t re = i + 3;
        int pd = 0;
        char rhs_s[256];
        char repl[384];
        while (re < tree->base_tokens->size) {
          enum cdd_token_kind_t rk = tree->base_tokens->tokens[re].kind;
          if (rk == CDD_TOKEN_LPAREN || rk == CDD_TOKEN_LBRACKET)
            pd++;
          else if (rk == CDD_TOKEN_RPAREN || rk == CDD_TOKEN_RBRACKET) {
            if (pd == 0)
              break;
            pd--;
          } else if (pd == 0 &&
                     (rk == CDD_TOKEN_SEMICOLON || rk == CDD_TOKEN_COMMA ||
                      rk == CDD_TOKEN_RBRACE)) {
            break;
          }
          re++;
        }
        rc = c_low_slice_text(tree->base_tokens->tokens, i + 3, re, rhs_s,
                              sizeof(rhs_s));
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        CDD_SNPRINTF(repl, sizeof(repl), "atomic_fetch_%s(&(%.*s), (%s))", fop,
                     (int)t->length, (const char *)t->start, rhs_s);
        rc = c_low_replace_span(tree, i, re - 1, repl);
        if (rc != CDD_C_SUCCESS)
          goto cleanup;
        i = re - 1;
        continue;
      }
    }

    /* Direct store: `avar = expr` (not `==`) */
    if (i + 1 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_ASSIGN) {
      size_t re = i + 2;
      int pd = 0;
      char rhs_s[256];
      char repl[384];
      while (re < tree->base_tokens->size) {
        enum cdd_token_kind_t rk = tree->base_tokens->tokens[re].kind;
        if (rk == CDD_TOKEN_LPAREN || rk == CDD_TOKEN_LBRACKET)
          pd++;
        else if (rk == CDD_TOKEN_RPAREN || rk == CDD_TOKEN_RBRACKET) {
          if (pd == 0)
            break;
          pd--;
        } else if (pd == 0 &&
                   (rk == CDD_TOKEN_SEMICOLON || rk == CDD_TOKEN_COMMA ||
                    rk == CDD_TOKEN_RBRACE)) {
          break;
        }
        re++;
      }
      rc = c_low_slice_text(tree->base_tokens->tokens, i + 2, re, rhs_s,
                            sizeof(rhs_s));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      CDD_SNPRINTF(repl, sizeof(repl), "atomic_store(&(%.*s), (%s))",
                   (int)t->length, (const char *)t->start, rhs_s);
      rc = c_low_replace_span(tree, i, re - 1, repl);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      i = re - 1;
      continue;
    }

    /* Direct rvalue load: `avar` */
    {
      char lrepl[192];
      const char *pl = NULL;
      CDD_SNPRINTF(lrepl, sizeof(lrepl), "atomic_load(&(%.*s))", (int)t->length,
                   (const char *)t->start);
      rc = cdd_pool_string_safe(tree, lrepl, &pl);
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
      rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pl,
                                   strlen(pl));
      if (rc != CDD_C_SUCCESS)
        goto cleanup;
    }
  }

cleanup:
  C_CDD_FREE(at_vars);
  C_CDD_FREE(sh_vars);
  C_CDD_FREE(ctx->atomic_vars);
  ctx->atomic_vars = NULL;
  ctx->num_atomic_vars = 0;
  ctx->cap_atomic_vars = 0;
  return rc;
}
