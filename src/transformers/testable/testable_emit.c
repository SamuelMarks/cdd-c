/**
 * @file testable_emit.c
 * @brief File-scope mutable state discovery and external C89 TU reset function
 * synthesis (`cdd_testable_reset_<tu>`) for `CDD_PASS_TESTABLE`.
 */

/* clang-format off */
#include "transformers/testable/testable_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `testable_emit.c`. */
#define C_LOW_FILE_SALT 0x520000
#endif

/**
 * @brief Appends a `(pp_guard, stmt)` entry to dynamic reset-statement vector
 * `io_stmts`.
 *
 * @param[in,out] io_stmts Dynamic array of `struct tst_reset_stmt_t`.
 * @param[in,out] io_count Number of entries in `*io_stmts`.
 * @param[in] pp_guard Active `#if` guard string (or NULL).
 * @param[in] stmt C89 reset statement string.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_MEMORY.
 */
static NO_DISCARD cdd_c_error_t
tst_append_reset_stmt(struct tst_reset_stmt_t **io_stmts, size_t *io_count,
                      const char *pp_guard, const char *stmt) {
  struct tst_reset_stmt_t *narr;
  char *gdup = NULL;
  char *sdup = NULL;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  if (pp_guard) {
    rc = cdd_tst_strndup(pp_guard, strlen(pp_guard), &gdup);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  rc = cdd_tst_strndup(stmt, strlen(stmt), &sdup);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(gdup);
    return rc;
  }
  narr = (struct tst_reset_stmt_t *)C_CDD_REALLOC(
      *io_stmts, (*io_count + 1u) * sizeof(struct tst_reset_stmt_t));
  if (!narr) {
    C_CDD_FREE(gdup);
    C_CDD_FREE(sdup);
    return CDD_C_ERROR_MEMORY;
  }
  narr[*io_count].pp_guard = gdup;
  narr[*io_count].stmt = sdup;
  *io_stmts = narr;
  *io_count += 1u;
  return CDD_C_SUCCESS;
}

/**
 * @brief Frees a dynamic array of `struct tst_reset_stmt_t`.
 *
 * @param[in,out] stmts Statement array (or NULL).
 * @param[in] count Number of entries in `stmts`.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t tst_reset_stmts_free(struct tst_reset_stmt_t *stmts,
                                          size_t count) {
  size_t i;
  for (i = 0u; i < count; i++) {
    C_CDD_FREE(stmts[i].pp_guard);
    C_CDD_FREE(stmts[i].stmt);
  }
  C_CDD_FREE(stmts);
  return CDD_C_SUCCESS;
}

/**
 * @brief Computes the target reset function identifier (`void <name>(void)`)
 * from `config`, or sets `*out_name = NULL` when reset synthesis is inactive or
 * `config->is_header_tu != 0`.
 *
 * @param[in] config Transformation configuration.
 * @param[out] out_name Receives heap function name string, or NULL.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t tst_resolve_reset_fn_name(
    const cdd_transform_config_t *config, char **out_name) {
  const char *pfx;
  const char *stem;
  struct c_low_strbuf_t sb;
  size_t i;
  cdd_c_error_t rc;

  *out_name = NULL;
  if (config->emit_reset_fn && config->emit_reset_fn[0] != '\0') {
    return cdd_tst_strndup(config->emit_reset_fn, strlen(config->emit_reset_fn),
                           out_name);
  }

  pfx =
      (config->emit_tu_reset_prefix && config->emit_tu_reset_prefix[0] != '\0')
          ? config->emit_tu_reset_prefix
          : "cdd_testable_reset";
  stem =
      (config->tu_stem && config->tu_stem[0] != '\0') ? config->tu_stem : "tu";

  memset(&sb, 0, sizeof(sb));
  rc = c_low_sb_append_n(&sb, 2u, pfx, "_");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  for (i = 0u; stem[i] != '\0'; i++) {
    char ch = C_LOW_IS_ID_CHAR(stem[i]) ? stem[i] : '_';
    rc = c_low_sb_append_len(&sb, &ch, 1u);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
  }
  rc = cdd_tst_strndup(sb.data, sb.len, out_name);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_name);
    *out_name = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Extracts clean base-type specifiers for a `static const` snapshot
 * companion declaration (`static const <base_type> ...`), stripping storage
 * classes (`static`, `extern`) and inline `struct { ... }` bodies when replaced
 * by `synth_tag`.
 *
 * @param[in] toks Base token array.
 * @param[in] decl_s Inclusive start of declaration specifiers.
 * @param[in] specs_e Exclusive end of declaration specifiers.
 * @param[in] untagged_idx Token index of untagged `struct`/`union`, or
 * `(size_t)-1`.
 * @param[in] synth_tag Synthetic tag name injected on `untagged_idx` (or NULL).
 * @param[out] out_base Receives heap base-type string.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t tst_build_snapshot_base_type(
    const cdd_token_t *toks, size_t decl_s, size_t specs_e, size_t untagged_idx,
    const char *synth_tag, char **out_base) {
  struct c_low_strbuf_t sb;
  size_t k;
  int need_sp = 0;
  cdd_c_error_t rc;

  *out_base = NULL;
  memset(&sb, 0, sizeof(sb));
  if (synth_tag != NULL) {
    rc = c_low_sb_append_len(&sb, (const char *)toks[untagged_idx].start,
                             toks[untagged_idx].length);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    rc = c_low_sb_append_n(&sb, 2u, " ", synth_tag);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    rc = cdd_tst_strndup(sb.data, sb.len, out_base);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    rc = c_low_sb_free(&sb);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(*out_base);
      *out_base = NULL;
      return rc;
    }
    return CDD_C_SUCCESS;
  }

  for (k = decl_s; k < specs_e; k++) {
    unsigned int fl = 0u;
    if (TST_IS_SKIP_TOK(&toks[k])) {
      continue;
    }
    rc = cdd_tst_tok_kw_flags(&toks[k], &fl);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    if (fl & (TST_KW_STATIC | TST_KW_EXTERN | TST_KW_CONST)) {
      continue;
    }
    if (fl & TST_KW_ATTR) {
      size_t nx;
      rc = c_low_next_code_tok(toks, k + 1u, specs_e, &nx);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      if (toks[nx].kind == CDD_TOKEN_LPAREN) {
        size_t arp;
        rc = c_low_find_matching_delim(toks, nx, specs_e, &arp);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, c_low_sb_free(&sb));
        }
        k = arp;
      }
      continue;
    }
    if (toks[k].kind == CDD_TOKEN_LBRACE) {
      size_t rb;
      rc = c_low_find_matching_rbrace(toks, k, specs_e, &rb);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
      k = rb;
      continue;
    }
    if (need_sp) {
      rc = c_low_sb_append(&sb, " ");
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(rc, c_low_sb_free(&sb));
      }
    }
    rc = c_low_sb_append_len(&sb, (const char *)toks[k].start, toks[k].length);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, c_low_sb_free(&sb));
    }
    need_sp = 1;
  }
  rc = cdd_tst_strndup((sb.len > 0u) ? sb.data : "int",
                       (sb.len > 0u) ? sb.len : 3u, out_base);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&sb));
  }
  rc = c_low_sb_free(&sb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_base);
    *out_base = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Injects a synthetic struct/union tag ` __cdd_rst_tag_<seq>` onto
 * `toks[untagged_idx]` and outputs the tag string into `*out_tag`.
 *
 * @param[in,out] tree Target CST tree.
 * @param[in,out] toks Base token array.
 * @param[in] untagged_idx Token index of `struct` or `union`.
 * @param[in] seq 1-based synthetic tag counter.
 * @param[out] out_tag Receives heap synthetic tag identifier.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t tst_inject_synthetic_tag(cdd_cst_tree_t *tree,
                                                         cdd_token_t *toks,
                                                         size_t untagged_idx,
                                                         int seq,
                                                         char **out_tag) {
  struct c_low_strbuf_t tsb;
  cdd_c_error_t rc;
  *out_tag = NULL;
  memset(&tsb, 0, sizeof(tsb));
  rc = c_low_sb_append(&tsb, " __cdd_rst_tag_");
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&tsb));
  }
  rc = c_low_sb_append_int(&tsb, seq);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&tsb));
  }
  rc = c_low_append_tok(tree, &toks[untagged_idx], tsb.data);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&tsb));
  }
  rc = cdd_tst_strndup(tsb.data + 1, tsb.len - 1u, out_tag);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, c_low_sb_free(&tsb));
  }
  rc = c_low_sb_free(&tsb);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(*out_tag);
    *out_tag = NULL;
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Checks whether `--reset-helper-call` entry `kv` applies to `tu_stem`.
 *
 * @param[in] kv `(tu_stem_filter, helper_fn)` entry.
 * @param[in] tu_stem Active TU stem (or NULL).
 * @param[out] out_ok Receives 1 if `kv` should run in this TU, else 0.
 * @return CDD_C_SUCCESS.
 */
static NO_DISCARD cdd_c_error_t tst_helper_matches_tu(const cdd_key_val_t *kv,
                                                      const char *tu_stem,
                                                      int *out_ok) {
  const char *h_stem = kv->key;
  const char *h_fn = kv->value;
#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0) {
    return CDD_C_ERROR_UNKNOWN;
  }
#endif
  if (!h_fn || h_fn[0] == '\0') {
    *out_ok = 0;
    return CDD_C_SUCCESS;
  }
  if (!h_stem || h_stem[0] == '\0' || strcmp(h_stem, "*") == 0 ||
      (tu_stem && strcmp(tu_stem, h_stem) == 0)) {
    *out_ok = 1;
    return CDD_C_SUCCESS;
  }
  *out_ok = 0;
  return CDD_C_SUCCESS;
}

/* Discovers mutable file-scope state and appends external C89 reset fn. */
cdd_c_error_t cdd_testable_emit_reset_function(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    const struct tst_live_drain_t *drains, size_t num_drains) {
  char *reset_fn = NULL;
  cdd_token_t *toks;
  size_t ntoks;
  struct tst_pp_stack_t pp;
  struct tst_reset_stmt_t *stmts = NULL;
  size_t num_stmts = 0u;
  struct c_low_strbuf_t fn_sb;
  struct c_low_strbuf_t hsb;
  struct c_low_strbuf_t companion_sb;
  struct c_low_strbuf_t ssb;
  struct c_low_strbuf_t dsb;
  int saw_code = 0;
  int need_string_h = 0;
  int tag_seq = 0;
  size_t i = 0u;
  size_t hi;
  cdd_c_error_t rc;

  rc = tst_resolve_reset_fn_name(config, &reset_fn);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }

  toks = tree->base_tokens->tokens;
  ntoks = tree->base_tokens->size;
  memset(&pp, 0, sizeof(pp));
  memset(&fn_sb, 0, sizeof(fn_sb));
  memset(&hsb, 0, sizeof(hsb));
  memset(&companion_sb, 0, sizeof(companion_sb));
  memset(&ssb, 0, sizeof(ssb));
  memset(&dsb, 0, sizeof(dsb));

  for (hi = 0u; hi < config->num_reset_helper_calls; hi++) {
    int stem_ok = 0;
    rc = tst_helper_matches_tu(&config->reset_helper_calls[hi], config->tu_stem,
                               &stem_ok);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    if (stem_ok) {
      rc = c_low_sb_free(&hsb);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      rc = c_low_sb_append_n(&hsb, 2u, config->reset_helper_calls[hi].value,
                             "();");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      rc = tst_append_reset_stmt(&stmts, &num_stmts, NULL, hsb.data);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
  }

  while (i < ntoks) {
    int is_fn = 0;
    size_t fn_idx = (size_t)-1;
    size_t lp = (size_t)-1;
    size_t rp = (size_t)-1;
    size_t body_lb = (size_t)-1;
    size_t end_incl = i;

    while (i < ntoks && TST_IS_SKIP_TOK(&toks[i])) {
      rc = cdd_tst_pp_stack_step(&pp, &toks[i], saw_code);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      i++;
    }
    if (i >= ntoks) {
      break;
    }

    saw_code = 1;
    rc = cdd_tst_scan_top_item(toks, ntoks, i, &is_fn, &fn_idx, &lp, &rp,
                               &body_lb, &end_incl);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }

    if (!is_fn && toks[end_incl].kind == CDD_TOKEN_SEMICOLON) {
      unsigned int sp_flags = 0u;
      int has_td = 0;
      size_t untagged_idx = (size_t)-1;
      size_t specs_end = i;

      rc = cdd_tst_scan_decl_specs(toks, i, end_incl, &sp_flags, &has_td,
                                   &untagged_idx, &specs_end);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }

      if ((sp_flags & TST_KW_TYPEDEF) == 0u && specs_end < end_incl) {
        char *cur_guard = NULL;
        char *synth_tag_name = NULL;
        size_t dcur = specs_end;

        rc = c_low_sb_free(&companion_sb);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
        rc = cdd_tst_pp_build_guard(&pp, 0u, &cur_guard);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }

        while (dcur < end_incl) {
          size_t dend = end_incl;
          size_t eq_idx;
          size_t m;
          int mpd = 0;
          size_t var_idx = (size_t)-1;
          int is_decl_fn = 0;
          int is_arr = 0;
          size_t ptr_cnt = 0u;
          int top_const = 0;

          rc = c_low_scan_init_item_end(toks, dcur, end_incl, 0, &dend);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(synth_tag_name);
            C_CDD_FREE(cur_guard);
            goto cleanup;
          }

          eq_idx = dend;
          for (m = dcur; m < dend; m++) {
            if (TST_IS_SKIP_TOK(&toks[m])) {
              continue;
            }
            mpd += C_LOW_TOK_NEST_DELTA(toks[m].kind);
            if (mpd == 0 && toks[m].kind == CDD_TOKEN_ASSIGN) {
              eq_idx = m;
              break;
            }
          }

          if (!((sp_flags & TST_KW_EXTERN) != 0u && eq_idx == dend)) {
            rc = cdd_tst_analyze_declarator(
                toks, dcur, eq_idx, (sp_flags & TST_KW_CONST) != 0u, &var_idx,
                &is_decl_fn, &is_arr, &ptr_cnt, &top_const);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(synth_tag_name);
              C_CDD_FREE(cur_guard);
              goto cleanup;
            }

            if (var_idx != (size_t)-1 && !is_decl_fn && !top_const) {
              char *vname = NULL;
              rc = cdd_tst_strndup((const char *)toks[var_idx].start,
                                   toks[var_idx].length, &vname);
              if (rc != CDD_C_SUCCESS) {
                C_CDD_FREE(synth_tag_name);
                C_CDD_FREE(cur_guard);
                goto cleanup;
              }

              if (strncmp(vname, "__cdd_live_", 11u) != 0 &&
                  strncmp(vname, "__cdd_init_", 11u) != 0) {
                size_t di;

                for (di = 0u; di < num_drains; di++) {
                  if (strcmp(drains[di].arg_ident, vname) == 0) {
                    rc = c_low_sb_free(&dsb);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    rc = c_low_sb_append_n(&dsb, 7u, "if (__cdd_live_", vname,
                                           ") { __cdd_live_", vname, " = 0; ",
                                           drains[di].free_call, "; }");
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    rc = tst_append_reset_stmt(&stmts, &num_stmts, cur_guard,
                                               dsb.data);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                  }
                }

                rc = c_low_sb_free(&ssb);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(vname);
                  C_CDD_FREE(synth_tag_name);
                  C_CDD_FREE(cur_guard);
                  goto cleanup;
                }
                if (eq_idx < dend) {
                  size_t init_s;
                  int is_zero_br = 0;
                  rc = c_low_next_code_tok(toks, eq_idx + 1u, dend, &init_s);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(vname);
                    C_CDD_FREE(synth_tag_name);
                    C_CDD_FREE(cur_guard);
                    goto cleanup;
                  }
                  rc = cdd_tst_is_zero_brace_init(toks, init_s, dend,
                                                  &is_zero_br);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(vname);
                    C_CDD_FREE(synth_tag_name);
                    C_CDD_FREE(cur_guard);
                    goto cleanup;
                  }
                  if (!is_arr && toks[init_s].kind != CDD_TOKEN_LBRACE) {
                    char *init_txt = NULL;
                    size_t init_e = dend;
                    while (TST_IS_SKIP_TOK(&toks[init_e - 1u])) {
                      init_e--;
                    }
                    rc = c_low_slice_text_dup(toks, init_s, init_e, &init_txt);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    rc = c_low_sb_append_n(&ssb, 4u, vname, " = ", init_txt,
                                           ";");
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(init_txt);
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    C_CDD_FREE(init_txt);
                  } else if (is_zero_br) {
                    need_string_h = 1;
                    rc = c_low_sb_append_n(&ssb, 5u, "memset(&", vname,
                                           ", 0, sizeof(", vname, "));");
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                  } else {
                    char *base_ty = NULL;
                    char *pre_id = NULL;
                    char *post_id = NULL;
                    char *init_txt = NULL;

                    if (untagged_idx != (size_t)-1 && !synth_tag_name) {
                      tag_seq++;
                      rc = tst_inject_synthetic_tag(tree, toks, untagged_idx,
                                                    tag_seq, &synth_tag_name);
                      if (rc != CDD_C_SUCCESS) {
                        C_CDD_FREE(vname);
                        C_CDD_FREE(cur_guard);
                        goto cleanup;
                      }
                    }

                    rc = tst_build_snapshot_base_type(toks, i, specs_end,
                                                      untagged_idx,
                                                      synth_tag_name, &base_ty);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    rc = c_low_slice_text_dup(toks, dcur, var_idx, &pre_id);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(base_ty);
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    rc = c_low_slice_text_dup(toks, var_idx + 1u, eq_idx,
                                              &post_id);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(pre_id);
                      C_CDD_FREE(base_ty);
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    rc = c_low_slice_text_dup(toks, init_s, dend, &init_txt);
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(post_id);
                      C_CDD_FREE(pre_id);
                      C_CDD_FREE(base_ty);
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    rc =
                        c_low_sb_append_n(&companion_sb, 10u, "\nstatic const ",
                                          base_ty, " ", pre_id, "__cdd_init_",
                                          vname, post_id, " = ", init_txt, ";");
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(base_ty);
                      C_CDD_FREE(pre_id);
                      C_CDD_FREE(post_id);
                      C_CDD_FREE(init_txt);
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                    C_CDD_FREE(base_ty);
                    C_CDD_FREE(pre_id);
                    C_CDD_FREE(post_id);
                    C_CDD_FREE(init_txt);
                    need_string_h = 1;
                    rc = c_low_sb_append_n(&ssb, 7u, "memcpy(&", vname,
                                           ", &__cdd_init_", vname, ", sizeof(",
                                           vname, "));");
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                  }
                } else {
                  if (!is_arr &&
                      (ptr_cnt > 0u ||
                       (sp_flags & (TST_KW_ARITH | TST_KW_ENUM)) != 0u)) {
                    rc = c_low_sb_append_n(&ssb, 2u, vname, " = 0;");
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                  } else {
                    need_string_h = 1;
                    rc = c_low_sb_append_n(&ssb, 5u, "memset(&", vname,
                                           ", 0, sizeof(", vname, "));");
                    if (rc != CDD_C_SUCCESS) {
                      C_CDD_FREE(vname);
                      C_CDD_FREE(synth_tag_name);
                      C_CDD_FREE(cur_guard);
                      goto cleanup;
                    }
                  }
                }

                rc = tst_append_reset_stmt(&stmts, &num_stmts, cur_guard,
                                           ssb.data);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(vname);
                  C_CDD_FREE(synth_tag_name);
                  C_CDD_FREE(cur_guard);
                  goto cleanup;
                }
              }
              C_CDD_FREE(vname);
            }
          }

          dcur = (dend < end_incl) ? (dend + 1u) : end_incl;
        }

        if (companion_sb.len > 0u) {
          rc = c_low_append_tok(tree, &toks[end_incl], companion_sb.data);
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(synth_tag_name);
            C_CDD_FREE(cur_guard);
            goto cleanup;
          }
        }
        C_CDD_FREE(synth_tag_name);
        C_CDD_FREE(cur_guard);
        rc = c_low_sb_free(&companion_sb);
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      }
    }

    {
      size_t pwalk;
      for (pwalk = i + 1u; pwalk <= end_incl; pwalk++) {
        if (toks[pwalk].start[0] == '#') {
          rc = cdd_tst_pp_stack_step(&pp, &toks[pwalk], 1);
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
        }
      }
    }
    i = end_incl + 1u;
  }

  rc =
      c_low_sb_append(&fn_sb, need_string_h ? "\n#include <string.h>\n" : "\n");
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  for (hi = 0u; hi < config->num_reset_helper_calls; hi++) {
    int stem_ok = 0;
    int has_top = 0;
    rc = tst_helper_matches_tu(&config->reset_helper_calls[hi], config->tu_stem,
                               &stem_ok);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    if (stem_ok) {
      const char *h_fn = config->reset_helper_calls[hi].value;
      rc = cdd_tst_has_top_level_ident(toks, ntoks, h_fn, &has_top);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      if (!has_top) {
        rc = c_low_sb_append_n(&fn_sb, 3u, "extern void ", h_fn, "(void);\n");
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      }
    }
  }

  rc = c_low_sb_append_n(&fn_sb, 5u, "void ", reset_fn, "(void);\nvoid ",
                         reset_fn, "(void) {\n");
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  {
    const char *open_guard = NULL;
    size_t si;
    for (si = 0u; si <= num_stmts; si++) {
      const char *g = (si < num_stmts) ? stmts[si].pp_guard : NULL;
      int same =
          ((open_guard == NULL && g == NULL) ||
           (open_guard != NULL && g != NULL && strcmp(open_guard, g) == 0));
      if (!same) {
        if (open_guard) {
          rc = c_low_sb_append(&fn_sb, "#endif\n");
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
        }
        if (g) {
          rc = c_low_sb_append_n(&fn_sb, 3u, "#if ", g, "\n");
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
        }
        open_guard = g;
      }
      if (si < num_stmts) {
        rc = c_low_sb_append_n(&fn_sb, 3u, "  ", stmts[si].stmt, "\n");
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      }
    }
  }

  rc = c_low_sb_append(&fn_sb, "}\n");
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  {
    size_t last_nz;
    rc = c_low_prev_nz(toks, ntoks, &last_nz);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    if (last_nz > 0u) {
      rc = c_low_append_tok(tree, &toks[last_nz - 1u], fn_sb.data);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    } else {
      rc = c_low_prepend_root(tree, fn_sb.data);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
  }

  rc = cdd_cst_reparse_in_place(tree);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

cleanup:
  C_CDD_FREE(reset_fn);
  return cdd_c_keep_err(
      rc,
      cdd_c_keep_err(
          cdd_tst_pp_stack_free(&pp),
          cdd_c_keep_err(
              tst_reset_stmts_free(stmts, num_stmts),
              cdd_c_keep_err(
                  c_low_sb_free(&fn_sb),
                  cdd_c_keep_err(
                      c_low_sb_free(&hsb),
                      cdd_c_keep_err(c_low_sb_free(&companion_sb),
                                     cdd_c_keep_err(c_low_sb_free(&ssb),
                                                    c_low_sb_free(&dsb))))))));
}
