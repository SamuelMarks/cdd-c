/**
 * @file c_lowering_c11_c23.c
 * @brief C11/C23 keyword, literal, attribute, and _Bool conversion
 * normalization passes.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_modern_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_c11_c23.c`. */
#define C_LOW_FILE_SALT 0x13000
#endif

/**
 * @brief Checks if `toks[idx]` (`nullptr` or `constexpr`) sits in a declaration
 * or identifier-only syntactic position (variable, parameter, field, enum,
 * typedef, address-of, member access, or assignment target).
 *
 * @param[in] ctx Lowering context.
 * @param[in] toks Token array.
 * @param[in] n Total token count.
 * @param[in] idx Index of `nullptr` or `constexpr` token.
 * @param[in] is_constexpr 1 if checking `constexpr`, 0 if checking `nullptr`.
 * @param[out] out_is_ident Set to 1 if used/declared as an identifier.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t c_low_is_c23_kw_ident_pos(struct c_lowering_ctx_t *ctx,
                                               const cdd_token_t *toks,
                                               size_t n, size_t idx,
                                               int is_constexpr,
                                               int *out_is_ident);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_c23_kw_ident_pos`. */
#define c_low_is_c23_kw_ident_pos(ctx, toks, n, idx, is_cx, out_id)            \
  CDD_STEP_CALL(                                                               \
      C_LOW_FILE_SALT ^ __LINE__,                                              \
      c_low_is_c23_kw_ident_pos((ctx), (toks), (n), (idx), (is_cx), (out_id)))
#endif

/* Checks if `toks[idx]` (`nullptr` or `constexpr`) sits in a declaration or
   identifier-only syntactic position. */
static cdd_c_error_t(c_low_is_c23_kw_ident_pos)(struct c_lowering_ctx_t *ctx,
                                                const cdd_token_t *toks,
                                                size_t n, size_t idx,
                                                int is_constexpr,
                                                int *out_is_ident) {
  const cdd_token_t *prev = NULL;
  const cdd_token_t *next = NULL;
  size_t pk = 0;
  size_t nk = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ident = 0;
  rc = c_low_prev_nz(toks, idx, &pk);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_next_nz(toks, idx + 1, n, &nk);
  if (rc != CDD_C_SUCCESS)
    return rc;

  if (pk > 0) {
    int is_td = 0;
    prev = &toks[pk - 1];
    if (prev->kind == CDD_TOKEN_DOT || prev->kind == CDD_TOKEN_ARROW ||
        (prev->length == 1 && prev->start[0] == '&')) {
      *out_is_ident = 1;
      return CDD_C_SUCCESS;
    }
    rc = c_low_tok_eq(prev, "typedef", &is_td);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_td) {
      *out_is_ident = 1;
      return CDD_C_SUCCESS;
    }
    if (!is_constexpr) {
      int prev_bty = 0;
      rc = c_low_is_builtin_type_or_qual(prev, &prev_bty);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (prev_bty || prev->kind == CDD_TOKEN_STAR) {
        *out_is_ident = 1;
        return CDD_C_SUCCESS;
      }
      if (prev->kind == CDD_TOKEN_IDENTIFIER) {
        char nm[128];
        cdd_cst_symbol_t *ts = NULL;
        rc = c_low_slice_text(toks, pk - 1, pk, nm, sizeof(nm));
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, nm,
                                    CDD_CST_SYMBOL_TYPEDEF, &ts);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (ts != NULL) {
          *out_is_ident = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
  }

  if (nk < n) {
    static const enum cdd_token_kind_t k_any_follow[] = {
        CDD_TOKEN_ASSIGN, CDD_TOKEN_LBRACKET, CDD_TOKEN_LPAREN, CDD_TOKEN_DOT,
        CDD_TOKEN_ARROW};
    static const enum cdd_token_kind_t k_cx_follow[] = {
        CDD_TOKEN_SEMICOLON, CDD_TOKEN_COMMA, CDD_TOKEN_RPAREN,
        CDD_TOKEN_RBRACKET,  CDD_TOKEN_PLUS,  CDD_TOKEN_MINUS,
        CDD_TOKEN_SLASH,     CDD_TOKEN_EQ,    CDD_TOKEN_NEQ,
        CDD_TOKEN_COLON};
    size_t fi;
    next = &toks[nk];
    for (fi = 0; fi < sizeof(k_any_follow) / sizeof(k_any_follow[0]); fi++) {
      if (next->kind == k_any_follow[fi]) {
        *out_is_ident = 1;
        return CDD_C_SUCCESS;
      }
    }
    if (is_constexpr) {
      for (fi = 0; fi < sizeof(k_cx_follow) / sizeof(k_cx_follow[0]); fi++) {
        if (next->kind == k_cx_follow[fi]) {
          *out_is_ident = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Lowers C23 additions (`[[...]]`, `nullptr`, `constexpr`, `1'000`,
 * `<stdckdint.h>`, `<stdcountof.h>`, `_Countof`/`countof`, 1-argument
 * `static_assert`), `max_align_t`, and `restrict` / `_Thread_local` keywords.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t
c_lower_keywords_and_c23(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  int tu_has_nullptr_id = 0;
  int tu_has_constexpr_id = 0;
  int in_enum = 0;
  int lower_max_align = (ctx->is_msvc || ctx->is_legacy_c89 ||
                         (ctx->config && ctx->config->target_profile ==
                                             CDD_TARGET_PROFILE_ISO_C99));
  cdd_c_error_t rc = CDD_C_SUCCESS;

  if (lower_max_align) {
    cdd_cst_symbol_t *ma_td = NULL;
    rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, "max_align_t",
                                CDD_CST_SYMBOL_TYPEDEF, &ma_td);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (ma_td != NULL)
      lower_max_align = 0;
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    const cdd_token_t *tk = &tree->base_tokens->tokens[i];
    int is_enum_kw = 0;
    int is_cx_tok;
    int is_np_tok;
    if (tk->length == 0)
      continue;
    rc = c_low_tok_eq(tk, "enum", &is_enum_kw);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_enum_kw) {
      size_t ek = 0;
      rc = c_low_next_nz(tree->base_tokens->tokens, i + 1,
                         tree->base_tokens->size, &ek);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (ek < tree->base_tokens->size) {
        int ek_id = 0;
        rc = c_low_is_ident_tok(&tree->base_tokens->tokens[ek], &ek_id);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (ek_id) {
          rc = c_low_next_nz(tree->base_tokens->tokens, ek + 1,
                             tree->base_tokens->size, &ek);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      }
      if (ek < tree->base_tokens->size &&
          tree->base_tokens->tokens[ek].kind == CDD_TOKEN_LBRACE) {
        in_enum = 1;
      }
    } else if (in_enum && tk->kind == CDD_TOKEN_RBRACE) {
      in_enum = 0;
    }
    is_cx_tok = (tk->kind == CDD_TOKEN_KEYWORD_CONSTEXPR);
    is_np_tok = (!is_cx_tok && tk->kind == CDD_TOKEN_IDENTIFIER &&
                 tk->length == 7 && memcmp(tk->start, "nullptr", 7) == 0);
    if (is_cx_tok || is_np_tok) {
      int is_id = in_enum;
      if (!is_id) {
        rc = c_low_is_c23_kw_ident_pos(ctx, tree->base_tokens->tokens,
                                       tree->base_tokens->size, i, is_cx_tok,
                                       &is_id);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (is_id) {
        if (is_cx_tok)
          tu_has_constexpr_id = 1;
        else
          tu_has_nullptr_id = 1;
      }
    }
  }

  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    /* Strip C23 digit separators (`1'000` -> `1000`) in numeric literals, or if
       lexer split `1` `'000'` across adjacent tokens */
    if (t->kind == CDD_TOKEN_NUMBER && memchr(t->start, '\'', t->length)) {
      char nbuf[128];
      size_t k = 0;
      size_t w = 0;
      const char *pn = NULL;
      while (k < t->length && w + 1 < sizeof(nbuf)) {
        if (t->start[k] != '\'')
          nbuf[w++] = (char)t->start[k];
        k++;
      }
      nbuf[w] = '\0';
      rc = cdd_pool_string_safe(tree, nbuf, &pn);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = replace_token_with_text(tree, t, CDD_TOKEN_NUMBER, pn, w);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }

    /* `#include <stdckdint.h>`, `<stdcountof.h>`, and C89 `<stdbool.h>` */
    if (t->kind == CDD_TOKEN_PREPROC_INCLUDE) {
      int has_ckd = 0;
      int has_cnt = 0;
      int has_sb = 0;
      rc = c_low_tok_contains(t, "stdckdint.h", &has_ckd);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (has_ckd) {
        static const char k_ckd_inc[] =
            "/* <stdckdint.h> lowered */\n"
            "#ifndef ckd_add\n"
            "#define ckd_add(r, a, b) __cdd_ckd_add(r, a, b)\n"
            "#endif\n"
            "#ifndef ckd_sub\n"
            "#define ckd_sub(r, a, b) __cdd_ckd_sub(r, a, b)\n"
            "#endif\n"
            "#ifndef ckd_mul\n"
            "#define ckd_mul(r, a, b) __cdd_ckd_mul(r, a, b)\n"
            "#endif\n";
        ctx->used_ckd = 1;
        rc = replace_token_with_text(tree, t, t->kind, k_ckd_inc,
                                     sizeof(k_ckd_inc) - 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }
      rc = c_low_tok_contains(t, "stdcountof.h", &has_cnt);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (has_cnt) {
        static const char k_cnt_inc[] =
            "/* <stdcountof.h> lowered */\n#include <stddef.h>\n";
        rc = replace_token_with_text(tree, t, t->kind, k_cnt_inc,
                                     sizeof(k_cnt_inc) - 1);
        if (rc != CDD_C_SUCCESS)
          return rc;
        continue;
      }
      if (ctx->is_legacy_c89) {
        rc = c_low_tok_contains(t, "stdbool.h", &has_sb);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (has_sb) {
          static const char k_sb_inc[] =
              "/* <stdbool.h> lowered */\n"
              "#ifndef __bool_true_false_are_defined\n"
              "#ifndef bool\n"
              "typedef unsigned char bool;\n"
              "#endif\n"
              "#ifndef true\n"
              "#define true 1\n"
              "#endif\n"
              "#ifndef false\n"
              "#define false 0\n"
              "#endif\n"
              "#define __bool_true_false_are_defined 1\n"
              "#endif\n";
          rc = replace_token_with_text(tree, t, t->kind, k_sb_inc,
                                       sizeof(k_sb_inc) - 1);
          if (rc != CDD_C_SUCCESS)
            return rc;
          continue;
        }
      }
    }

    if (lower_max_align && t->kind == CDD_TOKEN_PREPROC_DEFINE) {
      int has_ma = 0;
      rc = c_low_tok_contains(t, "max_align_t", &has_ma);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (has_ma)
        ctx->used_max_align_shim = 1;
      continue;
    }

    /* C23 `[[ ... ]]` attributes */
    if (t->kind == CDD_TOKEN_LBRACKET && i + 3 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LBRACKET &&
        tree->base_tokens->tokens[i + 1].offset == t->offset + 1) {
      size_t k = i + 2;
      int bd = 2;
      size_t end_rb = 0;
      char attr_nm[64];
      attr_nm[0] = '\0';
      for (; k < tree->base_tokens->size; k++) {
        if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_LBRACKET)
          bd++;
        else if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_RBRACKET) {
          bd--;
          if (bd == 0) {
            end_rb = k;
            break;
          }
        } else if (attr_nm[0] == '\0' &&
                   tree->base_tokens->tokens[k].kind == CDD_TOKEN_IDENTIFIER) {
          size_t al = tree->base_tokens->tokens[k].length < 63
                          ? tree->base_tokens->tokens[k].length
                          : 63;
          /* If `gnu::nodiscard`, take the identifier after `::` */
          if (k + 3 < tree->base_tokens->size &&
              tree->base_tokens->tokens[k + 1].kind == CDD_TOKEN_COLON &&
              tree->base_tokens->tokens[k + 2].kind == CDD_TOKEN_COLON &&
              tree->base_tokens->tokens[k + 3].kind == CDD_TOKEN_IDENTIFIER) {
            k += 3;
            al = tree->base_tokens->tokens[k].length < 63
                     ? tree->base_tokens->tokens[k].length
                     : 63;
          }
          memcpy(attr_nm, tree->base_tokens->tokens[k].start, al);
          attr_nm[al] = '\0';
          if (al > 4 && attr_nm[0] == '_' && attr_nm[1] == '_' &&
              attr_nm[al - 2] == '_' && attr_nm[al - 1] == '_') {
            memmove(attr_nm, attr_nm + 2, al - 4);
            attr_nm[al - 4] = '\0';
          }
        }
      }
      if (end_rb > i + 1) {
        const char *repl = "";
        if (strcmp(attr_nm, "noreturn") == 0) {
          const char *nr_kw = ctx->is_msvc
                                  ? "__declspec(noreturn)"
                                  : (!ctx->is_legacy_c89 ? "_Noreturn" : "");
          rc = c_low_apply_noreturn_span(ctx, i, end_rb, nr_kw);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = end_rb;
          continue;
        }
        if (ctx->is_msvc) {
          if (strcmp(attr_nm, "nodiscard") == 0 ||
              strcmp(attr_nm, "warn_unused_result") == 0)
            repl = "_Check_return_";
          else if (strcmp(attr_nm, "deprecated") == 0)
            repl = "__declspec(deprecated)";
        }
        rc = c_low_replace_span(tree, i, end_rb, repl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        i = end_rb;
        continue;
      }
    }

    if (t->kind == CDD_TOKEN_KEYWORD_CONSTEXPR) {
      if (tu_has_constexpr_id) {
        t->kind = CDD_TOKEN_IDENTIFIER;
        continue;
      }
      rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "const", 5);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }

    if (t->kind == CDD_TOKEN_IDENTIFIER) {
      if (t->length == 7 && memcmp(t->start, "nullptr", 7) == 0) {
        if (!tu_has_nullptr_id) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "((void *)0)", 11);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else if (t->length == 9 && memcmp(t->start, "_Noreturn", 9) == 0) {
        const char *nr_kw = ctx->is_msvc
                                ? "__declspec(noreturn)"
                                : (!ctx->is_legacy_c89 ? "_Noreturn" : "");
        rc = c_low_apply_noreturn_span(ctx, i, i, nr_kw);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if ((t->length == 8 && memcmp(t->start, "restrict", 8) == 0) ||
                 (t->length == 10 && memcmp(t->start, "__restrict", 10) == 0) ||
                 (t->length == 12 &&
                  memcmp(t->start, "__restrict__", 12) == 0)) {
        int is_macro_arg =
            (i >= 2 && i + 1 < tree->base_tokens->size &&
             tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_LPAREN &&
             tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_RPAREN &&
             tree->base_tokens->tokens[i - 2].kind == CDD_TOKEN_IDENTIFIER);
        if (!is_macro_arg) {
          if (ctx->is_msvc) {
            if (t->length != 10) {
              rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                           "__restrict", 10);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          } else if (ctx->is_iso_c89) {
            rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, "", 0);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (t->length == 12) {
            rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                         "restrict", 8);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      } else if ((t->length == 13 &&
                  memcmp(t->start, "_Thread_local", 13) == 0) ||
                 (t->length == 12 &&
                  memcmp(t->start, "thread_local", 12) == 0) ||
                 (t->length == 8 && memcmp(t->start, "__thread", 8) == 0)) {
        if (ctx->is_msvc) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "__declspec(thread)", 18);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (ctx->is_iso_c89) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "/* thread_local */", 18);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else if (t->length != 13 && ctx->config &&
                   ctx->config->target_profile == CDD_TARGET_PROFILE_ISO_C11) {
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "_Thread_local", 13);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else if (!ctx->is_msvc && !ctx->is_iso_c89 && t->length == 8 &&
                 memcmp(t->start, "_Alignas", 8) == 0 && ctx->config &&
                 ctx->config->target_profile == CDD_TARGET_PROFILE_ISO_C99 &&
                 i + 3 < tree->base_tokens->size &&
                 tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t rp_a = i + 2;
        int pd_a = 1;
        while (rp_a < tree->base_tokens->size) {
          if (tree->base_tokens->tokens[rp_a].kind == CDD_TOKEN_LPAREN)
            pd_a++;
          else if (tree->base_tokens->tokens[rp_a].kind == CDD_TOKEN_RPAREN) {
            pd_a--;
            if (pd_a == 0)
              break;
          }
          rp_a++;
        }
        if (rp_a < tree->base_tokens->size) {
          char al_c99[96];
          char repl_c99[160];
          rc = c_low_slice_text(tree->base_tokens->tokens, i + 2, rp_a, al_c99,
                                sizeof(al_c99));
          if (rc != CDD_C_SUCCESS)
            return rc;
          CDD_SNPRINTF(repl_c99, sizeof(repl_c99),
                       "__attribute__((__aligned__(%s)))", al_c99);
          rc = c_low_replace_span(tree, i, rp_a, repl_c99);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rp_a;
        }
      } else if ((t->length == 7 && memcmp(t->start, "ckd_add", 7) == 0) ||
                 (t->length == 7 && memcmp(t->start, "ckd_sub", 7) == 0) ||
                 (t->length == 7 && memcmp(t->start, "ckd_mul", 7) == 0)) {
        char ckd_nm[32];
        const char *pc = NULL;
        ctx->used_ckd = 1;
        CDD_SNPRINTF(ckd_nm, sizeof(ckd_nm), "__cdd_%.*s", (int)t->length,
                     (const char *)t->start);
        rc = cdd_pool_string_safe(tree, ckd_nm, &pc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER, pc,
                                     strlen(pc));
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if (lower_max_align && t->length == 11 &&
                 memcmp(t->start, "max_align_t", 11) == 0) {
        size_t pk_ma = 0;
        rc = c_low_prev_nz(tree->base_tokens->tokens, i, &pk_ma);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!(pk_ma > 0 && ((int)(tree->base_tokens->tokens[pk_ma - 1].kind ==
                                  CDD_TOKEN_DOT) |
                            (int)(tree->base_tokens->tokens[pk_ma - 1].kind ==
                                  CDD_TOKEN_ARROW)))) {
          ctx->used_max_align_shim = 1;
          rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                       "cdd_max_align_t", 15);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
      } else if (!ctx->is_legacy_c89 &&
                 ((t->length == 13 &&
                   memcmp(t->start, "static_assert", 13) == 0) ||
                  (t->length == 14 &&
                   memcmp(t->start, "_Static_assert", 14) == 0))) {
        size_t lp_sa = 0;
        rc = c_low_next_nz(tree->base_tokens->tokens, i + 1,
                           tree->base_tokens->size, &lp_sa);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (lp_sa < tree->base_tokens->size &&
            tree->base_tokens->tokens[lp_sa].kind == CDD_TOKEN_LPAREN) {
          size_t rp_sa = 0;
          rc = c_low_find_matching_delim(tree->base_tokens->tokens, lp_sa,
                                         tree->base_tokens->size, &rp_sa);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (rp_sa < tree->base_tokens->size && rp_sa > lp_sa + 1) {
            size_t sk_sa;
            int pd_sa = 0;
            int has_cma = 0;
            for (sk_sa = lp_sa + 1; sk_sa < rp_sa; sk_sa++) {
              enum cdd_token_kind_t kk = tree->base_tokens->tokens[sk_sa].kind;
              pd_sa += C_LOW_TOK_NEST_DELTA(kk);
              if (pd_sa == 0 && kk == CDD_TOKEN_COMMA) {
                has_cma = 1;
                break;
              }
            }
            if (t->length == 13) {
              rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                           "_Static_assert", 14);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
            if (!has_cma) {
              rc = c_low_prepend_tok(tree, &tree->base_tokens->tokens[rp_sa],
                                     ", \"static_assert\"");
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
    }
  }
  return c_lower_countof(ctx);
}

/**
 * @brief Checks whether `ctx->tree` or `ctx->sem_env` mentions `_Bool`,
 * `bool`, `true`, or `false` anywhere (avoiding unnecessary passes on TUs
 * without boolean constructs).
 *
 * @param[in] ctx Lowering context.
 * @param[out] out_has Set to 1 if boolean constructs may be present.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
c_low_tu_mentions_bool(const struct c_lowering_ctx_t *ctx, int *out_has) {
  const cdd_token_t *toks = ctx->tree->base_tokens->tokens;
  size_t n = ctx->tree->base_tokens->size;
  size_t i;
  const cdd_cst_symbol_t *sym;
  *out_has = 0;
  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    if (t->kind == CDD_TOKEN_IDENTIFIER &&
        ((t->length == 5 && ((int)(memcmp(t->start, "_Bool", 5) == 0) |
                             (int)(memcmp(t->start, "false", 5) == 0))) ||
         (t->length == 4 && ((int)(memcmp(t->start, "bool", 4) == 0) |
                             (int)(memcmp(t->start, "true", 4) == 0))))) {
      *out_has = 1;
      break;
    }
  }
  for (sym = ctx->sem_env->global_scope->symbols; !*out_has && sym;
       sym = sym->next) {
    const cdd_cst_field_info_t *fi;
    if ((int)(strstr(sym->type_str, "_Bool") != NULL) |
        (int)(strstr(sym->type_str, "bool") != NULL)) {
      *out_has = 1;
      break;
    }
    for (fi = sym->fields; fi; fi = fi->next) {
      if ((int)(strstr(fi->type_str, "_Bool") != NULL) |
          (int)(strstr(fi->type_str, "bool") != NULL)) {
        *out_has = 1;
        break;
      }
    }
  }
#ifdef CDD_BUILD_TESTS
  if (*out_has && CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether canonical C type string `type_str` resolves to scalar
 * `_Bool` or `bool` (including `typedef` aliases to `_Bool`/`bool`).
 *
 * @param[in] sc Active non-NULL lexical scope.
 * @param[in] type_str Candidate C type string.
 * @param[out] out_is_bool Set to 1 if scalar `_Bool` or `bool`, 0 otherwise.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_is_bool_type_str(
    const cdd_cst_scope_t *sc, const char *type_str, int *out_is_bool);
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_is_bool_type_str`. */
#define c_low_is_bool_type_str(sc, type_str, out_is_bool)                      \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_is_bool_type_str((sc), (type_str), (out_is_bool)))
#endif

/* Checks whether canonical C type string `type_str` resolves to scalar `_Bool`
   or `bool`. */
static NO_DISCARD
cdd_c_error_t(c_low_is_bool_type_str)(const cdd_cst_scope_t *sc,
                                      const char *type_str, int *out_is_bool) {
  static const char *const k_quals[] = {
      "const ",  "volatile ", "static ",     "extern ",   "register ",  "auto ",
      "inline ", "__inline ", "__inline__ ", "restrict ", "__restrict "};
  char cur[160];
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_bool = 0;
  CDD_SNPRINTF(cur, sizeof(cur), "%s", type_str);
  for (;;) {
    int stripped = 1;
    cdd_cst_symbol_t *td = NULL;
    while (stripped) {
      size_t qi;
      stripped = 0;
      for (qi = 0; qi < sizeof(k_quals) / sizeof(k_quals[0]); qi++) {
        size_t ql = strlen(k_quals[qi]);
        if (strncmp(cur, k_quals[qi], ql) == 0) {
          memmove(cur, cur + ql, strlen(cur + ql) + 1);
          stripped = 1;
          break;
        }
      }
    }
    if (strpbrk(cur, "*[(") != NULL)
      return CDD_C_SUCCESS;
    if ((int)(strcmp(cur, "_Bool") == 0) | (int)(strcmp(cur, "bool") == 0)) {
      *out_is_bool = 1;
      return CDD_C_SUCCESS;
    }
    rc = c_low_opt_scope_lookup(sc, cur, CDD_CST_SYMBOL_TYPEDEF, &td);
    if (rc != CDD_C_SUCCESS || td == NULL)
      return rc;
    CDD_SNPRINTF(cur, sizeof(cur), "%s", td->type_str);
  }
}

/**
 * @brief Checks whether `type_str` is a 1D array of `_Bool` or `bool` elements
 * (`_Bool[N]`, `bool[]`, `my_bool_t[4]`).
 *
 * @param[in] sc Active lexical scope.
 * @param[in] type_str Candidate array C type string.
 * @param[in] arr_dims Number of `[...]` subscripts on the declarator.
 * @param[out] out_is_barr Set to 1 if 1D array of `_Bool`/`bool`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_low_is_bool_array_type_str(const cdd_cst_scope_t *sc, const char *type_str,
                             int arr_dims, int *out_is_barr) {
  const char *sep;
  char elem_ty[160];
  size_t plen;
  *out_is_barr = 0;
  if (arr_dims > 1)
    return CDD_C_SUCCESS;
  sep = strchr(type_str, '[');
  if (sep == NULL) {
    if (arr_dims != 1)
      return CDD_C_SUCCESS;
    sep = strchr(type_str, '*');
    if (strchr(sep + 1, '*') != NULL)
      return CDD_C_SUCCESS;
  }
  plen = (size_t)(sep - type_str);
  plen -= (size_t)(type_str[plen - 1] == ' ');
  memcpy(elem_ty, type_str, plen);
  elem_ty[plen] = '\0';
  return c_low_is_bool_type_str(sc, elem_ty, out_is_barr);
}

/**
 * @brief Determines whether rvalue expression `toks[s..e_excl)` is already
 * boolean (`0`, `1`, `true`, `false`, relational/equality/logical expression,
 * `_Bool`/`bool`-typed value, or non-pointer scalar on `MSVC_MODERN`) and
 * therefore must NOT be wrapped in `((expr) != 0)`.
 *
 * @param[in] ctx Lowering context.
 * @param[in] sc Active lexical scope.
 * @param[in] toks Base token array (`s < e_excl`, trimmed non-empty ends).
 * @param[in] s Inclusive start token index.
 * @param[in] e_excl Exclusive end token index.
 * @param[out] out_skip Set to 1 to skip `!= 0` wrapping, 0 to normalize.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_expr_is_already_boolean(
    const struct c_lowering_ctx_t *ctx, const cdd_cst_scope_t *sc,
    const cdd_token_t *toks, size_t s, size_t e_excl, int *out_skip) {
  size_t k;
  int pd = 0;
  size_t last_comma = e_excl;
  size_t q_pos = e_excl;
  size_t col_pos = e_excl;
  int qd = 0;
  int has_assign = 0;
  int has_and_or = 0;
  int has_bit_op = 0;
  int has_rel_eq = 0;
  int has_arith_shift = 0;
  char ev_ty[160];
  int is_tn = 0;
  int ev_bool = 0;
  cdd_c_error_t rc;

  *out_skip = 1;
  rc = c_low_next_nz(toks, s, e_excl, &s);
  if (rc != CDD_C_SUCCESS)
    return rc;
  while (s < e_excl &&
         ((int)(toks[s].kind == CDD_TOKEN_OTHER) & (int)(toks[s].length == 1) &
          (int)(toks[s].start[0] == '\\'))) {
    rc = c_low_next_nz(toks, s + 1, e_excl, &s);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  rc = c_low_prev_nz(toks, e_excl, &e_excl);
  if (rc != CDD_C_SUCCESS)
    return rc;

  while (s + 1 < e_excl && toks[s].kind == CDD_TOKEN_LPAREN &&
         toks[e_excl - 1].kind == CDD_TOKEN_RPAREN) {
    size_t mrp = 0;
    rc = c_low_find_matching_delim(toks, s, e_excl, &mrp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (mrp != e_excl - 1)
      break;
    rc = c_low_next_nz(toks, s + 1, e_excl - 1, &s);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_prev_nz(toks, e_excl - 1, &e_excl);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  if (s + 1 == e_excl) {
    const cdd_token_t *st = &toks[s];
    if (st->kind == CDD_TOKEN_NUMBER) {
      if (memchr(st->start, '.', st->length) == NULL) {
        char nb[32];
        char *ep = NULL;
        unsigned long uv;
        size_t slen = st->length;
        size_t smax = sizeof(nb) - 1u;
        size_t cl =
            (size_t)(slen < smax) * slen + (size_t)(slen >= smax) * smax;
        memcpy(nb, st->start, cl);
        nb[cl] = '\0';
        uv = strtoul(nb, &ep, 0);
        if ((int)(uv <= 1UL) & (int)(*ep != 'e') & (int)(*ep != 'E') &
            (int)(*ep != '\''))
          return CDD_C_SUCCESS;
      }
    } else if ((st->length == 4 && memcmp(st->start, "true", 4) == 0) ||
               (st->length == 5 && memcmp(st->start, "false", 5) == 0)) {
      return CDD_C_SUCCESS;
    }
  }

  for (k = s; k < e_excl; k++) {
    const cdd_token_t *tk = &toks[k];
    enum cdd_token_kind_t kind = tk->kind;
    int dlt = C_LOW_TOK_NEST_DELTA(kind);
    char ch;
    int adj;
    char nch;
    if (dlt != 0) {
      pd += dlt;
      continue;
    }
    if ((int)(pd > 0) | (int)(tk->length == 0) |
        (int)((kind == CDD_TOKEN_OTHER) & (tk->length == 1) &
              (tk->start[0] == '\\')))
      continue;
    ch = (char)tk->start[0];
    adj = (k + 1 < e_excl && tk->offset + tk->length == toks[k + 1].offset);
    nch = adj ? (char)toks[k + 1].start[0] : '\0';
    if (kind == CDD_TOKEN_COMMA) {
      last_comma = k;
    } else if (ch == '?') {
      if ((int)(qd == 0) & (int)(q_pos == e_excl))
        q_pos = k;
      qd++;
    } else if ((int)(kind == CDD_TOKEN_COLON) & (int)(qd > 0)) {
      qd--;
      if ((int)(qd == 0) & (int)(col_pos == e_excl))
        col_pos = k;
    } else if (qd == 0) {
      if ((int)(kind == CDD_TOKEN_ASSIGN) |
          (int)((nch == '=') && strchr("+-*/%&^|", ch) != NULL)) {
        has_assign = 1;
        k += (size_t)(nch == '=');
      } else if ((int)(nch == ch) & ((int)(ch == '&') | (int)(ch == '|'))) {
        has_and_or = 1;
        k++;
      } else if ((int)(kind == CDD_TOKEN_EQ) | (int)(kind == CDD_TOKEN_NEQ)) {
        has_rel_eq = 1;
      } else if ((int)(kind == CDD_TOKEN_LT) | (int)(kind == CDD_TOKEN_GT)) {
        if (nch == ch) {
          int sh_eq = (toks[k + 2].kind == CDD_TOKEN_ASSIGN);
          if (sh_eq)
            has_assign = 1;
          else
            has_arith_shift = 1;
          k += 1u + (size_t)sh_eq;
        } else {
          has_rel_eq = 1;
          k += (size_t)(nch == '=');
        }
      } else if ((int)(nch == ch) & ((int)(ch == '+') | (int)(ch == '-'))) {
        k++;
      } else if ((int)(ch == '^') | (int)(ch == '|')) {
        has_bit_op = 1;
      } else if (k > s && strchr("&+-*/%", ch) != NULL) {
        size_t pk = 0;
        enum cdd_token_kind_t pkk;
        int is_opnd;
        rc = c_low_prev_nz(toks, k, &pk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        pkk = toks[pk - 1].kind;
        is_opnd =
            ((int)(pkk == CDD_TOKEN_IDENTIFIER) |
             (int)(pkk == CDD_TOKEN_NUMBER) | (int)(pkk == CDD_TOKEN_CHAR) |
             (int)(pkk == CDD_TOKEN_STRING) | (int)(pkk == CDD_TOKEN_RPAREN) |
             (int)(pkk == CDD_TOKEN_RBRACKET));
        if (is_opnd) {
          if (ch == '&')
            has_bit_op = 1;
          else
            has_arith_shift = 1;
        }
      }
    }
  }

  if (last_comma < e_excl) {
    return c_low_expr_is_already_boolean(ctx, sc, toks, last_comma + 1, e_excl,
                                         out_skip);
  }
  if (col_pos < e_excl) {
    int sk_l = 0, sk_r = 0;
    rc =
        c_low_expr_is_already_boolean(ctx, sc, toks, q_pos + 1, col_pos, &sk_l);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_expr_is_already_boolean(ctx, sc, toks, col_pos + 1, e_excl,
                                       &sk_r);
    if (rc != CDD_C_SUCCESS)
      return rc;
    *out_skip = (sk_l & sk_r);
    return CDD_C_SUCCESS;
  }
  if (!has_assign) {
    if (has_and_or || (!has_bit_op && has_rel_eq))
      return CDD_C_SUCCESS;
    if (toks[s].start[0] == '!' && !(has_bit_op | has_rel_eq | has_arith_shift))
      return CDD_C_SUCCESS;
  }

  rc = cdd_cst_eval_tokens_type(ctx->sem_env, sc, &toks[s], e_excl - s,
                                CDD_CST_TYPE_MODE_RVALUE, ev_ty, sizeof(ev_ty),
                                &is_tn);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_is_bool_type_str(sc, ev_ty, &ev_bool);
  if (rc != CDD_C_SUCCESS || ev_bool)
    return rc;
  if (!ctx->is_legacy_c89 && strchr(ev_ty, '*') == NULL)
    return CDD_C_SUCCESS;

  *out_skip = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Wraps non-boolean rvalue span `toks[s..e_excl)` in `((<expr>) != 0)`.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] sc Active lexical scope.
 * @param[in] s Inclusive start token index.
 * @param[in] e_excl Exclusive end token index.
 * @param[in,out] io_mutated Set to 1 if `toks[s..e_excl)` was rewritten.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_normalize_bool_span(
    struct c_lowering_ctx_t *ctx, const cdd_cst_scope_t *sc, size_t s,
    size_t e_excl, int *io_mutated) {
  const cdd_token_t *toks = ctx->tree->base_tokens->tokens;
  int skip = 1;
  char *raw = NULL;
  struct c_low_strbuf_t sb;
  cdd_c_error_t rc;

  rc = c_low_next_nz(toks, s, e_excl, &s);
  if (rc != CDD_C_SUCCESS || s >= e_excl)
    return rc;
  rc = c_low_prev_nz(toks, e_excl, &e_excl);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = c_low_expr_is_already_boolean(ctx, sc, toks, s, e_excl, &skip);
  if (rc != CDD_C_SUCCESS || skip)
    return rc;

  rc = c_low_slice_text_dup(toks, s, e_excl, &raw);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memset(&sb, 0, sizeof(sb));
  rc = c_low_sb_append_n(&sb, 3, "((", raw, ") != 0)");
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(raw);
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  C_CDD_FREE(raw);
  rc = c_low_replace_span(ctx->tree, s, e_excl - 1, sb.data);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS)
    return rc;
  *io_mutated = 1;
  return CDD_C_SUCCESS;
}

/**
 * @brief Scans forward from `start` to find the exclusive end of a single
 * comma-separated argument or initializer item inside `( ... )` or `{ ... }`.
 *
 * @param[in] toks Base token array.
 * @param[in] start Inclusive item start index.
 * @param[in] limit Exclusive closing `)` or `}` index.
 * @param[out] out_end Exclusive end index (at `,` or `limit`).
 * @return CDD_C_SUCCESS or error code on fault injection.
 */
static NO_DISCARD cdd_c_error_t c_low_scan_comma_item(const cdd_token_t *toks,
                                                      size_t start,
                                                      size_t limit,
                                                      size_t *out_end) {
  size_t k = start;
  int d = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (k < limit) {
    enum cdd_token_kind_t tk = toks[k].kind;
    d += C_LOW_TOK_NEST_DELTA(tk);
    if (d == 0 && tk == CDD_TOKEN_COMMA)
      break;
    k++;
  }
  *out_end = k;
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `c_low_scan_comma_item`. */
#define c_low_scan_comma_item(toks, start, limit, out_end)                     \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                c_low_scan_comma_item((toks), (start), (limit), (out_end)))
#endif

/**
 * @brief Scans the unary cast-expression operand `toks[start..out_end)` of an
 * explicit `(_Bool)` / `(bool)` cast, respecting C unary/postfix precedence.
 *
 * @param[in] ctx Lowering context.
 * @param[in] sc Active lexical scope.
 * @param[in] toks Base token array.
 * @param[in] limit Exclusive token bound.
 * @param[in] start First token after closing `)` of `(bool)`.
 * @param[out] out_end Exclusive end token index of the cast operand.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_scan_cast_operand_end(
    const struct c_lowering_ctx_t *ctx, const cdd_cst_scope_t *sc,
    const cdd_token_t *toks, size_t limit, size_t start, size_t *out_end) {
  size_t k = start;
  cdd_c_error_t rc;
  *out_end = start;
  for (;;) {
    int is_sz = 0;
    enum cdd_token_kind_t kk;
    rc = c_low_next_nz(toks, k, limit, &k);
    if (rc != CDD_C_SUCCESS || k >= limit)
      return rc;
    kk = toks[k].kind;
    if (toks[k].length == 1 &&
        strchr("+-~*!&", (char)toks[k].start[0]) != NULL) {
      k++;
      continue;
    }
    rc = c_low_tok_eq(&toks[k], "sizeof", &is_sz);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_sz) {
      k++;
      continue;
    }
    if (kk == CDD_TOKEN_LPAREN) {
      size_t rp = 0;
      char cty[128];
      int is_tn = 0;
      rc = c_low_find_matching_delim(toks, k, limit, &rp);
      if (rc != CDD_C_SUCCESS || rp >= limit)
        return rc;
      if (rp == k + 1)
        return CDD_C_SUCCESS;
      rc = cdd_cst_eval_tokens_type(ctx->sem_env, sc, &toks[k + 1],
                                    rp - (k + 1), CDD_CST_TYPE_MODE_EXACT, cty,
                                    sizeof(cty), &is_tn);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_tn) {
        if (rp + 1 < limit && toks[rp + 1].kind == CDD_TOKEN_LBRACE) {
          size_t rb = 0;
          rc = c_low_find_matching_rbrace(toks, rp + 1, limit, &rb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          k = rb + 1;
          break;
        }
        k = rp + 1;
        continue;
      }
      k = rp + 1;
      break;
    }
    k += (size_t)((int)(kk == CDD_TOKEN_IDENTIFIER) |
                  (int)(kk == CDD_TOKEN_NUMBER) | (int)(kk == CDD_TOKEN_CHAR) |
                  (int)(kk == CDD_TOKEN_STRING));
    break;
  }

  for (;;) {
    size_t nx = 0;
    enum cdd_token_kind_t nk;
    rc = c_low_next_nz(toks, k, limit, &nx);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (nx >= limit)
      break;
    nk = toks[nx].kind;
    if ((int)(nk == CDD_TOKEN_LPAREN) | (int)(nk == CDD_TOKEN_LBRACKET)) {
      size_t md = 0;
      rc = c_low_find_matching_delim(toks, nx, limit, &md);
      if (rc != CDD_C_SUCCESS)
        return rc;
      k = md + 1;
      continue;
    }
    if (((int)(nk == CDD_TOKEN_DOT) | (int)(nk == CDD_TOKEN_ARROW)) &&
        nx + 1 < limit && toks[nx + 1].kind == CDD_TOKEN_IDENTIFIER) {
      k = nx + 2;
      continue;
    }
    if (((int)(nk == CDD_TOKEN_PLUS) | (int)(nk == CDD_TOKEN_MINUS)) &&
        nx + 1 < limit &&
        toks[nx].offset + toks[nx].length == toks[nx + 1].offset &&
        toks[nx].start[0] == toks[nx + 1].start[0]) {
      k = nx + 2;
      continue;
    }
    break;
  }
  *out_end = k;
  return CDD_C_SUCCESS;
}

/**
 * @brief Normalizes `_Bool` / `bool` member and element initializers inside an
 * aggregate or `bool[]` brace initializer `toks[lb..rb]`.
 *
 * @param[in,out] ctx Lowering context.
 * @param[in] sc Active lexical scope.
 * @param[in] init_ty Target struct/union or array C type string.
 * @param[in] arr_dims Number of `[...]` subscripts on the declarator.
 * @param[in] lb Opening `{` index.
 * @param[in] rb Matching `}` index.
 * @param[in,out] io_mutated Set to 1 if any member initializer was rewritten.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t c_low_norm_bool_brace_init(
    struct c_lowering_ctx_t *ctx, const cdd_cst_scope_t *sc,
    const char *init_ty, int arr_dims, size_t lb, size_t rb, int *io_mutated) {
  const cdd_token_t *toks = ctx->tree->base_tokens->tokens;
  int is_barr = 0;
  cdd_cst_symbol_t *agg_sym = NULL;
  int is_u = 0;
  size_t ek = lb + 1;
  cdd_c_error_t rc;

  rc = c_low_is_bool_array_type_str(sc, init_ty, arr_dims, &is_barr);
  if (rc != CDD_C_SUCCESS)
    return rc;
  if (is_barr) {
    while (ek < rb) {
      size_t ee = 0, vs = 0;
      rc = c_low_scan_comma_item(toks, ek, rb, &ee);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_next_nz(toks, ek, ee, &vs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (vs < ee && toks[vs].kind == CDD_TOKEN_LBRACKET) {
        size_t rbk = 0;
        rc = c_low_find_matching_delim(toks, vs, ee, &rbk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_next_nz(toks, rbk + 1, ee, &vs);
        if (rc != CDD_C_SUCCESS)
          return rc;
        vs += (size_t)(vs < ee && toks[vs].kind == CDD_TOKEN_ASSIGN);
      }
      rc = c_low_normalize_bool_span(ctx, sc, vs, ee, io_mutated);
      if (rc != CDD_C_SUCCESS)
        return rc;
      ek = (ee < rb) ? (ee + 1) : ee;
    }
    return CDD_C_SUCCESS;
  }

  rc = c_low_lookup_agg_sym(ctx, init_ty, &agg_sym, &is_u);
  if (rc != CDD_C_SUCCESS || !agg_sym || !agg_sym->fields)
    return rc;

  {
    const cdd_cst_field_info_t *cur_fi = agg_sym->fields;
    while (ek < rb) {
      size_t ee = 0, vs = 0;
      const cdd_cst_field_info_t *use_fi = NULL;
      rc = c_low_scan_comma_item(toks, ek, rb, &ee);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_next_nz(toks, ek, ee, &vs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (vs < ee && toks[vs].kind == CDD_TOKEN_DOT && vs + 2 < ee &&
          toks[vs + 1].kind == CDD_TOKEN_IDENTIFIER) {
        const cdd_cst_field_info_t *it;
        for (it = agg_sym->fields; it; it = it->next) {
          int eq_f = 0;
          rc = c_low_tok_eq(&toks[vs + 1], it->name, &eq_f);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (eq_f) {
            use_fi = it;
            cur_fi = is_u ? NULL : it->next;
            break;
          }
        }
        while (vs < ee && toks[vs].kind != CDD_TOKEN_ASSIGN)
          vs++;
        vs += (size_t)(vs < ee);
      } else if (vs < ee) {
        use_fi = cur_fi;
        if (cur_fi)
          cur_fi = is_u ? NULL : cur_fi->next;
      }
      rc = c_low_next_nz(toks, vs, ee, &vs);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (use_fi && vs < ee) {
        if (toks[vs].kind == CDD_TOKEN_LBRACE) {
          size_t srb = 0;
          rc = c_low_find_matching_rbrace(toks, vs, ee, &srb);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = c_low_norm_bool_brace_init(ctx, sc, use_fi->type_str, 0, vs, srb,
                                          io_mutated);
          if (rc != CDD_C_SUCCESS)
            return rc;
        } else {
          int f_bool = 0;
          rc = c_low_is_bool_type_str(sc, use_fi->type_str, &f_bool);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (f_bool) {
            rc = c_low_normalize_bool_span(ctx, sc, vs, ee, io_mutated);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
      ek = (ee < rb) ? (ee + 1) : ee;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Performs one pass of `_Bool` / `bool` pointer and wide-scalar
 * `((expr) != 0)` normalization across variable initializers, assignments,
 * `return expr;`, explicit `(_Bool)`/`(bool)` casts, `bool`-typed function
 * arguments, and struct/`bool[]` initializers.
 *
 * @param[in,out] ctx Lowering context.
 * @param[out] out_mutated Set to 1 if any rvalue was normalized.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
c_lower_bool_conversions_once(struct c_lowering_ctx_t *ctx, int *out_mutated) {
  static const char *const k_sz_ops[] = {"sizeof", "_Alignof", "__alignof",
                                         "__alignof__"};
  cdd_cst_tree_t *tree = ctx->tree;
  const cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  size_t i;
  int brace_d = 0;
  int ext_c_d = 0;
  int init_stack[32];
  int saw_eq_top = 0;
  int cur_fn_bool = 0;
  cdd_c_error_t rc;

  *out_mutated = 0;
  memset(init_stack, 0, sizeof(init_stack));

  for (i = 0; i < n; i++) {
    const cdd_token_t *t = &toks[i];
    int is_pp = 0;
    const cdd_cst_scope_t *sc = ctx->sem_env->global_scope;

    if (t->length == 0)
      continue;
    rc = c_low_is_pp_tok(t, &is_pp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (is_pp)
      continue;

    if (brace_d == 0) {
      if (t->kind == CDD_TOKEN_ASSIGN)
        saw_eq_top = 1;
      else if (t->kind == CDD_TOKEN_SEMICOLON)
        saw_eq_top = 0;
    }

    if (t->kind == CDD_TOKEN_LBRACE) {
      int is_init = (brace_d > 0 && init_stack[(brace_d - 1) & 31]);
      int arr_dims = 0;
      size_t pk = 0;
      char init_ty[160];
      init_ty[0] = '\0';
      rc = c_low_prev_nz(toks, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (brace_d == 0 && pk > 0 && toks[pk - 1].kind == CDD_TOKEN_STRING) {
        size_t epk = 0;
        rc = c_low_prev_nz(toks, pk - 1, &epk);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (epk > 0 && toks[epk - 1].length == 6 &&
            memcmp(toks[epk - 1].start, "extern", 6) == 0) {
          ext_c_d++;
          continue;
        }
      }
      if ((int)(!is_init) & (int)(pk > 0)) {
        enum cdd_token_kind_t pkk = toks[pk - 1].kind;
        rc = c_low_scope_at_tok(ctx, sc, i, &sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (pkk == CDD_TOKEN_ASSIGN) {
          size_t vk = 0;
          is_init = 1;
          rc = c_low_prev_nz(toks, pk - 1, &vk);
          if (rc != CDD_C_SUCCESS)
            return rc;
          while (vk > 0 && toks[vk - 1].kind == CDD_TOKEN_RBRACKET) {
            size_t lbk = vk - 1;
            int bd_k = 1;
            arr_dims++;
            while (bd_k > 0) {
              lbk--;
              bd_k -= C_LOW_TOK_NEST_DELTA(toks[lbk].kind);
            }
            rc = c_low_prev_nz(toks, lbk, &vk);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (vk > 0 && ((int)(toks[vk - 1].kind == CDD_TOKEN_IDENTIFIER) &
                         (int)(toks[vk - 1].length < 127))) {
            char vnm[128];
            cdd_cst_symbol_t *vsym = NULL;
            memcpy(vnm, toks[vk - 1].start, toks[vk - 1].length);
            vnm[toks[vk - 1].length] = '\0';
            rc =
                c_low_opt_scope_lookup(sc, vnm, CDD_CST_SYMBOL_VARIABLE, &vsym);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (vsym) {
              CDD_SNPRINTF(init_ty, sizeof(init_ty), "%s", vsym->type_str);
            }
          }
        } else if (pkk == CDD_TOKEN_RPAREN) {
          size_t lp_k = pk - 1;
          int pd_c = 1;
          while (lp_k > 0 && pd_c > 0) {
            lp_k--;
            pd_c -= C_LOW_TOK_NEST_DELTA(toks[lp_k].kind);
          }
          if (brace_d == 0 && !saw_eq_top) {
            size_t fpk = 0;
            cur_fn_bool = 0;
            rc = c_low_prev_nz(toks, lp_k, &fpk);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (fpk > 0 && ((int)(toks[fpk - 1].kind == CDD_TOKEN_IDENTIFIER) &
                            (int)(toks[fpk - 1].length < 127))) {
              char fnm[128];
              cdd_cst_symbol_t *fsym = NULL;
              memcpy(fnm, toks[fpk - 1].start, toks[fpk - 1].length);
              fnm[toks[fpk - 1].length] = '\0';
              rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, fnm,
                                          CDD_CST_SYMBOL_FUNCTION, &fsym);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (fsym) {
                rc = c_low_is_bool_type_str(ctx->sem_env->global_scope,
                                            fsym->type_str, &cur_fn_bool);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
          } else if (pk - 1 > lp_k + 1) {
            int is_tn = 0;
            rc = cdd_cst_eval_tokens_type(
                ctx->sem_env, sc, &toks[lp_k + 1], (pk - 1) - (lp_k + 1),
                CDD_CST_TYPE_MODE_EXACT, init_ty, sizeof(init_ty), &is_tn);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (is_tn)
              is_init = 1;
            else
              init_ty[0] = '\0';
          }
        }
      }
      init_stack[brace_d & 31] = is_init;
      if (init_ty[0] != '\0') {
        size_t rb_i = 0;
        rc = c_low_find_matching_rbrace(toks, i, n, &rb_i);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_norm_bool_brace_init(ctx, sc, init_ty, arr_dims, i, rb_i,
                                        out_mutated);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      brace_d++;
      continue;
    }

    if (t->kind == CDD_TOKEN_RBRACE) {
      if (brace_d == 0 && ext_c_d > 0) {
        ext_c_d--;
        continue;
      }
      brace_d -= (brace_d > 0);
      if (brace_d == 0) {
        cur_fn_bool = 0;
        saw_eq_top = 0;
      }
      continue;
    }

    /* Site 1 & 2: Variable initializers and scalar assignments (`=`) */
    if (t->kind == CDD_TOKEN_ASSIGN &&
        !(brace_d > 0 && init_stack[(brace_d - 1) & 31])) {
      size_t nx = 0;
      rc = c_low_next_nz(toks, i + 1, n, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (nx < n && toks[nx].kind != CDD_TOKEN_LBRACE) {
        size_t lhs_s = i;
        int pd_l = 0;
        int lhs_bool = 0;
        rc = c_low_scope_at_tok(ctx, sc, i, &sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        while (lhs_s > 0) {
          enum cdd_token_kind_t pk = toks[lhs_s - 1].kind;
          int dlt = C_LOW_TOK_NEST_DELTA(pk);
          if (dlt > 0 && pd_l == 0)
            break;
          pd_l -= dlt;
          if (dlt == 0 && pd_l == 0 &&
              ((int)(pk == CDD_TOKEN_SEMICOLON) | (int)(pk == CDD_TOKEN_COMMA) |
               (int)(pk == CDD_TOKEN_ASSIGN) | (int)(pk == CDD_TOKEN_COLON) |
               (int)(toks[lhs_s - 1].start[0] == '?'))) {
            break;
          }
          lhs_s--;
        }
        if (lhs_s < i) {
          char lty[160];
          int l_tn = 0;
          size_t eval_s = lhs_s;
          if (lhs_s + 1 < i && toks[i - 1].kind == CDD_TOKEN_IDENTIFIER &&
              !((int)(toks[i - 2].kind == CDD_TOKEN_DOT) |
                (int)(toks[i - 2].kind == CDD_TOKEN_ARROW) |
                (int)(toks[i - 2].kind == CDD_TOKEN_STAR))) {
            eval_s = i - 1;
          }
          rc = cdd_cst_eval_tokens_type(ctx->sem_env, sc, &toks[eval_s],
                                        i - eval_s, CDD_CST_TYPE_MODE_UNQUAL,
                                        lty, sizeof(lty), &l_tn);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!l_tn) {
            rc = c_low_is_bool_type_str(sc, lty, &lhs_bool);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (lhs_bool) {
            size_t rhs_e = nx;
            int pd_r = 0;
            int qd_r = 0;
            while (rhs_e < n) {
              enum cdd_token_kind_t rk = toks[rhs_e].kind;
              int dlt_r = C_LOW_TOK_NEST_DELTA(rk);
              if (dlt_r < 0 && pd_r == 0)
                break;
              pd_r += dlt_r;
              if (dlt_r == 0 && pd_r == 0) {
                if (toks[rhs_e].start[0] == '?') {
                  qd_r++;
                } else if (rk == CDD_TOKEN_COLON) {
                  if (qd_r == 0)
                    break;
                  qd_r--;
                } else if ((int)(rk == CDD_TOKEN_COMMA) |
                           (int)(rk == CDD_TOKEN_SEMICOLON)) {
                  break;
                }
              }
              rhs_e++;
            }
            rc = c_low_normalize_bool_span(ctx, sc, nx, rhs_e, out_mutated);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
      continue;
    }

    /* Site 3: `return expr;` inside `_Bool` / `bool` returning function */
    if (cur_fn_bool && t->kind == CDD_TOKEN_KEYWORD_RETURN) {
      size_t re = i + 1;
      int pd_ret = 0;
      rc = c_low_scope_at_tok(ctx, sc, i, &sc);
      if (rc != CDD_C_SUCCESS)
        return rc;
      while (re < n) {
        enum cdd_token_kind_t rk = toks[re].kind;
        pd_ret += C_LOW_TOK_NEST_DELTA(rk);
        if (pd_ret <= 0 && rk == CDD_TOKEN_SEMICOLON)
          break;
        re++;
      }
      rc = c_low_normalize_bool_span(ctx, sc, i + 1, re, out_mutated);
      if (rc != CDD_C_SUCCESS)
        return rc;
      continue;
    }

    /* Site 4: Explicit `(_Bool)expr` / `(bool)expr` casts */
    if (((int)(brace_d > 0) | saw_eq_top) && t->kind == CDD_TOKEN_LPAREN) {
      size_t rp = 0;
      size_t pk = 0;
      size_t si;
      int is_sz_op = 0;
      rc = c_low_prev_nz(toks, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      for (si = 0; !is_sz_op && si < sizeof(k_sz_ops) / sizeof(k_sz_ops[0]);
           si++) {
        rc = c_low_tok_eq(&toks[pk - 1], k_sz_ops[si], &is_sz_op);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (!is_sz_op) {
        rc = c_low_find_matching_delim(toks, i, n, &rp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (rp > i + 1 && rp + 1 < n && toks[rp + 1].kind != CDD_TOKEN_LBRACE) {
          char cty[128];
          int is_tn = 0;
          int c_bool = 0;
          rc = c_low_scope_at_tok(ctx, sc, i, &sc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = cdd_cst_eval_tokens_type(ctx->sem_env, sc, &toks[i + 1],
                                        rp - (i + 1), CDD_CST_TYPE_MODE_EXACT,
                                        cty, sizeof(cty), &is_tn);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (is_tn) {
            rc = c_low_is_bool_type_str(sc, cty, &c_bool);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (c_bool) {
              size_t op_e = 0;
              rc = c_low_scan_cast_operand_end(ctx, sc, toks, n, rp + 1, &op_e);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc =
                  c_low_normalize_bool_span(ctx, sc, rp + 1, op_e, out_mutated);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }
      }
      continue;
    }

    /* Site 5: `bool`-typed function call arguments */
    if (((int)(brace_d > 0) | saw_eq_top) &
        (int)(t->kind == CDD_TOKEN_IDENTIFIER) & (int)(t->length < 127)) {
      size_t nx = 0;
      size_t pk = 0;
      rc = c_low_next_nz(toks, i + 1, n, &nx);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_prev_nz(toks, i, &pk);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (nx < n && toks[nx].kind == CDD_TOKEN_LPAREN &&
          !((int)(toks[pk - 1].kind == CDD_TOKEN_DOT) |
            (int)(toks[pk - 1].kind == CDD_TOKEN_ARROW))) {
        char fnm[128];
        cdd_cst_symbol_t *fsym = NULL;
        rc = c_low_scope_at_tok(ctx, sc, i, &sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        memcpy(fnm, t->start, t->length);
        fnm[t->length] = '\0';
        rc = c_low_opt_scope_lookup(sc, fnm, CDD_CST_SYMBOL_FUNCTION, &fsym);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (fsym && fsym->fields) {
          size_t crp = 0;
          size_t ak;
          const cdd_cst_field_info_t *pfi = fsym->fields;
          rc = c_low_find_matching_delim(toks, nx, n, &crp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          ak = nx + 1;
          while (ak < crp && pfi) {
            size_t ae = 0;
            int p_bool = 0;
            rc = c_low_scan_comma_item(toks, ak, crp, &ae);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = c_low_is_bool_type_str(sc, pfi->type_str, &p_bool);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (p_bool) {
              size_t ak_nz = 0, ae_nz = 0;
              int is_pdecl = 0;
              rc = c_low_next_nz(toks, ak, ae, &ak_nz);
              if (rc != CDD_C_SUCCESS)
                return rc;
              rc = c_low_prev_nz(toks, ae, &ae_nz);
              if (rc != CDD_C_SUCCESS)
                return rc;
              if (ak_nz < ae_nz && toks[ak_nz].kind != CDD_TOKEN_LPAREN) {
                char pty[128];
                size_t p_len = (ae_nz > ak_nz + 1 &&
                                toks[ae_nz - 1].kind == CDD_TOKEN_IDENTIFIER)
                                   ? ((ae_nz - 1) - ak_nz)
                                   : (ae_nz - ak_nz);
                rc = cdd_cst_eval_tokens_type(ctx->sem_env, sc, &toks[ak_nz],
                                              p_len, CDD_CST_TYPE_MODE_EXACT,
                                              pty, sizeof(pty), &is_pdecl);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
              if (!is_pdecl) {
                rc = c_low_normalize_bool_span(ctx, sc, ak, ae, out_mutated);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
            ak = (ae < crp) ? (ae + 1) : ae;
            pfi = pfi->next;
          }
        }
      }
    }
  }

  return CDD_C_SUCCESS;
}

/*
 * @brief Runs `_Bool` / `bool` rvalue conversion normalization passes (up to 4
 * fixed-point iterations for nested calls/casts) and detects bare C23
 * `bool` / `true` / `false` usage on C89 profiles requiring the `<stdbool.h>`
 * fallback shim.
 *
 * @param[in,out] ctx Lowering context.
 * @return CDD_C_SUCCESS or error code.
 */
NO_DISCARD cdd_c_error_t
c_lower_bool_conversions(struct c_lowering_ctx_t *ctx) {
  int iter = 0;
  int mutated = 0;
  int has_bool = 0;
  cdd_c_error_t rc;

  if (!ctx->is_msvc && !ctx->is_legacy_c89)
    return CDD_C_SUCCESS;
  rc = c_low_tu_mentions_bool(ctx, &has_bool);
  if (rc != CDD_C_SUCCESS || !has_bool)
    return rc;

  do {
    mutated = 0;
    rc = c_lower_bool_conversions_once(ctx, &mutated);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (mutated) {
      rc = cdd_cst_reparse_in_place(ctx->tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
      rc = c_low_refresh_anon_sem_env(ctx);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    iter++;
  } while (mutated && iter < 4);

  if (ctx->is_legacy_c89) {
    const cdd_token_t *toks = ctx->tree->base_tokens->tokens;
    size_t n = ctx->tree->base_tokens->size;
    size_t i;
    int saw_bool_kw = 0;
    int has_bool_def = 0;
    cdd_cst_symbol_t *btd = NULL;
    cdd_cst_symbol_t *bvar = NULL;
    rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, "bool",
                                CDD_CST_SYMBOL_TYPEDEF, &btd);
    if (rc != CDD_C_SUCCESS)
      return rc;
    rc = c_low_opt_scope_lookup(ctx->sem_env->global_scope, "bool",
                                CDD_CST_SYMBOL_VARIABLE, &bvar);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if ((int)(btd != NULL) | (int)(bvar != NULL))
      has_bool_def = 1;
    for (i = 0; !has_bool_def && i < n; i++) {
      const cdd_token_t *tk = &toks[i];
      if (tk->kind == CDD_TOKEN_PREPROC_INCLUDE) {
        rc = c_low_tok_contains(tk, "stdbool.h", &has_bool_def);
        if (rc != CDD_C_SUCCESS)
          return rc;
      } else if ((int)(tk->kind == CDD_TOKEN_PREPROC_DEFINE) |
                 (int)(tk->kind == CDD_TOKEN_OTHER)) {
        int has_sb_guard = 0;
        int has_def_b = 0;
        rc = c_low_tok_contains(tk, "__bool_true_false_are_defined",
                                &has_sb_guard);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = c_low_tok_contains(tk, "define bool", &has_def_b);
        if (rc != CDD_C_SUCCESS)
          return rc;
        has_bool_def = (has_sb_guard | has_def_b);
      } else if (tk->kind == CDD_TOKEN_IDENTIFIER) {
        if ((tk->length == 4 && memcmp(tk->start, "true", 4) == 0) ||
            (tk->length == 5 && memcmp(tk->start, "false", 5) == 0)) {
          saw_bool_kw = 1;
        } else if (tk->length == 4 && memcmp(tk->start, "bool", 4) == 0) {
          size_t nx = 0;
          rc = c_low_next_nz(toks, i + 1, n, &nx);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (nx < n && ((int)(toks[nx].kind == CDD_TOKEN_IDENTIFIER) |
                         (int)(toks[nx].kind == CDD_TOKEN_STAR) |
                         (int)(toks[nx].kind == CDD_TOKEN_RPAREN))) {
            saw_bool_kw = 1;
          } else {
            has_bool_def = 1;
          }
        }
      }
    }
    if (saw_bool_kw & (int)(!has_bool_def))
      ctx->used_stdbool_shim = 1;
  }

  return CDD_C_SUCCESS;
}
