/**
 * @file cli_cst.c
 * @brief Implementation of CLI CST transformation and multi-pass pipeline
 * handlers.
 */
/* clang-format off */
#include "routes/parse/cli_cst_internal.h"
/* clang-format on */

/* Runs a deterministic multi-pass CST transformation pipeline in memory. */
cdd_c_error_t cdd_transform_pipeline(cdd_cst_tree_t *tree,
                                     unsigned int pass_mask,
                                     const cdd_transform_config_t *config) {
  static const struct {
    unsigned int flag;
    cdd_pass_fn_t fn;
  } passes[9] = {{CDD_PASS_GNULIB, cdd_transform_gnulib},
                 {CDD_PASS_MACROS, cdd_transform_macros},
                 {CDD_PASS_GNU, cdd_transform_gnu},
                 {CDD_PASS_C_LOWERING, cdd_transform_c_lowering},
                 {CDD_PASS_MSVC_PORT, cdd_transform_msvc},
                 {CDD_PASS_SAFE_CRT, cdd_transform_safe_crt},
                 {CDD_PASS_TESTABLE, cdd_transform_testable},
                 {CDD_PASS_ERROR_PERCOLATOR, cdd_transform_percolate_errors},
                 {CDD_PASS_EXTERN_C, cdd_transform_extern_c}};
  cdd_transform_config_t eff_cfg;
  int ran_any = 0;
  int did_awm_macro_round = 0;
  size_t pi;
  cdd_c_error_t rc;

  if (!tree || !tree->root) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  memset(&eff_cfg, 0, sizeof(eff_cfg));
  if (config) {
    eff_cfg = *config;
  }

  if (eff_cfg.vla_mode == CDD_VLA_MODE_MALLOC) {
    eff_cfg.fallback_vla_to_malloc = 1;
  } else if (eff_cfg.fallback_vla_to_malloc) {
    eff_cfg.vla_mode = CDD_VLA_MODE_MALLOC;
  }

  if (eff_cfg.target_profile == CDD_TARGET_PROFILE_MSVC_LEGACY ||
      eff_cfg.target_profile == CDD_TARGET_PROFILE_WATCOM ||
      eff_cfg.target_profile == CDD_TARGET_PROFILE_ISO_C89) {
    eff_cfg.target_c89 = 1;
  } else if (eff_cfg.target_profile == CDD_TARGET_PROFILE_ISO_C99) {
    eff_cfg.target_c99 = 1;
  }

  for (pi = 0; pi < 9; pi++) {
    if (pass_mask & passes[pi].flag) {
      if (ran_any) {
        rc = cdd_cst_reparse_in_place(tree);
        if (rc != CDD_C_SUCCESS)
          return rc;
      }
      ran_any = 1;
      rc = passes[pi].fn(tree, &eff_cfg);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (passes[pi].flag == CDD_PASS_GNU && !did_awm_macro_round &&
          eff_cfg.with_auto_win_msvc != 0 &&
          (pass_mask & CDD_PASS_MACROS) != 0) {
        did_awm_macro_round = 1;
        pi = 0;
      }
    }
  }

  if ((pass_mask & CDD_PASS_MSVC_PORT) == 0 &&
      ((eff_cfg.rename_main && eff_cfg.rename_main[0] != '\0') ||
       (eff_cfg.multicall_prefix && eff_cfg.multicall_prefix[0] != '\0'))) {
    if (ran_any) {
      rc = cdd_cst_reparse_in_place(tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
    rc = cdd_multicall_apply(tree, &eff_cfg);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  return CDD_C_SUCCESS;
}

/**
 * @brief Runs C++-safe CST lowering passes (`gnu_standardize_ranges` and
 * `cdd_transform_msvc`) on a C++ translation unit or header.
 *
 * @param[in,out] tree CST tree to transform.
 * @param[in] pass_mask Active `CDD_PASS_*` bitmask.
 * @param[in] config Transformation configuration.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static NO_DISCARD cdd_c_error_t
cdd_transform_cxx_pipeline(cdd_cst_tree_t *tree, unsigned int pass_mask,
                           const cdd_transform_config_t *config) {
  cdd_c_error_t rc;
  int ran_gnu = 0;

  if (pass_mask & CDD_PASS_GNU) {
    rc = gnu_standardize_ranges(tree);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
    ran_gnu = 1;
  }
  if (pass_mask & CDD_PASS_MSVC_PORT) {
    if (ran_gnu) {
      rc = cdd_cst_reparse_in_place(tree);
      if (rc != CDD_C_SUCCESS) {
        return rc;
      }
    }
    rc = cdd_transform_msvc(tree, config);
    if (rc != CDD_C_SUCCESS) {
      return rc;
    }
  }
  return CDD_C_SUCCESS;
}

/* Dispatches a single CST tree through `transform_fn`, the C++ pipeline, or
 * the standard C multi-pass pipeline while binding and restoring `tu_stem` and
 * `is_header_tu`. */
cdd_c_error_t cdd_cli_invoke_file_transform(cdd_cst_tree_t *tree, int is_cxx,
                                            const char *file_stem,
                                            int cur_is_hdr,
                                            cdd_pass_fn_t transform_fn,
                                            struct cli_cst_options_t *opts) {
  const char *saved_stem = opts->config.tu_stem;
  int saved_is_hdr = opts->config.is_header_tu;
  cdd_c_error_t rc;

  if (file_stem) {
    opts->config.tu_stem = file_stem;
    opts->config.is_header_tu = cur_is_hdr;
  }
  if (transform_fn) {
    rc = transform_fn(tree, &opts->config);
    if (rc != CDD_C_SUCCESS) {
      opts->config.tu_stem = saved_stem;
      opts->config.is_header_tu = saved_is_hdr;
      return rc;
    }
  } else if (is_cxx) {
    rc = cdd_transform_cxx_pipeline(tree, opts->pass_mask, &opts->config);
    if (rc != CDD_C_SUCCESS) {
      opts->config.tu_stem = saved_stem;
      opts->config.is_header_tu = saved_is_hdr;
      return rc;
    }
  } else {
    rc = cdd_transform_pipeline(tree, opts->pass_mask, &opts->config);
    if (rc != CDD_C_SUCCESS) {
      opts->config.tu_stem = saved_stem;
      opts->config.is_header_tu = saved_is_hdr;
      return rc;
    }
  }
  opts->config.tu_stem = saved_stem;
  opts->config.is_header_tu = saved_is_hdr;
  return CDD_C_SUCCESS;
}

/**
 * @brief Pre-scans a single applet `.c` or `.h` file (and optionally its
 * reachable local `#include "..."` headers) to discover external-linkage
 * symbols for `--multicall-prefix`.
 *
 * @param[in] filepath Path to `.c` or `.h` file to inspect.
 * @param[in,out] opts CLI options owning `mc_syms_buf`.
 * @param[in,out] io_seen Canonical path vector of already-visited files.
 * @param[in,out] io_nseen Count of entries in `*io_seen`.
 * @return CDD_C_SUCCESS on success, or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t
cli_prescan_multicall_one(const char *filepath, struct cli_cst_options_t *opts,
                          char ***io_seen, size_t *io_nseen) {
  char *norm_fp = NULL;
  char *src = NULL;
  cdd_cst_tree_t *tree = NULL;
  size_t si;
  int is_cxx = 0;
  int is_frag = 0;
  int is_cxx_hdr = 0;
  int is_hdr = 0;
  cdd_c_error_t rc;

#ifdef CDD_BUILD_TESTS
  if (g_cdd_step_fail > 0 && --g_cdd_step_fail == 0)
    return CDD_C_ERROR_UNKNOWN;
#endif
  rc = fs_path_normalize(filepath, &norm_fp);
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (si = 0u; si < *io_nseen; si++) {
    if (strcmp((*io_seen)[si], norm_fp) == 0) {
      C_CDD_FREE(norm_fp);
      return CDD_C_SUCCESS;
    }
  }
  rc = cdd_cli_append_str_item(io_seen, io_nseen, norm_fp, strlen(norm_fp));
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(norm_fp);
    return rc;
  }
  C_CDD_FREE(norm_fp);

  {
    FILE *probe = NULL;
    size_t src_sz = 0u;
#if defined(_MSC_VER)
    if (fopen_s(&probe, filepath, "rb") != 0)
      probe = NULL;
#else
    probe = fopen(filepath, "rb");
#endif
    if (!probe) {
      return CDD_C_SUCCESS;
    }
    fclose(probe);
    rc = read_to_file(filepath, "rb", &src, &src_sz);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  rc = cdd_cli_is_cxx_filepath(filepath, &is_cxx);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(src);
    return rc;
  }
  rc = cdd_cli_detect_special_source(
      filepath, src, is_cxx, opts->out_dir != NULL, &is_frag, &is_cxx_hdr);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(src);
    return rc;
  }
  if (is_cxx || is_frag || is_cxx_hdr) {
    C_CDD_FREE(src);
    return CDD_C_SUCCESS;
  }

  rc = cdd_cst_parse(az_span_create_from_str(src), &tree);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(src);
    return rc;
  }

  {
    const char *ext = strrchr(filepath, '.');
    if (ext && (strcmp(ext, ".h") == 0 || strcmp(ext, ".H") == 0)) {
      is_hdr = 1;
    }
  }

  rc = cdd_multicall_collect_symbols(tree, &opts->config, is_hdr,
                                     &opts->mc_syms_buf, &opts->mc_syms_count);
  if (rc != CDD_C_SUCCESS) {
    C_CDD_FREE(src);
    return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
  }

  if (opts->transform_local_includes) {
    char *base_d = NULL;
    char *norm_root = NULL;
    size_t ti;

    rc = get_dirname(filepath, &base_d);
    if (rc != CDD_C_SUCCESS) {
      C_CDD_FREE(src);
      return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
    }
    if (opts->root_dir) {
      rc = fs_path_normalize(opts->root_dir, &norm_root);
      if (rc != CDD_C_SUCCESS) {
        C_CDD_FREE(base_d);
        C_CDD_FREE(src);
        return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
      }
    }

    for (ti = 0u; ti < tree->base_tokens->size; ti++) {
      const cdd_token_t *tk = &tree->base_tokens->tokens[ti];
      if (tk->kind == CDD_TOKEN_PREPROC_INCLUDE) {
        const char *q1 = (const char *)memchr(tk->start, '"', tk->length);
        if (q1) {
          size_t rem =
              tk->length - (size_t)((const uint8_t *)q1 - tk->start) - 1u;
          const char *q2 = (const char *)memchr(q1 + 1, '"', rem);
          if (q2 && q2 > q1 + 1) {
            char *rel = NULL;
            char *raw_cand = NULL;
            char *norm_cand = NULL;
            size_t rlen = (size_t)(q2 - (q1 + 1));
            rel = (char *)C_CDD_MALLOC(rlen + 1u);
            if (!rel) {
              C_CDD_FREE(norm_root);
              C_CDD_FREE(base_d);
              C_CDD_FREE(src);
              return cdd_c_keep_err(CDD_C_ERROR_MEMORY,
                                    cdd_cst_tree_free(tree));
            }
            memcpy(rel, q1 + 1, rlen);
            rel[rlen] = '\0';

            rc = fs_path_join(base_d, rel, &raw_cand);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(rel);
              C_CDD_FREE(norm_root);
              C_CDD_FREE(base_d);
              C_CDD_FREE(src);
              return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
            }
            C_CDD_FREE(rel);
            rc = fs_path_normalize(raw_cand, &norm_cand);
            if (rc != CDD_C_SUCCESS) {
              C_CDD_FREE(raw_cand);
              C_CDD_FREE(norm_root);
              C_CDD_FREE(base_d);
              C_CDD_FREE(src);
              return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
            }
            C_CDD_FREE(raw_cand);

            {
              int ok_root = 1;
              if (norm_root) {
                const char *tail = NULL;
                rc = cdd_cli_path_is_under_root(norm_root, norm_cand, &ok_root,
                                                &tail);
                if (rc != CDD_C_SUCCESS) {
                  C_CDD_FREE(norm_cand);
                  C_CDD_FREE(norm_root);
                  C_CDD_FREE(base_d);
                  C_CDD_FREE(src);
                  return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
                }
              }
              if (ok_root) {
                FILE *hprobe = NULL;
#if defined(_MSC_VER)
                if (fopen_s(&hprobe, norm_cand, "rb") != 0)
                  hprobe = NULL;
#else
                hprobe = fopen(norm_cand, "rb");
#endif
                if (hprobe) {
                  fclose(hprobe);
                  rc = cli_prescan_multicall_one(norm_cand, opts, io_seen,
                                                 io_nseen);
                  if (rc != CDD_C_SUCCESS) {
                    C_CDD_FREE(norm_cand);
                    C_CDD_FREE(norm_root);
                    C_CDD_FREE(base_d);
                    C_CDD_FREE(src);
                    return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
                  }
                }
              }
            }
            C_CDD_FREE(norm_cand);
          }
        }
      }
    }
    C_CDD_FREE(norm_root);
    C_CDD_FREE(base_d);
  }

  rc = cdd_cst_tree_free(tree);
  C_CDD_FREE(src);
  return rc;
}

/**
 * @brief Runs cross-TU external-symbol discovery across all CLI input files
 * when `--multicall-prefix` is active.
 *
 * @param[in] argc Argument count.
 * @param[in] argv Argument vector.
 * @param[in] start_idx Starting index in `argv`.
 * @param[in,out] opts CLI options structure.
 * @return CDD_C_SUCCESS on success, or error code on OOM/fault injection.
 */
static NO_DISCARD cdd_c_error_t cli_prescan_multicall_batch(
    int argc, char **argv, int start_idx, struct cli_cst_options_t *opts) {
  char **seen = NULL;
  size_t nseen = 0u;
  int i;
  cdd_c_error_t rc;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;

  if (!opts->config.multicall_prefix) {
    return CDD_C_SUCCESS;
  }

  for (i = start_idx; i < argc; i++) {
    int consumed = 0;
    struct cli_cst_options_t skip_opts;
    memset(&skip_opts, 0, sizeof(skip_opts));
    rc = cdd_cli_parse_common_cst_flag(argc, argv, &i, &skip_opts, &consumed);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          rc, cdd_c_keep_err(
                  rc_free,
                  cdd_c_keep_err(cdd_cli_cst_options_free(&skip_opts),
                                 cdd_multicall_symbols_free(seen, nseen))));
    }
    rc_free = CDD_C_FIRST_ERR(rc_free, cdd_cli_cst_options_free(&skip_opts));
    if (!consumed) {
      if (argv[i][0] == '-') {
        continue;
      }
      rc = cli_prescan_multicall_one(argv[i], opts, &seen, &nseen);
      if (rc != CDD_C_SUCCESS) {
        return cdd_c_keep_err(
            rc,
            cdd_c_keep_err(rc_free, cdd_multicall_symbols_free(seen, nseen)));
      }
    }
  }
  rc_free = CDD_C_FIRST_ERR(rc_free, cdd_multicall_symbols_free(seen, nseen));
  opts->config.multicall_symbols = (const char *const *)opts->mc_syms_buf;
  opts->config.num_multicall_symbols = opts->mc_syms_count;
  return rc_free;
}

/**
 * @brief Scans `argv[start_idx..argc)` for flags and executes file/stdin
 * inputs.
 *
 * @param[in] argc Total argument count.
 * @param[in] argv Argument vector.
 * @param[in] start_idx Starting index in `argv`.
 * @param[in] tool_help_name Optional tool name for `--help` inside
 * `transformer <tool>`, or NULL.
 * @param[in] transform_fn Optional single-pass callback (NULL uses pipeline).
 * @param[in,out] opts Options structure.
 * @param[in] allow_zero_files_noop 1 if zero files with no `--stdin` returns
 * success (legacy `transformer <tool>` / `standardize-gnu`), 0 to error.
 * @param[in] fail_fast 1 to abort on first file error, 0 to continue.
 * @return CDD_C_SUCCESS on success, or error code on failure.
 */
static NO_DISCARD cdd_c_error_t run_cst_cli_args(
    int argc, char **argv, int start_idx, const char *tool_help_name,
    cdd_pass_fn_t transform_fn, struct cli_cst_options_t *opts,
    int allow_zero_files_noop, int fail_fast) {
  int i;
  size_t num_files = 0;
  const char *first_input = NULL;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  cdd_c_error_t rc_free = CDD_C_SUCCESS;
  int is_out_of_tree;

  for (i = start_idx; i < argc; i++) {
    int consumed = 0;
    if (tool_help_name &&
        (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0)) {
      fprintf(stdout,
              "Usage: cdd-c transformer %s [--audit | --fix] [--dry-run] "
              "[-o <out> | --out-dir <dir> | --stdin | --stdout] <files...>\n",
              tool_help_name);
      return cdd_cli_cst_options_free(opts);
    }
    rc = cdd_cli_parse_common_cst_flag(argc, argv, &i, opts, &consumed);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cli_cst_options_free(opts));
    }
    if (!consumed) {
      if (argv[i][0] == '-' && argv[i][1] != '\0') {
        if (!fail_fast) {
          continue;
        }
        fprintf(stderr, "Unknown option: %s\n", argv[i]);
        return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                              cdd_cli_cst_options_free(opts));
      }
      num_files++;
    }
  }

  is_out_of_tree =
      (opts->out_file || opts->out_dir || opts->to_stdout || opts->from_stdin);

  if (opts->out_file && num_files > 1) {
    fprintf(stderr, "Cannot use -o with multiple input files; use --out-dir\n");
    return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                          cdd_cli_cst_options_free(opts));
  }

  if (opts->from_stdin && num_files == 0) {
    rc = cdd_cli_finalize_gnulib_options(opts);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cli_cst_options_free(opts));
    }
    rc = cdd_cli_process_file_ex("-", transform_fn, opts);
    if (rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(rc, cdd_cli_cst_options_free(opts));
    }
    return cdd_cli_cst_options_free(opts);
  }

  if (num_files == 0) {
    if (allow_zero_files_noop) {
      return cdd_cli_cst_options_free(opts);
    }
    fprintf(stderr, "No input files specified.\n");
    return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                          cdd_cli_cst_options_free(opts));
  }

  if (!is_out_of_tree && !opts->is_audit && !opts->is_fix) {
    fprintf(stderr, "Must specify --audit or --fix.\n");
    return cdd_c_keep_err(CDD_C_ERROR_INVALID_ARGUMENT,
                          cdd_cli_cst_options_free(opts));
  }

  rc = cdd_cli_finalize_gnulib_options(opts);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cli_cst_options_free(opts));
  }

  rc = cdd_cli_prepare_shadow_include_dirs(opts);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cli_cst_options_free(opts));
  }

  rc = cli_prescan_multicall_batch(argc, argv, start_idx, opts);
  if (rc != CDD_C_SUCCESS) {
    return cdd_c_keep_err(rc, cdd_cli_cst_options_free(opts));
  }

  for (i = start_idx; i < argc; i++) {
    int consumed = 0;
    struct cli_cst_options_t skip_opts;
    cdd_c_error_t skip_rc;
    memset(&skip_opts, 0, sizeof(skip_opts));
    skip_rc =
        cdd_cli_parse_common_cst_flag(argc, argv, &i, &skip_opts, &consumed);
    if (skip_rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          skip_rc,
          cdd_c_keep_err(rc_free,
                         cdd_c_keep_err(cdd_cli_cst_options_free(&skip_opts),
                                        cdd_cli_cst_options_free(opts))));
    }
    rc_free = cdd_c_keep_err(rc_free, cdd_cli_cst_options_free(&skip_opts));
    if (!consumed) {
      if (!fail_fast && argv[i][0] == '-' && argv[i][1] != '\0') {
        continue;
      }
      {
        cdd_c_error_t norm_rc;
        cdd_c_error_t p_rc;
        if (!first_input)
          first_input = argv[i];
        if (opts->current_primary_norm) {
          C_CDD_FREE(opts->current_primary_norm);
          opts->current_primary_norm = NULL;
        }
        norm_rc = fs_path_normalize(argv[i], &opts->current_primary_norm);
        if (norm_rc != CDD_C_SUCCESS) {
          if (fail_fast) {
            return cdd_c_keep_err(
                norm_rc,
                cdd_c_keep_err(rc_free, cdd_cli_cst_options_free(opts)));
          }
          rc = CDD_C_ERROR_UNKNOWN;
          continue;
        }
        p_rc = cdd_cli_process_file_ex(argv[i], transform_fn, opts);
        if (p_rc != CDD_C_SUCCESS) {
          if (fail_fast) {
            return cdd_c_keep_err(
                p_rc, cdd_c_keep_err(rc_free, cdd_cli_cst_options_free(opts)));
          }
          rc = CDD_C_ERROR_UNKNOWN;
        }
      }
    }
  }

  if (rc == CDD_C_SUCCESS && opts->depfile) {
    cdd_c_error_t dep_rc = cdd_cli_emit_depfile(first_input, opts);
    if (dep_rc != CDD_C_SUCCESS) {
      return cdd_c_keep_err(
          dep_rc, cdd_c_keep_err(rc_free, cdd_cli_cst_options_free(opts)));
    }
  }

  return cdd_c_keep_err(
      rc, cdd_c_keep_err(rc_free, cdd_cli_cst_options_free(opts)));
}

/* Subcommand handler for cdd-c transformer. */
cdd_c_error_t cli_cst_transformer_main(int argc, char **argv) {
  const char *toolname = NULL;
  struct cli_cst_options_t opts;
  cdd_pass_fn_t transform_fn = NULL;

  memset(&opts, 0, sizeof(opts));

  if (argc < 1) {
    fprintf(stderr, "Usage: cdd-c transformer <toolname> [--audit | --fix] "
                    "[--dry-run] <files...>\n");
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  toolname = argv[0];
  if (strcmp(toolname, "extern_c") == 0) {
    transform_fn = cdd_transform_extern_c;
  } else if (strcmp(toolname, "msvc_port") == 0) {
    transform_fn = cdd_transform_msvc;
  } else if (strcmp(toolname, "gnu_standardizer") == 0) {
    transform_fn = cdd_transform_gnu;
  } else if (strcmp(toolname, "error_percolator") == 0) {
    transform_fn = cdd_transform_percolate_errors;
  } else if (strcmp(toolname, "safe_crt") == 0) {
    transform_fn = cdd_transform_safe_crt;
  } else if (strcmp(toolname, "macros") == 0) {
    transform_fn = cdd_transform_macros;
  } else if (strcmp(toolname, "gnulib") == 0 ||
             strcmp(toolname, "gnulib_template") == 0) {
    transform_fn = cdd_transform_gnulib;
  } else if (strcmp(toolname, "testable") == 0) {
    transform_fn = cdd_transform_testable;
  } else if (strcmp(toolname, "--help") == 0 || strcmp(toolname, "-h") == 0) {
    fprintf(stdout, "Usage: cdd-c transformer <toolname> [--audit | --fix] "
                    "[--dry-run] <files...>\n");
    fprintf(stdout, "Tools:\n");
    fprintf(stdout, "  extern_c\n");
    fprintf(stdout, "  msvc_port\n");
    fprintf(stdout, "  gnu_standardizer\n");
    fprintf(stdout, "  error_percolator\n");
    fprintf(stdout, "  safe_crt\n");
    fprintf(stdout, "  macros\n");
    fprintf(stdout, "  gnulib\n");
    fprintf(stdout, "  testable\n");
    return CDD_C_SUCCESS;
  } else {
    fprintf(stderr, "Unknown tool: %s\n", toolname);
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  return run_cst_cli_args(argc, argv, 1, toolname, transform_fn, &opts, 1, 1);
}

/* Subcommand handler for standardize-gnu. */
cdd_c_error_t cli_standardize_gnu_main(int argc, char **argv) {
  struct cli_cst_options_t opts;
  memset(&opts, 0, sizeof(opts));

  if (argc < 1) {
    fprintf(stderr, "Usage: cdd-c standardize-gnu [OPTIONS] <files...>\n");
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  if (strcmp(argv[0], "--help") == 0 || strcmp(argv[0], "-h") == 0) {
    fprintf(stdout, "Usage: cdd-c standardize-gnu [OPTIONS] <files...>\n");
    fprintf(stdout, "Options:\n");
    fprintf(stdout, "  --target-c89       Strictly target C89 semantics\n");
    fprintf(stdout, "  --target-c99       Target C99 semantics\n");
    fprintf(stdout, "  --vla-mode=<mode>  alloca | malloc | hybrid\n");
    fprintf(stdout, "  --fallback-alloca  Alias for --vla-mode=malloc\n");
    fprintf(stdout, "  -o, --output <f>   Write output to file\n");
    fprintf(stdout, "  --out-dir <dir>    Write outputs into directory\n");
    fprintf(stdout, "  --stdin/--stdout   Stream C source via stdio\n");
    fprintf(stdout,
            "  --audit            Check if files need formatting/fixes\n");
    fprintf(stdout, "  --fix              Apply fixes in-place\n");
    fprintf(stdout, "  --dry-run          Show what would be fixed without "
                    "modifying files\n");
    return CDD_C_SUCCESS;
  }

  return run_cst_cli_args(argc, argv, 0, NULL, cdd_transform_gnu, &opts, 1, 0);
}

/* Subcommand handler for `cdd-c transform` multi-pass pipeline. */
cdd_c_error_t cli_cst_transform_pipeline_main(int argc, char **argv) {
  int i;
  struct cli_cst_options_t opts;

  memset(&opts, 0, sizeof(opts));
  opts.pass_mask = (CDD_PASS_GNU | CDD_PASS_C_LOWERING | CDD_PASS_MSVC_PORT);

  if (argc < 1) {
    fprintf(stderr,
            "Usage: cdd-c transform [--passes=gnu,c_lowering,msvc_port] "
            "[--target-msvc=<legacy|modern|watcom|iso-c89|iso-c99|iso-c11>] "
            "<in.c> -o <out.c>\n");
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  for (i = 0; i < argc; i++) {
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      fprintf(stdout, "Usage: cdd-c transform [OPTIONS] <in.c> [-o <out.c> | "
                      "--out-dir <dir> | --stdout]\n");
      fprintf(stdout, "Options:\n");
      fprintf(stdout, "  --passes=<list>             Comma-separated passes\n");
      fprintf(stdout,
              "  --target-msvc=<profile>     legacy|modern|watcom|iso-c89|"
              "iso-c99|iso-c11\n");
      fprintf(stdout,
              "  --msvc-ver=<1200..1999>     Explicit _MSC_VER target\n");
      fprintf(stdout,
              "  --with-auto-win-msvc        Target auto-win-msvc headers\n");
      fprintf(stdout,
              "  --llp64-safe                Widen LP64 long pointer casts\n");
      fprintf(stdout,
              "  --bsd-compat                Lower BSD sockaddr/dirent\n");
      fprintf(
          stdout,
          "  --transform-local-includes  Transform #include \"...\" hdrs\n");
      fprintf(
          stdout,
          "  --rewrite-escaped-relative-includes\n"
          "                              Stage & rewrite escaped .. hdrs\n");
      fprintf(stdout,
              "  --depfile <path.d>          Emit Ninja/Make header depfile\n");
      fprintf(stdout,
              "  --vla-mode=<mode>           alloca | malloc | hybrid\n");
      fprintf(stdout,
              "  --safe-crt=<mode>           off | guarded | msvc-only\n");
      fprintf(stdout,
              "  --rename-main=<sym>         Rename main entry symbol\n");
      fprintf(stdout,
              "  --normalize-main-signature  Normalize main to (argc, argv)\n");
      fprintf(stdout,
              "  --multicall-prefix=<pfx>    Prefix applet external symbols\n");
      fprintf(stdout,
              "  --multicall-rename-statics  Also prefix file-scope statics\n");
      fprintf(stdout,
              "  --emit-reset-fn=<fn>        Synthesize TU static reset fn\n");
      fprintf(stdout,
              "  --emit-tu-reset             Synthesize <pfx>_<stem> reset\n");
      fprintf(
          stdout,
          "  --emit-tu-reset-prefix=<p>  Prefix for per-TU static reset fn\n");
      fprintf(
          stdout,
          "  --reset-helper-call=<s:fn>  Invoke helper inside TU reset fn\n");
      fprintf(
          stdout,
          "  --null-guard-fn=<fn>        Guard cleanup fn on NULL ptr args\n");
      fprintf(
          stdout,
          "  --track-lifecycle=<i:f:id>  Guard init/free lifecycle of id\n");
      fprintf(
          stdout,
          "  --hook-calls=<f=hook,...>   Intercept direct calls at CST lvl\n");
      fprintf(
          stdout,
          "  --autoconf-config-h         Instantiate Autoconf config_h.in\n");
      fprintf(stdout,
              "  -D<KEY>[=<VAL>], --define   Define Autoconf/feature macro\n");
      fprintf(
          stdout,
          "  -U<KEY>, --undef=<KEY>      Undefine Autoconf/feature macro\n");
      fprintf(
          stdout,
          "  --config-guard=<MACRO>      Outer include guard (--guard-name)\n");
      fprintf(stdout, "  --prepend-include=<hdr>     Prepend #include "
                      "(--prepend-header)\n");
      fprintf(
          stdout,
          "  --append-include=<hdr>      Append #include (--include-header)\n");
      fprintf(
          stdout,
          "  --extract-ac-init=<path>    Extract PACKAGE* from configure.ac\n");
      fprintf(
          stdout,
          "  --tarball-version=<path>    Read VERSION from .tarball-version\n");
      fprintf(
          stdout,
          "  --subst=<VAR>=<VAL>         Substitute @VAR@ in .in.h template\n");
      fprintf(stdout,
              "  --subst-file=<path>         Load @VAR@=VAL lines from file\n");
      fprintf(
          stdout,
          "  --gnulib-default-zero       Default unresolved Gnulib @VAR@\n");
      fprintf(
          stdout,
          "  --gnulib-snippet-dir=<dir>  Splice c++defs/arg-nonnull/warn\n");
      fprintf(stdout,
              "  --glibc-to-gnulib           Lower Glibc headers to .gl.h\n");
      fprintf(stdout,
              "  --dll-export-macro <macro>  PE/COFF DLL data export macro\n");
      fprintf(stdout,
              "  --dll-exports-guard <def>   DLL build-time export guard\n");
      fprintf(stdout,
              "  --dll-static-guard <def>    Static library build guard\n");
      fprintf(stdout,
              "  --dll-data-symbol <ident>   Global data symbol to annotate\n");
      fprintf(stdout,
              "  --dll-data-symbols <csv>    Comma-separated DLL data syms\n");
      fprintf(stdout, "  -I, --include-dir <dir>     Header search path\n");
      fprintf(stdout, "  -o, --output <file>         Output C source path\n");
      fprintf(stdout,
              "  --out-dir <dir>             Output directory for sources\n");
      fprintf(
          stdout,
          "  --root-dir <dir>            Strip root prefix for --out-dir\n");
      fprintf(stdout, "  --flat                      Flatten subdirectories\n");
      fprintf(stdout,
              "  --stdin / --stdout          Stream C source via stdio\n");
      return CDD_C_SUCCESS;
    }
  }

  return run_cst_cli_args(argc, argv, 0, NULL, NULL, &opts, 0, 1);
}

/* Standalone CLI dispatcher for `cdd-c-transform` (`CDD_C_TRANSFORMER_ONLY`).
 */
cdd_c_error_t cli_transform_dispatch_main(int argc, char **argv) {
  const char *cmd;

  if (argc < 2 || !argv) {
    fprintf(stderr,
            "Usage: cdd-c-transform <transform|transformer|standardize-gnu> "
            "[OPTIONS] <files...>\n");
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }

  cmd = argv[1];
  if (strcmp(cmd, "--help") == 0 || strcmp(cmd, "-h") == 0) {
    fprintf(stdout,
            "Usage: cdd-c-transform <transform|transformer|standardize-gnu> "
            "[OPTIONS] <files...>\n");
    fprintf(stdout, "Commands:\n");
    fprintf(stdout,
            "  transform         Multi-pass out-of-tree CST pipeline\n");
    fprintf(stdout, "  transformer       Single-pass CST transformer\n");
    fprintf(stdout, "  standardize-gnu   GNU C to ISO C standardizer\n");
    return CDD_C_SUCCESS;
  }

  if (strcmp(cmd, "--version") == 0 || strcmp(cmd, "-v") == 0) {
    fprintf(stdout, "cdd-c-transform version %s\n", C_CDD_VERSION);
    return CDD_C_SUCCESS;
  }

  if (strcmp(cmd, "transform") == 0) {
    return cli_cst_transform_pipeline_main(argc - 2, argv + 2);
  }
  if (strcmp(cmd, "transformer") == 0) {
    return cli_cst_transformer_main(argc - 2, argv + 2);
  }
  if (strcmp(cmd, "standardize-gnu") == 0) {
    return cli_standardize_gnu_main(argc - 2, argv + 2);
  }
  if (cmd[0] == '-') {
    return cli_cst_transform_pipeline_main(argc - 1, argv + 1);
  }

  fprintf(stderr, "Unknown command: %s\n", cmd);
  return CDD_C_ERROR_INVALID_ARGUMENT;
}
