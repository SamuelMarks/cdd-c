/**
 * @file multicall.c
 * @brief Multicall applet CST-aware identifier prefixing (`--multicall-prefix`)
 * and `main` entry-point signature normalization (`--rename-main` /
 * `--normalize-main-signature`).
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/multicall_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `multicall.c`. */
#define C_LOW_FILE_SALT 0x44000
#endif

/**
 * @brief Rewrites identifier references matching `syms[0..num_syms)` to
 * `<prefix><ident>` across `tree->base_tokens` using CST-aware lexical scoping.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] prefix Multicall symbol prefix.
 * @param[in] syms Symbol string table.
 * @param[in] num_syms Number of entries in `syms`.
 * @param[out] out_mutated Set to 1 if any token was rewritten.
 * @return CDD_C_SUCCESS or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t multicall_rewrite_identifiers(
    cdd_cst_tree_t *tree, const char *prefix, const char *const *syms,
    size_t num_syms, int *out_mutated) {
  cdd_token_t *toks;
  size_t total;
  size_t i;
  int brace_depth = 0;
  int top_paren_depth = 0;
  int top_param_base_depth = 0;
  int top_bracket_depth = 0;
  int top_in_assign = 0;
  int *agg_stack;
  int fn_body_depth = -1;
  int ternary_q_depth = 0;
  struct mc_shadow_var_t *shadows;
  size_t nshadows = 0u;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_mutated = 0;
  toks = tree->base_tokens->tokens;
  total = tree->base_tokens->size;

  agg_stack = (int *)C_CDD_CALLOC(total + 1u, sizeof(int));
  if (!agg_stack) {
    return CDD_C_ERROR_MEMORY;
  }
  shadows = (struct mc_shadow_var_t *)C_CDD_CALLOC(
      total + 1u, sizeof(struct mc_shadow_var_t));
  if (!shadows) {
    C_CDD_FREE(agg_stack);
    return CDD_C_ERROR_MEMORY;
  }

  for (i = 0u; i < total; i++) {
    cdd_token_t *tk = &toks[i];
    if (tk->length == 0u)
      continue;

    if (tk->kind == CDD_TOKEN_PREPROC_INCLUDE)
      continue;

    if (tk->kind == CDD_TOKEN_PREPROC_DEFINE) {
      rc = multicall_rewrite_define_tok(tree, tk, prefix, syms, num_syms,
                                        out_mutated);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(shadows);
        C_CDD_FREE(agg_stack);
        return rc;
      }
      continue;
    }

    if (tk->start[0] == '#')
      continue;

    if (tk->length == 1u && tk->start[0] == '?') {
      ternary_q_depth++;
      continue;
    }
    if (tk->kind == CDD_TOKEN_COLON && ternary_q_depth > 0) {
      ternary_q_depth--;
      continue;
    }
    if (tk->kind == CDD_TOKEN_SEMICOLON) {
      ternary_q_depth = 0;
      if (brace_depth == 0) {
        top_in_assign = 0;
        top_paren_depth = 0;
        top_param_base_depth = 0;
        top_bracket_depth = 0;
      }
      continue;
    }

    if (brace_depth == 0) {
      if (tk->kind == CDD_TOKEN_ASSIGN && top_paren_depth == 0) {
        top_in_assign = 1;
        continue;
      }
      if (tk->kind == CDD_TOKEN_LBRACKET) {
        top_bracket_depth++;
        continue;
      }
      if (tk->kind == CDD_TOKEN_RBRACKET) {
        top_bracket_depth--;
        continue;
      }
      if (tk->kind == CDD_TOKEN_LPAREN) {
        if (!top_in_assign && top_param_base_depth == 0) {
          size_t pv_lp = 0u;
          rc = c_low_prev_nz(toks, i, &pv_lp);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(shadows);
            C_CDD_FREE(agg_stack);
            return rc;
          }
          if (pv_lp > 0u) {
            const cdd_token_t *ptk = &toks[pv_lp - 1u];
            if (ptk->kind == CDD_TOKEN_RPAREN) {
              top_param_base_depth = top_paren_depth + 1;
            } else if (ptk->kind == CDD_TOKEN_IDENTIFIER) {
              unsigned int ptk_kw = 0u;
              rc = multicall_tok_kw_flags(ptk, &ptk_kw);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(shadows);
                C_CDD_FREE(agg_stack);
                return rc;
              }
              if ((ptk_kw & (MC_KW_DECL_SPEC | MC_KW_ATTR | MC_KW_CTRL |
                             MC_KW_AGG | MC_KW_TYPEDEF)) == 0u) {
                size_t in_c = 0u;
                size_t rp_c = 0u;
                size_t af_c = total;
                rc = c_low_next_code_tok(toks, i + 1u, total, &in_c);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(shadows);
                  C_CDD_FREE(agg_stack);
                  return rc;
                }
                rc = c_low_find_matching_delim(toks, i, total, &rp_c);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(shadows);
                  C_CDD_FREE(agg_stack);
                  return rc;
                }
                if (rp_c < total) {
                  rc = c_low_next_code_tok(toks, rp_c + 1u, total, &af_c);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(shadows);
                    C_CDD_FREE(agg_stack);
                    return rc;
                  }
                }
                if (toks[in_c].kind != CDD_TOKEN_STAR &&
                    !(af_c < total && toks[af_c].kind == CDD_TOKEN_LPAREN)) {
                  top_param_base_depth = top_paren_depth + 1;
                }
              }
            }
          }
        }
        top_paren_depth++;
        continue;
      }
      if (tk->kind == CDD_TOKEN_RPAREN) {
        if (top_paren_depth == top_param_base_depth) {
          top_param_base_depth = 0;
        }
        top_paren_depth--;
        continue;
      }
    }

    if (tk->kind == CDD_TOKEN_LBRACE) {
      int is_agg = 0;
      int is_enum = 0;
      size_t pv_lb = 0u;
      int parent_agg;
      if (brace_depth == 0) {
        top_in_assign = 0;
        top_paren_depth = 0;
        top_param_base_depth = 0;
        top_bracket_depth = 0;
      }
      rc = c_low_prev_nz(toks, i, &pv_lb);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(shadows);
        C_CDD_FREE(agg_stack);
        return rc;
      }
      if (brace_depth == 0 && pv_lb > 0u &&
          toks[pv_lb - 1u].kind == CDD_TOKEN_STRING) {
        continue;
      }
      rc = c_low_lbrace_is_agg(toks, i, 1, &is_enum, &is_agg);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(shadows);
        C_CDD_FREE(agg_stack);
        return rc;
      }
      parent_agg = (brace_depth > 0) ? agg_stack[brace_depth - 1] : 0;
      agg_stack[brace_depth] =
          (((is_agg != 0) & (is_enum == 0)) | (parent_agg != 0));

      if (brace_depth == 0 && !is_agg) {
        if (pv_lb > 0u && toks[pv_lb - 1u].kind != CDD_TOKEN_ASSIGN) {
          fn_body_depth = 1;
          nshadows = 0u;
          if (toks[pv_lb - 1u].kind == CDD_TOKEN_RPAREN) {
            size_t rp_idx = pv_lb - 1u;
            size_t k = rp_idx;
            int pd = 1;
            while (pd > 0) {
              k--;
              if (!MC_IS_SKIP_TOK(&toks[k])) {
                if (toks[k].kind == CDD_TOKEN_RPAREN)
                  pd++;
                else if (toks[k].kind == CDD_TOKEN_LPAREN)
                  pd--;
              }
            }
            rc = multicall_record_fn_param_shadows(toks, k, rp_idx, shadows,
                                                   &nshadows);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(shadows);
              C_CDD_FREE(agg_stack);
              return rc;
            }
          }
        }
      }
      brace_depth++;
      continue;
    }

    if (tk->kind == CDD_TOKEN_RBRACE) {
      if (brace_depth > 0) {
        while (nshadows > 0u &&
               shadows[nshadows - 1u].brace_lvl >= brace_depth) {
          nshadows--;
        }
        brace_depth--;
        if (brace_depth == 0 && fn_body_depth > 0) {
          fn_body_depth = -1;
          nshadows = 0u;
        }
      }
      continue;
    }

    if (tk->kind == CDD_TOKEN_IDENTIFIER) {
      int in_struct_body = (brace_depth > 0 && agg_stack[brace_depth - 1]);
      size_t pv = 0u;
      size_t nx = 0u;
      int in_tbl = 0;

      if (((brace_depth == 0) & (top_param_base_depth > 0) &
           (top_bracket_depth == 0)) != 0) {
        rc = c_low_next_code_tok(toks, i + 1u, total, &nx);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(shadows);
          C_CDD_FREE(agg_stack);
          return rc;
        }
        if (nx < total) {
          unsigned int nx_kw = 0u;
          rc = multicall_tok_kw_flags(&toks[nx], &nx_kw);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(shadows);
            C_CDD_FREE(agg_stack);
            return rc;
          }
          if (toks[nx].kind == CDD_TOKEN_COMMA ||
              toks[nx].kind == CDD_TOKEN_RPAREN ||
              toks[nx].kind == CDD_TOKEN_LBRACKET ||
              (nx_kw & (MC_KW_ATTR | MC_KW_UNUSED)) != 0u) {
            continue;
          }
        }
      }

      if (in_struct_body) {
        rc = c_low_next_code_tok(toks, i + 1u, total, &nx);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(shadows);
          C_CDD_FREE(agg_stack);
          return rc;
        }
        if (nx < total && ((toks[nx].kind == CDD_TOKEN_SEMICOLON) |
                           (toks[nx].kind == CDD_TOKEN_COMMA) |
                           (toks[nx].kind == CDD_TOKEN_COLON) |
                           (toks[nx].kind == CDD_TOKEN_LBRACKET))) {
          continue;
        }
      }

      rc = c_low_prev_nz(toks, i, &pv);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(shadows);
        C_CDD_FREE(agg_stack);
        return rc;
      }
      if (pv > 0u) {
        enum cdd_token_kind_t pk = toks[pv - 1u].kind;
        unsigned int pv_kw = 0u;
        rc = multicall_tok_kw_flags(&toks[pv - 1u], &pv_kw);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(shadows);
          C_CDD_FREE(agg_stack);
          return rc;
        }
        if (((pk == CDD_TOKEN_DOT) | (pk == CDD_TOKEN_ARROW) |
             (pk == CDD_TOKEN_KEYWORD_GOTO) | ((pv_kw & MC_KW_AGG) != 0u)) !=
            0) {
          continue;
        }
      }

      /* Skip statement jump labels `label:` */
      rc = c_low_next_code_tok(toks, i + 1u, total, &nx);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(shadows);
        C_CDD_FREE(agg_stack);
        return rc;
      }
      if (nx < total &&
          ((toks[nx].kind == CDD_TOKEN_COLON) & (ternary_q_depth == 0) &
           (pv > 0u)) != 0 &&
          MC_IS_STMT_BOUNDARY(toks[pv - 1u].kind)) {
        continue;
      }

      if (fn_body_depth > 0) {
        int is_local_decl = 0;
        if (nx < total && ((toks[nx].kind == CDD_TOKEN_ASSIGN) |
                           (toks[nx].kind == CDD_TOKEN_SEMICOLON) |
                           (toks[nx].kind == CDD_TOKEN_COMMA) |
                           (toks[nx].kind == CDD_TOKEN_LBRACKET))) {
          size_t st_s = pv;
          int saw_extern = 0;
          int saw_type_kw = 0;
          int saw_stmt_op = 0;
          while (!MC_IS_STMT_BOUNDARY(toks[st_s - 1u].kind)) {
            const cdd_token_t *stk = &toks[st_s - 1u];
            enum cdd_token_kind_t sk = stk->kind;
            unsigned int skw = 0u;
            if (MC_IS_SKIP_TOK(stk)) {
              st_s--;
              continue;
            }
            rc = multicall_tok_kw_flags(stk, &skw);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(shadows);
              C_CDD_FREE(agg_stack);
              return rc;
            }
            if (skw & MC_KW_EXTERN) {
              saw_extern = 1;
            } else if ((skw & (MC_KW_CTRL | MC_KW_QUESTION)) != 0u) {
              saw_stmt_op = 1;
            } else if (((skw & (MC_KW_DECL_SPEC | MC_KW_AGG)) != 0u) |
                       (sk == CDD_TOKEN_IDENTIFIER)) {
              saw_type_kw = 1;
            } else if (((sk != CDD_TOKEN_STAR) & (sk != CDD_TOKEN_COMMA)) !=
                       0) {
              saw_stmt_op = 1;
            }
            st_s--;
          }
          if (saw_type_kw && !saw_extern && !saw_stmt_op) {
            is_local_decl = 1;
          }
        }
        if (is_local_decl) {
          shadows[nshadows].name = (const char *)tk->start;
          shadows[nshadows].len = tk->length;
          shadows[nshadows].brace_lvl = brace_depth;
          nshadows++;
          continue;
        }
        {
          size_t si;
          int shadowed = 0;
          for (si = 0u; si < nshadows; si++) {
            if (shadows[si].len == tk->length &&
                memcmp(shadows[si].name, tk->start, tk->length) == 0) {
              shadowed = 1;
              break;
            }
          }
          if (shadowed)
            continue;
        }
      }

      rc = multicall_in_sym_table((const char *)tk->start, tk->length, syms,
                                  num_syms, &in_tbl);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(shadows);
        C_CDD_FREE(agg_stack);
        return rc;
      }
      if (in_tbl) {
        struct c_low_strbuf_t psb;
        const char *pooled = NULL;
        memset(&psb, 0, sizeof(psb));
        rc = c_low_sb_append(&psb, prefix);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(shadows);
          C_CDD_FREE(agg_stack);
          return cdd_c_keep_err(rc, c_low_sb_free(&psb));
        }
        rc = c_low_sb_append_len(&psb, (const char *)tk->start, tk->length);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(shadows);
          C_CDD_FREE(agg_stack);
          return cdd_c_keep_err(rc, c_low_sb_free(&psb));
        }
        rc = cdd_pool_string_safe(tree, psb.data, &pooled);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(shadows);
          C_CDD_FREE(agg_stack);
          return cdd_c_keep_err(rc, c_low_sb_free(&psb));
        }
        rc = c_low_sb_free(&psb);
        tk->start = (const uint8_t *)pooled;
        tk->length = strlen(pooled);
        *out_mutated = 1;
      }
    }
  }
  C_CDD_FREE(shadows);
  C_CDD_FREE(agg_stack);
  return CDD_C_SUCCESS;
}

/**
 * @brief Extracts parameter name and pointee-`const` flag from a single formal
 * parameter token slice `toks[ps..pe)`.
 *
 * @param[in] toks Base token array.
 * @param[in] ps Inclusive start index of parameter.
 * @param[in] pe Exclusive end index of parameter.
 * @param[out] name_buf Output parameter identifier (`""` if unnamed/`void`).
 * @param[in] name_cap Capacity of `name_buf`.
 * @param[out] out_is_void Set to 1 if parameter is sole `void`.
 * @param[out] out_has_pointee_const Set to 1 if `const` precedes `*`.
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t multicall_inspect_param_slice(
    const cdd_token_t *toks, size_t ps, size_t pe, char *name_buf,
    size_t name_cap, int *out_is_void, int *out_has_pointee_const) {
  size_t k;
  size_t non_attr_count = 0u;
  int saw_void = 0;
  int saw_const_before_star = 0;
  int saw_const = 0;
  size_t last_id = pe;
  int pd = 0;
  int bd = 0;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  name_buf[0] = '\0';
  *out_is_void = 0;
  *out_has_pointee_const = 0;

  for (k = ps; k < pe; k++) {
    unsigned int pkw = 0u;
    size_t cl_a = k;
    int sk_a = 0;
    if (MC_IS_SKIP_TOK(&toks[k]))
      continue;
    rc = multicall_tok_kw_flags(&toks[k], &pkw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = multicall_try_skip_attr(toks, k, pe, pkw, &cl_a, &sk_a);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (sk_a) {
      k = cl_a;
      continue;
    }
    if (pkw & MC_KW_UNUSED) {
      continue;
    }
    non_attr_count++;
    if (pkw & MC_KW_VOID)
      saw_void = 1;
    if (pkw & MC_KW_CONST)
      saw_const = 1;
    if (toks[k].kind == CDD_TOKEN_STAR && saw_const)
      saw_const_before_star = 1;

    if (toks[k].kind == CDD_TOKEN_LPAREN)
      pd++;
    else if (toks[k].kind == CDD_TOKEN_RPAREN)
      pd--;
    else if (toks[k].kind == CDD_TOKEN_LBRACKET)
      bd++;
    else if (toks[k].kind == CDD_TOKEN_RBRACKET)
      bd--;
    else if (pd == 0 && bd == 0 && toks[k].kind == CDD_TOKEN_IDENTIFIER &&
             (pkw & MC_KW_DECL_SPEC) == 0u)
      last_id = k;
  }

  if (saw_void && non_attr_count == 1u) {
    *out_is_void = 1;
    return CDD_C_SUCCESS;
  }
  *out_has_pointee_const = saw_const_before_star;
  if (last_id < pe) {
    size_t n = toks[last_id].length;
    if (n >= name_cap)
      n = name_cap - 1u;
    memcpy(name_buf, toks[last_id].start, n);
    name_buf[n] = '\0';
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Wipes `toks[s..e_excl)` text and internal trivia in-place (preserving
 * `toks[s].leading_trivia`).
 *
 * @param[in,out] toks Base token array.
 * @param[in] s Inclusive start index.
 * @param[in] e_excl Exclusive end index.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t multicall_wipe_tok_range_free(cdd_token_t *toks,
                                                              size_t s,
                                                              size_t e_excl) {
  size_t k;
  for (k = s; k < e_excl; k++) {
    if (k > s) {
      cdd_trivia_t *t = toks[k].leading_trivia;
      while (t) {
        cdd_trivia_t *n = t->next;
        C_CDD_FREE(t);
        t = n;
      }
      toks[k].leading_trivia = NULL;
    }
    {
      cdd_trivia_t *t = toks[k].trailing_trivia;
      while (t) {
        cdd_trivia_t *n = t->next;
        C_CDD_FREE(t);
        t = n;
      }
      toks[k].trailing_trivia = NULL;
    }
    toks[k].start = (const uint8_t *)"";
    toks[k].length = 0u;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Renames file-scope `main` definitions/prototypes to `target_main`,
 * normalizes signatures (`main(void)`, `main()`, 2-arg `__unused`, 3-arg
 * `envp`, K&R `main`) to `int <target_main>(int argc, char *argv[])` without
 * `(void)` discards, and updates recursive `main(...)` calls.
 *
 * @param[in,out] tree Owning CST tree.
 * @param[in] target_main New entry-point function identifier.
 * @param[out] out_mutated Set to 1 if any token in `tree` was modified.
 * @return CDD_C_SUCCESS or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t multicall_normalize_and_rename_main(
    cdd_cst_tree_t *tree, const char *target_main, int *out_mutated) {
  static const char k_environ_guard[] =
      "#if defined(_MSC_VER) && defined(_environ) && !defined(environ)\n"
      "#define environ _environ\n"
      "#endif\n"
      "#ifndef environ\n"
      "extern char **environ;\n"
      "#endif\n";
  cdd_token_t *toks;
  size_t total;
  size_t cur = 0u;
  int found_file_scope_main = 0;
  int emitted_environ_guard = 0;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_mutated = 0;
  toks = tree->base_tokens->tokens;
  total = tree->base_tokens->size;

  /* Pass 1: Locate and normalize file-scope `main` prototypes & definitions */
  while (cur < total) {
    size_t s0 = 0u;
    size_t scan;
    int pd = 0;
    int bd = 0;
    int has_typedef = 0;
    int has_void_ret = 0;
    int has_static = 0;
    int saw_assign = 0;
    size_t main_idx = total;
    size_t lp_idx = total;

    rc = c_low_next_code_tok(toks, cur, total, &s0);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (s0 >= total)
      break;

    if (toks[s0].kind == CDD_TOKEN_SEMICOLON ||
        toks[s0].kind == CDD_TOKEN_RBRACE) {
      cur = s0 + 1u;
      continue;
    }

    {
      int skipped_ext = 0;
      rc = multicall_try_skip_extern_c(toks, s0, total, &cur, &skipped_ext);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (skipped_ext)
        continue;
    }

    scan = s0;
    while (scan < total) {
      unsigned int skw = 0u;
      if (MC_IS_SKIP_TOK(&toks[scan])) {
        scan++;
        continue;
      }
      rc = multicall_tok_kw_flags(&toks[scan], &skw);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (((pd == 0) & (bd == 0) & (!saw_assign)) != 0) {
        if (skw & MC_KW_TYPEDEF)
          has_typedef = 1;
        else if ((((skw & MC_KW_VOID) != 0u) & (lp_idx == total)) != 0)
          has_void_ret = 1;
        else if (skw & MC_KW_STATIC)
          has_static = 1;
        else if (toks[scan].kind == CDD_TOKEN_ASSIGN)
          saw_assign = 1;
      }

      if (toks[scan].kind == CDD_TOKEN_LPAREN) {
        if (((pd == 0) & (bd == 0) & (!has_typedef) & (lp_idx == total)) != 0) {
          size_t pv = 0u;
          rc = c_low_prev_nz(toks, scan, &pv);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (pv > 0u) {
            unsigned int mkw = 0u;
            rc = multicall_tok_kw_flags(&toks[pv - 1u], &mkw);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (mkw & MC_KW_MAIN) {
              main_idx = pv - 1u;
              lp_idx = scan;
            }
          }
        }
        pd++;
      } else if (toks[scan].kind == CDD_TOKEN_RPAREN) {
        pd--;
      } else if (toks[scan].kind == CDD_TOKEN_LBRACKET) {
        bd++;
      } else if (toks[scan].kind == CDD_TOKEN_RBRACKET) {
        bd--;
      } else if (((pd == 0) & (bd == 0) &
                  (toks[scan].kind == CDD_TOKEN_LBRACE)) != 0) {
        int is_agg = 0;
        if (!saw_assign) {
          rc = c_low_lbrace_is_agg(toks, scan, 1, NULL, &is_agg);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (saw_assign || is_agg) {
          int closed_m = 0;
          rc = multicall_find_matching_rbrace(toks, scan, total, &scan,
                                              &closed_m);
          if (rc != CDD_C_SUCCESS)
            return rc;
          continue;
        }
        break;
      } else if (((pd == 0) & (bd == 0) &
                  (toks[scan].kind == CDD_TOKEN_SEMICOLON)) != 0) {
        if (main_idx < total) {
          size_t rp_test = 0u;
          size_t after_rp = 0u;
          rc = c_low_find_matching_delim(toks, lp_idx, scan, &rp_test);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_next_code_tok(toks, rp_test + 1u, scan + 1u, &after_rp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (after_rp < scan) {
            scan++;
            continue;
          }
        }
        break;
      }
      scan++;
    }

    if (scan >= total)
      break;

    if (main_idx < total) {
      size_t rp_idx = 0u;
      rc = c_low_find_matching_delim(toks, lp_idx, scan, &rp_idx);
      if (rc != CDD_C_SUCCESS)
        return rc;

      if (toks[scan].kind == CDD_TOKEN_SEMICOLON) {
        struct c_low_strbuf_t hsb;
        const char *pooled = NULL;
        found_file_scope_main = 1;
        memset(&hsb, 0, sizeof(hsb));
        rc = c_low_sb_append_n(&hsb, 3u, "int ", target_main,
                               "(int argc, char *argv[]);");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&hsb));
        }
        rc = cdd_pool_string_safe(tree, hsb.data, &pooled);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&hsb));
        }
        rc = cdd_c_keep_err(c_low_sb_free(&hsb),
                            multicall_wipe_tok_range_free(toks, s0, scan + 1u));
        if (rc != CDD_C_SUCCESS)
          return rc;
        toks[s0].start = (const uint8_t *)pooled;
        toks[s0].length = strlen(pooled);
        *out_mutated = 1;
        cur = scan + 1u;
        continue;
      }

      {
        size_t lb_idx = scan;
        size_t after_rb = total;
        int closed_rb = 0;
        size_t rb_idx;
        int is_kr = 0;
        size_t p_starts[4] = {0u, 0u, 0u, 0u};
        size_t p_ends[4] = {0u, 0u, 0u, 0u};
        size_t nparams = 0u;
        char p_names[4][96];
        int p_void[4] = {0, 0, 0, 0};
        int p_pconst[4] = {0, 0, 0, 0};
        struct c_low_strbuf_t hdr_sb;
        struct c_low_strbuf_t body_pre_sb;
        int wrap_inner_block = 0;
        int need_env_guard = 0;
        cdd_c_error_t rc_wipe = CDD_C_SUCCESS;

        found_file_scope_main = 1;

        rc = multicall_find_matching_rbrace(toks, lb_idx, total, &after_rb,
                                            &closed_rb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!closed_rb) {
          cur = scan + 1u;
          continue;
        }
        rb_idx = after_rb - 1u;

        {
          size_t k;
          for (k = rp_idx + 1u; k < lb_idx; k++) {
            if (toks[k].kind == CDD_TOKEN_SEMICOLON) {
              is_kr = 1;
              break;
            }
          }
        }

        {
          size_t ps = lp_idx + 1u;
          size_t first_code = 0u;
          rc = c_low_next_code_tok(toks, ps, rp_idx, &first_code);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (first_code < rp_idx) {
            while (ps < rp_idx && nparams < 4u) {
              size_t pe = ps;
              rc = c_low_scan_init_item_end(toks, ps, rp_idx, 0, &pe);
              if (rc != CDD_C_SUCCESS)
                return rc;
              p_starts[nparams] = ps;
              p_ends[nparams] = pe;
              rc = multicall_inspect_param_slice(
                  toks, ps, pe, p_names[nparams], sizeof(p_names[0]),
                  &p_void[nparams], &p_pconst[nparams]);
              if (rc != CDD_C_SUCCESS)
                return rc;
              nparams++;
              ps = pe + 1u;
            }
          }
        }

        memset(&hdr_sb, 0, sizeof(hdr_sb));
        memset(&body_pre_sb, 0, sizeof(body_pre_sb));

        if (!is_kr && nparams == 2u && !has_void_ret && p_names[0][0] != '\0' &&
            p_names[1][0] != '\0' && !p_pconst[1]) {
          /* Fast path: preserve exact 2-arg tokens, storage class, and
             parameter attributes (such as FreeBSD `__unused`) in-place, only
             renaming `main` (and adding `int ` if implicit-int `main(...)`)! */
          int has_ret_tok = 0;
          size_t k;
          const char *pooled_nm = NULL;
          for (k = s0; k < main_idx; k++) {
            if (!MC_IS_SKIP_TOK(&toks[k])) {
              unsigned int rkw = 0u;
              rc = multicall_tok_kw_flags(&toks[k], &rkw);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
              if ((rkw & (MC_KW_STATIC | MC_KW_EXTERN | MC_KW_INLINE)) == 0u) {
                has_ret_tok = 1;
                break;
              }
            }
          }
          if (!has_ret_tok) {
            rc = c_low_sb_append_n(&hdr_sb, 2u, "int ", target_main);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
          } else {
            rc = c_low_sb_append(&hdr_sb, target_main);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
          }
          rc = cdd_pool_string_safe(tree, hdr_sb.data, &pooled_nm);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
          rc = cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                              c_low_sb_free(&body_pre_sb));
          if (rc != CDD_C_SUCCESS)
            return rc;
          toks[main_idx].start = (const uint8_t *)pooled_nm;
          toks[main_idx].length = strlen(pooled_nm);
          *out_mutated = 1;
          cur = rb_idx + 1u;
          continue;
        }

        if (nparams >= 3u) {
          need_env_guard = 1;
        }
        if (need_env_guard && !emitted_environ_guard) {
          emitted_environ_guard = 1;
          rc = c_low_sb_append(&hdr_sb, k_environ_guard);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
        }

        if (has_static) {
          rc = c_low_sb_append(&hdr_sb, "static ");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
        }

        if (nparams == 0u || (nparams == 1u && p_void[0])) {
          /* `main()` or `main(void)` */
          rc = c_low_sb_append_n(&hdr_sb, 3u, "int ", target_main,
                                 "(int __cdd_argc, char *__cdd_argv[]) ");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
          rc = c_low_sb_append(
              &body_pre_sb, "{ if (__cdd_argc != 0 && __cdd_argv != 0) {} {");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
          wrap_inner_block = 1;
        } else if (is_kr) {
          /* K&R `main(argc [, argv [, envp]]) ...` */
          const char *a1 = p_names[0];
          const char *a2 = (nparams >= 2u) ? p_names[1] : "__cdd_argv";
          rc = c_low_sb_append_n(&hdr_sb, 7u, "int ", target_main, "(int ", a1,
                                 ", char *", a2, "[]) ");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
          if (nparams == 1u) {
            rc = c_low_sb_append(&body_pre_sb, "{ if (__cdd_argv != 0) {} {");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
            wrap_inner_block = 1;
          } else if (nparams >= 3u) {
            rc = c_low_sb_append_n(&body_pre_sb, 5u, "{ char **", p_names[2],
                                   " = environ; if (", p_names[2],
                                   " != 0) {} {");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
            wrap_inner_block = 1;
          }
        } else if (nparams == 1u) {
          /* 1-arg ANSI `int main(int argc)` */
          char *p1_txt = NULL;
          rc = c_low_slice_text_dup(toks, p_starts[0], p_ends[0], &p1_txt);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
          if (p_names[0][0] == '\0') {
            C_CDD_FREE(p1_txt);
            rc = c_low_sb_append_n(&hdr_sb, 3u, "int ", target_main,
                                   "(int __cdd_argc, char *__cdd_argv[]) ");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
            rc = c_low_sb_append(
                &body_pre_sb, "{ if (__cdd_argc != 0 && __cdd_argv != 0) {} {");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
          } else {
            rc = c_low_sb_append_n(&hdr_sb, 5u, "int ", target_main, "(",
                                   p1_txt, ", char *__cdd_argv[]) ");
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(p1_txt);
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
            C_CDD_FREE(p1_txt);
            rc = c_low_sb_append(&body_pre_sb, "{ if (__cdd_argv != 0) {} {");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
          }
          wrap_inner_block = 1;
        } else {
          /* 2-arg (requiring normalization) or 3-arg ANSI `main` */
          int need_p1_synth = (p_names[0][0] == '\0');
          int need_p2_synth = (p_names[1][0] == '\0' || p_pconst[1]);

          {
            char *p1_txt = NULL;
            char *p2_txt = NULL;
            if (!need_p1_synth) {
              rc = c_low_slice_text_dup(toks, p_starts[0], p_ends[0], &p1_txt);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            }
            if (!need_p2_synth) {
              rc = c_low_slice_text_dup(toks, p_starts[1], p_ends[1], &p2_txt);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(p1_txt);
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            }
            rc = c_low_sb_append_n(
                &hdr_sb, 7u, "int ", target_main, "(",
                need_p1_synth ? "int __cdd_argc" : p1_txt, ", ",
                need_p2_synth ? "char *__cdd_argv[]" : p2_txt, ") ");
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(p1_txt);
              C_CDD_FREE(p2_txt);
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
            C_CDD_FREE(p1_txt);
            C_CDD_FREE(p2_txt);

            rc = c_low_sb_append(&body_pre_sb, "{ ");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
            if (p_pconst[1] && p_names[1][0] != '\0') {
              rc = c_low_sb_append_n(&body_pre_sb, 3u, "const char **",
                                     p_names[1],
                                     " = (const char **)__cdd_argv; ");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            }
            if (nparams >= 3u && p_names[2][0] != '\0') {
              rc = c_low_sb_append_n(
                  &body_pre_sb, 3u, p_pconst[2] ? "const char **" : "char **",
                  p_names[2],
                  p_pconst[2] ? " = (const char **)environ; " : " = environ; ");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            }
            if (need_p1_synth) {
              rc = c_low_sb_append(&body_pre_sb, "if (__cdd_argc != 0) {} ");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            }
            if (p_names[1][0] == '\0') {
              rc = c_low_sb_append(&body_pre_sb, "if (__cdd_argv != 0) {} ");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            } else if (p_pconst[1]) {
              rc = c_low_sb_append_n(&body_pre_sb, 3u, "if (", p_names[1],
                                     " != 0) {} ");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            }
            if (nparams >= 3u && p_names[2][0] != '\0') {
              rc = c_low_sb_append_n(&body_pre_sb, 3u, "if (", p_names[2],
                                     " != 0) {} ");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                       c_low_sb_free(&body_pre_sb)));
              }
            }
            rc = c_low_sb_append(&body_pre_sb, "{");
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                     c_low_sb_free(&body_pre_sb)));
            }
            wrap_inner_block = 1;
          }
        }

        /* Apply rewritten header onto `toks[s0..lb_idx)` */
        {
          const char *pooled_hdr = NULL;
          rc = cdd_pool_string_safe(tree, hdr_sb.data, &pooled_hdr);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc,
                                  cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                 c_low_sb_free(&body_pre_sb)));
          }
          rc_wipe = multicall_wipe_tok_range_free(toks, s0, lb_idx);
          toks[s0].start = (const uint8_t *)pooled_hdr;
          toks[s0].length = strlen(pooled_hdr);
        }

        /* Apply body wrapper if needed (`wrap_inner_block` or `has_void_ret`)
         */
        if (wrap_inner_block) {
          const char *pooled_lb = NULL;
          const char *pooled_rb = NULL;
          const char *rb_repl = has_void_ret ? " return 0; } }" : " } }";
          rc = cdd_pool_string_safe(tree, body_pre_sb.data, &pooled_lb);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(
                        rc_wipe, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                c_low_sb_free(&body_pre_sb))));
          }
          rc = cdd_pool_string_safe(tree, rb_repl, &pooled_rb);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(
                        rc_wipe, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                c_low_sb_free(&body_pre_sb))));
          }
          toks[lb_idx].start = (const uint8_t *)pooled_lb;
          toks[lb_idx].length = strlen(pooled_lb);
          toks[rb_idx].start = (const uint8_t *)pooled_rb;
          toks[rb_idx].length = strlen(pooled_rb);
        } else if (has_void_ret) {
          const char *pooled_rb = NULL;
          rc = cdd_pool_string_safe(tree, " return 0; }", &pooled_rb);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(
                        rc_wipe, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                c_low_sb_free(&body_pre_sb))));
          }
          toks[rb_idx].start = (const uint8_t *)pooled_rb;
          toks[rb_idx].length = strlen(pooled_rb);
        }

        if (has_void_ret) {
          size_t bk;
          for (bk = lb_idx + 1u; bk < rb_idx; bk++) {
            if (toks[bk].kind == CDD_TOKEN_KEYWORD_RETURN) {
              size_t nr = 0u;
              rc = c_low_next_code_tok(toks, bk + 1u, rb_idx, &nr);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(
                    rc,
                    cdd_c_keep_err(
                        rc_wipe, cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                                c_low_sb_free(&body_pre_sb))));
              }
              if (toks[nr].kind == CDD_TOKEN_SEMICOLON) {
                const char *pr = NULL;
                rc = cdd_pool_string_safe(tree, "return 0", &pr);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(
                      rc, cdd_c_keep_err(
                              rc_wipe,
                              cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                             c_low_sb_free(&body_pre_sb))));
                }
                toks[bk].start = (const uint8_t *)pr;
                toks[bk].length = strlen(pr);
              }
            }
          }
        }

        rc = cdd_c_keep_err(rc_wipe,
                            cdd_c_keep_err(c_low_sb_free(&hdr_sb),
                                           c_low_sb_free(&body_pre_sb)));
        if (rc != CDD_C_SUCCESS)
          return rc;
        *out_mutated = 1;
        cur = rb_idx + 1u;
        continue;
      }
    }

    if (toks[scan].kind == CDD_TOKEN_LBRACE) {
      int closed_m = 0;
      rc = multicall_find_matching_rbrace(toks, scan, total, &cur, &closed_m);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      cur = scan + 1u;
    }
  }

  /* Pass 2: Rewrite unshadowed recursive `main(...)` calls inside function
     bodies when `found_file_scope_main` is 1 */
  if (found_file_scope_main) {
    int bdepth = 0;
    int fn_shadow_main = 0;
    size_t i;

    for (i = 0u; i < total; i++) {
      if (MC_IS_SKIP_TOK(&toks[i]))
        continue;
      if (toks[i].kind == CDD_TOKEN_LBRACE) {
        size_t pv_lb = 0u;
        rc = c_low_prev_nz(toks, i, &pv_lb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (bdepth == 0 && pv_lb > 0u &&
            toks[pv_lb - 1u].kind == CDD_TOKEN_STRING) {
          continue;
        }
        if (bdepth == 0) {
          fn_shadow_main = 0;
          if (pv_lb > 0u && toks[pv_lb - 1u].kind == CDD_TOKEN_RPAREN) {
            size_t rp = pv_lb - 1u;
            size_t k = rp;
            int pd = 1;
            while (pd > 0) {
              k--;
              if (!MC_IS_SKIP_TOK(&toks[k])) {
                if (toks[k].kind == CDD_TOKEN_RPAREN)
                  pd++;
                else if (toks[k].kind == CDD_TOKEN_LPAREN)
                  pd--;
                if (pd > 0) {
                  unsigned int pmkw = 0u;
                  rc = multicall_tok_kw_flags(&toks[k], &pmkw);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  if (pmkw & MC_KW_MAIN) {
                    fn_shadow_main = 1;
                  }
                }
              }
            }
          }
        }
        bdepth++;
        continue;
      }
      if (toks[i].kind == CDD_TOKEN_RBRACE) {
        if (bdepth > 0) {
          bdepth--;
          if (bdepth == 0)
            fn_shadow_main = 0;
        }
        continue;
      }

      if (bdepth > 0 && !fn_shadow_main && toks[i].length == 4u &&
          memcmp(toks[i].start, "main", 4u) == 0) {
        size_t pv = 0u;
        size_t lp = 0u;
        rc = c_low_prev_nz(toks, i, &pv);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (((toks[pv - 1u].kind == CDD_TOKEN_DOT) |
             (toks[pv - 1u].kind == CDD_TOKEN_ARROW)) != 0) {
          continue;
        }
        rc = c_low_next_code_tok(toks, i + 1u, total, &lp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (lp < total && toks[lp].kind == CDD_TOKEN_LPAREN) {
          size_t rp = 0u;
          rc = c_low_find_matching_delim(toks, lp, total, &rp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (rp < total) {
            size_t a_starts[4] = {0u, 0u, 0u, 0u};
            size_t a_ends[4] = {0u, 0u, 0u, 0u};
            size_t nargs = 0u;
            size_t as = lp + 1u;
            size_t fc = 0u;

            rc = c_low_next_code_tok(toks, as, rp, &fc);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (fc < rp) {
              while (as < rp && nargs < 4u) {
                size_t ae = as;
                rc = c_low_scan_init_item_end(toks, as, rp, 0, &ae);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                a_starts[nargs] = as;
                a_ends[nargs] = ae;
                nargs++;
                as = ae + 1u;
              }
            }

            if (nargs == 2u) {
              const char *pooled_nm = NULL;
              rc = cdd_pool_string_safe(tree, target_main, &pooled_nm);
              if (rc != CDD_C_SUCCESS)
                return rc;
              toks[i].start = (const uint8_t *)pooled_nm;
              toks[i].length = strlen(pooled_nm);
            } else {
              struct c_low_strbuf_t csb;
              const char *pooled_call = NULL;
              memset(&csb, 0, sizeof(csb));
              if (nargs == 0u) {
                rc =
                    c_low_sb_append_n(&csb, 2u, target_main, "(0, (char **)0)");
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
              } else if (nargs == 1u) {
                char *a1 = NULL;
                rc = c_low_slice_text_dup(toks, a_starts[0], a_ends[0], &a1);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
                rc = c_low_sb_append_n(&csb, 4u, target_main, "(", a1,
                                       ", (char **)0)");
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(a1);
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
                C_CDD_FREE(a1);
              } else {
                char *a1 = NULL;
                char *a2 = NULL;
                rc = c_low_slice_text_dup(toks, a_starts[0], a_ends[0], &a1);
                if (rc != CDD_C_SUCCESS) {
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
                rc = c_low_slice_text_dup(toks, a_starts[1], a_ends[1], &a2);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(a1);
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
                rc = c_low_sb_append_n(&csb, 6u, target_main, "(", a1, ", ", a2,
                                       ")");
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(a1);
                  C_CDD_FREE(a2);
                  return cdd_c_keep_err(rc, c_low_sb_free(&csb));
                }
                C_CDD_FREE(a1);
                C_CDD_FREE(a2);
              }
              rc = cdd_pool_string_safe(tree, csb.data, &pooled_call);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&csb));
              }
              {
                cdd_trivia_t *saved_trail = toks[rp].trailing_trivia;
                toks[rp].trailing_trivia = NULL;
                rc = multicall_wipe_tok_range_free(toks, i, rp + 1u);
                toks[i].start = (const uint8_t *)pooled_call;
                toks[i].length = strlen(pooled_call);
                toks[i].trailing_trivia = saved_trail;
                rc = CDD_C_FIRST_ERR(rc, c_low_sb_free(&csb));
                if (rc != CDD_C_SUCCESS) {
                  return rc;
                }
              }
              i = rp;
            }
            *out_mutated = 1;
          }
        }
      }
    }
  }

  return CDD_C_SUCCESS;
}

/*
 * @brief Applies multicall applet symbol prefixing (`--multicall-prefix`) and
 * `main` signature normalization (`--rename-main` /
 * `--normalize-main-signature`) to `tree`.
 */
NO_DISCARD cdd_c_error_t cdd_multicall_apply(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  int has_prefix;
  int has_rename;
  char auto_main_buf[160];
  const char *eff_main = NULL;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  if (!tree || !tree->root) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (!config) {
    return CDD_C_SUCCESS;
  }

  has_prefix =
      (config->multicall_prefix != NULL && config->multicall_prefix[0] != '\0');
  has_rename = (config->rename_main != NULL && config->rename_main[0] != '\0');

  if (has_rename) {
    eff_main = config->rename_main;
  } else if (has_prefix && config->normalize_main_signature) {
    CDD_STRCPY(auto_main_buf, sizeof(auto_main_buf), config->multicall_prefix);
    CDD_STRCAT(auto_main_buf, sizeof(auto_main_buf), "main");
    eff_main = auto_main_buf;
  }

  if (!has_prefix && !eff_main) {
    return CDD_C_SUCCESS;
  }

  /* Ensure `tree->base_tokens` reflects any prior node-level mutations */
  if (!tree->base_tokens) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  if (has_prefix) {
    char **local_syms = NULL;
    size_t num_local = 0u;
    size_t si;
    int mutated_mc = 0;

    if (config->num_multicall_symbols > 0u) {
      for (si = 0u; si < config->num_multicall_symbols; si++) {
        if (config->multicall_symbols[si]) {
          rc =
              multicall_add_symbol_unique(config->multicall_symbols[si],
                                          strlen(config->multicall_symbols[si]),
                                          config, &local_syms, &num_local);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(
                rc, cdd_multicall_symbols_free(local_syms, num_local));
          }
        }
      }
    }

    rc = multicall_collect_symbols_ex(tree, config, 0,
                                      config->multicall_rename_statics,
                                      &local_syms, &num_local);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc,
                            cdd_multicall_symbols_free(local_syms, num_local));
    }

    if (num_local > 0u) {
      rc = multicall_rewrite_identifiers(tree, config->multicall_prefix,
                                         (const char *const *)local_syms,
                                         num_local, &mutated_mc);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            rc, cdd_multicall_symbols_free(local_syms, num_local));
      }
    }
    rc_free = CDD_C_FIRST_ERR(
        rc_free, cdd_multicall_symbols_free(local_syms, num_local));

    if (mutated_mc) {
      rc = cdd_cst_reparse_in_place(tree);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
    }
  }

  if (eff_main) {
    int mutated_main = 0;
    rc = multicall_normalize_and_rename_main(tree, eff_main, &mutated_main);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, rc_free);
    }
    if (mutated_main) {
      rc = cdd_cst_reparse_in_place(tree);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, rc_free);
      }
    }
  }

  return rc_free;
}
