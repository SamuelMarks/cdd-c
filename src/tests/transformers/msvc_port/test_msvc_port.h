/**
 * @file test_msvc_port.h
 * @brief Unit tests for MSVC port transformer.
 */

#ifndef TEST_CDD_TRANSFORM_MSVC_PORT_H
#define TEST_CDD_TRANSFORM_MSVC_PORT_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* clang-format off */
#include "c_cdd_export.h"
#include <greatest.h>
#include <string.h>
#include <stdlib.h>
#include "cdd_cst_transform.h"
#include "classes/parse/cdd_cst_parser.h"
#include "classes/emit/cdd_cst_emit.h"
#include "c_str_span.h"
/* clang-format on */

/** @brief Fault-injection flag forcing CST query allocation errors. */
extern C_CDD_EXPORT int g_cdd_query_err_fail;
/** @brief Fault-injection counter failing CST node allocations. */
extern C_CDD_EXPORT int g_cdd_cst_alloc_node_fail;
/** @brief Fault-injection counter failing CST array reallocations. */
extern C_CDD_EXPORT int g_cdd_cst_realloc_fail;
/** @brief Fault-injection counter failing CST token allocations. */
extern C_CDD_EXPORT int g_cdd_cst_alloc_token_fail;

/**
 * @brief Test MSVC transformation of POSIX features.
 *
 * @return The result of the test.
 */
TEST test_cdd_transform_msvc(void) {
  cdd_cst_tree_t *tree = NULL;
  const char code[] = {
      35,  105, 110, 99,  108, 117, 100, 101, 32,  60,  117, 110, 105, 115, 116,
      100, 46,  104, 62,  10,  35,  105, 110, 99,  108, 117, 100, 101, 32,  60,
      115, 121, 115, 47,  116, 105, 109, 101, 46,  104, 62,  10,  105, 110, 116,
      32,  109, 97,  105, 110, 40,  41,  32,  123, 10,  32,  32,  115, 116, 114,
      99,  97,  115, 101, 99,  109, 112, 32,  47,  42,  32,  99,  111, 109, 109,
      101, 110, 116, 32,  42,  47,  32,  40,  34,  97,  34,  44,  32,  34,  98,
      34,  41,  59,  10,  32,  32,  115, 116, 114, 110, 99,  97,  115, 101, 99,
      109, 112, 40,  34,  97,  34,  44,  32,  34,  98,  34,  44,  32,  49,  41,
      59,  10,  32,  32,  115, 116, 114, 100, 117, 112, 40,  34,  97,  34,  41,
      59,  10,  32,  32,  115, 115, 105, 122, 101, 95,  116, 32,  115, 32,  61,
      32,  48,  59,  10,  32,  32,  95,  95,  98,  117, 105, 108, 116, 105, 110,
      95,  101, 120, 112, 101, 99,  116, 40,  49,  44,  32,  49,  41,  59,  10,
      32,  32,  111, 102, 102, 95,  116, 32,  111, 102, 102, 59,  32,  112, 105,
      100, 95,  116, 32,  112, 105, 100, 59,  32,  109, 111, 100, 101, 95,  116,
      32,  109, 59,  10,  32,  32,  111, 112, 101, 110, 40,  49,  41,  59,  32,
      99,  108, 111, 115, 101, 40,  50,  41,  59,  32,  114, 101, 97,  100, 40,
      51,  41,  59,  32,  119, 114, 105, 116, 101, 40,  52,  41,  59,  10,  32,
      32,  102, 105, 108, 101, 110, 111, 40,  53,  41,  59,  32,  117, 110, 108,
      105, 110, 107, 40,  54,  41,  59,  32,  109, 107, 100, 105, 114, 40,  55,
      41,  59,  32,  114, 109, 100, 105, 114, 40,  56,  41,  59,  32,  103, 101,
      116, 99,  119, 100, 40,  57,  41,  59,  10,  32,  32,  115, 110, 112, 114,
      105, 110, 116, 102, 40,  48,  41,  59,  32,  115, 116, 114, 116, 111, 107,
      95,  114, 40,  49,  41,  59,  32,  105, 115, 110, 97,  110, 40,  50,  41,
      59,  10,  32,  32,  114, 101, 116, 117, 114, 110, 32,  48,  59,  10,  125,
      10,  0};
  char *out = NULL;
  int rc = 0;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));

  rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
  ASSERT_EQ(0, rc);

  rc = cdd_transform_msvc(tree, &config);
  ASSERT_EQ(0, rc);

  {
    int i;
    for (i = 0; i < 50; i++) {
      if (1) {
        cdd_cst_tree_t *tree_copy = NULL;
        rc = cdd_cst_parse(az_span_create_from_str(code), &tree_copy);
        if (rc == 0 && tree_copy) {
#ifdef CDD_BUILD_TESTS
          /* extern C_CDD_EXPORT int g_cdd_cst_realloc_fail; (moved to global)
           */
          g_cdd_cst_realloc_fail = i;
#endif
          rc = cdd_transform_msvc(tree_copy, &config);
#ifdef CDD_BUILD_TESTS
          g_cdd_cst_realloc_fail = 0;
#endif
          g_cdd_last_alloc_err = cdd_cst_tree_free(tree_copy);
        }
      }
    }
  }

  /* Test nulls */
  {
    cdd_cst_tree_t empty_tree = {0};
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_msvc(NULL, &config));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_transform_msvc(&empty_tree, &config));
  }

  /* Test malformed nodes / builder errors. We will manually construct a
   * malformed tree but it's easier to just pass a tree with a missing file.
   * Wait, msvc_port replaces strdup etc. */
  {
    cdd_cst_tree_t *tree2 = NULL;
    cdd_cst_node_t *node;
    node = NULL;
    g_cdd_last_alloc_err = cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &node);
    tree2 = (cdd_cst_tree_t *)calloc(1, sizeof(cdd_cst_tree_t));
    tree2->root = node;
    ASSERT_EQ(
        0, cdd_transform_msvc(tree2, &config)); /* Should not crash on empty */
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree2);
  }

  rc = cdd_cst_emit(tree, &out);
  ASSERT_EQ(0, rc);

  printf("OUT WAS:\n[%s]\n", out);

  ASSERT(strstr(out, "#ifndef _MSC_VER") != NULL);
  ASSERT(strstr(out, "_stricmp /* comment */ ") != NULL);
  ASSERT(strstr(out, "_strnicmp") != NULL);
  ASSERT(strstr(out, "_strdup") != NULL);
  ASSERT(strstr(out, "SSIZE_T") != NULL);
  ASSERT(strstr(out, "cdd_builtin_expect") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

#ifdef CDD_BUILD_TESTS
/* extern C_CDD_EXPORT int g_msvc_port_bld_fail; (moved to global) */
#endif

/**
 * @brief Unit test test_cdd_transform_msvc_context.
 * @return Greatest test result.
 */
TEST test_cdd_transform_msvc_context(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "struct A { int strdup; };\n"
                     "int strdup = 1;\n"
                     "char * strcasecmp = NULL;\n"
                     "#define MACRO(strdup) strdup\n"
                     "void foo() { struct A a; a.strdup = 1; }\n";
  char *out = NULL;
  int rc = 0;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));

  rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
  ASSERT_EQ(0, rc);

  rc = cdd_transform_msvc(tree, &config);
  ASSERT_EQ(0, rc);

  rc = cdd_cst_emit(tree, &out);
  ASSERT_EQ(0, rc);

  ASSERT(strstr(out, "int strdup;") != NULL);
  ASSERT(strstr(out, "int strdup = 1;") != NULL);
  ASSERT(strstr(out, "char * strcasecmp = NULL;") != NULL);
  ASSERT(strstr(out, "MACRO(strdup)") != NULL);
  ASSERT(strstr(out, "a.strdup") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Unit test test_cdd_transform_msvc_builder_fails.
 * @return Greatest test result.
 */
TEST test_cdd_transform_msvc_builder_fails(void) {
  cdd_cst_tree_t *tree = NULL;
  int rc = 0;
  const char *code = cdd_test_mut_str("#if defined(_WIN32)\n#include "
                                      "<io.h>\n#else\n#include "
                                      "<unistd.h>\n#endif\nvoid f() { "
                                      "__builtin_expect(1, 1); }\n");
  cdd_transform_config_t config;
  printf("HELLO FROM test_cdd_transform_msvc_builder_fails!!\nCODE STRING IS: "
         "%s\n",
         code);
  memset(&config, 0, sizeof(config));

  g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(code), &tree);

  g_cdd_last_alloc_err = cdd_transform_msvc(tree, &config);

  /* We need a fresh tree since tokens get replaced */
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  {
    const char *simple_code = cdd_test_mut_str("#include <unistd.h>\n");
    g_cdd_last_alloc_err =
        cdd_cst_parse(az_span_create_from_str(simple_code), &tree);
    g_cdd_query_err_fail = 1;
    rc = cdd_transform_msvc(tree, &config);
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    g_cdd_query_err_fail = 0;

    g_cdd_cst_alloc_node_fail = 1;
    rc = cdd_transform_msvc(tree, &config);
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    g_cdd_cst_alloc_node_fail = 0;

    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* Test wrap_node builder error */
  {
    const char *simple_code = cdd_test_mut_str("#include <unistd.h>\n");
    g_cdd_last_alloc_err =
        cdd_cst_parse(az_span_create_from_str(simple_code), &tree);
    g_cdd_cst_alloc_token_fail = 1;
    rc = cdd_transform_msvc(tree, &config);
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
    g_cdd_cst_alloc_token_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  {
    int r_idx;
    for (r_idx = 1; r_idx <= 20; r_idx++) {
      g_cdd_last_alloc_err =
          cdd_cst_parse(az_span_create_from_str(code), &tree);
      tree->root->capacity = tree->root->num_children;
      g_cdd_cst_realloc_fail = r_idx;
      g_cdd_last_alloc_err = cdd_transform_msvc(tree, &config);
      g_cdd_cst_realloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
  }

  /* Test all possible allocation failures to cover wrap_node and deps_node NULL
   * branches */
  {
    /*  (moved to global) */
    int fail_idx;
    for (fail_idx = 1; fail_idx < 150; fail_idx++) {
      g_cdd_last_alloc_err =
          cdd_cst_parse(az_span_create_from_str(code), &tree);
      printf("SETTING fail_idx=%d\n", fail_idx);
      g_cdd_alloc_fail = fail_idx;
      g_cdd_last_alloc_err = cdd_transform_msvc(tree, &config);
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
  }

  /* Check false branches for memcmp and should_skip logic */
  {
    const char misc[] = {
        35,  105, 110, 99,  108, 117, 100, 101, 32,  60,  115, 116, 100, 105,
        111, 46,  104, 62,  10,  35,  100, 101, 102, 105, 110, 101, 32,  115,
        116, 114, 100, 117, 112, 10,  118, 111, 105, 100, 32,  102, 40,  41,
        32,  123, 10,  32,  32,  115, 116, 114, 117, 99,  116, 32,  65,  32,
        42,  112, 59,  32,  112, 45,  62,  115, 116, 114, 100, 117, 112, 32,
        61,  32,  49,  59,  10,  32,  32,  97,  98,  99,  100, 101, 102, 103,
        104, 105, 106, 40,  41,  59,  32,  47,  42,  32,  49,  48,  32,  99,
        104, 97,  114, 115, 44,  32,  110, 111, 116, 32,  115, 116, 114, 99,
        97,  115, 101, 99,  109, 112, 32,  42,  47,  10,  32,  32,  97,  98,
        99,  100, 101, 102, 103, 104, 105, 106, 107, 40,  41,  59,  32,  47,
        42,  32,  49,  49,  32,  99,  104, 97,  114, 115, 44,  32,  110, 111,
        116, 32,  115, 116, 114, 110, 99,  97,  115, 101, 99,  109, 112, 32,
        42,  47,  10,  32,  32,  97,  98,  99,  100, 101, 102, 40,  41,  59,
        32,  47,  42,  32,  54,  32,  99,  104, 97,  114, 115, 44,  32,  110,
        111, 116, 32,  115, 116, 114, 100, 117, 112, 47,  102, 105, 108, 101,
        110, 111, 47,  117, 110, 108, 105, 110, 107, 47,  103, 101, 116, 99,
        119, 100, 32,  42,  47,  10,  32,  32,  97,  98,  99,  100, 101, 102,
        103, 40,  41,  59,  32,  47,  42,  32,  55,  32,  99,  104, 97,  114,
        115, 44,  32,  110, 111, 116, 32,  115, 115, 105, 122, 101, 95,  116,
        32,  42,  47,  10,  32,  32,  97,  98,  99,  100, 101, 102, 103, 104,
        105, 106, 107, 108, 109, 110, 111, 112, 40,  41,  59,  32,  47,  42,
        32,  49,  54,  32,  99,  104, 97,  114, 115, 44,  32,  110, 111, 116,
        32,  95,  95,  98,  117, 105, 108, 116, 105, 110, 95,  101, 120, 112,
        101, 99,  116, 32,  42,  47,  10,  32,  32,  97,  98,  99,  100, 101,
        40,  41,  59,  32,  47,  42,  32,  53,  32,  99,  104, 97,  114, 115,
        44,  32,  110, 111, 116, 32,  111, 102, 102, 95,  116, 47,  112, 105,
        100, 95,  116, 47,  99,  108, 111, 115, 101, 47,  109, 107, 100, 105,
        114, 47,  114, 109, 100, 105, 114, 47,  105, 115, 110, 97,  110, 32,
        42,  47,  10,  32,  32,  97,  98,  99,  100, 40,  41,  59,  32,  47,
        42,  32,  52,  32,  99,  104, 97,  114, 115, 44,  32,  110, 111, 116,
        32,  111, 112, 101, 110, 47,  114, 101, 97,  100, 47,  119, 114, 105,
        116, 101, 32,  42,  47,  10,  32,  32,  97,  98,  99,  100, 101, 102,
        103, 104, 40,  41,  59,  32,  47,  42,  32,  56,  32,  99,  104, 97,
        114, 115, 44,  32,  110, 111, 116, 32,  115, 110, 112, 114, 105, 110,
        116, 102, 47,  115, 116, 114, 116, 111, 107, 95,  114, 32,  42,  47,
        10,  32,  32,  115, 115, 105, 122, 101, 95,  116, 40,  49,  41,  59,
        10,  32,  32,  114, 101, 116, 117, 114, 110, 32,  42,  109, 107, 100,
        105, 114, 59,  10,  125, 10,  115, 116, 114, 117, 99,  116, 32,  111,
        112, 101, 110, 59,  10,  117, 110, 105, 111, 110, 32,  99,  108, 111,
        115, 101, 59,  10,  101, 110, 117, 109, 32,  114, 101, 97,  100, 59,
        10,  105, 110, 116, 32,  42,  119, 114, 105, 116, 101, 59,  10,  115,
        116, 114, 117, 99,  116, 32,  88,  32,  42,  109, 107, 100, 105, 114,
        59,  10,  117, 110, 105, 111, 110, 32,  89,  32,  42,  114, 109, 100,
        105, 114, 59,  10,  101, 110, 117, 109, 32,  90,  32,  42,  103, 101,
        116, 99,  119, 100, 59,  10,  0};
    g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(misc), &tree);
    rc = cdd_transform_msvc(tree, &config);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* Check NULL prev_prev_token */
  {
    const char *misc2 = cdd_test_mut_str("* strdup;");
    g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(misc2), &tree);
    rc = cdd_transform_msvc(tree, &config);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }
  {
    const char *fails[] = {"void f() { strcasecmp(\"a\"); }",
                           "void f() { strncasecmp(\"a\", \"b\", 1); }",
                           "void f() { strdup(\"a\"); }",
                           "void f() { ssize_t s; }",
                           "void f() { __builtin_expect(1, 1); }",
                           "void f() { off_t o; }",
                           "void f() { pid_t p; }",
                           "void f() { mode_t m; }",
                           "void f() { open(1); }",
                           "void f() { close(2); }",
                           "void f() { read(3); }",
                           "void f() { write(4); }",
                           "void f() { fileno(5); }",
                           "void f() { unlink(6); }",
                           "void f() { mkdir(7); }",
                           "void f() { rmdir(8); }",
                           "void f() { getcwd(9); }",
                           "void f() { snprintf(10); }",
                           "void f() { strtok_r(11); }",
                           "void f() { isnan(12); }"};
    size_t i;
    for (i = 0; i < sizeof(fails) / sizeof(fails[0]); i++) {
      /* extern C_CDD_EXPORT int g_cdd_cst_alloc_token_fail; (moved to global)
       */
      int parse_rc = cdd_cst_parse(az_span_create_from_str(fails[i]), &tree);
      ASSERT_EQ(0, parse_rc);
      ASSERT(tree != NULL);
      g_cdd_cst_alloc_token_fail = 1;
      rc = cdd_transform_msvc(tree, &config);
      ASSERT_EQ(CDD_C_ERROR_MEMORY, rc);
      g_cdd_cst_alloc_token_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
  }
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Tests `--with-auto-win-msvc`, `mkdir`/`setmode` call-arity
 * disambiguation, `--rename-main`, empty-TU guard injection, and OOM paths.
 * @return Greatest test result.
 */
TEST test_cdd_transform_msvc_auto_win_and_arity(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* 1. Default mode: 2-arg mkdir -> _mkdir(p), 1-arg setmode -> bsd_setmode,
        2-arg setmode -> _setmode, 0/3-arg & nested-paren & non-call edges */
  memset(&cfg, 0, sizeof(cfg));
  {
    const char *src = "int use_posix(int fd, const char *p) {\n"
                      "  mkdir(p, 0755);\n"
                      "  setmode(p);\n"
                      "  setmode((p));\n"
                      "  setmode(fd, 1);\n"
                      "  setmode();\n"
                      "  setmode(fd, 1, 2);\n"
                      "  setmode;\n"
                      "  return 0;\n"
                      "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "_mkdir(p)") != NULL);
    ASSERT(strstr(out, "bsd_setmode(p)") != NULL);
    ASSERT(strstr(out, "bsd_setmode((p))") != NULL);
    ASSERT(strstr(out, "_setmode(fd, 1)") != NULL);
    free(out);
    out = NULL;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* 2. --with-auto-win-msvc + --rename-main + non-empty TU */
  memset(&cfg, 0, sizeof(cfg));
  cfg.with_auto_win_msvc = 1;
  cfg.rename_main = "awm_tool_main";
  {
    const char *src = "#include <unistd.h>\n"
                      "typedef int (*main)(void);\n"
                      "int helper(int (main)) { return main; }\n"
                      "int main(int argc, char **argv) {\n"
                      "  ssize_t n = read(0, argv, 1);\n"
                      "  off_t o = 0; pid_t p = 0; mode_t m = 0;\n"
                      "  open(\"a\", 0); close(0); write(1, \"x\", 1);\n"
                      "  mkdir(\"d\", 0755);\n"
                      "  setmode(\"0755\");\n"
                      "  setmode(0, 1);\n"
                      "  return (int)(n + o + p + m);\n"
                      "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#ifndef _MSC_VER") == NULL);
    ASSERT(strstr(out, "int awm_tool_main(int argc") != NULL);
    ASSERT(strstr(out, "typedef int (*main)(void);") != NULL);
    ASSERT(strstr(out, "bsd_setmode(\"0755\")") != NULL);
    ASSERT(strstr(out, "setmode(0, 1)") != NULL);
    ASSERT(strstr(out, "__awm_nonempty_tu") == NULL);
    free(out);
    out = NULL;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* Empty rename_main string "" + NULL config */
  cfg.rename_main = "";
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("int x = 1;\n"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, NULL));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  /* 3. Empty TU guard injection (preproc-only TU, trivia-only TU, block TU) */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_cst_parse(az_span_create_from_str("#include <stdio.h>\n"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "typedef int __awm_nonempty_tu;") != NULL);
  free(out);
  out = NULL;
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_cst_parse(az_span_create_from_str("/* only trivia */\n"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("{ int b; }\n"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  tree = NULL;

  {
    cdd_cst_node_t *empty_u = NULL;
    cdd_cst_node_t *nested_u = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(""), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &empty_u));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_insert_child_node_at(tree->root, 0, empty_u));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &nested_u));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_insert_child_node_at(empty_u, 0, nested_u));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* Extra rename_main token shapes: (main)(); {}(); int (x); void test(); ) */
  cfg.rename_main = "entry_fn";
  {
    const char *rm_shapes = "(main)();\n"
                            "{}();\n"
                            "int (x);\n"
                            "void test(void) { setmode(\"0755\"); }\n"
                            ");\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(rm_shapes), &tree));
    g_cdd_alloc_fail = 1;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, cdd_transform_msvc(tree, &cfg));
    g_cdd_alloc_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* Unclosed paren / child-node / zero-length token edges in arity helper */
  memset(&cfg, 0, sizeof(cfg));
  {
    cdd_cst_node_t *sub = NULL;
    cdd_token_t *zt = NULL;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("int x = setmode(a"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;

    /* Inject a child node & zero-length token inside mkdir(a, b) */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("int x = mkdir(a, b);"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &sub));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_OTHER, "", &zt));
    /* Insert empty token before 'a' and child node after ',' in root child 0 */
    {
      cdd_cst_node_t *decl = tree->root->children[0].val.node;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_insert_child_node_at(
                                   decl, decl->num_children - 2, sub));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_replace_token_child(decl, 5, zt));
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;

    /* Also test setmode followed by a child node instead of token */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("int x = setmode;"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &sub));
    {
      cdd_cst_node_t *decl = tree->root->children[0].val.node;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_insert_child_node_at(decl, 4, sub));
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;

    /* Also test setmode at the very end of node->children (lparen_idx ==
     * num_children) */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("setmode"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;
  }

  /* 4. OOM paths on mkdir(p, m), setmode(1), setmode(2), rename-main, empty TU
   */
  {
    const char *oom_cases[] = {
        "void f() { mkdir(\"d\", 0755); }", "void f() { setmode(\"0755\"); }",
        "void f() { setmode(0, 1); }", "int main(void) { return 0; }", ""};
    size_t ci;
    for (ci = 0; ci < sizeof(oom_cases) / sizeof(oom_cases[0]); ci++) {
      int fi;
      memset(&cfg, 0, sizeof(cfg));
      if (ci == 3)
        cfg.rename_main = "renamed_main";
      if (ci == 4)
        cfg.with_auto_win_msvc = 1;
      for (fi = 1; fi <= 10; fi++) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &tree));
        tree->root->capacity = tree->root->num_children;
        g_cdd_alloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_msvc(tree, &cfg);
        g_cdd_alloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;

        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &tree));
        tree->root->capacity = tree->root->num_children;
        g_cdd_cst_realloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_msvc(tree, &cfg);
        g_cdd_cst_realloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &tree));
      g_cdd_cst_alloc_token_fail = 1;
      g_cdd_last_alloc_err = cdd_transform_msvc(tree, &cfg);
      g_cdd_cst_alloc_token_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &tree));
      g_cdd_cst_alloc_token_fail = 2;
      g_cdd_last_alloc_err = cdd_transform_msvc(tree, &cfg);
      g_cdd_cst_alloc_token_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &tree));
      g_cdd_cst_alloc_node_fail = 1;
      g_cdd_last_alloc_err = cdd_transform_msvc(tree, &cfg);
      g_cdd_cst_alloc_node_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
    }
  }

  /* Cover remaining rename_main and empty-TU branches in msvc_port.c */
  {
    cdd_transform_config_t cfg_extra;
    cdd_token_t *syn_tok = NULL;
    cdd_cst_node_t *sub_node = NULL;
    memset(&cfg_extra, 0, sizeof(cfg_extra));
    cfg_extra.with_auto_win_msvc = 1;
    cfg_extra.rename_main = "app_entry";

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "int testing(void) { return 0; }\n"
                                "int main(void) { return testing(); }\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_OTHER, "", &syn_tok));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(tree->root, syn_tok));
    /* Insert a child node immediately before `(` on a top-level node */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &sub_node));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_LPAREN, "(", &syn_tok));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, sub_node));
    {
      cdd_cst_node_t *inner = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &inner));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(sub_node, inner));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(sub_node, syn_tok));
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg_extra));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;

    /* Empty TU with comment-only EOF token + zero-length token child */
    cfg_extra.rename_main = "";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("/* empty */\n"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &sub_node));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_OTHER, "", &syn_tok));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(sub_node, syn_tok));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, sub_node));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg_extra));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    tree = NULL;

#ifdef CDD_BUILD_TESTS
    {
      const char *step_src = "#include <unistd.h>\n"
                             "#include <sys/time.h>\n"
                             "int main(void) {\n"
                             "  ssize_t s = 0;\n"
                             "  __builtin_expect(1, 1);\n"
                             "  mkdir(\"d\", 0755);\n"
                             "  setmode(0, 1);\n"
                             "  return (int)s;\n"
                             "}\n";
      int step;
      cdd_c_error_t s_rc;
      cfg_extra.rename_main = "entry_fn";
      for (step = 1; step <= 250; ++step) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(step_src), &tree));
        g_cdd_step_fail = step;
        s_rc = cdd_transform_msvc(tree, &cfg_extra);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
        if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
          g_cdd_step_fail = 0;
          break;
        }
        g_cdd_step_fail = 0;
      }
      for (step = 1; step <= 25; ++step) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(step_src), &tree));
        g_cdd_cst_alloc_token_fail = step;
        g_cdd_last_alloc_err = cdd_transform_msvc(tree, &cfg_extra);
        g_cdd_cst_alloc_token_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
      }
      cfg_extra.with_auto_win_msvc = 0;
      for (step = 1; step <= 120; ++step) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(step_src), &tree));
        g_cdd_step_fail = step;
        s_rc = cdd_transform_msvc(tree, &cfg_extra);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
        if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
          g_cdd_step_fail = 0;
          break;
        }
        g_cdd_step_fail = 0;
      }
      cfg_extra.with_auto_win_msvc = 1;
      for (step = 1; step <= 40; ++step) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(""), &tree));
        g_cdd_step_fail = step;
        s_rc = cdd_transform_msvc(tree, &cfg_extra);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
        if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
          g_cdd_step_fail = 0;
          break;
        }
        g_cdd_step_fail = 0;
      }
    }
#endif
  }

  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test for LLP64 pointer-cast widening, Windows SDK typedef
 * collision scoping, `stdout = fdopen(...)`, 2-arg `getmode`, and BSD
 * `sockaddr.*_len` / `dirent.d_namlen` lowering.
 *
 * @return Greatest test result.
 */
TEST test_cdd_transform_msvc_llp64_bsd_and_sdk_hygiene(void) {
  static const char *const k_lines[] = {
      "typedef unsigned int WORD;\n",
      "typedef int HFILE;\n",
      "#if __GNUC__ >= 8\n",
      "typedef void (*nt__fn_ptr_cast_t)(void);\n",
      "#else\n",
      "typedef void* nt__fn_ptr_cast_t;\n",
      "typedef void* other_vp_t;\n",
      "typedef char* char_vp_t;\n",
      "#endif\n",
      "struct SAddr { int sin_len; int port; };\n",
      "enum { E_MS = 1 };\n",
      "struct DirEnt { char d_name[32]; int d_namlen; };\n",
      "void *RM_Alloc(size_t n) { return 0; }\n",
      "void flushall(void) {}\n",
      "int demo(struct SAddr *sa, struct DirEnt *dp, char *p, int fd) {\n",
      "  int _sptr = 1;\n",
      "  char arr_buf[4];\n",
      "  struct SAddr sarr[1];\n",
      "  struct DirEnt dval;\n",
      "  int arch64 = (sizeof(long) == 8) || (sizeof(unsigned long) == 8) ||\n",
      "               (sizeof(char) == 1);\n",
      "  unsigned long faddr = (unsigned long)RM_Alloc;\n",
      "  unsigned long paddr = (unsigned long)p;\n",
      "  unsigned long aaddr = (unsigned long)arr_buf;\n",
      "  unsigned long iaddr = (unsigned long)fd + (unsigned long)E_MS;\n",
      "  long saddr = (long)&_sptr;\n",
      "  unsigned long naddr = (unsigned long)NULL;\n",
      "  int m = getmode(sa, 0644);\n",
      "  sarr[0].sin_len = (int)(sizeof(*sa));\n",
      "  sa->sin_len = sizeof(*sa);\n",
      "  (void)(sa->sin_len = 1);\n",
      "  dp->d_namlen = 1;\n",
      "  stdout = fdopen((fd), \"w\"); stdin = fdopen(fd, \"r\");\n",
      "  stdout = fdopen(fd); m = fdopen(fd, \"r\");\n",
      "  stderr = fdopen(fd, \"w\"); flushall();\n",
      "  return (int)(sa->sin_len +\n",
      "               ((struct SAddr *)(unsigned long)p)->sin_len +\n",
      "               sarr[0].sin_len + sa->port + dp->d_namlen +\n",
      "               dval.d_namlen + arch64 + faddr + paddr + aaddr +\n",
      "               iaddr + saddr + naddr + m);\n",
      "}\n"};
  char src[2048];
  size_t li;
  size_t pos = 0;
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_c_error_t rc;
  cdd_transform_config_t cfg;

  for (li = 0; li < sizeof(k_lines) / sizeof(k_lines[0]); li++) {
    size_t ll = strlen(k_lines[li]);
    memcpy(src + pos, k_lines[li], ll);
    pos += ll;
  }
  src[pos] = '\0';

  memset(&cfg, 0, sizeof(cfg));
  cfg.with_auto_win_msvc =
      (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE | CDD_AWM_FLAG_BSD_COMPAT);
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  rc = cdd_cst_parse(az_span_create_from_str(src), &tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_transform_msvc(tree, &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_cst_emit(tree, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

  ASSERT(strstr(out, "#include <stdint.h>") != NULL);
  ASSERT(strstr(out, "#define WORD __awm_tu_WORD") != NULL);
  ASSERT(strstr(out, "#define HFILE __awm_tu_HFILE") != NULL);
  ASSERT(strstr(out, "typedef void* nt__fn_ptr_cast_t;") == NULL);
  ASSERT(strstr(out, "awm_user_flushall") != NULL);
  ASSERT(strstr(out, "__awm_sptr") != NULL);
  ASSERT(strstr(out, "sizeof(void *) == 8") != NULL);
  ASSERT(strstr(out, "(uintptr_t)RM_Alloc") != NULL);
  ASSERT(strstr(out, "(uintptr_t)p") != NULL);
  ASSERT(strstr(out, "(intptr_t)&__awm_sptr") != NULL);
  ASSERT(strstr(out, "bsd_getmode") != NULL);
  ASSERT(strstr(out, "posix_dup2(( fd ), 1)") != NULL);
  ASSERT(strstr(out, "posix_dup2(fd, 0)") != NULL);
  ASSERT(strstr(out, "posix_dup2(fd, 2)") != NULL);
  ASSERT(strstr(out, "strlen((dp)->d_name)") != NULL);
  ASSERT(strstr(out, "((void)(sizeof ( * sa )))") != NULL);

  free(out);

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 2500; ++fk) {
      tree = NULL;
      g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(src), &tree);
      if (tree) {
        g_cdd_step_fail = fk;
        rc = cdd_transform_msvc(tree, &cfg);
        g_cdd_step_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
    for (fk = 1; fk <= 1200; ++fk) {
      tree = NULL;
      g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(src), &tree);
      if (tree) {
        g_cdd_alloc_fail = fk;
        rc = cdd_transform_msvc(tree, &cfg);
        g_cdd_alloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
    /* Also sweep `with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE` (sem_env == NULL)
     */
    {
      static const char k_tiny_m[] = "struct S { int sin_len; }; void f(struct "
                                     "S *s) { s->sin_len = 1; }\n";
      cdd_transform_config_t cfg_no_llp;
      memset(&cfg_no_llp, 0, sizeof(cfg_no_llp));
      cfg_no_llp.with_auto_win_msvc = CDD_AWM_FLAG_BSD_COMPAT;
      for (fk = 1; fk <= 80; ++fk) {
        tree = NULL;
        g_cdd_last_alloc_err =
            cdd_cst_parse(az_span_create_from_str(k_tiny_m), &tree);
        if (tree) {
          g_cdd_step_fail = fk;
          rc = cdd_transform_msvc(tree, &cfg_no_llp);
          g_cdd_step_fail = 0;
          g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
          if (rc == CDD_C_SUCCESS)
            break;
        }
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Unit test for Toybox LLP64 widening (`GLOBALS`, `struct` pointer
 * comments, `labs`, `zprint`, `%lu`/`%ld`/`%02x`), 2-arg `open(..., O_CREAT)`,
 * local `static getmode`, `hexdump`, `s_addr`, BSD `tm_gmtoff`/`tm_zone`/
 * `tv_sec`/`.sa_len`/`.ss_len`, struct POSIX member calls, and Windows SDK
 * `#undef`/`typedef` guards.
 *
 * @return Greatest test result.
 */
TEST test_cdd_transform_msvc_toybox_bsd_and_sdk_guards(void) {
  static const char *const k_lines[] = {
      "#define CAST_VP(x) ((void *)(unsigned long)(x))\n",
      "#define PIPE_BUF 4096\n",
      "typedef unsigned long DWORD;\n",
      "typedef int BOOL;\n",
      "typedef unsigned char BOOLEAN;\n",
      "typedef unsigned char BYTE;\n",
      "#include <stdio.h>\n",
      "enum { FALSE = 0, TRUE = 1, PIPE_BUF_E = 2, ERROR = 3, DELETE = 4 };\n",
      "GLOBALS(\n",
      "  char *restart, *pattern;\n",
      "  size_t btc;\n",
      "  long count;\n",
      ")\n",
      "struct dirtree {\n",
      "  long extra; // can be pointer\n",
      "  unsigned long uextra; /* pointer */ \n",
      "  char *symlink;\n",
      "};\n",
      ("struct Ops { int (*connect)(int); int (*rename)(const char *, const "
       "char *); };\n"),
      ("struct SockAll { int sa_family; int sa_len; int ss_family; int ss_len; "
       "int sin_len; int port; unsigned int s_addr; };\n"),
      "struct TmWrap { int tm_gmtoff; const char *tm_zone; };\n",
      "struct TvWrap { long tv_sec; };\n",
      "static int hexdump = 0;\n",
      "static int getmode(int a, int b) { return a + b; }\n",
      "void LoadString(void) {}\n",
      "static unsigned long zprint(int zap, unsigned long arg) {\n",
      "  return zap ? (unsigned long)\"?\" : arg;\n",
      "}\n",
      "int port_toybox_bsd(struct dirtree *dt, struct Ops *ops,\n",
      "                    struct SockAll *sa, struct TmWrap *tm,\n",
      "                    struct TvWrap *tv, int fd) {\n",
      "  int IN = 1, OUT = 2, OPTIONAL = 3;\n",
      "  unsigned int s_addr = 0x7f000001u;\n",
      "  char uuid[4];\n",
      "  char buf[64];\n",
      "  char *ff = 0;\n",
      "  long ll;\n",
      "  unsigned long sigh;\n",
      "  struct SockAll sinit = { .sin_len = sizeof(*sa), .port = 80 };\n",
      "  struct TmWrap tmv;\n",
      "  ll = (long)xstrdup(\"?\");\n",
      "  ll = (long)(ff = dirname(buf));\n",
      "  ll = (long)TT.restart;\n",
      "  ll = (long)dt->symlink;\n",
      "  sigh = ((unsigned long)dt) - sizeof(*dt);\n",
      "  if ((void *)sigh == (void *)(((unsigned long)dt->symlink) + 1)) {}\n",
      "  if ((void *)(unsigned long)dt != 0) {}\n",
      "  if (labs((long)dt - (long)&fd) > 64) return 0;\n",
      "  sscanf(buf, \"{%lu}\", &TT.btc);\n",
      "  sprintf(buf, \"%ld\", TT.count);\n",
      "  sprintf(buf, \"%02x\", uuid[0]);\n",
      "  sprintf(buf, \"%02X\", uuid[1]);\n",
      "  open(\"a\", O_CREAT | 2);\n",
      "  posix_open(\"b\", _O_CREAT);\n",
      "  open(\"c\", 0);\n",
      "  fclose(stdout);\n",
      "  stdout = fdopen(fd, \"w\"); if (stdout == NULL) return -1;\n",
      "  sa->s_addr = s_addr;\n",
      "  hexdump = getmode(IN + OUT, OPTIONAL);\n",
      "  ops->connect(fd);\n",
      "  (*ops).rename(\"x\", \"y\");\n",
      "  localtime_r(&tv->tv_sec, &tmv);\n",
      "  return (int)(zprint(1, (unsigned long)buf) + sa->sa_len +\n",
      "               sinit.ss_len + tm->tm_gmtoff + tmv.tm_gmtoff +\n",
      "               (tm->tm_zone != 0) + ll + hexdump + sinit.port);\n",
      "}\n"};
  char src[3584];
  size_t li;
  size_t pos = 0;
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_c_error_t rc;
  cdd_transform_config_t cfg;

  for (li = 0; li < sizeof(k_lines) / sizeof(k_lines[0]); li++) {
    size_t ll = strlen(k_lines[li]);
    memcpy(src + pos, k_lines[li], ll);
    pos += ll;
  }
  src[pos] = '\0';

  memset(&cfg, 0, sizeof(cfg));
  cfg.with_auto_win_msvc =
      (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE | CDD_AWM_FLAG_BSD_COMPAT);
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  rc = cdd_cst_parse(az_span_create_from_str(src), &tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_transform_msvc(tree, &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_cst_emit(tree, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

  ASSERT(strstr(out, "(void *)(uintptr_t)(x)") != NULL);
  ASSERT(strstr(out, "#undef PIPE_BUF\n#define PIPE_BUF") != NULL);
  ASSERT(strstr(out, "#define DWORD __awm_tu_DWORD") != NULL);
  ASSERT(strstr(out, "#define BOOL __awm_tu_BOOL") != NULL);
  ASSERT(strstr(out, "#define BOOLEAN __awm_tu_BOOLEAN") != NULL);
  ASSERT(strstr(out, "#define BYTE __awm_tu_BYTE") != NULL);
  ASSERT(strstr(out, "#undef FALSE") != NULL);
  ASSERT(strstr(out, "#undef TRUE") != NULL);
  ASSERT(strstr(out, "#undef ERROR") != NULL);
  ASSERT(strstr(out, "#undef DELETE") != NULL);
  ASSERT(strstr(out, "#undef LoadString") != NULL);
  ASSERT(strstr(out, "#undef IN") != NULL);
  ASSERT(strstr(out, "#undef OUT") != NULL);
  ASSERT(strstr(out, "#undef OPTIONAL") != NULL);
  ASSERT(strstr(out, "intptr_t extra;") != NULL);
  ASSERT(strstr(out, "uintptr_t uextra;") != NULL);
  ASSERT(strstr(out, "__awm_tu_getmode") != NULL);
  ASSERT(strstr(out, "__awm_tu_hexdump") != NULL);
  ASSERT(strstr(out, "sa->s_addr = __awm_tu_s_addr;") != NULL);
  ASSERT(strstr(out, "uintptr_t arg)") != NULL);
  ASSERT(strstr(out, "intptr_t ll;") != NULL);
  ASSERT(strstr(out, "uintptr_t sigh;") != NULL);
  ASSERT(strstr(out, "__awm_iptr_abs(") != NULL);
  ASSERT(strstr(out, "{%zu}") != NULL);
  ASSERT(strstr(out, "(long)(TT.count)") != NULL);
  ASSERT(strstr(out, "((unsigned char)(uuid [ 0 ]))") != NULL);
  ASSERT(strstr(out, ", 0666)") != NULL);
  ASSERT(strstr(out, "fflush(stdout);") != NULL);
  ASSERT(strstr(out, "if (posix_dup2(fd, 1) < 0)") != NULL);
  ASSERT(strstr(out, "(ops->connect)(fd)") != NULL);
  ASSERT(strstr(out, "(( * ops ).rename)") != NULL);
  ASSERT(strstr(out, "__awm_tv_timep(") != NULL);
  ASSERT(strstr(out, "__awm_bsd_tm_gmtoff(") != NULL);
  ASSERT(strstr(out, "__awm_bsd_tm_zone(") != NULL);
  free(out);

  /* Raw mode with local `static getmode` leaves `getmode` untouched */
  {
    static const char k_raw_gm[] =
        "static int getmode(int a, int b) { return a + b; }\n"
        "int caller(void) { return getmode(1, 2); }\n";
    cdd_transform_config_t raw_cfg;
    memset(&raw_cfg, 0, sizeof(raw_cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_raw_gm), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &raw_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    ASSERT(strstr(out, "bsd_getmode") == NULL);
    ASSERT(strstr(out, "__awm_tu_getmode") == NULL);
    free(out);
  }

  /* Micro edge cases and fault-injection sweeps for remaining msvc_port lines
   */
  {
    static const char k_m1[] =
        "#  define PIPE_BUF_NOT 1234567890\n"
        "ERROR;\n"
        "typedef enum { DELETE = 1 } DWORD;\n"
        "GLOBALS(int (*fp)(int); long count; size_t btc;)\n"
        "static int hexdump;\n"
        "struct E { int sin_len; long tv_sec; };\n"
        "void f(struct E *e, char *p) {\n"
        "  char uuid[2], b[32];\n"
        "  struct E s1 = { .sin_len = 1 };\n"
        "  struct E s2 = { .sin_len = };\n";
    static const char k_m2[] =
        "  long a = (long)unk_fn((1)) + (long)123 + (long)'x' + "
        "(long)TT.count;\n"
        "  e->0(1); e->not_posix(1); e->connect(1);\n"
        "  stdout = fdopen(0, \"w\");\n"
        "  ctime(&(e)->tv_sec); ctime(&a); qtime(&a);\n"
        "  if (labs((unsigned long)p - (long)p) > 0) {}\n"
        "  unk_fn(1 ? (intptr_t)p);\n"
        "  sscanf(b, \"{%lu}\", (&TT.btc));\n"
        "  sprintf(b, \"%02x\" + (0), uuid[0]);\n"
        "  if (s1.sin_len && s2.sin_len && hexdump) {}\n"
        "}\n";
    char k_micro[1024];
    CDD_SNPRINTF(k_micro, sizeof(k_micro), "%s%s", k_m1, k_m2);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_micro), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
#ifdef CDD_BUILD_TESTS
    {
      int fk;
      for (fk = 1; fk <= 3000; ++fk) {
        int rem_s = 0;
        tree = NULL;
        g_cdd_last_alloc_err =
            cdd_cst_parse(az_span_create_from_str(k_micro), &tree);
        if (tree) {
          g_cdd_step_fail = fk;
          rc = cdd_transform_msvc(tree, &cfg);
          rem_s = g_cdd_step_fail;
          g_cdd_step_fail = 0;
          g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
          if (rc == CDD_C_SUCCESS && rem_s > 0)
            break;
        }
      }
      for (fk = 1; fk <= 400; ++fk) {
        tree = NULL;
        g_cdd_last_alloc_err =
            cdd_cst_parse(az_span_create_from_str(k_micro), &tree);
        if (tree) {
          g_cdd_alloc_fail = fk;
          rc = cdd_transform_msvc(tree, &cfg);
          g_cdd_alloc_fail = 0;
          g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
          if (rc == CDD_C_SUCCESS)
            break;
        }
      }
    }
#endif
  }

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 5500; ++fk) {
      tree = NULL;
      g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(src), &tree);
      if (tree) {
        g_cdd_step_fail = fk;
        rc = cdd_transform_msvc(tree, &cfg);
        g_cdd_step_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
    for (fk = 1; fk <= 2500; ++fk) {
      tree = NULL;
      g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(src), &tree);
      if (tree) {
        g_cdd_alloc_fail = fk;
        rc = cdd_transform_msvc(tree, &cfg);
        g_cdd_alloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
    for (fk = 1; fk <= 40; ++fk) {
      tree = NULL;
      g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(src), &tree);
      if (tree) {
        g_cdd_cst_alloc_token_fail = fk;
        rc = cdd_transform_msvc(tree, &cfg);
        g_cdd_cst_alloc_token_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Exhaustively exercises remaining LLP64, BSD, Windows SDK guard,
 * `fdopen`, `GLOBALS`, `getmode`/`hexdump`/`s_addr`, and format-string branches
 * in `msvc_port.c`.
 *
 * @return Greatest test result.
 */
TEST test_cdd_transform_msvc_branch_completion(void) {
  /* 1. Isolate `--bsd-compat` only (`do_llp64 == 0, with_awm == 0`) and
        `--llp64-safe` only (`do_bsd == 0, with_awm == 0`), plus NULL
        `base_tokens` */
  {
    static const char *const k_bo_lines[] = {
        ".sa_len = 1;\n"
        "struct DE { char d_name[8]; int d_namlen; };\n"
        "struct SA { int sa_family; int sa_len; int sin_len; };\n"
        "struct TM { long tm_gmtoff; const char *tm_zone; };\n",
        "int bsd_fn(struct DE *dp, struct DE dv, struct SA *sap,\n"
        "           struct SA *arr, struct TM *tmp, struct TM tmv) {\n"
        "  struct SA s_br = { .sin_len = { 1 } };\n"
        "  dp->d_namlen = 3;\n"
        "  tmp->tm_gmtoff = 0;\n"
        "  sap->sa_len = (1 + arr[0].sa_len), arr[0].sin_len = 4;\n"
        "  return (int)(dv.d_namlen + dp->d_namlen + s_br.sin_len +\n"
        "               (tmv.tm_zone != 0));\n"
        "}\n"};
    char k_bsd_only[768];
    size_t bli, bpos = 0;
    cdd_cst_tree_t *tree = NULL;
    cdd_transform_config_t cfg;

    for (bli = 0; bli < sizeof(k_bo_lines) / sizeof(k_bo_lines[0]); bli++) {
      size_t bll = strlen(k_bo_lines[bli]);
      memcpy(k_bsd_only + bpos, k_bo_lines[bli], bll);
      bpos += bll;
    }
    k_bsd_only[bpos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_BSD_COMPAT;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_bsd_only), &tree));
    {
      cdd_token_list_t *saved_bt = tree->base_tokens;
      tree->base_tokens = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      tree->base_tokens = saved_bt;
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_bsd_only), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  }

  /* 2. Comprehensive LLP64, SDK guard, `fdopen`, `GLOBALS`, `typedef`,
     `s_addr`, `getmode`, and format-specifier edge cases */
  {
    char big_ms[20480];
    size_t p = 0;
    int idx;
    cdd_cst_tree_t *tree = NULL;
    cdd_transform_config_t cfg;

    /* Start with `static int getmode(...)` at token 0 (`bk` reaches 0) */
    p += (size_t)CDD_SNPRINTF(
        big_ms + p, sizeof(big_ms) - p,
        "static int getmode(int a, int b) { return a + b; }\n");

    memset(&cfg, 0, sizeof(cfg));
    cfg.with_auto_win_msvc = (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE |
                              CDD_AWM_FLAG_BSD_COMPAT);
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_ms), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    /* Second TU WITHOUT local `static getmode` (external `getmode` / `hexdump`
       function / `s_addr` variants / namespaces / caps) */
    p = 0;
    p += (size_t)CDD_SNPRINTF(big_ms + p, sizeof(big_ms) - p,
                              "(long)0;\n"
                              "#pragma once\n"
                              "#define SHORT_M 1\n"
                              "#define PIPE_BUF\n");
    /* Oversized >1520-char `#define PIPE_BUF ...` */
    memcpy(big_ms + p, "#define PIPE_BUF ", 17);
    p += 17;
    memset(big_ms + p, '1', 1525);
    p += 1525;
    big_ms[p++] = '\n';

    /* Overlong anchor token before `ERROR` (>480 chars) */
    memset(big_ms + p, 'A', 500);
    p += 500;
    p += (size_t)CDD_SNPRINTF(
        big_ms + p, sizeof(big_ms) - p,
        " ERROR;\n"
        "int (top_paren_err) = (DELETE);\n"
        "namespace EmptyNs {}\n"
        "namespace NsScope { void ns_fn(int *np) { long x = (long)np; "
        "if (x) {} } }\n"
        "void prev_fn(void) {}\n"
        "int getmode(int a, int b);\n"
        "int getmode_var = 0;\n"
        "int hexdump(int a);\n");

    /* 18 function-pointer typedefs + void* / int* typedefs + struct typedef */
    for (idx = 0; idx < 18; idx++) {
      p += (size_t)CDD_SNPRINTF(big_ms + p, sizeof(big_ms) - p,
                                "typedef void (*fp_cap_%d)(int);\n", idx);
    }
    p += (size_t)CDD_SNPRINTF(big_ms + p, sizeof(big_ms) - p,
                              "typedef void *UnmatchedVoidTd;\n"
                              "typedef int *UnmatchedIntTd;\n"
                              "typedef struct { int a; } TdWithBrace;\n");

    /* >32 GLOBALS fields + nested function pointer + empty decl */
    p += (size_t)CDD_SNPRINTF(big_ms + p, sizeof(big_ms) - p,
                              "GLOBALS(\n  void (*gfp)(int, int);\n  ;\n");
    for (idx = 0; idx < 34; idx++) {
      p += (size_t)CDD_SNPRINTF(big_ms + p, sizeof(big_ms) - p,
                                "  int gf_%d, *gfp_%d;\n", idx, idx);
    }
    p += (size_t)CDD_SNPRINTF(
        big_ms + p, sizeof(big_ms) - p,
        "  size_t gsz;\n  long glong;\n)\n"
        "struct PtrTrv {\n"
        "  long plain_l; /* tiny */\n"
        "  int not_l;\n"
        "  long nl_l;\n"
        "  /* next line pointer comment should NOT attach */\n"
        "  int after_nl;\n"
        "};\n");

    /* 26 tainted variables to exceed 24 cap + parameter taint promotion */
    p += (size_t)CDD_SNPRINTF(
        big_ms + p, sizeof(big_ms) - p,
        "struct TvS { long tv_sec; long other; };\n"
        "long taint_param_fn(long tp_a, unsigned long tp_b) {\n"
        "  char local_arr[8];\n"
        "  unsigned char u_arr[4];\n"
        "  int i_arr[4];\n"
        "  char buf[64];\n"
        "  struct TvS tvs[2];\n"
        "  int non_ptr_i = 1;\n"
        "  tp_a = (long)&non_ptr_i;\n"
        "  tp_b = (unsigned long)local_arr;\n");
    for (idx = 0; idx < 26; idx++) {
      p += (size_t)CDD_SNPRINTF(
          big_ms + p, sizeof(big_ms) - p,
          "  long tv_%d; tv_%d = (long)&non_ptr_i; if ((void *)tv_%d) {}\n",
          idx, idx, idx);
    }
    p += (size_t)CDD_SNPRINTF(
        big_ms + p, sizeof(big_ms) - p,
        "  if ((int *)((long)local_arr) == 0) {}\n"
        "  if ((void)((long)local_arr), 0) {}\n"
        "  if ((int *)(long)local_arr == 0) {}\n"
        "  if ((char *)(long)non_ptr_i == 0) {}\n"
        "  if ((int)(long)non_ptr_i == 0) {}\n"
        "  if ((long)*local_arr + (long)(1 + (2)) + (long)+1 + "
        "(long)local_arr[0] + (long)(NULL + 0) + (long)TT.gf_0 + "
        "(long)(non_ptr_i + 1)) {}\n");
    p += (size_t)CDD_SNPRINTF(
        big_ms + p, sizeof(big_ms) - p,
        "  if (sizeof(long) != 8 || sizeof(int) == 8 || "
        "sizeof(unsigned long) == 8 || sizeof(unsigned long) != 8 || "
        "sizeof(unsigned int) == 8) {}\n"
        "  fclose(stdin);\n"
        "  stderr = fdopen(dup(1), \"w\"); if (stdin == NULL) {}\n"
        "  hexdump(1); stdin = fdopen(0, \"r\"); if (stdin == 0) {}\n"
        "  not_std = fdopen(0, \"r\");\n");
    p += (size_t)CDD_SNPRINTF(
        big_ms + p, sizeof(big_ms) - p,
        "  open(\"f\", ({ int _fl = 0; _fl; }) | O_CREAT);\n"
        "  getmode(1);\n"
        "  getmode(0, 0);\n"
        "  localtime(&tvs[0].tv_sec);\n"
        "  gmtime(&tvs[0].other);\n"
        "  ctime(&non_ptr_i);\n"
        "  if (labs((1) + 2) > 0) {}\n"
        "  if (1 ? (non_ptr_i + 1) : tp_a) {}\n"
        "  if (1 ? (intptr_t)local_arr : tp_a) {}\n"
        "  if (1 ? (intptr_t)local_arr : 0) {}\n"
        "  if (1 ? 2 : 3) {}\n");
    p += (size_t)CDD_SNPRINTF(big_ms + p, sizeof(big_ms) - p,
                              "  sscanf(buf, \"%%lu\", &TT.gf_0);\n"
                              "  sscanf(buf, \"%%ld\", TT.glong, 1);\n"
                              "  sprintf(buf, \"%%02x\", u_arr[0]);\n"
                              "  sprintf(buf, \"%%02x\", i_arr[0]);\n"
                              "  sprintf(buf, \"%%02x\", (1 + 2));\n");
    p += (size_t)CDD_SNPRINTF(
        big_ms + p, sizeof(big_ms) - p,
        "  sprintf(buf, \""
        "0123456789012345678901234567890123456789012345678901234567890123456789"
        "0123456789012345678901234567890123456789012345678901234567890123456789"
        "01234567890123456789%%lu\", &TT.gsz);\n"
        "  return tp_a + (long)tp_b + getmode_var;\n"
        "}\n");

    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_ms), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    /* Truncated / boundary snippets & `s_addr` / BSD / LLP64 variations */
    {
      static const char *const k_ms_trunc[] = {
          "((long)p);\n",
          "= (long)&p;\n",
          "p->read(1);\n",
          "s->sin_len",
          "d->d_namlen",
          "stdout = fdopen(0, \"w\");\n",
          "s_addr = 1;\n",
          ".sa_len = 1;\n",
          "int getmode = 1;\n",
          "int a; int getmode(void);\n",
          "void *gm_fp = getmode;\n",
          "int getmode(void);\n",
          "extern int getmode(void);\n",
          "void pre_gm(void) {} int getmode(void);\n",
          "int hexdump(void);\n",
          "int *s_addr = 0;\n",
          "long s_addr = 0;\n",
          "int a = 1 + s_addr;\n",
          "struct S { int s_addr; };\n"
          "void fs(struct S *p, struct S v) { p->s_addr = 1; v.s_addr = 2; }\n",
          "struct S { long tail_p; /* pointer */ }",
          "struct S2 { long *lp; long a, b; const123 long cp; /* pointer */ };",
          "typedef ;",
          "typedef int unclosed_td",
          "void f_td_brace(void) { typedef int }",
          "typedef int (not_star_fn)(void);\n"
          "typedef int (*)(void);\n"
          "typedef int (*arr_fn[2])(void);\n"
          "typedef int (*not_fn_arr)[4];\n"
          "typedef void const vconst_t;\n"
          "typedef void not_vptr_t;\n"
          "typedef void * *;",
          "GLOBALS",
          "int GLOBALS;",
          "int GLOBALS = 1;",
          "GLOBALS(; double d6; int 123; size_t sz1; int "
          "very_long_globals_field_name_exceeding_forty_eight_chars_0123456;)",
          "GLOBALS(int x",
          "struct",
          "#define M 1\n"
          "#   define            \n",
          "#define\tPIPE_BUF_EXTRA 1\n"
          "#define PIPE_BUF2 1\n"
          "#define PIPE_BUF\n"
          "#define PIPE_BUF 512\n",
          "ERROR = 1;\n",
          "void pp_in_fn(int a,\n#define IN_PAR_M 1\n int b) {\n"
          "#define IN_BLK_M 1\n"
          "  enum E { EV = sizeof(struct { int x; }) };\n"
          "}\n",
          "void f(void) { stdout = fdopen(0; }",
          "void f(void) { stdout = fdopen(0, \"w\"; }",
          "void f(void) { stdout = fdopen(, \"w\"); }",
          "void f(void) { stdout = foobar(0, \"w\"); stdout = fdopen[0]; }",
          "void f(void) { other6 = fdopen(0, \"w\"); stdxx = fdopen(0, \"r\"); "
          "}",
          "void f(int fd) {\n"
          "  fn_2arg(1, stdout); stdout = fdopen(fd, \"w\");\n"
          "  myclose(stdout); stdout = fdopen(fd, \"w\");\n"
          "  fclosx(stdout); stdout = fdopen(fd, \"w\");\n"
          "  fclose[stdout]; stdout = fdopen(fd, \"w\");\n"
          "  fclose(stderr); stdout = fdopen(fd, \"w\");\n"
          "  fclose(stdin); stdout = fdopen(fd, \"w\");\n"
          "  stdout = fdopen(fd, \"w\") + 0; int z1 = 1, z2 = 2; (void)z1; "
          "(void)z2;\n"
          "}\n",
          "void f(int fd) {\n"
          "  stdout = fdopen(fd, \"w\"); while (1) { break; }\n"
          "  stdout = fdopen(fd, \"w\"); if [1] {}\n"
          "  stdout = fdopen(fd, \"w\"); if (stderr == NULL) {}\n"
          "  stdout = fdopen(fd, \"w\"); if (fd == NULL) {}\n"
          "  stdout = fdopen(fd, \"w\"); if (stdout != NULL) {}\n"
          "  stdout = fdopen(fd, \"w\"); if (stdout == ZERO) {}\n"
          "  stdout = fdopen(fd, \"w\"); if (stdout == NULL_6) {}\n"
          "  stdout = fdopen(fd, \"w\"); if (stdout == NULL + 1) {}\n"
          "}\n",
          "int a = sizeof",
          "int a = sizeof long + 1 + 2;",
          "int a = sizeof(long *);",
          "int a = sizeof(unsigned",
          "int a = sizeof(signed88 long) == 8;",
          "int a = sizeof(unsigned char) == 8;",
          "int a = sizeof(unsigned short) == 8;",
          "int a = sizeof(unsigned long *);",
          "int x = (unsigned char)0;",
          "int x = (unsigned long *)0;",
          "int x = (long)",
          "int x = (long)'a';",
          "int x = (long)(1 + 2",
          "int x = (long)fn_u(1",
          "int x = (long)arr[0",
          "int x = (long)p->",
          "int x = (long)TT",
          "int x = (long)TT[0];",
          "int x = (long)TT.123;",
          "int x = (long)dlsym",
          "void f_vcast(char *p) {\n"
          "  void *a = (char *)((long)p);\n"
          "  void *b = (const void *)((long)p);\n"
          "  void *c = (char *)(long)p;\n"
          "  void *d = (const void *)(long)p;\n"
          "}\n",
          "struct LhsS { long f; };\n"
          "typedef int *MyPtrTd;\n"
          "enum { EN_LV = 1 };\n"
          "void fn_sym_ref(void) {}\n"
          "void f_lhs_edges(struct LhsS *sp, char *p) {\n"
          "  struct LhsS s;\n"
          "  char arr_v[4];\n"
          "  s.f = (long)p;\n"
          "  sp->f = (long)p;\n"
          "  1 = (long)p;\n"
          "  (void)(long)NULL[0];\n"
          "  (void)(long)MyPtrTd;\n"
          "  (void)(long)EN_LV;\n"
          "  (void)(long)fn_sym_ref;\n"
          "  (void)(long)arr_v;\n"
          "}\n",
          "void f_open_node(void) {\n"
          "  ~0 + open(\"f\", noexcept | O_CREAT);\n"
          "}\n",
          "void f(struct SA *s) { struct SA a = { .sin_len + 1, .sin_len = (1, "
          "2), "
          ".sin_len = { 1 }, .sin_len = a[0] }; }",
          "void f(struct SA *s) { struct SA a = { .sin_len = (1 + 2 }; }",
          "void f(struct SA *s) { s->sin_len = (1 + 2 }",
          "void f(struct SA *s) { s->sin_len = ; }",
          "void f(struct D *d) { d->d_namlen = 3; }",
          "void f(struct TvS *t) { localtime(&t->tv_sec }",
          "void f(struct TvS *t) { localtime(&t->other6); localtime(&x + "
          "tv_sec); }",
          "int g_labs_eof = labs",
          "int g_labs_br = labs[0];",
          "void f(char *p) { labs((intptr_t)p }",
          "void f(int x) { (void)(void * const)x; (void)(void *)123; }",
          "void f(char *p) { int x = 1 ? (intptr_t)p }",
          "void f(char *p) { int x = 1 ? (intptr_t)p : 123; }",
          "void f(char *b) { sscanf(b, \"%lu\" }",
          "void f(char *b) { sscanf(b, \"%lu\", (&TT.btc }",
          "void f(char *b) { sscanf(b, \"%lu\", &XX.sz, &TT[0], &TT.123); }",
          "void f(char *b) { sprintf(b, \"%ld\", 123, 4); }",
          "void f(char *b) { sprintf(b, \"%ld\" + 0, 1, 2, 3); }",
          "void f(char *b) { sprintf(b, \"%ld\", XX.c); }",
          "void f(char *b) { sprintf(b, \"%ld\", TT[0]); }",
          "void f(char *b) { sprintf(b, \"%ld\", TT.123); }",
          "void f(char *b) { sprintf(b, \"%02x\"); }",
          "void f(char *b) { sprintf(b, \"%02x\", 1[b]); }",
          "void f(char *b) { sprintf(b, \"%02x\", fn_1(1)); }",
          "void f(char *b) { sprintf(b, \"%02x\", b[]*); }",
          "typedef char TdChArr[4];\n"
          "void f_td_hx(char *b) {\n"
          "  char unsigned cu_arr[4];\n"
          "  sprintf(b, \"%02x\", TdChArr[0]);\n"
          "  sprintf(b, \"%02x\", cu_arr[0]);\n"
          "}\n",
          "long tv0; signed88 long tv_s8; long tv_arr[2];\n"
          "void f_tv0(char *p) { tv0 = (long)p; tv_s8 = (long)p; tv_arr[0] = "
          "(long)p; }\n",
          "void f(char *p) { long x; x = (long)p; } long"};
      size_t ti;
      for (ti = 0; ti < sizeof(k_ms_trunc) / sizeof(k_ms_trunc[0]); ti++) {
        tree = NULL;
        if (cdd_cst_parse(az_span_create_from_str(k_ms_trunc[ti]), &tree) ==
                CDD_C_SUCCESS &&
            tree) {
          cdd_c_error_t mrc = cdd_transform_msvc(tree, &cfg);
          ASSERT(mrc == CDD_C_SUCCESS || mrc == CDD_C_ERROR_PARSE);
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        }
      }

      /* Split-flag runs (`ACTIVE`-only, `BSD_COMPAT`-only, `LLP64_SAFE`-only) +
         oversized `PIPE_BUF`, >64-char typedefs, >16 fn typedefs, >160-char LHS
       */
      {
        char big_edge[4096];
        char id70[72];
        char p1520[1550];
        size_t ep = 0;
        int fi;
        cdd_transform_config_t c_split;

        memset(id70, 'q', 70);
        id70[70] = '\0';
        memcpy(p1520, "#define PIPE_BUF ", 17);
        memset(p1520 + 17, '1', 1510);
        p1520[1527] = '\n';
        p1520[1528] = '\0';

        ep += (size_t)CDD_SNPRINTF(big_edge + ep, sizeof(big_edge) - ep, "%s",
                                   p1520);
        for (fi = 0; fi < 18; fi++) {
          ep += (size_t)CDD_SNPRINTF(big_edge + ep, sizeof(big_edge) - ep,
                                     "typedef int (*fn_td_%d)(void);\n", fi);
        }
        ep += (size_t)CDD_SNPRINTF(
            big_edge + ep, sizeof(big_edge) - ep,
            "typedef int (*%s)(void);\n"
            "typedef void *%s;\n"
            "struct SubOps { int (*read)(int); };\n"
            "struct Ops { struct SubOps sub; struct Ops *next; int "
            "(*init)(int); int (*read)(int); };\n"
            "struct Ops *get_ops(int x);\n"
            "void f_long_lhs(struct Ops *p, struct Ops s_val, char *cp) {\n"
            "  s_val.sub.read(1);\n"
            "  p->sub.read(1);\n"
            "  p->next->read(1);\n"
            "  get_ops(1 + 2)->read(2);\n"
            "  p->init(1); p->read(2);\n"
            "  (void)(long)%s%s;\n"
            "  (void)(void *)%s;\n"
            "  if (1 ? (intptr_t)cp : %s) {}\n"
            "  (%s + %s + %s)->sa_len = 4;\n"
            "}\n",
            id70, id70, id70, id70, id70, id70, id70, id70, id70);
        ep += (size_t)CDD_SNPRINTF(
            big_edge + ep, sizeof(big_edge) - ep,
            "#if 0\n#elif defined(%s%s%s%s%s%s%s%s)\nint g_el512;\n#endif\n",
            id70, id70, id70, id70, id70, id70, id70, id70);

        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(big_edge), &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

        /* 1) ACTIVE-only (do_bsd == 0, with_awm == 1) */
        memset(&c_split, 0, sizeof(c_split));
        c_split.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
        c_split.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
        tree = NULL;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str(
                    "struct Ops { int (*read)(int); int d_namlen; };\n"
                    "int f(struct Ops *p) { return p->read(p->d_namlen); }\n"),
                &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &c_split));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

        /* 2) BSD_COMPAT-only (do_bsd == 1, with_awm == 0, needs_bsd_tm alone)
         */
        memset(&c_split, 0, sizeof(c_split));
        c_split.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
        c_split.with_auto_win_msvc = CDD_AWM_FLAG_BSD_COMPAT;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str("struct tm; long f(struct tm *t) "
                                              "{ return t->tm_gmtoff; }\n"),
                      &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &c_split));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

        /* 3) LLP64_SAFE-only with `needs_tv_timep` alone (needs_stdint == 0) */
        memset(&c_split, 0, sizeof(c_split));
        c_split.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
        c_split.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str(
                          "struct Tv { long tv_sec; };\n"
                          "void f(struct Tv *t) { localtime(&t->tv_sec); }\n"),
                      &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &c_split));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

        /* 4) `[[nodiscard]]` wiped token at `top_stmt_tok` before SDK macro +
              token-size boundary sweep across all LLP64/BSD scanners */
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str("[[nodiscard]] int ERROR = 1;\n"),
                      &tree));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_transform_pipeline(
                      tree, CDD_PASS_C_LOWERING | CDD_PASS_MSVC_PORT, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str("int dummy_w = 0, ERROR = 1;\n"),
                      &tree));
        tree->base_tokens->tokens[0].length = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

        /* 5) Watcom raw profile, 3-arg & 7/8-char `open`, `sin6_len`/7-char
              non-`sun_len`, `GLOBALS(x;)`, `#\tdefine PIPE_BUF`, `{}` before
              `(long)&x`, token-0 `g = (long)&g`, >64-char tainted LHS, EOF
              `t.tm_zone`, and `labs`/`?:` 8/9-char non-intptr tokens */
        {
          cdd_transform_config_t w_cfg;
          static const char *const k_gcc_ms[] = {
              "#\tdefine PIPE_BUF 512\n"
              "GLOBALS(x;)\n"
              "struct S6 { int sin6_len; int sun_len; int abcdefg; "
              "int st_mtime; const char *tm_zone; };\n"
              "void f_ms_gcc(struct S6 *s, char *p) {\n"
              "  open(\"a\", O_CREAT, 0644); open(\"b\", O_TRUNC);\n"
              "  open(\"c\", O_CREAT); open(\"d\", _O_CREAT); "
              "open(\"e\", O_RDONLY);\n"
              "  s->sin6_len = 1; s->sun_len = 2;\n"
              "  s->abcdefg = s->st_mtime;\n"
              "  { int d = 0; (void)d; } (long)&p;\n"
              "}\n",
              "void f_ms_gcc2(char *p) {\n"
              "  long "
              "vvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvv"
              "vvv;\n"
              "  "
              "vvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvv"
              "vvv = (long)&p;\n"
              "  if (labs((intptr_t)p) + labs((uintptr_t)p) + "
              "labs((unsigned)p) + labs(something)) {}\n"
              "  if (1 ? (uintptr_t)p : (1 ? (unsigned)p : 0)) {}\n"
              "}\n",
              "g = (long)&g;\n",
              "struct S { long p; /* pointer */",
              "extern int e_i; extern long e_l; extern char e_c; extern char "
              "*e_p; extern char **env; extern char **envirox; extern char "
              "**environ, *e_q; extern char **environ;\n",
              "extern char **environ",
              "extern char **",
              "extern char *",
              "extern char",
              "extern",
              "s.tm_zone"};
          size_t mi_g;
          memset(&w_cfg, 0, sizeof(w_cfg));
          w_cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
          tree = NULL;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int wx = 1;\n"), &tree));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &w_cfg));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
#ifdef CDD_BUILD_TESTS
          {
            int efi;
            for (efi = 1; efi <= 6; efi++) {
              tree = NULL;
              ASSERT_EQ(CDD_C_SUCCESS,
                        cdd_cst_parse(
                            az_span_create_from_str("extern char **environ;\n"),
                            &tree));
              g_gnu_replace_fail = efi;
              g_cdd_last_alloc_err = cdd_transform_msvc(tree, &cfg);
              g_gnu_replace_fail = 0;
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
            }
          }
#endif

          for (mi_g = 0; mi_g < sizeof(k_gcc_ms) / sizeof(k_gcc_ms[0]);
               mi_g++) {
            tree = NULL;
            if (cdd_cst_parse(az_span_create_from_str(k_gcc_ms[mi_g]), &tree) ==
                    CDD_C_SUCCESS &&
                tree) {
              ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
            }
          }
        }

        {
          static const char *const k_sweep_tus[] = {
              "GLOBALS(size_t gsz; long glong;)",
              "void f(int fd) { fclose(stdout); stdout = fdopen(fd, \"w\"); "
              "if (stdout == NULL) {} }",
              "void f(void) { if (sizeof(long) == 8) {} "
              "if (sizeof(unsigned long) == 8) {} }",
              "void f(int a, int b) { int x = (long)(a = b); (void)x; }",
              "struct SA { int sin_len; }; void f(struct SA *s) { "
              "struct SA a = { .sin_len = (1 + 2) }; s->sin_len = (1 + 2); }",
              "struct Tv { long tv_sec; }; void f(struct Tv *t, char *p, char "
              "*b) { "
              "localtime(&t->tv_sec); labs((intptr_t)p); "
              "if (1 ? (intptr_t)p : 0) {} "
              "sscanf(b, \"%lu\", &TT.gsz); sprintf(b, \"%ld\", TT.glong); "
              "sprintf(b, \"%02x\", b[0]); }",
              "void f(char *p) { long y; y = (long)p; } long z;"};
          size_t si_w;
          for (si_w = 0; si_w < sizeof(k_sweep_tus) / sizeof(k_sweep_tus[0]);
               si_w++) {
            size_t saved_ms, trim_ms;
            tree = NULL;
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_cst_parse(az_span_create_from_str(k_sweep_tus[si_w]),
                                    &tree));
            saved_ms = tree->base_tokens->size;
            for (trim_ms = 1; trim_ms < saved_ms; trim_ms++) {
              cdd_cst_tree_t *t2 = NULL;
              ASSERT_EQ(CDD_C_SUCCESS,
                        cdd_cst_parse(
                            az_span_create_from_str(k_sweep_tus[si_w]), &t2));
              t2->base_tokens->size = saved_ms - trim_ms;
              ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(t2, &cfg));
              t2->base_tokens->size = saved_ms;
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(t2));
            }
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          }
        }
      }
    }
  }
  PASS();
}

/**
 * @brief Verifies indirect function-pointer calls (`if (...)
 * c->funcs->close(c)` and `(void)o->close(o)`) and `safe_crt` `strerror`
 * block-wrapping inside unbraced `if` / `else if` / `else` branches.
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_indirect_calls_and_strerror_bracing(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* Reproducer 1a & 1b under both modern MSVC and --with-auto-win-msvc */
  {
    static const char k_rep1[] = "struct F { void (*close)(void *); };\n"
                                 "struct C { const struct F *funcs; };\n"
                                 "struct Ops { int (*close)(void *); };\n"
                                 "void f1(struct C *c, struct Ops *o) {\n"
                                 "  if (c->funcs && c->funcs->close)\n"
                                 "    c->funcs->close(c);\n"
                                 "  (void)o->close(o);\n"
                                 "}\n";
    int mode;
    for (mode = 0; mode < 2; mode++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      if (mode == 1) {
        cfg.with_auto_win_msvc =
            (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE |
             CDD_AWM_FLAG_BSD_COMPAT);
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_rep1), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      ASSERT(strstr(out, "if (c->funcs && c->funcs->close)") != NULL);
      ASSERT(strstr(out, "& &") == NULL);
      ASSERT(strstr(out, "((void)") == NULL);
      if (mode == 0) {
        ASSERT(strstr(out, "c->funcs->close(c);") != NULL);
        ASSERT(strstr(out, "(void)o->close(o);") != NULL);
      } else {
        ASSERT(strstr(out, "(c -> funcs->close)(c);") != NULL);
        ASSERT(strstr(out, "(void)(o->close)(o);") != NULL);
      }
      free(out);
      out = NULL;
    }
  }

  /* Reproducer 2: unbraced `if` / `else if` / `else` with `strerror` + Safe CRT
   */
  {
    static const char k_rep2[] = "char *strerror(int);\n"
                                 "void log_msg(const char *);\n"
                                 "void f(int a, int b, int err) {\n"
                                 "  if (a)\n"
                                 "    log_msg(strerror(err));\n"
                                 "  else if (b)\n"
                                 "    log_msg(strerror(err));\n"
                                 "  else\n"
                                 "    log_msg(strerror(err));\n"
                                 "}\n";
    int sc_mode;
    for (sc_mode = 0; sc_mode < 2; sc_mode++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.safe_crt_mode =
          (sc_mode == 0) ? CDD_SAFE_CRT_GUARDED : CDD_SAFE_CRT_MSVC_ONLY;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_rep2), &tree));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_transform_pipeline(
                    tree, CDD_PASS_MSVC_PORT | CDD_PASS_SAFE_CRT, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      ASSERT(strstr(out, "if (a) {") != NULL);
      ASSERT(strstr(out, "else if (b) {") != NULL);
      ASSERT(strstr(out, "else {") != NULL);
      ASSERT(strstr(out, "strerror_s") != NULL);
      ASSERT(strstr(out, "};") == NULL);
      free(out);
      out = NULL;
    }
  }
  PASS();
}

/**
 * @brief Verifies Windows SDK `#undef` ordering around user `#define`s,
 * `<winnt.h>` `CHAR`/`SHORT`/`INT`/`LONG` typedef collisions, `<io.h>` `eof`
 * collision, and `restrict` protection inside token-pasting macro arguments.
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_sdk_collisions_and_restrict(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc =
      (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE | CDD_AWM_FLAG_BSD_COMPAT);

  /* Bug 3a-1: `#define ERROR(...)` followed by `ERROR("bad");` */
  {
    static const char k_3a1[] =
        "#define ERROR(...) do { printf(__VA_ARGS__); return 0; } while (0)\n"
        "int f(char *b) { if (*b) { ERROR(\"bad\"); } return 1; }\n";
    const char *def_p;
    const char *undef_p;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_3a1), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    def_p = strstr(out, "#define ERROR(");
    undef_p = strstr(out, "#undef ERROR");
    ASSERT(def_p != NULL);
    ASSERT(undef_p != NULL && undef_p < def_p);
    ASSERT(strstr(def_p, "#undef ERROR") == NULL);
    free(out);
    out = NULL;
  }

  /* Bug 3a-2 & 3a-3: `#define ERROR 4` + `#define FALSE/TRUE` + SDK type uses
   */
  {
    static const char k_3a2[] =
        "#define ERROR 4\n"
        "#define FALSE 0\n"
        "#define TRUE 1\n"
        "enum { YANKONLY = FALSE, YANKDEL = TRUE };\n"
        "BOOL sdk_fn(DWORD x, IN CHAR *p, OUT LONG *q) { (void)x; (void)p; "
        "(void)q; return ERROR; }\n";
    const char *def_err;
    const char *def_true;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_3a2), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    def_err = strstr(out, "#define ERROR 4");
    def_true = strstr(out, "#define TRUE 1");
    ASSERT(def_err != NULL && def_true != NULL);
    ASSERT(strstr(def_err, "#undef ERROR") == NULL);
    ASSERT(strstr(def_true, "#undef FALSE") == NULL);
    ASSERT(strstr(def_true, "#undef TRUE") == NULL);
    ASSERT(strstr(out, "#define DWORD") == NULL);
    ASSERT(strstr(out, "#define BOOL") == NULL);
    ASSERT(strstr(out, "#define CHAR") == NULL);
    ASSERT(strstr(out, "#define LONG") == NULL);
    ASSERT(strstr(out, "#undef IN") == NULL);
    ASSERT(strstr(out, "#undef OUT") == NULL);
    free(out);
    out = NULL;
  }

  /* External header `#define ERROR`: TU only references `ERROR` -> no `#undef`
   */
  {
    static const char k_ext_err[] = "int f(void) { return ERROR; }\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_ext_err), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out, "#undef ERROR") == NULL);
    free(out);
    out = NULL;
  }

  /* Bug 3b-1 & 3b-2: `<windows.h>` `CHAR`/`SHORT`/`INT`/`LONG` & `<io.h>` `eof`
   */
  {
    static const char k_3b[] =
        "#include <windows.h>\n"
        "#include <io.h>\n"
        "enum size_spec { NO_SIZE, CHAR, SHORT, INT, LONG };\n"
        "enum { eof = 1 << 11 };\n";
    cdd_transform_config_t def_cfg;
    const char *inc_io;
    const char *enum_ss;
    memset(&def_cfg, 0, sizeof(def_cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_3b), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &def_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    inc_io = strstr(out, "#include <io.h>");
    enum_ss = strstr(out, "enum size_spec");
    ASSERT(inc_io != NULL && enum_ss != NULL && inc_io < enum_ss);
    ASSERT(strstr(inc_io, "#define CHAR __awm_tu_CHAR") != NULL);
    ASSERT(strstr(inc_io, "#define SHORT __awm_tu_SHORT") != NULL);
    ASSERT(strstr(inc_io, "#define INT __awm_tu_INT") != NULL);
    ASSERT(strstr(inc_io, "#define LONG __awm_tu_LONG") != NULL);
    ASSERT(strstr(inc_io, "#define eof __awm_tu_eof") != NULL);
    free(out);
    out = NULL;
  }

  /* Bug 4: `FLAG(restrict)` preserved while pointer `restrict` lowers */
  {
    static const char k_rep4[] = "#define FLAG_restrict 1\n"
                                 "#define FLAG(x) (flags & FLAG_##x)\n"
                                 "int f(int flags, char * restrict p) {\n"
                                 "  (void)p;\n"
                                 "  return FLAG(restrict);\n"
                                 "}\n";
    cdd_target_msvc_profile_t profs[3];
    size_t pi;
    profs[0] = CDD_TARGET_PROFILE_MSVC_MODERN;
    profs[1] = CDD_TARGET_PROFILE_WATCOM;
    profs[2] = CDD_TARGET_PROFILE_ISO_C89;
    for (pi = 0; pi < 3; pi++) {
      cdd_transform_config_t rcfg;
      memset(&rcfg, 0, sizeof(rcfg));
      rcfg.target_profile = profs[pi];
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_rep4), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &rcfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      ASSERT(strstr(out, "FLAG(restrict)") != NULL);
      ASSERT(strstr(out, "FLAG(__restrict)") == NULL);
      if (pi == 0) {
        ASSERT(strstr(out, "char * __restrict p") != NULL);
      } else {
        ASSERT(strstr(out, "char *  p") != NULL);
      }
      free(out);
      out = NULL;
    }
  }
  PASS();
}

/**
 * @brief Verifies LLP64 `long long` & function-scoped taint, struct array
 * member `(long)d->name` / `(long)new->name` decay, `long *` pointer-slot
 * fields & locals (`toybox` `lib/args.c`), `%...l{d,u,x,X}` 64-bit format
 * upgrading (`C4477`), and OpenWatcom macro-prototype safety.
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_llp64_and_watcom_reproducers(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;

  /* Bug 5a: `long long` never corrupted to `long intptr_t` + scoped taint */
  {
    static const char k_5a[] =
        "void *objectGetVal(void *o);\n"
        "int getLongLongFromObject(void *o, long long *target) {\n"
        "  long long value;\n"
        "  value = (long)objectGetVal(o);\n"
        "  if (target) *target = value;\n"
        "  return 0;\n"
        "}\n"
        "int taintLocalOnly(void *o) {\n"
        "  long delay;\n"
        "  delay = (long)objectGetVal(o);\n"
        "  return (int)delay;\n"
        "}\n"
        "int cleanOtherFn(void) {\n"
        "  long delay = 100;\n"
        "  long value = 200;\n"
        "  return (int)(delay + value);\n"
        "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_5a), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out, "long intptr_t") == NULL);
    ASSERT(strstr(out, "long long value;") != NULL);
    ASSERT(strstr(out, "value = (intptr_t)objectGetVal(o);") != NULL);
    ASSERT(strstr(out, "intptr_t delay;") != NULL);
    ASSERT(strstr(out, "long delay = 100;") != NULL);
    ASSERT(strstr(out, "long value = 200;") != NULL);
    free(out);
    out = NULL;
  }

  /* Bug 5b: struct array member `(long)d->name` and `(long)new->name` */
  {
    static const char k_5b[] =
        "struct dirtree { char again, name[]; };\n"
        "void f(struct dirtree *d, struct dirtree *new) {\n"
        "  intptr_t a = (long)d->name;\n"
        "  intptr_t b = (long)new->name;\n"
        "  uintptr_t c = (unsigned long)d->name;\n"
        "  long sc = (long)d->again;\n"
        "  (void)a; (void)b; (void)c; (void)sc;\n"
        "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_5b), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out, "(intptr_t)d->name") != NULL);
    ASSERT(strstr(out, "(intptr_t)new->name") != NULL);
    ASSERT(strstr(out, "(uintptr_t)d->name") != NULL);
    ASSERT(strstr(out, "(long)d->again") != NULL);
    free(out);
    out = NULL;
  }

  /* Bug 5c: `toybox` `lib/args.c` `long *arg`, `union { long l; }`, `nextarg`
   */
  {
    static const char k_5c[] =
        "void free(void *);\n"
        "void llist_traverse(void *, void (*)(void *));\n"
        "struct opts { struct opts *next; long *arg; union { long l; double f; "
        "} val[3]; };\n"
        "extern union global_union this;\n"
        "void forget_arg(struct opts *opt) { if (opt->arg) "
        "llist_traverse((void *)*opt->arg, free); }\n"
        "void got(struct opts *opt, char *arg) { *(opt->arg) = (long)arg; }\n"
        "void parse(void) { long *nextarg = (long *)&this; nextarg++; }\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_5c), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out, "intptr_t *arg;") != NULL);
    ASSERT(strstr(out, "union { intptr_t l; double f; } val[3];") != NULL);
    ASSERT(strstr(out, "*(opt->arg) = (intptr_t)arg;") != NULL);
    ASSERT(strstr(out, "intptr_t *nextarg = (intptr_t *)&this;") != NULL);
    free(out);
    out = NULL;
  }

  /* Bug 5d: `C4477` `%08lx` / `%ld` / `%lu` with `intptr_t` & `size_t` */
  {
    static const char k_5d[] = "GLOBALS(\n"
                               "  intptr_t len;\n"
                               "  intptr_t linenum;\n"
                               ")\n"
                               "int printf(const char *, ...);\n"
                               "void f(char *p) {\n"
                               "  size_t filesize = 0;\n"
                               "  long loc = (long)p;\n"
                               "  printf(\"%08lx\", TT.len);\n"
                               "  printf(\"%ld\", TT.linenum);\n"
                               "  printf(\"%ld\\n\", filesize);\n"
                               "  printf(\"%lu\", loc);\n"
                               "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_5d), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out, "\"%08llx\", (unsigned long long)(TT . len)") != NULL);
    ASSERT(strstr(out, "\"%lld\", (long long)(TT . linenum)") != NULL);
    ASSERT(strstr(out, "\"%lld\\n\", (long long)(filesize)") != NULL);
    ASSERT(strstr(out, "\"%llu\", (unsigned long long)(loc)") != NULL);
    free(out);
    out = NULL;
  }

  /* Bug 5e: OpenWatcom prototype & multi-arg / `##` macro safety */
  {
    static const char k_5e[] =
        "#define pw_encrypt(a,b,c) pw_encrypt(a,b)\n"
        "#define JOIN3(a, b, c) a##_##b##_##c\n"
        "extern char *pw_encrypt(const char *a, const char *b, int c);\n"
        "int JOIN3(foo, bar, baz)(void) { return 0; }\n";
    cdd_transform_config_t wcfg;
    memset(&wcfg, 0, sizeof(wcfg));
    wcfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_5e), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &wcfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out,
                  "extern char *pw_encrypt(const char *a, const char *b, int "
                  "c);") != NULL);
    ASSERT(strstr(out, "JOIN3(foo, bar, baz)") != NULL);
    free(out);
    out = NULL;
  }

  /* Fault-injection sweep across all new passes */
#ifdef CDD_BUILD_TESTS
  {
    static const char k_fi1[] =
        "#include <windows.h>\n"
        "#define FLAG_restrict 1\n"
        "#define FLAG(x) (flags & FLAG_##x)\n"
        "#define ERROR 4\n"
        "char *strerror(int);\n"
        "void log_msg(const char *);\n"
        "enum size_spec { NO_SIZE, CHAR, SHORT };\n"
        "struct opts { long *arg; union { long l; double f; } val[2]; char "
        "name[]; };\n"
        "extern union gu this;\n";
    static const char k_fi2[] =
        "int fi_fn(struct opts *o, char * restrict p, int flags, int a) {\n"
        "  size_t sz = 0;\n"
        "  long *na = (long *)&this;\n"
        "  *(o->arg) = (long)p;\n"
        "  if (o->arg) log_msg((const char *)(void *)*o->arg);\n"
        "  if (a)\n"
        "    log_msg(strerror(flags));\n"
        "  else\n"
        "    log_msg(strerror(a));\n"
        "  printf(\"%% %*.*s %08lx %lld %hhd %zu\", 1, 1, p, sz, 1LL, 0, sz);\n"
        "  (void)na; (void)(long)o->name;\n"
        "  return FLAG(restrict) + FLAG(__restrict) + FLAG() + ERROR;\n"
        "}\n";
    char k_fi[1024];
    int fk;
    cdd_c_error_t rc;
    cdd_transform_config_t ficfg;
    CDD_SNPRINTF(k_fi, sizeof(k_fi), "%s%s", k_fi1, k_fi2);
    memset(&ficfg, 0, sizeof(ficfg));
    ficfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ficfg.with_auto_win_msvc = (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE |
                                CDD_AWM_FLAG_BSD_COMPAT);
    for (fk = 1; fk <= 3500; ++fk) {
      int rem = 0;
      tree = NULL;
      if (cdd_cst_parse(az_span_create_from_str(k_fi), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        g_cdd_step_fail = fk;
        rc = cdd_transform_msvc(tree, &ficfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
    for (fk = 1; fk <= 600; ++fk) {
      tree = NULL;
      if (cdd_cst_parse(az_span_create_from_str(k_fi), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        g_cdd_alloc_fail = fk;
        rc = cdd_transform_msvc(tree, &ficfg);
        g_cdd_alloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
    for (fk = 1; fk <= 30; ++fk) {
      tree = NULL;
      if (cdd_cst_parse(az_span_create_from_str(k_fi), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        g_gnu_replace_fail = fk;
        rc = cdd_transform_msvc(tree, &ficfg);
        g_gnu_replace_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Exercises remaining edge branches and fault-injection paths across
 * indirect calls, `safe_crt` unbraced control flow, SDK collision guards,
 * `restrict` macro-arg protection, and LLP64 widening.
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_edge_branches_and_faults(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc =
      (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE | CDD_AWM_FLAG_BSD_COMPAT);

  /* 1. `open` with CST child node, `while` / unmatched `)` before `->` */
  {
    static const char k_s1[] = "struct Ops { int (*close)(void *); };\n"
                               "struct Ops *get_ops(void *);\n"
                               "void f1(struct Ops *p, int a) {\n"
                               "  open(\"f\", O_CREAT);\n"
                               "  while (a) p->close(p);\n"
                               "  get_ops(p)->close(p);\n"
                               "}\n";
    static const char k_unbal[] =
        "void f_ub(struct Ops *p) { ) p->close(p); }\n";
    cdd_cst_node_t *call_n = NULL;
    cdd_cst_node_t *sub_n = NULL;
    cdd_token_t *tk = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_s1), &tree));
    /* Build synthetic `open("f", <node> O_CREAT)` node to hit non-token child
     */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &call_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &sub_n));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "open", &tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(call_n, tk));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_LPAREN, "(", &tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(call_n, tk));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_STRING, "\"g\"", &tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(call_n, tk));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_COMMA, ",", &tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(call_n, tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(call_n, sub_n));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "O_CREAT", &tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(call_n, tk));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_RPAREN, ")", &tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(call_n, tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, call_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out, "0666") != NULL);
    free(out);
    out = NULL;

    if (cdd_cst_parse(az_span_create_from_str(k_unbal), &tree) ==
            CDD_C_SUCCESS &&
        tree) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 2. `restrict` macro-arg variants, config profiles, and C89 alloc fail */
  {
    static const char *const k_rsnips[] = {
        "restrict",
        "int *restrict",
        "void f(void) { int x = MAC(a, restrict) + MAC(restrict, b); }",
        "void f(void) { int x = MAC(restrict *p) + MAC((1 + 2), restrict); }",
        "void f(void) { int x = sizeof(restrict) + (0, restrict); }",
        "void f(void) { ; , restrict ); }",
        "a, restrict)",
        ("#  define FLAG_restrict 1\n#  define BAD ## x\n"
         "#  define P(x) FLAG_##x\nint f(int flags) { return P() + P(1); "
         "}\nP")};
    size_t ri;
    cdd_transform_config_t rcfg;
    for (ri = 0; ri < sizeof(k_rsnips) / sizeof(k_rsnips[0]); ri++) {
      if (cdd_cst_parse(az_span_create_from_str(k_rsnips[ri]), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
    /* NULL config, `msvc_ver > 0`, `ISO_C89`, `target_c89`, plain `DEFAULT` */
    for (ri = 0; ri < 5; ri++) {
      memset(&rcfg, 0, sizeof(rcfg));
      if (ri == 1)
        rcfg.msvc_ver = 1900;
      else if (ri == 2)
        rcfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      else if (ri == 3)
        rcfg.target_c89 = 1;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str("void f(char *restrict p) {}\n"), &tree));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_transform_msvc(tree, (ri == 0) ? NULL : &rcfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
#ifdef CDD_BUILD_TESTS
    {
      int fk;
      memset(&rcfg, 0, sizeof(rcfg));
      rcfg.target_c89 = 1;
      for (fk = 1; fk <= 40; fk++) {
        cdd_c_error_t rc_c;
        tree = NULL;
        if (cdd_cst_parse(
                az_span_create_from_str("void f(char *restrict p) {}\n"),
                &tree) == CDD_C_SUCCESS &&
            tree) {
          g_cdd_alloc_fail = fk;
          rc_c = cdd_transform_msvc(tree, &rcfg);
          g_cdd_alloc_fail = 0;
          g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
          if (rc_c == CDD_C_SUCCESS)
            break;
        }
      }
    }
#endif
  }

  /* 3. Unbraced `safe_crt` control-flow edge cases (`do`, `while`, `for`, etc.)
   */
  {
    static const char *const k_sc_snips[] = {
        ("char *strerror(int); void g(const char *);\n"
         "void f(int a) {\n"
         "  do g(strerror(a)); while (0);\n"
         "  while (a) g(strerror(a));\n"
         "  for (; a; ) g(strerror(a));\n"
         "}\n"),
        "void f(int a) { if (a",
        "void f(int a) { if (a) {} else",
        "void f(int a, int b) { if (a) for (;b;) b = 0; if (a) ; }",
        "void f(int a) { if (a) } }",
        "void f(int a) { if (a) else ; }",
        "void f(int a) {\nif (a)\n#pragma x\n;\n}",
        "void f(int a, int *p) { if (a) p[0] = 1; }",
        "void f(int a) { if (a) g()); }",
        "struct S { int x; }; void f(int a) { if (a) a = ((struct S){0}).x; }",
        "void f(int a) {\nif (a) a =\n#pragma y\n1;\n}",
        ("struct M { char *(*strerror)(int); };\n"
         "void f(int a, struct M m, struct M *mp) {\n"
         "  if (a) m.strerror(a);\n"
         "  if (a) mp->strerror(a);\n"
         "}\n")};
    size_t si;
    for (si = 0; si < sizeof(k_sc_snips) / sizeof(k_sc_snips[0]); si++) {
      if (cdd_cst_parse(az_span_create_from_str(k_sc_snips[si]), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

  /* 4. SDK declaration classifier & anchor/overflow/profile edge branches */
  {
    static const char *const k_sdk_snips[] = {
        "CHAR;",
        "int CHAR",
        ("struct Box { int ERROR; int CHAR; };\n"
         "int f(struct Box b, struct Box *bp) { return b.ERROR + bp->CHAR; "
         "}\n"),
        "enum { E0 = (1, TRUE), E1 = FALSE };\n",
        "struct ERROR { int x; }; enum CHAR { EC0 };\n",
        "void f(void) { int x = ERROR { 0 }; }\n",
        "int (*LoadString)(void); int (SHORT); int *const OUT;\n",
        "*ERROR;",
        "struct { int a; } DELETE; int sz = sizeof ERROR;\n",
        "MyType *IN;\n",
        ("typedef int MyType; struct Tag { int a; };\n"
         "void f(MyType *OPTIONAL, int a, int BOOL) {\n"
         "  struct Tag *WORD = 0;\n"
         "  const MyType *DWORD = 0;\n"
         "  int y = a * BOOL;\n"
         "  (void)OPTIONAL; (void)WORD; (void)DWORD; (void)y;\n"
         "}\n"),
        ("#define X\n#  define CHAR 1\n#define ERROR 1\n"
         "int use_e = ERROR; int use_c = CHAR; typedef int CHAR;\n"),
        "({ int x; });\n",
        ("typedef int (*my_fp_t)(int);\n"
         "void f(void) { typedef void *my_fp_t; }\n")};
    size_t di;
    cdd_transform_config_t dcfg;
    for (di = 0; di < sizeof(k_sdk_snips) / sizeof(k_sdk_snips[0]); di++) {
      if (cdd_cst_parse(az_span_create_from_str(k_sdk_snips[di]), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
    /* `MSVC_LEGACY` profile and `DEFAULT` profile auto-enabled by `<windows.h>`
     */
    memset(&dcfg, 0, sizeof(dcfg));
    dcfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("enum { CHAR };\n"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &dcfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    memset(&dcfg, 0, sizeof(dcfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#include <windows.h>\nenum { CHAR };\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &dcfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Zero-length token at `top_stmt_tok` (`restrict` stripped in C89 + AWM) */
    memset(&dcfg, 0, sizeof(dcfg));
    dcfg.target_c89 = 1;
    dcfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("restrict int CHAR;\n"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &dcfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("restrict int ERROR;\n"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &dcfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* `tdbuf` 512-byte anchor guard & >16 function typedefs */
    {
      char big_td[1400];
      size_t p = 0;
      int ti;
      memset(big_td, 'A', 470);
      memcpy(big_td + 470, " CHAR;\n", 8);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(big_td), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      for (ti = 0; ti < 18; ti++) {
        p += (size_t)CDD_SNPRINTF(big_td + p, sizeof(big_td) - p,
                                  "typedef int (*fp_%d)(int);\n", ti);
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(big_td), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 5. LLP64 widening, printf format matrix, capacities, and shadowing */
  {
    static const char k_ll1[] =
        "long valu;\n"
        "long g_sh;\n"
        "long g_unsh;\n"
        "GLOBALS(\n"
        "  int gi;\n"
        "  intptr_t gl;\n"
        ")\n"
        "union TopU { unsigned long u; double d; };\n"
        "struct { long anon_f; } anon_s;\n"
        "struct ArrS {\n"
        "  char fixed[16];\n"
        "  int other;\n"
        "  long long ll; /* pointer */\n"
        "  long very_long_field_name_exceeding_forty_eight_chars_12345; /* "
        "pointer */\n"
        "};\n";
    static const char k_ll2[] =
        "struct MixS { long *p; long long ll; long : 4; unsigned long *up; };\n"
        "struct MixS *get_ms(struct MixS *m) { return m; }\n"
        "void f_sh(void) { long g_sh; auto long v2; g_sh = (long)\"a\"; v2 = "
        "(long)\"a\"; valu = (long)\"a\"; }\n"
        "void f_un(void) { int z = 0; (void)z; g_unsh = (long)\"b\"; }\n";
    static const char k_ll3[] =
        "void f_ll(char *p, struct ArrS *new, struct MixS *ms, union TopU *u) "
        "{\n"
        "  char loc_arr[8];\n"
        "  unsigned long *ulp = (unsigned long *)&anon_s;\n"
        "  long *lp = 0;\n"
        "  long lval = (long)\"c\";\n"
        "  long arr_l[2];\n"
        "  size_t sz = 0;\n"
        "  size_t *szp = &sz;\n"
        "  (void)(long *)p; (void)((long *)&anon_s); (void)ulp; (void)lval;\n"
        "  (void)(long)loc_arr; (void)(long)new->other; "
        "(void)(long)new->fixed;\n";
    static const char k_ll4[] =
        "  u->u = (unsigned long)\"c\"; anon_s.anon_f = (long)\"d\";\n"
        "  *(get_ms(ms)->p) = (long)\"e\"; *(ms->up) = (unsigned long)\"f\";\n"
        "  (anon_s.anon_f) = (long)\"g\"; arr_l[0] = (long)\"h\";\n"
        "  (void)(void *)anon_s.anon_f; (void)(void *)*lp;\n"
        "  printf(\"%ld %ld\", TT.gi, TT.missing);\n"
        "  printf(\"%ld %ld %ld %lx\", g_unsh, anon_s.anon_f, new->other, "
        "szp);\n"
        "  snprintf(loc_arr, sizeof(loc_arr), \"%ld\", sz);\n"
        "  printf(\"%% %-+ #0*.*lld %2.3hhd %zd %lx %li %s\", 1, 2, 0LL, 0, "
        "sz, sz, sz, \"k\");\n"
        "}\n";
    char k_ll_all[2600];
    ASSERT(CDD_SNPRINTF(k_ll_all, sizeof(k_ll_all), "%s%s%s%s", k_ll1, k_ll2,
                        k_ll3, k_ll4) > 0);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_ll_all), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    /* File-scope `g_sh` was shadowed in `f_sh` so stays `long g_sh;`, while
       unshadowed `g_unsh` widens to `intptr_t g_unsh;`! */
    ASSERT(strstr(out, "long g_sh;") != NULL);
    ASSERT(strstr(out, "intptr_t g_unsh;") != NULL);
    ASSERT(strstr(out, "uintptr_t u;") != NULL);
    free(out);
    out = NULL;
  }

  /* 6. Capacity limits (65 functions, 26 tainted fields, 34 array/ptr fields)
        and malformed printf / EOF `(void *)*` tokens */
  {
    char cap_buf[3600];
    size_t cp = 0;
    int ci;
    static const char *const k_pf_edges[] = {
        "\"%ld\", x", "\"a\", \"%ld\", x",
        "void f(size_t x) { ; \"%ld\", x; not_pr(\"%ld\", x); }",
        ("void f(size_t *a) { printf(\"%ld\", a[0]); printf(\"%ld\", ); "
         "printf(\"%\", a[0]); }"),
        ") void f(void) { (void *)*"};
    for (ci = 0; ci < 5; ci++) {
      if (cdd_cst_parse(az_span_create_from_str(k_pf_edges[ci]), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
    /* >200-char format string */
    cp = (size_t)CDD_SNPRINTF(cap_buf, sizeof(cap_buf),
                              "void f(size_t s) { printf(\"");
    memset(cap_buf + cp, 'x', 205);
    cp += 205;
    cp += (size_t)CDD_SNPRINTF(cap_buf + cp, sizeof(cap_buf) - cp,
                               "%%ld\", s); }\n");
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(cap_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* 65 functions + 26 tainted struct fields + 34 pointer struct fields */
    cp = (size_t)CDD_SNPRINTF(cap_buf, sizeof(cap_buf), "struct BigF {");
    for (ci = 0; ci < 26; ci++) {
      cp += (size_t)CDD_SNPRINTF(cap_buf + cp, sizeof(cap_buf) - cp,
                                 " long f%d;", ci);
    }
    for (ci = 0; ci < 34; ci++) {
      cp += (size_t)CDD_SNPRINTF(cap_buf + cp, sizeof(cap_buf) - cp,
                                 " char *p%d;", ci);
    }
    cp += (size_t)CDD_SNPRINTF(
        cap_buf + cp, sizeof(cap_buf) - cp,
        " char *very_long_ptr_field_name_exceeding_forty_eight_chars_12345; "
        "};\n");
    for (ci = 0; ci < 65; ci++) {
      cp += (size_t)CDD_SNPRINTF(cap_buf + cp, sizeof(cap_buf) - cp,
                                 "void fn_%d(void) {}\n", ci);
    }
    cp += (size_t)CDD_SNPRINTF(
        cap_buf + cp, sizeof(cap_buf) - cp,
        "void use_bf(struct BigF *b, void *p) { b->f0 = (long)p;");
    for (ci = 0; ci < 26; ci++) {
      cp += (size_t)CDD_SNPRINTF(cap_buf + cp, sizeof(cap_buf) - cp,
                                 " b->f%d = (long)p;", ci);
    }
    cp += (size_t)CDD_SNPRINTF(cap_buf + cp, sizeof(cap_buf) - cp, " }\n");
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(cap_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 7. Step-failure sweep across newly added helper call sites */
#ifdef CDD_BUILD_TESTS
  {
    static const char k_sfi1[] = "typedef int MyType; struct Tag { int x; };\n"
                                 "struct Ops { int (*close)(void *); };\n"
                                 "struct Ops *get_ops(void *);\n"
                                 "union U { unsigned long u; double d; };\n"
                                 "struct ERROR { int a; }; enum CHAR { EC0 };\n"
                                 "int *const OUT;\n";
    static const char k_sfi2[] =
        "void f_sfi(MyType *IN, struct Ops *p, union U *u, int c) {\n"
        "  struct Tag *DELETE = 0;\n"
        "  const MyType *OPTIONAL = 0;\n"
        "  long v1 = 0, v2 = 0;\n"
        "  get_ops(p)->close(p);\n"
        "  u->u = (unsigned long)\"x\";\n"
        "  (void)(void *)v1;\n"
        "  (void)(c ? (uintptr_t)\"x\" : v2);\n"
        "  (void)DELETE; (void)OPTIONAL;\n"
        "}\n";
    char k_sfi[1024];
    int fk;
    CDD_SNPRINTF(k_sfi, sizeof(k_sfi), "%s%s", k_sfi1, k_sfi2);
    for (fk = 1; fk <= 2000; ++fk) {
      int rem = 0;
      cdd_c_error_t rc_s;
      tree = NULL;
      if (cdd_cst_parse(az_span_create_from_str(k_sfi), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        g_cdd_step_fail = fk;
        rc_s = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc_s == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
    for (fk = 1; fk <= 400; ++fk) {
      cdd_c_error_t rc_a;
      tree = NULL;
      if (cdd_cst_parse(az_span_create_from_str(k_sfi), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        g_cdd_alloc_fail = fk;
        rc_a = cdd_transform_msvc(tree, &cfg);
        g_cdd_alloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc_a == CDD_C_SUCCESS)
          break;
      }
    }
  }
#endif

  /* 8. Final micro-branch completion across parser-valid token patterns */
  {
    static const char *const k_final_snips[] = {
        "while (p)->close(p);",
        ")->close(0);",
        "(restrict)",
        "(a, restrict)",
        "{ , restrict }",
        "{ , restrict ) }",
        "{ } , restrict )",
        ("#define FLAG_restrict 1\n"
         "#define AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA(x) "
         "FLAG_##x\n"
         "#define PM(x) FLAG_##x\n"
         "void f(char *__restrict p) { int x = PM + 1; (void)p; (void)x; }\n"),
        "else",
        "if (a) x",
        "void f(int a) { if (a) }",
        "if (a) @;",
        "void f(int a) { if (a) x }",
        "if (a) x @;",
        "int f(struct Box b, struct Box *bp) { return b.DELETE + bp->SHORT; }",
        "int OUT[2]; struct BF { int IN : 1; };",
        "CHAR)",
        "(CHAR)",
        "int + *CHAR)",
        "void f(int a) { g(a, OUT); }",
        "int A = 1, LoadString(void);",
        "struct { int a; } LoadString(void);",
        "struct { int a; } SHORT;",
        ("typedef int MyType;\n"
         "#pragma x\n"
         "MyType *eof;\n"
         "@ MyType *WORD;\n"
         "void f(int a, MyType *INT) {\n"
         "  MyType *HFILE;\n"
         "  int z = 0;\n"
         "  MyType *BYTE;\n"
         "  { int w = 0; (void)w; } MyType *LONG;\n"
         "  (void)a; (void)INT; (void)HFILE; (void)z; (void)BYTE; (void)LONG;\n"
         "}\n"),
        ("GLOBALS(int gi; intptr_t gl;)\n"
         "long g_unsh;\n"
         "int g_same;\n"
         "struct S1 { long anon_f; } s1;\n"
         "struct S2 { int anon_x; } s2;\n"
         "void f(size_t sz) {\n"
         "  g_unsh = (long)\"a\"; s1.anon_f = (long)\"b\";\n"
         "  printf(\"%ld\", TT + 1);\n"
         "  printf(\"%ld\", TT.0);\n"
         "  printf(\"%ld\", TT.gx);\n"
         "  printf(\"%ld\", g_same);\n"
         "  printf(\"%ld\", s2.anon_x);\n"
         "  printf(\"%ld\", int);\n"
         "  printf(\"%hd %lf\", 1, 1.0);\n"
         "  printf(\"%ld %ld\", sz);\n"
         "  printf(\"a%\", 1);\n"
         "  printf(\"%d\", 1);\n"
         "  printf(\"%ld\", 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18);\n"
         "}\n"),
        "(\"%ld\", x)",
        "(fn)(\"%ld\", x); pr(\"%ld\", x);",
        "{ \"%ld\", x }",
        "{ {} \"%ld\", x }",
        "1 + \"%ld\", x",
        "printf(\"%ld\", x]);",
        "printf(\"%ld\", , x);",
        "struct StarAnon { int *; }; struct Unbr { char a[ ; int : 4; };",
        "#\tdefine TAB_M 1\nint tab_v;\n",
        "(long *)&x;",
        "(long + 1); (unsigned long + 1); (unsigned long **)&x;",
        ("void f(long **q, long *foo, int x) { void *y = (long *)foo; q[0] = "
         "(long *)&x; (void)y; }"),
        ") = (long)\"x\";",
        "(a) = (long)\"x\";",
        "(void *)*",
        ("struct BadS { long * };\n"
         "struct BadS2 { long *0; volatile long vf; };\n"
         "struct Opt2 { long *p1; long *p2; long top_l; union { long sub_l; } "
         "u; };\n"
         "void f(struct BadS2 *b2, struct Opt2 *o) {\n"
         "  b2->vf = (long)\"a\";\n"
         "  *(o->p1) = (long)\"b\";\n"
         "  *(o->p2) = (long)\"c\";\n"
         "}\n"),
        ("typedef int g_ret;\n"
         "long g_ret;\n"
         "long g_shs;\n"
         "long g_shi;\n"
         "g_ret fn_r(void) { g_ret = (long)\"a\"; return 0; }\n"
         "void fn_s(char *g_shs) { g_shs = (char *)(long)\"b\"; (void)g_shs; "
         "}\n"
         "void fn_i(int g_shi) { g_shi = (int)(long)\"c\"; (void)g_shi; }\n")};
    size_t fi;
    cdd_transform_config_t lcfg;
    for (fi = 0; fi < sizeof(k_final_snips) / sizeof(k_final_snips[0]); fi++) {
      tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_final_snips[fi]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* `MSVC_LEGACY` without `with_awm` on `typedef` + >128-char `#include` */
    memset(&lcfg, 0, sizeof(lcfg));
    lcfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("typedef int foo_t;\n"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &lcfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    {
      char long_inc[200];
      memset(&lcfg, 0, sizeof(lcfg));
      memcpy(long_inc, "#include \"", 10);
      memset(long_inc + 10, 'h', 135);
      memcpy(long_inc + 145, ".h\"\nint x;\n", 12);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(long_inc), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &lcfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Defensive `rb_idx == size` guard when a second struct's `}` is mutated */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "struct A { long f; }; void g(struct A *a) { "
                                "a->f = (long)\"x\"; } struct B { int y; }"),
                            &tree));
    ASSERT(tree->base_tokens != NULL && tree->base_tokens->size > 0);
    tree->base_tokens->tokens[tree->base_tokens->size - 1].kind =
        CDD_TOKEN_SEMICOLON;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Cover tab-#define with '_' paste macro, file-scope tainted var in printf,
       EOF (long *) cast, non-identifier after ->, and EOF struct after taint */
    {
      static const char *const k_rem_msvc[] = {
          "#define HAS_R _restrict\n#\tdefine\tP_MAC(x) a##x\nint P_MAC(1);\n"
          "long g_tv; void *g_vp = (void *)g_tv;\n"
          "void f1(long lv1) { (void)sizeof((void *)lv1); }\n"
          "void f2(long lv2) { printf(\"%ld %ld\", lv2, g_tv); }\n",
          "struct S { long f; };\n"
          "void f_taint_eof(struct S *s, void *p) {\n"
          "  s->f = (long)p;\n"
          "  (void)sizeof((void *)s->class);\n"
          "}\nstruct"};
      size_t ri;
      for (ri = 0; ri < sizeof(k_rem_msvc) / sizeof(k_rem_msvc[0]); ri++) {
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_rem_msvc[ri]), &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

  PASS();
}

/**
 * @brief Covers Wave 02 `#ifdef __linux__ ... #else #error` Windows/DOS
 * widening, `new->name` pointer heuristic, address-taken `(void *)k` cast,
 * `%%` printf skip before `TT.fld`, and GCC self-initialization `x = x`
 * lowering.
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_wave02_linux_error_guards_and_taint(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  static const char k_ms_w02_a[] = "# \tifdef __linux__  \r\n"
                                   "int g_lin1;\n"
                                   "#else\n"
                                   "#error linux only\n"
                                   "#endif\n"
                                   "#if 0\n"
                                   "int g_z0;\n"
                                   "#elif defined(__GNUC__)\n"
                                   "int g_gnuc1;\n"
                                   "#else\n"
                                   "#  \terror\n"
                                   "#endif\n"
                                   "#ifdef __linux__\n"
                                   "int g_lin2;\n"
                                   "#elif defined(_WIN32)\n"
                                   "int g_win2;\n"
                                   "#else\n"
                                   "#error unsupported\n"
                                   "#endif\n";
  static const char k_ms_w02_b[] =
      "#if !defined(__linux__) && !defined(__GNUC__)\n"
      "int g_not_lg;\n"
      "#elif !defined(__linux__)\n"
      "int g_not_l;\n"
      "#else\n"
      "#error_not_directive\n"
      "#endif\n"
      "GLOBALS(long gi;)\n"
      "struct NewS { int name; };\n"
      "struct SelfS { int a; };\n"
      "union SelfU { int b; };\n";
  static const char k_ms_w02_c[] =
      "void f_w02(struct NewS *new) {\n"
      "  int a = a, b = b;\n"
      "  struct SelfS ss = ss;\n"
      "  union SelfU su = su;\n"
      "  long othr_k = 0;\n"
      "  long *po = &othr_k;\n"
      "  long addr_k = 0;\n"
      "  long *pk = &addr_k;\n"
      "  void *vk = (void *)addr_k;\n"
      "  long np = (long)new->name;\n"
      "  printf(\"%%%% %ld\", TT.gi);\n"
      "  (void)a; (void)b; (void)ss; (void)su; (void)po; (void)pk; (void)vk; "
      "(void)np;\n"
      "}\n";
  char k_ms_w02[1200];

  CDD_SNPRINTF(k_ms_w02, sizeof(k_ms_w02), "%s%s%s", k_ms_w02_a, k_ms_w02_b,
               k_ms_w02_c);
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc =
      (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE | CDD_AWM_FLAG_BSD_COMPAT);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_ms_w02), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(out != NULL);
  ASSERT(strstr(out, "#if defined(__linux__) || defined(_WIN32)") != NULL);
  ASSERT(strstr(out, "#elif defined(__GNUC__) || defined(_WIN32)") != NULL);
  ASSERT(strstr(out, "(void *)(intptr_t)") != NULL);
  ASSERT(strstr(out, "int a = 0, b = 0;") != NULL);
  ASSERT(strstr(out, "struct SelfS ss = {0};") != NULL);
  ASSERT(strstr(out, "union SelfU su = {0};") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 160; fk++) {
      cdd_c_error_t mrc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_ms_w02), &tree));
      g_cdd_alloc_fail = fk;
      mrc = cdd_transform_msvc(tree, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (mrc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 260; fk++) {
      cdd_c_error_t mrc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_ms_w02), &tree));
      g_cdd_step_fail = fk;
      mrc = cdd_transform_msvc(tree, &cfg);
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (mrc == CDD_C_SUCCESS)
        break;
    }
  }
#endif
  {
    static const char k_ms_a[] =
        "#elif 1\n#else\n#endif\n"
        "#if defined(OTHER)\nint g0;\n#elif defined(_MSC_VER)\nint "
        "g1;\n#endif\n"
        "#if defined(OTHER)\nint g2;\n#elif defined(__WATCOMC__)\nint "
        "g3;\n#endif\n"
        "#if defined(OTHER)\nint g4;\n#elif defined(__GNUC__)\nint g5;\n"
        "#elif defined(__linux__)\nint g5b;\n#else\n#\terror nope\n#endif\n"
        "#if defined(OTHER)\nint g6;\n#elif !defined(__GNUC__)\nint "
        "g7;\n#endif\n";
    static const char k_ms_b[] =
        "#\tifdef\t__linux__ \t\r\nint g8;\n#else\n#error\n#endif\n"
        "#ifdef __linux__\nint g9;\n#else\n#error2\n#endif\n"
        "#ifdef __linux__\nint g10;\n#else\n#error_x\n#endif\n"
        "#ifdef __linux__\nint g11;\n#else\n#pragma ok\n#endif\n"
        "#ifdef __linux__\nint g11b;\n#else\nint g11c;\n#endif\n"
        "#ifdef __linux__\nint g11d;\n#else\n#warning hi\n#endif\n"
        "#ifdef __linux__\nint g11e;\n#else\n@\n#endif\n"
        "#ifdef __linux__\nint g11f;\n#else\n#err_sp\n#endif\n"
        "#ifdef(__linux__)\nint g11g;\n#else\n#error p\n#endif\n"
        "#if defined(__linux__)\nint g12;\n#else\n#error nope\n#endif\n";
    static const char k_ms_b2[] =
        "#ifdef __linux__\nint g11s;\n#else\n#er\n#endif\n"
        "int g_pre_rb;\n"
        "typedef int my_td_p;\n"
        "struct UnkRec;\n"
        "struct RecN { char name[8]; int ab; int namx; };\n"
        "union UInit { int v; };\n"
        "struct TT_t { long x; } TT;\n";
    static const char k_ms_c1[] =
        "long f_ms_ext(struct RecN *new, struct UnkRec *old, struct RecN vrec)"
        " {\n"
        "  int a = a, b = b;\n"
        "  int *px = px;\n"
        "  int ax = ax + 1;\n"
        "  char carr[4];\n"
        "  my_td_p tv1 = tv1;\n"
        "  const my_td_p tv2 = tv2;\n"
        "  int iv = 1, i2 = 2;\n"
        "  long lv = 1, l2 = 2;\n"
        "  void *vp = (void *)lv;\n"
        "  union UInit u = u;\n";
    static const char k_ms_c2[] =
        "  a = a;\n"
        "  (void)&i2; (void)&iv; (void)&l2; (void)&lv;\n"
        "  vp = (void *)iv;\n"
        "  printf(\"100%%%%\");\n"
        "  printf(\"%%%% %08lx\", TT.x, a + b + ax + (px != 0) + tv1 + tv2);\n"
        "  printf(\"%lx\", TT.x);\n"
        "  printf(\"%ld\", TT.x);\n"
        "  printf(\"%lx\", TT.x + 1);\n"
        "  return (long)my_td_p + (long)carr + (long)vrec.name + u.v + "
        "(vp != 0) + (long)new->name + (long)new->ab + (long)new->namx + "
        "(long)old->name;\n"
        "}\n"
        "#ifdef __linux__\n#else";
    char ms_all[4096];
    size_t mp = 0;
    int ni;
    for (ni = 0; ni < 66; ni++) {
      mp += (size_t)CDD_SNPRINTF(ms_all + mp, sizeof(ms_all) - mp,
                                 "#ifdef N%d\n", ni);
    }
    mp += (size_t)CDD_SNPRINTF(ms_all + mp, sizeof(ms_all) - mp,
                               "#elif 1\n#else\n");
    for (ni = 0; ni < 66; ni++) {
      mp += (size_t)CDD_SNPRINTF(ms_all + mp, sizeof(ms_all) - mp, "#endif\n");
    }
    mp += (size_t)CDD_SNPRINTF(ms_all + mp, sizeof(ms_all) - mp,
                               "#if defined(__linux__)");
    for (ni = 0; ni < 45; ni++) {
      mp += (size_t)CDD_SNPRINTF(ms_all + mp, sizeof(ms_all) - mp,
                                 " || defined(PAD_%d)", ni);
    }
    mp += (size_t)CDD_SNPRINTF(ms_all + mp, sizeof(ms_all) - mp,
                               "\nint gl;\n#else\n#error big\n#endif\n"
                               "%s%s%s%s%s",
                               k_ms_a, k_ms_b, k_ms_b2, k_ms_c1, k_ms_c2);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ms_all), &tree));
    {
      size_t rbi;
      for (rbi = 0; rbi < tree->base_tokens->size; rbi++) {
        if (tree->base_tokens->tokens[rbi].length == 8 &&
            memcmp(tree->base_tokens->tokens[rbi].start, "g_pre_rb", 8) == 0) {
          tree->base_tokens->tokens[rbi].kind = CDD_TOKEN_RBRACE;
        } else if (tree->base_tokens->tokens[rbi].length == 7 &&
                   memcmp(tree->base_tokens->tokens[rbi].start, "#err_sp", 7) ==
                       0) {
          tree->base_tokens->tokens[rbi].start = (const uint8_t *)"#     ";
          tree->base_tokens->tokens[rbi].length = 6;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(
            az_span_create_from_str("void g_t(void) { int tx = tx; }"), &tree));
    tree->base_tokens->size -= 2;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    tree->base_tokens->size += 2;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }
  PASS();
}

/**
 * @brief Test suite for MSVC port transformer.
 */
SUITE(transformer_msvc_port_suite) {
  RUN_TEST(test_cdd_transform_msvc);
  RUN_TEST(test_cdd_transform_msvc_context);
  RUN_TEST(test_cdd_transform_msvc_builder_fails);
  RUN_TEST(test_cdd_transform_msvc_auto_win_and_arity);
  RUN_TEST(test_cdd_transform_msvc_llp64_bsd_and_sdk_hygiene);
  RUN_TEST(test_cdd_transform_msvc_toybox_bsd_and_sdk_guards);
  RUN_TEST(test_cdd_transform_msvc_branch_completion);
  RUN_TEST(test_msvc_port_indirect_calls_and_strerror_bracing);
  RUN_TEST(test_msvc_port_sdk_collisions_and_restrict);
  RUN_TEST(test_msvc_port_llp64_and_watcom_reproducers);
  RUN_TEST(test_msvc_port_edge_branches_and_faults);
  RUN_TEST(test_msvc_port_wave02_linux_error_guards_and_taint);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_MSVC_PORT_H */
