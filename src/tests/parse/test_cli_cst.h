/**
 * @file test_cli_cst.h
 * @brief Unit tests for CST CLI transformer routing.
 */

#ifndef TEST_CLI_CST_H
#define TEST_CLI_CST_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "c_cdd_export.h"
#include <greatest.h>
#include <string.h>
#include <stdlib.h>
#if defined(__unix__) || defined(__APPLE__) || defined(__linux__) || defined(__MACH__)
#include <sys/stat.h>
#endif
#include "routes/parse/cli_cst.h"
#include "classes/parse/cdd_cst_semantic.h"
#include "cdd_cst_transform.h"
#include "functions/parse/fs.h"
#include "cdd_test_helpers/cdd_helpers.h"
/* clang-format on */

/**
 * @brief Tests extern C transformer in audit mode via CLI.
 *
 * @return The result of the test.
 */
TEST test_cli_cst_extern_c_audit(void) {
  int argc = 4;
  char *argv[4];
  int rc;

  argv[0] = cdd_test_mut_str("extern_c");
  argv[1] = cdd_test_mut_str("--audit");
  argv[2] = cdd_test_mut_str("test_cli_cst_file.h");
  argv[3] = NULL;
  /* void foo */

  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_cli_cst_file.h", "void foo();"));

  /* Audit should fail because it needs extern "C" */
  rc = cli_cst_transformer_main(argc - 1, argv);
  ASSERT_EQ(CDD_C_ERROR_UNKNOWN, rc);

  remove("test_cli_cst_file.h");
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Tests extern C transformer in fix mode via CLI.
 *
 * @return The result of the test.
 */
TEST test_cli_cst_extern_c_fix(void) {
  int argc = 4;
  char *argv[4];
  int rc;

  argv[0] = cdd_test_mut_str("extern_c");
  argv[1] = cdd_test_mut_str("--fix");
  argv[2] = cdd_test_mut_str("test_cli_cst_file.h");
  argv[3] = NULL;
  /* void foo */

  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_cli_cst_file.h", "void foo();"));

  /* Fix should succeed */
  rc = cli_cst_transformer_main(argc - 1, argv);
  ASSERT_EQ(0, rc);

  /* Audit on modified file */
  {
    char *argv_audit[4];

    argv_audit[0] = cdd_test_mut_str("extern_c");
    argv_audit[1] = cdd_test_mut_str("--audit");
    argv_audit[2] = cdd_test_mut_str("test_cli_cst_file.h");
    argv_audit[3] = NULL;
    rc = cli_cst_transformer_main(3, argv_audit);
    ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_NOT_FOUND);

    /* Fix again on the already fixed file. It should match exactly and hit the
     * no changes else block */
    rc = cli_cst_transformer_main(argc - 1, argv);
    ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_NOT_FOUND);

    remove("test_cli_cst_file.h");
    g_fail_io_after = -1;
    PASS();
  }
}

/**
 * @brief Tests extern C transformer in dry-run mode via CLI.
 *
 * @return The result of the test.
 */
TEST test_cli_cst_extern_c_dry_run(void) {
  int argc = 5;
  char *argv[5];
  int rc;

  argv[0] = cdd_test_mut_str("extern_c");
  argv[1] = cdd_test_mut_str("--fix");
  argv[2] = cdd_test_mut_str("--dry-run");
  argv[3] = cdd_test_mut_str("test_cli_cst_file.h");
  argv[4] = NULL;
  /* void foo */

  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_cli_cst_file.h", "void foo();"));

  rc = cli_cst_transformer_main(argc - 1, argv);
  ASSERT_EQ(0, rc);
  /* Test dry-run with no changes needed */
  /* content */
  /* void foo */
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_cli_cst_file.h", "void foo();"));
  rc = cli_cst_transformer_main(argc - 1, argv);
  ASSERT_EQ(0, rc);

  remove("test_cli_cst_file.h");
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Tests error handling of the CST CLI router.
 *
 * @return The result of the test.
 */
TEST test_cli_cst_errors(void) {
  char *argv_no_args[] = {NULL};
  char *argv_unknown[2];
  char *argv_help1[2];
  char *argv_help1b[2];
  char *argv_help2[3];
  char *argv_help2b[3];
  char *argv_nofix[3];
  char *argv_badfile[4];
  char *argv_msvc[3];
  char *argv_gnu[3];
  char *argv_percolate[3];
  char *argv_safe[3];

  argv_unknown[0] = cdd_test_mut_str("unknown_tool");
  argv_unknown[1] = NULL;
  argv_help1[0] = cdd_test_mut_str("--help");
  argv_help1[1] = NULL;
  argv_help1b[0] = cdd_test_mut_str("-h");
  argv_help1b[1] = NULL;
  argv_help2[0] = cdd_test_mut_str("extern_c");
  argv_help2[1] = cdd_test_mut_str("--help");
  argv_help2[2] = NULL;
  argv_help2b[0] = cdd_test_mut_str("extern_c");
  argv_help2b[1] = cdd_test_mut_str("-h");
  argv_help2b[2] = NULL;
  argv_nofix[0] = cdd_test_mut_str("extern_c");
  argv_nofix[1] = cdd_test_mut_str("file.h");
  argv_nofix[2] = NULL;
  argv_badfile[0] = cdd_test_mut_str("extern_c");
  argv_badfile[1] = cdd_test_mut_str("--fix");
  argv_badfile[2] = cdd_test_mut_str("does_not_exist_file.h");
  argv_badfile[3] = NULL;
  argv_msvc[0] = cdd_test_mut_str("msvc_port");
  argv_msvc[1] = cdd_test_mut_str("--help");
  argv_msvc[2] = NULL;
  argv_gnu[0] = cdd_test_mut_str("gnu_standardizer");
  argv_gnu[1] = cdd_test_mut_str("--help");
  argv_gnu[2] = NULL;
  argv_percolate[0] = cdd_test_mut_str("error_percolator");
  argv_percolate[1] = cdd_test_mut_str("--help");
  argv_percolate[2] = NULL;
  argv_safe[0] = cdd_test_mut_str("safe_crt");
  argv_safe[1] = cdd_test_mut_str("--help");
  argv_safe[2] = NULL;
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cli_cst_transformer_main(0, argv_no_args));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cli_cst_transformer_main(1, argv_unknown));
  ASSERT_EQ(0, cli_cst_transformer_main(1, argv_help1));
  ASSERT_EQ(0, cli_cst_transformer_main(1, argv_help1b));
  ASSERT_EQ(0, cli_cst_transformer_main(2, argv_help2));
  ASSERT_EQ(0, cli_cst_transformer_main(2, argv_help2b));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cli_cst_transformer_main(2, argv_nofix));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cli_cst_transformer_main(3, argv_badfile));

  /* Hit branches for other tools */
  ASSERT_EQ(0, cli_cst_transformer_main(2, argv_msvc));
  ASSERT_EQ(0, cli_cst_transformer_main(2, argv_gnu));
  ASSERT_EQ(0, cli_cst_transformer_main(2, argv_percolate));
  ASSERT_EQ(0, cli_cst_transformer_main(2, argv_safe));
  g_fail_io_after = -1;

  PASS();
}

/**
 * @brief Tests standardize gnu via CLI.
 *
 * @return The result of the test.
 */
TEST test_cli_standardize_gnu(void) {
  char *argv[8];
  int rc;

  argv[0] = cdd_test_mut_str("--target-c89");
  argv[1] = cdd_test_mut_str("--target-c99");
  argv[2] = cdd_test_mut_str("--fallback-alloca");
  argv[3] = cdd_test_mut_str("--audit");
  argv[4] = cdd_test_mut_str("--fix");
  argv[5] = cdd_test_mut_str("--dry-run");
  argv[6] = cdd_test_mut_str("test_gnu_file.h");
  argv[7] = NULL;
  /* void foo */

  /* Test no args */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cli_standardize_gnu_main(0, argv));

  /* Test help */
  {
    char *argv_help[1];
    char *argv_help2[1];

    argv_help[0] = cdd_test_mut_str("--help");
    argv_help2[0] = cdd_test_mut_str("-h");
    ASSERT_EQ(0, cli_standardize_gnu_main(1, argv_help));
    ASSERT_EQ(0, cli_standardize_gnu_main(1, argv_help2));

    /* Test no file specified or bad file */
    {
      char *argv_nofile[1];

      argv_nofile[0] = cdd_test_mut_str("--audit");
      ASSERT_EQ(0, cli_standardize_gnu_main(1, argv_nofile));

      /* Test missing audit/fix */
      {
        char *argv_missing[1];

        argv_missing[0] = cdd_test_mut_str("test_gnu_file.h");
        ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
                  cli_standardize_gnu_main(1, argv_missing));

        g_cdd_last_alloc_err = write_to_file("test_gnu_file.h", "void foo();");

        /* Test valid args */
        rc = cli_standardize_gnu_main(7, argv);
        ASSERT_EQ(0, rc);

        {
          char *argv_fixonly[3];

          argv_fixonly[0] = cdd_test_mut_str("--fix");
          argv_fixonly[1] = cdd_test_mut_str("test_gnu_file.h");
          argv_fixonly[2] = NULL;
          ASSERT_EQ(0, cli_standardize_gnu_main(2, argv_fixonly));

          /* Test unknown flag */
          {
            char *argv_unknown_flag[4];

            argv_unknown_flag[0] = cdd_test_mut_str("--audit");
            argv_unknown_flag[1] = cdd_test_mut_str("--unknown-flag");
            argv_unknown_flag[2] = cdd_test_mut_str("test_gnu_file.h");
            argv_unknown_flag[3] = NULL;
            rc = cli_standardize_gnu_main(3, argv_unknown_flag);
            ASSERT_EQ(0, rc);

            remove("test_gnu_file.h");

            /* Test file not found */
            {
              char *argv_notfound[2];

              argv_notfound[0] = cdd_test_mut_str("--audit");
              argv_notfound[1] = cdd_test_mut_str("not_found.h");
              ASSERT_EQ(CDD_C_ERROR_UNKNOWN,
                        cli_standardize_gnu_main(2, argv_notfound));

              g_fail_io_after = -1;
              PASS();
            }
          }
        }
      }
    }
  }
}

#ifdef CDD_BUILD_TESTS
/* Moved extern declarations for C89 compliance */
extern C_CDD_EXPORT int g_cdd_cst_emit_realloc_fail;

/*  (moved to global) */
#endif

/**
 * @brief Tests error paths in process_file.
 *
 * @return The result of the test.
 */
TEST test_cli_cst_process_errors(void) {
  char *argv_fix[4];
  /* void foo */

  argv_fix[0] = cdd_test_mut_str("extern_c");
  argv_fix[1] = cdd_test_mut_str("--fix");
  argv_fix[2] = cdd_test_mut_str("test_cli_cst_file.h");
  argv_fix[3] = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_cli_cst_file.h", "void foo();"));

#ifdef CDD_BUILD_TESTS
  {
    /* extern C_CDD_EXPORT int g_cdd_cst_emit_realloc_fail; (moved to global) */
    int i;
    for (i = 1; i <= 500; i++) {
      g_cdd_alloc_fail = i;
      g_cdd_last_alloc_err = cli_cst_transformer_main(3, argv_fix);
    }
    g_cdd_alloc_fail = 0;

    for (i = 1; i <= 500; i++) {
      g_cdd_cst_alloc_node_fail = i;
      g_cdd_last_alloc_err = cli_cst_transformer_main(3, argv_fix);
    }
    g_cdd_cst_alloc_node_fail = 0;

    for (i = 1; i <= 500; i++) {
      g_cdd_cst_alloc_node_fail = i;
      g_cdd_last_alloc_err = cli_cst_transformer_main(3, argv_fix);
    }
    g_cdd_cst_alloc_node_fail = 0;

    for (i = 1; i <= 500; i++) {
      g_cdd_cst_emit_realloc_fail = i;
      g_cdd_last_alloc_err = cli_cst_transformer_main(3, argv_fix);
    }
    g_cdd_cst_emit_realloc_fail = 0;
  }
#endif

  /* Output file open failure in fix mode */
  /* By creating a directory with the same name, fopen for write will fail */
  remove("test_cli_cst_file.h");
  g_cdd_last_alloc_err = makedir("test_cli_cst_file.h");
  g_cdd_last_alloc_err = write_to_file("test_cli_cst_file.h/foo",
                                       "void foo();"); /* just something */

  /* The tool opens it for read first. But it's a directory, so read fails?
   * If read succeeds but write fails, we hit the write error.
   * On UNIX, fopen a dir for "rb" fails or succeeds? Usually fails.
   * If we want to simulate parse error, we can write invalid C, but our parser
   * is resilient and probably parses it anyway. Let's try read-only file for
   * write failure. */
  remove("test_cli_cst_file.h/foo");
#ifdef _WIN32
  _rmdir("test_cli_cst_file.h");
#else
  rmdir("test_cli_cst_file.h");
#endif

  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_cli_cst_file.h", "void foo();"));
#if (defined(__unix__) || defined(__APPLE__) || defined(__linux__) ||          \
     defined(__MACH__)) &&                                                     \
    !defined(__CYGWIN__)
  chmod("test_cli_cst_file.h", 0400); /* read-only */
  /* It needs to be fixed to attempt writing */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cli_cst_transformer_main(3, argv_fix));
  chmod("test_cli_cst_file.h", 0600); /* restore to delete */
#endif

#ifdef CDD_BUILD_TESTS
  {
    extern C_CDD_EXPORT int g_cdd_cst_emit_realloc_fail;
    int sfi;
    g_cdd_cst_emit_realloc_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, cli_cst_transformer_main(3, argv_fix));
    g_cdd_cst_emit_realloc_fail = 0;
    for (sfi = 1; sfi <= 30; sfi++) {
      cdd_c_error_t s_rc;
      ASSERT_EQ(CDD_C_SUCCESS,
                write_to_file("test_cli_cst_file.h", "void foo();"));
      g_cdd_step_fail = sfi;
      s_rc = cli_cst_transformer_main(3, argv_fix);
      g_cdd_step_fail = 0;
      if (s_rc == CDD_C_SUCCESS)
        break;
    }
  }
#endif

  remove("test_cli_cst_file.h");
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Tests `cdd_transform_c_lowering` and `cdd_transform_pipeline` APIs,
 * dialect profile sync, and per-pass error percolation.
 *
 * @return Greatest test result.
 */
TEST test_cli_cst_pipeline_api(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_tree_t empty_tree;
  cdd_transform_config_t cfg;
  char *out = NULL;
  int i;

  memset(&empty_tree, 0, sizeof(empty_tree));
  memset(&cfg, 0, sizeof(cfg));

  /* Null / invalid tree checks */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_c_lowering(NULL, &cfg));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_transform_c_lowering(&empty_tree, &cfg));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_transform_pipeline(NULL, CDD_PASS_GNU, &cfg));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_transform_pipeline(&empty_tree, CDD_PASS_GNU, &cfg));

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("void f(void) {}\n"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, NULL));
  cfg.msvc_ver = -1;
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_transform_pipeline(tree, CDD_PASS_C_LOWERING, &cfg));
  cfg.msvc_ver = 0;

  /* Default NULL config pipeline */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_transform_pipeline(
                tree,
                CDD_PASS_MACROS | CDD_PASS_GNU | CDD_PASS_C_LOWERING |
                    CDD_PASS_MSVC_PORT | CDD_PASS_SAFE_CRT |
                    CDD_PASS_ERROR_PERCOLATOR | CDD_PASS_EXTERN_C,
                NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "__cplusplus") != NULL);
  C_CDD_FREE(out);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

  /* Profile & VLA mode combinations */
  {
    static const cdd_target_msvc_profile_t k_profs[] = {
        CDD_TARGET_PROFILE_DEFAULT,     CDD_TARGET_PROFILE_MSVC_LEGACY,
        CDD_TARGET_PROFILE_MSVC_MODERN, CDD_TARGET_PROFILE_WATCOM,
        CDD_TARGET_PROFILE_ISO_C89,     CDD_TARGET_PROFILE_ISO_C99};
    size_t p;
    for (p = 0; p < sizeof(k_profs) / sizeof(k_profs[0]); p++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = k_profs[p];
      if (p == 1) {
        cfg.vla_mode = CDD_VLA_MODE_MALLOC;
      } else if (p == 2) {
        cfg.fallback_vla_to_malloc = 1;
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str("int x;\n"), &tree));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_transform_pipeline(tree, CDD_PASS_NONE, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    }
  }

  /* Per-pass OOM error percolation in cdd_transform_pipeline */
  {
    static const struct {
      unsigned int mask;
      const char *src;
    } k_oom_cases[] = {
        {CDD_PASS_MACROS,
         "#define FOO(a) (a)\nconst char *f(void) { return FOO(1); }\n"},
        {CDD_PASS_GNU, "void f(int n) { int a[n]; }\n"},
        {CDD_PASS_MSVC_PORT, "#include <unistd.h>\nint f() { return 0; }\n"},
        {CDD_PASS_SAFE_CRT, "void f(char *d) { strcpy(d, \"hi\"); }\n"},
        {CDD_PASS_ERROR_PERCOLATOR, "void f(void) { void *p = malloc(4); }\n"},
        {CDD_PASS_EXTERN_C, "void f(void);\n"}};
    size_t c;
    memset(&cfg, 0, sizeof(cfg));
    for (c = 0; c < sizeof(k_oom_cases) / sizeof(k_oom_cases[0]); c++) {
      for (i = 1; i <= 35; i++) {
        tree = NULL;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_oom_cases[c].src), &tree));
        g_cdd_alloc_fail = i;
        if (cdd_transform_pipeline(tree, k_oom_cases[c].mask, &cfg) ==
            CDD_C_SUCCESS) {
          g_cdd_alloc_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          break;
        }
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      }
      g_cdd_alloc_fail = 0;
    }
  }

  PASS();
}

/**
 * @brief Tests `cli_cst_transform_pipeline_main` and
 * `cli_transform_dispatch_main` across out-of-tree `-o`, `--out-dir`,
 * `--root-dir`, `--flat`, `--stdin`,
 * `--stdout`, and option validation/error paths.
 *
 * @return Greatest test result.
 */
TEST test_cli_cst_out_of_tree_and_dispatch(void) {
  char *content = NULL;
  size_t sz = 0;

  /* 1. Help & empty arg checks */
  {
    char *a_help[1];
    char *a_disp_h[2];
    char *a_disp_h2[2];
    char *a_disp_v[2];
    char *a_disp_v2[2];
    char *a_disp_bad[2];

    a_help[0] = cdd_test_mut_str("--help");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(0, a_help));
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(1, a_help));
    a_help[0] = cdd_test_mut_str("-h");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(1, a_help));

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_transform_dispatch_main(1, a_help));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_transform_dispatch_main(2, NULL));

    a_disp_h[0] = cdd_test_mut_str("cdd-c-transform");
    a_disp_h[1] = cdd_test_mut_str("--help");
    ASSERT_EQ(CDD_C_SUCCESS, cli_transform_dispatch_main(2, a_disp_h));
    a_disp_h2[0] = cdd_test_mut_str("cdd-c-transform");
    a_disp_h2[1] = cdd_test_mut_str("-h");
    ASSERT_EQ(CDD_C_SUCCESS, cli_transform_dispatch_main(2, a_disp_h2));

    a_disp_v[0] = cdd_test_mut_str("cdd-c-transform");
    a_disp_v[1] = cdd_test_mut_str("--version");
    ASSERT_EQ(CDD_C_SUCCESS, cli_transform_dispatch_main(2, a_disp_v));
    a_disp_v2[0] = cdd_test_mut_str("cdd-c-transform");
    a_disp_v2[1] = cdd_test_mut_str("-v");
    ASSERT_EQ(CDD_C_SUCCESS, cli_transform_dispatch_main(2, a_disp_v2));

    a_disp_bad[0] = cdd_test_mut_str("cdd-c-transform");
    a_disp_bad[1] = cdd_test_mut_str("bogus_cmd");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_transform_dispatch_main(2, a_disp_bad));
  }

  /* 2. Dispatch routes: transform, transformer, standardize-gnu, and '-' flag
   */
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_tf_in.c", "void f(void);\n"));
  {
    char *d_tf[6];
    char *d_tr[3];
    char *d_sg[3];
    char *d_dash[5];

    d_tf[0] = cdd_test_mut_str("cdd-c-transform");
    d_tf[1] = cdd_test_mut_str("transform");
    d_tf[2] = cdd_test_mut_str("--passes=extern_c");
    d_tf[3] = cdd_test_mut_str("test_tf_in.c");
    d_tf[4] = cdd_test_mut_str("-o");
    d_tf[5] = cdd_test_mut_str("test_tf_out.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_transform_dispatch_main(6, d_tf));
    ASSERT_EQ(CDD_C_SUCCESS,
              read_to_file("test_tf_out.c", "rb", &content, &sz));
    ASSERT(strstr(content, "__cplusplus") != NULL);
    C_CDD_FREE(content);
    remove("test_tf_out.c");

    /* Unchanged source still emits output file in out-of-tree -o mode */
    d_dash[0] = cdd_test_mut_str("cdd-c-transform");
    d_dash[1] = cdd_test_mut_str("--passes=none");
    d_dash[2] = cdd_test_mut_str("--output=test_tf_sub/out_nested.c");
    d_dash[3] = cdd_test_mut_str("test_tf_in.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_transform_dispatch_main(4, d_dash));
    ASSERT_EQ(CDD_C_SUCCESS,
              read_to_file("test_tf_sub/out_nested.c", "rb", &content, &sz));
    ASSERT(strstr(content, "void f(void);") != NULL);
    C_CDD_FREE(content);
    remove("test_tf_sub/out_nested.c");
#ifdef _WIN32
    _rmdir("test_tf_sub");
#else
    rmdir("test_tf_sub");
#endif

    d_tr[0] = cdd_test_mut_str("cdd-c-transform");
    d_tr[1] = cdd_test_mut_str("transformer");
    d_tr[2] = cdd_test_mut_str("macros");
    ASSERT_EQ(CDD_C_SUCCESS, cli_transform_dispatch_main(3, d_tr));

    d_sg[0] = cdd_test_mut_str("cdd-c-transform");
    d_sg[1] = cdd_test_mut_str("standardize-gnu");
    d_sg[2] = cdd_test_mut_str("--help");
    ASSERT_EQ(CDD_C_SUCCESS, cli_transform_dispatch_main(3, d_sg));
  }

  /* 3. --out-dir with --root-dir, relative subdir, --flat, and --dry-run */
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_tf_src/sub"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_tf_src/sub/mod.c", "void m(void);\n"));
  {
    char *a_od[8];
    a_od[0] = cdd_test_mut_str(
        "--passes=gnu,gnu_standardizer,c_lowering,msvc_port,msvc,safe_crt,"
        "macros,extern_c,error_percolator,percolate_errors,all,none,");
    a_od[1] = cdd_test_mut_str("--root-dir=test_tf_src/");
    a_od[2] = cdd_test_mut_str("--out-dir");
    a_od[3] = cdd_test_mut_str("test_tf_gen");
    a_od[4] = cdd_test_mut_str("--use-tabs");
    a_od[5] = cdd_test_mut_str("--indent-width=4");
    a_od[6] = cdd_test_mut_str("--with-auto-win-msvc");
    a_od[7] = cdd_test_mut_str("test_tf_src/sub/mod.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(8, a_od));
    ASSERT_EQ(CDD_C_SUCCESS,
              read_to_file("test_tf_gen/sub/mod.c", "rb", &content, &sz));
    C_CDD_FREE(content);
    remove("test_tf_gen/sub/mod.c");
#ifdef _WIN32
    _rmdir("test_tf_gen/sub");
    _rmdir("test_tf_gen");
#else
    rmdir("test_tf_gen/sub");
    rmdir("test_tf_gen");
#endif

    /* Relative path without root_dir */
    a_od[0] = cdd_test_mut_str("--passes=none");
    a_od[1] = cdd_test_mut_str("--out-dir=test_tf_gen2");
    a_od[2] = cdd_test_mut_str("test_tf_src/sub/mod.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(3, a_od));
    ASSERT_EQ(CDD_C_SUCCESS, read_to_file("test_tf_gen2/test_tf_src/sub/mod.c",
                                          "rb", &content, &sz));
    C_CDD_FREE(content);
    remove("test_tf_gen2/test_tf_src/sub/mod.c");
#ifdef _WIN32
    _rmdir("test_tf_gen2/test_tf_src/sub");
    _rmdir("test_tf_gen2/test_tf_src");
    _rmdir("test_tf_gen2");
#else
    rmdir("test_tf_gen2/test_tf_src/sub");
    rmdir("test_tf_gen2/test_tf_src");
    rmdir("test_tf_gen2");
#endif

    /* --flat + --dry-run + root_dir mismatch fallback */
    a_od[0] = cdd_test_mut_str("--passes=none");
    a_od[1] = cdd_test_mut_str("--out-dir=test_tf_flat");
    a_od[2] = cdd_test_mut_str("--root-dir=other_root");
    a_od[3] = cdd_test_mut_str("--flat");
    a_od[4] = cdd_test_mut_str("--dry-run");
    a_od[5] = cdd_test_mut_str("test_tf_src/sub/mod.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(6, a_od));

    /* Non-flat with "../", "/", "\\", "c:", and root_dir separator variants */
    a_od[0] = cdd_test_mut_str("--passes=none");
    a_od[1] = cdd_test_mut_str("--out-dir=.");
    a_od[2] = cdd_test_mut_str("--dry-run");
    a_od[3] = cdd_test_mut_str("test_tf_src/../test_tf_in.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(4, a_od));

    a_od[0] = cdd_test_mut_str("--passes=none");
    a_od[1] = cdd_test_mut_str("--out-dir=.");
    a_od[2] = cdd_test_mut_str("--root-dir=/");
    a_od[3] = cdd_test_mut_str("--dry-run");
    a_od[4] = cdd_test_mut_str("test_tf_in.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(5, a_od));

    a_od[0] = cdd_test_mut_str("--passes=none");
    a_od[1] = cdd_test_mut_str("--out-dir=.");
    a_od[2] = cdd_test_mut_str("--root-dir=test_tf\\");
    a_od[3] = cdd_test_mut_str("--dry-run");
    a_od[4] = cdd_test_mut_str("test_tf_in.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(5, a_od));

    a_od[0] = cdd_test_mut_str("--passes=none");
    a_od[1] = cdd_test_mut_str("--out-dir=.");
    a_od[2] = cdd_test_mut_str("--root-dir=test_tf_src");
    a_od[3] = cdd_test_mut_str("test_tf_src\\missing_mod.c");
    ASSERT_NEQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(4, a_od));

    a_od[0] = cdd_test_mut_str("--passes=none");
    a_od[1] = cdd_test_mut_str("--out-dir=.");
    a_od[2] = cdd_test_mut_str("/nonexistent_abs_tf.c");
    ASSERT_NEQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(3, a_od));

    a_od[0] = cdd_test_mut_str("--passes=none");
    a_od[1] = cdd_test_mut_str("--out-dir=.");
    a_od[2] = cdd_test_mut_str("\\nonexistent_unc_tf.c");
    ASSERT_NEQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(3, a_od));

    a_od[0] = cdd_test_mut_str("--passes=none");
    a_od[1] = cdd_test_mut_str("--out-dir=.");
    a_od[2] = cdd_test_mut_str("c:nonexistent_drv_tf.c");
    ASSERT_NEQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(3, a_od));

    ASSERT_EQ(CDD_C_SUCCESS, write_to_file("c_colon_tmp", "int z;\n"));
    /* Also test resolve_output_filepath on existing file with ../ and / */
    {
      char *p_slash[4];
      p_slash[0] = cdd_test_mut_str("--passes=none");
      p_slash[1] = cdd_test_mut_str("--out-dir=.");
      p_slash[2] = cdd_test_mut_str("--dry-run");
      p_slash[3] = cdd_test_mut_str("./test_tf_src/../c_colon_tmp");
      ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(4, p_slash));
    }
    remove("c_colon_tmp");
  }

  /* 4. All profile, VLA, Safe-CRT, msvc-ver, rename-main, and -I combinations
   */
  {
    char *a_cfg[15];
    a_cfg[0] = cdd_test_mut_str("--target-msvc=modern");
    a_cfg[1] = cdd_test_mut_str("--msvc-ver=0");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(2, a_cfg));

    a_cfg[0] = cdd_test_mut_str("--target-msvc=legacy");
    a_cfg[1] = cdd_test_mut_str("--target-msvc=modern");
    a_cfg[2] = cdd_test_mut_str("--msvc-ver=1500");
    a_cfg[3] = cdd_test_mut_str("--target-msvc=legacy");
    a_cfg[4] = cdd_test_mut_str("--target-msvc=modern");
    a_cfg[5] = cdd_test_mut_str("--target-msvc=watcom");
    a_cfg[6] = cdd_test_mut_str("--target-msvc=iso-c89");
    a_cfg[7] = cdd_test_mut_str("--target-msvc=iso-c99");
    a_cfg[8] = cdd_test_mut_str("--vla-mode=alloca");
    a_cfg[9] = cdd_test_mut_str("--vla-mode=malloc");
    a_cfg[10] = cdd_test_mut_str("--vla-mode=hybrid");
    a_cfg[11] = cdd_test_mut_str("--safe-crt=guarded");
    a_cfg[12] = cdd_test_mut_str("--safe-crt=msvc-only");
    a_cfg[13] = cdd_test_mut_str("--safe-crt=off");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(14, a_cfg)); /* no input files */

    a_cfg[0] = cdd_test_mut_str("-Iinc1");
    a_cfg[1] = cdd_test_mut_str("-I");
    a_cfg[2] = cdd_test_mut_str("inc2");
    a_cfg[3] = cdd_test_mut_str("--include-dir=inc3");
    a_cfg[4] = cdd_test_mut_str("--rename-main=my_entry");
    a_cfg[5] = cdd_test_mut_str("--fallback-malloc");
    a_cfg[6] = cdd_test_mut_str("--stdout");
    a_cfg[7] = cdd_test_mut_str("test_tf_in.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(8, a_cfg));

    /* OOM on append_include_dir */
    g_cdd_alloc_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, cli_cst_transform_pipeline_main(8, a_cfg));
    g_cdd_alloc_fail = 0;

#ifdef CDD_BUILD_TESTS
    {
      char *a_out_fail[3];
      int sfi;
      int saw_io_err = 0;
      a_out_fail[0] = cdd_test_mut_str("--passes=none");
      a_out_fail[1] = cdd_test_mut_str("--stdout");
      a_out_fail[2] = cdd_test_mut_str("test_tf_in.c");
      for (sfi = 1; sfi <= 40; sfi++) {
        cdd_c_error_t s_rc;
        g_cdd_step_fail = sfi;
        s_rc = cli_cst_transform_pipeline_main(3, a_out_fail);
        g_cdd_step_fail = 0;
        if (s_rc == CDD_C_ERROR_IO)
          saw_io_err = 1;
        if (s_rc == CDD_C_SUCCESS)
          break;
      }
      ASSERT_EQ(1, saw_io_err);
    }
#endif
  }

  /* 5. --stdin / "-" streaming */
#if !defined(_WIN32)
  {
    char *a_stdin[4];
    FILE *orig_in;
    int saved_fd = dup(fileno(stdin));
    orig_in = freopen("test_tf_in.c", "rb", stdin);
    ASSERT(orig_in != NULL);
    a_stdin[0] = cdd_test_mut_str("--passes=none");
    a_stdin[1] = cdd_test_mut_str("--stdin");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(2, a_stdin));

    /* "-" positional input + -o output */
    rewind(stdin);
    a_stdin[0] = cdd_test_mut_str("--passes=none");
    a_stdin[1] = cdd_test_mut_str("-");
    a_stdin[2] = cdd_test_mut_str("-o");
    a_stdin[3] = cdd_test_mut_str("test_stdin_o.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(4, a_stdin));
    remove("test_stdin_o.c");

    /* --stdin with --out-dir and explicit "-" */
    rewind(stdin);
    a_stdin[0] = cdd_test_mut_str("--passes=none");
    a_stdin[1] = cdd_test_mut_str("--stdin");
    a_stdin[2] = cdd_test_mut_str("--out-dir=.");
    a_stdin[3] = cdd_test_mut_str("--dry-run");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(4, a_stdin));

    /* standardize-gnu with "-" positional input */
    rewind(stdin);
    a_stdin[0] = cdd_test_mut_str("--stdout");
    a_stdin[1] = cdd_test_mut_str("-");
    ASSERT_EQ(CDD_C_SUCCESS, cli_standardize_gnu_main(2, a_stdin));

    /* --stdin with virtual filepaths exercises resolve_output_filepath branches
     * (num_files == 1 with from_stdin, '\\' separator, prefix mismatch, '/',
     * '\\' UNC, and 'c:' drive paths) */
    {
      static const char *const k_vpaths[] = {
          "root\\v.c", "root_other/v.c", "/abs_v.c", "\\unc_v.c", "c:drv_v.c"};
      size_t vp;
      char *a_vp[6];
      for (vp = 0; vp < sizeof(k_vpaths) / sizeof(k_vpaths[0]); vp++) {
        rewind(stdin);
        a_vp[0] = cdd_test_mut_str("--passes=none");
        a_vp[1] = cdd_test_mut_str("--stdin");
        a_vp[2] = cdd_test_mut_str("--out-dir=.");
        a_vp[3] = cdd_test_mut_str("--root-dir=root");
        a_vp[4] = cdd_test_mut_str("--dry-run");
        a_vp[5] = cdd_test_mut_str(k_vpaths[vp]);
        ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(6, a_vp));
      }
    }

    /* stdin OOM error */
    rewind(stdin);
    a_stdin[0] = cdd_test_mut_str("--passes=none");
    a_stdin[1] = cdd_test_mut_str("--stdin");
    g_cdd_alloc_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, cli_cst_transform_pipeline_main(2, a_stdin));
    g_cdd_alloc_fail = 0;

    ASSERT_NEQ(-1, dup2(saved_fd, fileno(stdin)));
    close(saved_fd);
  }
#endif

  /* 6. Invalid flag / option error paths */
  {
    char *a_err[4];

    /* Missing -o value */
    a_err[0] = cdd_test_mut_str("-o");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(1, a_err));

    /* Missing -I value */
    a_err[0] = cdd_test_mut_str("-I");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(1, a_err));

    /* Missing --output value & empty --output= */
    a_err[0] = cdd_test_mut_str("--output");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(1, a_err));
    a_err[0] = cdd_test_mut_str("--output=");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(1, a_err));

    /* Bad pass (empty token, overlong token, unknown name), profile, etc. */
    a_err[0] = cdd_test_mut_str("--passes=,gnu");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(1, a_err));
    a_err[0] =
        cdd_test_mut_str("--passes=012345678901234567890123456789012345");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(1, a_err));
    a_err[0] = cdd_test_mut_str("--passes=bad_pass");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(1, a_err));
    a_err[0] = cdd_test_mut_str("--target-msvc=bad_prof");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(1, a_err));
    a_err[0] = cdd_test_mut_str("--msvc-ver=0");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(1, a_err));
    a_err[0] = cdd_test_mut_str("--vla-mode=bad_vla");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(1, a_err));
    a_err[0] = cdd_test_mut_str("--safe-crt=bad_crt");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(1, a_err));
    a_err[0] = cdd_test_mut_str("--outputted");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(1, a_err));

    /* Multiple input files with -o */
    a_err[0] = cdd_test_mut_str("-o");
    a_err[1] = cdd_test_mut_str("out.c");
    a_err[2] = cdd_test_mut_str("test_tf_in.c");
    a_err[3] = cdd_test_mut_str("test_tf_src/sub/mod.c");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(4, a_err));

    /* Out-of-tree write failure (destination path is an existing directory) */
    a_err[0] = cdd_test_mut_str("--passes=none");
    a_err[1] = cdd_test_mut_str("-o");
    a_err[2] = cdd_test_mut_str("test_tf_src");
    a_err[3] = cdd_test_mut_str("test_tf_in.c");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(4, a_err));

    /* Out-of-tree makedirs failure (parent path is a regular file!) */
    a_err[0] = cdd_test_mut_str("--passes=none");
    a_err[1] = cdd_test_mut_str("-o");
    a_err[2] = cdd_test_mut_str("test_tf_in.c/impossible/out.c");
    a_err[3] = cdd_test_mut_str("test_tf_in.c");
    ASSERT_NEQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(4, a_err));

    /* OOM on resolve_output_filepath / write_out_of_tree_file */
    {
      int k;
      a_err[0] = cdd_test_mut_str("--passes=none");
      a_err[1] = cdd_test_mut_str("--out-dir=test_tf_oom_dir");
      a_err[2] = cdd_test_mut_str("--flat");
      a_err[3] = cdd_test_mut_str("test_tf_src/sub/mod.c");
      for (k = 1; k <= 30; k++) {
        g_cdd_alloc_fail = k;
        if (cli_cst_transform_pipeline_main(4, a_err) == CDD_C_SUCCESS) {
          g_cdd_alloc_fail = 0;
          break;
        }
      }
      g_cdd_alloc_fail = 0;
      remove("test_tf_oom_dir/mod.c");
#ifdef _WIN32
      _rmdir("test_tf_oom_dir");
#else
      rmdir("test_tf_oom_dir");
#endif

      a_err[0] = cdd_test_mut_str("--passes=extern_c");
      a_err[1] = cdd_test_mut_str("-Iinc");
      a_err[2] = cdd_test_mut_str("--stdout");
      a_err[3] = cdd_test_mut_str("test_tf_in.c");
      for (k = 1; k <= 50; k++) {
        g_cdd_alloc_fail = k;
        if (cli_cst_transform_pipeline_main(4, a_err) == CDD_C_SUCCESS) {
          g_cdd_alloc_fail = 0;
          break;
        }
      }
      g_cdd_alloc_fail = 0;
    }
  }

  remove("test_tf_src/sub/mod.c");
#ifdef _WIN32
  _rmdir("test_tf_src/sub");
  _rmdir("test_tf_src");
#else
  rmdir("test_tf_src/sub");
  rmdir("test_tf_src");
#endif
  remove("test_tf_in.c");
  PASS();
}

/**
 * @brief Exercises `--with-auto-win-msvc`, `--llp64-safe`, `--bsd-compat`,
 * `--transform-local-includes`, `-I` header macro indexing, `#include_next`,
 * BSD/BusyBox attributes, `const` integer folding, nested union designated
 * initializers, and `/ 0.0` lowering through `cli_cst_transform_pipeline_main`.
 *
 * @return Greatest test result.
 */
TEST test_cli_cst_zero_patch_porting_pipeline(void) {
  static const char *const k_hdr[] = {
      "#ifndef EXT_MACROS_H\n",
      "#define EXT_MACROS_H\n",
      "#define HDR_STMT(x) \\\r\n  ({ int _y = (x); \\\n     _y + 1; })\n",
      "#define LITERAL(T) (T)\n",
      "#include \"ext_sub.h\"\n",
      "#include \"ext_macros.h\"\n",
      "#include_next <stdlib.h>\n",
      "#include_next <unistd.h>\n",
      "#endif\n"};
  static const char *const k_c[] = {
      "#include \"ext_macros.h\"\n",
      "#include \"ext_macros.h\"\n",
      "#include \"../outside_skip.h\"\n",
      "#define INTOFF ({ g_int++; asm volatile(\"\" : : : \"memory\"); })\n",
      "typedef struct ep_port ep_port_t;\n",
      "typedef struct ep_port { int fd; } ep_port_t;\n",
      "typedef void (*fn_td_p)(int);\n",
      "typedef int dup_i_t;\n",
      "typedef int dup_i_t;\n",
      "typedef unsigned int WORD;\n",
      "struct Pair { int a; int b; } __packed;\n",
      "struct Pack2 { struct { char c; } inner; } PACKED;\n",
      "struct Al1 { int x; } __aligned(sizeof(void *));\n",
      "struct Al2 { int x; } __aligned(sizeof(double));\n",
      "struct Al3 { int x; } __aligned(sizeof(int));\n",
      "struct Al4 { int x; } __aligned(sizeof(short));\n",
      "struct Al5 { int x; } __aligned(sizeof(char));\n",
      "struct Al6 { int x; } __aligned(16);\n",
      "struct Al0 { int x; } __aligned();\n",
      "__attribute__((aligned(sizeof(struct Pair)))) struct AlDyn { int x; "
      "};\n",
      "enum { E_CONST = 4 };\n",
      "static const int kBase = 4;\n",
      "static const int kDerived = kBase + E_CONST + (int)sizeof(int);\n",
      "static int g_int = kDerived;\n",
      "static const struct Pair k_pair = (struct Pair){ .b = 2, .a = 1 };\n",
      "typedef struct { int kind; union { void *p; double number; } u; } jv;\n",
      "typedef struct { int tag; union { int val; int alt; }; } anon_jv;\n",
      "_Pragma(\"pack(push, 4)\")\n",
      "_Pragma(\"comment(lib, \\\"ws2_32\\\")\")\n",
      "_Pragma(\"pack(pop)\")\n",
      "void die_fn(void) __dead2;\n",
      "int unused_fn(int a __unused) __pure2 { return a; }\n",
      "inline void helper_inl(void) { g_int++; }\n",
      "inline static void inl_st(void) {}\n",
      "inline void inl_proto(void);\n",
      "void empty_fn(void) {}\n",
      "void side_void(void) { helper_inl(); inl_st(); empty_fn(); }\n",
      "void VoidCaller(int c) { if ((c)) INTOFF; else INTOFF; while (0) "
      "INTOFF; return "
      "side_void(); }\n",
      "double fpair(double a, double b) { return a + b; }\n",
      "double neg_z(void) { return -1.0 / 0.0; }\n",
      "double port_all(int n, double x) {\n",
      "  const int kMax = 8;\n",
      "  const char *s_ign = \"hi\";\n",
      "  int dyn_v = unused_fn(1);\n",
      "  const int kCall = unused_fn(2);\n",
      "  const int kVar = dyn_v;\n",
      "  char seq[kMax];\n",
      "  char prefixes[n + 1][16];\n",
      "  const char *esc = \"\\e[0m\\n\";\n",
      "  char ec = '\\e';\n",
      "  jv j = { 1, { .p = (void *)0, .number = x } };\n",
      "  struct Pair p2 = LITERAL(struct Pair){ 3, 4 };\n",
      "  double inf = 1 / 0.0;\n",
      "  double ninf = (-1.0 / 0.0) + fpair(-1.0 / 0.0, -2.0 / 0.0);\n",
      "  unsigned long fn_u = (unsigned long)side_void;\n",
      "  int hm = HDR_STMT(3);\n",
      "  seq[0] = (char)(ec + esc[0] + s_ign[0] + kCall + kVar + hm);\n",
      "  prefixes[0][0] = seq[0];\n",
      "  return j.u.number + (double)p2.a + inf + ninf + (double)fn_u +\n",
      "         (double)prefixes[0][0] + (double)k_pair.a;\n",
      "}\n"};
  char hsrc[1024];
  char csrc[3072];
  size_t li, pos;
  char *out_c = NULL;
  char *out_h = NULL;
  size_t out_sz = 0;
  char *args[12];
  int k;

  pos = 0;
  for (li = 0; li < sizeof(k_hdr) / sizeof(k_hdr[0]); li++) {
    size_t ll = strlen(k_hdr[li]);
    memcpy(hsrc + pos, k_hdr[li], ll);
    pos += ll;
  }
  hsrc[pos] = '\0';

  pos = 0;
  for (li = 0; li < sizeof(k_c) / sizeof(k_c[0]); li++) {
    size_t ll = strlen(k_c[li]);
    memcpy(csrc + pos, k_c[li], ll);
    pos += ll;
  }
  csrc[pos] = '\0';

  g_cdd_last_alloc_err = makedir("test_zp_root");
  g_cdd_last_alloc_err = makedir("test_zp_root/inc1");
  g_cdd_last_alloc_err = makedir("test_zp_root/inc2");
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_zp_root/inc1/ext_macros.h", hsrc));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_zp_root/inc1/ext_sub.h",
                                         "typedef int zp_t;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_zp_root/inc1/stdlib.h", "/* wrap1 */\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_zp_root/inc2/stdlib.h", "/* wrap2 */\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_zp_root/inc1/unistd.h", "/* wrapu */\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_zp_root/port_unit.c", csrc));

  args[0] = cdd_test_mut_str("--with-auto-win-msvc");
  args[1] = cdd_test_mut_str("--llp64-safe");
  args[2] = cdd_test_mut_str("--bsd-compat");
  args[3] = cdd_test_mut_str("--target-msvc=legacy");
  args[4] = cdd_test_mut_str("--transform-local-includes");
  args[5] = cdd_test_mut_str("--root-dir=test_zp_root/");
  args[6] = cdd_test_mut_str("-Itest_zp_root/inc1");
  args[7] = cdd_test_mut_str("-Itest_zp_root/inc2");
  args[8] = cdd_test_mut_str("--out-dir=test_zp_out");
  args[9] = cdd_test_mut_str("test_zp_root/port_unit.c");

  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(10, args));

  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_zp_out/port_unit.c", "rb", &out_c, &out_sz));
  ASSERT(out_c != NULL);
  ASSERT(strstr(out_c, "#pragma pack(push, 1)") != NULL);
  ASSERT(strstr(out_c, "__declspec(align(8))") != NULL);
  ASSERT(strstr(out_c, "__declspec(noreturn)") != NULL);
  ASSERT(strstr(out_c, "((double)((float)(1e+300)))") != NULL);
  ASSERT(strstr(out_c, "(-((double)((float)(1e+300))))") != NULL);
  ASSERT(strstr(out_c, "j.u.number = x;") != NULL);
  C_CDD_FREE(out_c);

  /* Exercise 2D VLA modes (legacy hybrid, modern hybrid, modern malloc) */
  {
    char *vargs[11];
    memcpy(vargs, args, 10 * sizeof(char *));
    vargs[9] = cdd_test_mut_str("--vla-mode=hybrid");
    vargs[10] = cdd_test_mut_str("test_zp_root/port_unit.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(11, vargs));
    vargs[3] = cdd_test_mut_str("--target-msvc=modern");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(11, vargs));
    vargs[9] = cdd_test_mut_str("--vla-mode=malloc");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(11, vargs));
  }

  ASSERT_EQ(CDD_C_SUCCESS, read_to_file("test_zp_out/inc1/ext_macros.h", "rb",
                                        &out_h, &out_sz));
  ASSERT(out_h != NULL);
  ASSERT(strstr(out_h, "inc2/stdlib.h") != NULL);
  ASSERT(strstr(out_h, "inc1/unistd.h") != NULL);
  C_CDD_FREE(out_h);

  /* Root-dir="/" edge case and OOM sweep */
  args[5] = cdd_test_mut_str("--root-dir=/");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(10, args));
  args[5] = cdd_test_mut_str("--root-dir=test_zp_root/");
  for (k = 1; k <= 800; k++) {
    cdd_c_error_t orc;
    g_cdd_alloc_fail = k;
    orc = cli_cst_transform_pipeline_main(10, args);
    g_cdd_alloc_fail = 0;
    if (orc == CDD_C_SUCCESS)
      break;
  }
  for (k = 1; k <= 800; k++) {
    cdd_c_error_t src_rc;
    g_cdd_step_fail = k;
    src_rc = cli_cst_transform_pipeline_main(10, args);
    g_cdd_step_fail = 0;
    if (src_rc == CDD_C_SUCCESS)
      break;
  }

  remove("test_zp_out/test_zp_root/inc1/ext_macros.h");
  remove("test_zp_out/test_zp_root/inc1/ext_sub.h");
  remove("test_zp_out/test_zp_root/port_unit.c");
  remove("test_zp_out/inc1/ext_macros.h");
  remove("test_zp_out/inc1/ext_sub.h");
  remove("test_zp_out/port_unit.c");
  remove("test_zp_root/inc1/ext_macros.h");
  remove("test_zp_root/inc1/ext_sub.h");
  remove("test_zp_root/inc1/stdlib.h");
  remove("test_zp_root/inc2/stdlib.h");
  remove("test_zp_root/inc1/unistd.h");
  remove("test_zp_root/port_unit.c");
#ifdef _WIN32
  _rmdir("test_zp_out/test_zp_root/inc1");
  _rmdir("test_zp_out/test_zp_root");
  _rmdir("test_zp_out/inc1");
  _rmdir("test_zp_out");
  _rmdir("test_zp_root/inc1");
  _rmdir("test_zp_root/inc2");
  _rmdir("test_zp_root");
#else
  rmdir("test_zp_out/test_zp_root/inc1");
  rmdir("test_zp_out/test_zp_root");
  rmdir("test_zp_out/inc1");
  rmdir("test_zp_out");
  rmdir("test_zp_root/inc1");
  rmdir("test_zp_root/inc2");
  rmdir("test_zp_root");
#endif
  PASS();
}

/**
 * @brief Exercises targeted fault-injection sweeps across semantic nested-union
 * registration, BSD/Pragma GNU lowering, C89/C11 lowering, and local-header
 * CLI discovery.
 *
 * @return Greatest test result.
 */
TEST test_cli_cst_zero_patch_micro_faults(void) {
#ifdef CDD_BUILD_TESTS
  static const char k_sem[] =
      "typedef struct { int a; union { int x; } u; } jv;\n";
  static const char k_gnu[] =
      "_Pragma(\"pack(1)\")\n"
      "struct P { int x; } __packed;\n"
      "struct PInit { int x; } __packed g_pi = { 0 };\n"
      "struct A { int x; } __aligned(sizeof(int *));\n"
      "void f(void) __dead2;\n"
      "void g(int a __unused) { if (a) ({ __unused _ReadWriteBarrier(); }); "
      "}\n";
  static const char k_low[] =
      "enum { E0 = 2 };\n"
      "typedef int T;\n"
      "typedef int T;\n"
      "typedef struct S S;\n"
      "typedef struct S { int a; } S;\n"
      "static const struct S ks = (struct S){ 1 };\n"
      "static const int kC = 4;\n"
      "static const int kD = kC + E0;\n"
      "static int gi = kD;\n"
      "typedef struct { int k; union { int v; } u; } J;\n"
      "void f(int n) {\n"
      "  const int kStr = (int)\"ab\";\n"
      "  const int kM = 4;\n"
      "  char a[kM];\n"
      "  char b[n][4];\n"
      "  J j = { 1, { .v = 2 } };\n"
      "  double z = 1.0 / 0;\n"
      "  a[0] = (char)(b[0][0] + j.u.v + (int)z + gi + ks.a + kStr);\n"
      "}\n";
  static const char k_low_tiny1[] =
      "typedef struct { int k; union { int v; } u; } J;\n"
      "void f(void) { J j = { 1, { .v = 2 } }; double z = 1.0 / 0.0; "
      "if (j.k && z > 0.0) {} }\n";
  static const char k_low_tiny2[] = "enum { E0 = 2 };\n"
                                    "static const int kD = E0 + 1;\n"
                                    "extern inline void ei(void) {}\n";
  int k, m;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;

  /* 1. Nested union semantic analysis fault sweep */
  for (k = 1; k <= 60; k++) {
    cdd_cst_scope_env_t *env = NULL;
    cdd_c_error_t rc;
    tree = NULL;
    g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(k_sem), &tree);
    if (tree) {
      g_cdd_sem_fail_step = k;
      rc = cdd_cst_build_semantic_info(tree, &env);
      g_cdd_sem_fail_step = 0;
      if (env)
        g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      if (rc == CDD_C_SUCCESS)
        break;
    }
  }
  for (k = 1; k <= 60; k++) {
    cdd_cst_scope_env_t *env = NULL;
    cdd_c_error_t rc;
    tree = NULL;
    g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(k_sem), &tree);
    if (tree) {
      g_cdd_alloc_fail = k;
      rc = cdd_cst_build_semantic_info(tree, &env);
      g_cdd_alloc_fail = 0;
      if (env)
        g_cdd_last_alloc_err = cdd_cst_scope_env_free(env);
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      if (rc == CDD_C_SUCCESS)
        break;
    }
  }

  /* 2. GNU BSD/Pragma + braceless void statement-expression fault sweep */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
  for (k = 1; k <= 1000; k++) {
    cdd_c_error_t rc;
    tree = NULL;
    g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(k_gnu), &tree);
    if (tree) {
      g_cdd_step_fail = k;
      rc = cdd_transform_gnu(tree, &cfg);
      g_cdd_step_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      if (rc == CDD_C_SUCCESS)
        break;
    }
  }
  for (k = 1; k <= 1000; k++) {
    cdd_c_error_t rc;
    tree = NULL;
    g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(k_gnu), &tree);
    if (tree) {
      g_cdd_alloc_fail = k;
      rc = cdd_transform_gnu(tree, &cfg);
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      if (rc == CDD_C_SUCCESS)
        break;
    }
  }

  /* 3. C lowering micro fault sweep across legacy/modern VLA modes */
  for (m = 0; m < 3; m++) {
    memset(&cfg, 0, sizeof(cfg));
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    if (m == 0) {
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
      cfg.target_c89 = 1;
    } else if (m == 1) {
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.vla_mode = CDD_VLA_MODE_HYBRID;
    } else {
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.vla_mode = CDD_VLA_MODE_MALLOC;
    }
    for (k = 1; k <= 1200; k++) {
      cdd_c_error_t rc;
      tree = NULL;
      g_cdd_last_alloc_err =
          cdd_cst_parse(az_span_create_from_str(k_low), &tree);
      if (tree) {
        g_cdd_step_fail = k;
        rc = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_step_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
    for (k = 1; k <= 1200; k++) {
      cdd_c_error_t rc;
      tree = NULL;
      g_cdd_last_alloc_err =
          cdd_cst_parse(az_span_create_from_str(k_low), &tree);
      if (tree) {
        g_cdd_alloc_fail = k;
        rc = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_alloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
    for (k = 1; k <= 200; k++) {
      cdd_c_error_t rc;
      tree = NULL;
      g_cdd_last_alloc_err =
          cdd_cst_parse(az_span_create_from_str(k_low_tiny1), &tree);
      if (tree) {
        g_cdd_step_fail = k;
        rc = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_step_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
    for (k = 1; k <= 2000; k++) {
      cdd_c_error_t rc;
      tree = NULL;
      g_cdd_last_alloc_err =
          cdd_cst_parse(az_span_create_from_str(k_low_tiny2), &tree);
      if (tree) {
        g_cdd_step_fail = k;
        rc = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_step_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
  }

  /* 4. Tiny `--passes=none --transform-local-includes` OOM & branch sweep */
  {
    char *margs[9];
    g_cdd_last_alloc_err = makedir("test_zp_m");
    g_cdd_last_alloc_err = makedir("test_zp_m_other");
    g_cdd_last_alloc_err = makedir("other_inc");
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_zp_m/h.h", "typedef int mh_t;\n"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file(
                  "test_zp_m/u.c",
                  "  #  define X_M 1\n"
                  "#include_next <limits.h>\n"
                  "#include <stdio.h>\n"
                  "#include \"\"\n"
                  "#include \"unterm_nl\n"
                  "#include \"win_sep.h\"\n"
                  "  #  include \"h.h\"\n"
                  "/* trailing comment no newline */ #include \"unterm_eof"));
    /* With -o (no --out-dir, hits !opts->out_dir) */
    margs[0] = cdd_test_mut_str("--passes=none");
    margs[1] = cdd_test_mut_str("--transform-local-includes");
    margs[2] = cdd_test_mut_str("-o");
    margs[3] = cdd_test_mut_str("test_zp_mo_single.c");
    margs[4] = cdd_test_mut_str("test_zp_m/u.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(5, margs));
    remove("test_zp_mo_single.c");

    /* Without --root-dir (hits !opts->root_dir) */
    margs[2] = cdd_test_mut_str("--out-dir=test_zp_mo");
    margs[3] = cdd_test_mut_str("test_zp_m/u.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(4, margs));

    /* With -Itest_zp_m_other (prefix match without '/' or '\\') and -Iother_inc
     */
    margs[3] = cdd_test_mut_str("--root-dir=test_zp_m");
    margs[4] = cdd_test_mut_str("-Itest_zp_m_other");
    margs[5] = cdd_test_mut_str("-Iother_inc");
    margs[6] = cdd_test_mut_str("test_zp_m/u.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, margs));

    /* Backslash candidate separator branch + tab/quote/EOF `#include` forms */
    {
      char long_inc[320];
      size_t li_k;
      memcpy(long_inc, "#include \"", 10);
      for (li_k = 0; li_k < 270; li_k++)
        long_inc[10 + li_k] = 'a';
      memcpy(long_inc + 280, ".h\"\n", 5);
      ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_zp_m/long.c", long_inc));
      margs[4] = cdd_test_mut_str("-Itest_zp_m\\sub");
      margs[6] = cdd_test_mut_str("test_zp_m/long.c");
      ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, margs));
      remove("test_zp_mo/long.c");
      remove("test_zp_m/long.c");

      ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_zp_m/inc_edges.c",
                                             "\t#\tinclude\t\"h.h\"\n"
                                             "#include\"h.h\"\n"
                                             "int ie_x;\n"
                                             "#include \"unterm_eof"));
      margs[3] = cdd_test_mut_str("--root-dir=test_zp_m\\");
      margs[6] = cdd_test_mut_str("test_zp_m/inc_edges.c");
      ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, margs));
      margs[3] = cdd_test_mut_str("--root-dir=test_zp_m");
      remove("test_zp_mo/inc_edges.c");
      remove("test_zp_m/inc_edges.c");
    }

    margs[4] = cdd_test_mut_str("test_zp_m/u.c");
    for (k = 1; k <= 50; k++) {
      cdd_c_error_t rc;
      g_cdd_alloc_fail = k;
      rc = cli_cst_transform_pipeline_main(5, margs);
      g_cdd_alloc_fail = 0;
      if (rc == CDD_C_SUCCESS)
        break;
    }
    remove("test_zp_mo/test_zp_m/u.c");
    remove("test_zp_mo/h.h");
    remove("test_zp_mo/u.c");
    remove("test_zp_m/h.h");
    remove("test_zp_m/u.c");
#ifdef _WIN32
    _rmdir("test_zp_mo/test_zp_m");
    _rmdir("test_zp_mo");
    _rmdir("test_zp_m");
    _rmdir("test_zp_m_other");
    _rmdir("other_inc");
#else
    rmdir("test_zp_mo/test_zp_m");
    rmdir("test_zp_mo");
    rmdir("test_zp_m");
    rmdir("test_zp_m_other");
    rmdir("other_inc");
#endif
  }
#endif
  PASS();
}

/**
 * @brief Verifies `--transform-local-includes` propagates parent TU `#include`
 * and `#define` macro context into mid-file included `.c` / `.inc` template
 * sources (e.g. `xatonum_template.c` and nested `unxz/xz_dec_stream.c`).
 *
 * @return Greatest test result.
 */
TEST test_cli_cst_transform_local_c_template_includes(void) {
  char *args[8];
  char *tmpl_out = NULL;
  char *xz_out = NULL;
  size_t out_sz = 0;

  g_cdd_last_alloc_err = makedir("test_tmpl_root");
  g_cdd_last_alloc_err = makedir("test_tmpl_root/inc");
  g_cdd_last_alloc_err = makedir("test_tmpl_root/unxz");

  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_tmpl_root/inc/libbb.h",
                          "#define bb_isspace(a) ({ unsigned char _c = (a) - "
                          "9; _c == 23 || _c <= 4; })\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_tmpl_root/unxz/xz_private.h",
                          "#define get_le32(p) ({ const unsigned char *_b = "
                          "(const unsigned char *)(p); (unsigned)_b[0]; })\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_tmpl_root/xatonum_template.c",
                          "int parse_num(int c) { return bb_isspace(c); }\n"
                          "#include \"unxz/xz_dec_stream.c\"\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_tmpl_root/unxz/xz_dec_stream.c",
                    "unsigned rd32(const void *p, int c) { return get_le32(p) "
                    "+ (unsigned)bb_isspace(c); }\n"
                    "#include \"tail.inc\"\n"
                    "#include \"noext_hdr\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_tmpl_root/unxz/tail.inc",
                          "int inc_fn(int c) { return bb_isspace(c); }\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_tmpl_root/unxz/noext_hdr", "int noext_v;\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_tmpl_root/xatonum.c",
                                         "#include \"libbb.h\"\n"
                                         "#include \"unxz/xz_private.h\"\n"
                                         "#include \"xatonum_template.c\"\n"));

  args[0] = cdd_test_mut_str("--target-msvc=legacy");
  args[1] = cdd_test_mut_str("--with-auto-win-msvc");
  args[2] = cdd_test_mut_str("--transform-local-includes");
  args[3] = cdd_test_mut_str("--root-dir=test_tmpl_root");
  args[4] = cdd_test_mut_str("--out-dir=test_tmpl_out");
  args[5] = cdd_test_mut_str("-Itest_tmpl_root/inc");
  args[6] = cdd_test_mut_str("test_tmpl_root/xatonum.c");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));

  ASSERT_EQ(CDD_C_SUCCESS, read_to_file("test_tmpl_out/xatonum_template.c",
                                        "rb", &tmpl_out, &out_sz));
  ASSERT(tmpl_out != NULL);
  ASSERT(strstr(tmpl_out, "bb_isspace(") == NULL);
  ASSERT(strstr(tmpl_out, "({") == NULL);
  C_CDD_FREE(tmpl_out);

  ASSERT_EQ(CDD_C_SUCCESS, read_to_file("test_tmpl_out/unxz/xz_dec_stream.c",
                                        "rb", &xz_out, &out_sz));
  ASSERT(xz_out != NULL);
  ASSERT(strstr(xz_out, "get_le32(") == NULL);
  ASSERT(strstr(xz_out, "bb_isspace(") == NULL);
  ASSERT(strstr(xz_out, "({") == NULL);
  C_CDD_FREE(xz_out);

  /* Exercise `with_auto_win_msvc` pipeline without `CDD_PASS_MACROS` */
  {
    cdd_cst_tree_t *pt = NULL;
    cdd_transform_config_t pcfg;
    memset(&pcfg, 0, sizeof(pcfg));
    pcfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int x;\n"), &pt));
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_transform_pipeline(pt, CDD_PASS_GNU | CDD_PASS_C_LOWERING, &pcfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(pt));
  }

#ifdef CDD_BUILD_TESTS
  {
    int k;
    char *mini_args[5];
    for (k = 1; k <= 30; k++) {
      cdd_cst_tree_t *rt = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str("int x;\n"), &rt));
      g_cdd_alloc_fail = k;
      g_cdd_last_alloc_err =
          cdd_transform_pipeline(rt, CDD_PASS_MACROS | CDD_PASS_GNU, NULL);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(rt));
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_tmpl_root/mini_t.c", "int mt_x;\n"));
    ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_tmpl_root/mini_p.c",
                                           "#include \"mini_t.c\"\n"));
    mini_args[0] = cdd_test_mut_str("--passes=macros");
    mini_args[1] = cdd_test_mut_str("--transform-local-includes");
    mini_args[2] = cdd_test_mut_str("--root-dir=test_tmpl_root");
    mini_args[3] = cdd_test_mut_str("--out-dir=test_tmpl_out");
    mini_args[4] = cdd_test_mut_str("test_tmpl_root/mini_p.c");
    for (k = 1; k <= 80; k++) {
      cdd_c_error_t orc;
      g_cdd_alloc_fail = k;
      orc = cli_cst_transform_pipeline_main(5, mini_args);
      g_cdd_alloc_fail = 0;
      if (orc == CDD_C_SUCCESS)
        break;
    }
    remove("test_tmpl_out/mini_t.c");
    remove("test_tmpl_out/mini_p.c");
    remove("test_tmpl_root/mini_t.c");
    remove("test_tmpl_root/mini_p.c");
  }
#endif

  remove("test_tmpl_out/unxz/tail.inc");
  remove("test_tmpl_out/unxz/noext_hdr");
  remove("test_tmpl_root/unxz/tail.inc");
  remove("test_tmpl_root/unxz/noext_hdr");

  remove("test_tmpl_out/inc/libbb.h");
  remove("test_tmpl_out/unxz/xz_private.h");
  remove("test_tmpl_out/unxz/xz_dec_stream.c");
  remove("test_tmpl_out/xatonum_template.c");
  remove("test_tmpl_out/xatonum.c");
  remove("test_tmpl_root/inc/libbb.h");
  remove("test_tmpl_root/unxz/xz_private.h");
  remove("test_tmpl_root/unxz/xz_dec_stream.c");
  remove("test_tmpl_root/xatonum_template.c");
  remove("test_tmpl_root/xatonum.c");
#ifdef _WIN32
  _rmdir("test_tmpl_out/inc");
  _rmdir("test_tmpl_out/unxz");
  _rmdir("test_tmpl_out");
  _rmdir("test_tmpl_root/inc");
  _rmdir("test_tmpl_root/unxz");
  _rmdir("test_tmpl_root");
#else
  rmdir("test_tmpl_out/inc");
  rmdir("test_tmpl_out/unxz");
  rmdir("test_tmpl_out");
  rmdir("test_tmpl_root/inc");
  rmdir("test_tmpl_root/unxz");
  rmdir("test_tmpl_root");
#endif
  PASS();
}

/**
 * @brief Verifies C++ source/header detection (`is_cxx_filepath`) and
 * `cdd_transform_cxx_pipeline` across `.cc`, `.cpp`, `.cxx`, `.hh`, `.hpp`,
 * and `.hxx` extensions including OOM and step-fail paths.
 *
 * @return Greatest test result.
 */
TEST test_cli_cst_cxx_pipeline_and_extensions(void) {
  static const char *const k_exts[] = {".cc", ".cpp", ".cxx",
                                       ".hh", ".hpp", ".hxx"};
  static const char k_cxx_src[] =
      "struct Writer { int (*write)(int); void nop() const override {} };\n"
      "int lex_ch(int c, struct Writer *w) {\n"
      "  switch (c) {\n"
      "    case 'a' ... 'c': return w->write(c);\n"
      "    default: return 0;\n"
      "  }\n"
      "}\n";
  size_t ei;
  char *args[6];

  g_cdd_last_alloc_err = makedir("test_cxx_in");
  for (ei = 0; ei < sizeof(k_exts) / sizeof(k_exts[0]); ei++) {
    char in_p[64];
    char out_p[64];
    char *emitted = NULL;
    size_t esz = 0;
    CDD_SNPRINTF(in_p, sizeof(in_p), "test_cxx_in/unit%s", k_exts[ei]);
    CDD_SNPRINTF(out_p, sizeof(out_p), "test_cxx_out/unit%s", k_exts[ei]);
    ASSERT_EQ(CDD_C_SUCCESS, write_to_file(in_p, k_cxx_src));
    args[0] = cdd_test_mut_str("--passes=gnu,msvc_port");
    args[1] = cdd_test_mut_str("--with-auto-win-msvc");
    args[2] = cdd_test_mut_str("--bsd-compat");
    args[3] = cdd_test_mut_str("--root-dir=test_cxx_in");
    args[4] = cdd_test_mut_str("--out-dir=test_cxx_out");
    args[5] = in_p;
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(6, args));
    ASSERT_EQ(CDD_C_SUCCESS, read_to_file(out_p, "rb", &emitted, &esz));
    ASSERT(emitted != NULL);
    ASSERT(strstr(emitted, "case 'b':") != NULL);
    ASSERT(strstr(emitted, "(w->write)(c)") != NULL);
    ASSERT(strstr(emitted, "override") != NULL);
    C_CDD_FREE(emitted);
    remove(out_p);
  }

  /* Cover pass combinations: msvc_port-only, gnu-only, none */
  args[0] = cdd_test_mut_str("--passes=msvc_port");
  args[5] = cdd_test_mut_str("test_cxx_in/unit.cc");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(6, args));
  remove("test_cxx_out/unit.cc");

  args[0] = cdd_test_mut_str("--passes=gnu");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(6, args));
  remove("test_cxx_out/unit.cc");

  args[0] = cdd_test_mut_str("--passes=none");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(6, args));
  remove("test_cxx_out/unit.cc");

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    args[0] = cdd_test_mut_str("--passes=gnu,msvc_port");
    for (fk = 1; fk <= 150; fk++) {
      cdd_c_error_t rc_f;
      g_cdd_alloc_fail = fk;
      rc_f = cli_cst_transform_pipeline_main(6, args);
      g_cdd_alloc_fail = 0;
      if (rc_f == CDD_C_SUCCESS)
        break;
    }
    remove("test_cxx_out/unit.cc");
    for (fk = 1; fk <= 220; fk++) {
      cdd_c_error_t rc_f;
      g_cdd_step_fail = fk;
      rc_f = cli_cst_transform_pipeline_main(6, args);
      g_cdd_step_fail = 0;
      if (rc_f == CDD_C_SUCCESS)
        break;
    }
    remove("test_cxx_out/unit.cc");
  }
#endif

  for (ei = 0; ei < sizeof(k_exts) / sizeof(k_exts[0]); ei++) {
    char in_p[64];
    CDD_SNPRINTF(in_p, sizeof(in_p), "test_cxx_in/unit%s", k_exts[ei]);
    remove(in_p);
  }
#ifdef _WIN32
  _rmdir("test_cxx_out/test_cxx_in");
  _rmdir("test_cxx_out");
  _rmdir("test_cxx_in");
#else
  rmdir("test_cxx_out/test_cxx_in");
  rmdir("test_cxx_out");
  rmdir("test_cxx_in");
#endif
  PASS();
}

/**
 * @brief Exercises `--target-msvc=iso-c11`, `--depfile <path.d>`, and
 * parent-relative `#include "../..."` canonicalization under
 * `--transform-local-includes` (including space/backslash escaping and
 * out-of-root traversal rejection).
 *
 * @return Greatest test result.
 */
TEST test_cli_cst_iso_c11_depfile_and_parent_rel_includes(void) {
  char *args[10];
  char *emitted = NULL;
  char *dep_txt = NULL;
  size_t sz = 0;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_rel_root/ext dir"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_rel_root/missing_d"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_rel_root/missing_d/fnmatch.h",
                                         "typedef int gawk_fnm_t;\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_rel_root/missing_d/strptime.c",
                                         "#if __STDC_VERSION__ >= 201112L\n"
                                         "_Atomic int g_c11_at;\n"
                                         "#endif\n"
                                         "__thread int g_c11_tls;\n"
                                         "_Thread_local int g_c11_tls2;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_rel_root/ext dir/time.c",
                          "#include \"../missing_d/fnmatch.h\"\n"
                          "#include \"../missing_d/fnmatch.h\"\n"
                          "#include \"../missing_d/strptime.c\"\n"
                          "#include \"../../../outside_not_exist.h\"\n"
                          "gawk_fnm_t use_fnm(void) { return 0; }\n"));

  args[0] = cdd_test_mut_str("--target-msvc=iso-c11");
  args[1] = cdd_test_mut_str("--passes=all");
  args[2] = cdd_test_mut_str("--transform-local-includes");
  args[3] = cdd_test_mut_str("--root-dir=test_rel_root");
  args[4] = cdd_test_mut_str("--out-dir=test_rel_out");
  args[5] = cdd_test_mut_str("--depfile=test_rel_out/time.c.d");
  args[6] = cdd_test_mut_str("test_rel_root/ext dir/time.c");
  args[7] = cdd_test_mut_str("test_rel_root/missing_d/fnmatch.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(8, args));

  ASSERT_EQ(CDD_C_SUCCESS, read_to_file("test_rel_out/missing_d/strptime.c",
                                        "rb", &emitted, &sz));
  ASSERT(strstr(emitted, "_Atomic int g_c11_at;") != NULL);
  ASSERT(strstr(emitted, "_Thread_local int g_c11_tls;") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_rel_out/time.c.d", "rb", &dep_txt, &sz));
  ASSERT(strstr(dep_txt, "ext\\ dir/time.c:") != NULL);
  ASSERT(strstr(dep_txt, "test_rel_root/missing_d/fnmatch.h") != NULL);
  ASSERT(strstr(dep_txt, "test_rel_root/missing_d/strptime.c") != NULL);
  C_CDD_FREE(dep_txt);
  dep_txt = NULL;

  /* `--root-dir=.` and prefix-mismatch (`test_rel_ro`) + backslash depfile */
  args[3] = cdd_test_mut_str("--root-dir=.");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));
  args[3] = cdd_test_mut_str("--root-dir=test_rel_ro");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));
  args[3] = cdd_test_mut_str("--root-dir=test_rel_root");

  /* `--depfile` with `--dry-run`, `-o` backslash path, and `--fix` */
  args[7] = cdd_test_mut_str("--dry-run");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(8, args));

  args[0] = cdd_test_mut_str("--passes=none");
  args[1] = cdd_test_mut_str("-o");
  args[2] = cdd_test_mut_str("test_rel_out/bs\\out.h");
  args[3] = cdd_test_mut_str("--depfile=test_rel_out/bs.d");
  args[4] = cdd_test_mut_str("test_rel_root/missing_d/fnmatch.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(5, args));
  remove("test_rel_out/bs\\out.h");
  remove("test_rel_out/bs/out.h");
#ifdef _WIN32
  _rmdir("test_rel_out/bs");
#else
  rmdir("test_rel_out/bs");
#endif
  remove("test_rel_out/bs.d");

  args[0] = cdd_test_mut_str("--passes=none");
  args[1] = cdd_test_mut_str("--fix");
  args[2] = cdd_test_mut_str("--depfile=test_rel_out/fix.d");
  args[3] = cdd_test_mut_str("test_rel_root/missing_d/fnmatch.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(4, args));

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 200; fk++) {
      cdd_c_error_t frc;
      g_cdd_alloc_fail = fk;
      frc = cli_cst_transform_pipeline_main(4, args);
      g_cdd_alloc_fail = 0;
      if (frc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 200; fk++) {
      cdd_c_error_t frc;
      g_cdd_step_fail = fk;
      frc = cli_cst_transform_pipeline_main(4, args);
      g_cdd_step_fail = 0;
      if (frc == CDD_C_SUCCESS)
        break;
    }
    remove("test_rel_out/fix.d");

    args[0] = cdd_test_mut_str("--passes=none");
    args[1] = cdd_test_mut_str("--transform-local-includes");
    args[2] = cdd_test_mut_str("--root-dir=test_rel_root");
    args[3] = cdd_test_mut_str("--out-dir=test_rel_out");
    args[4] = cdd_test_mut_str("--depfile=test_rel_out/time.c.d");
    args[5] = cdd_test_mut_str("test_rel_root/ext dir/time.c");
    for (fk = 1; fk <= 400; fk++) {
      cdd_c_error_t frc;
      g_cdd_alloc_fail = fk;
      frc = cli_cst_transform_pipeline_main(6, args);
      g_cdd_alloc_fail = 0;
      if (frc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 400; fk++) {
      cdd_c_error_t frc;
      g_cdd_step_fail = fk;
      frc = cli_cst_transform_pipeline_main(6, args);
      g_cdd_step_fail = 0;
      if (frc == CDD_C_SUCCESS)
        break;
    }
  }
#endif
  remove("test_rel_out/fnmatch.h");
  remove("test_rel_out/time.c");
  remove("test_rel_out/test_rel_root/ext dir/time.c");
  remove("test_rel_out/test_rel_root/missing_d/fnmatch.h");
  remove("test_rel_out/test_rel_root/missing_d/strptime.c");
  remove("test_rel_out/time.c.d");
  remove("test_rel_out/ext dir/time.c");
  remove("test_rel_out/missing_d/fnmatch.h");
  remove("test_rel_out/missing_d/strptime.c");
  remove("test_rel_root/ext dir/time.c");
  remove("test_rel_root/missing_d/fnmatch.h");
  remove("test_rel_root/missing_d/strptime.c");
#ifdef _WIN32
  _rmdir("test_rel_out/test_rel_root/ext dir");
  _rmdir("test_rel_out/test_rel_root/missing_d");
  _rmdir("test_rel_out/test_rel_root");
  _rmdir("test_rel_out/ext dir");
  _rmdir("test_rel_out/missing_d");
  _rmdir("test_rel_out");
  _rmdir("test_rel_root/ext dir");
  _rmdir("test_rel_root/missing_d");
  _rmdir("test_rel_root");
#else
  rmdir("test_rel_out/test_rel_root/ext dir");
  rmdir("test_rel_out/test_rel_root/missing_d");
  rmdir("test_rel_out/test_rel_root");
  rmdir("test_rel_out/ext dir");
  rmdir("test_rel_out/missing_d");
  rmdir("test_rel_out");
  rmdir("test_rel_root/ext dir");
  rmdir("test_rel_root/missing_d");
  rmdir("test_rel_root");
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 1 (`3.4`) multi-hop transitive header discovery,
 * `--out-dir`/`--root-dir` shadow include precedence, mid-function `.h`
 * template context balancing (`gawk` `eval.c -> awk.h -> gawkapi.h +
 * interpret.h`), `freebsd` `microlzma_decoder.c -> lzma_decoder.h -> common.h`,
 * and `valkey` `config.h -> arch.h -> cache.h` `CACHE_LINE_SIZE` alignment.
 *
 * @return Greatest test result.
 */
TEST test_cli_cst_multihop_shadow_and_midfn_headers(void) {
  char *args[12];
  char *emitted = NULL;
  size_t sz = 0;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_mh_root/include/sub"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_mh_root/xz"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_mh_out/include"));

  /* 1. Pre-populate `test_mh_out/include/shadow_bb.h` (`char *`) shadowing raw
        `test_mh_root/include/shadow_bb.h` (`int`) so Elvis `x ?: "lit"` sees
        `char *` return type from the already-transformed `--out-dir` header! */
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mh_root/include/shadow_bb.h",
                                         "int bb_get_msg(void);\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mh_out/include/shadow_bb.h",
                                         "const char *bb_get_msg(void);\n"));

  /* 2. Multi-hop `config.h -> sub/arch_cfg.h -> cache_cfg.h`
     (`CACHE_LINE_SIZE`)
        + `lzma_decoder.h -> ../include/common_lz.h` (`LZMA_STMT_INIT`) */
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mh_root/include/config_vk.h",
                                         "#include \"sub/arch_cfg.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mh_root/include/sub/arch_cfg.h",
                                         "#include \"cache_cfg.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mh_root/include/sub/cache_cfg.h",
                                         "#define CACHE_LINE_SIZE 64\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_mh_root/include/common_lz.h",
                    "#define LZMA_STMT_INIT() ({ int __lz = 7; __lz; })\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_mh_root/xz/lzma_decoder.h",
                          "#include \"../include/common_lz.h\"\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file(
          "test_mh_root/xz/microlzma_decoder.c",
          "#include \"shadow_bb.h\"\n"
          "#include \"config_vk.h\"\n"
          "#include \"lzma_decoder.h\"\n"
          "struct __attribute__((aligned(CACHE_LINE_SIZE))) vk_entry {\n"
          "  int used;\n"
          "};\n"
          "const char *decode_msg(void) {\n"
          "  int v = LZMA_STMT_INIT();\n"
          "  return (v > 0) ? (bb_get_msg() ?: \"fallback\") : \"none\";\n"
          "}\n"));

  args[0] = cdd_test_mut_str("--target-msvc=modern");
  args[1] = cdd_test_mut_str("--passes=macros,gnu,c_lowering,msvc_port");
  args[2] = cdd_test_mut_str("--with-auto-win-msvc");
  args[3] = cdd_test_mut_str("-I");
  args[4] = cdd_test_mut_str("test_mh_root/include");
  args[5] = cdd_test_mut_str("--root-dir=test_mh_root");
  args[6] = cdd_test_mut_str("--out-dir=test_mh_out");
  args[7] = cdd_test_mut_str("test_mh_root/xz/microlzma_decoder.c");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(8, args));

  ASSERT_EQ(CDD_C_SUCCESS, read_to_file("test_mh_out/xz/microlzma_decoder.c",
                                        "rb", &emitted, &sz));
  ASSERT(emitted != NULL);
  ASSERT(strstr(emitted, "__declspec(align(64))") != NULL);
  ASSERT(strstr(emitted, "LZMA_STMT_INIT(") == NULL);
  ASSERT(strstr(emitted, "const char * __cdd_cond_") != NULL ||
         strstr(emitted, "const char *__cdd_cond_") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  /* 3. Mid-function `.h` template include (`gawk` `eval.c -> awk.h ->
     gawkapi.h`
        + mid-function `#include "interpret.h"` inside unclosed braces/parens)
   */
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_mh_root/include/gawkapi.h",
                    "typedef struct awk_val { int kind; } awk_value_t;\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mh_root/include/awk.h",
                                         "#include \"gawkapi.h\"\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_mh_root/interpret.h",
                    "static int interp_step(void) {\n"
                    "  int r = ({ awk_value_t av; av.kind = 3; av.kind; });\n"
                    "  return r;\n"
                    "}\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_mh_root/frag.def", "int g_def_frag;\n"));
  {
    static const char *const k_ev_parts[] = {
        "#include \"awk.h\"\n"
        "#include \"frag.def\"\n"
        "/* block * comment */\n"
        "// line comment\n"
        "#define EVAL_PFX_M \\\n  1\n"
        "#if 0\n"
        "  ) ] } ( ] )\n"
        "  (((((((((((((((((((((((((((((((((((((((((((((((((("
        "(((((((((((((("
        "  ))))))))))))))))))))))))))))))))))))))))))))))))))"
        "))))))))))))))\n"
        "#endif\n",
        "const char *g_es = \"a\\\"b\";\n"
        "char g_ec = '\\'';\n"
        "int run_eval(int op) {\n"
        "  int tab[2] = { 10 / 2, 20 };\n"
        "  int y = tab[0];\n"
        "  int arr[2] = { (tab[\n"
        "#include \"interpret.h\"\n"
        "  0]), y };\n"
        "  return arr[0] + op;\n"
        "}\n"};
    char ev_buf[1024];
    CDD_SNPRINTF(ev_buf, sizeof(ev_buf), "%s%s", k_ev_parts[0], k_ev_parts[1]);
    ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mh_root/eval.c", ev_buf));
  }

  args[0] = cdd_test_mut_str("--target-msvc=legacy");
  args[1] = cdd_test_mut_str("--passes=gnu,c_lowering");
  args[2] = cdd_test_mut_str("--transform-local-includes");
  args[3] = cdd_test_mut_str("-I");
  args[4] = cdd_test_mut_str("test_mh_root/include");
  args[5] = cdd_test_mut_str("--root-dir=test_mh_root");
  args[6] = cdd_test_mut_str("--out-dir=test_mh_out");
  args[7] = cdd_test_mut_str("test_mh_root/eval.c");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(8, args));

  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_mh_out/interpret.h", "rb", &emitted, &sz));
  ASSERT(emitted != NULL);
  ASSERT(strstr(emitted, "({") == NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  /* `--root-dir=.` with `-I` and `--out-dir` exercises `strcmp(norm_root, ".")`
     in `cli_prepare_shadow_include_dirs` */
  args[5] = cdd_test_mut_str("--root-dir=.");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(8, args));
  args[5] = cdd_test_mut_str("--root-dir=test_mh_root");

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    args[1] = cdd_test_mut_str("--passes=none");
    args[8] = cdd_test_mut_str("--dry-run");
    for (fk = 1; fk <= 600; fk++) {
      int rem = 0;
      cdd_c_error_t frc;
      g_cdd_alloc_fail = fk;
      frc = cli_cst_transform_pipeline_main(9, args);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 250; fk++) {
      int rem = 0;
      cdd_c_error_t frc;
      g_cdd_step_fail = fk;
      frc = cli_cst_transform_pipeline_main(9, args);
      rem = g_cdd_step_fail;
      g_cdd_step_fail = 0;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
#endif

  remove("test_mh_out/test_mh_root/include/gawkapi.h");
  remove("test_mh_out/test_mh_root/include/awk.h");
  remove("test_mh_out/test_mh_root/frag.def");
  remove("test_mh_out/test_mh_root/interpret.h");
  remove("test_mh_out/test_mh_root/eval.c");
  remove("test_mh_out/frag.def");
  remove("test_mh_root/frag.def");

  remove("test_mh_out/include/gawkapi.h");
  remove("test_mh_out/include/awk.h");
  remove("test_mh_out/include/shadow_bb.h");
  remove("test_mh_out/xz/microlzma_decoder.c");
  remove("test_mh_out/interpret.h");
  remove("test_mh_out/eval.c");
  remove("test_mh_root/include/sub/cache_cfg.h");
  remove("test_mh_root/include/sub/arch_cfg.h");
  remove("test_mh_root/include/config_vk.h");
  remove("test_mh_root/include/common_lz.h");
  remove("test_mh_root/include/shadow_bb.h");
  remove("test_mh_root/include/gawkapi.h");
  remove("test_mh_root/include/awk.h");
  remove("test_mh_root/xz/lzma_decoder.h");
  remove("test_mh_root/xz/microlzma_decoder.c");
  remove("test_mh_root/interpret.h");
  remove("test_mh_root/eval.c");
#ifdef _WIN32
  _rmdir("test_mh_out/test_mh_root/include");
  _rmdir("test_mh_out/test_mh_root");
  _rmdir("test_mh_out/include");
  _rmdir("test_mh_out/xz");
  _rmdir("test_mh_out");
  _rmdir("test_mh_root/include/sub");
  _rmdir("test_mh_root/include");
  _rmdir("test_mh_root/xz");
  _rmdir("test_mh_root");
#else
  rmdir("test_mh_out/test_mh_root/include");
  rmdir("test_mh_out/test_mh_root");
  rmdir("test_mh_out/include");
  rmdir("test_mh_out/xz");
  rmdir("test_mh_out");
  rmdir("test_mh_root/include/sub");
  rmdir("test_mh_root/include");
  rmdir("test_mh_root/xz");
  rmdir("test_mh_root");
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 2 (`4.3` & `4.4`): canonicalized `visited_hdrs`
 * deduplication & primary cycle prevention, out-of-root traversal rejection vs.
 * `--rewrite-escaped-relative-includes` staging (`freebsd` `localedef`),
 * textual-fragment staging (`.inc`/`.def`/`.tab`/`.src.h` & X-macros with C89
 * comment sanitization), and C++-only `.h` adapter pass-through (`valkey`
 * `adapters/qt.h`).
 *
 * @return Greatest test result.
 */
TEST test_cli_cst_escaped_includes_fragments_and_cxx_headers(void) {
  char *args[14];
  char *emitted = NULL;
  FILE *probe = NULL;
  size_t sz = 0;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_w2_fbsd/lib/libc/locale"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_w2_fbsd/lib/libc/include"));
  ASSERT_EQ(CDD_C_SUCCESS,
            makedirs("test_w2_fbsd/usr.bin/localedef/bootstrap"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_w2_fbsd/usr.bin/localedef/adapters"));

  /* Escaped libc headers outside `--root-dir=test_w2_fbsd/usr.bin/localedef` */
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/lib/libc/include/runetype.h",
                          "typedef int __typeof__(1) fbsd_rune_t;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/lib/libc/locale/ctypeio.h",
                          "#include \"../include/runetype.h\"\n"
                          "typedef fbsd_rune_t fbsd_ctype_t;\n"));

  /* Bootstrap header with escaped relative include + mutual cycle `cyc.h` */
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_w2_fbsd/usr.bin/localedef/bootstrap/xlocale_priv.h",
                    "#include \"../../../lib/libc/locale/ctypeio.h\"\n"
                    "#include \"../../../lib/libc/locale/no_such_esc.h\"\n"
                    "#include \"../localedef.c\"\n"
                    "#include \"./xlocale_priv.h\"\n"));

  /* Textual fragments: `lessmsg.inc`, `applets.h`, `ops.tab`, `tbl.src.h` */
  {
    static const char *const k_inc_lines[] = {
        "/* keep block */\n",
        "{ \"http://ok\\\"x\", '/' }, // line *x */ comment\n",
        "{ \"quit\", '\\'' }\n"};
    char inc_buf[256];
    CDD_SNPRINTF(inc_buf, sizeof(inc_buf), "%s%s%s", k_inc_lines[0],
                 k_inc_lines[1], k_inc_lines[2]);
    ASSERT_EQ(
        CDD_C_SUCCESS,
        write_to_file("test_w2_fbsd/usr.bin/localedef/lessmsg.inc", inc_buf));
  }
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/applets.h",
                          "IF_TEST(APPLET_NOFORK([, test, BB_DIR_USR_BIN))\n"
                          "IF_ASH(APPLET(ash, BB_DIR_BIN))\n"
                          "// trailing applet comment"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/ops.tab",
                          "OP_FIRST = 1, OP_SECOND = 2\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_w2_fbsd/usr.bin/localedef/tbl.src.h", ", 42\n"));

  /* C++-only `.h` headers + dual C/C++ `#ifdef __cplusplus` header */
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/adapters/qt.h",
                          "#ifndef __VALKEY_QT_H__\n"
                          "#define __VALKEY_QT_H__\n"
                          "#include <QSocketNotifier>\n"
                          "class ValkeyQtAdapter : public QObject {\n"
                          "  int signals;\n"
                          "  private slots:\n"
                          "    void read() {}\n"
                          "  signals:\n"
                          "    void ready();\n"
                          "};\n"
                          "#endif\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/adapters/stl_ns.h",
                          "#include <iostream>\n"
                          "#include <vector>\n"
                          "#include <string>\n"
                          "#include <memory>\n"
                          "template <typename T> struct TopBox {};\n"
                          "namespace vk { class Box {}; }\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/adapters/c_dual.h",
                          "#ifdef __cplusplus\n"
                          "#include <vector>\n"
                          "extern \"C\" {\n"
                          "#elif !defined(__cplusplus)\n"
                          "#endif\n"
                          "#ifndef __cplusplus\n"
                          "typedef __typeof__(1) dual_c_t;\n"
                          "#else\n"
                          "class CppOnlyBranch {};\n"
                          "#endif\n"
                          "#ifdef __cplusplus\n"
                          "}\n"
                          "#endif\n"));

  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_w2_fbsd/usr.bin/localedef/localedef.c",
                    "#include \"bootstrap/xlocale_priv.h\"\n"
                    "#include \"adapters/qt.h\"\n"
                    "#include \"adapters/stl_ns.h\"\n"
                    "#include \"adapters/c_dual.h\"\n"
                    "enum loc_ops {\n"
                    "#include \"ops.tab\"\n"
                    "#include \"tbl.src.h\"\n"
                    "};\n"
                    "struct lmsg { const char *s; char c; };\n"
                    "static struct lmsg g_msgs[] = {\n"
                    "#include \"lessmsg.inc\"\n"
                    "};\n"
                    "int loc_main(void) { return g_msgs[0].c + OP_FIRST; }\n"));

  /* 1. Without `--rewrite-escaped-relative-includes`: out-of-root `ctypeio.h`
        MUST be strictly rejected (not staged), while fragments & C++ `.h`
        pass through cleanly under `--target-msvc=legacy` (strict C89). */
  args[0] = cdd_test_mut_str("--target-msvc=legacy");
  args[1] = cdd_test_mut_str("--passes=gnu,c_lowering,msvc_port");
  args[2] = cdd_test_mut_str("--transform-local-includes");
  args[3] = cdd_test_mut_str("--root-dir=test_w2_fbsd/usr.bin/localedef");
  args[4] = cdd_test_mut_str("--out-dir=test_w2_out");
  args[5] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/localedef.c");
  args[6] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/applets.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));

#if defined(_MSC_VER)
  if (fopen_s(&probe, "test_w2_out/__cdd_escaped/lib/libc/locale/ctypeio.h",
              "rb") != 0)
    probe = NULL;
#else
  probe = fopen("test_w2_out/__cdd_escaped/lib/libc/locale/ctypeio.h", "rb");
#endif
  ASSERT(probe == NULL);

  /* Verify `lessmsg.inc` and `applets.h` had `//` comments sanitized to C89 */
  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_w2_out/lessmsg.inc", "rb", &emitted, &sz));
  ASSERT(strstr(emitted, "//") != NULL); /* `http://ok` inside string kept! */
  ASSERT(strstr(emitted, "http://ok") != NULL);
  ASSERT(strstr(emitted, "/* line *x * / comment */") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_w2_out/applets.h", "rb", &emitted, &sz));
  ASSERT(strstr(emitted, "APPLET_NOFORK([, test") != NULL);
  ASSERT(strstr(emitted, "/* trailing applet comment */") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  /* Verify `adapters/qt.h` staged verbatim while `c_dual.h` lowered
   * `__typeof__` */
  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_w2_out/adapters/qt.h", "rb", &emitted, &sz));
  ASSERT(strstr(emitted, "class ValkeyQtAdapter : public QObject") != NULL);
  ASSERT(strstr(emitted, "private slots:") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_w2_out/adapters/c_dual.h", "rb", &emitted, &sz));
  ASSERT(strstr(emitted, "__typeof__") == NULL);
  ASSERT(strstr(emitted, "typedef int dual_c_t;") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  /* 2. With `--rewrite-escaped-relative-includes` (and modern C11 non-C89
        fragment copy): stages `ctypeio.h` & `runetype.h` into `__cdd_escaped`
        and rewrites `#include` relative to `dest_path`. */
  args[0] = cdd_test_mut_str("--target-msvc=modern");
  args[1] = cdd_test_mut_str("--passes=gnu,c_lowering,msvc_port");
  args[2] = cdd_test_mut_str("--transform-local-includes");
  args[3] = cdd_test_mut_str("--rewrite-escaped-relative-includes");
  args[4] = cdd_test_mut_str("--root-dir=test_w2_fbsd/usr.bin/localedef");
  args[5] = cdd_test_mut_str("--out-dir=test_w2_out");
  args[6] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/localedef.c");
  args[7] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/applets.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(8, args));

  ASSERT_EQ(CDD_C_SUCCESS, read_to_file("test_w2_out/bootstrap/xlocale_priv.h",
                                        "rb", &emitted, &sz));
  ASSERT(strstr(emitted,
                "#include \"../__cdd_escaped/lib/libc/locale/ctypeio.h\"") !=
         NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_w2_out/__cdd_escaped/lib/libc/locale/ctypeio.h",
                         "rb", &emitted, &sz));
  ASSERT(strstr(emitted, "#include \"../include/runetype.h\"") != NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  ASSERT_EQ(
      CDD_C_SUCCESS,
      read_to_file("test_w2_out/__cdd_escaped/lib/libc/include/runetype.h",
                   "rb", &emitted, &sz));
  ASSERT(strstr(emitted, "__typeof__") == NULL);
  C_CDD_FREE(emitted);
  emitted = NULL;

  /* 3. Cover `--out-dir=.` (`norm_from == "."`), `-o` / missing `--root-dir`
        with `--rewrite-escaped-relative-includes`, `--root-dir=.` absolute &
        drive-colon include checks, `.inc` fragments starting with string/char/
        number literals, CRLF & unterminated comment/string fragments, `#elif`
        C++ guards, orphan `#endif`, `<stdio.h>`, and `fail_fast == 0` OOM. */
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/bad_parse.inc",
                          "void f_bp(void) { int a = 1; }\n}\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/bad_rp.inc",
                          "void f_rp(void) { int a = (1)); } // crlf\r\n"
                          "/* unterm blk"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/unclosed_b.inc",
                          "void f_ub(void) {\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/unclosed_p.inc",
                          "int f_up = (1 +\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/lit_s.inc",
                          "\"str_frag\"\n#include \"unterm_nl\n"
                          "// crlf\r\n/* unterm blk\n#include \"unterm_eof"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/lit_c.inc",
                          "'c' \"a\\\"b\"\n\"unterm_bs\\"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/lit_n.inc",
                          "123 / 2 /* closed * blk */ // eof_cmt"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/empty_cmt.inc",
                          "// comment only\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/raw_blob",
                          "int g_raw_blob;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/sub_cxx.hpp",
                          "int g_sub_cxx;\n"));
  {
    static const char *const k_cg_a = "#endif\n"
                                      "#else\n"
                                      "#include <stdio.h>\n"
                                      "#include <Q>\n"
                                      "#include <Q5>\n"
                                      "#include <Qa>\n"
                                      "#include <Q_>\n"
                                      "#include <unclosed\n"
                                      "#include \"../ops.tab\"\n"
                                      "#if !defined(__cplusplus)\n"
                                      "int g_bang_c;\n"
                                      "#elif defined(__cplusplus)\n"
                                      "class GuardedElif {};\n"
                                      "#else\n"
                                      "int g_c_elif;\n"
                                      "#endif\n";
    static const char *const k_cg_b =
        "#warning test_macro_tok\n"
        "#   include   \"\"\n"
        "#   include   <stdio.h>\n"
        "#   define    X_INC 1\n"
        "struct GWrap { int inner_s; };\n"
        "int g_cl_w2 = (int)sizeof((struct GWrap){ 0 });\n"
        "void empty_fn(int a, int b) { for (; a < b; a++) {} }\n"
        "int g_after1 = 1, g_after2 = 2;\n";
    char cg_buf[1024];
    CDD_SNPRINTF(cg_buf, sizeof(cg_buf), "%s%s", k_cg_a, k_cg_b);
    ASSERT_EQ(
        CDD_C_SUCCESS,
        write_to_file("test_w2_fbsd/usr.bin/localedef/adapters/c_guards.h",
                      cg_buf));
  }
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/adapters/only_fn.h",
                          "static void only_fn(void) {}\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/xmac_bal.def",
                          "X_ITEM(A, 1)\nX_ITEM(B, 2)\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("t_i.h", "int g_ti;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("t_s.h", "#include \"t_i.h\"\nint g_ts;\n"));

  args[0] = cdd_test_mut_str("--target-msvc=legacy");
  args[1] = cdd_test_mut_str("--passes=none");
  args[2] = cdd_test_mut_str("--root-dir=test_w2_fbsd/usr.bin/localedef");
  args[3] = cdd_test_mut_str("--out-dir=test_w2_out");
  args[4] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/bad_parse.inc");
  args[5] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/bad_rp.inc");
  args[6] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/unclosed_b.inc");
  args[7] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/unclosed_p.inc");
  args[8] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/lit_s.inc");
  args[9] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/lit_c.inc");
  args[10] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/lit_n.inc");
  args[11] =
      cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/adapters/c_guards.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(12, args));
  args[4] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/empty_cmt.inc");
  args[5] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/xmac_bal.def");
  args[6] =
      cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/adapters/only_fn.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));
  args[0] = cdd_test_mut_str("--target-msvc=modern");
  args[2] = cdd_test_mut_str("--root-dir=.");
  args[4] = cdd_test_mut_str("--dry-run");
  args[5] = cdd_test_mut_str("--transform-local-includes");
  args[6] = cdd_test_mut_str("t_s.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));
  remove("t_s.h");
  remove("t_i.h");

  /* `-o` (no `--out-dir`) and `--out-dir` without `--root-dir` with
     `--rewrite-escaped-relative-includes` */
  args[0] = cdd_test_mut_str("--passes=none");
  args[1] = cdd_test_mut_str("--rewrite-escaped-relative-includes");
  args[2] = cdd_test_mut_str("-o");
  args[3] = cdd_test_mut_str("test_w2_out/single_o.h");
  args[4] =
      cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/adapters/c_guards.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(5, args));
  remove("test_w2_out/single_o.h");

  args[2] = cdd_test_mut_str("--out-dir=test_w2_out");
  args[3] =
      cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/adapters/c_guards.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(4, args));
  remove("test_w2_out/test_w2_fbsd/usr.bin/localedef/adapters/c_guards.h");

  /* `--root-dir=.` with `/` (`-I/no_such_abs`), `C:`, and `..` escaped paths,
     deep subdir relative include computation, `--out-dir=.` (`norm_from == "."`
     and `common_len == 0`), and `../` escaped tail from nested working dir */
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_w2_fbsd/usr.bin/localedef/d1/d2"));
  ASSERT_EQ(CDD_C_SUCCESS,
            makedirs("test_w2_fbsd/usr.bin/localedef/__cdd_esc"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_w2_fbsd/usr.bin/localedef/__cdd_esc/pfx.c",
                          "#include \"../../../lib/libc/include/runetype.h\"\n"
                          "int g_pfx_esc;\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_w2_fbsd/usr.bin/localedef/d1/d2/deep.c",
                    "#include \"../../../../lib/libc/include/runetype.h\"\n"
                    "int g_deep_esc;\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_w2_fbsd/usr.bin/localedef/dot_esc.c",
                    "#include \"/no_such_abs_w2.h\"\n"
                    "#include \"C:/no_such_drv_w2.h\"\n"
                    "#include \"../../../../no_such_up_w2.h\"\n"
                    " \t# \tinclude\t\"../../lib/libc/include/runetype.h\"\n"
                    "#include\"../../lib/libc/locale/ctypeio.h\"\n"
                    "#include_next <stdio.h>\n"
                    "#include \"raw_blob\"\n"
                    "#include \"sub_cxx.hpp\"\n"
                    "#include <stdio.h>\n"
                    "#include \"\"\n"
                    "#define NOT_INC_W2 1\n"
                    "int g_dot_esc;\n"));
  args[0] = cdd_test_mut_str("--passes=none");
  args[1] = cdd_test_mut_str("--transform-local-includes");
  args[2] = cdd_test_mut_str("-I/no_such_abs_inc_w2");
  args[3] = cdd_test_mut_str("--root-dir=.");
  args[4] = cdd_test_mut_str("--out-dir=test_w2_out");
  args[5] = cdd_test_mut_str("--dry-run");
  args[6] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/dot_esc.c");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));

  args[0] = cdd_test_mut_str("--passes=none");
  args[1] = cdd_test_mut_str("--rewrite-escaped-relative-includes");
  args[2] = cdd_test_mut_str("--root-dir=test_w2_fbsd/usr.bin/localedef");
  args[3] = cdd_test_mut_str("--out-dir=.");
  args[4] = cdd_test_mut_str("--dry-run");
  args[5] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/dot_esc.c");
  args[6] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/d1/d2/deep.c");
  args[7] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/lit_s.inc");
  args[8] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/__cdd_esc/pfx.c");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(9, args));

  args[3] = cdd_test_mut_str("--out-dir=test_w2_out");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(7, args));

  args[2] = cdd_test_mut_str("--root-dir=test_w2_fbsd/usr");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(6, args));

  {
    int cd_rc;
#ifdef _WIN32
    cd_rc = _chdir("test_w2_fbsd/usr.bin");
#else
    cd_rc = chdir("test_w2_fbsd/usr.bin");
#endif
    ASSERT_EQ(0, cd_rc);
    args[0] = cdd_test_mut_str("--passes=none");
    args[1] = cdd_test_mut_str("--rewrite-escaped-relative-includes");
    args[2] = cdd_test_mut_str("--root-dir=localedef");
    args[3] = cdd_test_mut_str("--out-dir=../../test_w2_out");
    args[4] = cdd_test_mut_str("--dry-run");
    args[5] = cdd_test_mut_str("localedef/dot_esc.c");
    ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(6, args));
#ifdef _WIN32
    cd_rc = _chdir("../..");
#else
    cd_rc = chdir("../..");
#endif
    ASSERT_EQ(0, cd_rc);
  }

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    char *std_args[4];
    std_args[0] = cdd_test_mut_str("--dry-run");
    std_args[1] = cdd_test_mut_str("--fix");
    std_args[2] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/dot_esc.c");
    std_args[3] = NULL;
    for (fk = 1; fk <= 40; fk++) {
      g_cdd_alloc_fail = fk;
      g_cdd_last_alloc_err = cli_standardize_gnu_main(3, std_args);
      g_cdd_alloc_fail = 0;
    }

    args[0] = cdd_test_mut_str("--target-msvc=legacy");
    args[1] = cdd_test_mut_str("--passes=none");
    args[2] = cdd_test_mut_str("--transform-local-includes");
    args[3] = cdd_test_mut_str("--rewrite-escaped-relative-includes");
    args[4] = cdd_test_mut_str("--root-dir=test_w2_fbsd/usr.bin/localedef");
    args[5] = cdd_test_mut_str("--out-dir=test_w2_out");
    args[6] = cdd_test_mut_str("--dry-run");
    args[7] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/adapters/qt.h");
    args[8] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/localedef.c");
    args[9] = cdd_test_mut_str("test_w2_fbsd/usr.bin/localedef/dot_esc.c");
    for (fk = 1; fk <= 800; fk++) {
      int rem = 0;
      cdd_c_error_t frc;
      g_cdd_alloc_fail = fk;
      frc = cli_cst_transform_pipeline_main(10, args);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 400; fk++) {
      int rem = 0;
      cdd_c_error_t frc;
      g_cdd_step_fail = fk;
      frc = cli_cst_transform_pipeline_main(10, args);
      rem = g_cdd_step_fail;
      g_cdd_step_fail = 0;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
#endif

  remove("test_w2_out/empty_cmt.inc");
  remove("test_w2_out/xmac_bal.def");
  remove("test_w2_out/adapters/only_fn.h");
  remove("test_w2_fbsd/usr.bin/localedef/__cdd_esc/pfx.c");
  remove("test_w2_fbsd/usr.bin/localedef/d1/d2/deep.c");
  remove("test_w2_fbsd/usr.bin/localedef/empty_cmt.inc");
  remove("test_w2_fbsd/usr.bin/localedef/xmac_bal.def");
  remove("test_w2_fbsd/usr.bin/localedef/raw_blob");
  remove("test_w2_fbsd/usr.bin/localedef/sub_cxx.hpp");
  remove("test_w2_fbsd/usr.bin/localedef/adapters/only_fn.h");

  remove("test_w2_out/dot_esc.c");
  remove("test_w2_out/bad_parse.inc");
  remove("test_w2_out/bad_rp.inc");
  remove("test_w2_out/unclosed_b.inc");
  remove("test_w2_out/unclosed_p.inc");
  remove("test_w2_out/lit_s.inc");
  remove("test_w2_out/lit_c.inc");
  remove("test_w2_out/lit_n.inc");
  remove("test_w2_out/adapters/c_guards.h");
  remove("test_w2_fbsd/usr.bin/localedef/dot_esc.c");
  remove("test_w2_fbsd/usr.bin/localedef/bad_rp.inc");
  remove("test_w2_fbsd/usr.bin/localedef/unclosed_b.inc");
  remove("test_w2_fbsd/usr.bin/localedef/unclosed_p.inc");
  remove("test_w2_fbsd/usr.bin/localedef/lit_s.inc");
  remove("test_w2_fbsd/usr.bin/localedef/lit_c.inc");
  remove("test_w2_fbsd/usr.bin/localedef/lit_n.inc");
  remove("test_w2_fbsd/usr.bin/localedef/adapters/c_guards.h");
  remove("test_w2_out/localedef.c");
  remove("test_w2_out/lessmsg.inc");
  remove("test_w2_out/applets.h");
  remove("test_w2_out/ops.tab");
  remove("test_w2_out/tbl.src.h");
  remove("test_w2_out/bootstrap/xlocale_priv.h");
  remove("test_w2_out/adapters/qt.h");
  remove("test_w2_out/adapters/stl_ns.h");
  remove("test_w2_out/adapters/c_dual.h");
  remove("test_w2_out/__cdd_escaped/lib/libc/locale/ctypeio.h");
  remove("test_w2_out/__cdd_escaped/lib/libc/include/runetype.h");
  remove("test_w2_fbsd/usr.bin/localedef/bad_parse.inc");
  remove("test_w2_fbsd/usr.bin/localedef/localedef.c");
  remove("test_w2_fbsd/usr.bin/localedef/lessmsg.inc");
  remove("test_w2_fbsd/usr.bin/localedef/applets.h");
  remove("test_w2_fbsd/usr.bin/localedef/ops.tab");
  remove("test_w2_fbsd/usr.bin/localedef/tbl.src.h");
  remove("test_w2_fbsd/usr.bin/localedef/bootstrap/xlocale_priv.h");
  remove("test_w2_fbsd/usr.bin/localedef/adapters/qt.h");
  remove("test_w2_fbsd/usr.bin/localedef/adapters/stl_ns.h");
  remove("test_w2_fbsd/usr.bin/localedef/adapters/c_dual.h");
  remove("test_w2_fbsd/lib/libc/locale/ctypeio.h");
  remove("test_w2_fbsd/lib/libc/include/runetype.h");
#ifdef _WIN32
  _rmdir("test_w2_fbsd/usr.bin/localedef/__cdd_esc");
  _rmdir("test_w2_fbsd/usr.bin/localedef/d1/d2");
  _rmdir("test_w2_fbsd/usr.bin/localedef/d1");
  _rmdir("test_w2_out/test_w2_fbsd/usr.bin/localedef/adapters");
  _rmdir("test_w2_out/test_w2_fbsd/usr.bin/localedef");
  _rmdir("test_w2_out/test_w2_fbsd/usr.bin");
  _rmdir("test_w2_out/test_w2_fbsd");
  _rmdir("test_w2_out/__cdd_escaped/lib/libc/locale");
  _rmdir("test_w2_out/__cdd_escaped/lib/libc/include");
  _rmdir("test_w2_out/__cdd_escaped/lib/libc");
  _rmdir("test_w2_out/__cdd_escaped/lib");
  _rmdir("test_w2_out/__cdd_escaped");
  _rmdir("test_w2_out/bootstrap");
  _rmdir("test_w2_out/adapters");
  _rmdir("test_w2_out");
  _rmdir("test_w2_fbsd/usr.bin/localedef/bootstrap");
  _rmdir("test_w2_fbsd/usr.bin/localedef/adapters");
  _rmdir("test_w2_fbsd/usr.bin/localedef");
  _rmdir("test_w2_fbsd/usr.bin");
  _rmdir("test_w2_fbsd/lib/libc/locale");
  _rmdir("test_w2_fbsd/lib/libc/include");
  _rmdir("test_w2_fbsd/lib/libc");
  _rmdir("test_w2_fbsd/lib");
  _rmdir("test_w2_fbsd");
#else
  rmdir("test_w2_fbsd/usr.bin/localedef/__cdd_esc");
  rmdir("test_w2_fbsd/usr.bin/localedef/d1/d2");
  rmdir("test_w2_fbsd/usr.bin/localedef/d1");
  rmdir("test_w2_out/test_w2_fbsd/usr.bin/localedef/adapters");
  rmdir("test_w2_out/test_w2_fbsd/usr.bin/localedef");
  rmdir("test_w2_out/test_w2_fbsd/usr.bin");
  rmdir("test_w2_out/test_w2_fbsd");
  rmdir("test_w2_out/__cdd_escaped/lib/libc/locale");
  rmdir("test_w2_out/__cdd_escaped/lib/libc/include");
  rmdir("test_w2_out/__cdd_escaped/lib/libc");
  rmdir("test_w2_out/__cdd_escaped/lib");
  rmdir("test_w2_out/__cdd_escaped");
  rmdir("test_w2_out/bootstrap");
  rmdir("test_w2_out/adapters");
  rmdir("test_w2_out");
  rmdir("test_w2_fbsd/usr.bin/localedef/bootstrap");
  rmdir("test_w2_fbsd/usr.bin/localedef/adapters");
  rmdir("test_w2_fbsd/usr.bin/localedef");
  rmdir("test_w2_fbsd/usr.bin");
  rmdir("test_w2_fbsd/lib/libc/locale");
  rmdir("test_w2_fbsd/lib/libc/include");
  rmdir("test_w2_fbsd/lib/libc");
  rmdir("test_w2_fbsd/lib");
  rmdir("test_w2_fbsd");
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 5 Section 7.7 CLI flags (`--dll-export-macro`,
 * `--dll-exports-guard`, `--dll-static-guard`, `--dll-data-symbol`,
 * `--dll-data-symbols`) and OOM/error handling in `cli_cst.c`.
 * @return greatest_test_res
 */
TEST test_cli_cst_ws5_7_7_dll_extern_data_cli(void) {
  char *args[14];
  char *out_txt = NULL;
  size_t out_sz = 0;

  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_dll_77_in.h",
                          "#ifndef TEST_DPV_77_H\n#define TEST_DPV_77_H\n"
                          "extern int dpv_interrupt, dpv_abort, dpv_keep;\n"
                          "extern int xo_emit(const char *fmt, ...);\n"
                          "extern const char *dpv_title;\n"
                          "#endif\n"));

  args[0] = cdd_test_mut_str("--passes=msvc_port");
  args[1] = cdd_test_mut_str("--dll-export-macro=_FBSD_DPV_DATA");
  args[2] = cdd_test_mut_str("--dll-exports-guard");
  args[3] = cdd_test_mut_str("DPV_EXPORTS");
  args[4] = cdd_test_mut_str("--dll-static-guard=DPV_STATIC");
  args[5] = cdd_test_mut_str("--dll-data-symbols=dpv_interrupt,dpv_abort");
  args[6] = cdd_test_mut_str("--dll-data-symbol");
  args[7] = cdd_test_mut_str("dpv_title");
  args[8] = cdd_test_mut_str("test_dll_77_in.h");
  args[9] = cdd_test_mut_str("-o");
  args[10] = cdd_test_mut_str("test_dll_77_out.h");
  ASSERT_EQ(CDD_C_SUCCESS, cli_cst_transform_pipeline_main(11, args));

  ASSERT_EQ(CDD_C_SUCCESS,
            read_to_file("test_dll_77_out.h", "rb", &out_txt, &out_sz));
  ASSERT(out_txt != NULL);
  ASSERT(strstr(out_txt, "#ifndef _FBSD_DPV_DATA\n") != NULL);
  ASSERT(strstr(out_txt, "!defined(DPV_STATIC)") != NULL);
  ASSERT(strstr(out_txt, "#ifdef DPV_EXPORTS\n") != NULL);
  ASSERT(strstr(out_txt, "_FBSD_DPV_DATA int dpv_interrupt;") != NULL);
  ASSERT(strstr(out_txt, "_FBSD_DPV_DATA int dpv_abort;") != NULL);
  ASSERT(strstr(out_txt, "extern int dpv_keep;") != NULL);
  ASSERT(strstr(out_txt, "extern int xo_emit(const char *fmt, ...);") != NULL);
  ASSERT(strstr(out_txt, "_FBSD_DPV_DATA const char *dpv_title;") != NULL);
  C_CDD_FREE(out_txt);
  out_txt = NULL;

  /* Invalid empty symbol entries */
  {
    char *bad_a[4];
    bad_a[0] = cdd_test_mut_str("--dll-data-symbols");
    bad_a[1] = cdd_test_mut_str("a,,b");
    bad_a[2] = cdd_test_mut_str("test_dll_77_in.h");
    bad_a[3] = cdd_test_mut_str("--stdout");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(4, bad_a));

    bad_a[1] = cdd_test_mut_str("a,");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(4, bad_a));

    bad_a[0] = cdd_test_mut_str("--dll-data-symbol");
    bad_a[1] = cdd_test_mut_str("");
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cli_cst_transform_pipeline_main(4, bad_a));
  }

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 40; fk++) {
      cdd_c_error_t orc;
      int rem;
      g_cdd_alloc_fail = fk;
      orc = cli_cst_transform_pipeline_main(11, args);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      if (orc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
#endif

  remove("test_dll_77_out.h");
  remove("test_dll_77_in.h");
  PASS();
}

/**
 * @brief CLI CST router test suite.
 */
SUITE(cli_cst_suite) {
  RUN_TEST(test_cli_cst_extern_c_audit);
  RUN_TEST(test_cli_cst_extern_c_fix);
  RUN_TEST(test_cli_cst_extern_c_dry_run);
  RUN_TEST(test_cli_cst_errors);
  RUN_TEST(test_cli_standardize_gnu);
  RUN_TEST(test_cli_cst_process_errors);
  RUN_TEST(test_cli_cst_pipeline_api);
  RUN_TEST(test_cli_cst_out_of_tree_and_dispatch);
  RUN_TEST(test_cli_cst_zero_patch_porting_pipeline);
  RUN_TEST(test_cli_cst_zero_patch_micro_faults);
  RUN_TEST(test_cli_cst_transform_local_c_template_includes);
  RUN_TEST(test_cli_cst_cxx_pipeline_and_extensions);
  RUN_TEST(test_cli_cst_iso_c11_depfile_and_parent_rel_includes);
  RUN_TEST(test_cli_cst_multihop_shadow_and_midfn_headers);
  RUN_TEST(test_cli_cst_escaped_includes_fragments_and_cxx_headers);
  RUN_TEST(test_cli_cst_ws5_7_7_dll_extern_data_cli);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CLI_CST_H */
