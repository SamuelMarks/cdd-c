/**
 * @file c_lowering_decl_hoist.c
 * @brief C99 mixed declaration-after-statement and `for`-init block-top
 * hoisting pass.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "c_lowering_legacy_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `c_lowering_decl_hoist.c`. */
#define C_LOW_FILE_SALT 0x26000
#endif

#if defined(__DOS__) || defined(__WATCOMC__)
/** @brief Maximum nested block depth tracked during DOS for-init hoisting. */
#define CDD_FOR_BLK_DEPTH 16
/** @brief Maximum hoisted variables per block on DOS targets. */
#define CDD_FOR_BLK_VARS 8
/** @brief Maximum hoisted variable name buffer size on DOS targets. */
#define CDD_FOR_VAR_NAME_CAP 32
#else
/** @brief Maximum nested block depth tracked during for-init hoisting. */
#define CDD_FOR_BLK_DEPTH 64
/** @brief Maximum hoisted variables per block. */
#define CDD_FOR_BLK_VARS 32
/** @brief Maximum hoisted variable name buffer size. */
#define CDD_FOR_VAR_NAME_CAP 64
#endif

/**
 * @brief Records a hoisted `for`-init variable and its enclosing block-level
 * preprocessor conditional branch so mutually exclusive `#if`/`#else` branches
 * do not trigger false collision renaming.
 */
struct c_low_for_var_t {
  char name[CDD_FOR_VAR_NAME_CAP]; /**< Original loop variable identifier */
  size_t pp_open_tok; /**< Enclosing `#if*` token index (0 if unguarded) */
  int pp_branch;      /**< Branch index within `pp_open_tok` */
};

/**
 * @brief Heap-allocated scratch tables for `c_lower_mixed_decls_and_for` so
 * Windows 1 MB PE stacks (including MSVC `/Od /RTCs`) never overflow.
 */
struct c_low_mix_scratch_t {
  struct c_low_pp_frame_t for_pp_stack[CDD_PP_STACK_CAP]; /**< `for` PP stack */
  struct c_low_for_var_t blk_vars[CDD_FOR_BLK_DEPTH]
                                 [CDD_FOR_BLK_VARS]; /**< Hoisted `for` vars */
  struct c_low_pp_emit_t g_em; /**< Guarded `for` declaration emitter */
  struct c_low_pp_frame_t pp_stack[CDD_PP_STACK_CAP]; /**< Block PP stack */
  struct c_low_pp_emit_t hty_em;  /**< Hoisted typedef/struct PP emitter */
  struct c_low_pp_emit_t hall_em; /**< Hoisted variable PP emitter */
};

/* See c_lowering_legacy_internal.h for `c_lower_mixed_decls_and_for`
 * documentation. */
NO_DISCARD cdd_c_error_t
c_lower_mixed_decls_and_for(struct c_lowering_ctx_t *ctx) {
  cdd_cst_tree_t *tree = ctx->tree;
  size_t i;
  size_t blk_stack[CDD_FOR_BLK_DEPTH];
  int blk_base_pp[CDD_FOR_BLK_DEPTH];
  struct c_low_alt_pair_t alt_pairs[16];
  size_t num_alt_pairs = 0;
  int pp_save_d[16];
  struct c_low_mix_scratch_t *ms = NULL;
  struct c_low_pp_frame_t *for_pp_stack;
  unsigned int for_next_gid = 0;
  int pp_d = 0;
  size_t next_alt_lb = 0;
  struct c_low_for_var_t(*blk_vars)[CDD_FOR_BLK_VARS];
  size_t blk_var_cnt[CDD_FOR_BLK_DEPTH];
  int depth = 0;
  cdd_c_error_t rc = CDD_C_SUCCESS;

  memset(blk_base_pp, 0, sizeof(blk_base_pp));
  memset(alt_pairs, 0, sizeof(alt_pairs));
  memset(blk_var_cnt, 0, sizeof(blk_var_cnt));

  rc = gnu_malloc(sizeof(*ms), (void **)&ms);
  if (rc != CDD_C_SUCCESS)
    return rc;
  memset(ms, 0, sizeof(*ms));
  for_pp_stack = ms->for_pp_stack;
  blk_vars = ms->blk_vars;

  rc = c_low_collect_tu_macros_ctx(ctx, tree->base_tokens->tokens,
                                   tree->base_tokens->size,
                                   &ctx->tu_macro_store);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(ms);
    return rc;
  }
  ctx->active_tu_macros = &ctx->tu_macro_store;
  ctx->active_local_macros = NULL;

  /* Pass 1: Hoist `for (T i = init, j = init2; ...)` loop declarations */
  for (i = 0; i < tree->base_tokens->size; i++) {
    cdd_token_t *t = &tree->base_tokens->tokens[i];
    int eq_for = 0;
    int t_is_pp = 0;
    if (t->length == 0)
      continue;
    rc = c_low_is_pp_tok(t, &t_is_pp);
    if (rc != CDD_C_SUCCESS)
      goto out_cleanup;
    if (t_is_pp) {
      if (t->kind == CDD_TOKEN_PREPROC_IFDEF ||
          t->kind == CDD_TOKEN_PREPROC_IFNDEF) {
        pp_save_d[pp_d & 15] = depth;
      } else if (t->kind == CDD_TOKEN_PREPROC_ELSE ||
                 t->kind == CDD_TOKEN_PREPROC_ELIF) {
        if (pp_d > 0 && depth > pp_save_d[(pp_d - 1) & 15]) {
          int base_d = pp_save_d[(pp_d - 1) & 15];
          next_alt_lb = blk_stack[(size_t)base_d % CDD_FOR_BLK_DEPTH];
          depth = base_d;
        }
      } else if (t->kind == CDD_TOKEN_PREPROC_ENDIF) {
        next_alt_lb = 0;
      }
      rc = c_low_step_pp_stack(t, i, for_pp_stack, &pp_d, &for_next_gid, NULL);
      if (rc != CDD_C_SUCCESS)
        goto out_cleanup;
      continue;
    }
    if (t->kind == CDD_TOKEN_LBRACE) {
      if (i > 0 && tree->base_tokens->tokens[i - 1].kind == CDD_TOKEN_STRING)
        continue;
      if (depth < CDD_FOR_BLK_DEPTH) {
        blk_stack[depth] = i;
        blk_base_pp[depth] = pp_d;
        blk_var_cnt[depth] = 0;
        if (next_alt_lb > 0) {
          alt_pairs[num_alt_pairs & 15].lb_else = i;
          alt_pairs[num_alt_pairs & 15].lb_if = next_alt_lb;
          num_alt_pairs++;
        }
      }
      next_alt_lb = 0;
      depth++;
      continue;
    }
    if (t->kind == CDD_TOKEN_RBRACE) {
      if (depth > 0)
        depth--;
      continue;
    }
    if (depth == 0 || depth > CDD_FOR_BLK_DEPTH)
      continue;

    rc = c_low_tok_eq(t, "for", &eq_for);
    if (rc != CDD_C_SUCCESS)
      goto out_cleanup;
    if (eq_for && i + 3 < tree->base_tokens->size &&
        tree->base_tokens->tokens[i + 1].kind == CDD_TOKEN_LPAREN) {
      size_t init_s = 0;
      size_t rp_for = 0;
      size_t semi;
      int is_ty = 0;
      rc = c_low_next_nz(tree->base_tokens->tokens, i + 2,
                         tree->base_tokens->size, &init_s);
      if (rc != CDD_C_SUCCESS)
        goto out_cleanup;
      rc = c_low_find_matching_delim(tree->base_tokens->tokens, i + 1,
                                     tree->base_tokens->size, &rp_for);
      if (rc != CDD_C_SUCCESS)
        goto out_cleanup;
      semi = init_s;
      while (semi < rp_for &&
             tree->base_tokens->tokens[semi].kind != CDD_TOKEN_SEMICOLON)
        semi++;
      if (semi >= rp_for || rp_for >= tree->base_tokens->size)
        continue;
      ctx->active_tok_idx = init_s;
      rc = c_low_tok_is_type_starter(ctx, &tree->base_tokens->tokens[init_s],
                                     &is_ty);
      if (rc != CDD_C_SUCCESS)
        goto out_cleanup;
      if (!is_ty) {
        rc = c_low_is_syntactic_decl_head(ctx, tree->base_tokens->tokens,
                                          init_s, semi + 1, &is_ty);
        if (rc != CDD_C_SUCCESS)
          goto out_cleanup;
      }
      if (is_ty) {
        size_t spec_e = init_s;
        char *base_ty_ptr = NULL;
        char *base_ty_nonconst = NULL;
        struct c_low_strbuf_t hoist_sb;
        struct c_low_strbuf_t asgn_sb;
        struct c_low_strbuf_t g_sb;
        int first_a = 1;
        int base_pp = blk_base_pp[depth - 1];
        size_t cur_pp_open = (pp_d > base_pp && base_pp < CDD_PP_STACK_CAP)
                                 ? for_pp_stack[base_pp].open_tok_idx
                                 : 0;
        int cur_pp_br = (pp_d > base_pp && base_pp < CDD_PP_STACK_CAP)
                            ? for_pp_stack[base_pp].branch_idx
                            : 0;

        memset(&hoist_sb, 0, sizeof(hoist_sb));
        memset(&asgn_sb, 0, sizeof(asgn_sb));
        memset(&g_sb, 0, sizeof(g_sb));

        /* Advance `spec_e` across all leading type specifiers */
        rc = c_low_next_nz(tree->base_tokens->tokens, init_s, semi, &spec_e);
        if (rc != CDD_C_SUCCESS)
          goto out_cleanup;
        while (spec_e < semi) {
          int prev_tag = 0;
          if (spec_e > init_s) {
            rc = c_low_is_tag_kw(&tree->base_tokens->tokens[spec_e - 1],
                                 &prev_tag);
            if (rc != CDD_C_SUCCESS)
              goto out_cleanup;
          }
          if (!prev_tag) {
            int st_m = 0;
            rc = c_low_tok_is_type_starter(
                ctx, &tree->base_tokens->tokens[spec_e], &st_m);
            if (rc != CDD_C_SUCCESS)
              goto out_cleanup;
            if (!st_m && spec_e + 1 < semi) {
              int sp_id = 0;
              rc = c_low_is_ident_tok(&tree->base_tokens->tokens[spec_e],
                                      &sp_id);
              if (rc != CDD_C_SUCCESS)
                goto out_cleanup;
              if (sp_id) {
                if (tree->base_tokens->tokens[spec_e + 1].kind ==
                    CDD_TOKEN_STAR) {
                  st_m = 1;
                } else {
                  rc = c_low_is_ident_tok(
                      &tree->base_tokens->tokens[spec_e + 1], &st_m);
                  if (rc != CDD_C_SUCCESS)
                    goto out_cleanup;
                }
              }
            }
            if (!st_m)
              break;
            if (spec_e + 1 < semi &&
                (tree->base_tokens->tokens[spec_e + 1].kind ==
                     CDD_TOKEN_ASSIGN ||
                 tree->base_tokens->tokens[spec_e + 1].kind ==
                     CDD_TOKEN_COMMA)) {
              break;
            }
          }
          rc = c_low_next_nz(tree->base_tokens->tokens, spec_e + 1, semi,
                             &spec_e);
          if (rc != CDD_C_SUCCESS)
            goto out_cleanup;
        }
        if (spec_e >= semi)
          continue;

        rc = c_low_format_hoisted_decl_slice(tree->base_tokens->tokens, init_s,
                                             spec_e, NULL, 0, 0, 0, (size_t)-1,
                                             0, &base_ty_ptr);
        if (rc != CDD_C_SUCCESS)
          goto out_cleanup;
        rc = c_low_format_hoisted_decl_slice(tree->base_tokens->tokens, init_s,
                                             spec_e, NULL, 1, 0, 0, (size_t)-1,
                                             0, &base_ty_nonconst);
        if (rc != CDD_C_SUCCESS) {
          C_CDD_FREE(base_ty_ptr);
          goto out_cleanup;
        }

        /* Parse comma-separated declarators `[*]* [const] name [= expr]` */
        {
          size_t ds = spec_e;
          while (ds < semi) {
            size_t de = ds;
            int dpd = 0;
            size_t eq_k = 0;
            size_t nm_k = 0;
            int found_nm = 0;
            char stars[16];
            size_t st_l = 0;
            size_t k;

            while (de < semi) {
              if (tree->base_tokens->tokens[de].kind == CDD_TOKEN_LPAREN ||
                  tree->base_tokens->tokens[de].kind == CDD_TOKEN_LBRACKET)
                dpd++;
              else if (tree->base_tokens->tokens[de].kind == CDD_TOKEN_RPAREN ||
                       tree->base_tokens->tokens[de].kind == CDD_TOKEN_RBRACKET)
                dpd--;
              else if (dpd == 0 &&
                       tree->base_tokens->tokens[de].kind == CDD_TOKEN_COMMA)
                break;
              else if (dpd == 0 && eq_k == 0 &&
                       tree->base_tokens->tokens[de].kind == CDD_TOKEN_ASSIGN)
                eq_k = de;
              de++;
            }
            for (k = ds; k < (eq_k ? eq_k : de); k++) {
              if (tree->base_tokens->tokens[k].kind == CDD_TOKEN_STAR &&
                  st_l + 1 < sizeof(stars)) {
                stars[st_l++] = '*';
              } else {
                int k_id = 0;
                rc = c_low_is_ident_tok(&tree->base_tokens->tokens[k], &k_id);
                if (rc != CDD_C_SUCCESS)
                  goto for_cleanup;
                if (k_id) {
                  int k_cvr = 0;
                  rc = c_low_is_cvr_qual_tok(&tree->base_tokens->tokens[k],
                                             &k_cvr);
                  if (rc != CDD_C_SUCCESS)
                    goto for_cleanup;
                  if (!k_cvr) {
                    nm_k = k;
                    found_nm = 1;
                  }
                }
              }
            }
            stars[st_l] = '\0';
            if (found_nm && tree->base_tokens->tokens[nm_k].length < 56) {
              char orig_nm[64];
              char eff_nm[96];
              size_t vi;
              int collide = 0;
              size_t body_end = rp_for + 1;
              size_t rk;
              const char *use_bty =
                  (st_l == 0 && eq_k > 0) ? base_ty_nonconst : base_ty_ptr;

              memcpy(orig_nm, tree->base_tokens->tokens[nm_k].start,
                     tree->base_tokens->tokens[nm_k].length);
              orig_nm[tree->base_tokens->tokens[nm_k].length] = '\0';
              for (vi = 0; vi < blk_var_cnt[depth - 1]; vi++) {
                const struct c_low_for_var_t *fv = &blk_vars[depth - 1][vi];
                if (strcmp(fv->name, orig_nm) == 0) {
                  if (cur_pp_open != 0 && fv->pp_open_tok == cur_pp_open &&
                      fv->pp_branch != cur_pp_br) {
                    continue;
                  }
                  collide = 1;
                  break;
                }
              }

              rc = c_low_find_stmt_end(tree->base_tokens->tokens, rp_for + 1,
                                       tree->base_tokens->size, &body_end);
              if (rc != CDD_C_SUCCESS)
                goto for_cleanup;

              if (!collide) {
                size_t blk_lb = blk_stack[depth - 1];
                size_t blk_rb = 0;
                size_t scan_s = blk_lb + 1;
                size_t ck;
                size_t ck_open_tok[16];
                int ck_br[16];
                int ck_d = 0;
                memset(ck_open_tok, 0, sizeof(ck_open_tok));
                memset(ck_br, 0, sizeof(ck_br));
                rc = c_low_find_matching_rbrace(tree->base_tokens->tokens,
                                                blk_lb, tree->base_tokens->size,
                                                &blk_rb);
                if (rc != CDD_C_SUCCESS)
                  goto for_cleanup;
                if (blk_lb > 0 && tree->base_tokens->tokens[blk_lb - 1].kind ==
                                      CDD_TOKEN_RPAREN) {
                  size_t pk = blk_lb - 1;
                  int ppd = 1;
                  while (pk > 0 && ppd > 0) {
                    pk--;
                    if (tree->base_tokens->tokens[pk].kind == CDD_TOKEN_RPAREN)
                      ppd++;
                    else if (tree->base_tokens->tokens[pk].kind ==
                             CDD_TOKEN_LPAREN)
                      ppd--;
                  }
                  scan_s = pk + 1;
                }
                for (ck = scan_s; ck < blk_rb; ck++) {
                  const cdd_token_t *ctk;
                  int eq_f = 0;
                  int ctk_id = 0;
                  int ctk_pp = 0;
                  if (ck == blk_lb || tree->base_tokens->tokens[ck].length == 0)
                    continue;
                  ctk = &tree->base_tokens->tokens[ck];
                  rc = c_low_is_pp_tok(ctk, &ctk_pp);
                  if (rc != CDD_C_SUCCESS)
                    goto for_cleanup;
                  if (ctk_pp) {
                    if (ctk->kind == CDD_TOKEN_PREPROC_IFDEF ||
                        ctk->kind == CDD_TOKEN_PREPROC_IFNDEF) {
                      ck_open_tok[ck_d & 15] = ck;
                      ck_br[ck_d & 15] = 0;
                      ck_d++;
                    } else if (ctk->kind == CDD_TOKEN_PREPROC_ELIF ||
                               ctk->kind == CDD_TOKEN_PREPROC_ELSE) {
                      if (ck_d > 0)
                        ck_br[(ck_d - 1) & 15]++;
                    } else if (ctk->kind == CDD_TOKEN_PREPROC_ENDIF &&
                               ck_d > 0) {
                      ck_d--;
                    }
                    continue;
                  }
                  if (cur_pp_open != 0 && ck_d > 0 &&
                      ck_open_tok[0] == cur_pp_open && ck_br[0] != cur_pp_br) {
                    continue;
                  }
                  if (ck == i) {
                    ck = body_end - 1;
                    continue;
                  }
                  rc = c_low_tok_eq(ctk, "for", &eq_f);
                  if (rc != CDD_C_SUCCESS)
                    goto for_cleanup;
                  if (eq_f && ck + 2 < blk_rb &&
                      tree->base_tokens->tokens[ck + 1].kind ==
                          CDD_TOKEN_LPAREN) {
                    size_t sib_end = ck + 1;
                    rc = c_low_find_stmt_end(tree->base_tokens->tokens, ck,
                                             blk_rb, &sib_end);
                    if (rc != CDD_C_SUCCESS)
                      goto for_cleanup;
                    ck = sib_end - 1;
                    continue;
                  }
                  rc = c_low_is_ident_tok(ctk, &ctk_id);
                  if (rc != CDD_C_SUCCESS)
                    goto for_cleanup;
                  if (ctk_id) {
                    int eq_on = 0;
                    rc = c_low_tok_eq(ctk, orig_nm, &eq_on);
                    if (rc != CDD_C_SUCCESS)
                      goto for_cleanup;
                    if (eq_on &&
                        tree->base_tokens->tokens[ck - 1].kind !=
                            CDD_TOKEN_DOT &&
                        tree->base_tokens->tokens[ck - 1].kind !=
                            CDD_TOKEN_ARROW) {
                      collide = 1;
                      break;
                    }
                  }
                }
              }

              if (collide) {
                CDD_SNPRINTF(eff_nm, sizeof(eff_nm), "__cdd_for_%s_%d", orig_nm,
                             ++ctx->for_idx);
                for (rk = de + 1; rk < body_end; rk++) {
                  cdd_token_t *rtk = &tree->base_tokens->tokens[rk];
                  int eq_rf = 0;
                  int rtk_id = 0;
                  if (rk > rp_for) {
                    rc = c_low_tok_eq(rtk, "for", &eq_rf);
                    if (rc != CDD_C_SUCCESS)
                      goto for_cleanup;
                  }
                  if (eq_rf && tree->base_tokens->tokens[rk + 1].kind ==
                                   CDD_TOKEN_LPAREN) {
                    size_t isemi = rk + 2;
                    int redecl = 0;
                    int in_ty = 0;
                    while (isemi < body_end &&
                           tree->base_tokens->tokens[isemi].kind !=
                               CDD_TOKEN_SEMICOLON)
                      isemi++;
                    ctx->active_tok_idx = rk + 2;
                    rc = c_low_tok_is_type_starter(
                        ctx, &tree->base_tokens->tokens[rk + 2], &in_ty);
                    if (rc != CDD_C_SUCCESS)
                      goto for_cleanup;
                    if (!in_ty && isemi < body_end) {
                      rc = c_low_is_syntactic_decl_head(
                          ctx, tree->base_tokens->tokens, rk + 2, isemi + 1,
                          &in_ty);
                      if (rc != CDD_C_SUCCESS)
                        goto for_cleanup;
                    }
                    if (in_ty && isemi < body_end) {
                      size_t sk2;
                      for (sk2 = rk + 2; sk2 < isemi; sk2++) {
                        int eq_sk = 0;
                        rc = c_low_tok_eq(&tree->base_tokens->tokens[sk2],
                                          orig_nm, &eq_sk);
                        if (rc != CDD_C_SUCCESS)
                          goto for_cleanup;
                        if (eq_sk && (tree->base_tokens->tokens[sk2 + 1].kind ==
                                          CDD_TOKEN_ASSIGN ||
                                      tree->base_tokens->tokens[sk2 + 1].kind ==
                                          CDD_TOKEN_COMMA ||
                                      tree->base_tokens->tokens[sk2 + 1].kind ==
                                          CDD_TOKEN_SEMICOLON)) {
                          redecl = 1;
                          break;
                        }
                      }
                    }
                    if (redecl) {
                      size_t inner_end = rk + 1;
                      rc = c_low_find_stmt_end(tree->base_tokens->tokens, rk,
                                               body_end, &inner_end);
                      if (rc != CDD_C_SUCCESS)
                        goto for_cleanup;
                      rk = inner_end - 1;
                      continue;
                    }
                  }
                  rc = c_low_is_ident_tok(rtk, &rtk_id);
                  if (rc != CDD_C_SUCCESS)
                    goto for_cleanup;
                  if (rtk_id) {
                    int eq_rn = 0;
                    rc = c_low_tok_eq(rtk, orig_nm, &eq_rn);
                    if (rc != CDD_C_SUCCESS)
                      goto for_cleanup;
                    if (eq_rn && !(tree->base_tokens->tokens[rk - 1].kind ==
                                       CDD_TOKEN_DOT ||
                                   tree->base_tokens->tokens[rk - 1].kind ==
                                       CDD_TOKEN_ARROW)) {
                      const char *pr = NULL;
                      rc = cdd_pool_string_safe(tree, eff_nm, &pr);
                      if (rc != CDD_C_SUCCESS)
                        goto for_cleanup;
                      rc = replace_token_with_text(
                          tree, rtk, CDD_TOKEN_IDENTIFIER, pr, strlen(pr));
                      if (rc != CDD_C_SUCCESS)
                        goto for_cleanup;
                    }
                  }
                }
              } else {
                CDD_SNPRINTF(eff_nm, sizeof(eff_nm), "%s", orig_nm);
                if (blk_var_cnt[depth - 1] < CDD_FOR_BLK_VARS) {
                  struct c_low_for_var_t *dst_fv =
                      &blk_vars[depth - 1][blk_var_cnt[depth - 1]++];
                  CDD_SNPRINTF(dst_fv->name, CDD_FOR_VAR_NAME_CAP, "%s",
                               orig_nm);
                  dst_fv->pp_open_tok = cur_pp_open;
                  dst_fv->pp_branch = cur_pp_br;
                }
              }

              rc = c_low_sb_append_n(&hoist_sb, 6, " ", use_bty, " ", stars,
                                     eff_nm, ";");
              if (rc != CDD_C_SUCCESS)
                goto for_cleanup;
              if (eq_k > 0 && eq_k + 1 < de) {
                char *rhs_b = NULL;
                rc = c_low_slice_text_dup(tree->base_tokens->tokens, eq_k + 1,
                                          de, &rhs_b);
                if (rc != CDD_C_SUCCESS)
                  goto for_cleanup;
                rc = c_low_sb_append_n(&asgn_sb, 4, first_a ? "" : ", ", eff_nm,
                                       " = ", rhs_b);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(rhs_b);
                  goto for_cleanup;
                }
                C_CDD_FREE(rhs_b);
                first_a = 0;
              }
            }
            ds = (de < semi) ? (de + 1) : de;
          }
        }

        if (hoist_sb.len > 0) {
          if (pp_d > base_pp && base_pp < CDD_PP_STACK_CAP) {
            memset(&ms->g_em, 0, sizeof(ms->g_em));
            rc = c_low_emit_pp_decl(&g_sb, &ms->g_em, &for_pp_stack[base_pp],
                                    pp_d - base_pp, hoist_sb.data);
            if (rc != CDD_C_SUCCESS)
              goto for_cleanup;
            rc = c_low_flush_pp_emit(&g_sb, &ms->g_em);
            if (rc != CDD_C_SUCCESS)
              goto for_cleanup;
            rc = c_low_insert_hoisted_group(tree, alt_pairs, num_alt_pairs,
                                            blk_stack[depth - 1], g_sb.data);
            if (rc != CDD_C_SUCCESS)
              goto for_cleanup;
          } else {
            rc =
                c_low_insert_hoisted_group(tree, alt_pairs, num_alt_pairs,
                                           blk_stack[depth - 1], hoist_sb.data);
            if (rc != CDD_C_SUCCESS)
              goto for_cleanup;
          }
          rc = c_low_replace_span(tree, init_s, semi - 1,
                                  asgn_sb.data ? asgn_sb.data : "");
          if (rc != CDD_C_SUCCESS)
            goto for_cleanup;
        }
      for_cleanup:
        C_CDD_FREE(base_ty_ptr);
        C_CDD_FREE(base_ty_nonconst);
        rc = cdd_c_keep_err(
            rc, cdd_c_keep_err(c_low_sb_free(&g_sb),
                               cdd_c_keep_err(c_low_sb_free(&hoist_sb),
                                              c_low_sb_free(&asgn_sb))));
        if (rc != CDD_C_SUCCESS)
          goto out_cleanup;
      }
    }
  }

  /* Pass 2: Hoist mid-block variable declarations inside `{ ... }` blocks */
  {
    size_t bi;
    size_t max_alt = sizeof(alt_pairs) / sizeof(alt_pairs[0]);
    size_t alt_cap = (size_t)(num_alt_pairs < max_alt) * num_alt_pairs +
                     (size_t)(num_alt_pairs >= max_alt) * max_alt;
    for (bi = 0; bi < tree->base_tokens->size; bi++) {
      if (tree->base_tokens->tokens[bi].length > 0 &&
          tree->base_tokens->tokens[bi].kind == CDD_TOKEN_LBRACE && bi > 0) {
        enum cdd_token_kind_t prev_k = tree->base_tokens->tokens[bi - 1].kind;
        size_t br_end = 0;
        size_t grp_lbs[16];
        size_t grp_cnt = 1;
        size_t grp_idx = 0;
        int any_hdr_exec = 0;
        int split_hdr_closed = 0;
        int is_cont_brace = 0;
        size_t ap;
        size_t cur;
        size_t last_top_td_end = 0;
        int pp_depth = 0;
        unsigned int next_pp_gid = 0;
        struct c_low_pp_frame_t *pp_stack = ms->pp_stack;
        int after_label = 0;
        int seen_exec = (memchr(tree->base_tokens->tokens[bi].start, '=',
                                tree->base_tokens->tokens[bi].length) != NULL)
                            ? 1
                            : 0;
        struct c_low_strbuf_t hty_sb;
        struct c_low_strbuf_t hall_sb;
        struct c_low_strbuf_t tmp_d;

        for (ap = 0; ap < alt_cap; ap++) {
          if (alt_pairs[ap].lb_else == bi) {
            is_cont_brace = 1;
            break;
          }
        }
        if (is_cont_brace)
          continue;

        if (prev_k == CDD_TOKEN_ASSIGN || prev_k == CDD_TOKEN_COMMA ||
            prev_k == CDD_TOKEN_STRING)
          continue;
        if (prev_k == CDD_TOKEN_RPAREN) {
          size_t rb_cl = 0;
          rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, bi,
                                          tree->base_tokens->size, &rb_cl);
          if (rc != CDD_C_SUCCESS)
            goto out_cleanup;
          if (rb_cl < tree->base_tokens->size) {
            size_t ck_cl;
            int bd_cl = 1;
            int has_semi_cl = 0;
            size_t nx_cl = 0;
            for (ck_cl = bi + 1; ck_cl < rb_cl; ck_cl++) {
              if (tree->base_tokens->tokens[ck_cl].kind == CDD_TOKEN_LBRACE)
                bd_cl++;
              else if (tree->base_tokens->tokens[ck_cl].kind ==
                       CDD_TOKEN_RBRACE)
                bd_cl--;
              else if (bd_cl == 1 && tree->base_tokens->tokens[ck_cl].kind ==
                                         CDD_TOKEN_SEMICOLON) {
                has_semi_cl = 1;
                break;
              }
            }
            rc = c_low_next_nz(tree->base_tokens->tokens, rb_cl + 1,
                               tree->base_tokens->size, &nx_cl);
            if (rc != CDD_C_SUCCESS)
              goto out_cleanup;
            if (!has_semi_cl && nx_cl < tree->base_tokens->size &&
                (tree->base_tokens->tokens[nx_cl].kind == CDD_TOKEN_SEMICOLON ||
                 tree->base_tokens->tokens[nx_cl].kind == CDD_TOKEN_COMMA ||
                 tree->base_tokens->tokens[nx_cl].kind == CDD_TOKEN_DOT ||
                 tree->base_tokens->tokens[nx_cl].kind == CDD_TOKEN_ARROW)) {
              continue;
            }
          }
        }
        if (prev_k == CDD_TOKEN_IDENTIFIER ||
            prev_k == CDD_TOKEN_KEYWORD_STRUCT) {
          int is_agg = 0;
          rc = c_low_tok_is_agg_kw(&tree->base_tokens->tokens[bi - 1], &is_agg);
          if (rc != CDD_C_SUCCESS)
            goto out_cleanup;
          if (!is_agg && bi >= 2) {
            rc = c_low_tok_is_agg_kw(&tree->base_tokens->tokens[bi - 2],
                                     &is_agg);
            if (rc != CDD_C_SUCCESS)
              goto out_cleanup;
          }
          if (is_agg)
            continue;
        }

        rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, bi,
                                        tree->base_tokens->size, &br_end);
        if (rc != CDD_C_SUCCESS)
          goto out_cleanup;
        if (br_end >= tree->base_tokens->size || br_end <= bi + 1)
          continue;

        grp_lbs[0] = bi;
        for (ap = 0; ap < alt_cap; ap++) {
          size_t cand = alt_pairs[ap].lb_else;
          size_t c_root = 0;
          rc = c_low_alt_root_lb(alt_pairs, alt_cap, cand, &c_root);
          if (rc != CDD_C_SUCCESS)
            goto out_cleanup;
          if (c_root == bi)
            grp_lbs[grp_cnt++] = cand;
        }

        memset(ms->pp_stack, 0, sizeof(ms->pp_stack));
        memset(&ms->hty_em, 0, sizeof(ms->hty_em));
        memset(&ms->hall_em, 0, sizeof(ms->hall_em));
        memset(&hty_sb, 0, sizeof(hty_sb));
        memset(&hall_sb, 0, sizeof(hall_sb));
        memset(&tmp_d, 0, sizeof(tmp_d));
        memset(&ctx->local_macro_store, 0, sizeof(ctx->local_macro_store));
        ctx->active_local_macros = &ctx->local_macro_store;
        cur = bi + 1;
        while (cur < br_end) {
          /* Skip empty wiped tokens and standalone preprocessor directives,
             maintaining per-block conditional frames and mid-block `#define` /
             `#undef` tables. */
          while (cur < br_end) {
            if (tree->base_tokens->tokens[cur].length > 0) {
              int cur_pp = 0;
              enum cdd_token_kind_t pk = tree->base_tokens->tokens[cur].kind;
              rc = c_low_is_pp_tok(&tree->base_tokens->tokens[cur], &cur_pp);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;
              if (!cur_pp)
                break;
              if (pp_depth == 0 && !split_hdr_closed && grp_cnt > 1) {
                if (pk == CDD_TOKEN_PREPROC_ELIF ||
                    pk == CDD_TOKEN_PREPROC_ELSE) {
                  size_t nxt_lb;
                  if (seen_exec)
                    any_hdr_exec = 1;
                  grp_idx++;
                  nxt_lb = grp_lbs[grp_idx];
                  seen_exec =
                      (memchr(tree->base_tokens->tokens[nxt_lb].start, '=',
                              tree->base_tokens->tokens[nxt_lb].length) != NULL)
                          ? 1
                          : 0;
                  after_label = 0;
                  cur = nxt_lb + 1;
                  continue;
                }
                if (pk == CDD_TOKEN_PREPROC_ENDIF) {
                  split_hdr_closed = 1;
                  if (any_hdr_exec)
                    seen_exec = 1;
                  cur++;
                  continue;
                }
              }
              rc = c_low_step_pp_stack(&tree->base_tokens->tokens[cur], cur,
                                       pp_stack, &pp_depth, &next_pp_gid,
                                       &ctx->local_macro_store);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;
            }
            cur++;
          }
          if (cur >= br_end)
            break;

          /* Step past `default:`, `case <expr>:`, and `<ident>:` labels */
          {
            const cdd_token_t *lt = &tree->base_tokens->tokens[cur];
            int eq_def = 0;
            int eq_case = 0;
            rc = c_low_tok_eq(lt, "default", &eq_def);
            if (rc != CDD_C_SUCCESS)
              goto blk_cleanup;
            if (eq_def) {
              size_t nx_c = 0;
              rc = c_low_next_nz(tree->base_tokens->tokens, cur + 1, br_end,
                                 &nx_c);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;
              if (nx_c < br_end &&
                  tree->base_tokens->tokens[nx_c].kind == CDD_TOKEN_COLON) {
                seen_exec = 1;
                after_label = 1;
                cur = nx_c + 1;
                continue;
              }
            }
            rc = c_low_tok_eq(lt, "case", &eq_case);
            if (rc != CDD_C_SUCCESS)
              goto blk_cleanup;
            if (eq_case) {
              size_t ck_c = cur + 1;
              int cpd = 0;
              int qd = 0;
              while (ck_c < br_end) {
                enum cdd_token_kind_t ckk =
                    tree->base_tokens->tokens[ck_c].kind;
                if (ckk == CDD_TOKEN_LPAREN || ckk == CDD_TOKEN_LBRACKET)
                  cpd++;
                else if (ckk == CDD_TOKEN_RPAREN || ckk == CDD_TOKEN_RBRACKET) {
                  if (cpd > 0)
                    cpd--;
                } else if (cpd == 0 &&
                           tree->base_tokens->tokens[ck_c].length == 1 &&
                           tree->base_tokens->tokens[ck_c].start[0] == '?') {
                  qd++;
                } else if (cpd == 0 && ckk == CDD_TOKEN_COLON) {
                  if (qd > 0)
                    qd--;
                  else
                    break;
                }
                ck_c++;
              }
              if (ck_c < br_end) {
                rc = c_low_replay_pp_range(
                    tree->base_tokens->tokens, cur + 1, ck_c, pp_stack,
                    &pp_depth, &next_pp_gid, &ctx->local_macro_store);
                if (rc != CDD_C_SUCCESS)
                  goto blk_cleanup;
                seen_exec = 1;
                after_label = 1;
                cur = ck_c + 1;
                continue;
              }
            }
            {
              int lt_id = 0;
              rc = c_low_is_ident_tok(lt, &lt_id);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;
              if (lt_id) {
                size_t nx_l = 0;
                rc = c_low_next_nz(tree->base_tokens->tokens, cur + 1, br_end,
                                   &nx_l);
                if (rc != CDD_C_SUCCESS)
                  goto blk_cleanup;
                if (nx_l < br_end &&
                    tree->base_tokens->tokens[nx_l].kind == CDD_TOKEN_COLON) {
                  seen_exec = 1;
                  after_label = 1;
                  cur = nx_l + 1;
                  continue;
                }
              }
            }
          }

          if (tree->base_tokens->tokens[cur].kind == CDD_TOKEN_LBRACE) {
            size_t rb_sub = cur;
            size_t next_cur;
            rc = c_low_find_matching_rbrace(tree->base_tokens->tokens, cur,
                                            br_end, &rb_sub);
            if (rc != CDD_C_SUCCESS)
              goto blk_cleanup;
            next_cur = rb_sub + 1;
            rc = c_low_replay_pp_range(tree->base_tokens->tokens, cur + 1,
                                       next_cur, pp_stack, &pp_depth,
                                       &next_pp_gid, &ctx->local_macro_store);
            if (rc != CDD_C_SUCCESS)
              goto blk_cleanup;
            seen_exec = 1;
            after_label = 0;
            cur = next_cur;
            continue;
          }

          {
            size_t st_s = cur;
            size_t st_e = cur;
            int spd = 0;
            int has_blk_stmt = 0;
            while (st_e < br_end) {
              enum cdd_token_kind_t sk = tree->base_tokens->tokens[st_e].kind;
              if (sk == CDD_TOKEN_LPAREN || sk == CDD_TOKEN_LBRACKET)
                spd++;
              else if (sk == CDD_TOKEN_RPAREN || sk == CDD_TOKEN_RBRACKET) {
                if (spd > 0)
                  spd--;
              } else if (spd == 0 && sk == CDD_TOKEN_LBRACE) {
                size_t p_eq = 0;
                rc = c_low_prev_nz(tree->base_tokens->tokens, st_e, &p_eq);
                if (rc != CDD_C_SUCCESS)
                  goto blk_cleanup;
                if (tree->base_tokens->tokens[p_eq - 1].kind ==
                    CDD_TOKEN_ASSIGN) {
                  rc = c_low_find_matching_rbrace(tree->base_tokens->tokens,
                                                  st_e, br_end, &st_e);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                } else if (tree->base_tokens->tokens[p_eq - 1].kind ==
                           CDD_TOKEN_RPAREN) {
                  size_t rb_cl2 = 0;
                  int is_cl_br = 0;
                  size_t nx_cl2 = 0;
                  rc = c_low_find_matching_rbrace(tree->base_tokens->tokens,
                                                  st_e, br_end, &rb_cl2);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  rc = c_low_next_nz(tree->base_tokens->tokens, rb_cl2 + 1,
                                     br_end, &nx_cl2);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  if (nx_cl2 < br_end &&
                      (tree->base_tokens->tokens[nx_cl2].kind ==
                           CDD_TOKEN_SEMICOLON ||
                       tree->base_tokens->tokens[nx_cl2].kind ==
                           CDD_TOKEN_COMMA ||
                       tree->base_tokens->tokens[nx_cl2].kind ==
                           CDD_TOKEN_DOT ||
                       tree->base_tokens->tokens[nx_cl2].kind ==
                           CDD_TOKEN_ARROW)) {
                    is_cl_br = 1;
                  }
                  if (is_cl_br) {
                    st_e = rb_cl2;
                  } else {
                    st_e = rb_cl2 + 1;
                    has_blk_stmt = 1;
                    break;
                  }
                } else {
                  const cdd_token_t *s0 = &tree->base_tokens->tokens[st_s];
                  int is_agg0 = 0;
                  int is_td0 = 0;
                  rc = c_low_tok_is_agg_kw(s0, &is_agg0);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  if (!is_agg0) {
                    rc = c_low_tok_is_agg_kw(
                        &tree->base_tokens->tokens[p_eq - 1], &is_agg0);
                    if (rc != CDD_C_SUCCESS)
                      goto blk_cleanup;
                    if (!is_agg0 && p_eq - 1 > st_s &&
                        tree->base_tokens->tokens[p_eq - 1].kind ==
                            CDD_TOKEN_IDENTIFIER) {
                      size_t p_agg = 0;
                      rc = c_low_prev_nz(tree->base_tokens->tokens, p_eq - 1,
                                         &p_agg);
                      if (rc != CDD_C_SUCCESS)
                        goto blk_cleanup;
                      rc = c_low_tok_is_agg_kw(
                          &tree->base_tokens->tokens[p_agg - 1], &is_agg0);
                      if (rc != CDD_C_SUCCESS)
                        goto blk_cleanup;
                    }
                  }
                  rc = c_low_tok_eq(s0, "typedef", &is_td0);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  rc = c_low_find_matching_rbrace(tree->base_tokens->tokens,
                                                  st_e, br_end, &st_e);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  st_e++;
                  if ((is_agg0 | is_td0) == 0) {
                    has_blk_stmt = 1;
                    break;
                  }
                  continue;
                }
              } else if (spd == 0 && sk == CDD_TOKEN_SEMICOLON) {
                break;
              }
              st_e++;
            }

            if (has_blk_stmt || st_e >= br_end) {
              size_t next_cur = has_blk_stmt ? st_e : (st_e + 1);
              if (next_cur > br_end)
                next_cur = br_end;
              rc = c_low_replay_pp_range(tree->base_tokens->tokens, st_s + 1,
                                         next_cur, pp_stack, &pp_depth,
                                         &next_pp_gid, &ctx->local_macro_store);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;
              seen_exec = 1;
              after_label = 0;
              cur = next_cur;
              continue;
            }

            {
              const cdd_token_t *ft = &tree->base_tokens->tokens[st_s];
              int is_decl = 0;
              int is_static_or_td = 0;
              int is_type_def = 0;
              int ft_is_agg = 0;
              ctx->active_tok_idx = st_s;
              rc = c_low_tok_is_agg_kw(ft, &ft_is_agg);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;

              if (ft->kind == CDD_TOKEN_IDENTIFIER &&
                  ((ft->length == 7 && memcmp(ft->start, "typedef", 7) == 0) ||
                   (ft->length == 6 && memcmp(ft->start, "static", 6) == 0) ||
                   (ft->length == 6 && memcmp(ft->start, "extern", 6) == 0))) {
                is_decl = 1;
                is_static_or_td = 1;
                if (ft->length == 7)
                  is_type_def = 1;
              } else if (ft_is_agg &&
                         tree->base_tokens->tokens[st_e - 1].kind ==
                             CDD_TOKEN_RBRACE &&
                         (tree->base_tokens->tokens[st_s + 1].kind ==
                              CDD_TOKEN_LBRACE ||
                          tree->base_tokens->tokens[st_s + 2].kind ==
                              CDD_TOKEN_LBRACE)) {
                is_decl = 1;
                is_static_or_td = 1;
                is_type_def = 1;
              } else {
                rc = c_low_tok_is_type_starter(ctx, ft, &is_decl);
                if (rc != CDD_C_SUCCESS)
                  goto blk_cleanup;
                if (!is_decl) {
                  rc = c_low_is_syntactic_decl_head(
                      ctx, tree->base_tokens->tokens, st_s, st_e + 1, &is_decl);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                }
              }

              if (is_decl && !is_static_or_td &&
                  !(ft->length >= 10 &&
                    memcmp(ft->start, "__declspec", 10) == 0) &&
                  !(ft->length == 8 && memcmp(ft->start, "_Alignas", 8) == 0)) {
                enum cdd_token_kind_t nk =
                    tree->base_tokens->tokens[st_s + 1].kind;
                if (nk == CDD_TOKEN_ASSIGN || nk == CDD_TOKEN_LPAREN ||
                    nk == CDD_TOKEN_SEMICOLON || nk == CDD_TOKEN_PLUS ||
                    nk == CDD_TOKEN_MINUS || nk == CDD_TOKEN_DOT ||
                    nk == CDD_TOKEN_ARROW || nk == CDD_TOKEN_COLON) {
                  is_decl = 0;
                }
              }

              if (!is_decl) {
                seen_exec = 1;
                after_label = 0;
              } else {
                int nonconst_c89_agg = 0;
                if (!seen_exec && !is_static_or_td) {
                  size_t ak;
                  int in_agg_b = 0;
                  for (ak = st_s; ak < st_e; ak++) {
                    if (ctx->is_iso_c89 &&
                        tree->base_tokens->tokens[ak].kind ==
                            CDD_TOKEN_ASSIGN &&
                        tree->base_tokens->tokens[ak + 1].kind ==
                            CDD_TOKEN_LBRACE) {
                      in_agg_b = 1;
                    } else if (in_agg_b &&
                               (tree->base_tokens->tokens[ak].kind ==
                                    CDD_TOKEN_DOT ||
                                tree->base_tokens->tokens[ak].kind ==
                                    CDD_TOKEN_ARROW)) {
                      nonconst_c89_agg = 1;
                      break;
                    }
                    if (ak + 2 < st_e &&
                        tree->base_tokens->tokens[ak].kind ==
                            CDD_TOKEN_RBRACKET &&
                        tree->base_tokens->tokens[ak + 1].kind ==
                            CDD_TOKEN_ASSIGN &&
                        tree->base_tokens->tokens[ak + 2].kind ==
                            CDD_TOKEN_LPAREN) {
                      size_t pend = ak + 2;
                      int ppd2 = 0;
                      size_t slen = 0;
                      char *clit = NULL;
                      int swrap = 0;
                      int sinit = 0;
                      while (pend < st_e) {
                        enum cdd_token_kind_t pk2 =
                            tree->base_tokens->tokens[pend].kind;
                        if (pk2 == CDD_TOKEN_LPAREN ||
                            pk2 == CDD_TOKEN_LBRACKET)
                          ppd2++;
                        else if (pk2 == CDD_TOKEN_RPAREN ||
                                 pk2 == CDD_TOKEN_RBRACKET)
                          ppd2--;
                        else if (ppd2 == 0 && pk2 == CDD_TOKEN_COMMA)
                          break;
                        pend++;
                      }
                      rc = c_low_parse_str_array_init(
                          tree->base_tokens->tokens, ak + 2, pend, "char",
                          &slen, &clit, &swrap, &sinit);
                      if (rc != CDD_C_SUCCESS)
                        goto blk_cleanup;
                      if (sinit) {
                        rc = c_low_replace_span(tree, ak + 2, pend - 1, clit);
                        if (rc != CDD_C_SUCCESS) {
                          C_CDD_FREE(clit);
                          goto blk_cleanup;
                        }
                        C_CDD_FREE(clit);
                      }
                    }
                  }
                }
                if (!seen_exec && !nonconst_c89_agg) {
                  if (((int)is_type_def & (int)(pp_depth == 0)) != 0)
                    last_top_td_end = st_e;
                  rc = c_low_replay_pp_range(
                      tree->base_tokens->tokens, st_s + 1, st_e + 1, pp_stack,
                      &pp_depth, &next_pp_gid, &ctx->local_macro_store);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  cur = st_e + 1;
                  continue;
                }
                if (is_static_or_td) {
                  char *full_d = NULL;
                  struct c_low_strbuf_t *dst_sb =
                      is_type_def ? &hty_sb : &hall_sb;
                  struct c_low_pp_emit_t *dst_em =
                      is_type_def ? &ms->hty_em : &ms->hall_em;
                  const char *in_repl = after_label ? ";" : "";
                  rc = c_low_format_hoisted_decl_slice(
                      tree->base_tokens->tokens, st_s, st_e + 1,
                      &ctx->local_macro_store, 0, 0, 0, (size_t)-1, 0, &full_d);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  rc = c_low_sb_append_n(&tmp_d, 2, " ", full_d);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(full_d);
                    goto blk_cleanup;
                  }
                  C_CDD_FREE(full_d);
                  rc = c_low_emit_pp_decl(dst_sb, dst_em, pp_stack, pp_depth,
                                          tmp_d.data);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  rc = c_low_sb_free(&tmp_d);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  rc = c_low_replace_span(tree, st_s, st_e, in_repl);
                  if (rc != CDD_C_SUCCESS)
                    goto blk_cleanup;
                  after_label = 0;
                } else {
                  /* Split `BaseType [*]* v1 [= e1], [*]* v2[N] [= e2];` */
                  size_t sp_e = st_s;
                  while (sp_e < st_e) {
                    int stm = 0;
                    if (tree->base_tokens->tokens[sp_e].length == 0) {
                      sp_e++;
                      continue;
                    }
                    if (sp_e > st_s) {
                      int prev_tag = 0;
                      rc = c_low_is_tag_kw(&tree->base_tokens->tokens[sp_e - 1],
                                           &prev_tag);
                      if (rc != CDD_C_SUCCESS)
                        goto blk_cleanup;
                      if (prev_tag) {
                        sp_e++;
                        continue;
                      }
                    }
                    rc = c_low_tok_is_type_starter(
                        ctx, &tree->base_tokens->tokens[sp_e], &stm);
                    if (rc != CDD_C_SUCCESS)
                      goto blk_cleanup;
                    if (!stm && sp_e + 1 < st_e) {
                      int sp_id = 0;
                      rc = c_low_is_ident_tok(&tree->base_tokens->tokens[sp_e],
                                              &sp_id);
                      if (rc != CDD_C_SUCCESS)
                        goto blk_cleanup;
                      if (sp_id) {
                        if (tree->base_tokens->tokens[sp_e + 1].kind ==
                            CDD_TOKEN_STAR) {
                          stm = 1;
                        } else {
                          rc = c_low_is_ident_tok(
                              &tree->base_tokens->tokens[sp_e + 1], &stm);
                          if (rc != CDD_C_SUCCESS)
                            goto blk_cleanup;
                        }
                      }
                    }
                    if (!stm)
                      break;
                    if (sp_e + 1 < st_e &&
                        tree->base_tokens->tokens[sp_e + 1].kind ==
                            CDD_TOKEN_LPAREN) {
                      int eq_ds = 0;
                      rc = c_low_tok_eq(&tree->base_tokens->tokens[sp_e],
                                        "__declspec", &eq_ds);
                      if (rc != CDD_C_SUCCESS)
                        goto blk_cleanup;
                      if (eq_ds) {
                        size_t md_ds = 0;
                        rc = c_low_find_matching_delim(
                            tree->base_tokens->tokens, sp_e + 1, st_e, &md_ds);
                        if (rc != CDD_C_SUCCESS)
                          goto blk_cleanup;
                        sp_e = md_ds + 1;
                        continue;
                      }
                    }
                    if (tree->base_tokens->tokens[sp_e + 1].kind ==
                            CDD_TOKEN_ASSIGN ||
                        tree->base_tokens->tokens[sp_e + 1].kind ==
                            CDD_TOKEN_COMMA ||
                        tree->base_tokens->tokens[sp_e + 1].kind ==
                            CDD_TOKEN_SEMICOLON ||
                        tree->base_tokens->tokens[sp_e + 1].start[0] == '[') {
                      break;
                    }
                    sp_e++;
                  }

                  if (sp_e > st_s && sp_e < st_e) {
                    size_t ds2 = sp_e;
                    int in_place_wiped = 0;
                    char *bty_orig = NULL;
                    char *bty_nonconst = NULL;
                    struct c_low_strbuf_t asgn_sb;
                    struct c_low_strbuf_t h_one;

                    memset(&asgn_sb, 0, sizeof(asgn_sb));
                    memset(&h_one, 0, sizeof(h_one));
                    rc = c_low_format_hoisted_decl_slice(
                        tree->base_tokens->tokens, st_s, sp_e,
                        &ctx->local_macro_store, 0, 0, 0, (size_t)-1, 0,
                        &bty_orig);
                    if (rc != CDD_C_SUCCESS)
                      goto decl_loop_fail;
                    rc = c_low_format_hoisted_decl_slice(
                        tree->base_tokens->tokens, st_s, sp_e,
                        &ctx->local_macro_store, 1, 0, 0, (size_t)-1, 0,
                        &bty_nonconst);
                    if (rc != CDD_C_SUCCESS)
                      goto decl_loop_fail;

                    while (ds2 < st_e) {
                      size_t de2 = ds2;
                      int dpd = 0;
                      size_t eq2 = 0;
                      size_t decl_end2;
                      size_t nm2 = 0;
                      int fnm2 = 0;
                      int has_star2 = 0;
                      size_t last_star2 = 0;
                      size_t first_lbr2 = (size_t)-1;
                      int is_unsized_arr = 0;
                      int has_second_lbr = 0;
                      int inferred_arr_n = 0;
                      int is_str_arr_init = 0;
                      size_t str_arr_len = 0;
                      char *str_clean_lit = NULL;
                      int str_wrapped = 0;
                      size_t strip_c_from = 0;
                      size_t strip_c_to = 0;
                      char *decl_part = NULL;
                      size_t k2;

                      while (de2 < st_e) {
                        if (tree->base_tokens->tokens[de2].kind ==
                                CDD_TOKEN_LPAREN ||
                            tree->base_tokens->tokens[de2].kind ==
                                CDD_TOKEN_LBRACE ||
                            tree->base_tokens->tokens[de2].kind ==
                                CDD_TOKEN_LBRACKET)
                          dpd++;
                        else if (tree->base_tokens->tokens[de2].kind ==
                                     CDD_TOKEN_RPAREN ||
                                 tree->base_tokens->tokens[de2].kind ==
                                     CDD_TOKEN_RBRACE ||
                                 tree->base_tokens->tokens[de2].kind ==
                                     CDD_TOKEN_RBRACKET)
                          dpd--;
                        else if (dpd == 0 &&
                                 tree->base_tokens->tokens[de2].kind ==
                                     CDD_TOKEN_COMMA)
                          break;
                        else if (dpd == 0 && eq2 == 0 &&
                                 tree->base_tokens->tokens[de2].kind ==
                                     CDD_TOKEN_ASSIGN)
                          eq2 = de2;
                        de2++;
                      }
                      decl_end2 = eq2 ? eq2 : de2;
                      for (k2 = ds2; k2 < decl_end2; k2++) {
                        const cdd_token_t *tk2 = &tree->base_tokens->tokens[k2];
                        if (tk2->length == 0)
                          continue;
                        if (tk2->start[0] == '[') {
                          size_t bk;
                          first_lbr2 = k2;
                          if (tree->base_tokens->tokens[k2 + 1].kind ==
                              CDD_TOKEN_RBRACKET) {
                            is_unsized_arr = 1;
                          }
                          for (bk = k2 + 1; bk < decl_end2; bk++) {
                            if (tree->base_tokens->tokens[bk].start[0] == '[') {
                              has_second_lbr = 1;
                              break;
                            }
                          }
                          break;
                        }
                        if (tk2->kind == CDD_TOKEN_STAR) {
                          has_star2 = 1;
                          last_star2 = k2;
                        } else {
                          int tk2_id = 0;
                          rc = c_low_is_ident_tok(tk2, &tk2_id);
                          if (rc != CDD_C_SUCCESS)
                            goto decl_loop_fail;
                          if (tk2_id) {
                            int tk2_cvr = 0;
                            rc = c_low_is_cvr_qual_tok(tk2, &tk2_cvr);
                            if (rc != CDD_C_SUCCESS)
                              goto decl_loop_fail;
                            if (!tk2_cvr) {
                              nm2 = k2;
                              fnm2 = 1;
                            }
                          }
                        }
                      }

                      if (first_lbr2 != (size_t)-1 && !has_second_lbr &&
                          !has_star2 && eq2 > 0 && eq2 + 1 < de2) {
                        rc = c_low_parse_str_array_init(
                            tree->base_tokens->tokens, eq2 + 1, de2,
                            bty_nonconst, &str_arr_len, &str_clean_lit,
                            &str_wrapped, &is_str_arr_init);
                        if (rc != CDD_C_SUCCESS)
                          goto decl_loop_fail;
                        if (is_str_arr_init && is_unsized_arr) {
                          inferred_arr_n = (int)str_arr_len;
                        }
                      }

                      /* Infer explicit `[N]` array bound for mid-block unsized
                         `arr[] = { ... }` declarations! */
                      if (is_unsized_arr && !is_str_arr_init && eq2 > 0 &&
                          tree->base_tokens->tokens[eq2 + 1].kind ==
                              CDD_TOKEN_LBRACE) {
                        size_t ck = eq2 + 2;
                        size_t rbk_nz = 0;
                        size_t rbk;
                        int cnt = 0;
                        rc = c_low_prev_nz(tree->base_tokens->tokens, de2,
                                           &rbk_nz);
                        if (rc != CDD_C_SUCCESS) {
                          C_CDD_FREE(str_clean_lit);
                          goto decl_loop_fail;
                        }
                        rbk = rbk_nz - 1;
                        while (ck < rbk) {
                          size_t ce = 0;
                          int is_sep = 0;
                          rc = c_low_is_init_sep_or_pp(
                              &tree->base_tokens->tokens[ck], &is_sep);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            goto decl_loop_fail;
                          }
                          if (is_sep) {
                            ck++;
                            continue;
                          }
                          rc = c_low_scan_init_item_end(
                              tree->base_tokens->tokens, ck, rbk, 1, &ce);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            goto decl_loop_fail;
                          }
                          cnt++;
                          rc = c_low_step_past_comma(tree->base_tokens->tokens,
                                                     ce, rbk, &ck);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            goto decl_loop_fail;
                          }
                        }
                        inferred_arr_n = (cnt > 0) ? cnt : 1;
                      }

                      if (eq2 > 0 && fnm2) {
                        strip_c_from = has_star2 ? (last_star2 + 1) : ds2;
                        strip_c_to = nm2;
                      }
                      rc = c_low_format_hoisted_decl_slice(
                          tree->base_tokens->tokens, ds2, decl_end2,
                          &ctx->local_macro_store, 0, strip_c_from, strip_c_to,
                          is_unsized_arr ? first_lbr2 : (size_t)-1,
                          inferred_arr_n, &decl_part);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(str_clean_lit);
                        goto decl_loop_fail;
                      }

                      if (decl_part[0] != '\0') {
                        const char *eff_bty =
                            (eq2 > 0 && !has_star2) ? bty_nonconst : bty_orig;
                        rc = c_low_sb_append_n(&h_one, 5, " ", eff_bty, " ",
                                               decl_part, ";");
                        if (rc != CDD_C_SUCCESS) {
                          C_CDD_FREE(str_clean_lit);
                          C_CDD_FREE(decl_part);
                          goto decl_loop_fail;
                        }
                        rc = c_low_emit_pp_decl(&hall_sb, &ms->hall_em,
                                                pp_stack, pp_depth, h_one.data);
                        if (rc != CDD_C_SUCCESS) {
                          C_CDD_FREE(str_clean_lit);
                          C_CDD_FREE(decl_part);
                          goto decl_loop_fail;
                        }
                        rc = c_low_sb_free(&h_one);
                        if (rc != CDD_C_SUCCESS) {
                          C_CDD_FREE(str_clean_lit);
                          C_CDD_FREE(decl_part);
                          goto decl_loop_fail;
                        }
                      }

                      if (eq2 > 0 && fnm2 && eq2 + 1 < de2) {
                        const cdd_token_t *init_tk =
                            &tree->base_tokens->tokens[eq2 + 1];
                        int is_lit_brace =
                            (init_tk->kind == CDD_TOKEN_LBRACE ||
                             (init_tk->length > 0 && init_tk->start[0] == '{'));
                        int is_macro_brace = 0;
                        if (!is_lit_brace &&
                            init_tk->kind == CDD_TOKEN_IDENTIFIER) {
                          const struct c_low_tu_macro_t *im = NULL;
                          rc = c_low_find_macro(&ctx->tu_macro_store,
                                                (const char *)init_tk->start,
                                                init_tk->length, &im);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          if (im != NULL && im->body[0] == '{') {
                            is_macro_brace = 1;
                          }
                        }
                        if (is_str_arr_init) {
                          char vnm[96];
                          int st_id = ++ctx->cl_idx;
                          char st_nm[48];
                          char k_nm[48];
                          CDD_SNPRINTF(st_nm, sizeof(st_nm), "__cdd_str_%d",
                                       st_id);
                          CDD_SNPRINTF(k_nm, sizeof(k_nm), "__cdd_k_%d", st_id);
                          rc = c_low_slice_text(tree->base_tokens->tokens, nm2,
                                                nm2 + 1, vnm, sizeof(vnm));
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          rc = c_low_sb_append_n(
                              &asgn_sb, 35, asgn_sb.len > 0 ? " " : "",
                              "{ static const ", bty_nonconst, " ", st_nm,
                              "[] = ", str_clean_lit, "; unsigned int ", k_nm,
                              "; for (", k_nm, " = 0; ", k_nm,
                              " < (unsigned int)(sizeof(", vnm, ") / sizeof(",
                              vnm, "[0])); ", k_nm, "++) ", vnm, "[", k_nm,
                              "] = (", k_nm, " < (unsigned int)(sizeof(", st_nm,
                              ") / sizeof(", st_nm, "[0]))) ? ", st_nm, "[",
                              k_nm, "] : (", bty_nonconst);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          rc = c_low_sb_append(&asgn_sb, ")0; }");
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                        } else if (is_lit_brace || is_macro_brace) {
                          char vnm[96];
                          const char *arr_d = strchr(decl_part, '[');
                          rc = c_low_slice_text(tree->base_tokens->tokens, nm2,
                                                nm2 + 1, vnm, sizeof(vnm));
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }

                          /* Check if 1D array of non-zero scalar/pointer
                             expressions (`formats[] = {"a", "b"}`,
                             `a[] = {1, 2}`): emit direct element assignments
                             `vnm[k] = val;` (skipping `{ 0 }` aggregate zero
                             initializers so struct arrays zero all elements).
                           */
                          if (is_lit_brace && arr_d && !has_second_lbr) {
                            int is_zero_b = 0;
                            rc = c_low_is_zero_brace_init(
                                tree->base_tokens->tokens, eq2 + 1, de2,
                                &is_zero_b);
                            if (rc != CDD_C_SUCCESS) {
                              C_CDD_FREE(str_clean_lit);
                              C_CDD_FREE(decl_part);
                              goto decl_loop_fail;
                            }
                            if (!is_zero_b) {
                              size_t rbk_nz = 0;
                              size_t rbk;
                              size_t ck;
                              int has_sub_brace = 0, epd = 0;
                              rc = c_low_prev_nz(tree->base_tokens->tokens, de2,
                                                 &rbk_nz);
                              if (rc != CDD_C_SUCCESS) {
                                C_CDD_FREE(str_clean_lit);
                                C_CDD_FREE(decl_part);
                                goto decl_loop_fail;
                              }
                              rbk = rbk_nz - 1;
                              for (ck = eq2 + 2; ck < rbk; ck++) {
                                if (tree->base_tokens->tokens[ck].kind ==
                                    CDD_TOKEN_LPAREN)
                                  epd++;
                                else if (tree->base_tokens->tokens[ck].kind ==
                                         CDD_TOKEN_RPAREN)
                                  epd--;
                                else if (epd == 0) {
                                  int ck_pp = 0;
                                  if (tree->base_tokens->tokens[ck].kind ==
                                      CDD_TOKEN_LBRACE) {
                                    has_sub_brace = 1;
                                    break;
                                  }
                                  rc = c_low_is_pp_tok(
                                      &tree->base_tokens->tokens[ck], &ck_pp);
                                  if (rc != CDD_C_SUCCESS) {
                                    C_CDD_FREE(str_clean_lit);
                                    C_CDD_FREE(decl_part);
                                    goto decl_loop_fail;
                                  }
                                  if (ck_pp) {
                                    has_sub_brace = 1;
                                    break;
                                  }
                                }
                              }
                              if (!has_sub_brace) {
                                size_t ek = eq2 + 2;
                                int eidx = 0;
                                while (ek < rbk) {
                                  size_t ee = 0;
                                  char *iv = NULL;
                                  rc = c_low_scan_init_item_end(
                                      tree->base_tokens->tokens, ek, rbk, 0,
                                      &ee);
                                  if (rc != CDD_C_SUCCESS) {
                                    C_CDD_FREE(str_clean_lit);
                                    C_CDD_FREE(decl_part);
                                    goto decl_loop_fail;
                                  }
                                  rc = c_low_slice_text_dup(
                                      tree->base_tokens->tokens, ek, ee, &iv);
                                  if (rc != CDD_C_SUCCESS) {
                                    C_CDD_FREE(str_clean_lit);
                                    C_CDD_FREE(decl_part);
                                    goto decl_loop_fail;
                                  }
                                  if (iv[0] != '\0') {
                                    rc = c_low_sb_append_n(
                                        &asgn_sb, 3, asgn_sb.len > 0 ? " " : "",
                                        vnm, "[");
                                    if (rc != CDD_C_SUCCESS) {
                                      C_CDD_FREE(iv);
                                      C_CDD_FREE(str_clean_lit);
                                      C_CDD_FREE(decl_part);
                                      goto decl_loop_fail;
                                    }
                                    rc = c_low_sb_append_int(&asgn_sb, eidx++);
                                    if (rc != CDD_C_SUCCESS) {
                                      C_CDD_FREE(iv);
                                      C_CDD_FREE(str_clean_lit);
                                      C_CDD_FREE(decl_part);
                                      goto decl_loop_fail;
                                    }
                                    rc = c_low_sb_append_n(&asgn_sb, 3,
                                                           "] = ", iv, ";");
                                    if (rc != CDD_C_SUCCESS) {
                                      C_CDD_FREE(iv);
                                      C_CDD_FREE(str_clean_lit);
                                      C_CDD_FREE(decl_part);
                                      goto decl_loop_fail;
                                    }
                                  }
                                  C_CDD_FREE(iv);
                                  ek = (ee < rbk) ? (ee + 1) : ee;
                                }
                                C_CDD_FREE(str_clean_lit);
                                C_CDD_FREE(decl_part);
                                ds2 = (de2 < st_e) ? (de2 + 1) : de2;
                                continue;
                              }
                            }
                          }

                          {
                            char *rhs2 = NULL;
                            int ag_id = ++ctx->cl_idx;
                            char ag_nm[48], k_nm[48];
                            CDD_SNPRINTF(ag_nm, sizeof(ag_nm), "__cdd_ag_%d",
                                         ag_id);
                            CDD_SNPRINTF(k_nm, sizeof(k_nm), "__cdd_k_%d",
                                         ag_id);
                            rc = c_low_slice_text_dup(tree->base_tokens->tokens,
                                                      eq2 + 1, de2, &rhs2);
                            if (rc != CDD_C_SUCCESS) {
                              C_CDD_FREE(str_clean_lit);
                              C_CDD_FREE(decl_part);
                              goto decl_loop_fail;
                            }
                            if (arr_d) {
                              size_t pfx_l = 0;
                              while (decl_part[pfx_l] == '*')
                                pfx_l++;
                              rc = c_low_sb_append_n(&asgn_sb, 4,
                                                     asgn_sb.len > 0 ? " " : "",
                                                     "{ ", bty_orig, " ");
                              if (rc != CDD_C_SUCCESS) {
                                C_CDD_FREE(rhs2);
                                C_CDD_FREE(str_clean_lit);
                                C_CDD_FREE(decl_part);
                                goto decl_loop_fail;
                              }
                              if (pfx_l > 0) {
                                rc = c_low_sb_append_len(&asgn_sb, decl_part,
                                                         pfx_l);
                                if (rc != CDD_C_SUCCESS) {
                                  C_CDD_FREE(rhs2);
                                  C_CDD_FREE(str_clean_lit);
                                  C_CDD_FREE(decl_part);
                                  goto decl_loop_fail;
                                }
                              }
                              rc = c_low_sb_append_n(
                                  &asgn_sb, 23, ag_nm, arr_d, " = ", rhs2,
                                  "; unsigned int ", k_nm, "; for (", k_nm,
                                  " = 0; ", k_nm, " < (unsigned int)sizeof(",
                                  vnm, "); ", k_nm,
                                  "++) ((unsigned char *)(void *)(", vnm, "))[",
                                  k_nm,
                                  "] = ((const unsigned char *)(const void *)(",
                                  ag_nm, "))[", k_nm, "]; }");
                              if (rc != CDD_C_SUCCESS) {
                                C_CDD_FREE(rhs2);
                                C_CDD_FREE(str_clean_lit);
                                C_CDD_FREE(decl_part);
                                goto decl_loop_fail;
                              }
                            } else {
                              rc = c_low_sb_append_n(
                                  &asgn_sb, 12, asgn_sb.len > 0 ? " " : "",
                                  "{ ", bty_nonconst, " ", ag_nm, " = ", rhs2,
                                  "; ", vnm, " = ", ag_nm, "; }");
                              if (rc != CDD_C_SUCCESS) {
                                C_CDD_FREE(rhs2);
                                C_CDD_FREE(str_clean_lit);
                                C_CDD_FREE(decl_part);
                                goto decl_loop_fail;
                              }
                            }
                            C_CDD_FREE(rhs2);
                          }
                        } else if (ds2 == sp_e && de2 == st_e &&
                                   eq2 == nm2 + 1) {
                          rc = c_low_replace_span(tree, st_s, nm2 - 1, "");
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          in_place_wiped = 1;
                          after_label = 0;
                        } else {
                          char *rhs2 = NULL;
                          rc = c_low_slice_text_dup(tree->base_tokens->tokens,
                                                    eq2 + 1, de2, &rhs2);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          if (asgn_sb.len > 0) {
                            rc = c_low_sb_append(&asgn_sb, " ");
                            if (rc != CDD_C_SUCCESS) {
                              C_CDD_FREE(rhs2);
                              C_CDD_FREE(str_clean_lit);
                              C_CDD_FREE(decl_part);
                              goto decl_loop_fail;
                            }
                          }
                          rc = c_low_sb_append_len(
                              &asgn_sb,
                              (const char *)tree->base_tokens->tokens[nm2]
                                  .start,
                              tree->base_tokens->tokens[nm2].length);
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(rhs2);
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          rc = c_low_sb_append_n(&asgn_sb, 3, " = ", rhs2, ";");
                          if (rc != CDD_C_SUCCESS) {
                            C_CDD_FREE(rhs2);
                            C_CDD_FREE(str_clean_lit);
                            C_CDD_FREE(decl_part);
                            goto decl_loop_fail;
                          }
                          C_CDD_FREE(rhs2);
                        }
                      }
                      C_CDD_FREE(str_clean_lit);
                      C_CDD_FREE(decl_part);
                      ds2 = (de2 < st_e) ? (de2 + 1) : de2;
                    }

                    if (!in_place_wiped) {
                      const char *repl_s;
                      if (tree->base_tokens->tokens[st_e].length > 1) {
                        rc = c_low_sb_append_len(
                            &asgn_sb,
                            (const char *)tree->base_tokens->tokens[st_e]
                                    .start +
                                1,
                            tree->base_tokens->tokens[st_e].length - 1);
                        if (rc != CDD_C_SUCCESS)
                          goto decl_loop_fail;
                      }
                      repl_s = (asgn_sb.len > 0) ? asgn_sb.data
                                                 : (after_label ? ";" : "");
                      rc = c_low_replace_span(tree, st_s, st_e, repl_s);
                      if (rc != CDD_C_SUCCESS)
                        goto decl_loop_fail;
                      after_label = 0;
                    }
                  decl_loop_fail:
                    C_CDD_FREE(bty_orig);
                    C_CDD_FREE(bty_nonconst);
                    rc = cdd_c_keep_err(
                        rc, cdd_c_keep_err(c_low_sb_free(&h_one),
                                           c_low_sb_free(&asgn_sb)));
                    if (rc != CDD_C_SUCCESS)
                      goto blk_cleanup;
                  }
                }
              }
              rc = c_low_replay_pp_range(tree->base_tokens->tokens, st_s + 1,
                                         st_e + 1, pp_stack, &pp_depth,
                                         &next_pp_gid, &ctx->local_macro_store);
              if (rc != CDD_C_SUCCESS)
                goto blk_cleanup;
            }
            cur = st_e + 1;
          }
        }

        rc = c_low_flush_pp_emit(&hall_sb, &ms->hall_em);
        if (rc != CDD_C_SUCCESS)
          goto blk_cleanup;
        rc = c_low_flush_pp_emit(&hty_sb, &ms->hty_em);
        if (rc != CDD_C_SUCCESS)
          goto blk_cleanup;
        if (((int)(last_top_td_end > 0) & (int)(grp_cnt == 1)) != 0) {
          if (hty_sb.len > 0) {
            rc = c_low_append_tok(
                tree, &tree->base_tokens->tokens[last_top_td_end], hty_sb.data);
            if (rc != CDD_C_SUCCESS)
              goto blk_cleanup;
          }
          if (hall_sb.len > 0) {
            rc = c_low_append_tok(tree,
                                  &tree->base_tokens->tokens[last_top_td_end],
                                  hall_sb.data);
            if (rc != CDD_C_SUCCESS)
              goto blk_cleanup;
          }
        } else {
          if (hall_sb.len > 0) {
            rc = c_low_insert_hoisted_group(tree, alt_pairs, alt_cap, bi,
                                            hall_sb.data);
            if (rc != CDD_C_SUCCESS)
              goto blk_cleanup;
          }
          if (hty_sb.len > 0) {
            rc = c_low_insert_hoisted_group(tree, alt_pairs, alt_cap, bi,
                                            hty_sb.data);
            if (rc != CDD_C_SUCCESS)
              goto blk_cleanup;
          }
        }
      blk_cleanup:
        ctx->active_local_macros = NULL;
        rc = cdd_c_keep_err(
            rc, cdd_c_keep_err(
                    c_low_macro_tab_free(&ctx->local_macro_store),
                    cdd_c_keep_err(c_low_sb_free(&tmp_d),
                                   cdd_c_keep_err(c_low_sb_free(&hty_sb),
                                                  c_low_sb_free(&hall_sb)))));
        if (rc != CDD_C_SUCCESS)
          goto out_cleanup;
      }
    }
  }
out_cleanup:
  C_CDD_FREE(ms);
  ctx->active_local_macros = NULL;
  ctx->active_tu_macros = NULL;
  return cdd_c_keep_err(rc, c_low_macro_tab_free(&ctx->tu_macro_store));
}
