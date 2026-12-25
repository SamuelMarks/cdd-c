/**
 * @file msvc_port_posix_calls.c
 * @brief POSIX and BSD function, call-arity, `fdopen`, `sockaddr.*_len`,
 * `dirent.d_namlen`, `tm_gmtoff`/`tm_zone`, `&tv.tv_sec`, and `stat`
 * function-pointer lowering.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/msvc_port_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `msvc_port_posix_calls.c`. */
#define C_LOW_FILE_SALT 0x37000
#endif

/**
 * @brief Counts top-level comma-separated arguments in a call starting at child
 * `lparen_idx` of `node`, and optionally records the first comma and closing
 * `)` indices.
 *
 * @param[in] node CST node owning call tokens.
 * @param[in] lparen_idx Index of `(` child in `node->children`.
 * @param[out] out_arity Number of call arguments (0, 1, 2, ...).
 * @param[out] out_comma0 Child index of first top-level comma (if arity >= 2).
 * @param[out] out_rparen Child index of matching `)`.
 * @param[out] out_ok Set to 1 if matching `)` was found in `node`.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_inspect_call_arity(
    const cdd_cst_node_t *node, size_t lparen_idx, int *out_arity,
    size_t *out_comma0, size_t *out_rparen, int *out_ok) {
  size_t k;
  int depth = 0;
  int commas = 0;
  int non_empty = 0;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_arity = 0;
  *out_comma0 = 0;
  *out_rparen = 0;
  *out_ok = 0;
  if (lparen_idx >= node->num_children ||
      node->children[lparen_idx].kind != CDD_CST_CHILD_TOKEN ||
      node->children[lparen_idx].val.token->kind != CDD_TOKEN_LPAREN) {
    return CDD_C_SUCCESS;
  }
  for (k = lparen_idx; k < node->num_children; k++) {
    if (node->children[k].kind != CDD_CST_CHILD_TOKEN) {
      non_empty = 1;
      continue;
    }
    {
      const cdd_token_t *tk = node->children[k].val.token;
      if (tk->kind == CDD_TOKEN_LPAREN) {
        depth++;
        if (depth > 1)
          non_empty = 1;
      } else if (tk->kind == CDD_TOKEN_RPAREN) {
        depth--;
        if (depth == 0) {
          *out_rparen = k;
          *out_arity = non_empty ? (commas + 1) : 0;
          *out_ok = 1;
          return CDD_C_SUCCESS;
        }
      } else {
        if (tk->length > 0)
          non_empty = 1;
        if (depth == 1 && tk->kind == CDD_TOKEN_COMMA) {
          if (commas == 0)
            *out_comma0 = k;
          commas++;
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_inspect_call_arity`. */
#define msvc_inspect_call_arity(node, lparen_idx, out_arity, out_comma0,       \
                                out_rparen, out_ok)                            \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_inspect_call_arity((node), (lparen_idx), (out_arity),     \
                                        (out_comma0), (out_rparen), (out_ok)))
#endif

/*
 * @brief Replaces POSIX identifiers with MSVC counterparts.
 */
NO_DISCARD cdd_c_error_t replace_msvc_identifiers(
    cdd_cst_tree_t *tree, cdd_cst_node_t *node,
    const cdd_transform_config_t *config, int has_local_getmode,
    int has_var_hexdump, int has_var_s_addr, uint32_t tu_macro_posix_mask,
    cdd_token_t **prev_token, cdd_token_t **prev_prev_token, int *needs_basetsd,
    int *needs_expect) {
  size_t i;
  int with_awm =
      (config && (config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) != 0);
  int do_bsd_id =
      (config && (config->with_auto_win_msvc &
                  (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_BSD_COMPAT)) != 0);
  int is_watcom =
      (config && config->target_profile == CDD_TARGET_PROFILE_WATCOM);
  int raw_msvc = (!with_awm && !is_watcom);
  cdd_c_error_t rc = CDD_C_SUCCESS;
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_TOKEN) {
      cdd_token_t *t = node->children[i].val.token;
      if (t->kind == CDD_TOKEN_IDENTIFIER) {
        int should_skip = 0;
        int is_member_or_macro = 0;
        if (*prev_token) {
          enum cdd_token_kind_t pk = (*prev_token)->kind;
          if (pk == CDD_TOKEN_DOT || pk == CDD_TOKEN_ARROW ||
              pk == CDD_TOKEN_PREPROC_DEFINE) {
            is_member_or_macro = 1;
          }
          if (is_member_or_macro || pk == CDD_TOKEN_KEYWORD_STRUCT) {
            should_skip = 1;
          }
          /* skip variable declarations by heuristic: if previous is a type
             keyword, or previous is * and prev_prev is a type keyword */
          if (((pk >= CDD_TOKEN_KEYWORD_INT) &
               (pk <= CDD_TOKEN_KEYWORD__ACCUM)) |
              (pk == CDD_TOKEN_IDENTIFIER)) {
            should_skip = 1;
          }
          if (pk == CDD_TOKEN_STAR && *prev_prev_token) {
            enum cdd_token_kind_t ppk = (*prev_prev_token)->kind;
            if (((ppk >= CDD_TOKEN_KEYWORD_INT) &
                 (ppk <= CDD_TOKEN_KEYWORD__ACCUM)) |
                (ppk == CDD_TOKEN_IDENTIFIER) | (ppk == CDD_TOKEN_LPAREN)) {
              should_skip = 1;
            }
          }
        }

        {
          const char *awm_ren = NULL;
          if (with_awm && t->length == 5 && memcmp(t->start, "_sptr", 5) == 0) {
            awm_ren = "__awm_sptr";
          } else if (with_awm && !is_member_or_macro && t->length == 8 &&
                     memcmp(t->start, "flushall", 8) == 0) {
            awm_ren = "awm_user_flushall";
          } else if (do_bsd_id && has_local_getmode && !is_member_or_macro &&
                     t->length == 7 && memcmp(t->start, "getmode", 7) == 0) {
            awm_ren = "__awm_tu_getmode";
          } else if (with_awm && has_var_hexdump && !is_member_or_macro &&
                     t->length == 7 && memcmp(t->start, "hexdump", 7) == 0) {
            awm_ren = "__awm_tu_hexdump";
          } else if (with_awm && has_var_s_addr && !is_member_or_macro &&
                     t->length == 6 && memcmp(t->start, "s_addr", 6) == 0) {
            awm_ren = "__awm_tu_s_addr";
          }
          if (awm_ren != NULL) {
            cdd_token_t *ren_tok = NULL;
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, awm_ren,
                                      &ren_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
            ren_tok->line = t->line;
            ren_tok->column = t->column;
            ren_tok->offset = t->offset;
            ren_tok->leading_trivia = t->leading_trivia;
            ren_tok->trailing_trivia = t->trailing_trivia;
            t->leading_trivia = NULL;
            t->trailing_trivia = NULL;
            t->start = ren_tok->start;
            t->length = ren_tok->length;
            rc = cdd_cst_replace_token_child(node, i, ren_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
            should_skip = 1;
          }
        }

        /* 2-arg `open(path, flags_with_O_CREAT)` -> `open(path, flags, 0666)`
         */
        if (with_awm && !is_member_or_macro &&
            ((t->length == 4 && memcmp(t->start, "open", 4) == 0) ||
             (t->length == 10 && memcmp(t->start, "posix_open", 10) == 0))) {
          int o_arity = 0;
          size_t o_c0 = 0;
          size_t o_rp = 0;
          int o_ok = 0;
          rc = msvc_inspect_call_arity(node, i + 1, &o_arity, &o_c0, &o_rp,
                                       &o_ok);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (o_ok && o_arity == 2) {
            size_t fk;
            int has_ocreat = 0;
            for (fk = o_c0 + 1; fk < o_rp; fk++) {
              if (node->children[fk].kind == CDD_CST_CHILD_TOKEN) {
                const cdd_token_t *ftk = node->children[fk].val.token;
                if ((ftk->length == 7 &&
                     memcmp(ftk->start, "O_CREAT", 7) == 0) ||
                    (ftk->length == 8 &&
                     memcmp(ftk->start, "_O_CREAT", 8) == 0)) {
                  has_ocreat = 1;
                  break;
                }
              }
            }
            if (has_ocreat) {
              cdd_token_t *old_rp = node->children[o_rp].val.token;
              cdd_token_t *new_rp = NULL;
              rc = cdd_cst_create_token(tree, CDD_TOKEN_RPAREN, ", 0666)",
                                        &new_rp);
              if (rc != CDD_C_SUCCESS)
                return rc;
              new_rp->line = old_rp->line;
              new_rp->column = old_rp->column;
              new_rp->offset = old_rp->offset;
              new_rp->leading_trivia = old_rp->leading_trivia;
              new_rp->trailing_trivia = old_rp->trailing_trivia;
              old_rp->leading_trivia = NULL;
              old_rp->trailing_trivia = NULL;
              rc = cdd_cst_replace_token_child(node, o_rp, new_rp);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          }
        }

        if (!should_skip && raw_msvc && tu_macro_posix_mask != 0) {
          int pidx = -1;
          rc = msvc_match_raw_posix_sym((const char *)t->start, t->length,
                                        &pidx);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (pidx >= 0 &&
              (tu_macro_posix_mask & ((uint32_t)1u << (unsigned int)pidx)) != 0)
            should_skip = 1;
        }

        if (!should_skip) {
          cdd_token_t *new_tok = NULL;
          if (raw_msvc && t->length == 10 &&
              memcmp(t->start, "strcasecmp", 10) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_stricmp",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 11 &&
                     memcmp(t->start, "strncasecmp", 11) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_strnicmp",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 6 &&
                     memcmp(t->start, "strdup", 6) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_strdup",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (t->length == 7 && memcmp(t->start, "ssize_t", 7) == 0) {
            if (raw_msvc) {
              rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "SSIZE_T",
                                        &new_tok);
              if (rc != CDD_C_SUCCESS)
                return rc;
              *needs_basetsd = 1;
            }
          } else if (t->length == 16 &&
                     memcmp(t->start, "__builtin_expect", 16) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER,
                                      "cdd_builtin_expect", &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
            *needs_expect = 1;
          } else if (raw_msvc && t->length == 5 &&
                     memcmp(t->start, "off_t", 5) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_off_t",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 5 &&
                     memcmp(t->start, "pid_t", 5) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "int",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 6 &&
                     memcmp(t->start, "mode_t", 6) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "int",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 4 &&
                     memcmp(t->start, "open", 4) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_open",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 5 &&
                     memcmp(t->start, "close", 5) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_close",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 4 &&
                     memcmp(t->start, "read", 4) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_read",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 5 &&
                     memcmp(t->start, "write", 5) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_write",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 6 &&
                     memcmp(t->start, "fileno", 6) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_fileno",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 6 &&
                     memcmp(t->start, "unlink", 6) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_unlink",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 5 &&
                     memcmp(t->start, "mkdir", 5) == 0) {
            int arity = 0;
            size_t comma0 = 0;
            size_t rp = 0;
            int ok_a = 0;
            rc = msvc_inspect_call_arity(node, i + 1, &arity, &comma0, &rp,
                                         &ok_a);
            if (rc != CDD_C_SUCCESS)
              return rc;
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_mkdir",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (ok_a && arity == 2) {
              size_t wk;
              for (wk = comma0; wk < rp; wk++) {
                if (node->children[wk].kind == CDD_CST_CHILD_TOKEN) {
                  cdd_token_t *wt = NULL;
                  rc = cdd_cst_create_token(tree, CDD_TOKEN_OTHER, "", &wt);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                  rc = cdd_cst_replace_token_child(node, wk, wt);
                  if (rc != CDD_C_SUCCESS)
                    return rc;
                }
              }
            }
          } else if (t->length == 7 && memcmp(t->start, "setmode", 7) == 0) {
            int arity = 0;
            size_t comma0 = 0;
            size_t rp = 0;
            int ok_a = 0;
            rc = msvc_inspect_call_arity(node, i + 1, &arity, &comma0, &rp,
                                         &ok_a);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (ok_a && arity == 1) {
              rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER,
                                        "bsd_setmode", &new_tok);
              if (rc != CDD_C_SUCCESS)
                return rc;
            } else if (ok_a && arity == 2 && raw_msvc) {
              rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_setmode",
                                        &new_tok);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          } else if (!has_local_getmode && t->length == 7 &&
                     memcmp(t->start, "getmode", 7) == 0) {
            int arity = 0;
            size_t comma0 = 0;
            size_t rp = 0;
            int ok_a = 0;
            rc = msvc_inspect_call_arity(node, i + 1, &arity, &comma0, &rp,
                                         &ok_a);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (ok_a && arity == 2) {
              rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER,
                                        "bsd_getmode", &new_tok);
              if (rc != CDD_C_SUCCESS)
                return rc;
            }
          } else if (raw_msvc && t->length == 5 &&
                     memcmp(t->start, "rmdir", 5) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_rmdir",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 6 &&
                     memcmp(t->start, "getcwd", 6) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_getcwd",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 8 &&
                     memcmp(t->start, "snprintf", 8) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_snprintf",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 8 &&
                     memcmp(t->start, "strtok_r", 8) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "strtok_s",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          } else if (raw_msvc && t->length == 5 &&
                     memcmp(t->start, "isnan", 5) == 0) {
            rc = cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "_isnan",
                                      &new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (new_tok) {
            new_tok->line = t->line;
            new_tok->column = t->column;
            new_tok->offset = t->offset;
            new_tok->leading_trivia = t->leading_trivia;
            new_tok->trailing_trivia = t->trailing_trivia;
            t->leading_trivia = NULL;
            t->trailing_trivia = NULL;
            t->start = new_tok->start;
            t->length = new_tok->length;
            rc = cdd_cst_replace_token_child(node, i, new_tok);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
      }
      *prev_prev_token = *prev_token;
      *prev_token = t;
    } else {
      rc = replace_msvc_identifiers(
          tree, node->children[i].val.node, config, has_local_getmode,
          has_var_hexdump, has_var_s_addr, tu_macro_posix_mask, prev_token,
          prev_prev_token, needs_basetsd, needs_expect);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `tok` is a BSD `sockaddr` length member (`sa_len`,
 * `sin_len`, `sin6_len`, `ss_len`, `sun_len`).
 *
 * @param[in] tok Identifier token following `.` or `->`.
 * @param[out] out_is_sa_len Set to 1 if BSD sockaddr length field.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_is_bsd_sa_len_field(const cdd_token_t *tok,
                                                         int *out_is_sa_len) {
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_sa_len = 0;
  if ((tok->length == 6 && memcmp(tok->start, "sa_len", 6) == 0) ||
      (tok->length == 7 && memcmp(tok->start, "sin_len", 7) == 0) ||
      (tok->length == 8 && memcmp(tok->start, "sin6_len", 8) == 0) ||
      (tok->length == 6 && memcmp(tok->start, "ss_len", 6) == 0) ||
      (tok->length == 7 && memcmp(tok->start, "sun_len", 7) == 0)) {
    *out_is_sa_len = 1;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Locates the exact start token index of the postfix `<lhs>` expression
 * immediately preceding `.` or `->` at `dot_idx`, never crossing control-flow
 * conditions (`if (...) p->close(p)`) or unary prefix casts (`(void)o->close`).
 *
 * @param[in] toks Base token array.
 * @param[in] dot_idx Index of `.` or `->` token (`dot_idx > 0`).
 * @param[out] out_ls Start token index of `<lhs>` (or `dot_idx` if none).
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_find_member_lhs_start(
    const cdd_token_t *toks, size_t dot_idx, size_t *out_ls) {
  static const char *const k_non_callees[] = {"while", "for", "switch",
                                              "sizeof"};
  size_t ls = dot_idx;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  while (ls > 0) {
    enum cdd_token_kind_t cur_k = toks[ls].kind;
    const cdd_token_t *pt = &toks[ls - 1];
    enum cdd_token_kind_t pk = pt->kind;
    int cur_is_id = 0;
    int prev_is_id = 0;

    rc = msvc_is_c_ident_tok(&toks[ls], &cur_is_id);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (cur_is_id) {
      if (pk == CDD_TOKEN_DOT || pk == CDD_TOKEN_ARROW) {
        ls--;
        continue;
      }
      break;
    }

    rc = msvc_is_c_ident_tok(pt, &prev_is_id);
    if (rc != CDD_C_SUCCESS)
      return rc;

    if (cur_k == CDD_TOKEN_LPAREN) {
      int is_kw = 0;
      if (prev_is_id) {
        rc = msvc_tok_in_words(pt, k_non_callees,
                               sizeof(k_non_callees) / sizeof(k_non_callees[0]),
                               &is_kw);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!is_kw) {
          ls--;
          continue;
        }
      }
      break;
    }

    if (prev_is_id) {
      ls--;
    } else if (pk == CDD_TOKEN_RPAREN || pk == CDD_TOKEN_RBRACKET) {
      enum cdd_token_kind_t close_k = pk;
      enum cdd_token_kind_t open_k =
          (pk == CDD_TOKEN_RPAREN) ? CDD_TOKEN_LPAREN : CDD_TOKEN_LBRACKET;
      int d = 1;
      size_t scan = ls - 1;
      while (scan > 0 && d > 0) {
        scan--;
        if (toks[scan].kind == close_k)
          d++;
        else if (toks[scan].kind == open_k)
          d--;
      }
      if (d != 0)
        break;
      ls = scan;
    } else {
      break;
    }
  }
  *out_ls = ls;
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` names a well-known C/POSIX/dlfcn helper returning an
 * object or string pointer (`char *` / `void *`).
 *
 * @param[in] tok Identifier token preceding `(`.
 * @param[out] out_is_ptr Set to 1 if pointer-returning function name.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_is_known_ptr_fn(const cdd_token_t *tok,
                                                     int *out_is_ptr) {
  static const char *const k_ptr_fns[] = {
      "dlsym",     "xstrdup",       "strdup",       "_strdup",
      "dirname",   "basename",      "getusername",  "getgroupname",
      "xreadlink", "xreadlinkat",   "dirtree_path", "xmprintf",
      "xmalloc",   "xzalloc",       "malloc",       "calloc",
      "realloc",   "strchr",        "strrchr",      "strstr",
      "getenv",    "fopen",         "fdopen",       "tmpfile",
      "popen",     "fgets",         "memchr",       "memrchr",
      "strchrnul", "stpcpy",        "stpncpy",      "mempcpy",
      "mmap",      "dlopen",        "pthread_self", "zmalloc",
      "zcalloc",   "zrealloc",      "zstrdup",      "sdsnew",
      "sdsempty",  "listNodeValue", "dictGetVal",   "dictGetKey"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_is_ptr = 0;
  for (k = 0; k < sizeof(k_ptr_fns) / sizeof(k_ptr_fns[0]); k++) {
    size_t l = strlen(k_ptr_fns[k]);
    if (tok->length == l && memcmp(tok->start, k_ptr_fns[k], l) == 0) {
      *out_is_ptr = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` is a POSIX identifier commonly defined as a
 * function-like macro by portability shims (`rename`, `open`, `close`, etc.)
 * that would corrupt `<lhs>.<member>(args)` function-pointer calls unless
 * parenthesized as `(<lhs>.<member>)(args)`.
 *
 * @param[in] tok Member identifier token following `.` or `->`.
 * @param[out] out_match Set to 1 if macro-colliding POSIX function name.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t
msvc_is_posix_macro_member(const cdd_token_t *tok, int *out_match) {
  static const char *const k_names[] = {
      "rename",   "open",        "close",        "read",     "write",
      "socket",   "closesocket", "ioctl",        "connect",  "accept",
      "bind",     "listen",      "recv",         "send",     "sendto",
      "recvfrom", "setsockopt",  "getsockopt",   "shutdown", "select",
      "poll",     "getaddrinfo", "freeaddrinfo", "stat",     "fstat",
      "lstat",    "mkdir",       "rmdir",        "unlink",   "chmod",
      "dup",      "dup2",        "fileno",       "isatty",   "fdopen",
      "popen",    "pclose",      "fopen",        "fclose",   "fflush",
      "printf",   "fprintf",     "putc",         "putchar",  "ferror",
      "getc",     "clearerr"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_match = 0;
  if (tok->kind != CDD_TOKEN_IDENTIFIER)
    return CDD_C_SUCCESS;
  for (k = 0; k < sizeof(k_names) / sizeof(k_names[0]); k++) {
    size_t l = strlen(k_names[k]);
    if (tok->length == l && memcmp(tok->start, k_names[k], l) == 0) {
      *out_match = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if `tok` names a `time_t *`-accepting time conversion routine.
 *
 * @param[in] tok Identifier token preceding `(`.
 * @param[out] out_match Set to 1 if matched.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t msvc_is_timep_fn(const cdd_token_t *tok,
                                                 int *out_match) {
  static const char *const k_time_fns[] = {
      "localtime_r", "localtime", "gmtime_r", "gmtime",
      "ctime_r",     "ctime",     "cdf_ctime"};
  size_t k;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_match = 0;
  for (k = 0; k < sizeof(k_time_fns) / sizeof(k_time_fns[0]); k++) {
    size_t l = strlen(k_time_fns[k]);
    if (tok->length == l && memcmp(tok->start, k_time_fns[k], l) == 0) {
      *out_match = 1;
      return CDD_C_SUCCESS;
    }
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks if token index `cast_lp` lies inside or immediately after an
 * enclosing `(<PtrType> *)(..)` pointer-cast expression (`sed.c`
 * `(void *)(((unsigned long)cmd->next)+1)`).
 *
 * @param[in] toks Base token array.
 * @param[in] cast_lp Index of `(` starting `(long)` or `(unsigned long)`.
 * @param[out] out_in_vptr Set to 1 if enclosed by `(<PtrType> *)(...)`.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t msvc_in_void_ptr_cast_ctx(
    const cdd_token_t *toks, size_t cast_lp, int *out_in_vptr) {
  size_t b = cast_lp;
  int pd = 0;
  size_t dummy_lp = 0;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  *out_in_vptr = 0;
  if (cast_lp >= 4) {
    rc = msvc_is_ptr_cast_rparen(toks, cast_lp - 1, out_in_vptr, &dummy_lp);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (*out_in_vptr)
      return CDD_C_SUCCESS;
  }
  while (b > 0) {
    enum cdd_token_kind_t k;
    b--;
    k = toks[b].kind;
    if (k == CDD_TOKEN_SEMICOLON || k == CDD_TOKEN_LBRACE ||
        k == CDD_TOKEN_RBRACE) {
      break;
    }
    if (k == CDD_TOKEN_RPAREN) {
      pd++;
    } else if (k == CDD_TOKEN_LPAREN) {
      if (pd > 0) {
        pd--;
      } else if (b >= 4) {
        rc = msvc_is_ptr_cast_rparen(toks, b - 1, out_in_vptr, &dummy_lp);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (*out_in_vptr)
          return CDD_C_SUCCESS;
      }
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Under `--with-auto-win-msvc`, rewrites non-call (value /
 * function-pointer) identifier references to macro-redirected POSIX `stat`,
 * `lstat`, and `fstat` to exact-signature `posix_stat_func`, `posix_lstat`, and
 * `posix_fstat` (`gawk` `io.c:3440`, `extension/filefuncs.c:465,481`).
 */
C_CDD_EXPORT NO_DISCARD cdd_c_error_t msvc_rewrite_posix_stat_fn_ptrs(
    cdd_cst_tree_t *tree, cdd_cst_scope_env_t *sem_env) {
  static const struct {
    const char *src;
    size_t slen;
    const char *dst;
    size_t dlen;
  } k_map[3] = {{"stat", 4, "posix_stat_func", 15},
                {"lstat", 5, "posix_lstat", 11},
                {"fstat", 5, "posix_fstat", 11}};
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  int bd = 0;
  int pd = 0;
  int init_bd = 0;
  int after_eq = 0;
  size_t last_top_end = 0;
  size_t fn_start = 0;
  size_t fn_lb = 0;
  size_t i;
  cdd_c_error_t rc;

  for (i = 0; i < n; i++) {
    cdd_token_t *t = &toks[i];
    size_t mi;
    int matched = -1;
    size_t pk = 0;
    size_t nk = 0;
    int is_shadowed = 0;
    cdd_cst_scope_t *cur_sc = sem_env->global_scope;
    const cdd_cst_scope_t *sc_it;

    if (t->length == 0)
      continue;
    if (t->kind == CDD_TOKEN_LBRACE) {
      if (bd == 0 && !after_eq) {
        fn_start = last_top_end;
        fn_lb = i;
      }
      bd++;
      if (after_eq || init_bd > 0)
        init_bd++;
      after_eq = 0;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      bd -= (bd > 0);
      init_bd -= (init_bd > 0);
      if (bd == 0) {
        last_top_end = i + 1;
        fn_lb = 0;
      }
      after_eq = 0;
      continue;
    }
    if (t->kind == CDD_TOKEN_SEMICOLON) {
      if (bd == 0 && pd == 0)
        last_top_end = i + 1;
      after_eq = 0;
      continue;
    }
    if (t->kind == CDD_TOKEN_LPAREN || t->kind == CDD_TOKEN_LBRACKET) {
      pd++;
      after_eq = 0;
      continue;
    }
    if (t->kind == CDD_TOKEN_RPAREN || t->kind == CDD_TOKEN_RBRACKET) {
      pd -= (pd > 0);
      after_eq = 0;
      continue;
    }
    if (t->kind == CDD_TOKEN_ASSIGN) {
      after_eq = 1;
      continue;
    }
    if (t->kind != CDD_TOKEN_IDENTIFIER) {
      after_eq = 0;
      continue;
    }
    after_eq = 0;
    for (mi = 0; mi < 3; mi++) {
      if (t->length == k_map[mi].slen &&
          memcmp(t->start, k_map[mi].src, k_map[mi].slen) == 0) {
        matched = (int)mi;
        break;
      }
    }
    if (matched < 0)
      continue;

    rc = c_low_next_nz(toks, i + 1, n, &nk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (nk < n && toks[nk].kind == CDD_TOKEN_LPAREN)
      continue;

    rc = c_low_prev_nz(toks, i, &pk);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (pk == 0)
      continue;
    {
      const cdd_token_t *pt = &toks[pk - 1];
      int is_expr_pfx = 0;
      if (pt->length == 6 && memcmp(pt->start, "return", 6) == 0) {
        is_expr_pfx = 1;
      } else if (pt->kind == CDD_TOKEN_ASSIGN || pt->kind == CDD_TOKEN_COLON ||
                 pt->kind == CDD_TOKEN_RPAREN ||
                 (pt->kind == CDD_TOKEN_LBRACE && init_bd > 0) ||
                 (pt->kind == CDD_TOKEN_LPAREN && bd > 0) ||
                 (pt->kind == CDD_TOKEN_COMMA && (pd > 0 || init_bd > 0)) ||
                 (pt->length == 1 &&
                  (pt->start[0] == '?' || pt->start[0] == '!'))) {
        is_expr_pfx = 1;
      } else if (pt->length == 1 && pt->start[0] == '&') {
        rc = msvc_is_unary_amp(toks, pk - 1, sem_env, &is_expr_pfx);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if (!is_expr_pfx)
        continue;
    }

    rc = msvc_find_scope_for_token(sem_env->global_scope, t, &cur_sc);
    if (rc != CDD_C_SUCCESS)
      return rc;
    for (sc_it = cur_sc; sc_it != NULL && !is_shadowed; sc_it = sc_it->parent) {
      const cdd_cst_symbol_t *it;
      for (it = sc_it->symbols; it != NULL; it = it->next) {
        if (strcmp(it->name, k_map[matched].src) == 0 &&
            (it->kind == CDD_CST_SYMBOL_VARIABLE ||
             it->kind == CDD_CST_SYMBOL_TYPEDEF ||
             it->kind == CDD_CST_SYMBOL_ENUM_CONSTANT)) {
          is_shadowed = 1;
          break;
        }
      }
    }
    if (!is_shadowed && fn_lb > 0) {
      struct msvc_fn_range_t fn_r;
      struct msvc_fn_param_decl_t pds[32];
      size_t npds = 0;
      size_t pi;
      memset(&fn_r, 0, sizeof(fn_r));
      fn_r.start_tok = fn_start;
      fn_r.body_lb_tok = fn_lb;
      rc = msvc_extract_fn_param_decls(toks, sem_env, &fn_r, pds, 32, &npds);
      if (rc != CDD_C_SUCCESS)
        return rc;
      for (pi = 0; pi < npds; pi++) {
        const cdd_token_t *ptk = &toks[pds[pi].name_tok];
        if (ptk->length == k_map[matched].slen &&
            memcmp(ptk->start, k_map[matched].src, k_map[matched].slen) == 0) {
          is_shadowed = 1;
          break;
        }
      }
    }
    if (is_shadowed)
      continue;

    rc = replace_token_with_text(tree, t, CDD_TOKEN_IDENTIFIER,
                                 k_map[matched].dst, k_map[matched].dlen);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Under `--bsd-compat`, detects intra-TU BSD `funopen(cookie, readfn,
 * writefn, seekfn, closefn)` 4th-argument seek callbacks and lowers `fpos_t`
 * in their declarations and definitions to `off_t` (`libfetch/ftp.c`
 * `ftp_seekfn` returning `-1`, where glibc/musl `fpos_t` is a `struct`).
 *
 * @param[in,out] tree Owning CST tree.
 * @return CDD_C_SUCCESS or error code.
 */
static NO_DISCARD cdd_c_error_t
msvc_rewrite_bsd_funopen_seek_fns(cdd_cst_tree_t *tree) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t n = tree->base_tokens->size;
  char seek_fns[9][64];
  size_t num_seek_fns = 0;
  size_t i;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  if (CDD_STEP_FAIL_TRIGGERED())
    return CDD_C_ERROR_UNKNOWN;
#endif

  /* 1. Discover 4th-argument seek callback identifiers in `funopen(...)` */
  for (i = 0; i + 2 < n; i++) {
    const cdd_token_t *t = &toks[i];
    if (t->kind == CDD_TOKEN_IDENTIFIER && t->length == 7 &&
        memcmp(t->start, "funopen", 7) == 0 &&
        toks[i + 1].kind == CDD_TOKEN_LPAREN &&
        !(i > 0 && (toks[i - 1].kind == CDD_TOKEN_DOT ||
                    toks[i - 1].kind == CDD_TOKEN_ARROW))) {
      size_t commas[6];
      size_t ncommas = 0;
      size_t rp = i + 1;
      size_t ak;
      int pd = 0;
      rc = c_low_find_matching_delim(toks, i + 1, n, &rp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      for (ak = i + 2; ak < rp; ak++) {
        if (toks[ak].kind == CDD_TOKEN_LPAREN) {
          pd++;
        } else if (toks[ak].kind == CDD_TOKEN_RPAREN) {
          pd--;
        } else if (pd == 0 && toks[ak].kind == CDD_TOKEN_COMMA) {
          size_t cslot = ncommas - (ncommas > 5u) * (ncommas - 5u);
          commas[cslot] = ak;
          ncommas++;
        }
      }
      if (ncommas == 4) {
        size_t as = commas[2] + 1;
        size_t ae = commas[3];
        while (as < ae &&
               (toks[as].kind == CDD_TOKEN_LPAREN ||
                (toks[as].length == 1 && toks[as].start[0] == '&'))) {
          as++;
        }
        while (ae > as && toks[ae - 1].kind == CDD_TOKEN_RPAREN) {
          ae--;
        }
        if (as + 1 == ae && toks[as].kind == CDD_TOKEN_IDENTIFIER &&
            !(toks[as].length == 4 && memcmp(toks[as].start, "NULL", 4) == 0)) {
          size_t si;
          int dup = 0;
          size_t fcap = sizeof(seek_fns[0]) - 1u;
          size_t flen = toks[as].length;
          flen -= (flen > fcap) * (flen - fcap);
          for (si = 0; si < num_seek_fns; si++) {
            if (strlen(seek_fns[si]) == flen &&
                memcmp(seek_fns[si], toks[as].start, flen) == 0) {
              dup = 1;
              break;
            }
          }
          if (!dup) {
            size_t slot = num_seek_fns;
            memcpy(seek_fns[slot], toks[as].start, flen);
            seek_fns[slot][flen] = '\0';
            num_seek_fns += (slot < 8u);
          }
        }
      }
    }
  }
  if (num_seek_fns == 0)
    return CDD_C_SUCCESS;

  /* 2. Rewrite `fpos_t` -> `off_t` in prototypes and definitions of `seek_fns`
   */
  {
    struct msvc_pp_bd_t pp;
    int pd = 0;
    size_t last_top_end = 0;
    memset(&pp, 0, sizeof(pp));
    for (i = 0; i < n; i++) {
      const cdd_token_t *t = &toks[i];
      int is_pp = 0;
      int delta;
      rc = msvc_pp_brace_step(&pp, t);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (t->kind == CDD_TOKEN_RBRACE && pp.bd == 0) {
        pd = 0;
        last_top_end = i + 1;
        continue;
      }
      if (pp.bd != 0)
        continue;
      rc = c_low_is_pp_tok(t, &is_pp);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_pp) {
        last_top_end = i + 1;
        continue;
      }
      if (t->kind == CDD_TOKEN_SEMICOLON && pd == 0) {
        last_top_end = i + 1;
        continue;
      }
      delta = C_LOW_TOK_NEST_DELTA(t->kind);
      if (delta > 0) {
        pd++;
        continue;
      }
      if (delta < 0) {
        pd -= (pd > 0);
        continue;
      }
      if (pd == 0 && i > last_top_end && t->kind == CDD_TOKEN_IDENTIFIER &&
          i + 2 < n && toks[i + 1].kind == CDD_TOKEN_LPAREN) {
        size_t si;
        int matched = 0;
        for (si = 0; si < num_seek_fns; si++) {
          if (strlen(seek_fns[si]) == t->length &&
              memcmp(seek_fns[si], t->start, t->length) == 0) {
            matched = 1;
            break;
          }
        }
        if (matched) {
          size_t rp = i + 1;
          rc = c_low_find_matching_delim(toks, i + 1, n, &rp);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (rp + 1 < n && (toks[rp + 1].kind == CDD_TOKEN_LBRACE ||
                             toks[rp + 1].kind == CDD_TOKEN_SEMICOLON)) {
            size_t rw_end = rp;
            size_t rk;
            if (toks[rp + 1].kind == CDD_TOKEN_LBRACE) {
              struct msvc_pp_bd_t bpp;
              memset(&bpp, 0, sizeof(bpp));
              rw_end = rp + 1;
              for (;;) {
                rc = msvc_pp_brace_step(&bpp, &toks[rw_end]);
                if (rc != CDD_C_SUCCESS)
                  return rc;
                if (bpp.bd == 0)
                  break;
                rw_end++;
              }
            }
            for (rk = last_top_end; rk < rw_end; rk++) {
              if (toks[rk].kind == CDD_TOKEN_IDENTIFIER &&
                  toks[rk].length == 6 &&
                  memcmp(toks[rk].start, "fpos_t", 6) == 0) {
                rc = replace_token_with_text(tree, &toks[rk],
                                             CDD_TOKEN_IDENTIFIER, "off_t", 5);
                if (rc != CDD_C_SUCCESS)
                  return rc;
              }
            }
          }
        }
      }
    }
  }
  return CDD_C_SUCCESS;
}
#ifdef CDD_BUILD_TESTS
/** @brief Callsite-tracking wrapper for `msvc_rewrite_bsd_funopen_seek_fns`. */
#define msvc_rewrite_bsd_funopen_seek_fns(tree)                                \
  CDD_STEP_CALL(C_LOW_FILE_SALT ^ __LINE__,                                    \
                msvc_rewrite_bsd_funopen_seek_fns((tree)))
#endif

/*
 * @brief Lowers `std* = fdopen(...)`, LLP64 `(long)`/`(unsigned long)` pointer
 * casts, BSD `sockaddr`/`dirent`/`tm` fields, and `&tv.tv_sec` calls.
 */
NO_DISCARD cdd_c_error_t msvc_ext_rewrite_casts_bsd_and_timep(
    cdd_cst_tree_t *tree, struct msvc_ext_ctx_t *ctx) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (ctx->do_bsd) {
    rc = msvc_rewrite_bsd_funopen_seek_fns(tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    if (t->length == 0)
      continue;

    /* 2. `[fclose(std*);] std* = fdopen(fd, mode); [if (std* == NULL)]`
          (`usr.bin/write/write.c`) */
    if (ctx->with_awm && t->kind == CDD_TOKEN_IDENTIFIER &&
        i + 5 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_ASSIGN &&
        tree->base_tokens->tokens[i + 2].length == 6 &&
        memcmp(tree->base_tokens->tokens[i + 2].start, "fdopen", 6) == 0 &&
        tree->base_tokens->tokens[i + 3].kind == CDD_TOKEN_LPAREN) {
      int std_fd = -1;
      if (t->length == 6 && memcmp(t->start, "stdout", 6) == 0)
        std_fd = 1;
      else if (t->length == 5 && memcmp(t->start, "stdin", 5) == 0)
        std_fd = 0;
      else if (t->length == 6 && memcmp(t->start, "stderr", 6) == 0)
        std_fd = 2;
      if (std_fd >= 0) {
        size_t lp = i + 3;
        size_t rp = lp + 1;
        size_t comma_i = 0;
        int pd = 1;
        /* Keep UCRT `stdout` `FILE *` open if preceded by `fclose(std*);` */
        if (i >= 5 &&
            tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_SEMICOLON &&
            tree->base_tokens->tokens[i - 2].kind == CDD_TOKEN_RPAREN &&
            tree->base_tokens->tokens[i - 3].length == t->length &&
            memcmp(tree->base_tokens->tokens[i - 3].start, t->start,
                   t->length) == 0 &&
            tree->base_tokens->tokens[i - 4].kind == CDD_TOKEN_LPAREN &&
            tree->base_tokens->tokens[i - 5].length == 6 &&
            memcmp(tree->base_tokens->tokens[i - 5].start, "fclose", 6) == 0) {
          rc = replace_token_with_text(tree, &tree->base_tokens->tokens[i - 5],
                                       CDD_TOKEN_IDENTIFIER, "fflush", 6);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        while (rp < tree->base_tokens->size) {
          if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_LPAREN)
            pd++;
          else if (tree->base_tokens->tokens[rp].kind == CDD_TOKEN_RPAREN) {
            pd--;
            if (pd == 0)
              break;
          } else if (pd == 1 && comma_i == 0 &&
                     tree->base_tokens->tokens[rp].kind == CDD_TOKEN_COMMA) {
            comma_i = rp;
          }
          rp++;
        }
        if (rp < tree->base_tokens->size && comma_i > lp + 1) {
          char fd_expr[128];
          char repl[224];
          rc = msvc_slice_tokens(tree->base_tokens->tokens, lp + 1, comma_i,
                                 fd_expr, sizeof(fd_expr));
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (rp + 7 < tree->base_tokens->size &&
              tree->base_tokens->tokens[rp + 1].kind == CDD_TOKEN_SEMICOLON &&
              tree->base_tokens->tokens[rp + 2].kind == CDD_TOKEN_KEYWORD_IF &&
              tree->base_tokens->tokens[rp + 3].kind == CDD_TOKEN_LPAREN &&
              tree->base_tokens->tokens[rp + 4].length == t->length &&
              memcmp(tree->base_tokens->tokens[rp + 4].start, t->start,
                     t->length) == 0 &&
              tree->base_tokens->tokens[rp + 5].kind == CDD_TOKEN_EQ &&
              tree->base_tokens->tokens[rp + 6].length == 4 &&
              memcmp(tree->base_tokens->tokens[rp + 6].start, "NULL", 4) == 0 &&
              tree->base_tokens->tokens[rp + 7].kind == CDD_TOKEN_RPAREN) {
            CDD_SNPRINTF(repl, sizeof(repl), "if (posix_dup2(%s, %d) < 0)",
                         fd_expr, std_fd);
            rc = msvc_replace_token_span(tree, i, rp + 7, repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = rp + 7;
            continue;
          }
          CDD_SNPRINTF(repl, sizeof(repl), "posix_dup2(%s, %d)", fd_expr,
                       std_fd);
          rc = msvc_replace_token_span(tree, i, rp, repl);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rp;
          continue;
        }
      }
    }

    /* 3. LLP64 `sizeof(<long_spec>) == 8` and full-expression
          `(<long_spec>)<ptr_expr>` & `(<long_spec> *)&<agg>` widening */
    if (ctx->do_llp64 && t->length == 6 && memcmp(t->start, "sizeof", 6) == 0 &&
        i + 4 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      size_t sk;
      for (sk = i + 2; sk < tree->base_tokens->size && sk <= i + 5; sk++) {
        if (tree->base_tokens->tokens[sk].kind == CDD_TOKEN_RPAREN ||
            tree->base_tokens->tokens[sk].kind == CDD_TOKEN_LPAREN ||
            tree->base_tokens->tokens[sk].kind == CDD_TOKEN_STAR) {
          break;
        }
        if (tree->base_tokens->tokens[sk].length == 4 &&
            memcmp(tree->base_tokens->tokens[sk].start, "long", 4) == 0) {
          size_t ss_s = 0;
          size_t ss_e = 0;
          int ss_u = 0;
          int ss_ll = 0;
          rc = msvc_parse_long_type_span(tree->base_tokens->tokens,
                                         tree->base_tokens->size, sk, &ss_s,
                                         &ss_e, &ss_u, &ss_ll);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!ss_ll && ss_s == i + 2 && ss_e + 2 < tree->base_tokens->size &&
              tree->base_tokens->tokens[ss_e + 1].kind == CDD_TOKEN_RPAREN &&
              tree->base_tokens->tokens[ss_e + 2].kind == CDD_TOKEN_EQ) {
            rc = msvc_replace_token_span(tree, ss_s, ss_e, "void *");
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          break;
        }
      }
    }

    /* `(<long_spec> *)&<aggregate>` pointer-slot cursor initialization
       (`toybox` `lib/args.c` `long *nextarg = (long *)&this;`) */
    if (ctx->do_llp64 && t->kind == CDD_TOKEN_LPAREN &&
        i + 5 < tree->base_tokens->size) {
      int is_ulp_cast = 0;
      int is_slp_cast = 0;
      size_t rp_p = 0;
      size_t pk;
      for (pk = i + 1; pk <= i + 4; pk++) {
        if (tree->base_tokens->tokens[pk].kind == CDD_TOKEN_RPAREN ||
            tree->base_tokens->tokens[pk].kind == CDD_TOKEN_LPAREN ||
            tree->base_tokens->tokens[pk].kind == CDD_TOKEN_STAR) {
          break;
        }
        if (tree->base_tokens->tokens[pk].length == 4 &&
            memcmp(tree->base_tokens->tokens[pk].start, "long", 4) == 0) {
          size_t ps_s = 0;
          size_t ps_e = 0;
          int ps_u = 0;
          int ps_ll = 0;
          rc = msvc_parse_long_type_span(tree->base_tokens->tokens,
                                         tree->base_tokens->size, pk, &ps_s,
                                         &ps_e, &ps_u, &ps_ll);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!ps_ll && ps_s == i + 1 && ps_e + 3 < tree->base_tokens->size &&
              tree->base_tokens->tokens[ps_e + 1].kind == CDD_TOKEN_STAR &&
              tree->base_tokens->tokens[ps_e + 2].kind == CDD_TOKEN_RPAREN) {
            rp_p = ps_e + 2;
            if (ps_u)
              is_ulp_cast = 1;
            else
              is_slp_cast = 1;
          }
          break;
        }
      }
      if ((is_slp_cast || is_ulp_cast) &&
          tree->base_tokens->tokens[rp_p + 1].length == 1 &&
          tree->base_tokens->tokens[rp_p + 1].start[0] == '&' && i >= 2 &&
          tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_ASSIGN &&
          tree->base_tokens->tokens[i - 2].kind == CDD_TOKEN_IDENTIFIER) {
        struct msvc_var_scope_t p_sc;
        int can_w_p = 0;
        rc = msvc_resolve_var_scope(
            tree->base_tokens->tokens, tree->base_tokens->size, ctx->fn_ranges,
            ctx->num_fns, i - 2, &tree->base_tokens->tokens[i - 2], &p_sc);
        if (rc != CDD_C_SUCCESS)
          return rc;
        rc = msvc_can_widen_var_with_static(
            tree->base_tokens->tokens, tree->base_tokens->size, ctx->fn_ranges,
            ctx->num_fns, ctx->sem_env, &tree->base_tokens->tokens[i - 2],
            &p_sc, 1, &ctx->tainted_vars, &ctx->num_tainted_vars,
            &ctx->cap_tainted_vars, &ctx->static_ptr_params,
            &ctx->num_static_ptr_params, &ctx->cap_static_ptr_params, &can_w_p);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (can_w_p) {
          ctx->needs_stdint = 1;
          rc = msvc_replace_token_span(tree, i + 1, rp_p - 1,
                                       is_ulp_cast ? "uintptr_t *"
                                                   : "intptr_t *");
          if (rc != CDD_C_SUCCESS)
            return rc;
          rc = msvc_add_tainted_var(
              &ctx->tainted_vars, &ctx->num_tainted_vars,
              &ctx->cap_tainted_vars, &tree->base_tokens->tokens[i - 2],
              p_sc.fn_id, p_sc.blk_start, p_sc.blk_end, 1);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rp_p;
          continue;
        }
      }
    }

    if (ctx->do_llp64 && t->kind == CDD_TOKEN_LPAREN &&
        i + 3 < tree->base_tokens->size) {
      int is_ulong_cast = 0;
      int is_slong_cast = 0;
      size_t rp_c = 0;
      {
        size_t ck;
        for (ck = i + 1; ck < tree->base_tokens->size && ck <= i + 4; ck++) {
          if (tree->base_tokens->tokens[ck].kind == CDD_TOKEN_RPAREN ||
              tree->base_tokens->tokens[ck].kind == CDD_TOKEN_LPAREN ||
              tree->base_tokens->tokens[ck].kind == CDD_TOKEN_STAR ||
              tree->base_tokens->tokens[ck].kind == CDD_TOKEN_SEMICOLON) {
            break;
          }
          if (tree->base_tokens->tokens[ck].length == 4 &&
              memcmp(tree->base_tokens->tokens[ck].start, "long", 4) == 0) {
            size_t cs_s = 0;
            size_t cs_e = 0;
            int cs_u = 0;
            int cs_ll = 0;
            rc = msvc_parse_long_type_span(tree->base_tokens->tokens,
                                           tree->base_tokens->size, ck, &cs_s,
                                           &cs_e, &cs_u, &cs_ll);
            if (rc != CDD_C_SUCCESS)
              return rc;
            if (!cs_ll && cs_s == i + 1 && cs_e + 2 < tree->base_tokens->size &&
                tree->base_tokens->tokens[cs_e + 1].kind == CDD_TOKEN_RPAREN) {
              rp_c = cs_e + 1;
              if (cs_u)
                is_ulong_cast = 1;
              else
                is_slong_cast = 1;
            }
            break;
          }
        }
      }
      if (is_ulong_cast || is_slong_cast) {
        const cdd_token_t *op_t = &tree->base_tokens->tokens[rp_c + 1];
        size_t op_end = rp_c + 2;
        int operand_is_ptr = 0;

        rc = msvc_scan_cast_operand_end(tree->base_tokens->tokens,
                                        tree->base_tokens->size, rp_c + 1,
                                        &op_end);
        if (rc != CDD_C_SUCCESS)
          return rc;

        if ((op_t->length == 1 && op_t->start[0] == '&') ||
            op_t->kind == CDD_TOKEN_STRING) {
          operand_is_ptr = 1;
        }
        if (!operand_is_ptr) {
          rc = msvc_in_void_ptr_cast_ctx(tree->base_tokens->tokens, i,
                                         &operand_is_ptr);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        if (!operand_is_ptr && op_t->kind == CDD_TOKEN_IDENTIFIER &&
            op_t->length == 4 && memcmp(op_t->start, "NULL", 4) == 0 &&
            op_end == rp_c + 2) {
          operand_is_ptr = 1;
        }
        /* `TT.<field>` from Toybox `GLOBALS(...)` */
        if (!operand_is_ptr && op_t->kind == CDD_TOKEN_IDENTIFIER &&
            op_t->length == 2 && memcmp(op_t->start, "TT", 2) == 0 &&
            rp_c + 3 < tree->base_tokens->size &&
            tree->base_tokens->tokens[rp_c + 2].kind == CDD_TOKEN_DOT &&
            tree->base_tokens->tokens[rp_c + 3].kind == CDD_TOKEN_IDENTIFIER) {
          const cdd_token_t *ft = &tree->base_tokens->tokens[rp_c + 3];
          size_t gi;
          for (gi = 0; gi < ctx->num_tt_fields; gi++) {
            if (strlen(ctx->tt_fields[gi].name) == ft->length &&
                memcmp(ctx->tt_fields[gi].name, ft->start, ft->length) == 0 &&
                ctx->tt_fields[gi].is_ptr) {
              operand_is_ptr = 1;
              break;
            }
          }
        }
        /* Known pointer-returning functions (`dlsym`, `xstrdup`, `dirname`) */
        if (!operand_is_ptr && op_t->kind == CDD_TOKEN_IDENTIFIER &&
            rp_c + 2 < tree->base_tokens->size &&
            tree->base_tokens->tokens[rp_c + 2].kind == CDD_TOKEN_LPAREN) {
          rc = msvc_is_known_ptr_fn(op_t, &operand_is_ptr);
          if (rc != CDD_C_SUCCESS)
            return rc;
        }
        /* Parenthesized assignment `(long)(ff = fn(...))` -> check `ff` */
        if (!operand_is_ptr && op_t->kind == CDD_TOKEN_LPAREN &&
            rp_c + 3 < op_end &&
            tree->base_tokens->tokens[rp_c + 2].kind == CDD_TOKEN_IDENTIFIER &&
            tree->base_tokens->tokens[rp_c + 3].kind == CDD_TOKEN_ASSIGN) {
          op_t = &tree->base_tokens->tokens[rp_c + 2];
          op_end = rp_c + 3;
        }
        /* Semantic type evaluation across bare symbols, calls, and members */
        if (!operand_is_ptr) {
          cdd_cst_scope_t *cur_sc = ctx->sem_env->global_scope;
          char ety[160];
          int etn = 0;
          rc = msvc_find_scope_for_token(ctx->sem_env->global_scope, op_t,
                                         &cur_sc);
          if (rc != CDD_C_SUCCESS)
            return rc;
          ety[0] = '\0';
          rc = cdd_cst_eval_tokens_type(
              ctx->sem_env, cur_sc, op_t,
              (size_t)(&tree->base_tokens->tokens[op_end] - op_t),
              CDD_CST_TYPE_MODE_RVALUE, ety, sizeof(ety), &etn);
          if (rc != CDD_C_SUCCESS)
            return rc;
          if (!etn && strchr(ety, '*') != NULL) {
            operand_is_ptr = 1;
          }
          /* Fallback for struct array/pointer members (`(long)new->name` where
             `new` is a C++ keyword or unresolved expression) */
          if (!operand_is_ptr && op_t->kind != CDD_TOKEN_STAR &&
              op_end >= rp_c + 4 &&
              (tree->base_tokens->tokens[op_end - 2].kind == CDD_TOKEN_ARROW ||
               tree->base_tokens->tokens[op_end - 2].kind == CDD_TOKEN_DOT)) {
            const cdd_token_t *mft = &tree->base_tokens->tokens[op_end - 1];
            size_t afi;
            for (afi = 0; afi < ctx->num_arr_ptr_fields; afi++) {
              if (strlen(ctx->arr_or_ptr_fields[afi]) == mft->length &&
                  memcmp(ctx->arr_or_ptr_fields[afi], mft->start,
                         mft->length) == 0) {
                operand_is_ptr = 1;
                break;
              }
            }
            if (!operand_is_ptr && op_t->length == 3 &&
                memcmp(op_t->start, "new", 3) == 0 && mft->length == 4 &&
                memcmp(mft->start, "name", 4) == 0) {
              operand_is_ptr = 1;
            }
          }
          if (!operand_is_ptr && op_t->kind == CDD_TOKEN_IDENTIFIER &&
              op_t->length < 96 &&
              op_end == (size_t)(op_t - tree->base_tokens->tokens) + 1) {
            char snm[96];
            const cdd_cst_scope_t *sc_it = cur_sc;
            int resolved_sym = 0;
            memcpy(snm, op_t->start, op_t->length);
            snm[op_t->length] = '\0';
            for (; sc_it != NULL && !resolved_sym; sc_it = sc_it->parent) {
              const cdd_cst_symbol_t *it;
              for (it = sc_it->symbols; it != NULL; it = it->next) {
                if (strcmp(it->name, snm) == 0) {
                  if (it->kind == CDD_CST_SYMBOL_FUNCTION) {
                    operand_is_ptr = 1;
                  }
                  resolved_sym = 1;
                  break;
                }
              }
            }
          }
          if (!operand_is_ptr) {
            rc = msvc_is_opaque_or_xhdr_ptr_operand(
                tree->base_tokens->tokens, tree->base_tokens->size,
                ctx->fn_ranges, ctx->num_fns,
                (size_t)(op_t - tree->base_tokens->tokens), op_end,
                &operand_is_ptr);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
        }
        if (operand_is_ptr) {
          const char *cast_repl = is_ulong_cast ? "uintptr_t" : "intptr_t";
          ctx->needs_stdint = 1;
          /* Record LHS variable/field/pointer-slot tainted by pointer cast
             (or keep 32-bit `long` via `(long)(intptr_t)` when `&<lhs>`
             forbids widening `<lhs>`). */
          {
            size_t bk = i;
            int bpd = 0;
            while (bk > 0) {
              enum cdd_token_kind_t bkind =
                  tree->base_tokens->tokens[bk - 1].kind;
              if (bkind == CDD_TOKEN_SEMICOLON || bkind == CDD_TOKEN_LBRACE ||
                  bkind == CDD_TOKEN_RBRACE) {
                break;
              }
              if (bkind == CDD_TOKEN_RPAREN)
                bpd++;
              else if (bkind == CDD_TOKEN_LPAREN) {
                if (bpd == 0) {
                  if (bk >= 2 && (tree->base_tokens->tokens[bk - 2].kind ==
                                      CDD_TOKEN_IDENTIFIER ||
                                  (tree->base_tokens->tokens[bk - 2].kind >=
                                       CDD_TOKEN_KEYWORD_IF &&
                                   tree->base_tokens->tokens[bk - 2].kind <=
                                       CDD_TOKEN_KEYWORD_SWITCH))) {
                    break;
                  }
                } else {
                  bpd--;
                }
              } else if (bpd == 0 && bkind == CDD_TOKEN_ASSIGN && bk >= 2) {
                size_t le = bk - 1;
                int has_deref = 0;
                /* Unwrap `*(<lhs>) = ...` or `*<lhs> = ...` */
                if (tree->base_tokens->tokens[le - 1].kind ==
                    CDD_TOKEN_RPAREN) {
                  size_t lp_l = le - 1;
                  int lpd = 1;
                  while (lp_l > 0 && lpd > 0) {
                    lp_l--;
                    if (tree->base_tokens->tokens[lp_l].kind ==
                        CDD_TOKEN_RPAREN)
                      lpd++;
                    else if (tree->base_tokens->tokens[lp_l].kind ==
                             CDD_TOKEN_LPAREN)
                      lpd--;
                  }
                  if (lpd == 0 && lp_l > 0 &&
                      tree->base_tokens->tokens[lp_l - 1].kind ==
                          CDD_TOKEN_STAR) {
                    has_deref = 1;
                    le = le - 1;
                  }
                }
                if (!has_deref) {
                  size_t ds = le;
                  while (ds > 0 && (tree->base_tokens->tokens[ds - 1].kind ==
                                        CDD_TOKEN_IDENTIFIER ||
                                    tree->base_tokens->tokens[ds - 1].kind ==
                                        CDD_TOKEN_DOT ||
                                    tree->base_tokens->tokens[ds - 1].kind ==
                                        CDD_TOKEN_ARROW)) {
                    ds--;
                  }
                  if (ds > 0 && tree->base_tokens->tokens[ds - 1].kind ==
                                    CDD_TOKEN_STAR) {
                    has_deref = 1;
                  }
                }
                if (tree->base_tokens->tokens[le - 1].kind ==
                    CDD_TOKEN_IDENTIFIER) {
                  const cdd_token_t *vt = &tree->base_tokens->tokens[le - 1];
                  if (le >= 2 && (tree->base_tokens->tokens[le - 2].kind ==
                                      CDD_TOKEN_DOT ||
                                  tree->base_tokens->tokens[le - 2].kind ==
                                      CDD_TOKEN_ARROW)) {
                    rc = msvc_add_tainted_fld(
                        &ctx->tainted_flds, &ctx->num_tainted_flds,
                        &ctx->cap_tainted_flds, vt, has_deref ? 1 : 0);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                  } else {
                    struct msvc_var_scope_t lhs_sc;
                    rc = msvc_resolve_var_scope(
                        tree->base_tokens->tokens, tree->base_tokens->size,
                        ctx->fn_ranges, ctx->num_fns, le - 1, vt, &lhs_sc);
                    if (rc != CDD_C_SUCCESS)
                      return rc;
                    if (lhs_sc.found_scope && lhs_sc.is_single_long &&
                        lhs_sc.is_ptr_slot == (has_deref ? 1 : 0)) {
                      int can_w = 0;
                      rc = msvc_can_widen_var_with_static(
                          tree->base_tokens->tokens, tree->base_tokens->size,
                          ctx->fn_ranges, ctx->num_fns, ctx->sem_env, vt,
                          &lhs_sc, has_deref ? 1 : 0, &ctx->tainted_vars,
                          &ctx->num_tainted_vars, &ctx->cap_tainted_vars,
                          &ctx->static_ptr_params, &ctx->num_static_ptr_params,
                          &ctx->cap_static_ptr_params, &can_w);
                      if (rc != CDD_C_SUCCESS)
                        return rc;
                      if (can_w) {
                        rc = msvc_add_tainted_var(
                            &ctx->tainted_vars, &ctx->num_tainted_vars,
                            &ctx->cap_tainted_vars, vt, lhs_sc.fn_id,
                            lhs_sc.blk_start, lhs_sc.blk_end,
                            has_deref ? 1 : 0);
                        if (rc != CDD_C_SUCCESS)
                          return rc;
                      } else {
                        cast_repl = lhs_sc.is_unsigned_long
                                        ? "unsigned long)(uintptr_t"
                                        : "long)(intptr_t";
                      }
                    }
                  }
                }
                break;
              }
              bk--;
            }
          }
          rc = msvc_replace_token_span(tree, i + 1, rp_c - 1, cast_repl);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = rp_c;
          continue;
        }
      }
    }

    /* 4. BSD `.sa_len`/`.ss_len`, `->d_namlen`, `.tm_gmtoff`/`.tm_zone`, and
          struct-member POSIX function-pointer macro protection */
    if ((ctx->do_bsd || ctx->has_compat_macro) &&
        (t->kind == CDD_TOKEN_DOT || t->kind == CDD_TOKEN_ARROW) && i > 0) {
      int is_arrow = (t->kind == CDD_TOKEN_ARROW);
      const cdd_token_t *fld = &tree->base_tokens->tokens[i + 1];
      int is_sa_len = 0;
      int is_namlen =
          (ctx->do_bsd && fld->kind == CDD_TOKEN_IDENTIFIER &&
           fld->length == 8 && memcmp(fld->start, "d_namlen", 8) == 0);
      int is_tm_gmtoff =
          (ctx->do_bsd && fld->kind == CDD_TOKEN_IDENTIFIER &&
           fld->length == 9 && memcmp(fld->start, "tm_gmtoff", 9) == 0);
      int is_tm_zone =
          (ctx->do_bsd && fld->kind == CDD_TOKEN_IDENTIFIER &&
           fld->length == 7 && memcmp(fld->start, "tm_zone", 7) == 0);
      int is_posix_mem_call = 0;

      if (ctx->do_bsd) {
        rc = msvc_is_bsd_sa_len_field(fld, &is_sa_len);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      if ((ctx->with_awm || ctx->has_compat_macro) &&
          i + 2 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_LPAREN) {
        rc = msvc_is_posix_macro_member(fld, &is_posix_mem_call);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }

      /* Designated initializer `{ .sin_len = ..., ... }` removal (`ctl.c`) */
      if (is_sa_len && !is_arrow &&
          (tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_LBRACE ||
           tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_COMMA) &&
          i + 2 < tree->base_tokens->size &&
          tree->base_tokens->tokens[i + 2].kind == CDD_TOKEN_ASSIGN) {
        size_t re = i + 3;
        int rpd = 0;
        while (re < tree->base_tokens->size) {
          enum cdd_token_kind_t rk = tree->base_tokens->tokens[re].kind;
          if (rk == CDD_TOKEN_LPAREN || rk == CDD_TOKEN_LBRACKET ||
              rk == CDD_TOKEN_LBRACE)
            rpd++;
          else if (rk == CDD_TOKEN_RPAREN || rk == CDD_TOKEN_RBRACKET ||
                   rk == CDD_TOKEN_RBRACE) {
            if (rpd == 0)
              break;
            rpd--;
          } else if (rpd == 0 && rk == CDD_TOKEN_COMMA) {
            re++;
            break;
          }
          re++;
        }
        if (re > i + 3) {
          rc = msvc_replace_token_span(tree, i, re - 1, "");
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = re - 1;
          continue;
        }
      }

      if (is_sa_len || is_namlen || is_tm_gmtoff || is_tm_zone ||
          is_posix_mem_call) {
        size_t ls = i;
        rc = msvc_find_member_lhs_start(tree->base_tokens->tokens, i, &ls);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (ls < i) {
          char lhs_s[160];
          rc = msvc_slice_tokens(tree->base_tokens->tokens, ls, i, lhs_s,
                                 sizeof(lhs_s));
          if (rc != CDD_C_SUCCESS)
            return rc;

          if (is_posix_mem_call) {
            char repl[240];
            CDD_SNPRINTF(repl, sizeof(repl), "(%s%s%.*s)", lhs_s,
                         is_arrow ? "->" : ".", (int)fld->length,
                         (const char *)fld->start);
            rc = msvc_replace_token_span(tree, ls, i + 1, repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = i + 1;
            continue;
          } else if (is_sa_len && i + 2 < tree->base_tokens->size &&
                     tree->base_tokens->tokens[i + 2].kind ==
                         CDD_TOKEN_ASSIGN) {
            /* `<lhs>.sa_len = <rhs>` -> `((void)(<rhs>))` */
            size_t re = i + 3;
            int rpd = 0;
            while (re < tree->base_tokens->size) {
              enum cdd_token_kind_t rk = tree->base_tokens->tokens[re].kind;
              if (rk == CDD_TOKEN_LPAREN || rk == CDD_TOKEN_LBRACKET)
                rpd++;
              else if (rk == CDD_TOKEN_RPAREN || rk == CDD_TOKEN_RBRACKET) {
                if (rpd == 0)
                  break;
                rpd--;
              } else if (rpd == 0 &&
                         (rk == CDD_TOKEN_SEMICOLON || rk == CDD_TOKEN_COMMA)) {
                break;
              }
              re++;
            }
            if (re > i + 3) {
              char rhs_s[192];
              char repl[256];
              rc = msvc_slice_tokens(tree->base_tokens->tokens, i + 3, re,
                                     rhs_s, sizeof(rhs_s));
              if (rc != CDD_C_SUCCESS)
                return rc;
              CDD_SNPRINTF(repl, sizeof(repl), "((void)(%s))", rhs_s);
              rc = msvc_replace_token_span(tree, ls, re - 1, repl);
              if (rc != CDD_C_SUCCESS)
                return rc;
              i = re - 1;
              continue;
            }
          } else if (is_sa_len) {
            char repl[320];
            int is_ss =
                (fld->length == 6 && memcmp(fld->start, "ss_len", 6) == 0);
            int is_generic_sa =
                (fld->length == 6 && memcmp(fld->start, "sa_len", 6) == 0);
            if (is_ss || is_generic_sa) {
              const char *fam = is_ss ? "ss_family" : "sa_family";
              const char *op_s = is_arrow ? "->" : ".";
              CDD_SNPRINTF(repl, sizeof(repl),
                           "((((%s)%s%s) == AF_INET6) ? "
                           "(int)sizeof(struct sockaddr_in6) : "
                           "(int)sizeof(struct sockaddr_in))",
                           lhs_s, op_s, fam);
            } else {
              CDD_SNPRINTF(repl, sizeof(repl),
                           is_arrow ? "(sizeof(*(%s)))" : "(sizeof(%s))",
                           lhs_s);
            }
            rc = msvc_replace_token_span(tree, ls, i + 1, repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = i + 1;
            continue;
          } else if (is_namlen && !(i + 2 < tree->base_tokens->size &&
                                    tree->base_tokens->tokens[i + 2].kind ==
                                        CDD_TOKEN_ASSIGN)) {
            char repl[256];
            CDD_SNPRINTF(repl, sizeof(repl),
                         is_arrow ? "((size_t)strlen((%s)->d_name))"
                                  : "((size_t)strlen((%s).d_name))",
                         lhs_s);
            rc = msvc_replace_token_span(tree, ls, i + 1, repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = i + 1;
            continue;
          } else if ((is_tm_gmtoff || is_tm_zone) &&
                     !(i + 2 < tree->base_tokens->size &&
                       tree->base_tokens->tokens[i + 2].kind ==
                           CDD_TOKEN_ASSIGN)) {
            char repl[256];
            ctx->needs_bsd_tm = 1;
            CDD_SNPRINTF(repl, sizeof(repl), "%s(%s(%s))",
                         is_tm_gmtoff ? "__awm_bsd_tm_gmtoff"
                                      : "__awm_bsd_tm_zone",
                         is_arrow ? "" : "&", lhs_s);
            rc = msvc_replace_token_span(tree, ls, i + 1, repl);
            if (rc != CDD_C_SUCCESS)
              return rc;
            i = i + 1;
            continue;
          }
        }
      }
    }

    /* 5. Win64 `&<expr>.tv_sec` / `&<expr>->tv_sec` passed to `time_t *` APIs
          (`xo_syslog.c` `localtime_r(&tv.tv_sec, &tm)`, `getent.c`,
       `readcdf.c`)
     */
    if (ctx->do_llp64 && t->kind == CDD_TOKEN_IDENTIFIER &&
        i + 4 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN &&
        tree->base_tokens->tokens[i + 2].length == 1 &&
        tree->base_tokens->tokens[i + 2].start[0] == '&') {
      int is_tfn = 0;
      rc = msvc_is_timep_fn(t, &is_tfn);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (is_tfn) {
        size_t ae = i + 3;
        int apd = 0;
        while (ae < tree->base_tokens->size) {
          enum cdd_token_kind_t ak = tree->base_tokens->tokens[ae].kind;
          if (ak == CDD_TOKEN_LPAREN || ak == CDD_TOKEN_LBRACKET)
            apd++;
          else if (ak == CDD_TOKEN_RPAREN || ak == CDD_TOKEN_RBRACKET) {
            if (apd == 0)
              break;
            apd--;
          } else if (apd == 0 && ak == CDD_TOKEN_COMMA) {
            break;
          }
          ae++;
        }
        if (ae >= i + 5 && tree->base_tokens->tokens[ae - 1].length == 6 &&
            memcmp(tree->base_tokens->tokens[ae - 1].start, "tv_sec", 6) == 0 &&
            (tree->base_tokens->tokens[ae - 2].kind == CDD_TOKEN_DOT ||
             tree->base_tokens->tokens[ae - 2].kind == CDD_TOKEN_ARROW)) {
          char tv_s[160];
          char repl[224];
          ctx->needs_tv_timep = 1;
          rc = msvc_slice_tokens(tree->base_tokens->tokens, i + 3, ae, tv_s,
                                 sizeof(tv_s));
          if (rc != CDD_C_SUCCESS)
            return rc;
          CDD_SNPRINTF(repl, sizeof(repl), "__awm_tv_timep((long long)(%s))",
                       tv_s);
          rc = msvc_replace_token_span(tree, i + 2, ae - 1, repl);
          if (rc != CDD_C_SUCCESS)
            return rc;
          i = ae - 1;
          continue;
        }
      }
    }
  }

  return CDD_C_SUCCESS;
}
