/**
 * @file msvc_port_static_array_param.c
 * @brief C99 `[static N]` / `[restrict]` / `(param)[]` array parameter
 * lowering, `_Atomic` memory API pointer wrapping, `assert` side-effect
 * hoisting, and stack `struct` zero-initialization.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/msvc_port_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `msvc_port_static_array_param.c`. */
#define C_LOW_FILE_SALT 0x32000
#endif

/**
 * @brief Checks if `toks[idx]` (`restrict` or `__restrict`) is passed as a bare
 * identifier argument inside a function-like macro invocation
 * `IDENT(restrict)`.
 *
 * @param[in] toks Base token array.
 * @param[in] total Total tokens in `toks`.
 * @param[in] idx Token index of `restrict` or `__restrict`.
 * @param[out] out_is_arg Set to 1 if bare macro identifier argument.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_is_macro_ident_arg(const cdd_token_t *toks,
                                                        size_t total,
                                                        size_t idx,
                                                        int *out_is_arg) {
  static const char *const k_non_mac[] = {"sizeof", "_Alignof", "alignof"};
  size_t scan;
  int pd = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_arg = 0;
  if (idx < 2 || idx + 1 >= total)
    return CDD_C_SUCCESS;
  if (!(toks[idx - 1].kind == CDD_TOKEN_LPAREN ||
        toks[idx - 1].kind == CDD_TOKEN_COMMA))
    return CDD_C_SUCCESS;
  if (!(toks[idx + 1].kind == CDD_TOKEN_RPAREN ||
        toks[idx + 1].kind == CDD_TOKEN_COMMA))
    return CDD_C_SUCCESS;

  scan = idx - 1;
  while (1) {
    enum cdd_token_kind_t sk = toks[scan].kind;
    if (sk == CDD_TOKEN_LPAREN) {
      if (pd == 0) {
        if (scan > 0 && toks[scan - 1].kind == CDD_TOKEN_IDENTIFIER) {
          int is_op_kw = 0;
          rc = msvc_tok_in_words(&toks[scan - 1], k_non_mac,
                                 sizeof(k_non_mac) / sizeof(k_non_mac[0]),
                                 &is_op_kw);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_op_kw)
            *out_is_arg = 1;
        }
        return CDD_C_SUCCESS;
      }
      pd--;
    } else if (sk == CDD_TOKEN_RPAREN) {
      pd++;
    } else if (pd == 0 && (sk == CDD_TOKEN_SEMICOLON ||
                           sk == CDD_TOKEN_LBRACE || sk == CDD_TOKEN_RBRACE)) {
      return CDD_C_SUCCESS;
    }
    if (scan == 0)
      break;
    scan--;
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_is_macro_ident_arg`. */
#define msvc_is_macro_ident_arg(toks, total, idx, out_is_arg)                  \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_is_macro_ident_arg((toks), (total), (idx), (out_is_arg)))
#endif

/*
 * @brief Protects `restrict` inside token-pasting macro calls `IDENT(restrict)`
 * (and repairs `IDENT(__restrict)` / `IDENT()` from earlier lowering passes)
 * while lowering qualifier `restrict` -> `__restrict` (MSVC) or `""` (ISO C89).
 */
NO_DISCARD cdd_c_error_t msvc_port_handle_restrict(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  int is_msvc_t = 0;
  int is_c89_t = 0;
  char paste_mac[48];
  size_t i;
  cdd_c_error_t rc;

  if (!tree->base_tokens)
    return CDD_C_SUCCESS;

  paste_mac[0] = '\0';
  if (config) {
    if (config->target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
        config->target_profile == CDD_TARGET_PROFILE_MSVC_MODERN ||
        config->msvc_ver > 0) {
      is_msvc_t = 1;
    } else if (config->target_profile == CDD_TARGET_PROFILE_WATCOM ||
               config->target_profile == CDD_TARGET_PROFILE_ISO_C89 ||
               config->target_c89) {
      is_c89_t = 1;
    }
  }

  /* Detect `#define <MAC>(x) ... ## ...` paired with `*_restrict` so if an
     earlier C89 pass stripped `restrict` inside `<MAC>(restrict)` -> `<MAC>()`,
     it is cleanly restored. */
  {
    int has_restrict_sym = 0;
    for (i = 0; i < tree->base_tokens->size; i++) {
      const cdd_token_t *pt = &tree->base_tokens->tokens[i];
      if (pt->kind == CDD_TOKEN_PREPROC_DEFINE && pt->length < 256) {
        char db[260];
        memcpy(db, pt->start, pt->length);
        db[pt->length] = '\0';
        if (strstr(db, "_restrict") != NULL) {
          has_restrict_sym = 1;
        }
        if (strstr(db, "##") != NULL) {
          size_t k = 1;
          size_t ns;
          while (db[k] == ' ' || db[k] == '\t')
            k++;
          k += 6;
          while (db[k] == ' ' || db[k] == '\t')
            k++;
          ns = k;
          while (isalnum((unsigned char)db[k]) || db[k] == '_')
            k++;
          if (db[k] == '(' && (k - ns) < sizeof(paste_mac)) {
            memcpy(paste_mac, db + ns, k - ns);
            paste_mac[k - ns] = '\0';
          }
        }
      }
    }
    if (!has_restrict_sym)
      paste_mac[0] = '\0';
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->kind != CDD_TOKEN_IDENTIFIER)
      continue;
    if (t->length == 8 && memcmp(t->start, "restrict", 8) == 0) {
      int is_arg = 0;
      rc = msvc_is_macro_ident_arg(tree->base_tokens->tokens,
                                   tree->base_tokens->size, i, &is_arg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_arg) {
        if (is_msvc_t) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "__restrict", 10);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (is_c89_t) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    } else if (t->length == 10 && memcmp(t->start, "__restrict", 10) == 0) {
      int is_arg = 0;
      rc = msvc_is_macro_ident_arg(tree->base_tokens->tokens,
                                   tree->base_tokens->size, i, &is_arg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_arg) {
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "restrict",
                                     8);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (is_c89_t) {
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "", 0);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    } else if (t->length == 12 && memcmp(t->start, "__restrict__", 12) == 0) {
      int is_arg = 0;
      rc = msvc_is_macro_ident_arg(tree->base_tokens->tokens,
                                   tree->base_tokens->size, i, &is_arg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (!is_arg) {
        if (is_msvc_t) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "__restrict", 10);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (is_c89_t) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "", 0);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
    } else if (paste_mac[0] != '\0' && t->length == strlen(paste_mac) &&
               memcmp(t->start, paste_mac, t->length) == 0 &&
               i + 2 < tree->base_tokens->size &&
               tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN &&
               tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_RPAREN) {
      rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i + 2],
                                   CDD_TOKEN_RPAREN, "restrict)", 9);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if call argument `toks[as..ae)` evaluates to an
 * `_Atomic`-qualified pointer (`_Atomic(T) *`, `_Atomic T *`, `atomic_* *`)
 * that is not already explicitly cast to `(void *)` or `(const void *)`.
 *
 * @param[in] toks Base token array.
 * @param[in] sem_env Semantic scope environment.
 * @param[in] as Inclusive start token index of argument.
 * @param[in] ae Exclusive end token index of argument.
 * @param[out] out_is_at_ptr Set to 1 if argument needs an untyped void-pointer
 * cast.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_is_atomic_ptr_arg(const cdd_token_t *toks, cdd_cst_scope_env_t *sem_env,
                       size_t as, size_t ae, int *out_is_at_ptr) {
  cdd_cst_scope_t *cur_sc = sem_env->global_scope;
  char ety[160];
  int is_tn = 0;
  const char *last_star;
  const char *at_pos;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_at_ptr = 0;

  rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[as], &cur_sc);
  if (rc != CDD_C_SUCCESS)
    return rc;
  ety[0] = '\0';
  rc = cdd_cst_eval_tokens_type(sem_env, cur_sc, &toks[as], ae - as,
                                CDD_CST_TYPE_MODE_RVALUE, ety, sizeof(ety),
                                &is_tn);
  if (rc != CDD_C_SUCCESS)
    return rc;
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

  /* Fallback TU token scan when outer aggregate comes from an unexpanded header
   */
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
 * in explicit `(void *)` / `(const void *)` casts (`C4090` fix).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_wrap_atomic_mem_api_args(
    cdd_cst_tree_t *tree, cdd_cst_scope_env_t *sem_env) {
  static const struct {
    const char *name;
    int arg0_mode;
    int arg1_mode;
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
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (i = 0; i + 3 < tree->base_tokens->size; i++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    size_t total = tree->base_tokens->size;
    const cdd_token_t *t = &toks[i];
    size_t api_idx = sizeof(k_mem_apis) / sizeof(k_mem_apis[0]);
    size_t mi;
    if (t->kind != CDD_TOKEN_IDENTIFIER ||
        toks[i + 1].kind != CDD_TOKEN_LPAREN ||
        (i > 0 && (toks[i - 1].kind == CDD_TOKEN_DOT ||
                   toks[i - 1].kind == CDD_TOKEN_ARROW))) {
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
      size_t rp = i + 2;
      int pd = 1;
      size_t arg_s[2];
      size_t arg_e[2];
      size_t nargs = 0;
      size_t cur_s = i + 2;
      size_t ai;
      while (rp < total) {
        enum cdd_token_kind_t rk = toks[rp].kind;
        if (rk == CDD_TOKEN_LPAREN || rk == CDD_TOKEN_LBRACKET) {
          pd++;
        } else if (rk == CDD_TOKEN_RPAREN || rk == CDD_TOKEN_RBRACKET) {
          pd--;
          if (pd == 0) {
            if (rp > cur_s && nargs < 2) {
              arg_s[nargs] = cur_s;
              arg_e[nargs] = rp;
              nargs++;
            }
            break;
          }
        } else if (pd == 1 && rk == CDD_TOKEN_COMMA) {
          if (nargs < 2) {
            arg_s[nargs] = cur_s;
            arg_e[nargs] = rp;
            nargs++;
          }
          cur_s = rp + 1;
        }
        rp++;
      }
      if (pd == 0 &&
          !(rp + 1 < total && toks[rp + 1].kind == CDD_TOKEN_LBRACE)) {
        for (ai = 0; ai < nargs; ai++) {
          int mode = (ai == 0) ? k_mem_apis[api_idx].arg0_mode
                               : k_mem_apis[api_idx].arg1_mode;
          if (mode != 0) {
            int need_c = 0;
            rc = msvc_is_atomic_ptr_arg(toks, sem_env, arg_s[ai], arg_e[ai],
                                        &need_c);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (need_c) {
              char abuf[192];
              char cbuf[240];
              rc = c_low_slice_text(toks, arg_s[ai], arg_e[ai], abuf,
                                    sizeof(abuf));
              if (rc != CDD_C_SUCCESS)
                return rc;
              CDD_SNPRINTF(cbuf, sizeof(cbuf), "%s(%s)",
                           (mode == 2) ? "(const void *)" : "(void *)", abuf);
              rc =
                  msvc_replace_token_span(tree, arg_s[ai], arg_e[ai] - 1, cbuf);
              if (rc != CDD_C_SUCCESS)
                return rc;
              toks = tree->base_tokens->tokens;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Looks up the inner array bound `[BoundExpr]` of a 2D array
 * (`Elem id[Outer][BoundExpr]`) or pointer-to-array (`Elem (*id)[Bound]`)
 * expression `toks[es..ee)`.
 *
 * `*out_state`:
 *  - `0`: not a 2D array or pointer-to-array
 *  - `1`: fixed inner bound copied to `out_bound`
 *  - `-1`: incomplete pointer-to-array `Elem (*id)[]`
 *
 * @param[in] toks Base token array.
 * @param[in] es Inclusive start index of expression.
 * @param[in] ee Exclusive end index of expression.
 * @param[out] out_bound Destination buffer for inner bound text.
 * @param[in] bound_cap Capacity of `out_bound`.
 * @param[out] out_state Resolved state (`0`, `1`, or `-1`).
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_lookup_expr_array_ptr_bound(
    const cdd_token_t *toks, size_t es, size_t ee, char *out_bound,
    size_t bound_cap, int *out_state) {
  const cdd_token_t *id_t = NULL;
  size_t k;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  out_bound[0] = '\0';
  *out_state = 0;
  rc = msvc_unwrap_outer_parens(toks, &es, &ee);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (ee == es + 1) {
    id_t = &toks[es];
  } else if (ee >= es + 3 && (toks[ee - 2].kind == CDD_TOKEN_ARROW ||
                              toks[ee - 2].kind == CDD_TOKEN_DOT)) {
    id_t = &toks[ee - 1];
  }
  if (id_t == NULL)
    return CDD_C_SUCCESS;

  for (k = 1; k + 2 < es; k++) {
    if (toks[k].kind != CDD_TOKEN_IDENTIFIER ||
        toks[k].length != id_t->length ||
        memcmp(toks[k].start, id_t->start, id_t->length) != 0) {
      continue;
    }
    /* Case 1: `Elem (*id)[Bound]` or `Elem (*id)[]` */
    if (toks[k - 1].kind == CDD_TOKEN_STAR &&
        toks[k - 2].kind == CDD_TOKEN_LPAREN &&
        toks[k + 1].kind == CDD_TOKEN_RPAREN &&
        toks[k + 2].kind == CDD_TOKEN_LBRACKET) {
      size_t rb = k + 3;
      int bpd = 1;
      while (bpd > 0) {
        if (toks[rb].kind == CDD_TOKEN_LBRACKET)
          bpd++;
        else if (toks[rb].kind == CDD_TOKEN_RBRACKET)
          bpd--;
        if (bpd > 0)
          rb++;
      }
      if (rb == k + 3) {
        *out_state = -1;
      } else {
        rc = c_low_slice_text(toks, k + 3, rb, out_bound, bound_cap);
        if (rc != CDD_C_SUCCESS)
          return rc;
        *out_state = 1;
      }
    } else if (toks[k + 1].kind == CDD_TOKEN_LBRACKET) {
      /* Case 2: 2D array `Elem id[Outer][Bound]` */
      size_t rb1 = k + 2;
      int bpd = 1;
      while (bpd > 0) {
        if (toks[rb1].kind == CDD_TOKEN_LBRACKET)
          bpd++;
        else if (toks[rb1].kind == CDD_TOKEN_RBRACKET)
          bpd--;
        if (bpd > 0)
          rb1++;
      }
      if (toks[rb1 + 1].kind == CDD_TOKEN_LBRACKET) {
        size_t rb2 = rb1 + 2;
        bpd = 1;
        while (bpd > 0) {
          if (toks[rb2].kind == CDD_TOKEN_LBRACKET)
            bpd++;
          else if (toks[rb2].kind == CDD_TOKEN_RBRACKET)
            bpd--;
          if (bpd > 0)
            rb2++;
        }
        rc = c_low_slice_text(toks, rb1 + 2, rb2, out_bound, bound_cap);
        if (rc != CDD_C_SUCCESS)
          return rc;
        *out_state = 1;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Normalizes `ElemType (*param)[]` incomplete-array-pointer function
 * parameters (`valkey/src/networking.c:2612` `initReplyIOV` `char
 * (*prefixes)[]` assigned to `char (*)[24]`, MSVC `C4048`) to `ElemType
 * (*param)[BoundExpr]`, and inserts explicit target-bound pointer casts when
 * polymorphic or assigned from external incomplete-array-pointer symbols.
 *
 * @param[in,out] tree Owning CST tree.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_normalize_incomplete_array_ptr_params(cdd_cst_tree_t *tree) {
  struct msvc_pp_bd_t pp;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(&pp, 0, sizeof(pp));

  /* Pass 1: Normalize `Elem (*param)[]` on function definitions & prototypes */
  for (i = 1; i + 6 < tree->base_tokens->size; i++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    size_t total = tree->base_tokens->size;
    rc = msvc_pp_brace_step(&pp, &toks[i - 1]);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pp.bd == 0 && toks[i].kind == CDD_TOKEN_IDENTIFIER &&
        toks[i + 1].kind == CDD_TOKEN_LPAREN) {
      const cdd_token_t *fn_t = &toks[i];
      size_t rp = i + 2;
      int pd = 1;
      size_t ps = i + 2;
      size_t p_idx = 0;
      while (rp < total) {
        if (toks[rp].kind == CDD_TOKEN_LPAREN)
          pd++;
        else if (toks[rp].kind == CDD_TOKEN_RPAREN)
          pd--;
        if ((pd == 1 && toks[rp].kind == CDD_TOKEN_COMMA) || pd == 0) {
          /* Match `<ElemTokens> ( * <param_id> ) [ ]` at `[ps..rp)` */
          if (rp >= ps + 7 && toks[rp - 1].kind == CDD_TOKEN_RBRACKET &&
              toks[rp - 2].kind == CDD_TOKEN_LBRACKET &&
              toks[rp - 3].kind == CDD_TOKEN_RPAREN &&
              toks[rp - 4].kind == CDD_TOKEN_IDENTIFIER &&
              toks[rp - 5].kind == CDD_TOKEN_STAR &&
              toks[rp - 6].kind == CDD_TOKEN_LPAREN) {
            const cdd_token_t *p_id = &toks[rp - 4];
            char param_elem[96];
            char first_bnd[96];
            int has_bnd = 0;
            int is_poly = 0;
            size_t ck;

            rc = c_low_slice_text(toks, ps, rp - 6, param_elem,
                                  sizeof(param_elem));
            if (rc != CDD_C_SUCCESS)
              return rc;
            first_bnd[0] = '\0';

            /* 1a. Inspect call sites `fn_t(..., arg_{p_idx}, ...)` in TU */
            {
              struct msvc_pp_bd_t cpp;
              memset(&cpp, 0, sizeof(cpp));
              for (ck = 0; ck + 2 < total; ck++) {
                rc = msvc_pp_brace_step(&cpp, &toks[ck]);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (cpp.bd > 0 && toks[ck].kind == CDD_TOKEN_IDENTIFIER &&
                    toks[ck].length == fn_t->length &&
                    memcmp(toks[ck].start, fn_t->start, fn_t->length) == 0 &&
                    toks[ck + 1].kind == CDD_TOKEN_LPAREN) {
                  size_t ak = ck + 2;
                  size_t as = ck + 2;
                  size_t ca = 0;
                  int apd = 1;
                  while (ak < total && apd > 0) {
                    if (toks[ak].kind == CDD_TOKEN_LPAREN ||
                        toks[ak].kind == CDD_TOKEN_LBRACKET)
                      apd++;
                    else if (toks[ak].kind == CDD_TOKEN_RPAREN ||
                             toks[ak].kind == CDD_TOKEN_RBRACKET)
                      apd--;
                    if ((apd == 1 && toks[ak].kind == CDD_TOKEN_COMMA) ||
                        apd == 0) {
                      if (ca == p_idx && ak > as) {
                        char cb[96];
                        int cst = 0;
                        rc = msvc_lookup_expr_array_ptr_bound(toks, as, ak, cb,
                                                              sizeof(cb), &cst);
                        if (rc != CDD_C_SUCCESS)
                          return rc;
                        if (cst == 1) {
                          if (!has_bnd) {
                            CDD_SNPRINTF(first_bnd, sizeof(first_bnd), "%s",
                                         cb);
                            has_bnd = 1;
                          } else if (strcmp(first_bnd, cb) != 0) {
                            is_poly = 1;
                          }
                        }
                        break;
                      }
                      ca++;
                      as = ak + 1;
                    }
                    ak++;
                  }
                }
              }
            }

            /* 1b. Inspect body of `fn_t` definition (whether `i` is prototype
                   or definition!) for `<lhs_with_bound> = <p_id>` */
            {
              struct msvc_pp_bd_t dpp;
              memset(&dpp, 0, sizeof(dpp));
              for (ck = 0; ck + 3 < total; ck++) {
                int pbd = dpp.bd;
                rc = msvc_pp_brace_step(&dpp, &toks[ck]);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (pbd == 0 && toks[ck].kind == CDD_TOKEN_IDENTIFIER &&
                    toks[ck].length == fn_t->length &&
                    memcmp(toks[ck].start, fn_t->start, fn_t->length) == 0 &&
                    toks[ck + 1].kind == CDD_TOKEN_LPAREN) {
                  size_t drp = ck + 2;
                  int dpd = 1;
                  while (drp < total && dpd > 0) {
                    if (toks[drp].kind == CDD_TOKEN_LPAREN)
                      dpd++;
                    else if (toks[drp].kind == CDD_TOKEN_RPAREN)
                      dpd--;
                    drp++;
                  }
                  if (drp < total && toks[drp].kind == CDD_TOKEN_LBRACE) {
                    struct msvc_pp_bd_t bpp;
                    size_t bk = drp + 1;
                    memset(&bpp, 0, sizeof(bpp));
                    bpp.bd = 1;
                    while (bk + 1 < total && bpp.bd > 0) {
                      rc = msvc_pp_brace_step(&bpp, &toks[bk]);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      if (bpp.bd > 0 && toks[bk].kind == CDD_TOKEN_ASSIGN &&
                          toks[bk + 1].kind == CDD_TOKEN_IDENTIFIER &&
                          toks[bk + 1].length == p_id->length &&
                          memcmp(toks[bk + 1].start, p_id->start,
                                 p_id->length) == 0) {
                        /* Either `(*var)[Bound] = p_id` or `lhs = p_id` */
                        if (toks[bk - 1].kind == CDD_TOKEN_RBRACKET) {
                          size_t lb = bk - 1;
                          int lbd = 1;
                          while (lbd > 0) {
                            lb--;
                            if (toks[lb].kind == CDD_TOKEN_RBRACKET)
                              lbd++;
                            else if (toks[lb].kind == CDD_TOKEN_LBRACKET)
                              lbd--;
                          }
                          if (lb + 1 < bk - 1) {
                            char cb[96];
                            rc = c_low_slice_text(toks, lb + 1, bk - 1, cb,
                                                  sizeof(cb));
                            if (rc != CDD_C_SUCCESS)
                              return rc;
                            if (!has_bnd) {
                              CDD_SNPRINTF(first_bnd, sizeof(first_bnd), "%s",
                                           cb);
                              has_bnd = 1;
                            } else if (strcmp(first_bnd, cb) != 0) {
                              is_poly = 1;
                            }
                          }
                        } else {
                          size_t ls = bk;
                          char cb[96];
                          int cst = 0;
                          while (toks[ls - 1].kind != CDD_TOKEN_SEMICOLON &&
                                 toks[ls - 1].kind != CDD_TOKEN_LBRACE &&
                                 toks[ls - 1].kind != CDD_TOKEN_RBRACE) {
                            ls--;
                          }
                          rc = msvc_lookup_expr_array_ptr_bound(
                              toks, ls, bk, cb, sizeof(cb), &cst);
                          if (rc != CDD_C_SUCCESS)
                            return rc;
                          if (cst == 1) {
                            if (!has_bnd) {
                              CDD_SNPRINTF(first_bnd, sizeof(first_bnd), "%s",
                                           cb);
                              has_bnd = 1;
                            } else if (strcmp(first_bnd, cb) != 0) {
                              is_poly = 1;
                            }
                          }
                        }
                      }
                      bk++;
                    }
                  }
                }
              }
            }

            if (has_bnd) {
              rc = c_low_append_tok(tree, &tree->base_tokens->tokens[rp - 2],
                                    first_bnd);
              if (rc != CDD_C_SUCCESS)
                return rc;
              toks = tree->base_tokens->tokens;

              /* If polymorphic, cast mismatched call-site args to
                 `(<param_elem> (*)[<first_bnd>])(void *)(<arg>)` */
              if (is_poly) {
                struct msvc_pp_bd_t cpp;
                memset(&cpp, 0, sizeof(cpp));
                for (ck = 0; ck + 2 < total; ck++) {
                  rc = msvc_pp_brace_step(&cpp, &toks[ck]);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (cpp.bd > 0 && toks[ck].kind == CDD_TOKEN_IDENTIFIER &&
                      toks[ck].length == fn_t->length &&
                      memcmp(toks[ck].start, fn_t->start, fn_t->length) == 0 &&
                      toks[ck + 1].kind == CDD_TOKEN_LPAREN) {
                    size_t ak = ck + 2;
                    size_t as = ck + 2;
                    size_t ca = 0;
                    int apd = 1;
                    while (ak < total) {
                      if (toks[ak].kind == CDD_TOKEN_LPAREN ||
                          toks[ak].kind == CDD_TOKEN_LBRACKET)
                        apd++;
                      else if (toks[ak].kind == CDD_TOKEN_RPAREN ||
                               toks[ak].kind == CDD_TOKEN_RBRACKET)
                        apd--;
                      if ((apd == 1 && toks[ak].kind == CDD_TOKEN_COMMA) ||
                          apd == 0) {
                        if (ca == p_idx && ak > as &&
                            toks[as].kind != CDD_TOKEN_LPAREN) {
                          char cb[96];
                          int cst = 0;
                          rc = msvc_lookup_expr_array_ptr_bound(
                              toks, as, ak, cb, sizeof(cb), &cst);
                          if (rc != CDD_C_SUCCESS)
                            return rc;
                          if (cst == 1 && strcmp(cb, first_bnd) != 0) {
                            char as_s[128];
                            char pc_s[384];
                            rc = c_low_slice_text(toks, as, ak, as_s,
                                                  sizeof(as_s));
                            if (rc != CDD_C_SUCCESS)
                              return rc;
                            CDD_SNPRINTF(pc_s, sizeof(pc_s),
                                         "(%s (*)[%s])(void *)(%s)", param_elem,
                                         first_bnd, as_s);
                            rc =
                                msvc_replace_token_span(tree, as, ak - 1, pc_s);
                            if (rc != CDD_C_SUCCESS)
                              return rc;
                            toks = tree->base_tokens->tokens;
                          }
                        }
                        if (apd == 0)
                          break;
                        ca++;
                        as = ak + 1;
                      }
                      ak++;
                    }
                  }
                }
              }
            }
          }
          p_idx++;
          ps = rp + 1;
        }
        if (pd == 0)
          break;
        rp++;
      }
    }
  }

  /* Pass 2: Cast any remaining `Elem (*lhs)[TargetBound] = rhs` where `rhs`
     has a different bound or incomplete `(*)[]` bound (`cst == -1`) */
  for (i = 6; i + 2 < tree->base_tokens->size; i++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    size_t total = tree->base_tokens->size;
    if (toks[i].kind == CDD_TOKEN_ASSIGN &&
        toks[i - 1].kind == CDD_TOKEN_RBRACKET &&
        toks[i + 1].kind == CDD_TOKEN_IDENTIFIER) {
      size_t lb = i - 1;
      int lbd = 1;
      while (lbd > 0) {
        lb--;
        if (toks[lb].kind == CDD_TOKEN_RBRACKET)
          lbd++;
        else if (toks[lb].kind == CDD_TOKEN_LBRACKET)
          lbd--;
      }
      if (lb >= 4 && lb + 1 < i - 1 && toks[lb - 1].kind == CDD_TOKEN_RPAREN &&
          toks[lb - 3].kind == CDD_TOKEN_STAR &&
          toks[lb - 4].kind == CDD_TOKEN_LPAREN) {
        size_t re = i + 2;
        char re_bd[96];
        int rst = 0;
        while (re < total && toks[re].kind != CDD_TOKEN_SEMICOLON &&
               toks[re].kind != CDD_TOKEN_COMMA) {
          re++;
        }
        rc = msvc_lookup_expr_array_ptr_bound(toks, i + 1, re, re_bd,
                                              sizeof(re_bd), &rst);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rst == -1 || rst == 1) {
          char tgt_bd[96];
          rc = c_low_slice_text(toks, lb + 1, i - 1, tgt_bd, sizeof(tgt_bd));
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (rst == -1 || strcmp(re_bd, tgt_bd) != 0) {
            size_t ts = lb - 4;
            char tgt_el[96];
            char rhs_s[128];
            char cast_s[384];
            while (toks[ts - 1].kind != CDD_TOKEN_SEMICOLON &&
                   toks[ts - 1].kind != CDD_TOKEN_LBRACE &&
                   toks[ts - 1].kind != CDD_TOKEN_RBRACE) {
              ts--;
            }
            rc = c_low_slice_text(toks, ts, lb - 4, tgt_el, sizeof(tgt_el));
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_slice_text(toks, i + 1, re, rhs_s, sizeof(rhs_s));
            if (rc != CDD_C_SUCCESS)
              return rc;
            CDD_SNPRINTF(cast_s, sizeof(cast_s), "(%s (*)[%s])(void *)(%s)",
                         tgt_el, tgt_bd, rhs_s);
            rc = msvc_replace_token_span(tree, i + 1, re - 1, cast_s);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` is a constant-false scalar token (`0`, `false`,
 * `FALSE`, `NULL`).
 *
 * @param[in] tok Token to inspect.
 * @param[out] out_zero Set to 1 if constant-false literal/identifier.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_false_atom_tok(const cdd_token_t *tok,
                                                       int *out_zero) {
  static const char *const k_false_ids[] = {"false", "FALSE", "NULL"};
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (tok->length == 1 && tok->start[0] == '0') {
    *out_zero = 1;
    return CDD_C_SUCCESS;
  }
  return msvc_tok_in_words(tok, k_false_ids, 3, out_zero);
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_is_false_atom_tok`. */
#define msvc_is_false_atom_tok(tok, out_zero)                                  \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_is_false_atom_tok((tok), (out_zero)))
#endif

/**
 * @brief Checks if `assert(<cond>)` argument `toks[cs..ce)` is a compile-time
 * constant-false unreachable assertion (`0`, `false`, `!1`, `!"msg"`, `0 &&
 * "msg"`, `false && ...`).
 *
 * @param[in] toks Base token array.
 * @param[in] cs Inclusive start index of condition.
 * @param[in] ce Exclusive end index of condition.
 * @param[out] out_is_false Set to 1 if constant-false condition.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_is_const_false_assert_cond(
    const cdd_token_t *toks, size_t cs, size_t ce, int *out_is_false) {
  size_t k;
  int pd = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_false = 0;
  rc = msvc_unwrap_outer_parens(toks, &cs, &ce);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (ce == cs + 1) {
    return msvc_is_false_atom_tok(&toks[cs], out_is_false);
  }
  if (toks[cs].length == 1 && toks[cs].start[0] == '!') {
    size_t ns = cs + 1;
    size_t ne = ce;
    rc = msvc_unwrap_outer_parens(toks, &ns, &ne);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ne == ns + 1 &&
        (toks[ns].kind == CDD_TOKEN_STRING ||
         (toks[ns].length == 1 && toks[ns].start[0] == '1') ||
         (toks[ns].length == 4 && (memcmp(toks[ns].start, "true", 4) == 0 ||
                                   memcmp(toks[ns].start, "TRUE", 4) == 0)))) {
      *out_is_false = 1;
    }
    return CDD_C_SUCCESS;
  }
  /* Check top-level `&&` (`0 && "msg"` or `"msg" && 0`) */
  for (k = cs; k + 1 < ce; k++) {
    if (toks[k].kind == CDD_TOKEN_LPAREN)
      pd++;
    else if (toks[k].kind == CDD_TOKEN_RPAREN)
      pd--;
    else if (pd == 0 && toks[k].length == 1 && toks[k].start[0] == '&' &&
             toks[k + 1].length == 1 && toks[k + 1].start[0] == '&' &&
             toks[k].offset + 1 == toks[k + 1].offset) {
      size_t ls = cs;
      size_t le = k;
      size_t rs = k + 2;
      size_t re = ce;
      int lz = 0;
      int rz = 0;
      rc = msvc_unwrap_outer_parens(toks, &ls, &le);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (le == ls + 1) {
        rc = msvc_is_false_atom_tok(&toks[ls], &lz);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (!lz) {
        rc = msvc_unwrap_outer_parens(toks, &rs, &re);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (re == rs + 1) {
          rc = msvc_is_false_atom_tok(&toks[rs], &rz);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      if (lz || rz) {
        *out_is_false = 1;
        return CDD_C_SUCCESS;
      }
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_is_const_false_assert_cond`. */
#define msvc_is_const_false_assert_cond(toks, cs, ce, out_is_false)            \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      msvc_is_const_false_assert_cond((toks), (cs), (ce), (out_is_false)))
#endif

/**
 * @brief Appends `#if defined(_MSC_VER)\n__assume(0);\n...` after terminal
 * `assert(0)` / `assert(false)` / `assert(0 && "...")` statements in branches
 * of non-`void` functions (`redis` `hnsw.c:918`, `tests/modules/list.c:151`,
 * eliminating `/DNDEBUG` `C4715`).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] fn_ranges Indexed top-level function definitions.
 * @param[in] num_fns Number of indexed functions.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_append_unreachable_after_assert_zero(
    cdd_cst_tree_t *tree, const struct msvc_fn_range_t *fn_ranges,
    size_t num_fns) {
  static const char *const k_assert_fns[] = {"assert", "serverAssert",
                                             "redisAssert", "valkeyAssert"};
  static const char *const k_term_next[] = {"case", "default", "else"};
  size_t fi;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  for (fi = 0; fi < num_fns; fi++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    const struct msvc_fn_range_t *fn = &fn_ranges[fi];
    size_t lp = fn->start_tok;
    int has_void = 0;
    int has_star = 0;
    size_t k;
    while (toks[lp].kind != CDD_TOKEN_LPAREN) {
      if (toks[lp].length == 4 && memcmp(toks[lp].start, "void", 4) == 0)
        has_void = 1;
      else if (toks[lp].kind == CDD_TOKEN_STAR)
        has_star = 1;
      lp++;
    }
    if (has_void && !has_star)
      continue;

    for (k = fn->body_lb_tok + 1; k + 3 < fn->end_tok; k++) {
      int is_afn = 0;
      toks = tree->base_tokens->tokens;
      if (toks[k].kind != CDD_TOKEN_IDENTIFIER ||
          toks[k + 1].kind != CDD_TOKEN_LPAREN) {
        continue;
      }
      rc = msvc_tok_in_words(&toks[k], k_assert_fns, 4, &is_afn);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_afn) {
        size_t rp = k + 2;
        int pd = 1;
        while (rp < fn->end_tok && pd > 0) {
          if (toks[rp].kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (toks[rp].kind == CDD_TOKEN_RPAREN)
            pd--;
          if (pd > 0)
            rp++;
        }
        if (pd == 0 && rp > k + 2 && toks[rp + 1].kind == CDD_TOKEN_SEMICOLON) {
          int is_cf = 0;
          rc = msvc_is_const_false_assert_cond(toks, k + 2, rp, &is_cf);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_cf) {
            size_t semi_i = rp + 1;
            size_t nk = semi_i + 1;
            int is_term = (toks[nk].kind == CDD_TOKEN_RBRACE);
            if (!is_term) {
              rc = msvc_tok_in_words(&toks[nk], k_term_next, 3, &is_term);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (!is_term && toks[nk].length == 5 &&
                memcmp(toks[nk].start, "break", 5) == 0) {
              is_term = 1;
            }
            if (is_term) {
              int need_braces = (toks[k - 1].kind == CDD_TOKEN_KEYWORD_ELSE ||
                                 toks[k - 1].kind == CDD_TOKEN_RPAREN);
              size_t acap = (semi_i - k + 1) * 32 + 256;
              void *raw_a = NULL;
              char *as_s = NULL;
              void *raw_r = NULL;
              char *repl = NULL;
              rc = gnu_malloc(acap, &raw_a);
              if (rc != CDD_C_SUCCESS)
                return rc;
              as_s = (char *)raw_a;
              rc = c_low_slice_text(toks, k, semi_i + 1, as_s, acap);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(as_s);
                return rc;
              }
              rc = gnu_malloc(acap + 192, &raw_r);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(as_s);
                return rc;
              }
              repl = (char *)raw_r;
              CDD_SNPRINTF(repl, acap + 192,
                           "%s%s\n#if defined(_MSC_VER)\n__assume(0);\n"
                           "#elif defined(__GNUC__) || defined(__clang__)\n"
                           "__builtin_unreachable();\n#endif%s",
                           need_braces ? "{ " : "", as_s,
                           need_braces ? "\n}" : "\n");
              C_CDD_FREE(as_s);
              rc = msvc_replace_token_span(tree, k, semi_i, repl);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(repl);
                return rc;
              }
              tree->base_tokens->tokens[k].kind = CDD_TOKEN_SEMICOLON;
              C_CDD_FREE(repl);
              k = semi_i;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Hoists side-effecting expressions inside `assert(<expr>);` under
 * `--with-auto-win-msvc` into `{ int __awm_assert_ok = (<expr>) ? 1 : 0; if
 * (!__awm_assert_ok) { assert(__awm_assert_ok); } }` without `(void)` discards,
 * preventing `/DNDEBUG` Release builds from erasing required side effects or
 * leaving out-parameters uninitialized (`C4700`).
 */
NO_DISCARD cdd_c_error_t msvc_hoist_assert_side_effects(cdd_cst_tree_t *tree) {
  static const char *const k_pure_ops[] = {"sizeof",
                                           "_Alignof",
                                           "alignof",
                                           "_Countof",
                                           "countof",
                                           "offsetof",
                                           "__builtin_constant_p",
                                           "__builtin_types_compatible_p"};
  struct msvc_pp_bd_t pp;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(&pp, 0, sizeof(pp));
  for (i = 0; i + 4 < tree->base_tokens->size; i++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    size_t total = tree->base_tokens->size;
    rc = msvc_pp_brace_step(&pp, &toks[i]);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pp.bd > 0 && i > 0 && toks[i].kind == CDD_TOKEN_IDENTIFIER &&
        toks[i].length == 6 && memcmp(toks[i].start, "assert", 6) == 0 &&
        toks[i + 1].kind == CDD_TOKEN_LPAREN) {
      enum cdd_token_kind_t pk = toks[i - 1].kind;
      int is_stmt_ctx =
          (pk == CDD_TOKEN_SEMICOLON || pk == CDD_TOKEN_LBRACE ||
           pk == CDD_TOKEN_RBRACE || pk == CDD_TOKEN_COLON ||
           pk == CDD_TOKEN_RPAREN || pk == CDD_TOKEN_KEYWORD_ELSE);
      if (is_stmt_ctx) {
        size_t rp = i + 2;
        int pd = 1;
        while (rp < total && pd > 0) {
          if (toks[rp].kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (toks[rp].kind == CDD_TOKEN_RPAREN)
            pd--;
          if (pd > 0)
            rp++;
        }
        if (pd == 0 && rp > i + 2 && rp + 1 < total &&
            toks[rp + 1].kind == CDD_TOKEN_SEMICOLON) {
          int is_cf = 0;
          rc = msvc_is_const_false_assert_cond(toks, i + 2, rp, &is_cf);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!is_cf) {
            int has_se = 0;
            size_t sk;
            for (sk = i + 2; sk < rp && !has_se; sk++) {
              if (toks[sk].kind == CDD_TOKEN_ASSIGN) {
                int is_rel_eq =
                    ((int)(sk > i + 2) &&
                     ((int)(toks[sk - 1].kind == CDD_TOKEN_LT) |
                      (int)(toks[sk - 1].kind == CDD_TOKEN_GT)) &
                         (int)(toks[sk - 1].offset + 1 == toks[sk].offset) &
                         (int)(!(
                             (int)(sk > i + 3) &&
                             ((int)(toks[sk - 2].kind == toks[sk - 1].kind) &
                              (int)(toks[sk - 2].offset + 1 ==
                                    toks[sk - 1].offset)))));
                if (!is_rel_eq)
                  has_se = 1;
              } else if (sk + 1 < rp &&
                         ((toks[sk].kind == CDD_TOKEN_PLUS &&
                           toks[sk + 1].kind == CDD_TOKEN_PLUS) ||
                          (toks[sk].kind == CDD_TOKEN_MINUS &&
                           toks[sk + 1].kind == CDD_TOKEN_MINUS)) &&
                         toks[sk].offset + 1 == toks[sk + 1].offset) {
                has_se = 1;
              } else if (sk > i + 2 && toks[sk].kind == CDD_TOKEN_LPAREN &&
                         toks[sk - 1].kind == CDD_TOKEN_IDENTIFIER) {
                int is_pure = 0;
                rc = msvc_tok_in_words(
                    &toks[sk - 1], k_pure_ops,
                    sizeof(k_pure_ops) / sizeof(k_pure_ops[0]), &is_pure);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (!is_pure && toks[sk + 1].kind != CDD_TOKEN_RPAREN) {
                  size_t ci;
                  int has_upper = 0;
                  int has_lower = 0;
                  for (ci = 0; ci < toks[sk - 1].length; ci++) {
                    unsigned int uch = (unsigned int)toks[sk - 1].start[ci];
                    if (uch - (unsigned int)'A' <= 25u)
                      has_upper = 1;
                    else if (uch - (unsigned int)'a' <= 25u)
                      has_lower = 1;
                  }
                  if (has_upper && !has_lower) {
                    size_t ak_p = sk + 1;
                    int apd = 1;
                    int has_amp = 0;
                    while (apd > 0) {
                      if (toks[ak_p].kind == CDD_TOKEN_LPAREN)
                        apd++;
                      else if (toks[ak_p].kind == CDD_TOKEN_RPAREN)
                        apd--;
                      else if (toks[ak_p].length == 1 &&
                               toks[ak_p].start[0] == '&')
                        has_amp = 1;
                      ak_p++;
                    }
                    if (!has_amp)
                      is_pure = 1;
                  }
                }
                if (!is_pure)
                  has_se = 1;
              }
            }
            if (has_se) {
              size_t ecap = (rp - i) * 32 + 128;
              void *raw_e = NULL;
              char *expr_s = NULL;
              void *raw_r = NULL;
              char *repl = NULL;
              rc = gnu_malloc(ecap, &raw_e);
              if (rc != CDD_C_SUCCESS)
                return rc;
              expr_s = (char *)raw_e;
              rc = c_low_slice_text(toks, i + 2, rp, expr_s, ecap);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(expr_s);
                return rc;
              }
              rc = gnu_malloc(ecap + 128, &raw_r);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(expr_s);
                return rc;
              }
              repl = (char *)raw_r;
              CDD_SNPRINTF(repl, ecap + 128,
                           "{ int __awm_assert_ok = (%s) ? 1 : 0; "
                           "if (!__awm_assert_ok) { assert(__awm_assert_ok); "
                           "}",
                           expr_s);
              C_CDD_FREE(expr_s);
              rc = msvc_replace_token_span(tree, i, rp, repl);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(repl);
                return rc;
              }
              C_CDD_FREE(repl);
              tree->base_tokens->tokens[i].kind = CDD_TOKEN_LBRACE;
              tree->base_tokens->tokens[rp + 1].kind = CDD_TOKEN_RBRACE;
              tree->base_tokens->tokens[rp + 1].start = (const uint8_t *)" }";
              tree->base_tokens->tokens[rp + 1].length = 2;
              i = rp + 1;
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Zero-initializes (`= {0}`) uninitialized stack `struct`/`union`
 * variables whose member (or aggregate value) is read before `&var` is passed
 * to an initializer or `var` / `var.field` is assigned (`quicklistEntry entry;
 * int sz = entry.sz; quicklistInit...(&entry);` in `redis/src/quicklist.c`,
 * eliminating `C4700` and `/RTCu` traps).
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_zero_init_read_before_init_structs(
    cdd_cst_tree_t *tree, cdd_cst_scope_env_t *sem_env) {
  static const char *const k_skip_head[] = {
      "static",   "extern",  "typedef",  "enum",      "char",
      "short",    "long",    "float",    "double",    "signed",
      "unsigned", "void",    "_Bool",    "bool",      "size_t",
      "ssize_t",  "SSIZE_T", "intptr_t", "uintptr_t", "ptrdiff_t"};
  struct msvc_pp_bd_t pp;
  int pd = 0;
  int agg_bd = -1;
  int saw_cxx_scope = 0;
  size_t st_s = 0;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(&pp, 0, sizeof(pp));
  for (i = 0; i < tree->base_tokens->size; i++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    size_t total = tree->base_tokens->size;
    const cdd_token_t *t = &toks[i];
    int prev_bd = pp.bd;
    rc = msvc_pp_brace_step(&pp, t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (t->kind == CDD_TOKEN_LBRACE) {
      if (agg_bd < 0 && i >= 1) {
        const cdd_token_t *p1 = &toks[i - 1];
        const cdd_token_t *p2 = (i >= 2) ? &toks[i - 2] : NULL;
        int is_agg =
            (p1->kind == CDD_TOKEN_KEYWORD_STRUCT ||
             (p1->length == 5 && memcmp(p1->start, "union", 5) == 0) ||
             (p2 != NULL && p1->kind == CDD_TOKEN_IDENTIFIER &&
              (p2->kind == CDD_TOKEN_KEYWORD_STRUCT ||
               (p2->length == 5 && memcmp(p2->start, "union", 5) == 0))));
        if (is_agg)
          agg_bd = prev_bd;
      }
      st_s = i + 1;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (agg_bd >= 0 && pp.bd <= agg_bd)
        agg_bd = -1;
      st_s = i + 1;
      continue;
    }
    if (t->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
        t->kind <= CDD_TOKEN_PREPROC_PRAGMA) {
      if (pd == 0)
        st_s = i + 1;
      continue;
    }
    if (t->kind == CDD_TOKEN_LPAREN || t->kind == CDD_TOKEN_LBRACKET) {
      pd++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RPAREN || t->kind == CDD_TOKEN_RBRACKET) {
      if (pd > 0)
        pd--;
      continue;
    }
    if (t->kind == CDD_TOKEN_COLON && i + 1 < total &&
        toks[i + 1].kind == CDD_TOKEN_COLON) {
      saw_cxx_scope = 1;
    }
    if (t->kind != CDD_TOKEN_SEMICOLON || pd != 0)
      continue;

    if (pp.bd > 0 && agg_bd < 0 && i >= st_s + 2) {
      size_t hs = st_s;
      int is_ctrl = 0;
      int is_skip = 0;
      int explicit_su = 0;
      int known_su_td = 0;
      size_t decl_s = 0;

      if (toks[hs].length == 5 && memcmp(toks[hs].start, "const", 5) == 0) {
        hs++;
      }
      if (hs + 1 < i && toks[hs].kind != CDD_TOKEN_KEYWORD_INT) {
        rc = msvc_is_non_decl_stmt_kw(&toks[hs], &is_ctrl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_ctrl) {
          rc = msvc_tok_in_words(&toks[hs], k_skip_head,
                                 sizeof(k_skip_head) / sizeof(k_skip_head[0]),
                                 &is_skip);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!is_ctrl && !is_skip) {
          if (toks[hs].kind == CDD_TOKEN_KEYWORD_STRUCT ||
              (toks[hs].length == 5 &&
               memcmp(toks[hs].start, "union", 5) == 0)) {
            explicit_su = 1;
            decl_s = hs + 2;
          } else if (toks[hs].kind == CDD_TOKEN_IDENTIFIER &&
                     toks[hs].length < 64) {
            char tnm[64];
            const cdd_cst_symbol_t *sym;
            decl_s = hs + 1;
            memcpy(tnm, toks[hs].start, toks[hs].length);
            tnm[toks[hs].length] = '\0';
            for (sym = sem_env->global_scope->symbols; sym != NULL;
                 sym = sym->next) {
              if (sym->kind == CDD_CST_SYMBOL_TYPEDEF &&
                  strcmp(sym->name, tnm) == 0 &&
                  strchr(sym->type_str, '*') == NULL &&
                  strchr(sym->type_str, '[') == NULL &&
                  (strstr(sym->type_str, "struct") != NULL ||
                   strstr(sym->type_str, "union") != NULL)) {
                known_su_td = 1;
                break;
              }
            }
            if (saw_cxx_scope && !known_su_td)
              decl_s = 0;
          }
        }
      }

      if (decl_s > 0 && decl_s < i) {
        size_t dk = decl_s;
        while (dk < i) {
          if (toks[dk].kind == CDD_TOKEN_IDENTIFIER &&
              (toks[dk + 1].kind == CDD_TOKEN_SEMICOLON ||
               toks[dk + 1].kind == CDD_TOKEN_COMMA)) {
            const cdd_token_t *vt = &toks[dk];
            struct msvc_pp_bd_t bpp;
            size_t uk;
            int need_zero = 0;
            memset(&bpp, 0, sizeof(bpp));
            bpp.bd = 1;
            for (uk = i + 1; uk < total; uk++) {
              rc = msvc_pp_brace_step(&bpp, &toks[uk]);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (bpp.bd == 0)
                break;
              if (toks[uk].kind != CDD_TOKEN_IDENTIFIER ||
                  toks[uk].length != vt->length ||
                  memcmp(toks[uk].start, vt->start, vt->length) != 0) {
                continue;
              }
              if (toks[uk - 1].kind == CDD_TOKEN_DOT ||
                  toks[uk - 1].kind == CDD_TOKEN_ARROW) {
                continue;
              }
              /* Skip `sizeof(var)` and `sizeof var` */
              if ((toks[uk - 1].length == 6 &&
                   memcmp(toks[uk - 1].start, "sizeof", 6) == 0) ||
                  (toks[uk - 1].kind == CDD_TOKEN_LPAREN &&
                   toks[uk - 2].length == 6 &&
                   memcmp(toks[uk - 2].start, "sizeof", 6) == 0)) {
                continue;
              }
              /* Address-taken `&var` / `&(var)` initializes `var` */
              {
                size_t oi = uk;
                while (toks[oi - 1].kind == CDD_TOKEN_LPAREN)
                  oi--;
                if (toks[oi - 1].length == 1 && toks[oi - 1].start[0] == '&')
                  break;
              }
              /* Whole-struct assignment `var = ...` initializes `var` */
              if (uk + 1 < total && toks[uk + 1].kind == CDD_TOKEN_ASSIGN) {
                break;
              }
              /* Member access `var.<fld>` */
              if (uk + 2 < total && toks[uk + 1].kind == CDD_TOKEN_DOT) {
                size_t mk = uk + 3;
                while (mk < total) {
                  if (toks[mk].kind == CDD_TOKEN_DOT) {
                    mk += 2;
                  } else if (toks[mk].kind == CDD_TOKEN_LBRACKET) {
                    int mbd = 1;
                    mk++;
                    while (mk < total && mbd > 0) {
                      if (toks[mk].kind == CDD_TOKEN_LBRACKET)
                        mbd++;
                      else if (toks[mk].kind == CDD_TOKEN_RBRACKET)
                        mbd--;
                      mk++;
                    }
                  } else {
                    break;
                  }
                }
                /* Simple field write `var.fld = rhs` or C++ method call
                   `var.method(...)` vs compound `+=` / read */
                if (mk < total && (toks[mk].kind == CDD_TOKEN_ASSIGN ||
                                   toks[mk].kind == CDD_TOKEN_LPAREN)) {
                  break;
                }
                need_zero = 1;
                break;
              }
              /* Whole-value read `return var;` / `fn(var)` on known struct */
              if (explicit_su || known_su_td) {
                need_zero = 1;
                break;
              }
            }
            if (need_zero) {
              rc = c_low_prepend_tok(tree, &tree->base_tokens->tokens[dk + 1],
                                     " = {0}");
              if (rc != CDD_C_SUCCESS)
                return rc;
              toks = tree->base_tokens->tokens;
            }
            dk++;
          } else {
            int dpd = 0;
            while (dk < i) {
              if (toks[dk].kind == CDD_TOKEN_LPAREN ||
                  toks[dk].kind == CDD_TOKEN_LBRACKET) {
                dpd++;
              } else if (toks[dk].kind == CDD_TOKEN_RPAREN ||
                         toks[dk].kind == CDD_TOKEN_RBRACKET) {
                if (dpd > 0)
                  dpd--;
              } else if (dpd == 0 && toks[dk].kind == CDD_TOKEN_COMMA) {
                break;
              }
              dk++;
            }
          }
          if (dk < i)
            dk++;
        }
      }
    }
    st_s = i + 1;
  }
  return CDD_C_SUCCESS;
}

/** @brief Known C/POSIX scalar type keywords eligible for `= 0` zero-init. */
static const char *const k_msvc_scalar_decl_kws[] = {
    "char",     "short",    "int",       "long",     "signed",    "unsigned",
    "float",    "double",   "_Bool",     "bool",     "wchar_t",   "wint_t",
    "size_t",   "ssize_t",  "ptrdiff_t", "intptr_t", "uintptr_t", "int8_t",
    "uint8_t",  "int16_t",  "uint16_t",  "int32_t",  "uint32_t",  "int64_t",
    "uint64_t", "intmax_t", "uintmax_t", "off_t",    "pid_t",     "mode_t",
    "time_t",   "clock_t"};

/**
 * @brief Checks whether every `CDD_CST_SYMBOL_TYPEDEF` entry for `td_name` in
 * `global_scope` resolves transitively to a genuine scalar, pointer, or `enum`
 * (rejecting aggregates, arrays, `void`, cycles, and unknown external types).
 *
 * @param[in] global_scope Global semantic scope owning typedef symbols.
 * @param[in] td_name Candidate typedef identifier.
 * @param[in] depth Current typedef chain recursion depth.
 * @param[out] out_is_scalar Set to 1 if strictly scalar across all branches.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t msvc_is_strict_scalar_typedef(
    const cdd_cst_scope_t *global_scope, const char *td_name, int depth,
    int *out_is_scalar) {
  const cdd_cst_symbol_t *sym;
  int found_any = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_scalar = 0;
  if (depth > 4)
    return CDD_C_SUCCESS;
  for (sym = global_scope->symbols; sym != NULL; sym = sym->next) {
    const char *ts;
    size_t wlen = 0;
    cdd_token_t wt;
    int in_kw = 0;
    int sub_ok = 0;
    if (sym->kind != CDD_CST_SYMBOL_TYPEDEF ||
        strcmp(sym->name, td_name) != 0) {
      continue;
    }
    found_any = 1;
    ts = sym->type_str;
    if (strchr(ts, '[') != NULL)
      return CDD_C_SUCCESS;
    if (strchr(ts, '*') != NULL)
      continue;
    while (strncmp(ts, "const ", 6) == 0 || strncmp(ts, "volatile ", 9) == 0) {
      ts += (ts[0] == 'c') ? 6 : 9;
    }
    if (strncmp(ts, "enum ", 5) == 0)
      continue;
    while (ts[wlen] != '\0' && ts[wlen] != ' ')
      wlen++;
    memset(&wt, 0, sizeof(wt));
    wt.start = (const uint8_t *)ts;
    wt.length = wlen;
    rc = msvc_tok_in_words(&wt, k_msvc_scalar_decl_kws,
                           sizeof(k_msvc_scalar_decl_kws) /
                               sizeof(k_msvc_scalar_decl_kws[0]),
                           &in_kw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (in_kw)
      continue;
    if (ts[wlen] != '\0')
      return CDD_C_SUCCESS;
    rc = msvc_is_strict_scalar_typedef(global_scope, ts, depth + 1, &sub_ok);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (!sub_ok)
      return CDD_C_SUCCESS;
  }
  *out_is_scalar = found_any;
  return CDD_C_SUCCESS;
}

/**
 * @brief Zero-initializes (`= 0`) uninitialized block-local pointer and scalar
 * variables (`void *ret;` in `memcached/cache.c`) that are conditionally
 * assigned inside nested control-flow blocks without a preceding unconditional
 * assignment and later read after that block closes, eliminating MSVC `/W4`
 * `C4701` / `C4703`.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] sem_env Semantic scope environment.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_zero_init_cond_assigned_ptrs(
    cdd_cst_tree_t *tree, const cdd_cst_scope_env_t *sem_env) {
  static const char *const k_skip_st[] = {"static", "extern", "typedef"};
  struct msvc_pp_bd_t pp;
  int pd = 0;
  size_t st_s = 0;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  memset(&pp, 0, sizeof(pp));
  for (i = 0; i < tree->base_tokens->size; i++) {
    const cdd_token_t *toks = tree->base_tokens->tokens;
    size_t total = tree->base_tokens->size;
    const cdd_token_t *t = &toks[i];
    rc = msvc_pp_brace_step(&pp, t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (t->kind == CDD_TOKEN_LBRACE || t->kind == CDD_TOKEN_RBRACE ||
        (t->kind >= CDD_TOKEN_PREPROC_INCLUDE &&
         t->kind <= CDD_TOKEN_PREPROC_PRAGMA)) {
      pd = 0;
      st_s = i + 1;
      continue;
    }
    if (C_LOW_TOK_NEST_DELTA(t->kind) > 0) {
      pd++;
      continue;
    }
    if (C_LOW_TOK_NEST_DELTA(t->kind) < 0) {
      pd -= (pd > 0);
      continue;
    }
    if (t->kind != CDD_TOKEN_SEMICOLON || pd != 0)
      continue;

    if (pp.bd > 0) {
      size_t hs = st_s;
      int is_bad = 0;
      rc = c_low_next_nz(toks, st_s, i, &hs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (hs + 2 <= i && toks[hs].kind <= CDD_TOKEN_IDENTIFIER) {
        rc = msvc_is_non_decl_stmt_kw(&toks[hs], &is_bad);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_bad) {
          rc = msvc_tok_in_words(&toks[hs], k_skip_st, 3, &is_bad);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!is_bad) {
          cdd_cst_scope_t *cur_sc = sem_env->global_scope;
          rc = msvc_find_scope_for_token(sem_env->global_scope, &toks[hs],
                                         &cur_sc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (cur_sc == sem_env->global_scope) {
            is_bad = 1;
          } else if (toks[hs].kind == CDD_TOKEN_IDENTIFIER &&
                     toks[hs].length < 64) {
            cdd_cst_symbol_t *vsym = NULL;
            char tnm[64];
            memcpy(tnm, toks[hs].start, toks[hs].length);
            tnm[toks[hs].length] = '\0';
            rc = msvc_lookup_exact_sym(cur_sc, tnm, CDD_CST_SYMBOL_VARIABLE,
                                       &vsym);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (vsym != NULL)
              is_bad = 1;
          }
        }
        if (!is_bad) {
          size_t ths = hs;
          int is_scalar_head = 0;
          size_t dk;
          int in_rhs = 0;
          int dpd = 0;
          while (ths + 1 < i &&
                 ((toks[ths].length == 5 &&
                   memcmp(toks[ths].start, "const", 5) == 0) ||
                  (toks[ths].length == 8 &&
                   memcmp(toks[ths].start, "volatile", 8) == 0))) {
            ths++;
          }
          if (ths + 1 < i) {
            rc = msvc_tok_in_words(&toks[ths], k_msvc_scalar_decl_kws,
                                   sizeof(k_msvc_scalar_decl_kws) /
                                       sizeof(k_msvc_scalar_decl_kws[0]),
                                   &is_scalar_head);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!is_scalar_head && toks[ths].kind == CDD_TOKEN_IDENTIFIER &&
                toks[ths].length < 64) {
              char tnm2[64];
              memcpy(tnm2, toks[ths].start, toks[ths].length);
              tnm2[toks[ths].length] = '\0';
              rc = msvc_is_strict_scalar_typedef(sem_env->global_scope, tnm2, 0,
                                                 &is_scalar_head);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
          for (dk = hs + 1; dk < i; dk++) {
            if (C_LOW_TOK_NEST_DELTA(toks[dk].kind) > 0) {
              dpd++;
              continue;
            }
            if (C_LOW_TOK_NEST_DELTA(toks[dk].kind) < 0) {
              dpd -= (dpd > 0);
              continue;
            }
            if (dpd == 0 && toks[dk].kind == CDD_TOKEN_ASSIGN) {
              in_rhs = 1;
              continue;
            }
            if (dpd == 0 && toks[dk].kind == CDD_TOKEN_COMMA) {
              in_rhs = 0;
              continue;
            }
            if (!in_rhs && dpd == 0 &&
                (toks[dk - 1].kind == CDD_TOKEN_STAR ||
                 (is_scalar_head && toks[dk - 1].kind != CDD_TOKEN_RPAREN)) &&
                toks[dk].kind == CDD_TOKEN_IDENTIFIER && toks[dk].length < 64 &&
                (toks[dk + 1].kind == CDD_TOKEN_SEMICOLON ||
                 toks[dk + 1].kind == CDD_TOKEN_COMMA) &&
                toks[dk + 1].length == 1) {
              const cdd_token_t *vt = &toks[dk];
              struct msvc_pp_bd_t bpp;
              int saw_cond_wr = 0;
              int closed_cond_wr = 0;
              int in_do_bd2 = 0;
              int need_z = 0;
              size_t uk;
              memset(&bpp, 0, sizeof(bpp));
              bpp.bd = 1;
              for (uk = i + 1; uk < total; uk++) {
                if (bpp.bd == 1 && bpp.sp == 0 &&
                    toks[uk].kind == CDD_TOKEN_LBRACE) {
                  in_do_bd2 = (toks[uk - 1].length == 2 &&
                               memcmp(toks[uk - 1].start, "do", 2) == 0);
                }
                rc = msvc_pp_brace_step(&bpp, &toks[uk]);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (bpp.bd == 0)
                  break;
                if (bpp.bd != 2 || bpp.sp > 0) {
                  in_do_bd2 = 0;
                } else if (in_do_bd2 && toks[uk].kind != CDD_TOKEN_LBRACE) {
                  int is_ctrl_u = 0;
                  rc = msvc_is_non_decl_stmt_kw(&toks[uk], &is_ctrl_u);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (is_ctrl_u)
                    in_do_bd2 = 0;
                }
                if (toks[uk].kind == CDD_TOKEN_RBRACE && saw_cond_wr) {
                  closed_cond_wr = 1;
                  continue;
                }
                if (toks[uk].kind == CDD_TOKEN_IDENTIFIER &&
                    toks[uk].length == vt->length &&
                    memcmp(toks[uk].start, vt->start, vt->length) == 0 &&
                    toks[uk - 1].kind != CDD_TOKEN_DOT &&
                    toks[uk - 1].kind != CDD_TOKEN_ARROW) {
                  int is_wr = ((toks[uk - 1].length == 1 &&
                                toks[uk - 1].start[0] == '&' &&
                                toks[uk - 2].kind == CDD_TOKEN_LPAREN &&
                                uk + 1 < total &&
                                (toks[uk + 1].kind == CDD_TOKEN_RPAREN ||
                                 toks[uk + 1].kind == CDD_TOKEN_COMMA)) ||
                               (uk + 1 < total &&
                                toks[uk + 1].kind == CDD_TOKEN_ASSIGN));
                  if (is_wr) {
                    if (bpp.bd == 1 || in_do_bd2)
                      break;
                    saw_cond_wr = 1;
                  } else if (closed_cond_wr) {
                    need_z = 1;
                    break;
                  }
                }
              }
              if (need_z) {
                rc = c_low_prepend_tok(tree, &tree->base_tokens->tokens[dk + 1],
                                       " = 0");
                if (rc != CDD_C_SUCCESS)
                  return rc;
                toks = tree->base_tokens->tokens;
              }
            }
          }
        }
      }
    }
    st_s = i + 1;
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Lowers self-initializers, stack `struct` zero-init, `_Atomic` memory
 * args, `(param)[]`, and terminal `assert(0)` `__assume(0)`.
 */
NO_DISCARD cdd_c_error_t msvc_ext_apply_array_and_struct_hygiene(
    cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  int sb_d = 0;
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *st = &tree->base_tokens->tokens[i];
    if (st->kind == CDD_TOKEN_LBRACE) {
      sb_d++;
    } else if (st->kind == CDD_TOKEN_RBRACE && sb_d > 0) {
      sb_d--;
    } else if (sb_d > 0 && i + 3 < tree->base_tokens->size &&
               st->kind == CDD_TOKEN_IDENTIFIER && st->length > 0 &&
               tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_ASSIGN &&
               tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_IDENTIFIER &&
               tree->base_tokens->tokens[i + 2].length == st->length &&
               memcmp(tree->base_tokens->tokens[i + 2].start, st->start,
                      st->length) == 0 &&
               (tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_SEMICOLON ||
                tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_COMMA)) {
      const cdd_token_t *toks = tree->base_tokens->tokens;
      size_t bk = i;
      int has_decl_spec = 0;
      int saw_agg = 0;
      int saw_star = 0;
      int saw_comma = 0;
      int paren_d = 0;
      int in_expr_stmt = 0;
      while (bk > 0) {
        bk--;
        if (toks[bk].length == 0)
          continue;
        if (toks[bk].kind == CDD_TOKEN_RPAREN) {
          paren_d++;
          continue;
        }
        if (toks[bk].kind == CDD_TOKEN_LPAREN) {
          if (paren_d > 0) {
            paren_d--;
            if (paren_d == 0 &&
                (toks[bk - 1].kind == CDD_TOKEN_KEYWORD_IF ||
                 (toks[bk - 1].length == 5 &&
                  memcmp(toks[bk - 1].start, "while", 5) == 0) ||
                 (toks[bk - 1].length == 3 &&
                  memcmp(toks[bk - 1].start, "for", 3) == 0) ||
                 (toks[bk - 1].length == 6 &&
                  memcmp(toks[bk - 1].start, "switch", 6) == 0))) {
              in_expr_stmt = 1;
              break;
            }
            continue;
          }
          if (toks[bk - 1].length == 3 &&
              memcmp(toks[bk - 1].start, "for", 3) == 0) {
            break;
          }
          in_expr_stmt = 1;
          break;
        }
        if (paren_d > 0)
          continue;
        if (((int)(toks[bk].kind == CDD_TOKEN_SEMICOLON) |
             (int)(toks[bk].kind == CDD_TOKEN_LBRACE) |
             (int)(toks[bk].kind == CDD_TOKEN_RBRACE) |
             (int)(toks[bk].kind == CDD_TOKEN_COLON)) != 0) {
          break;
        }
        if (toks[bk].kind == CDD_TOKEN_KEYWORD_ELSE ||
            toks[bk].kind == CDD_TOKEN_KEYWORD_RETURN ||
            (toks[bk].length == 2 && memcmp(toks[bk].start, "do", 2) == 0)) {
          in_expr_stmt = 1;
          break;
        }
        if (toks[bk].kind == CDD_TOKEN_COMMA) {
          saw_comma = 1;
          continue;
        }
        if (!saw_comma && (toks[bk].kind == CDD_TOKEN_DOT ||
                           toks[bk].kind == CDD_TOKEN_ARROW ||
                           toks[bk].kind == CDD_TOKEN_ASSIGN)) {
          in_expr_stmt = 1;
          break;
        }
        if (toks[bk].kind == CDD_TOKEN_STAR) {
          if (!saw_comma)
            saw_star = 1;
        } else if (toks[bk].kind == CDD_TOKEN_KEYWORD_STRUCT ||
                   (toks[bk].length == 5 &&
                    memcmp(toks[bk].start, "union", 5) == 0)) {
          saw_agg = 1;
          has_decl_spec = 1;
        } else if (toks[bk].kind == CDD_TOKEN_KEYWORD_INT) {
          has_decl_spec = 1;
        } else if (toks[bk].kind == CDD_TOKEN_IDENTIFIER) {
          size_t nx = bk + 1;
          while (nx < i && toks[nx].length == 0)
            nx++;
          if (toks[nx].kind == CDD_TOKEN_IDENTIFIER ||
              toks[nx].kind == CDD_TOKEN_STAR) {
            has_decl_spec = 1;
          }
        }
      }
      if (has_decl_spec && !in_expr_stmt) {
        int is_agg = (saw_agg && !saw_star);
        rc =
            replace_token_with_text(tree, &tree->base_tokens->tokens[i + 2],
                                    is_agg ? CDD_TOKEN_OTHER : CDD_TOKEN_NUMBER,
                                    is_agg ? "{0}" : "0", is_agg ? 3 : 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
    }
  }

  rc = msvc_zero_init_read_before_init_structs(tree, ctx->sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = msvc_zero_init_cond_assigned_ptrs(tree, ctx->sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = msvc_wrap_atomic_mem_api_args(tree, ctx->sem_env);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = msvc_normalize_incomplete_array_ptr_params(tree);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = msvc_append_unreachable_after_assert_zero(tree, ctx->fn_ranges,
                                                 ctx->num_fns);
  if (rc != CDD_C_SUCCESS)
    return rc;

  return CDD_C_SUCCESS;
}
