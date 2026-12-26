/**
 * @file test_msvc_port.h
 * @brief Unit tests for MSVC port transformer.
 */

#ifndef TEST_CDD_TRANSFORM_MSVC_PORT_H
#define TEST_CDD_TRANSFORM_MSVC_PORT_H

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

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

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
      int rem;
      g_cdd_last_alloc_err =
          cdd_cst_parse(az_span_create_from_str(code), &tree);
      g_cdd_alloc_fail = fail_idx;
      g_cdd_last_alloc_err = cdd_transform_msvc(tree, &config);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      tree = NULL;
      if (rem > 0)
        break;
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
        CDD_STEP_FAIL_BEGIN(step);
        s_rc = cdd_transform_msvc(tree, &cfg_extra);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
        if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
          CDD_STEP_FAIL_BEGIN(0);
          break;
        }
        CDD_STEP_FAIL_BEGIN(0);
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
        CDD_STEP_FAIL_BEGIN(step);
        s_rc = cdd_transform_msvc(tree, &cfg_extra);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
        if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
          CDD_STEP_FAIL_BEGIN(0);
          break;
        }
        CDD_STEP_FAIL_BEGIN(0);
      }
      cfg_extra.with_auto_win_msvc = 1;
      for (step = 1; step <= 40; ++step) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(""), &tree));
        CDD_STEP_FAIL_BEGIN(step);
        s_rc = cdd_transform_msvc(tree, &cfg_extra);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        tree = NULL;
        if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
          CDD_STEP_FAIL_BEGIN(0);
          break;
        }
        CDD_STEP_FAIL_BEGIN(0);
      }
    }
#endif
  }

  g_fail_io_after = -1;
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
          CDD_STEP_FAIL_BEGIN(fk);
          rc = cdd_transform_msvc(tree, &cfg);
          rem_s = g_cdd_step_fail;
          CDD_STEP_FAIL_BEGIN(0);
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
        CDD_STEP_FAIL_BEGIN(fk);
        rc = cdd_transform_msvc(tree, &cfg);
        CDD_STEP_FAIL_BEGIN(0);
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

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_MSVC_PORT_H */
