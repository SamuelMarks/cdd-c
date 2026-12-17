/**
 * @file gnu_standardizer_stmt_expr.c
 * @brief GNU statement-expression (`({ ... })`) hoisting and inline lowering
 * pass.
 */

/* clang-format off */
#include "gnu_standardizer_unroll_internal.h"
/* clang-format on */

/**
 * @brief Frees a CST node subtree (`*_free` destructor alias).
 *
 * @param[in,out] n CST node subtree to free.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t unroll_node_free(cdd_cst_node_t *n) {
  return cdd_cst_free_node(n);
}

/*
 * @brief Hoists a GNU statement expression `({ s_1; ... s_k; })` starting at
 * `tokens[lp_idx]` (`(`) and `tokens[lp_idx + 1]` (`{`) before its enclosing
 * statement in CST.
 */
NO_DISCARD cdd_c_error_t gnu_unroll_hoist_stmt_expr(
    cdd_cst_tree_t *tree, struct gnu_standardizer_ctx_t *gctx, size_t lp_idx,
    size_t lbrace_idx, int current_depth, size_t *out_rbrace_idx,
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
      rc = gnu_unroll_is_preproc_tok(bt, &is_pp);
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
            rc = gnu_unroll_is_call_brace_arg(&tokens[pv - 1], &is_cba);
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
        rc = gnu_unroll_last_nonempty_tok(
            &enc_container->children[enc_stmt_idx - 1], &pl);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (!pl || pl->kind == CDD_TOKEN_SEMICOLON ||
            pl->kind == CDD_TOKEN_LBRACE || pl->kind == CDD_TOKEN_RBRACE ||
            (pl->kind == CDD_TOKEN_COLON && !in_short_circuit_or_ternary)) {
          break;
        }
        rc = gnu_unroll_is_preproc_tok(pl, &pl_is_pp);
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
            rc = gnu_unroll_is_call_brace_arg(&tokens[pv - 1], &is_cba);
            if (rc != CDD_C_SUCCESS)
              return rc;
          }
          if (!is_cba) {
            size_t sub_rb = 0;
            size_t sub_skip = 0;
            rc = gnu_unroll_hoist_stmt_expr(
                tree, gctx, nk, nlb, current_depth + 1, &sub_rb, &sub_skip);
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
    rc = gnu_unroll_collect_inner_tokens(inner_block, &inner_toks, &inner_cnt);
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
      rc = gnu_unroll_is_preproc_tok(&inner_toks[k], &is_pp);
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
          rc = gnu_unroll_parse_scalar_decl(
              gctx, inner_block, &inner_toks[stmt_starts[k]],
              stmt_ends[k] - stmt_starts[k], &is_d, &is_sc, &vtmp, &has_in,
              &in_s);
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
    rc = gnu_unroll_classify_final_stmt(
        gctx, inner_block, inner_toks, stmt_starts[num_stmts - 1],
        stmt_ends[num_stmts - 1], inner_vars, num_inner_vars, tokens, lp_idx,
        &is_void_final, val_type, sizeof(val_type));
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(inner_toks);
      return rc;
    }
  }

  if (current_depth > 0) {
    rc = gnu_unroll_guard_label_before_preproc(tree, tokens, lp_idx);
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
    rc = gnu_unroll_is_void_stmt_context(tokens, lp_idx, rparen_idx, &outer_lp,
                                         &outer_rp, &semi_idx, &is_void_ctx);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(inner_toks);
      return rc;
    }
    if (is_void_ctx) {
      if (!is_void_final) {
        int has_top_sfx = 0;
        int has_ident = 0;
        rc = gnu_unroll_classify_void_final_expr(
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
        rc = gnu_unroll_parse_scalar_decl(gctx, inner_block, &inner_toks[ss],
                                          se - ss, &is_d, &is_sc, &vtmp,
                                          &has_in, &in_s);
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
      rc = gnu_unroll_find_hoist_lbrace(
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
          rc = gnu_unroll_parse_scalar_decl(gctx, inner_block, &inner_toks[ss],
                                            se - ss, &is_d, &is_sc, &vtmp,
                                            &has_in, &in_s);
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
          rc = gnu_unroll_append_tok(tree, &tokens[hoist_lb_idx], decl_sfx);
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
            rc = gnu_unroll_format_renamed_tokens(&inner_toks[ss + in_s],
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
          rc = gnu_unroll_format_renamed_tokens(&inner_toks[ss + 2],
                                                irp - (ss + 2), pvars,
                                                active_vars, cstr, ccap);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(tstr);
            C_CDD_FREE(cstr);
            C_CDD_FREE(comma_buf);
            C_CDD_FREE(inner_toks);
            return rc;
          }
          rc = gnu_unroll_format_renamed_tokens(&inner_toks[irp + 1],
                                                se - (irp + 1), pvars,
                                                active_vars, tstr, ccap);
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
          rc = gnu_unroll_format_renamed_tokens(&inner_toks[ss], se - ss, pvars,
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
      rc = gnu_unroll_append_tok(tree, &tokens[body_end], " }");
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
          rc = gnu_unroll_is_preproc_tok(ch->val.token, &tok_is_pp);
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
              rc = gnu_unroll_scan_substmt_end(tokens, total, &sk,
                                               &sub_end_semi);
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
          rc = gnu_unroll_scan_substmt_end(tokens, total, &sk, &sub_end_semi);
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
      rc = gnu_unroll_find_hoist_lbrace(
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
        rc = gnu_unroll_append_tok(tree, &tokens[hoist_lb_idx], decl_hdr);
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
      rc = gnu_unroll_splice_wrapped_block(tree, CDD_CST_UNKNOWN, "{ ",
                                           inner_block, 0, &lp_parent,
                                           sub_insert_cidx);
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
      rc = gnu_unroll_splice_wrapped_block(tree, CDD_CST_UNKNOWN, NULL,
                                           inner_block, 0, &lp_parent,
                                           after_preproc_cidx);
      if (rc != CDD_C_SUCCESS)
        return rc;
    } else {
      rc = gnu_unroll_splice_wrapped_block(tree, CDD_CST_UNKNOWN, NULL,
                                           inner_block, 0, &enc_container,
                                           enc_stmt_idx);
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

    rc = gnu_unroll_splice_wrapped_block(tree, CDD_CST_FUNCTION_DEFINITION,
                                         fn_hdr, inner_block, 1, &enc_container,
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
