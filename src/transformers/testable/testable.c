/**
 * @file testable.c
 * @brief Re-entrant testable-build CST pass (`CDD_PASS_TESTABLE`): NULL-pointer
 * cleanup parameter guarding, allocator lifecycle tracking, CST call-site
 * interception with `extern` forward prototypes, and pass driver.
 */

/* clang-format off */
#include "transformers/testable/testable_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `testable.c`. */
#define C_LOW_FILE_SALT 0x500000
#endif

/**
 * @brief Built-in standard C / POSIX library prototype template for
 * `--hook-calls` forward `extern` declaration synthesis.
 */
struct tst_crt_proto_t {
  const char *orig_name; /**< Standard C or POSIX function identifier */
  const char *ret_type;  /**< Exact C89 return type prefix */
  const char *params;    /**< Exact C89 parameter list including `(...)` */
  int is_noreturn;       /**< 1 if function never returns (`exit`, `abort`) */
};

/** @brief Canonical C89 / POSIX CRT signatures for `--hook-calls`. */
static const struct tst_crt_proto_t k_tst_crt_protos[] = {
    {"exit", "void", "(int)", 1},
    {"_exit", "void", "(int)", 1},
    {"_Exit", "void", "(int)", 1},
    {"abort", "void", "(void)", 1},
    {"fwrite", "size_t", "(const void *, size_t, size_t, FILE *)", 0},
    {"fwrite_unlocked", "size_t", "(const void *, size_t, size_t, FILE *)", 0},
    {"fread", "size_t", "(void *, size_t, size_t, FILE *)", 0},
    {"fread_unlocked", "size_t", "(void *, size_t, size_t, FILE *)", 0},
    {"fflush", "int", "(FILE *)", 0},
    {"fflush_unlocked", "int", "(FILE *)", 0},
    {"ferror", "int", "(FILE *)", 0},
    {"ferror_unlocked", "int", "(FILE *)", 0},
    {"feof", "int", "(FILE *)", 0},
    {"feof_unlocked", "int", "(FILE *)", 0},
    {"fclose", "int", "(FILE *)", 0},
    {"fgetc", "int", "(FILE *)", 0},
    {"getc", "int", "(FILE *)", 0},
    {"fputc", "int", "(int, FILE *)", 0},
    {"putc", "int", "(int, FILE *)", 0},
    {"fputs", "int", "(const char *, FILE *)", 0},
    {"fgets", "char *", "(char *, int, FILE *)", 0},
    {"fopen", "FILE *", "(const char *, const char *)", 0},
    {"freopen", "FILE *", "(const char *, const char *, FILE *)", 0},
    {"fdopen", "FILE *", "(int, const char *)", 0},
    {"_fdopen", "FILE *", "(int, const char *)", 0},
    {"popen", "FILE *", "(const char *, const char *)", 0},
    {"_popen", "FILE *", "(const char *, const char *)", 0},
    {"pclose", "int", "(FILE *)", 0},
    {"_pclose", "int", "(FILE *)", 0},
    {"fileno", "int", "(FILE *)", 0},
    {"_fileno", "int", "(FILE *)", 0},
    {"mkostemp", "int", "(char *, int)", 0},
    {"mkstemp", "int", "(char *)", 0},
    {"rename", "int", "(const char *, const char *)", 0},
    {"remove", "int", "(const char *)", 0},
    {"unlink", "int", "(const char *)", 0},
    {"_unlink", "int", "(const char *)", 0},
    {"puts", "int", "(const char *)", 0},
    {"system", "int", "(const char *)", 0},
    {"mbrtowc", "size_t", "(wchar_t *, const char *, size_t, mbstate_t *)", 0},
    {"wcrtomb", "size_t", "(char *, wchar_t, mbstate_t *)", 0},
    {"isatty", "int", "(int)", 0},
    {"_isatty", "int", "(int)", 0},
    {"close", "int", "(int)", 0},
    {"_close", "int", "(int)", 0},
    {"dup", "int", "(int)", 0},
    {"_dup", "int", "(int)", 0},
    {"dup2", "int", "(int, int)", 0},
    {"_dup2", "int", "(int, int)", 0},
    {"malloc", "void *", "(size_t)", 0},
    {"calloc", "void *", "(size_t, size_t)", 0},
    {"realloc", "void *", "(void *, size_t)", 0},
    {"free", "void", "(void *)", 0},
    {"strdup", "char *", "(const char *)", 0},
    {"_strdup", "char *", "(const char *)", 0},
    {"getenv", "char *", "(const char *)", 0}};

/**
 * @brief Checks if token range `toks[s..e_excl)` is a C89 local variable or
 * `typedef` declaration statement (as opposed to an executable statement).
 *
 * @param[in] toks Base token array.
 * @param[in] s Inclusive start index of statement.
 * @param[in] e_excl Exclusive end index of statement.
 * @param[out] out_is_decl Receives 1 if `toks[s..e_excl)` is a declaration.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t tst_stmt_is_local_decl(const cdd_token_t *toks,
                                                       size_t s, size_t e_excl,
                                                       int *out_is_decl) {
  size_t k;
  unsigned int fl = 0u;
  int is_uid = 0;
  cdd_c_error_t rc;

  rc = c_low_next_code_tok(toks, s, e_excl, &k);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  rc = cdd_tst_tok_kw_flags(&toks[k], &fl);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (fl & TST_KW_CTRL) {
    *out_is_decl = 0;
    return CDD_C_SUCCESS;
  }
  if (fl & (TST_KW_TYPEDEF | TST_KW_EXTERN | TST_KW_STATIC | TST_KW_CONST |
            TST_KW_MOD | TST_KW_STRUCT_UNION | TST_KW_ENUM | TST_KW_VOID |
            TST_KW_ARITH)) {
    *out_is_decl = 1;
    return CDD_C_SUCCESS;
  }
  rc = cdd_tst_is_user_ident(&toks[k], &is_uid);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  if (is_uid) {
    size_t nx;
    int nx_uid = 0;
    rc = c_low_next_code_tok(toks, k + 1u, e_excl, &nx);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = cdd_tst_is_user_ident(&toks[nx], &nx_uid);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (nx_uid) {
      *out_is_decl = 1;
      return CDD_C_SUCCESS;
    }
    if (toks[nx].kind == CDD_TOKEN_STAR) {
      size_t after_star = nx + 1u;
      int star_uid = 0;
      while ((TST_IS_SKIP_TOK(&toks[after_star]) |
              (toks[after_star].kind == CDD_TOKEN_STAR)) != 0) {
        after_star++;
      }
      rc = cdd_tst_is_user_ident(&toks[after_star], &star_uid);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if (star_uid) {
        size_t after_id;
        rc = c_low_next_code_tok(toks, after_star + 1u, e_excl, &after_id);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        if (((toks[after_id].kind == CDD_TOKEN_SEMICOLON) |
             (toks[after_id].kind == CDD_TOKEN_ASSIGN) |
             (toks[after_id].kind == CDD_TOKEN_COMMA) |
             (toks[after_id].kind == CDD_TOKEN_LBRACKET)) != 0) {
          *out_is_decl = 1;
          return CDD_C_SUCCESS;
        }
      }
    }
  }
  *out_is_decl = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Wraps pointer-dereferencing executable statements inside functions
 * listed in `config->null_guard_fns` (`--null-guard-fn=<fn_name>`) in
 * `if (<ptr_param> != 0) { ... }` guards while preserving leading C89 local
 * declarations and parameter-independent cleanup statements.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] config Transformation configuration.
 * @return CDD_C_SUCCESS or error code on OOM/reparse failure.
 */
static NO_DISCARD cdd_c_error_t testable_apply_null_guards(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  cdd_token_t *toks;
  size_t ntoks;
  size_t i = 0u;
  int changed = 0;
  cdd_c_error_t rc;

  if (config->num_null_guard_fns == 0u) {
    return CDD_C_SUCCESS;
  }

  toks = tree->base_tokens->tokens;
  ntoks = tree->base_tokens->size;

  while (i < ntoks) {
    int is_fn = 0;
    size_t fn_name_idx = (size_t)-1;
    size_t lp = (size_t)-1;
    size_t rp = (size_t)-1;
    size_t body_lb = (size_t)-1;
    size_t end_incl = i;

    rc = c_low_next_code_tok(toks, i, ntoks, &i);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (i >= ntoks) {
      break;
    }

    rc = cdd_tst_scan_top_item(toks, ntoks, i, &is_fn, &fn_name_idx, &lp, &rp,
                               &body_lb, &end_incl);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }

    if (is_fn) {
      size_t gi;
      int match_fn = 0;
      for (gi = 0u; gi < config->num_null_guard_fns; gi++) {
        if (TST_TOK_EQ(&toks[fn_name_idx], config->null_guard_fns[gi])) {
          match_fn = 1;
          break;
        }
      }

      if (match_fn) {
        size_t ptr_params[16];
        size_t num_ptr_params = 0u;
        size_t pcur = lp + 1u;
        int is_void_ret = 0;
        size_t hscan;

        for (hscan = i; hscan < fn_name_idx; hscan++) {
          if (TST_IS_SKIP_TOK(&toks[hscan])) {
            continue;
          }
          if (toks[hscan].kind == CDD_TOKEN_STAR) {
            is_void_ret = 0;
          } else if (TST_TOK_EQ(&toks[hscan], "void")) {
            is_void_ret = 1;
          }
        }

        while (pcur < rp && num_ptr_params < 16u) {
          size_t pend = rp;
          unsigned int pfl = 0u;
          int ptd = 0;
          size_t putag = (size_t)-1;
          size_t pspec_end = pcur;
          size_t pvar = (size_t)-1;
          int pfn = 0;
          int parr = 0;
          size_t pptrs = 0u;
          int ptc = 0;

          rc = c_low_scan_init_item_end(toks, pcur, rp, 0, &pend);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          rc = cdd_tst_scan_decl_specs(toks, pcur, pend, &pfl, &ptd, &putag,
                                       &pspec_end);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          if (pspec_end < pend) {
            rc = cdd_tst_analyze_declarator(toks, pspec_end, pend, 0, &pvar,
                                            &pfn, &parr, &pptrs, &ptc);
            if (rc != CDD_C_SUCCESS) {
              return rc;
            }
            if (pvar != (size_t)-1 && (pptrs > 0u || parr)) {
              ptr_params[num_ptr_params++] = pvar;
            }
          }
          pcur = (pend < rp) ? (pend + 1u) : rp;
        }

        if (num_ptr_params > 0u) {
          size_t scur = body_lb + 1u;
          int past_decls = 0;
          int wrapped_return = 0;

          while (scur < end_incl) {
            size_t send;
            int is_decl = 0;
            int stmt_has_return = 0;
            unsigned int used_mask = 0u;
            size_t t;

            rc = c_low_next_code_tok(toks, scur, end_incl, &scur);
            if (rc != CDD_C_SUCCESS) {
              return rc;
            }
            if (scur >= end_incl) {
              break;
            }

            rc = c_low_find_stmt_end(toks, scur, end_incl, &send);
            if (rc != CDD_C_SUCCESS) {
              return rc;
            }

            if (!past_decls) {
              rc = tst_stmt_is_local_decl(toks, scur, send, &is_decl);
              if (rc != CDD_C_SUCCESS) {
                return rc;
              }
              if (is_decl) {
                scur = send;
                continue;
              }
              past_decls = 1;
            }

            {
              int already_guarded = 0;
              if (TST_TOK_EQ(&toks[scur], "if")) {
                size_t if_lp;
                size_t c1;
                size_t pi;
                rc = c_low_next_code_tok(toks, scur + 1u, send, &if_lp);
                if (rc != CDD_C_SUCCESS) {
                  return rc;
                }
                rc = c_low_next_code_tok(toks, if_lp + 1u, send, &c1);
                if (rc != CDD_C_SUCCESS) {
                  return rc;
                }
                if (TST_TOK_EQ(&toks[c1], "!")) {
                  rc = c_low_next_code_tok(toks, c1 + 1u, send, &c1);
                  if (rc != CDD_C_SUCCESS) {
                    return rc;
                  }
                }
                for (pi = 0u; pi < num_ptr_params; pi++) {
                  if (cdd_tst_tok_tok_cmp(&toks[c1], &toks[ptr_params[pi]]) ==
                      0) {
                    size_t c2;
                    rc = c_low_next_code_tok(toks, c1 + 1u, send, &c2);
                    if (rc != CDD_C_SUCCESS) {
                      return rc;
                    }
                    if (((toks[c2].kind == CDD_TOKEN_RPAREN) |
                         (toks[c2].kind == CDD_TOKEN_EQ) |
                         (toks[c2].kind == CDD_TOKEN_NEQ) |
                         TST_TOK_EQ(&toks[c2], "&&") |
                         TST_TOK_EQ(&toks[c2], "||")) != 0) {
                      already_guarded = 1;
                    }
                  }
                }
              }

              if (!already_guarded) {
                for (t = scur; t < send; t++) {
                  size_t pi;
                  if (TST_IS_SKIP_TOK(&toks[t])) {
                    continue;
                  }
                  if (TST_TOK_EQ(&toks[t], "return")) {
                    stmt_has_return = 1;
                  }
                  for (pi = 0u; pi < num_ptr_params; pi++) {
                    if (cdd_tst_tok_tok_cmp(&toks[t], &toks[ptr_params[pi]]) ==
                        0) {
                      size_t pv;
                      rc = c_low_prev_nz(toks, t, &pv);
                      if (rc != CDD_C_SUCCESS) {
                        return rc;
                      }
                      if ((toks[pv - 1u].kind == CDD_TOKEN_DOT) |
                          (toks[pv - 1u].kind == CDD_TOKEN_ARROW)) {
                        continue;
                      }
                      used_mask |= (1u << pi);
                    }
                  }
                }
              }
            }

            if (used_mask != 0u) {
              struct c_low_strbuf_t gsb;
              size_t pi;
              int first_c = 1;
              size_t last_t;
              wrapped_return |= stmt_has_return;
              rc = c_low_prev_nz(toks, send, &last_t);
              if (rc != CDD_C_SUCCESS) {
                return rc;
              }
              last_t -= 1u;

              memset(&gsb, 0, sizeof(gsb));
              rc = c_low_sb_append(&gsb, "if (");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
              }
              for (pi = 0u; pi < num_ptr_params; pi++) {
                if (used_mask & (1u << pi)) {
                  if (!first_c) {
                    rc = c_low_sb_append(&gsb, " && ");
                    if (rc != CDD_C_SUCCESS) {
                      return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
                    }
                  }
                  rc = c_low_sb_append_len(
                      &gsb, (const char *)toks[ptr_params[pi]].start,
                      toks[ptr_params[pi]].length);
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
                  }
                  rc = c_low_sb_append(&gsb, " != 0");
                  if (rc != CDD_C_SUCCESS) {
                    return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
                  }
                  first_c = 0;
                }
              }
              rc = c_low_sb_append(&gsb, ") { ");
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
              }
              rc = c_low_prepend_tok(tree, &toks[scur], gsb.data);
              if (rc != CDD_C_SUCCESS) {
                return cdd_c_keep_err(rc, c_low_sb_free(&gsb));
              }
              rc = c_low_sb_free(&gsb);
              if (rc != CDD_C_SUCCESS) {
                return rc;
              }
              rc = c_low_append_tok(tree, &toks[last_t], " }");
              if (rc != CDD_C_SUCCESS) {
                return rc;
              }
              changed = 1;
            }
            scur = send;
          }

          if (!is_void_ret && wrapped_return) {
            rc = c_low_prepend_tok(tree, &toks[end_incl], " return 0; ");
            if (rc != CDD_C_SUCCESS) {
              return rc;
            }
            changed = 1;
          }
        }
      }
    }
    i = end_incl + 1u;
  }

  if (changed) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether the first argument of a call starting at `lp_idx`
 * (`(` token, matching `rp_idx`) contains identifier `target_ident`.
 *
 * @param[in] toks Base token array.
 * @param[in] lp_idx Index of call's opening `(`.
 * @param[in] rp_idx Index of call's matching `)`.
 * @param[in] target_ident Target object identifier (e.g. `"obs"`).
 * @param[out] out_matches Receives 1 if first argument references
 * `target_ident`.
 * @return CDD_C_SUCCESS or fault-injection error.
 */
static NO_DISCARD cdd_c_error_t
tst_first_arg_has_ident(const cdd_token_t *toks, size_t lp_idx, size_t rp_idx,
                        const char *target_ident, int *out_matches) {
  size_t arg0_end = rp_idx;
  size_t k;
  cdd_c_error_t rc;

  rc = c_low_scan_init_item_end(toks, lp_idx + 1u, rp_idx, 0, &arg0_end);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  for (k = lp_idx + 1u; k < arg0_end; k++) {
    if (!TST_IS_SKIP_TOK(&toks[k]) && TST_TOK_EQ(&toks[k], target_ident)) {
      *out_matches = 1;
      return CDD_C_SUCCESS;
    }
  }
  *out_matches = 0;
  return CDD_C_SUCCESS;
}

/**
 * @brief Applies `--track-lifecycle=<init_fn>:<free_fn>:<arg_ident>` guards
 * across `tree`, injecting per-TU `static int __cdd_live_<ident> = 0;` flags
 * and recording canonical `<free_fn>(...)` calls in `io_drains` for TU reset
 * functions.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] config Transformation configuration.
 * @param[in,out] io_drains Dynamic vector of captured lifecycle teardown calls.
 * @param[in,out] io_num_drains Number of entries in `*io_drains`.
 * @return CDD_C_SUCCESS or error code on OOM/reparse failure.
 */
static NO_DISCARD cdd_c_error_t testable_apply_lifecycle(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    struct tst_live_drain_t **io_drains, size_t *io_num_drains) {
  size_t si;
  cdd_c_error_t rc;

  if (config->num_lifecycle_specs == 0u) {
    return CDD_C_SUCCESS;
  }

  for (si = 0u; si < config->num_lifecycle_specs; si++) {
    const cdd_lifecycle_spec_t *sp = &config->lifecycle_specs[si];
    cdd_token_t *toks = tree->base_tokens->tokens;
    size_t ntoks = tree->base_tokens->size;
    size_t first_fn_tok = (size_t)-1;
    size_t i = 0u;
    int spec_matched = 0;
    char *captured_free = NULL;

    if (((!sp->init_fn) | (!sp->free_fn) | (!sp->arg_ident)) != 0) {
      continue;
    }

    while (i < ntoks) {
      int is_fn = 0;
      size_t fn_name_idx = (size_t)-1;
      size_t lp = (size_t)-1;
      size_t rp = (size_t)-1;
      size_t body_lb = (size_t)-1;
      size_t end_incl = i;

      rc = c_low_next_code_tok(toks, i, ntoks, &i);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(captured_free);
        return rc;
      }
      if (i >= ntoks) {
        break;
      }

      rc = cdd_tst_scan_top_item(toks, ntoks, i, &is_fn, &fn_name_idx, &lp, &rp,
                                 &body_lb, &end_incl);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(captured_free);
        return rc;
      }

      if (is_fn) {
        size_t k;
        if (first_fn_tok == (size_t)-1) {
          first_fn_tok = i;
        }
        for (k = body_lb + 1u; k < end_incl; k++) {
          int is_init;
          int is_free;
          size_t call_lp;
          size_t call_rp;
          size_t prev_t;
          int arg_ok = 0;

          if (TST_IS_SKIP_TOK(&toks[k])) {
            continue;
          }
          is_init = TST_TOK_EQ(&toks[k], sp->init_fn) ? 1 : 0;
          is_free = (!is_init && TST_TOK_EQ(&toks[k], sp->free_fn)) ? 1 : 0;
          if (!is_init && !is_free) {
            continue;
          }

          rc = c_low_prev_nz(toks, k, &prev_t);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(captured_free);
            return rc;
          }
          if ((toks[prev_t - 1u].kind == CDD_TOKEN_DOT) |
              (toks[prev_t - 1u].kind == CDD_TOKEN_ARROW)) {
            continue;
          }

          rc = c_low_next_code_tok(toks, k + 1u, end_incl, &call_lp);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(captured_free);
            return rc;
          }
          if (toks[call_lp].kind != CDD_TOKEN_LPAREN) {
            continue;
          }

          rc = c_low_find_matching_delim(toks, call_lp, end_incl, &call_rp);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(captured_free);
            return rc;
          }

          rc = tst_first_arg_has_ident(toks, call_lp, call_rp, sp->arg_ident,
                                       &arg_ok);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(captured_free);
            return rc;
          }
          if (!arg_ok) {
            continue;
          }

          {
            char *orig_call = NULL;
            struct c_low_strbuf_t rsb;
            size_t after_rp;
            int is_stmt_ctx = 0;

            rc = c_low_slice_text_dup(toks, k, call_rp + 1u, &orig_call);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(captured_free);
              return rc;
            }
            if (is_free && !captured_free) {
              rc =
                  cdd_tst_strndup(orig_call, strlen(orig_call), &captured_free);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(orig_call);
                return rc;
              }
            }

            rc = c_low_next_code_tok(toks, call_rp + 1u, end_incl, &after_rp);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(orig_call);
              C_CDD_FREE(captured_free);
              return rc;
            }
            if (toks[after_rp].kind == CDD_TOKEN_SEMICOLON &&
                (((toks[prev_t - 1u].kind == CDD_TOKEN_LBRACE) |
                  (toks[prev_t - 1u].kind == CDD_TOKEN_RBRACE) |
                  (toks[prev_t - 1u].kind == CDD_TOKEN_SEMICOLON) |
                  (toks[prev_t - 1u].kind == CDD_TOKEN_COLON) |
                  (toks[prev_t - 1u].kind == CDD_TOKEN_RPAREN) |
                  TST_TOK_EQ(&toks[prev_t - 1u], "else") |
                  TST_TOK_EQ(&toks[prev_t - 1u], "do")) != 0)) {
              is_stmt_ctx = 1;
            }

            memset(&rsb, 0, sizeof(rsb));
            if (is_init) {
              rc = c_low_sb_append_n(
                  &rsb, 5u, is_stmt_ctx ? "{ __cdd_live_" : "((__cdd_live_",
                  sp->arg_ident, is_stmt_ctx ? " = 1; " : " = 1), ", orig_call,
                  is_stmt_ctx ? "; }" : ")");
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(orig_call);
                C_CDD_FREE(captured_free);
                return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
              }
            } else {
              rc = c_low_sb_append_n(
                  &rsb, 7u, is_stmt_ctx ? "{ if (__cdd_live_" : "(__cdd_live_",
                  sp->arg_ident,
                  is_stmt_ctx ? ") { __cdd_live_" : " ? ((__cdd_live_",
                  sp->arg_ident, is_stmt_ctx ? " = 0; " : " = 0), ", orig_call,
                  is_stmt_ctx ? "; } }" : ") : 0)");
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(orig_call);
                C_CDD_FREE(captured_free);
                return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
              }
            }
            C_CDD_FREE(orig_call);

            rc = c_low_replace_span(tree, k, is_stmt_ctx ? after_rp : call_rp,
                                    rsb.data);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(captured_free);
              return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
            }
            rc = c_low_sb_free(&rsb);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(captured_free);
              return rc;
            }
            spec_matched = 1;
            k = is_stmt_ctx ? after_rp : call_rp;
          }
        }
      }
      i = end_incl + 1u;
    }

    if (spec_matched) {
      struct c_low_strbuf_t fsb;
      memset(&fsb, 0, sizeof(fsb));
      rc = c_low_sb_append_n(&fsb, 3u, "static int __cdd_live_", sp->arg_ident,
                             " = 0;\n");
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(captured_free);
        return cdd_c_keep_err(rc, c_low_sb_free(&fsb));
      }
      rc = c_low_prepend_tok(tree, &toks[first_fn_tok], fsb.data);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(captured_free);
        return cdd_c_keep_err(rc, c_low_sb_free(&fsb));
      }
      rc = c_low_sb_free(&fsb);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(captured_free);
        return rc;
      }

      if (captured_free) {
        struct tst_live_drain_t *nd = (struct tst_live_drain_t *)C_CDD_REALLOC(
            *io_drains,
            (*io_num_drains + 1u) * sizeof(struct tst_live_drain_t));
        char *id_dup = NULL;
        if (!nd) {
          C_CDD_FREE(captured_free);
          return CDD_C_ERROR_MEMORY;
        }
        *io_drains = nd;
        rc = cdd_tst_strndup(sp->arg_ident, strlen(sp->arg_ident), &id_dup);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(captured_free);
          return rc;
        }
        nd[*io_num_drains].arg_ident = id_dup;
        nd[*io_num_drains].free_call = captured_free;
        *io_num_drains += 1u;
        captured_free = NULL;
      }
    }
    C_CDD_FREE(captured_free);

    if (spec_matched) {
      rc = cdd_cst_reparse_in_place(tree);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
    }
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Searches `toks[0..ntoks)` at `brace_depth == 0` for a prototype or
 * function definition of `fn_name`, extracting its clean return-type text and
 * `(params)` text when present.
 *
 * @param[in] toks Base token array.
 * @param[in] ntoks Total token count.
 * @param[in] fn_name Target function identifier.
 * @param[out] out_found Receives 1 if prototype or definition found, else 0.
 * @param[out] out_ret Receives heap return-type string when found (or NULL).
 * @param[out] out_params Receives heap `(params)` string when found (or NULL).
 * @return CDD_C_SUCCESS or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t
tst_find_tu_fn_proto(const cdd_token_t *toks, size_t ntoks, const char *fn_name,
                     int *out_found, char **out_ret, char **out_params) {
  size_t i = 0u;
  cdd_c_error_t rc;

  *out_found = 0;
  *out_ret = NULL;
  *out_params = NULL;

  while (i < ntoks) {
    int is_fn = 0;
    size_t fn_idx = (size_t)-1;
    size_t lp = (size_t)-1;
    size_t rp = (size_t)-1;
    size_t body_lb = (size_t)-1;
    size_t end_incl = i;

    rc = c_low_next_code_tok(toks, i, ntoks, &i);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    if (i >= ntoks) {
      break;
    }

    rc = cdd_tst_scan_top_item(toks, ntoks, i, &is_fn, &fn_idx, &lp, &rp,
                               &body_lb, &end_incl);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }

    if (!is_fn) {
      unsigned int sp_fl = 0u;
      int has_td = 0;
      size_t utag = (size_t)-1;
      size_t specs_end = i;
      rc = cdd_tst_scan_decl_specs(toks, i, end_incl, &sp_fl, &has_td, &utag,
                                   &specs_end);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
      if ((sp_fl & TST_KW_TYPEDEF) == 0u && specs_end < end_incl) {
        size_t pvar = (size_t)-1;
        int pfn = 0;
        int parr = 0;
        size_t pptrs = 0u;
        int ptc = 0;
        rc = cdd_tst_analyze_declarator(toks, specs_end, end_incl, 0, &pvar,
                                        &pfn, &parr, &pptrs, &ptc);
        if (rc != CDD_C_SUCCESS) {
          return rc;
        }
        if (pfn && TST_TOK_EQ(&toks[pvar], fn_name)) {
          size_t plp;
          size_t prp;
          rc = c_low_next_code_tok(toks, pvar + 1u, end_incl, &plp);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          rc = c_low_find_matching_delim(toks, plp, end_incl, &prp);
          if (rc != CDD_C_SUCCESS) {
            return rc;
          }
          fn_idx = pvar;
          lp = plp;
          rp = prp;
        }
      }
    }

    if (fn_idx != (size_t)-1 && TST_TOK_EQ(&toks[fn_idx], fn_name)) {
      struct c_low_strbuf_t rsb;
      size_t k;
      int need_sp = 0;
      memset(&rsb, 0, sizeof(rsb));
      for (k = i; k < fn_idx; k++) {
        unsigned int fl = 0u;
        if (TST_IS_SKIP_TOK(&toks[k])) {
          continue;
        }
        rc = cdd_tst_tok_kw_flags(&toks[k], &fl);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
        }
        if (fl & TST_KW_ATTR) {
          size_t nx;
          rc = c_low_next_code_tok(toks, k + 1u, fn_idx, &nx);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
          }
          if (toks[nx].kind == CDD_TOKEN_LPAREN) {
            size_t arp;
            rc = c_low_find_matching_delim(toks, nx, fn_idx, &arp);
            if (rc != CDD_C_SUCCESS) {
              return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
            }
            k = arp;
            continue;
          }
        }
        if (fl & (TST_KW_STATIC | TST_KW_EXTERN)) {
          continue;
        }
        if (need_sp) {
          rc = c_low_sb_append(&rsb, " ");
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
          }
        }
        rc = c_low_sb_append_len(&rsb, (const char *)toks[k].start,
                                 toks[k].length);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
        }
        need_sp = 1;
      }
      if (rsb.len == 0u) {
        rc = c_low_sb_append(&rsb, "int");
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
        }
      }
      rc = cdd_tst_strndup(rsb.data, rsb.len, out_ret);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&rsb));
      }
      rc = c_low_sb_free(&rsb);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(*out_ret);
        *out_ret = NULL;
        return rc;
      }
      rc = c_low_slice_text_dup(toks, lp, rp + 1u, out_params);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(*out_ret);
        *out_ret = NULL;
        return rc;
      }
      *out_found = 1;
      return CDD_C_SUCCESS;
    }

    i = end_incl + 1u;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Synthesizes a fallback C89 parameter list `(...)` from an observed
 * call site `toks[call_lp..call_rp]` when `<orig_fn>` has neither an in-TU
 * declaration nor a standard CRT table entry.
 *
 * @param[in] toks Base token array.
 * @param[in] call_lp Index of call's opening `(`.
 * @param[in] call_rp Index of call's matching `)`.
 * @param[out] out_params Receives heap C89 parameter list string.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t tst_infer_call_params(const cdd_token_t *toks,
                                                      size_t call_lp,
                                                      size_t call_rp,
                                                      char **out_params) {
  struct c_low_strbuf_t sb;
  size_t cur = call_lp + 1u;
  size_t argc_seen = 0u;
  cdd_c_error_t rc;

  *out_params = NULL;
  memset(&sb, 0, sizeof(sb));
  rc = c_low_sb_append(&sb, "(");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }

  for (;;) {
    size_t aend = call_rp;
    size_t afirst;
    const char *ptype = "int";

    rc = c_low_next_code_tok(toks, cur, call_rp, &afirst);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    if (afirst >= call_rp) {
      break;
    }

    rc = c_low_scan_init_item_end(toks, afirst, call_rp, 0, &aend);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }

    if (toks[afirst].kind == CDD_TOKEN_STRING) {
      ptype = "const char *";
    } else if ((TST_TOK_EQ(&toks[afirst], "&") |
                TST_TOK_EQ(&toks[afirst], "NULL")) != 0) {
      ptype = "void *";
    }

    rc = c_low_sb_append_n(&sb, 2u, (argc_seen > 0u) ? ", " : "", ptype);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    argc_seen++;
    cur = (aend < call_rp) ? (aend + 1u) : call_rp;
  }

  rc = c_low_sb_append(&sb, (argc_seen == 0u) ? "void)" : ")");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }

  rc = cdd_tst_strndup(sb.data, sb.len, out_params);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_params);
    *out_params = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Rewrites direct function call expressions matching
 * `config->hook_calls` (`--hook-calls=<orig_fn>=<hook_fn>[,...]`) and injects
 * deduplicated `extern` forward prototypes prior to the first calling function.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] config Transformation configuration.
 * @return CDD_C_SUCCESS or error code on OOM/reparse failure.
 */
static NO_DISCARD cdd_c_error_t testable_apply_hook_calls(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config) {
  cdd_token_t *toks;
  size_t ntoks;
  size_t nhooks;
  size_t *first_fn_for_hook = NULL;
  size_t *sample_lp = NULL;
  size_t *sample_rp = NULL;
  int *sample_void = NULL;
  struct c_low_strbuf_t psb;
  size_t i = 0u;
  size_t hi;
  int changed = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  memset(&psb, 0, sizeof(psb));
  if (config->num_hook_calls == 0u) {
    return CDD_C_SUCCESS;
  }

  toks = tree->base_tokens->tokens;
  ntoks = tree->base_tokens->size;
  nhooks = config->num_hook_calls;

  first_fn_for_hook = (size_t *)C_CDD_MALLOC(nhooks * sizeof(size_t));
  sample_lp = (size_t *)C_CDD_MALLOC(nhooks * sizeof(size_t));
  sample_rp = (size_t *)C_CDD_MALLOC(nhooks * sizeof(size_t));
  sample_void = (int *)C_CDD_MALLOC(nhooks * sizeof(int));
  if (!first_fn_for_hook || !sample_lp || !sample_rp || !sample_void) {
    C_CDD_FREE(first_fn_for_hook);
    C_CDD_FREE(sample_lp);
    C_CDD_FREE(sample_rp);
    C_CDD_FREE(sample_void);
    return CDD_C_ERROR_MEMORY;
  }
  for (hi = 0u; hi < nhooks; hi++) {
    first_fn_for_hook[hi] = (size_t)-1;
    sample_lp[hi] = (size_t)-1;
    sample_rp[hi] = (size_t)-1;
    sample_void[hi] = 1;
  }

  while (i < ntoks) {
    int is_fn = 0;
    size_t fn_name_idx = (size_t)-1;
    size_t lp = (size_t)-1;
    size_t rp = (size_t)-1;
    size_t body_lb = (size_t)-1;
    size_t end_incl = i;

    rc = c_low_next_code_tok(toks, i, ntoks, &i);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    if (i >= ntoks) {
      break;
    }

    rc = cdd_tst_scan_top_item(toks, ntoks, i, &is_fn, &fn_name_idx, &lp, &rp,
                               &body_lb, &end_incl);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }

    if (is_fn) {
      size_t k;
      for (k = body_lb + 1u; k < end_incl; k++) {
        size_t call_lp;
        size_t call_rp;
        size_t prev_t;
        unsigned int pfl = 0u;

        if (TST_IS_SKIP_TOK(&toks[k])) {
          continue;
        }

        rc = c_low_next_code_tok(toks, k + 1u, end_incl, &call_lp);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        if (toks[call_lp].kind != CDD_TOKEN_LPAREN) {
          continue;
        }

        rc = c_low_prev_nz(toks, k, &prev_t);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        if ((toks[prev_t - 1u].kind == CDD_TOKEN_DOT) |
            (toks[prev_t - 1u].kind == CDD_TOKEN_ARROW)) {
          continue;
        }
        rc = cdd_tst_tok_kw_flags(&toks[prev_t - 1u], &pfl);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        if (pfl & (TST_KW_EXTERN | TST_KW_VOID | TST_KW_ARITH)) {
          continue;
        }

        for (hi = 0u; hi < nhooks; hi++) {
          const char *orig = config->hook_calls[hi].key;
          const char *hook = config->hook_calls[hi].value;
          if (((!orig) | (!hook)) != 0) {
            continue;
          }
          if (TST_TOK_EQ(&toks[fn_name_idx], hook)) {
            continue;
          }
          if (TST_TOK_EQ(&toks[k], orig)) {
            const char *pooled_hook = NULL;
            rc = c_low_find_matching_delim(toks, call_lp, end_incl, &call_rp);
            if (rc != CDD_C_SUCCESS) {
              goto cleanup;
            }

            rc = cdd_pool_string_safe(tree, hook, &pooled_hook);
            if (rc != CDD_C_SUCCESS) {
              goto cleanup;
            }
            rc = replace_token_with_text(tree, &toks[k], CDD_TOKEN_IDENTIFIER,
                                         pooled_hook, strlen(pooled_hook));
            if (rc != CDD_C_SUCCESS) {
              goto cleanup;
            }

            if (first_fn_for_hook[hi] == (size_t)-1) {
              first_fn_for_hook[hi] = i;
              sample_lp[hi] = call_lp;
              sample_rp[hi] = call_rp;
            }
            if (((toks[prev_t - 1u].kind == CDD_TOKEN_ASSIGN) |
                 (toks[prev_t - 1u].kind == CDD_TOKEN_LPAREN) |
                 (toks[prev_t - 1u].kind == CDD_TOKEN_COMMA) |
                 TST_TOK_EQ(&toks[prev_t - 1u], "return")) != 0) {
              sample_void[hi] = 0;
            }
            changed = 1;
            break;
          }
        }
      }
    }
    i = end_incl + 1u;
  }

  for (hi = 0u; hi < nhooks; hi++) {
    const char *orig = config->hook_calls[hi].key;
    const char *hook = config->hook_calls[hi].value;
    size_t dup_j;
    int already_emitted = 0;
    int has_top = 0;
    size_t min_fn_tok;

    if (first_fn_for_hook[hi] == (size_t)-1) {
      continue;
    }

    min_fn_tok = first_fn_for_hook[hi];
    for (dup_j = 0u; dup_j < hi; dup_j++) {
      if (first_fn_for_hook[dup_j] != (size_t)-1 &&
          strcmp(config->hook_calls[dup_j].value, hook) == 0) {
        already_emitted = 1;
        break;
      }
    }
    if (already_emitted) {
      continue;
    }
    for (dup_j = hi + 1u; dup_j < nhooks; dup_j++) {
      if (first_fn_for_hook[dup_j] != (size_t)-1 &&
          strcmp(config->hook_calls[dup_j].value, hook) == 0 &&
          first_fn_for_hook[dup_j] < min_fn_tok) {
        min_fn_tok = first_fn_for_hook[dup_j];
      }
    }

    rc = cdd_tst_has_top_level_ident(toks, ntoks, hook, &has_top);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    if (has_top) {
      continue;
    }

    {
      int found_tu = 0;
      char *tu_ret = NULL;
      char *tu_params = NULL;
      const struct tst_crt_proto_t *crt = NULL;
      size_t ci;

      for (ci = 0u; ci < sizeof(k_tst_crt_protos) / sizeof(k_tst_crt_protos[0]);
           ci++) {
        if (strcmp(orig, k_tst_crt_protos[ci].orig_name) == 0) {
          crt = &k_tst_crt_protos[ci];
          break;
        }
      }

      if (!crt) {
        rc = tst_find_tu_fn_proto(toks, ntoks, orig, &found_tu, &tu_ret,
                                  &tu_params);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        if (!found_tu) {
          rc = cdd_tst_strndup(sample_void[hi] ? "void" : "int",
                               sample_void[hi] ? 4u : 3u, &tu_ret);
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
          rc = tst_infer_call_params(toks, sample_lp[hi], sample_rp[hi],
                                     &tu_params);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(tu_ret);
            goto cleanup;
          }
        }
      }

      rc = c_low_sb_free(&psb);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(tu_ret);
        C_CDD_FREE(tu_params);
        goto cleanup;
      }
      if (crt && crt->is_noreturn) {
        rc = c_low_sb_append_n(
            &psb, 15u, "#if defined(__GNUC__) || defined(__clang__)\nextern ",
            crt->ret_type, " ", hook, crt->params,
            " __attribute__((__noreturn__));\n#elif defined(_MSC_VER)\nextern "
            "__declspec(noreturn) ",
            crt->ret_type, " ", hook, crt->params, ";\n#else\nextern ",
            crt->ret_type, " ", hook, crt->params);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        rc = c_low_sb_append(&psb, ";\n#endif\n");
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      } else if (crt) {
        rc = c_low_sb_append_n(&psb, 6u, "extern ", crt->ret_type, " ", hook,
                               crt->params, ";\n");
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      } else {
        rc = c_low_sb_append_n(&psb, 6u, "extern ", tu_ret, " ", hook,
                               tu_params, ";\n");
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(tu_ret);
          C_CDD_FREE(tu_params);
          goto cleanup;
        }
        C_CDD_FREE(tu_ret);
        C_CDD_FREE(tu_params);
      }

      rc = c_low_prepend_tok(tree, &toks[min_fn_tok], psb.data);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      rc = c_low_sb_free(&psb);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
  }

  if (changed) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
  }

cleanup:
  C_CDD_FREE(first_fn_for_hook);
  C_CDD_FREE(sample_lp);
  C_CDD_FREE(sample_rp);
  C_CDD_FREE(sample_void);
  return cdd_c_keep_err(rc, c_low_sb_free(&psb));
}

/**
 * @brief Frees a dynamic array of `struct tst_live_drain_t`.
 *
 * @param[in,out] drains Drain vector (or NULL).
 * @param[in] count Number of entries in `drains`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t tst_drains_free(struct tst_live_drain_t *drains,
                                     size_t count) {
  size_t i;
  for (i = 0u; i < count; i++) {
    C_CDD_FREE(drains[i].arg_ident);
    C_CDD_FREE(drains[i].free_call);
  }
  C_CDD_FREE(drains);
  return CDD_C_SUCCESS;
}

/*
 * @brief Synthesizes re-entrant file-scope and hoisted function-local `static`
 * state reset functions, NULL-pointer parameter guards, allocator lifecycle
 * guards, and CST call-site fault-injection hooks (`CDD_PASS_TESTABLE`).
 */
cdd_c_error_t cdd_transform_testable(cdd_cst_tree_t *tree,
                                     const cdd_transform_config_t *config) {
  struct tst_live_drain_t *drains = NULL;
  size_t num_drains = 0u;
  int want_reset = 0;
  cdd_c_error_t rc;

  if (!tree || !tree->root) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (!config) {
    return CDD_C_SUCCESS;
  }

  want_reset = (!config->is_header_tu &&
                ((config->emit_reset_fn && config->emit_reset_fn[0] != '\0') ||
                 config->emit_tu_reset ||
                 (config->emit_tu_reset_prefix &&
                  config->emit_tu_reset_prefix[0] != '\0')));

  if (!want_reset && config->num_null_guard_fns == 0u &&
      config->num_lifecycle_specs == 0u && config->num_hook_calls == 0u) {
    return CDD_C_SUCCESS;
  }

  if (!tree->base_tokens) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }

  if (want_reset) {
    rc = cdd_testable_hoist_local_statics(tree);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }

  rc = testable_apply_null_guards(tree, config);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }

  rc = testable_apply_lifecycle(tree, config, &drains, &num_drains);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, tst_drains_free(drains, num_drains));
  }

  rc = testable_apply_hook_calls(tree, config);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, tst_drains_free(drains, num_drains));
  }

  if (want_reset) {
    rc = cdd_testable_emit_reset_function(tree, config, drains, num_drains);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, tst_drains_free(drains, num_drains));
    }
  }

  return tst_drains_free(drains, num_drains);
}
