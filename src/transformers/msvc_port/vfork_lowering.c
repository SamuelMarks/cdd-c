/**
 * @file vfork_lowering.c
 * @brief Win32 and DOS caller-frame `vfork()` and in-process `fork()` wrapper
 * CST lowering pass (`--with-auto-win-msvc`), pairing CFG-safe caller-frame
 * `setjmp(*(jmp_buf *)awm_vfork_jb())` with global and bump-arena state
 * snapshot/restore around subshell boundaries.
 */

/* clang-format off */
#include "c_cdd/safe_crt_msvc.h"
#include "transformers/msvc_port/vfork_lowering_internal.h"
/* clang-format on */

#ifdef CDD_BUILD_TESTS
#undef C_LOW_FILE_SALT
/** @brief Per-TU caller line salt for `vfork_lowering.c`. */
#define C_LOW_FILE_SALT 0x42000
#endif

/**
 * @brief Wraps bump-arena subshell command-substitution sequences
 * (`pushstackmark(&smark, off); <subshell_call>(...); popstackmark(&smark);`)
 * inside `tree` with TU-local `static` arena state snapshots (such as
 * `expdest`, `argbackq`, `ifsfirst`, `ifslastp`, `exparg` in
 * `dash/src/expand.c`).
 *
 * @param[in,out] tree Active CST tree.
 * @param[out] out_changed Receives 1 if any arena subshell site was wrapped.
 * @return CDD_C_SUCCESS or error code on OOM/reparse failure.
 */
static NO_DISCARD cdd_c_error_t
vf_lower_arena_subshell_boundaries(cdd_cst_tree_t *tree, int *out_changed) {
  cdd_token_t *toks = tree->base_tokens->tokens;
  size_t ntoks = tree->base_tokens->size;
  struct vf_state_var_t *statics = NULL;
  size_t num_statics = 0u;
  int has_stacknxt = 0;
  size_t i;
  int changed = 0;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free;

  *out_changed = 0;
  for (i = 0u; i < ntoks; i++) {
    if (!VF_IS_SKIP_TOK(&toks[i]) && VF_TOK_EQ(&toks[i], "pushstackmark")) {
      break;
    }
  }
  if (i >= ntoks) {
    return CDD_C_SUCCESS;
  }

  for (i = 0u; i < ntoks; i++) {
    if (!VF_IS_SKIP_TOK(&toks[i]) && VF_TOK_EQ(&toks[i], "stacknxt")) {
      has_stacknxt = 1;
      break;
    }
  }

  rc = vf_collect_vars_from_tokens(toks, ntoks, 0, &statics, &num_statics, NULL,
                                   NULL, NULL);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, vf_state_vars_free(statics, num_statics));
  }
  if (num_statics == 0u) {
    return vf_state_vars_free(statics, num_statics);
  }

  i = 0u;
  while (i < ntoks) {
    int is_fn = 0;
    size_t fn_idx = (size_t)-1;
    size_t lp = (size_t)-1;
    size_t rp = (size_t)-1;
    size_t lb = (size_t)-1;
    size_t end_incl = i;

    rc = c_low_next_code_tok(toks, i, ntoks, &i);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, vf_state_vars_free(statics, num_statics));
    }
    if (i >= ntoks) {
      break;
    }
    rc = vf_scan_top_item(toks, ntoks, i, &is_fn, &fn_idx, &lp, &rp, &lb,
                          &end_incl);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, vf_state_vars_free(statics, num_statics));
    }

    if (is_fn) {
      size_t k;
      for (k = lb + 1u; k < end_incl; k++) {
        size_t p_lp;
        size_t p_rp;
        size_t p_semi;
        size_t call_s;
        size_t call_e;
        size_t pop_s;
        size_t pop_e;

        if (VF_IS_SKIP_TOK(&toks[k])) {
          continue;
        }
        if (!VF_TOK_EQ(&toks[k], "pushstackmark")) {
          continue;
        }
        rc = c_low_next_code_tok(toks, k + 1u, end_incl, &p_lp);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, vf_state_vars_free(statics, num_statics));
        }
        if (toks[p_lp].kind != CDD_TOKEN_LPAREN) {
          continue;
        }
        rc = c_low_find_matching_delim(toks, p_lp, end_incl, &p_rp);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, vf_state_vars_free(statics, num_statics));
        }
        rc = c_low_next_code_tok(toks, p_rp + 1u, end_incl, &p_semi);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, vf_state_vars_free(statics, num_statics));
        }
        if (toks[p_semi].kind != CDD_TOKEN_SEMICOLON) {
          continue;
        }

        rc = c_low_next_code_tok(toks, p_semi + 1u, end_incl, &call_s);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, vf_state_vars_free(statics, num_statics));
        }
        if (call_s >= end_incl) {
          continue;
        }
        rc = c_low_find_stmt_end(toks, call_s, end_incl, &call_e);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, vf_state_vars_free(statics, num_statics));
        }
        rc = c_low_next_code_tok(toks, call_e, end_incl, &pop_s);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, vf_state_vars_free(statics, num_statics));
        }
        if (!VF_TOK_EQ(&toks[pop_s], "popstackmark")) {
          continue;
        }
        rc = c_low_find_stmt_end(toks, pop_s, end_incl, &pop_e);
        if (rc != CDD_C_SUCCESS) {
          return cdd_c_keep_err(rc, vf_state_vars_free(statics, num_statics));
        }

        {
          char *orig_seq = NULL;
          struct c_low_strbuf_t wsb;
          size_t vi;
          int has_expdest = 0;

          rc = c_low_slice_text_dup(toks, k, pop_e, &orig_seq);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, vf_state_vars_free(statics, num_statics));
          }

          memset(&wsb, 0, sizeof(wsb));
          rc = c_low_sb_append(&wsb, "\n" VF_PLAT_IF "{\n");
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(orig_seq);
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(c_low_sb_free(&wsb),
                                   vf_state_vars_free(statics, num_statics)));
          }
          for (vi = 0u; vi < num_statics; vi++) {
            if (strcmp(statics[vi].name, "expdest") == 0) {
              has_expdest = 1;
              continue;
            }
            rc = c_low_sb_append_n(&wsb, 6u, "  ", statics[vi].decl_type,
                                   " __cdd_sv_", statics[vi].name, " = ",
                                   statics[vi].name);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(orig_seq);
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&wsb),
                                     vf_state_vars_free(statics, num_statics)));
            }
            rc = c_low_sb_append(&wsb, ";\n");
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(orig_seq);
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&wsb),
                                     vf_state_vars_free(statics, num_statics)));
            }
          }
          if (has_expdest && has_stacknxt) {
            rc = c_low_sb_append(
                &wsb, "  size_t __cdd_sv_expdest_off = (size_t)(expdest - "
                      "(char *)((void *)stacknxt));\n");
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(orig_seq);
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&wsb),
                                     vf_state_vars_free(statics, num_statics)));
            }
          }
          for (vi = 0u; vi < num_statics; vi++) {
            if (strcmp(statics[vi].name, "expdest") == 0 ||
                strcmp(statics[vi].name, "argbackq") == 0 ||
                (strncmp(statics[vi].decl_type, "struct ", 7u) != 0 &&
                 strncmp(statics[vi].decl_type, "union ", 6u) != 0)) {
              continue;
            }
            rc = c_low_sb_append_n(
                &wsb, 5u, statics[vi].is_agg_or_arr ? "  memset(&" : "  ",
                statics[vi].name,
                statics[vi].is_agg_or_arr ? ", 0, sizeof(" : " = 0",
                statics[vi].is_agg_or_arr ? statics[vi].name : "",
                statics[vi].is_agg_or_arr ? "));\n" : ";\n");
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(orig_seq);
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&wsb),
                                     vf_state_vars_free(statics, num_statics)));
            }
          }
          rc = c_low_sb_append_n(&wsb, 3u, "  ", orig_seq, "\n");
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(orig_seq);
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(c_low_sb_free(&wsb),
                                   vf_state_vars_free(statics, num_statics)));
          }
          if (has_expdest && has_stacknxt) {
            rc = c_low_sb_append(&wsb,
                                 "  expdest = (char *)((void *)stacknxt) + "
                                 "__cdd_sv_expdest_off;\n");
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(orig_seq);
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&wsb),
                                     vf_state_vars_free(statics, num_statics)));
            }
          }
          for (vi = 0u; vi < num_statics; vi++) {
            if (strcmp(statics[vi].name, "expdest") == 0) {
              continue;
            }
            rc = c_low_sb_append_n(&wsb, 5u, "  ", statics[vi].name,
                                   " = __cdd_sv_", statics[vi].name, ";\n");
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(orig_seq);
              return cdd_c_keep_err(
                  rc, cdd_c_keep_err(c_low_sb_free(&wsb),
                                     vf_state_vars_free(statics, num_statics)));
            }
          }
          rc = c_low_sb_append_n(&wsb, 3u, "}\n#else\n  ", orig_seq,
                                 "\n#endif\n");
          if (rc != CDD_C_SUCCESS) {
            C_CDD_FREE(orig_seq);
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(c_low_sb_free(&wsb),
                                   vf_state_vars_free(statics, num_statics)));
          }
          C_CDD_FREE(orig_seq);

          rc = c_low_replace_span(tree, k, pop_e - 1u, wsb.data);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(
                rc, cdd_c_keep_err(c_low_sb_free(&wsb),
                                   vf_state_vars_free(statics, num_statics)));
          }
          rc = c_low_sb_free(&wsb);
          if (rc != CDD_C_SUCCESS) {
            return cdd_c_keep_err(rc, vf_state_vars_free(statics, num_statics));
          }
          changed = 1;
          k = pop_e - 1u;
        }
      }
    }
    i = end_incl + 1u;
  }

  rc_free = vf_state_vars_free(statics, num_statics);
  if (changed) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, rc_free);
    }
  }
  *out_changed = changed;
  return rc_free;
}

/**
 * @brief Builds and appends the external subshell state-snapshot and `_exit`
 * trap/cleanup helper definitions (`__cdd_awm_forkwrap_{push,child,parent}_*`
 * and `__cdd_awm_subshell_exit`) at the bottom of the TU that defines a
 * `fork()` wrapper (`jobs.c`).
 *
 * @param[in,out] tree Target CST tree.
 * @param[in] config Transformation configuration.
 * @param[in] wrappers Discovered fork wrappers (`defined_in_tu == 1` emitted).
 * @param[in] num_wrappers Number of entries in `wrappers`.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t vf_emit_defining_tu_runtime(
    cdd_cst_tree_t *tree, const cdd_transform_config_t *config,
    const struct vf_fork_wrapper_t *wrappers, size_t num_wrappers) {
  struct vf_state_var_t *gvars = NULL;
  size_t num_gvars = 0u;
  int has_exitshell = 0;
  int has_unwindredir = 0;
  int has_pushredir = 0;
  int has_flushall = 0;
  int has_stackmark = 0;
  int has_vforked = 0;
  int has_redirlist = 0;
  int has_trapcnt = 0;
  int has_exitstatus = 0;
  struct c_low_strbuf_t sb;
  size_t wi;
  size_t vi;
  size_t last_nz;
  cdd_c_error_t rc;

  memset(&sb, 0, sizeof(sb));
  rc = vf_collect_wrapper_tu_globals(tree, config, &gvars, &num_gvars,
                                     &has_exitshell, &has_unwindredir,
                                     &has_flushall);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, vf_state_vars_free(gvars, num_gvars));
  }
  has_pushredir = ((has_unwindredir & 2) != 0);
  has_unwindredir = ((has_unwindredir & 1) != 0);
  has_stackmark = ((has_flushall & 6) == 6);
  has_flushall = ((has_flushall & 1) != 0);

  for (vi = 0u; vi < num_gvars; vi++) {
    if (strcmp(gvars[vi].name, "vforked") == 0) {
      has_vforked = 1;
    } else if (strcmp(gvars[vi].name, "redirlist") == 0) {
      has_redirlist = 1;
    } else if (strcmp(gvars[vi].name, "trapcnt") == 0) {
      has_trapcnt = 1;
    } else if (strcmp(gvars[vi].name, "exitstatus") == 0) {
      has_exitstatus = 1;
    }
  }

  rc = c_low_sb_append(&sb, "\n" VF_PLAT_IF "#include \"posix-core.h\"\n"
                            "struct __cdd_awm_subshell_slot {\n"
                            "  int is_subshell;\n"
                            "  int in_exitshell;\n");
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }
  if (has_unwindredir && has_pushredir) {
    rc = c_low_sb_append(&sb, "  struct redirtab *sv_redirstop;\n");
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
  }
  if (has_stackmark) {
    rc = c_low_sb_append(&sb, "  struct stackmark sv_stackmark;\n");
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
  }

  for (vi = 0u; vi < num_gvars; vi++) {
    rc = c_low_sb_append_n(&sb, 5u, "  ", gvars[vi].decl_type, " sv_",
                           gvars[vi].name, ";\n");
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
  }
  rc = c_low_sb_append(
      &sb, "};\nstatic struct __cdd_awm_subshell_slot __cdd_awm_slots[18];\n");
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  for (wi = 0u; wi < num_wrappers; wi++) {
    if (!wrappers[wi].defined_in_tu) {
      continue;
    }
    rc = c_low_sb_append_n(
        &sb, 5u, "int __cdd_awm_forkwrap_push_", wrappers[wi].name,
        "(void);\nint __cdd_awm_forkwrap_push_", wrappers[wi].name,
        "(void) {\n"
        "  int d = awm_vfork_depth();\n"
        "  int idx = (d >= 0 && d < 18) ? d : 17;\n"
        "  struct __cdd_awm_subshell_slot *s = &__cdd_awm_slots[idx];\n"
        "  if (awm_vfork_push(0) != 0) { return -1; }\n"
        "  s->is_subshell = 1;\n"
        "  s->in_exitshell = 0;\n");
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    for (vi = 0u; vi < num_gvars; vi++) {
      rc = c_low_sb_append_n(&sb, 5u, "  s->sv_", gvars[vi].name, " = ",
                             gvars[vi].name, ";\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
    if (has_unwindredir && has_pushredir) {
      rc = c_low_sb_append(&sb, "  s->sv_redirstop = pushredir(0);\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
    if (has_stackmark) {
      rc = c_low_sb_append(&sb, "  setstackmark(&s->sv_stackmark);\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
    rc = c_low_sb_append_n(
        &sb, 5u, "  return 0;\n}\nvoid __cdd_awm_forkwrap_child_",
        wrappers[wi].name, "(void);\nvoid __cdd_awm_forkwrap_child_",
        wrappers[wi].name, "(void) {\n");
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    if (has_vforked) {
      rc = c_low_sb_append(&sb, "  vforked = 1;\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
    if (has_redirlist) {
      rc = c_low_sb_append(&sb, "  redirlist = 0;\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
    rc = c_low_sb_append_n(
        &sb, 5u,
        "  awm_vfork_arm_child_fork();\n}\nvoid __cdd_awm_forkwrap_parent_",
        wrappers[wi].name, "(void);\nvoid __cdd_awm_forkwrap_parent_",
        wrappers[wi].name,
        "(void) {\n"
        "  int d = awm_vfork_depth();\n"
        "  int idx = (d >= 0 && d < 18) ? d : 17;\n"
        "  struct __cdd_awm_subshell_slot *s = &__cdd_awm_slots[idx];\n");
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    for (vi = 0u; vi < num_gvars; vi++) {
      rc = c_low_sb_append_n(&sb, 5u, "  ", gvars[vi].name, " = s->sv_",
                             gvars[vi].name, ";\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
    if (has_stackmark) {
      rc = c_low_sb_append(&sb, "  popstackmark(&s->sv_stackmark);\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
    rc = c_low_sb_append(
        &sb, "  s->is_subshell = 0;\n"
             "  s->in_exitshell = 0;\n"
             "  awm_vfork_arm_parent_fork(awm_vfork_parent_pid());\n}\n");
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
  }

  rc = c_low_sb_append_n(
      &sb, 2u,
      "#if defined(_MSC_VER)\n"
      "__declspec(noreturn)\n"
      "#elif defined(__GNUC__) || defined(__clang__)\n"
      "__attribute__((__noreturn__))\n"
      "#endif\n"
      "void __cdd_awm_subshell_exit(int __cdd_st);\n",
      "#if defined(_MSC_VER)\n"
      "__declspec(noreturn)\n"
      "#elif defined(__GNUC__) || defined(__clang__)\n"
      "__attribute__((__noreturn__))\n"
      "#endif\n"
      "void __cdd_awm_subshell_exit(int __cdd_st) {\n"
      "  int d = awm_vfork_depth();\n"
      "  if (d > 0) {\n"
      "    int idx = ((d - 1) >= 0 && (d - 1) < 18) ? (d - 1) : 17;\n"
      "    struct __cdd_awm_subshell_slot *s = &__cdd_awm_slots[idx];\n"
      "    if (s->is_subshell) {\n");
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }
  if (has_exitshell && has_trapcnt) {
    rc = c_low_sb_append(&sb,
                         "      if (!s->in_exitshell && trapcnt > s->sv_trapcnt"
                         ") {\n"
                         "        s->in_exitshell = 1;\n");
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    if (has_exitstatus) {
      rc = c_low_sb_append(&sb, "        exitstatus = __cdd_st;\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
    if (has_vforked) {
      rc = c_low_sb_append(&sb, "        vforked = 0;\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
    rc = c_low_sb_append(&sb, "        exitshell();\n      }\n");
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
  }
  if (has_flushall) {
    rc = c_low_sb_append(&sb, "      awm_user_flushall();\n");
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
  }
  if (has_unwindredir) {
    rc = c_low_sb_append(&sb, has_pushredir
                                  ? "      unwindredir(s->sv_redirstop);\n"
                                  : "      unwindredir(0);\n");
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
  }
  rc = c_low_sb_append(&sb, "    }\n"
                            "    awm_vfork_exit(__cdd_st);\n"
                            "  }\n"
                            "  _exit(__cdd_st);\n"
                            "#if defined(_MSC_VER)\n"
                            "  __assume(0);\n"
                            "#elif defined(__GNUC__) || defined(__clang__)\n"
                            "  __builtin_unreachable();\n"
                            "#endif\n"
                            "}\n#endif\n");
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  rc = c_low_prev_nz(tree->base_tokens->tokens, tree->base_tokens->size,
                     &last_nz);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }
  rc =
      c_low_append_tok(tree, &tree->base_tokens->tokens[last_nz - 1u], sb.data);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

cleanup: {
  return cdd_c_keep_err(
      rc,
      cdd_c_keep_err(c_low_sb_free(&sb), vf_state_vars_free(gvars, num_gvars)));
}
}

/**
 * @brief Formats macro parameter list `_a0, _a1, ...` and parenthesized
 * forwarding argument list `(_a0), (_a1), ...` for a `fork()` wrapper of arity
 * `arity`.
 *
 * @param[in] arity Formal parameter count.
 * @param[out] out_plist Receives `_a0, _a1` string buffer.
 * @param[out] out_alist Receives `(_a0), (_a1)` string buffer.
 * @return CDD_C_SUCCESS or error code on OOM.
 */
static NO_DISCARD cdd_c_error_t
vf_format_macro_arity_lists(size_t arity, struct c_low_strbuf_t *out_plist,
                            struct c_low_strbuf_t *out_alist) {
  size_t pi;
  cdd_c_error_t rc;
  rc = c_low_sb_free(out_plist);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  rc = c_low_sb_free(out_alist);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  for (pi = 0u; pi < arity; pi++) {
    rc = c_low_sb_append(out_plist, (pi > 0u) ? ", _a" : "_a");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = c_low_sb_append_int(out_plist, (int)pi);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = c_low_sb_append(out_alist, (pi > 0u) ? ", (_a" : "(_a");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = c_low_sb_append_int(out_alist, (int)pi);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    rc = c_low_sb_append(out_alist, ")");
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/*
 * @brief Lowers `vfork()` and `fork()` wrapper call sites (such as `forkshell`)
 * under `--with-auto-win-msvc` to CFG-safe caller-frame
 * `setjmp(*(jmp_buf *)awm_vfork_jb())` subshell frames with global and arena
 * state snapshots.
 */
cdd_c_error_t cdd_vfork_lowering_apply(cdd_cst_tree_t *tree,
                                       const cdd_transform_config_t *config) {
  struct vf_fork_wrapper_t *wrappers = NULL;
  size_t num_wrappers = 0u;
  struct vf_state_var_t *tu_arrays = NULL;
  size_t num_tu_arrays = 0u;
  struct c_low_strbuf_t pre_sb;
  struct c_low_strbuf_t mname;
  struct c_low_strbuf_t plist;
  struct c_low_strbuf_t alist;
  cdd_token_t *toks;
  size_t ntoks;
  size_t first_fn_tok = (size_t)-1;
  int defines_any_wrapper = 0;
  int used_vfork = 0;
  int used_wrapper_call = 0;
  int used_exit_call = 0;
  int used_tu_array_save = 0;
  int arena_changed = 0;
  size_t i = 0u;
  size_t wi;
  cdd_c_error_t rc;

  if (!tree || !tree->root) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  if (!config || (config->with_auto_win_msvc & CDD_AWM_FLAG_ACTIVE) == 0 ||
      config->is_header_tu) {
    return CDD_C_SUCCESS;
  }

  if (!tree->base_tokens) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  for (i = 0u; i < tree->base_tokens->size; i++) {
    const cdd_token_t *bt = &tree->base_tokens->tokens[i];
    if (bt->kind == CDD_TOKEN_PREPROC_INCLUDE && bt->length >= 15u) {
      char ibuf[128];
      size_t ilen =
          (bt->length < sizeof(ibuf) - 1u) ? bt->length : (sizeof(ibuf) - 1u);
      memcpy(ibuf, bt->start, ilen);
      ibuf[ilen] = '\0';
      if (strstr(ibuf, "\"libbb.h\"") != NULL ||
          strstr(ibuf, "\"busybox.h\"") != NULL) {
        return CDD_C_SUCCESS;
      }
    } else if (bt->kind == CDD_TOKEN_IDENTIFIER &&
               (VF_TOK_EQ(bt, "FAST_FUNC") ||
                VF_TOK_EQ(bt, "MAIN_EXTERNALLY_VISIBLE"))) {
      return CDD_C_SUCCESS;
    }
  }
  i = 0u;

  memset(&pre_sb, 0, sizeof(pre_sb));
  memset(&mname, 0, sizeof(mname));
  memset(&plist, 0, sizeof(plist));
  memset(&alist, 0, sizeof(alist));
  rc = vf_lower_arena_subshell_boundaries(tree, &arena_changed);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }

  rc = vf_discover_all_wrappers(tree, config, &wrappers, &num_wrappers);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, vf_wrappers_free(wrappers, num_wrappers));
  }
  for (wi = 0u; wi < num_wrappers; wi++) {
    if (wrappers[wi].defined_in_tu) {
      defines_any_wrapper = 1;
    }
  }

  toks = tree->base_tokens->tokens;
  ntoks = tree->base_tokens->size;
  rc = vf_collect_vars_from_tokens(toks, ntoks, 2, &tu_arrays, &num_tu_arrays,
                                   NULL, NULL, NULL);
  if (rc != CDD_C_SUCCESS) {
    goto cleanup;
  }

  /* Scan function bodies for `vfork()`, `<wrapper>(...)`, and `_exit(...)` */
  {
    int top_pp_d = 0;
    size_t outer_pp_tok = (size_t)-1;
    while (i < ntoks) {
      int is_fn = 0;
      size_t fn_idx = (size_t)-1;
      size_t lp = (size_t)-1;
      size_t rp = (size_t)-1;
      size_t lb = (size_t)-1;
      size_t end_incl = i;
      size_t scan_s = i;
      size_t pk;

      rc = c_low_next_code_tok(toks, i, ntoks, &i);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      for (pk = scan_s; pk < i; pk++) {
        if (toks[pk].kind == CDD_TOKEN_PREPROC_IFDEF ||
            toks[pk].kind == CDD_TOKEN_PREPROC_IFNDEF) {
          if (top_pp_d == 0)
            outer_pp_tok = pk;
          top_pp_d++;
        } else if (toks[pk].kind == CDD_TOKEN_PREPROC_ENDIF) {
          top_pp_d -= (top_pp_d > 0);
        }
      }
      if (i >= ntoks) {
        break;
      }
      rc = vf_scan_top_item(toks, ntoks, i, &is_fn, &fn_idx, &lp, &rp, &lb,
                            &end_incl);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }

      if (is_fn) {
        size_t k;
        int fn_uses_tu_arr = 0;
        if (first_fn_tok == (size_t)-1) {
          first_fn_tok = (top_pp_d > 0) ? outer_pp_tok : i;
        }

        if (num_tu_arrays > 0u) {
          for (k = lb + 1u; k < end_incl && !fn_uses_tu_arr; k++) {
            size_t ai;
            if (VF_IS_SKIP_TOK(&toks[k])) {
              continue;
            }
            for (ai = 0u; ai < num_tu_arrays; ai++) {
              if (VF_TOK_EQ(&toks[k], tu_arrays[ai].name)) {
                fn_uses_tu_arr = 1;
                break;
              }
            }
          }
        }

        for (k = lb + 1u; k < end_incl; k++) {
          size_t call_lp;
          size_t call_rp;
          size_t pv;

          if (VF_IS_SKIP_TOK(&toks[k])) {
            continue;
          }
          rc = c_low_next_code_tok(toks, k + 1u, end_incl, &call_lp);
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
          if (toks[call_lp].kind != CDD_TOKEN_LPAREN) {
            continue;
          }
          rc = c_low_prev_nz(toks, k, &pv);
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
          if ((toks[pv - 1u].kind == CDD_TOKEN_DOT) |
              (toks[pv - 1u].kind == CDD_TOKEN_ARROW)) {
            continue;
          }

          if (VF_TOK_EQ(&toks[k], "vfork")) {
            rc = c_low_find_matching_delim(toks, call_lp, end_incl, &call_rp);
            if (rc != CDD_C_SUCCESS) {
              goto cleanup;
            }
            rc = replace_token_with_text(tree, &toks[k], CDD_TOKEN_IDENTIFIER,
                                         "__CDD_AWM_VFORK_CALL", 20u);
            if (rc != CDD_C_SUCCESS) {
              goto cleanup;
            }
            used_vfork = 1;
            continue;
          }

          if (VF_TOK_EQ(&toks[k], "_exit") &&
              (num_wrappers > 0u || used_vfork)) {
            rc = replace_token_with_text(tree, &toks[k], CDD_TOKEN_IDENTIFIER,
                                         "__CDD_AWM_EXIT_CALL", 19u);
            if (rc != CDD_C_SUCCESS) {
              goto cleanup;
            }
            used_exit_call = 1;
            continue;
          }

          for (wi = 0u; wi < num_wrappers; wi++) {
            if (VF_TOK_EQ(&toks[fn_idx], wrappers[wi].name)) {
              continue;
            }
            if (VF_TOK_EQ(&toks[k], wrappers[wi].name)) {
              const char *pooled_mname = NULL;
              rc = c_low_sb_free(&mname);
              if (rc != CDD_C_SUCCESS) {
                goto cleanup;
              }
              rc = c_low_sb_append_n(&mname, 2u, "__CDD_AWM_CALL_WRAP_",
                                     wrappers[wi].name);
              if (rc != CDD_C_SUCCESS) {
                goto cleanup;
              }
              rc = cdd_pool_string_safe(tree, mname.data, &pooled_mname);
              if (rc != CDD_C_SUCCESS) {
                goto cleanup;
              }
              rc = replace_token_with_text(tree, &toks[k], CDD_TOKEN_IDENTIFIER,
                                           pooled_mname, mname.len);
              if (rc != CDD_C_SUCCESS) {
                goto cleanup;
              }
              wrappers[wi].called_in_tu = 1;
              used_wrapper_call = 1;
              if (fn_uses_tu_arr) {
                used_tu_array_save = 1;
              }
              break;
            }
          }
        }
      }
      for (pk = i + 1u; pk <= end_incl && pk < ntoks; pk++) {
        if (toks[pk].kind == CDD_TOKEN_PREPROC_IFDEF ||
            toks[pk].kind == CDD_TOKEN_PREPROC_IFNDEF) {
          if (top_pp_d == 0)
            outer_pp_tok = pk;
          top_pp_d++;
        } else if (toks[pk].kind == CDD_TOKEN_PREPROC_ENDIF) {
          top_pp_d -= (top_pp_d > 0);
        }
      }
      i = end_incl + 1u;
    }
  }

  /* Second pass for `_exit` in case `_exit` appeared in an earlier function
   * than `vfork()` within a standalone-vfork TU */
  if ((used_vfork & (!used_exit_call)) && num_wrappers == 0u) {
    i = 0u;
    while (i < ntoks) {
      int is_fn = 0;
      size_t fn_idx = (size_t)-1;
      size_t lp = (size_t)-1;
      size_t rp = (size_t)-1;
      size_t lb = (size_t)-1;
      size_t end_incl = i;
      rc = c_low_next_code_tok(toks, i, ntoks, &i);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      if (i >= ntoks) {
        break;
      }
      rc = vf_scan_top_item(toks, ntoks, i, &is_fn, &fn_idx, &lp, &rp, &lb,
                            &end_incl);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      if (is_fn) {
        size_t k;
        for (k = lb + 1u; k < end_incl; k++) {
          size_t clp;
          size_t pv;
          if (VF_IS_SKIP_TOK(&toks[k])) {
            continue;
          }
          if (!VF_TOK_EQ(&toks[k], "_exit")) {
            continue;
          }
          rc = c_low_next_code_tok(toks, k + 1u, end_incl, &clp);
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
          rc = c_low_prev_nz(toks, k, &pv);
          if (rc != CDD_C_SUCCESS) {
            goto cleanup;
          }
          if (toks[clp].kind == CDD_TOKEN_LPAREN &&
              !((toks[pv - 1u].kind == CDD_TOKEN_DOT) |
                (toks[pv - 1u].kind == CDD_TOKEN_ARROW))) {
            rc = replace_token_with_text(tree, &toks[k], CDD_TOKEN_IDENTIFIER,
                                         "__CDD_AWM_EXIT_CALL", 19u);
            if (rc != CDD_C_SUCCESS) {
              goto cleanup;
            }
            used_exit_call = 1;
          }
        }
      }
      i = end_incl + 1u;
    }
  }

  /* Emit caller-frame preamble before `first_fn_tok` when any call site was
   * lowered */
  if ((used_vfork | used_wrapper_call | used_exit_call) != 0) {
    rc = c_low_sb_append(&pre_sb, VF_PLAT_IF);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    if (used_vfork || used_wrapper_call) {
      rc = c_low_sb_append_n(
          &pre_sb, 2u,
          "#include <setjmp.h>\n"
          "#include \"posix-core.h\"\n"
          "#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_AMD64))\n"
          "#if _MSC_VER >= 1900\n"
          "extern int __cdecl _guard_icall_checks_enforced(void);\n"
          "static __inline int __cdd_awm_clear_jmp_frame(jmp_buf env, int rc) "
          "{\n"
          "  if (rc == 0 && !_guard_icall_checks_enforced()) {\n"
          "    ((unsigned __int64 *)env)[0] = 0;\n"
          "  }\n"
          "  return rc;\n"
          "}\n",
          "#else\n"
          "static __inline int __cdd_awm_clear_jmp_frame(jmp_buf env, int rc) "
          "{\n"
          "  if (rc == 0) {\n"
          "    ((unsigned __int64 *)env)[0] = 0;\n"
          "  }\n"
          "  return rc;\n"
          "}\n"
          "#endif\n"
          "#define __CDD_AWM_SETJMP(env) __cdd_awm_clear_jmp_frame((env), "
          "_setjmp(env))\n"
          "#else\n"
          "#define __CDD_AWM_SETJMP(env) setjmp(env)\n"
          "#endif\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    } else {
      rc = c_low_sb_append(&pre_sb, "#include \"posix-core.h\"\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }

    if (used_vfork) {
      rc = c_low_sb_append(
          &pre_sb,
          "#define __CDD_AWM_VFORK_CALL() (awm_vfork_push(0) != 0 ? -1 : "
          "(__CDD_AWM_SETJMP(*(jmp_buf *)awm_vfork_jb()) == 0 ? 0 : "
          "awm_vfork_parent_pid()))\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }

    if (used_tu_array_save) {
      size_t ai;
      rc = c_low_sb_append(&pre_sb, "#include <string.h>\n"
                                    "struct __cdd_awm_tu_arr_slot {\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      for (ai = 0u; ai < num_tu_arrays; ai++) {
        rc = c_low_sb_append_n(&pre_sb, 6u, "  ", tu_arrays[ai].decl_type,
                               " sv_", tu_arrays[ai].name,
                               tu_arrays[ai].arr_suffix, ";\n");
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      }
      rc = c_low_sb_append(
          &pre_sb,
          "};\n"
          "static struct __cdd_awm_tu_arr_slot __cdd_awm_tu_arrs[18];\n"
          "static void __cdd_awm_tu_save(void) {\n"
          "  int d = awm_vfork_depth();\n"
          "  int idx = (d >= 0 && d < 18) ? d : 17;\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      for (ai = 0u; ai < num_tu_arrays; ai++) {
        rc = c_low_sb_append_n(&pre_sb, 7u,
                               "  memcpy(&__cdd_awm_tu_arrs[idx].sv_",
                               tu_arrays[ai].name, ", &", tu_arrays[ai].name,
                               ", sizeof(", tu_arrays[ai].name, "));\n");
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      }
      rc = c_low_sb_append(&pre_sb,
                           "}\n"
                           "static void __cdd_awm_tu_restore(void) {\n"
                           "  int d = awm_vfork_depth();\n"
                           "  int idx = (d >= 0 && d < 18) ? d : 17;\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      for (ai = 0u; ai < num_tu_arrays; ai++) {
        rc = c_low_sb_append_n(&pre_sb, 7u, "  memcpy(&", tu_arrays[ai].name,
                               ", &__cdd_awm_tu_arrs[idx].sv_",
                               tu_arrays[ai].name, ", sizeof(",
                               tu_arrays[ai].name, "));\n");
        if (rc != CDD_C_SUCCESS) {
          goto cleanup;
        }
      }
      rc = c_low_sb_append(&pre_sb, "}\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }

    for (wi = 0u; wi < num_wrappers; wi++) {
      if (!wrappers[wi].called_in_tu) {
        continue;
      }
      rc = vf_format_macro_arity_lists(wrappers[wi].arity, &plist, &alist);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }

      rc = c_low_sb_append_n(
          &pre_sb, 15u, "extern int __cdd_awm_forkwrap_push_",
          wrappers[wi].name, "(void);\nextern void __cdd_awm_forkwrap_child_",
          wrappers[wi].name, "(void);\nextern void __cdd_awm_forkwrap_parent_",
          wrappers[wi].name, "(void);\n#define __CDD_AWM_CALL_WRAP_",
          wrappers[wi].name, "(", plist.data ? plist.data : "", ") (",
          used_tu_array_save ? "(__cdd_awm_tu_save(), " : "",
          "__cdd_awm_forkwrap_push_", wrappers[wi].name,
          used_tu_array_save ? "())" : "()");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      rc = c_low_sb_append_n(
          &pre_sb, 15u,
          " != 0 ? -1 : (__CDD_AWM_SETJMP(*(jmp_buf *)awm_vfork_jb()) == 0 ? "
          "(__cdd_awm_forkwrap_child_",
          wrappers[wi].name, "(), (", wrappers[wi].name, ")(",
          alist.data ? alist.data : "", ")) : (",
          used_tu_array_save ? "__cdd_awm_tu_restore(), " : "",
          "__cdd_awm_forkwrap_parent_", wrappers[wi].name, "(), (",
          wrappers[wi].name, ")(", alist.data ? alist.data : "", "))))\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }

    if (used_exit_call) {
      rc = c_low_sb_append(
          &pre_sb,
          (num_wrappers > 0u)
              ? "#if defined(_MSC_VER)\n"
                "__declspec(noreturn)\n"
                "#elif defined(__GNUC__) || defined(__clang__)\n"
                "__attribute__((__noreturn__))\n"
                "#endif\n"
                "extern void __cdd_awm_subshell_exit(int);\n"
                "#define __CDD_AWM_EXIT_CALL(st) __cdd_awm_subshell_exit(st)\n"
              : "#define __CDD_AWM_EXIT_CALL(st) (awm_vfork_depth() > 0 ? "
                "awm_vfork_exit(st) : _exit(st))\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }

    rc = c_low_sb_append(&pre_sb, "#else\n");
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
    if (used_vfork) {
      rc = c_low_sb_append(&pre_sb, "#define __CDD_AWM_VFORK_CALL() vfork()\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
    for (wi = 0u; wi < num_wrappers; wi++) {
      if (!wrappers[wi].called_in_tu) {
        continue;
      }
      rc = vf_format_macro_arity_lists(wrappers[wi].arity, &plist, &alist);
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
      rc = c_low_sb_append_n(
          &pre_sb, 9u, "#define __CDD_AWM_CALL_WRAP_", wrappers[wi].name, "(",
          plist.data ? plist.data : "", ") ", wrappers[wi].name, "(",
          alist.data ? alist.data : "", ")\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
    if (used_exit_call) {
      rc = c_low_sb_append(&pre_sb,
                           "#define __CDD_AWM_EXIT_CALL(st) _exit(st)\n");
      if (rc != CDD_C_SUCCESS) {
        goto cleanup;
      }
    }
    rc = c_low_sb_append(&pre_sb, "#endif\n");
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }

    rc = c_low_prepend_tok(tree, &toks[first_fn_tok], pre_sb.data);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
  }

  if (defines_any_wrapper) {
    rc = vf_emit_defining_tu_runtime(tree, config, wrappers, num_wrappers);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
  }

  if ((used_vfork | used_wrapper_call | used_exit_call | defines_any_wrapper) !=
      0) {
    rc = cdd_cst_reparse_in_place(tree);
    if (rc != CDD_C_SUCCESS) {
      goto cleanup;
    }
  }

cleanup: {
  return cdd_c_keep_err(
      rc,
      cdd_c_keep_err(
          c_low_sb_free(&pre_sb),
          cdd_c_keep_err(
              c_low_sb_free(&mname),
              cdd_c_keep_err(
                  c_low_sb_free(&plist),
                  cdd_c_keep_err(
                      c_low_sb_free(&alist),
                      cdd_c_keep_err(
                          vf_wrappers_free(wrappers, num_wrappers),
                          vf_state_vars_free(tu_arrays, num_tu_arrays)))))));
}
}
