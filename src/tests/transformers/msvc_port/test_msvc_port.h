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
    ASSERT(strstr(out, "#define __AWM_FMT64_DEFINED") != NULL);
    ASSERT(strstr(out, "\"%08\" __AWM_PRIx64, (__awm_u64_t)(TT . len)") !=
           NULL);
    ASSERT(strstr(out, "\"%\" __AWM_PRId64, (__awm_i64_t)(TT . linenum)") !=
           NULL);
    ASSERT(strstr(out, "\"%\" __AWM_PRId64 \"\\n\", (__awm_i64_t)(filesize)") !=
           NULL);
    ASSERT(strstr(out, "\"%\" __AWM_PRIu64, (__awm_u64_t)(loc)") != NULL);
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
    for (fk = 1; fk <= 5000; ++fk) {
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
 * @brief Verifies Workstream 1 (`3.5`) dynamic heap scaling of per-TU analysis
 * tables in `msvc_port.c` (`fn_ranges` > 64, `tt_fields` > 32,
 * `arr_or_ptr_fields` > 32, `fn_td_names` > 16, `tainted_vars` > 24,
 * `tainted_flds` > 24) and OOM / `g_cdd_step_fail` error percolation.
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_dynamic_table_scaling_and_oom(void) {
  char *big_tu = NULL;
  size_t cap = 32768;
  size_t pos = 0;
  int idx;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  big_tu = (char *)malloc(cap);
  ASSERT(big_tu != NULL);

  /* 1. 20 function-pointer typedefs + void* fallback shims (> 16) */
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "#ifdef HAVE_FP\n");
  for (idx = 0; idx < 20; idx++) {
    pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos,
                                "typedef int (*dyn_fp_%d)(int);\n", idx);
  }
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "#else\n");
  for (idx = 0; idx < 20; idx++) {
    pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos,
                                "typedef void *dyn_fp_%d;\n", idx);
  }
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "#endif\n");

  /* 2. 36 `GLOBALS(...)` fields (> 32) */
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "GLOBALS(\n");
  for (idx = 0; idx < 36; idx++) {
    pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "  char *tt_p_%d;\n",
                                idx);
  }
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, ")\n");

  /* 3. 36 struct array/pointer fields (> 32) + 30 tainted `long` fields (> 24)
   */
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "struct DynRec {\n");
  for (idx = 0; idx < 36; idx++) {
    pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "  char ap_%d[4];\n",
                                idx);
  }
  for (idx = 0; idx < 30; idx++) {
    pos +=
        (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "  long tf_%d;\n", idx);
  }
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "};\n");

  /* File-scope `long local_p;` that MUST NOT be widened when `fn_70` taints its
     own local `long local_p` (proving `fn_ranges` did not overflow to `fn_id ==
     0` past 64 functions!). */
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "long g_untainted_p;\n");

  /* 4. 72 top-level functions (> 64) + 30 tainted variables (> 24) */
  for (idx = 0; idx < 70; idx++) {
    pos +=
        (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos,
                             "int fn_pad_%d(void) { return %d; }\n", idx, idx);
  }
  pos += (size_t)CDD_SNPRINTF(
      big_tu + pos, cap - pos,
      "long fn_70(struct DynRec *r, struct UnresolvedDyn *u) {\n");
  for (idx = 0; idx < 30; idx++) {
    pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos,
                                "  long tv_%d = (long)\"s\";\n"
                                "  r->tf_%d = (long)\"p\";\n",
                                idx, idx);
  }
  pos += (size_t)CDD_SNPRINTF(
      big_tu + pos, cap - pos,
      "  long g_untainted_p = (long)TT.tt_p_35 + (long)u->ap_35;\n"
      "  return tv_29 + r->tf_29 + g_untainted_p;\n"
      "}\n"
      "int fn_71(void) { return 71; }\n");

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc =
      (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE | CDD_AWM_FLAG_BSD_COMPAT);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(big_tu), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(out != NULL);
  ASSERT(strstr(out, "typedef void (*dyn_fp_19)(void);") != NULL);
  ASSERT(strstr(out, "intptr_t tf_29;") != NULL);
  ASSERT(strstr(out, "intptr_t tv_29 = (intptr_t)\"s\";") != NULL);
  ASSERT(strstr(out, "(intptr_t)TT.tt_p_35") != NULL);
  ASSERT(strstr(out, "(intptr_t)u->ap_35") != NULL);
  /* File-scope `long g_untainted_p;` stays `long` while `fn_70`'s local widens
     and alpha-renames to avoid C4459 global shadowing! */
  ASSERT(strstr(out, "long g_untainted_p;") != NULL);
  ASSERT(strstr(out, "intptr_t g_untainted_p__cdd_shadow_1 =") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;
  free(big_tu);
  big_tu = NULL;

#ifdef CDD_BUILD_TESTS
  /* Compact 10-element scaling TU (`0 -> 8 -> 16` realloc) for fast OOM and
     `g_cdd_step_fail` sweeps across every `msvc_vec_ensure_cap` call site. */
  {
    char med_tu[4096];
    size_t mp = 0;
    int fk;
    mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp, "#ifdef H\n");
    for (idx = 0; idx < 9; idx++) {
      mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp,
                                 "typedef int (*mfp_%d)(int);\n", idx);
    }
    mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp,
                               "#else\ntypedef void *mfp_8;\n#endif\nGLOBALS(");
    for (idx = 0; idx < 9; idx++) {
      mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp,
                                 "char *mp_%d;", idx);
    }
    mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp,
                               ")\nstruct MS {");
    for (idx = 0; idx < 9; idx++) {
      mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp,
                                 "char a_%d[2]; long f_%d;", idx, idx);
    }
    mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp, "};\n");
    for (idx = 0; idx < 9; idx++) {
      mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp,
                                 "int mf_%d(struct MS *s) { long v_%d = "
                                 "(long)\"x\"; s->f_%d = (long)\"y\"; "
                                 "return (int)(v_%d + s->f_%d); }\n",
                                 idx, idx, idx, idx, idx);
    }
    for (fk = 1; fk <= 40; fk++) {
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(med_tu), &tree));
      g_gnu_malloc_fail = fk;
      mrc = cdd_transform_msvc(tree, &cfg);
      g_gnu_malloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 500; fk++) {
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(med_tu), &tree));
      g_cdd_step_fail = fk;
      mrc = cdd_transform_msvc(tree, &cfg);
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS)
        break;
    }
  }
#endif
  PASS();
}

/**
 * @brief Verifies `restrict`, `__restrict`, and `__restrict__` lowering and
 * macro-argument preservation across MSVC and C89/Watcom profiles (`5.7`).
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_ws3_restrict_spellings(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  static const char k_src[] =
      "#define KEEP_R(x) int x##_ok;\n"
      "KEEP_R(__restrict__)\n"
      "void f_r(char *restrict a, char *__restrict b, char *__restrict__ c);\n";

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "char *__restrict a") != NULL);
  ASSERT(strstr(out, "char *__restrict b") != NULL);
  ASSERT(strstr(out, "char *__restrict c") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "char * a") != NULL);
  ASSERT(strstr(out, "char * b") != NULL);
  ASSERT(strstr(out, "char * c") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 60; fk++) {
      cdd_c_error_t mrc;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_src), &tree));
      g_cdd_step_fail = fk;
      mrc = cdd_transform_msvc(tree, &cfg);
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 60; fk++) {
      cdd_c_error_t mrc;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_src), &tree));
      g_cdd_step_fail = fk;
      mrc = cdd_transform_msvc(tree, &cfg);
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS)
        break;
    }
  }
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 5 (`7.1`) block-scoped `(fn_id, blk_start,
 * blk_end)` LLP64 `long` taint analysis, `brace_depth == 0` global guard,
 * `#ifdef`/`#else`/`#endif` brace balancing, multi-line/comment `long long`
 * protection, ISO C `long` specifier orders, `&<var>` `C4133` widening
 * prohibition, and TU-local `static` `[unsigned] long *` simultaneous widening.
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_ws5_7_1_scoped_and_addr_taint(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  static const char k_p1a[] =
      "typedef long *MyLongPtrTd;\n"
      "typedef int CustomIntTd;\n"
      "int printf(const char *, ...);\n"
      "int getRangeLongFromObjectOrReply(void *, void *, long, long, long *,"
      " const char *);\n"
      "void ext_ulong_out(unsigned long *);\n";
  static const char k_p1b[] =
      "static int grab_ptr_slot(void *o, long *out_slot);\n"
      "static int grab_uptr_slot(void *o, unsigned long *u_slot);\n"
      "static int rej_fwd_static(void *o, long *out_slot);\n"
      "static int rej_mixed_static(void *o, long *out_slot);\n"
      "static int grab_ptr_slot(void *o, long *out_slot) {\n"
      "  if (out_slot) *out_slot = (long)o;\n"
      "  return 1;\n"
      "}\n";
  static const char k_p2[] =
      "static int grab_uptr_slot(void *o, unsigned long *u_slot) {\n"
      "  if (u_slot) *u_slot = 0;\n"
      "  return (o != 0);\n"
      "}\n"
      "static int rej_fwd_static(void *o, long *out_slot) {\n"
      "  getRangeLongFromObjectOrReply(o, o, 0, 1, out_slot, 0);\n"
      "  return 0;\n"
      "}\n"
      "static int rej_mixed_static(void *o, long *out_slot) {\n"
      "  if (out_slot) *out_slot = (long)o;\n"
      "  return 0;\n"
      "}\n";
  static const char k_p3[] =
      "int pp_balanced_taint(void *p, int c)\n"
      "#ifdef HAVE_ATTR\n"
      "#endif\n"
      "{\n"
      "#ifdef ARM_A\n"
      "  if (c) {\n"
      "#elif defined(ARM_B)\n"
      "  if (c > 1) {\n"
      "#else\n"
      "  if (!c) {\n"
      "#endif\n"
      "    long value = (long)p;\n"
      "    printf(\"%ld\", value);\n"
      "  }\n"
      "  return 0;\n"
      "}\n"
      "namespace UnindexedNs { void ns_unidx(void) { long value = 77; } }\n";
  static const char k_p4[] =
      "int redis_object_fn(void *c, void *o, void *p) {\n"
      "  if (c) {\n"
      "    long value = (long)p;\n"
      "    printf(\"%ld\", value);\n"
      "  } else {\n"
      "    long value = 55;\n"
      "    printf(\"%ld\", value);\n"
      "  }\n"
      "  {\n"
      "    long value = 0;\n"
      "    if (getRangeLongFromObjectOrReply(c, o, 0, 9, &value, 0)) {\n"
      "      void *enc = (void *)value;\n"
      "      if (enc) return 1;\n"
      "    }\n"
      "  }\n";
  static const char k_p5[] = "  {\n"
                             "    unsigned long uval = 0;\n"
                             "    uval = (unsigned long)p;\n"
                             "    ext_ulong_out(&(uval));\n"
                             "    if ((void *)uval) return 2;\n"
                             "  }\n"
                             "  {\n"
                             "    long shadow_v = 7;\n"
                             "    {\n"
                             "      long shadow_v = (long)p;\n"
                             "      if (shadow_v) {}\n"
                             "    }\n"
                             "    if (shadow_v) {}\n"
                             "  }\n";
  static const char k_p6[] =
      "  {\n"
      "    long pod_v = (long)p;\n"
      "    {\n"
      "      void *qp = (void *)pod_v;\n"
      "      long pod_v = 9;\n"
      "      if (qp && pod_v) {}\n"
      "    }\n"
      "  }\n"
      "  for (long f_idx = (long)p; f_idx != 0; f_idx = 0) {\n"
      "    if (f_idx) break;\n"
      "  }\n"
      "  for (long f_unb = (long)p; f_unb != 0; f_unb = 0)\n"
      "    f_unb = 0;\n"
      "  {\n"
      "    long f_idx = 5;\n"
      "    if (f_idx) {}\n"
      "  }\n";
  static const char k_p7a[] = "  {\n"
                              "    static long keep_a = 1, wide_b = 0;\n"
                              "    long both_a = (long)p, both_b = (long)p;\n"
                              "    long /* comment */\n"
                              "    long ll_a = (long)p;\n"
                              "    unsigned /* c1 */\n"
                              "    long /* c2 */\n"
                              "    long ull_b = (unsigned long)p;\n"
                              "    long const long lcl_c = 0;\n";
  static const char k_p7b[] =
      "    long unsigned lu_v = (long unsigned)p;\n"
      "    unsigned long int uli_v = (unsigned long int)p;\n"
      "    signed long int sli_v = (signed long int)p;\n"
      "    const unsigned long cul_v = (unsigned long)p;\n"
      "    wide_b = (long)p;\n"
      "    if (keep_a + wide_b + both_a + both_b + (long)ll_a + (long)ull_b +\n"
      "        (long)lcl_c + (long)lu_v + (long)uli_v + sli_v + (long)cul_v) {}"
      "\n"
      "  }\n";
  static const char k_p8[] =
      "  {\n"
      "    int arr_b[2];\n"
      "    int inc_i = 0;\n"
      "    CustomIntTd td_i = 1;\n"
      "    long bit_v = (long)p;\n"
      "    long iptr_ok = (long)p;\n"
      "    long td_cast_v = (long)p;\n"
      "    MyLongPtrTd mptr = (MyLongPtrTd)&td_cast_v;\n"
      "    intptr_t *ip_p = (intptr_t *)&iptr_ok;\n"
      "    arr_b[0] = 1;\n"
      "    if ((bit_v & 1) && (1 & bit_v) && (arr_b[0] & bit_v) &&\n"
      "        (inc_i++ & bit_v) && ((td_i + 1) & bit_v) && mptr && ip_p) {}\n"
      "  }\n";
  static const char k_p9a[] = "  {\n"
                              "    long sv1 = 0;\n"
                              "    long sv2 = 0;\n"
                              "    unsigned long suv = (unsigned long)p;\n"
                              "    long r1 = (long)p;\n"
                              "    long r2 = 0;\n"
                              "    long r3 = (long)p;\n"
                              "    grab_ptr_slot(p, &sv1);\n"
                              "    grab_ptr_slot(p, 0);\n"
                              "    grab_ptr_slot(p, &(sv2));\n"
                              "    grab_uptr_slot(p, &suv);\n";
  static const char k_p9b[] =
      "    rej_fwd_static(p, &r1);\n"
      "    getRangeLongFromObjectOrReply(c, o, 0, 1, &r2, 0);\n"
      "    rej_mixed_static(p, &r2);\n"
      "    rej_mixed_static(p, &r3);\n"
      "    if ((void *)sv2 && (void *)suv && r1 && r3) return 3;\n"
      "  }\n"
      "  return 0;\n"
      "}\n"
      "int pub_long_ptr_api(void *o, long *target) {\n"
      "  *target = (long)o;\n"
      "  return 0;\n"
      "}\n";
  char src[5600];

  ASSERT(CDD_SNPRINTF(src, sizeof(src), "%s%s%s%s%s%s%s%s%s%s%s%s", k_p1a,
                      k_p1b, k_p2, k_p3, k_p4, k_p5, k_p6, k_p7a, k_p7b, k_p8,
                      k_p9a, k_p9b) > 0);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(out != NULL);

  /* 7.1.1: Unindexed brace block & sibling branch `long value` untouched */
  ASSERT(strstr(out, "long value = 77;") != NULL);
  ASSERT(strstr(out, "long value = 55;") != NULL);
  ASSERT(strstr(out, "printf(\"%ld\", value);") != NULL);
  ASSERT(strstr(out, "intptr_t value = (intptr_t)p;") != NULL);

  /* 7.1.2: Shadowing, point-of-declaration, `for`-init, multi-decl, `long long`
   */
  ASSERT(strstr(out, "long shadow_v = 7;") != NULL);
  ASSERT(strstr(out, "intptr_t shadow_v__cdd_shadow_1 = (intptr_t)p;") != NULL);
  ASSERT(strstr(out, "intptr_t pod_v = (intptr_t)p;") != NULL);
  ASSERT(strstr(out, "void *qp = (void *)pod_v;") != NULL);
  ASSERT(strstr(out, "long pod_v__cdd_shadow_2 = 9;") != NULL);
  ASSERT(strstr(out, "for (intptr_t f_idx = (intptr_t)p;") != NULL);
  ASSERT(strstr(out, "for (intptr_t f_unb = (intptr_t)p;") != NULL);
  ASSERT(strstr(out, "long f_idx = 5;") != NULL);
  ASSERT(strstr(out, "static long keep_a = 1; static intptr_t wide_b = 0;") !=
         NULL);
  ASSERT(strstr(out, "intptr_t both_a = (intptr_t)p, both_b = (intptr_t)p;") !=
         NULL);
  ASSERT(strstr(out, "long intptr_t") == NULL);
  ASSERT(strstr(out, "long const long lcl_c = 0;") != NULL);
  ASSERT(strstr(out, "uintptr_t lu_v = (uintptr_t)p;") != NULL);
  ASSERT(strstr(out, "uintptr_t uli_v = (uintptr_t)p;") != NULL);
  ASSERT(strstr(out, "intptr_t sli_v = (intptr_t)p;") != NULL);
  ASSERT(strstr(out, "const uintptr_t cul_v = (uintptr_t)p;") != NULL);

  /* 7.1.3: `&<var>` C4133 protection + binary `&` + TU-local `static` widening
   */
  ASSERT(strstr(out, "long value = 0;") != NULL);
  ASSERT(strstr(out, "(void *)(intptr_t)value") != NULL);
  ASSERT(strstr(out, "unsigned long uval = 0;") != NULL);
  ASSERT(strstr(out, "uval = (unsigned long)(uintptr_t)p;") != NULL);
  ASSERT(strstr(out, "(void *)(uintptr_t)uval") != NULL);
  ASSERT(strstr(out, "intptr_t bit_v = (intptr_t)p;") != NULL);
  ASSERT(strstr(out, "intptr_t iptr_ok = (intptr_t)p;") != NULL);
  ASSERT(strstr(out, "long td_cast_v = (long)(intptr_t)p;") != NULL);
  ASSERT(
      strstr(out, "static int grab_ptr_slot(void *o, intptr_t *out_slot);") !=
      NULL);
  ASSERT(
      strstr(out, "static int grab_ptr_slot(void *o, intptr_t *out_slot) {") !=
      NULL);
  ASSERT(
      strstr(out, "static int grab_uptr_slot(void *o, uintptr_t *u_slot);") !=
      NULL);
  ASSERT(strstr(out, "intptr_t sv1 = 0;") != NULL);
  ASSERT(strstr(out, "intptr_t sv2 = 0;") != NULL);
  ASSERT(strstr(out, "uintptr_t suv = (uintptr_t)p;") != NULL);
  ASSERT(strstr(out, "static int rej_fwd_static(void *o, long *out_slot);") !=
         NULL);
  ASSERT(strstr(out, "static int rej_mixed_static(void *o, long *out_slot);") !=
         NULL);
  ASSERT(strstr(out, "int pub_long_ptr_api(void *o, long *target)") != NULL);
  ASSERT(strstr(out, "*target = (long)(intptr_t)o;") != NULL);

  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Micro-branch & token-boundary coverage across 7.1 helpers */
  {
    static const char k_e1[] =
        "#ifndef IFN_G\n#endif\n"
        "typedef int MyTdE;\n"
        "struct STag { int grab_s; };\n"
        "union UTag { int u; };\n"
        "enum ETag { EV0 };\n"
        "static void st_two1(long *p) { if (p) *p = 0; }\n"
        "static void st_two2(long *p) { if (p) *p = 0; }\n"
        "static void st_bad_p(long **p) { if (p) *p = 0; }\n"
        "static void st_asgn(long *p) { long *q; q = p; p = q; }\n"
        "static void st_ok_d(int z, long *p);\n";
    static const char k_e2[] =
        "static void st_ok_d(int z, long *p) { if (z && p) *p = 0; }\n"
        "static void param_kinds(void (*cb)(int), struct STag *sp,\n"
        "  union UTag *up, enum ETag ep, long arr_p[], long * const cp,\n"
        "  long * volatile vp, long **pp, long long llp, long const *badp,\n"
        "  long plain_p) {\n"
        "  ;;\n"
        "  if (cb) return; else ;;\n"
        "  lbl_a:\n"
        "#pragma x\n"
        "  struct { long f; } anon_loc = {0};\n";
    static const char k_e3[] =
        "  typedef long LocTd;\n"
        "  MyTdE * const volatile td_ptr = 0, td_arr[2];\n"
        "  long arr_l[2], **pp_l = 0;\n"
        "  long plain_keep = 1, plain_wide = (long)sp;\n"
        "  unsigned\n"
        "  long int ml_uli = (unsigned long int)sp;\n"
        "  long volatile *lvp = 0;\n"
        "  long * const lcp_slot = (long *)&anon_loc;\n"
        "  long d1 = (long)sp, d2 = (long)sp;\n"
        "  long two_c = (long)sp, bad_c = (long)sp, asgn_c = (long)sp;\n";
    static const char k_e4a[] =
        "  int dec_i = 2;\n"
        "  st_ok_d(1, &d1); st_ok_d(2, &d2); st_ok_d(0, NULL);\n"
        "  st_two1(&two_c); st_two2(&two_c);\n"
        "  st_bad_p(&bad_c); st_asgn(&asgn_c);\n"
        "  for (; dec_i < 1; dec_i++) {}\n"
        "  for ((dec_i = 0); dec_i < 1; dec_i++) (dec_i) = 1;\n";
    static const char k_e4b[] =
        "  plain_p = (long)sp; cp = 0; vp = 0; pp = 0; llp = 0; badp = 0;\n"
        "  if (('a' & d1) && (\"s\"[0] & d1) && (dec_i-- & d1) &&\n"
        "      ((uintptr_t *)&d2 != 0) && td_ptr && td_arr[0] && arr_l[0] &&\n"
        "      pp_l && plain_keep && plain_wide && ml_uli && lvp && lcp_slot "
        "&&\n"
        "      arr_p && up && ep) {}\n"
        "}\n";
    static const char k_e5[] =
        "static long *amp_contexts(void *p, int c) {\n"
        "  long r_v = (long)p, e_v = (long)p, c_v = (long)p;\n"
        "  long i_v = (long)p, w_v = (long)p, s_v = (long)p;\n"
        "  long a_v = (long)p, m_v = (long)p, d_v = (long)p;\n"
        "  struct { void (*fn)(long *); } mobj = {0};\n"
        "  long *arr_p[2];\n"
        "  if (c == 1) return &r_v;\n"
        "  if (c == 2) {} else &e_v;\n"
        "  switch (c) { case 3: &c_v; break; default: break; }\n";
    static const char k_e6[] = "  if (c == 4) &i_v;\n"
                               "  while (0) &w_v;\n"
                               "  do &d_v; while (0);\n"
                               "  (void)(struct STag *)&s_v;\n"
                               "  arr_p[0] = &a_v; (void)arr_p[0];\n"
                               "  if (mobj.fn) mobj.fn(&m_v);\n"
                               "  return 0;\n"
                               "}\n";
    static const char *const k_tiny_edges[] = {
        "&tok0_v;\n",
        "void f(void) { for (int x = 0) {} }\n",
        "void f(void *p) { int a[2]; (void)a[(long)&p]; }\n",
        "void f(void *p) { long v = (long)p; { long v = 0; (void)&v; } }\n",
        ("static void sf(long *p) { if (p) *p = 0; }\n"
         "void f(void *q) { int i = 0; long v = (long)q; sf(&v); sf(&i); }\n"),
        ("static void sf(long *p) { if (p) *p = 0; }\n"
         "void f(void *q) { long a = 0, b = 0, v = (long)q; sf(&v); "
         "sf(&(a + b)); }\n"),
        ("static void sf(long *p) { if (p) *p = 0; }\n"
         "struct H { void (*sf)(long *); };\n"
         "void f(struct H *h, void *q) { long v = (long)q; h->sf(0); "
         "sf(&v); }\n"),
        "void f(void *p) { long x = (long)p, y = 1",
        "void f(void *p) { long x = (long)p }"};
    char edge_tu[3200];
    size_t ti;

    ASSERT(CDD_SNPRINTF(edge_tu, sizeof(edge_tu), "%s%s%s%s%s%s%s", k_e1, k_e2,
                        k_e3, k_e4a, k_e4b, k_e5, k_e6) > 0);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(edge_tu), &tree));
    /* Zero out a single qualifier token adjacent to `long` to exercise wiped-
       token skipping on the right side of `long` */
    {
      size_t zi;
      for (zi = 0; zi + 1 < tree->base_tokens->size; zi++) {
        if (tree->base_tokens->tokens[zi].length == 8 &&
            memcmp(tree->base_tokens->tokens[zi].start, "volatile", 8) == 0 &&
            zi > 0 && tree->base_tokens->tokens[zi - 1].length == 4 &&
            memcmp(tree->base_tokens->tokens[zi - 1].start, "long", 4) == 0) {
          tree->base_tokens->tokens[zi].length = 0;
          break;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    for (ti = 0; ti < sizeof(k_tiny_edges) / sizeof(k_tiny_edges[0]); ti++) {
      if (cdd_cst_parse(az_span_create_from_str(k_tiny_edges[ti]), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        g_cdd_last_alloc_err = cdd_transform_msvc(tree, &cfg);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }

#ifdef CDD_BUILD_TESTS
    {
      int fk;
      for (fk = 1; fk <= 6000; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(edge_tu), &tree));
        g_cdd_step_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 60; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(edge_tu), &tree));
        g_gnu_replace_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
#endif
  }

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 6500; fk++) {
      int rem = 0;
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      g_cdd_step_fail = fk;
      mrc = cdd_transform_msvc(tree, &cfg);
      rem = g_cdd_step_fail;
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 120; fk++) {
      int rem = 0;
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      g_gnu_malloc_fail = fk;
      mrc = cdd_transform_msvc(tree, &cfg);
      rem = g_gnu_malloc_fail;
      g_gnu_malloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 200; fk++) {
      int rem = 0;
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      g_cdd_alloc_fail = fk;
      mrc = cdd_transform_msvc(tree, &cfg);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
#endif
  PASS();
}

/**
 * @brief Workstream 5 Section 7.2: Complete LLP64 `#define` macro casts, all
 * ISO C `long` specifier orders, opaque typedef / cross-header pointer `C4311`
 * casts, `C4312` 32-bit int/literal-to-pointer casts, `C4319` `& ~<mask>`
 * widening + 1-hop taint propagation, `C4477` guarded `__AWM_PRI*64` loggers,
 * and `C4334` 64-bit shifts.
 * @return greatest_test_res
 */
TEST test_msvc_port_ws5_7_2_llp64_casts_masks_fmt_shifts(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
  static const char k_m1[] = "#define REGISTER_API(nm) \\\n"
                             "  do { \\\n"
                             "    reg_fn((void *)(unsigned long)RM_a, \\\n"
                             "           (void *) (long unsigned) RM_b); \\\n"
                             "  } while (0)\n"
                             "#define RM_ERR ((RedisModuleString*)(long)1)\n";
  static const char k_m2[] =
      "#define ALIGN(ptr, type) \\\n"
      "  ((((long)ptr) % sizeof(type)) ? \\\n"
      "   (sizeof(type) - (((long)ptr) % sizeof(type))) : 0)\n"
      "#define PTR_H(x) (((unsigned long int)(x)) >> 3)\n"
      "#define ADDR_M(k) ((signed long)&g_sym + (long)\"hi\" + "
      "(unsigned long)NULL)\n";
  static const char k_m3[] =
      "#define KEEP_LL ((long long)1)\n"
      "#define KEEP_PLAIN ((long)1)\n"
      "#define KEEP_STR \"a\\\"(void *)(unsigned long)x\" 'a'\n"
      "#define KEEP_CMT /* (void *)(long)x */ ((Foo)1)\n"
      "#define ESC_SP ((void * )(\\\n long)1)\n"
      "#define BAD_P(a, ...) ((long *)1)\n"
      "#define EMPTY_BODY(p)\n";
  static const char k_d1[] =
      "void serverLog(int lv, const char *fmt, ...);\n"
      "void RedisModule_Log(void *ctx, const char *lv, const char *fmt, ...);\n"
      "static void custom_vlog(int tag, const char *fmt, ...) {\n"
      "  if (tag && fmt) {}\n"
      "}\n"
      "static void mismatch_vlog(int a, ...) { if (a) {} }\n"
      "void *zmalloc(size_t n);\n";
  static const char k_d2[] =
      "static FILE *open_my_fp(void) { return 0; }\n"
      "static pthread_t get_my_tid(void) { pthread_t t = 0; return t; }\n"
      "struct UOpt {\n"
      "  long unsigned *p_slot;\n"
      "  union { long unsigned lu_val; double d; } u;\n"
      "};\n"
      "unsigned long g_dict_used = 3;\n";
  static const char k_f1[] =
      "static uint64_t ret_shift64(int b) { return 1 << b; }\n"
      "static size_t ret_shift_sz(int b) { return 1UL << b; }\n"
      "int ws5_7_2_driver(FILE *fp, pthread_t tid, sds s, HANDLE h,\n"
      "                   robj *o, listNode *ln, Dl_info *di, void *uc,\n"
      "                   struct UOpt *uo, int bits) {\n";
  static const char k_f2[] =
      "  int ok_sz = (sizeof(long unsigned) == 8) +\n"
      "              (sizeof(unsigned long int) == 8);\n"
      "  long unsigned *cur_p = (long unsigned *)&di;\n"
      "  uintptr_t c1 = (unsigned long)(fp);\n"
      "  uintptr_t c2 = (long unsigned)tid + (unsigned long)s +\n"
      "                 (unsigned long)h;\n";
  static const char k_f3[] =
      "  uintptr_t c3 = (unsigned long)getMcontextEip(uc) +\n"
      "                 (unsigned long)open_my_fp() +\n"
      "                 (unsigned long)get_my_tid();\n"
      "  uintptr_t c4 = (unsigned long)o->ptr + (unsigned long)ln->value +\n"
      "                 (unsigned long)di->dli_saddr;\n";
  static const char k_f4[] = "  void *p_hex = (void *)0xdeadbeef;\n"
                             "  void *p_neg = (void *)-1;\n"
                             "  char *p_pos = (char *)(+7);\n"
                             "  void *p_nul = (void *)0;\n"
                             "  void *p_big = (void *)0x100000000;\n"
                             "  void *p_ull = (void *)1ULL;\n";
  static const char k_f5[] = "  int signed_idx = 4;\n"
                             "  void *p_du = (void *)(g_dict_used);\n"
                             "  char *p_si = (char *)(signed_idx);\n"
                             "  void *eip = getMcontextEip(uc);\n"
                             "  unsigned long sz = 4096;\n"
                             "  size_t sz64 = 64;\n";
  static const char k_f6[] =
      "  unsigned long next = ((unsigned long)eip + sz) & ~(sz - 1);\n"
      "  unsigned long end = next + 64;\n"
      "  unsigned long end2 = end + 16;\n"
      "  int cmp_b = (next == 0) || (next < end) || (end > next);\n"
      "  long nar_l = (long)(intptr_t)eip;\n";
  static const char k_f7[] =
      "  next &= ~15UL;\n"
      "  next = (next & ~((uintptr_t)3)) & ~7ULL & ~sz64;\n"
      "  *(uo->p_slot) = (long unsigned)eip;\n"
      "  {\n"
      "    time_t now = 123;\n"
      "    ssize_t ssz = -5;\n";
  static const char k_f8[] =
      "    serverLog(1, \"t=%ld u=%lu x=%08lx X=%lX i=%li\", now, next, end,\n"
      "              end2, ssz);\n"
      "    RedisModule_Log(uc, \"notice\", \"now=%ld\", now);\n"
      "    custom_vlog(2, \"end=%lx\", end);\n"
      "  }\n";
  static const char k_f9[] = "  {\n"
                             "    size_t s_sh = 1 << bits;\n"
                             "    uint64_t u_sh = 1UL << bits;\n"
                             "    intptr_t ip_sh = 1L << bits;\n"
                             "    uintptr_t up_sh = 1U << bits;\n"
                             "    int64_t i64_sh = 2 << bits;\n";
  static const char k_f10[] =
      "    size_t mul_sh = (1UL << bits) * sizeof(int);\n"
      "    void *al_sh = zmalloc(1UL << bits);\n"
      "    int keep32_sh = 1 << bits;\n"
      "    u_sh |= 1 << bits;\n"
      "    if (s_sh && u_sh && ip_sh && up_sh && i64_sh && mul_sh && al_sh &&\n"
      "        keep32_sh && ok_sz && cur_p && c1 && c2 && c3 && c4 && p_hex "
      "&&\n"
      "        p_neg && p_pos && p_nul && p_big && p_ull && p_du && p_si &&\n"
      "        cmp_b && nar_l && ret_shift64(1) && ret_shift_sz(1)) return 1;\n"
      "  }\n"
      "  return 0;\n"
      "}\n";
  char src[5200];

  ASSERT(CDD_SNPRINTF(src, sizeof(src), "%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s", k_m1,
                      k_m2, k_m3, k_d1, k_d2, k_f1, k_f2, k_f3, k_f4, k_f5,
                      k_f6, k_f7, k_f8, k_f9, k_f10) > 0);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(out != NULL);

  /* 7.2.1 & 7.2.2: `#define` casts & all ISO C `long` specifier orders */
  ASSERT(strstr(out, "(void *)(uintptr_t)RM_a") != NULL);
  ASSERT(strstr(out, "(void *) (uintptr_t) RM_b") != NULL);
  ASSERT(strstr(out, "((RedisModuleString*)(intptr_t)1)") != NULL);
  ASSERT(strstr(out, "((((intptr_t)ptr) % sizeof(type))") != NULL);
  ASSERT(strstr(out, "(sizeof(type) - (((intptr_t)ptr) % sizeof(type)))") !=
         NULL);
  ASSERT(strstr(out, "(((uintptr_t)(x)) >> 3)") != NULL);
  ASSERT(
      strstr(out, "((intptr_t)&g_sym + (intptr_t)\"hi\" + (uintptr_t)NULL)") !=
      NULL);
  ASSERT(strstr(out, "#define KEEP_LL ((long long)1)") != NULL);
  ASSERT(strstr(out, "#define KEEP_PLAIN ((long)1)") != NULL);
  ASSERT(strstr(out, "(sizeof(void *) == 8)") != NULL);
  ASSERT(strstr(out, "uintptr_t *cur_p = (uintptr_t *)&di;") != NULL);
  ASSERT(strstr(out, "uintptr_t *p_slot;") != NULL);
  ASSERT(strstr(out, "uintptr_t lu_val;") != NULL);

  /* 7.2.3: Opaque typedefs (`FILE *`, `pthread_t`, `sds`, `HANDLE`) & xhdr */
  ASSERT(strstr(out, "uintptr_t c1 = (uintptr_t)(fp);") != NULL);
  ASSERT(strstr(out, "(uintptr_t)tid + (uintptr_t)s") != NULL);
  ASSERT(strstr(out, "(uintptr_t)h;") != NULL);
  ASSERT(strstr(out, "(uintptr_t)getMcontextEip(uc)") != NULL);
  ASSERT(strstr(out, "(uintptr_t)open_my_fp()") != NULL);
  ASSERT(strstr(out, "(uintptr_t)get_my_tid()") != NULL);
  ASSERT(strstr(out, "(uintptr_t)o->ptr + (uintptr_t)ln->value") != NULL);
  ASSERT(strstr(out, "(uintptr_t)di->dli_saddr;") != NULL);

  /* 7.2.4: `C4312` 32-bit literal & variable to pointer casts */
  ASSERT(strstr(out, "(void *)(uintptr_t)0xdeadbeef;") != NULL);
  ASSERT(strstr(out, "(void *)(intptr_t)-1;") != NULL);
  ASSERT(strstr(out, "(char *)(uintptr_t)(+7);") != NULL);
  ASSERT(strstr(out, "void *p_nul = (void *)0;") != NULL);
  ASSERT(strstr(out, "void *p_big = (void *)0x100000000;") != NULL);
  ASSERT(strstr(out, "void *p_ull = (void *)1ULL;") != NULL);
  ASSERT(strstr(out, "(void *)(uintptr_t)(g_dict_used);") != NULL);
  ASSERT(strstr(out, "(char *)(intptr_t)(signed_idx);") != NULL);

  /* 7.2.5: `C4319` `& ~((uintptr_t)(sz - 1))` + `next`/`end`/`end2` taint */
  ASSERT(
      strstr(
          out,
          "uintptr_t next = ((uintptr_t)eip + sz) & ~((uintptr_t)(sz - 1));") !=
      NULL);
  ASSERT(strstr(out, "uintptr_t end = next + 64;") != NULL);
  ASSERT(strstr(out, "uintptr_t end2 = end + 16;") != NULL);
  ASSERT(strstr(out, "next &= ~((uintptr_t)(15UL));") != NULL);
  ASSERT(strstr(out, "long nar_l = (long)(intptr_t)eip;") != NULL);

  /* 7.2.6: `C4477` guarded `__AWM_PRI*64` macros on loggers & `time_t` */
  ASSERT(strstr(out, "#define __AWM_FMT64_DEFINED") != NULL);
  ASSERT(strstr(out, "#define __AWM_PRId64 \"I64d\"") != NULL);
  ASSERT(strstr(out, "(__awm_i64_t)(now)") != NULL);
  ASSERT(strstr(out, "(__awm_u64_t)(next)") != NULL);
  ASSERT(strstr(out, "\"end=%\" __AWM_PRIx64, (__awm_u64_t)(end)") != NULL);
  ASSERT(strstr(out, "__AWM_PRIx64") != NULL);
  ASSERT(strstr(out, "__AWM_PRIX64") != NULL);
  ASSERT(strstr(out, "__AWM_PRIi64") != NULL);

  /* 7.2.7: `C4334` 64-bit shift literals */
  ASSERT(strstr(out, "return (uint64_t)1 << b;") != NULL);
  ASSERT(strstr(out, "return (size_t)1 << b;") != NULL);
  ASSERT(strstr(out, "size_t s_sh = (size_t)1 << bits;") != NULL);
  ASSERT(strstr(out, "uint64_t u_sh = (uint64_t)1 << bits;") != NULL);
  ASSERT(strstr(out, "intptr_t ip_sh = (intptr_t)1 << bits;") != NULL);
  ASSERT(strstr(out, "uintptr_t up_sh = (uintptr_t)1 << bits;") != NULL);
  ASSERT(strstr(out, "int64_t i64_sh = (int64_t)2 << bits;") != NULL);
  ASSERT(strstr(out, "size_t mul_sh = ((size_t)1 << bits) * sizeof(int);") !=
         NULL);
  ASSERT(strstr(out, "zmalloc((size_t)1 << bits);") != NULL);
  ASSERT(strstr(out, "int keep32_sh = 1 << bits;") != NULL);
  ASSERT(strstr(out, "u_sh |= (uint64_t)1 << bits;") != NULL);

  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Verify TU-local struct scalar `.value` & micro-branch edge cases */
  {
    static const char k_c1[] =
        "struct { int x; } g_anon0;\n"
        "long g_cov_l = (long)\"gs\";\n"
        "int printf(const char *, ...);\n"
        "struct LocalBox { int value : 4; pthread_t pt_v; };\n"
        "static void mismatch_vlog(int a, ...) { if (a) {} }\n"
        "static void sp0(long *p0);\n"
        "static void sp0(long *p0) { if (p0) *p0 = 0; }\n";
    static const char k_c1b[] =
        "static void sp_cb(void (*cb)(int), long *p);\n"
        "static void sp_cb(void (*cb)(int), long *p) { if (cb && p) *p = 0; }\n"
        "static void sp_bad(long *p) { if (p) *p = 0; }\n"
        "static void sp_ps(void (*cb)(int), long *ps) { ps = (long *)&cb; }\n"
        "static uint64_t __inline ret_u64_sh(int b) { return 1 << b; }\n"
        "static int ret_i32_sh(int b) { return 1 << b; }\n";
    static const char k_c2[] =
        "unsigned long f_lbox(struct LocalBox *b, long int * __restrict "
        "bad_ip,\n"
        "                     FILE * const cfp, int bits) {\n"
        "  unsigned long ua_s = {1}, ub_s = (unsigned\n  long int)cfp;\n"
        "  long s0 = (long)cfp, scb = (long)cfp, sbad = (long)cfp;\n"
        "  long nx_sz = (intptr_t)cfp + sizeof(int);\n"
        "  struct { int s0; } s_obj = {0}, *s_ptr = &s_obj;\n";
    static const char k_c3[] =
        "  uint32_t u32_v = 5; int32_t i32_v = -3; signed int si_v = -1;\n"
        "  signed short ss_v = 1; unsigned long long ull_v = 2;\n"
        "  long long ll_v = 3; unsigned __int64 ui64_v = 4;\n"
        "  int * const icp = 0; int arr_c[2];\n"
        "  void (*fp_c)(int) = (void (*)(int))0;\n"
        "  void *p_ty = (typeof(cfp) *)1;\n";
    static const char k_c4[] =
        "  void *p_q = (void * const)0X00Ab, *p_w = (void *)((1) + (0));\n"
        "  void *p_u32 = (void *)u32_v, *p_i32 = (void *)i32_v;\n"
        "  void *p_si = (void *)si_v, *p_icp = (void *)icp;\n"
        "  void *p_ll = (void *)ll_v, *p_ull = (void *)ull_v;\n"
        "  void *p_ui64 = (void *)ui64_v;\n"
        "  uint64_t sh_var = (1 + (2)) + (1UL << bits) * ull_v;\n";
    static const char k_c4b[] =
        "  uint64_t sh_b = (1 + (2)) + (1UL << bits);\n"
        "  uint64_t sh_par = ((1UL << bits));\n"
        "  int sh_asgn = 1; sh_asgn <<= 1;\n"
        "  sh_var += (1 << bits); sh_var &= (1 << bits);\n"
        "  ull_v = (ull_v & ~((1) + (2))) & ~3I64;\n"
        "  printf(\"%ld\", (size_t)bits + (((uintptr_t)cfp) & ~3U));\n";
    static const char k_c5a[] =
        "  sp0(&s0); sp0(&s0); sp_cb(fp_c + arr_c[0], &scb);\n"
        "  { long sb2 = (long)cfp; sp_bad(&sb2); sp_bad(0); sp_bad((long "
        "*)cfp); }\n"
        "  { long sbr = (long)cfp; { long *ia[3] = { 0, &sbr, 0 }; if (ia[0]) "
        "{} } }\n"
        "  arr_c[0, &sbad, 1] = 1; mismatch_vlog(1, 2, \"%ld\", 3L);\n"
        "  mismatch_vlog(1 & ~3U); sp_cb((fp_c), &scb);\n";
    static const char k_c5b[] =
        "  if (s_obj.s0 && s_ptr->s0 && ua_s && ub_s && ss_v && nx_sz &&\n"
        "      p_ty && p_q && p_w && p_u32 && p_i32 && p_si && p_icp &&\n"
        "      p_ll && p_ull && p_ui64 && sh_var && sh_b && sh_par &&\n"
        "      sh_asgn && (void *)bad_ip && ret_u64_sh(1) && ret_i32_sh(1)) "
        "{}\n"
        "  return (unsigned long)b->value + (unsigned long)b->pt_v;\n"
        "}\n";
    static const char *const k_72_tiny[] = {
        ("void f(void *p){{{{{{{{{{{{{{{{{{{{{{{{{{{{{{{{{{{{for(long "
         "v=(long)\"s\";"
         "v;v=0){if(p){}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}"),
        ("void f(void *p){long a0,a1,a2,a3,a4,a5,a6,a7,a8,a9,b0,b1,b2,b3,b4,b5,"
         "b6=(long)p;if(a0+b6){}}"),
        ("static void sf(long *p){if(p)*p=0;} void f(void *q){long v=(long)q;"
         "sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);"
         "sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);}"),
        ("typedef int TdX; void ext_l(long *); long gv=(long)\"s\";"
         "void f(int i, int *arr){int gv=0; TdX tx1, tx2; TdX txa[2]={0};"
         "long v0=(long)\"s\",v1=(long)\"s\",v2=(long)\"s\",v3=(long)\"s\","
         "v4=(long)\"s\",v5=(long)\"s\",v6=(long)\"s\";"
         "ext_l(&gv);"
         "if((1 & &v0)&&(1 &\n&v1)&&('a' & v2)&&(arr[0] & v3)&&(i-- & v4)&&"
         "(\"str\" & v5)&&(1 - &v6)&&tx1&&tx2&&txa[0]){} }"),
        ("typedef long my8type_; typedef long my9type_t;"
         "void f(void *p){long v1=(long)p,v2=(long)p,v3=(long)p,v4=(long)p,"
         "v5=(long)p,v6=(long)p;"
         "if(((123) & v1) && ((UnkTdX) & v2) &&"
         " ((id_"
         "012345678901234567890123456789012345678901234567890123456789012345) "
         "& v3) &&"
         " (intptr_t *)&v4 && (my8type_ *)&v4 && (my9type_t *)&v5 && (int "
         "*)&v6){}}"),
        ("static void sf(long *p){struct{int "
         "p;}o={0},*op=&o;if(o.p&&op->p&&p)*p=0;}"
         "static void st2(long *p){if(p)*p=0;}"
         "static void sf2(long *p, long *q){if(p&&q)*p=*q;}"
         "void sg(long *); void other_fn(long *);"
         "void f1(void *q){long v1=(long)q; sf(&v1);}"
         "void f2(void){long v2=0; sf(&v2); sg(&v2);}"),
        ("static void sf(long *p){if(p)*p=0;}"
         "static void st2(long *p){if(p)*p=0;}"
         "static void sf2(long *p, long *q){if(p&&q)*p=*q;}"
         "void other_fn(long *);"
         "void f1(void *q){long v1=(long)q; sf(&v1);}"
         "void f3(void){long v3=0; sf(&v3); other_fn(&v3);}"
         "void f4(void *q){long v4=(long)q,v5=(long)q;"
         "sf(&v4); st2(&v4); sf2(&v5, 0); sf2(0, &v5);}"),
        ("struct S{void(*sfa)(long*);};"
         "static void sfa(long *p){if(p)*p=0;}"
         "void g0(struct S s, struct S *sp, void (*fp)(long *), void *q){"
         "long va=(long)q,vb=(long)q,v=(long)q;"
         "sp->sfa(&va); ((fp))(&vb); s.sfa(0); sp->sfa(0);"
         "sfa(0); sfa(NULL); sfa(&((v)));}"),
        ("static void sfb(long *p){if(p)*p=0;} static void sfc(long "
         "*p){if(p)*p=0;}"
         "static void sfd(long *p){if(p)*p=0;} static void sfe(long "
         "*p){if(p)*p=0;}"
         "void g2(int NULX, void *q){long v=(long)q; sfb(&v); sfb(NULX);}"
         "void g3(void *q){long v=(long)q; sfc(&v); sfc(12);}"
         "void g4(void *q){long v=(long)q; sfd(&v); sfd();}"
         "void g5(void *q){long v=(long)q; sfe(&v); sfe(1);}"),
        ("static void sh1(long *p){if(p)*p=0;} static void sh2(long "
         "*p){if(p)*p=0;}"
         "static void sh3(long *p){if(p)*p=0;} static void sh4(long "
         "*p){if(p)*p=0;}"
         "static void sh5(long *p){if(p)*p=0;}"
         "void h1(int x, int y, void *q){long v=(long)q; sh1(&v); sh1(x + y);}"
         "void h2(int xy, void *q){long v=(long)q; sh2(&v); sh2(xy + 1);}"
         "void h3(void *q){long v=(long)q; sh3(&v); sh3(&((v) + 1));}"
         "void h4(int iv, void *q){long v=(long)q; sh4(&v); sh4(&iv);}"
         "void h5(void *q){long v=(long)q,*lp=0; sh5(&v); sh5(&lp);}"),
        ("static void s1(char *p){if(p){}} static void s2(const long "
         "p){if(p){}}"
         "static void s3(void){} static void s4(long *p[]){if(p){}}"
         "static void s5(long * const p){if(p){}} static void s6(long *p,long "
         "*q){if(p&&q){}}"
         "static void s_ll(long long *p){if(p){}} static void s_1a(int "
         "a){if(a){}}"
         "void f(void *x){long "
         "a=(long)x,b=(long)x,c=(long)x,d=(long)x,e=(long)x,"
         "f1=(long)x,f2=(long)x; unsigned long u=(unsigned long)x;"
         "s1(&a); s2(&b); s3(&c); s4(&d); s5(&e); s6(&u, 0);"
         "s_ll(&f1); s_1a(0, &f2);}"),
        ("static void s_2a(int a, long *p){if(a&&p)*p=0;}"
         "static void s_longid(long *p){if(p)*p=0;}"
         "void f(void *x){long v=(long)x, w=(long)x;"
         "long "
         "id_"
         "012345678901234567890123456789012345678901234567890123456789012345 = "
         "0;"
         "s_2a(0, &v); s_2a(0);"
         "s_longid(&w); "
         "s_longid(&id_"
         "012345678901234567890123456789012345678901234567890123456789012345);"
         "}"),
        ("struct tg1{int x;}; union tg2{int x;};"
         "void ext_fn(long *p){int x=0; p=(long *)&x; if(*p){}}"
         "void f(struct tg1, union tg2, long ar[2], long long llp, long **ppp, "
         "void *q){"
         "int tg1=0,tg2=0,*ip=0; long lv=0,la[2],**lpp=0;"
         "ip = (long *)&tg1; lv = (long *)&tg2;"
         "if((const long *)&tg1 && (long long *)&tg2 && (void *)ar &&"
         " (void *)llp && (void *)ppp && (void *)tg1 && (void *)tg2 &&"
         " (void *)la && (void *)lpp && (void *)q && ip && lv){}}"),
        ("int mylog; void mylog(const char *f, ...);"
         "void f(size_t s){if(mylog){} mylog(\"%ld\", s);}"),
        "#define",
        "#define M_U1_LONG_NAME(a",
        "#define M_U2 ((long",
        "#define M_BS1 (\\x)",
        "#define M_BS2 (\\",
        "#define M_Q1 \"unterminated",
        "#define M_Q2 \"abc\\",
        "#define M_C1 (1 / 2) /* unterm",
        "#define M_C2 a /",
        "#define PAR_O )(long)1",
        "#define M_SP_STAR (void * )(long)1",
        "#define M_SAME_LEN(_x, _y) (long)_y",
        ("#define M_W8 (uint64_t)1\n"
         "#define M_S1 ((signed unsigned long)1)\n"
         "#define M_S2 ((int long int)1)\n"
         "#define M_END (void *)(long)\n"
         "#define M_WS(ptr) ((long) ptr )\n"
         "#define M_LA(ptr) ((long)&&lbl)\n"
         "#define ALIGN_N(cnt, ptr) ((long)cnt + (long)123)\n"
         "#define NONP_M(cnt) ((long)cnt)\n"
         "#define NONC_P (foo)(long)1\n"
         "#define ST_B(ptr)(long)ptr\n"
         "#define M_NL1 (void *)\\\n(long)\\\n1\n"
         "#define M_NL2(ptr) (long)\\\nptr\n"),
        ("#define M_EOF(ptr) (long)\n"
         "#define M_AMP_EOF (long)&\n"
         "#define M_UND(_a, _ptr) (long)_ptr\n"
         "#define M_UND2(_ptr) (long)_ptr\n"
         "#define M_W4(abcd) (long)abcd\n"
         "#define M_W4B(x) (long)abcd\n"
         "#define M_ADDR(my_addr) (long)my_addr\n"
         "int g_def_anchor;\n"),
        ("typedef int MyIntTd; int getMcontextXxx(void); MyIntTd my_fn(void);"
         "struct ExtS; struct ArrVal{int value[2];};"
         "union UVal{unsigned int value : 4;};"
         "long f(int a, int b, int c, int *ip, struct ExtS *e){"
         "pthread_t tid; MyIntTd (*fp)(void)=my_fn; if(fp){}"
         "return (long)tid + (long)getMcontextXxx() + (long)my_fn() +"
         " (long)(a + b + c) + (long)(*ip + 1) + (long)((e)->value);}"),
        ("struct ExtS; struct PVal{int *value;}; struct OVal{pthread_t value;};"
         "long f(struct ExtS *e){return (long)((e)->value);}"),
        ("int fn_a(int); void ext_l(long *);"
         "void f(void *p, int *arr){"
         "long c3=0,c2=0,c1=0,u1=0,u2=0,u3=0,b1=0;"
         "c3 = c2 + 1; c2 = c1 + 1; c1 = (intptr_t)p;"
         "u1 = (unsigned long)(intptr_t)p; u2 = (unsigned char)(intptr_t)p;"
         "u3 = (unsigned int)(intptr_t)p;"
         "b1 = fn_a(arr[0]) + (arr)[(intptr_t)p];"
         "if(c3&&u1&&u2&&u3&&b1){}}"),
        ("void ext_l(long *); void f(void *p){"
         "long b2=0,b3=0,b4=0,b5=0,s1=0,s2=0,cw=0,*lp=0;"
         "b2 = (intptr_t)p != 0; b3 = (intptr_t)p == 0;"
         "b4 = (intptr_t)p > 4; b5 = (intptr_t)p < 4;"
         "s1 = (intptr_t)p << 1; s2 = (intptr_t)p >> 1;"
         "ext_l(&cw); cw = (intptr_t)p + 1; lp = (void *)(intptr_t)p;"
         "if(b2&&b3&&b4&&b5&&s1&&s2&&cw&&lp){}}"),
        ("void f1(void){} int ga=1;"
         "void f(void){int a=0,b=1; int x0,x1=1; int *qp=0,x2=1;"
         "short sh=2; signed sg=3; unsigned uo=3; double dv=1.0;"
         "if((void*)ga&&(void*)b&&(void*)x1&&(void*)x2&&(void*)sh&&(void*)sg&&"
         "(void*)uo&&(void*)dv&&(void*)(-a)&&(void*)(+a)&&(void*)1.5&&"
         "(void*)1I64&&(void*)07&&(void*)0Xdead&&(void*)123U&&(void*)0xdeadU&&"
         "x0&&qp){}}"),
        ("void f(size_t s, int *arr){int m32=3;"
         "(0,m32&~1U);{m32&~1U;}{{ }m32&~1U;} m32 = 1; m32 & ~1U;"
         "m32 = m32 & ~1U; s &\n= ~1U;"
         "if((s + arr[0] & ~1U)&&arr[m32&~1U]&&(s&~'a')&&(s&~(1+2))&&"
         "(s&~((1)+2))&&(s&~((int*)0))&&(s&~m32)&&(s&~1.0)){}}"),
        "void f(int x){int y=+&~x;if(y){}}",
        "#if defined(_WIN32) || defined(__linux__)\n#endif\nint g_pp_ok;\n",
        ("void ofn(int); void ofn2(int, int);"
         "void f(uint64_t u, size_t s, int b, uint64_t *p){"
         "uint64_t u2 = 1UL << b; uint64_t u3 = 16 << b;"
         "if (1 << b) { u2 += 1U << b; }"
         "if((1 <\n< 2)&&(b << 1)&&((size_t)1 << 1)&&(1.5 << 1)&&(1LL << 1)"
         "&&(1I64 << 1)&&u2&&u3){} b <<\n= 1; u +\n= 1 << b;"
         "{1 << b;}{{ }1 << b;}(0, 1 << b); ofn(1 << b);"
         "ofn2((int)(s + (1 << b)), 0);"
         "u -= 1u << b; u *= 1l << b; u ^= 1 << b; p[0] = 1 << b;}"),
        ("int (*ret_fp(int a))(int){if(a){} return 0;}"
         "void "
         "fn_"
         "012345678901234567890123456789012345678901234567890123456789012345("
         "void){}"
         "static void sfa(auto long *p); static void sfa(long *p){if(p)*p=0;}"
         "static void sf0_2(); static void sf0_2(int a, long *p){if(a&&p)*p=0;}"
         "void f(void *p){long c=(long)p, d=(long)p; sfa(&c); sf0_2(0, &d);}"),
        ("static void sf0(); static void sf0(long *p){if(p)*p=0;}"
         "static void sfc(const long *p); static void sfc(long *p){if(p)*p=0;}"
         "static void sfll(long long *p); static void sfll(long *p){if(p)*p=0;}"
         "void f(void *p){long c0=(long)p, c1=(long)p, c2=(long)p;"
         "sf0(&c0); sfc(&c1); sfll(&c2);}"),
        ("void proto_l(long a); void take_i(int);"
         "union NamedU { int ux; };"
         "struct MixFld { long long llf; long f; };"
         "void f(void (*fp)(long x), struct MixFld *mf, int *arr){"
         "union { int ux; } u = {0};"
         "int sz1 = (int)sizeof(arr[0] + 1 + 2 + 3 + 4);"
         "int sz2 = (sizeof(long long) == 8);"
         "mf->f = (long)\"s\"; take_i(\n#pragma x\n0);"
         "if(fp && u.ux && sz1 && sz2){}}"),
        ("void take_i(int); void f(void (*fp)(long x), int *arr, void *p){"
         "union { int ux; } u = {0};"
         "long a1 = arr[0], **pp = 0, ar[2] = {0}, v1 = (long)\"s\";"
         "long "
         "id_012345678901234567890123456789012345678901234567890123456789012345"
         " = (long)p;"
         "take_i(\n#pragma x\n0);"
         "if(fp && u.ux && a1 && v1 && pp && ar[0]){}}"),
        ("long f(int k, void *p){long *lp = 0;"
         "if (((long)\"s\")) {} switch (((long)\"s\")) { default: break; }"
         "if (1 + ((long)\"s\")) {} lp = (long)\"s\";"
         "if ((void *)lp && k && p) {} return (((long)\"s\")); }")};
    static const char *const k_72_trim[] = {
        ("static void sf(long *p){if(p)*p=0;}"
         "struct S { long fld; };"
         "void f(struct S *sp, size_t s, int b, void *q){"
         "for (long a = (long)\"s\"; a; a++) { sf(&a); }"
         "sp->fld = (long)\"s\";"
         "if (sizeof(const volatile signed int) &&"
         " sizeof(unsigned long) == 8 &&"
         " (const volatile signed int)0 && (unsigned int long *)&s) {}"
         "s &= ~1U; q = (void *)0xdead; s = 1 << b;"
         "long tail_u = 1; if (tail_u) {} }"
         "static void sf(long *p);"
         "long g_t1 = (long)\"s\", g_t2 = 1;"
         "long const *g_lc; long unsigned g_lu;"),
        ("struct Ext { int y; };"
         "long g_eof = (long)\"s\"; int g_sz_e = (int)sizeof(&g_eof);"
         "long f(struct Ext *e, int x){ void *q = (void *)x;"
         "if (q) {} return (long)((e)->value); }"
         "struct Local { int value; };")};
    static const char *const k_72_mut[] = {
        /* 1-to-1 token mutations at token 0 (all valid ISO C89 pre-mutation) */
        "int __AMP0; long g_t0 = (long)\"s\";",
        "int __RP_AMP0(int); long g_u1 = (long)\"s\";",
        "int __CAST_AMP0(int, int); long g_u0 = (long)\"s\";",
        "int __LP0_CAST(long *s);", "int __VP0(int, int);",
        "int __CALL0(int a); long g_c0 = (long)\"s\";",
        "int __PAR_AMP0(int); long g_p0 = (long)\"s\";",
        "int __COM0(int, int); long g_z0 = (long)\"s\";",
        "int __GFIRST; long g_first = (long)\"s\";",
        ("int __SF0(int); static void sf(long *p){if(p)*p=0;}"
         "void f(void *q){long v=(long)q; sf(&v);}"),
        "int __AND0(int, int);", "int __SH0(int);", "int __PSH0(int, int);",
        "int __EQSH0(int);", "int __AEQSH0(int, int);", "int __TOPRET0(int);",
        "int (__ANONFN)(void) { return 2 << 2; }",
        "int __TOP_BR; void f(void){long v=(long)\"s\";if(v){}(void *)unk_g;}",
        "int __TOP_LB0; void f(void){long v=(long)\"s\";if(v){}}",
        /* Unindexed top-level `{ ... }` & printf/widen inside unindexed `{ }`
         */
        ("void __d(void); static void sf(long *p){if(p)*p=0;}"
         "int printf(const char *, ...);"
         "void f(void *q){long t=(long)q; sf(&t);}"
         "int __LB; long uv = (long)\"s\"; long *up = (long *)&uv;"
         "int r = (sf(&uv), printf(\"%ld\", uv)); int __RB;"),
        /* `0: ;`, `(typedef)`, `()&v`, `for` edge shapes */
        ("void f(void){ int a = 0; long v = (long)\"s\";"
         "int z = (0 + __COLON); int x = (int + __TD);"
         "int ec = (__EMPTY_CAST + v + 0);"
         "for (a = 0; a < 1; a += __NOSEMI_FOR) { if (v) {} }"
         "if (z && x && ec) {} }"),
        ("void f(void){ int a = 0; int __FOR_SEMI; long v = (long)\"s\";"
         "if (v) {} for (a = 0; a < 1; a++) a = __RP;"
         "for (a = 0; a < 1; a++) a = __NOSEMI_END; }"),
        ("void f(void){ int a = 0; long v = (long)\"s\";"
         "for (a = 0; a < 1; a += __NO_RP) { if (v) {} } }"),
        ("static void sf_eof(long *p){if(p)*p=0;}"
         "void f1(void *q){long v=(long)q; sf_eof(&v);}"
         "void f2(void){ sf_eof(0 + __NO_RP); }"),
        /* Separate variables for `;`, `{`, `}`, `[` in `find_direct_call_arg`
         */
        ("int fn_d(int, long *, int);"
         "void f(void){long "
         "v1=(long)\"s\",v2=(long)\"s\",v3=(long)\"s\",v4=(long)\"s\";"
         "int a = fn_d(1 + __SEMI, &v1, 0); int b = fn_d(1 + __LB_RAW, &v2, 0);"
         "int c = fn_d(1 + __RB_RAW, &v3, 0); int d = __LBRK_FN(0, &v4, 0);"
         "if(a&&b&&c&&d){}}"),
        /* `static void sm(...)`, `sf_num(&1)`, `struct S2 { long unsigned int
           }`, `const NamedX {`, `case ((long)"s")` */
        ("typedef long __L_ATTR;"
         "static void sm(const __L_ATTR *p){if(p)*p=0;}"
         "static void sf_num(long *p){if(p)*p=0;}"
         "void badv(const char *f, int __DOT2);"
         "void f(void *p){long vm=(long)p, vn=(long)p;"
         "long sh = (intptr_t)p <\n__SP_LT 4;"
         "int cs = (__CASE_KW + ((long)\"s\"));"
         "int cn = (__NUM_KW + ((long)\"s\"));"
         "int tp = (__TID_PRE + tid + 1); pthread_t tid = 0;"
         "long r_tid = (long)tid;"
         "sm(&vm); sf_num(&vn); sf_num(&__NUM1); badv(\"%ld\", 1L);"
         "if(sh && cs && cn && tp && r_tid){}}"),
        ("struct S2 { long unsigned int __RB_S2; };"
         "struct __CONST_KW { int cx; };"
         "void f(struct S2 *s2){"
         "long ok=1, __STAR_ONLY, v2=(long)\"s\";"
         "long ok2=1, __NUM123; long badp = 1 + __RP;"
         "s2->x = (long)\"s\"; if(ok&&v2&&ok2&&badp){}"
         "long v_ns = (long)\"s\"; if(v_ns){}"
         "long v_ns = 1, u_tail = 1 + __NOSEMI_END; }"),
        ("int f(int u_unk, size_t s){"
         "long r = (long)(u_unk->__NUM1);"
         "int c1 = (int)(void *)__COMMA_ONE;"
         "void *c2 = (void *)__ASSIGN_ONE;"
         "void *vp = (void *)__LB_RAW;"
         "if (r && c1 && c2 && vp && s) { return 1 << 2; }"
         "{ s = 1 << 2 + __NOSEMI_END; } return 0; }")};
    static const char *const k_fault_tus[] = {
        "void f(void *p) { long a = 1, b = (long)p; if (a + b) {} }\n",
        ("static void sf(long *p); static void sf(long *p) { if (p) *p = 0; }\n"
         "void f(void *q) { for (long v = (long)q; v; v = 0) sf(&v); }\n"),
        ("int printf(const char *, ...);\n"
         "void f(int b) { printf(\"%ld\", (size_t)b + 1); }\n"),
        ("typedef int MyTdF; int foo(int);\n"
         "void f(void *p) { long w = (long)p, v = (long)p; if (foo(0) & w) {}"
         " if (0) &v; do &v; while ((MyTdF)&v && (int)&v && 0); }\n"),
        ("size_t g_sz = 7;\n"
         "void f(size_t s) { s = (s & ~(1U)) & ~((uintptr_t)3) & ~5ULL & "
         "~g_sz; }\n"),
        ("int g_i = 1;\n"
         "void f(void) { void *a = (void *)0xdead, *b = (void *)(g_i); if (a "
         "&& b) {} }\n"),
        ("void *zmalloc(size_t n);\n"
         "uint64_t f(uint64_t u, int b) { size_t s = (1 << b) * sizeof(int) + "
         "((1 << b) * u);\n"
         "  void *p = zmalloc(1 << b); if (p && s) u += 1 << b; return 1 << b; "
         "}\n"),
        "struct B { int value; };\nlong f(struct B *b) { return "
        "(long)b->value; }\n",
        "#define ALIGN_F(_a, p) ((long)p)\nint x;\n"};
    char cov_tu[3600];
    size_t ti;

    ASSERT(CDD_SNPRINTF(cov_tu, sizeof(cov_tu), "%s%s%s%s%s%s%s%s", k_c1, k_c1b,
                        k_c2, k_c3, k_c4, k_c4b, k_c5a, k_c5b) > 0);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(cov_tu), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out, "(unsigned long)b->value") != NULL);
    ASSERT(strstr(out, "(uintptr_t)b->pt_v") != NULL);
    ASSERT(strstr(out, "unsigned long ua_s = { 1 }; uintptr_t ub_s =") != NULL);
    ASSERT(strstr(out, "(void *)(uintptr_t)u32_v") != NULL);
    ASSERT(strstr(out, "(void *)(intptr_t)i32_v") != NULL);
    free(out);
    out = NULL;

    for (ti = 0; ti < sizeof(k_72_tiny) / sizeof(k_72_tiny[0]); ti++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_72_tiny[ti]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    for (ti = 0; ti < sizeof(k_72_trim) / sizeof(k_72_trim[0]); ti++) {
      size_t saved_sz;
      size_t tr;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_72_trim[ti]), &tree));
      saved_sz = tree->base_tokens->size;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      for (tr = 1; tr < saved_sz; tr++) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_72_trim[ti]), &tree));
        tree->base_tokens->size = saved_sz - tr;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        tree->base_tokens->size = saved_sz;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }

    for (ti = 0; ti < sizeof(k_72_mut) / sizeof(k_72_mut[0]); ti++) {
      size_t mi;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_72_mut[ti]), &tree));
      for (mi = 0; mi < tree->base_tokens->size; mi++) {
        cdd_token_t *bt = tree->base_tokens->tokens;
        cdd_token_t *mt = &bt[mi];
        if (mt->length == 6 && memcmp(mt->start, "__AMP0", 6) == 0 && mi == 1) {
          bt[0].kind = CDD_TOKEN_OTHER;
          bt[0].start = (const uint8_t *)"&";
          bt[0].length = 1;
          bt[1].start = (const uint8_t *)"g_t0";
          bt[1].length = 4;
        } else if (mt->length == 9 && memcmp(mt->start, "__RP_AMP0", 9) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_RPAREN;
          bt[0].start = (const uint8_t *)")";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_OTHER;
          bt[1].start = (const uint8_t *)"&";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_IDENTIFIER;
          bt[2].start = (const uint8_t *)"g_u1";
          bt[2].length = 4;
          bt[3].kind = CDD_TOKEN_SEMICOLON;
          bt[3].start = (const uint8_t *)";";
          bt[3].length = 1;
          bt[4].kind = CDD_TOKEN_SEMICOLON;
          bt[4].start = (const uint8_t *)";";
          bt[4].length = 1;
        } else if (mt->length == 11 &&
                   memcmp(mt->start, "__CAST_AMP0", 11) == 0 && mi == 1) {
          bt[0].kind = CDD_TOKEN_LPAREN;
          bt[0].start = (const uint8_t *)"(";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_KEYWORD_INT;
          bt[1].start = (const uint8_t *)"int";
          bt[1].length = 3;
          bt[2].kind = CDD_TOKEN_RPAREN;
          bt[2].start = (const uint8_t *)")";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_OTHER;
          bt[3].start = (const uint8_t *)"&";
          bt[3].length = 1;
          bt[4].kind = CDD_TOKEN_IDENTIFIER;
          bt[4].start = (const uint8_t *)"g_u0";
          bt[4].length = 4;
        } else if (mt->length == 10 &&
                   memcmp(mt->start, "__LP0_CAST", 10) == 0 && mi == 1) {
          bt[0].kind = CDD_TOKEN_LPAREN;
          bt[0].start = (const uint8_t *)"(";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_LPAREN;
          bt[1].start = (const uint8_t *)"(";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_IDENTIFIER;
          bt[2].start = (const uint8_t *)"long";
          bt[2].length = 4;
          bt[3].kind = CDD_TOKEN_RPAREN;
          bt[3].start = (const uint8_t *)")";
          bt[3].length = 1;
          bt[4].kind = CDD_TOKEN_STRING;
          bt[4].start = (const uint8_t *)"\"s\"";
          bt[4].length = 3;
          bt[5].kind = CDD_TOKEN_RPAREN;
          bt[5].start = (const uint8_t *)")";
          bt[5].length = 1;
        } else if (mt->length == 5 && memcmp(mt->start, "__VP0", 5) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_KEYWORD_INT;
          bt[0].start = (const uint8_t *)"int";
          bt[0].length = 3;
          bt[1].kind = CDD_TOKEN_IDENTIFIER;
          bt[1].start = (const uint8_t *)"void";
          bt[1].length = 4;
          bt[2].kind = CDD_TOKEN_STAR;
          bt[2].start = (const uint8_t *)"*";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_RPAREN;
          bt[3].start = (const uint8_t *)")";
          bt[3].length = 1;
          bt[4].kind = CDD_TOKEN_NUMBER;
          bt[4].start = (const uint8_t *)"0xdead";
          bt[4].length = 6;
          bt[5].kind = CDD_TOKEN_SEMICOLON;
          bt[5].start = (const uint8_t *)";";
          bt[5].length = 1;
          bt[6].kind = CDD_TOKEN_SEMICOLON;
          bt[6].start = (const uint8_t *)";";
          bt[6].length = 1;
        } else if (mt->length == 7 && memcmp(mt->start, "__CALL0", 7) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_IDENTIFIER;
          bt[0].start = (const uint8_t *)"fn";
          bt[0].length = 2;
          bt[1].kind = CDD_TOKEN_LPAREN;
          bt[1].start = (const uint8_t *)"(";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_OTHER;
          bt[2].start = (const uint8_t *)"&";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_IDENTIFIER;
          bt[3].start = (const uint8_t *)"g_c0";
          bt[3].length = 4;
          bt[4].kind = CDD_TOKEN_RPAREN;
          bt[4].start = (const uint8_t *)")";
          bt[4].length = 1;
        } else if (mt->length == 10 &&
                   memcmp(mt->start, "__PAR_AMP0", 10) == 0 && mi == 1) {
          bt[0].kind = CDD_TOKEN_LPAREN;
          bt[0].start = (const uint8_t *)"(";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_OTHER;
          bt[1].start = (const uint8_t *)"&";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_IDENTIFIER;
          bt[2].start = (const uint8_t *)"g_p0";
          bt[2].length = 4;
          bt[3].kind = CDD_TOKEN_RPAREN;
          bt[3].start = (const uint8_t *)")";
          bt[3].length = 1;
        } else if (mt->length == 6 && memcmp(mt->start, "__COM0", 6) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_NUMBER;
          bt[0].start = (const uint8_t *)"0";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_COMMA;
          bt[1].start = (const uint8_t *)",";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_OTHER;
          bt[2].start = (const uint8_t *)"&";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_IDENTIFIER;
          bt[3].start = (const uint8_t *)"g_z0";
          bt[3].length = 4;
          bt[4].kind = CDD_TOKEN_COMMA;
          bt[4].start = (const uint8_t *)",";
          bt[4].length = 1;
          bt[5].kind = CDD_TOKEN_NUMBER;
          bt[5].start = (const uint8_t *)"0";
          bt[5].length = 1;
        } else if (mt->length == 8 && memcmp(mt->start, "__GFIRST", 8) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_IDENTIFIER;
          bt[0].start = (const uint8_t *)"g_first";
          bt[0].length = 7;
          bt[1].kind = CDD_TOKEN_SEMICOLON;
          bt[1].start = (const uint8_t *)";";
          bt[1].length = 1;
        } else if (mt->length == 5 && memcmp(mt->start, "__SF0", 5) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_IDENTIFIER;
          bt[0].start = (const uint8_t *)"sf";
          bt[0].length = 2;
          bt[1].kind = CDD_TOKEN_LPAREN;
          bt[1].start = (const uint8_t *)"(";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_NUMBER;
          bt[2].start = (const uint8_t *)"0";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_RPAREN;
          bt[3].start = (const uint8_t *)")";
          bt[3].length = 1;
        } else if (mt->length == 6 && memcmp(mt->start, "__AND0", 6) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_IDENTIFIER;
          bt[0].start = (const uint8_t *)"a";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_OTHER;
          bt[1].start = (const uint8_t *)"&";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_TILDE;
          bt[2].start = (const uint8_t *)"~";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_NUMBER;
          bt[3].start = (const uint8_t *)"1U";
          bt[3].length = 2;
          bt[4].kind = CDD_TOKEN_SEMICOLON;
          bt[4].start = (const uint8_t *)";";
          bt[4].length = 1;
          bt[5].kind = CDD_TOKEN_SEMICOLON;
          bt[5].start = (const uint8_t *)";";
          bt[5].length = 1;
        } else if (mt->length == 5 && memcmp(mt->start, "__SH0", 5) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_NUMBER;
          bt[0].start = (const uint8_t *)"1";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_LT;
          bt[1].start = (const uint8_t *)"<";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_LT;
          bt[2].start = (const uint8_t *)"<";
          bt[2].length = 1;
          bt[2].leading_trivia = NULL;
          bt[3].kind = CDD_TOKEN_NUMBER;
          bt[3].start = (const uint8_t *)"2";
          bt[3].length = 1;
        } else if (mt->length == 6 && memcmp(mt->start, "__PSH0", 6) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_LPAREN;
          bt[0].start = (const uint8_t *)"(";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_NUMBER;
          bt[1].start = (const uint8_t *)"1";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_LT;
          bt[2].start = (const uint8_t *)"<";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_LT;
          bt[3].start = (const uint8_t *)"<";
          bt[3].length = 1;
          bt[3].leading_trivia = NULL;
          bt[4].kind = CDD_TOKEN_NUMBER;
          bt[4].start = (const uint8_t *)"2";
          bt[4].length = 1;
          bt[5].kind = CDD_TOKEN_RPAREN;
          bt[5].start = (const uint8_t *)")";
          bt[5].length = 1;
        } else if (mt->length == 7 && memcmp(mt->start, "__EQSH0", 7) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_ASSIGN;
          bt[0].start = (const uint8_t *)"=";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_NUMBER;
          bt[1].start = (const uint8_t *)"1";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_LT;
          bt[2].start = (const uint8_t *)"<";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_LT;
          bt[3].start = (const uint8_t *)"<";
          bt[3].length = 1;
          bt[3].leading_trivia = NULL;
          bt[4].kind = CDD_TOKEN_NUMBER;
          bt[4].start = (const uint8_t *)"2";
          bt[4].length = 1;
        } else if (mt->length == 8 && memcmp(mt->start, "__AEQSH0", 8) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_IDENTIFIER;
          bt[0].start = (const uint8_t *)"a";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_ASSIGN;
          bt[1].start = (const uint8_t *)"=";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_NUMBER;
          bt[2].start = (const uint8_t *)"1";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_LT;
          bt[3].start = (const uint8_t *)"<";
          bt[3].length = 1;
          bt[4].kind = CDD_TOKEN_LT;
          bt[4].start = (const uint8_t *)"<";
          bt[4].length = 1;
          bt[4].leading_trivia = NULL;
          bt[5].kind = CDD_TOKEN_NUMBER;
          bt[5].start = (const uint8_t *)"2";
          bt[5].length = 1;
        } else if (mt->length == 9 && memcmp(mt->start, "__TOPRET0", 9) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_KEYWORD_RETURN;
          bt[0].start = (const uint8_t *)"return";
          bt[0].length = 6;
          bt[1].kind = CDD_TOKEN_NUMBER;
          bt[1].start = (const uint8_t *)"1";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_LT;
          bt[2].start = (const uint8_t *)"<";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_LT;
          bt[3].start = (const uint8_t *)"<";
          bt[3].length = 1;
          bt[3].leading_trivia = NULL;
          bt[4].kind = CDD_TOKEN_NUMBER;
          bt[4].start = (const uint8_t *)"2";
          bt[4].length = 1;
        } else if (mt->length == 8 && memcmp(mt->start, "__ANONFN", 8) == 0) {
          mt->kind = CDD_TOKEN_NUMBER;
          mt->start = (const uint8_t *)"123";
          mt->length = 3;
        } else if (mt->length == 8 && memcmp(mt->start, "__TOP_BR", 8) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_SEMICOLON;
          bt[0].start = (const uint8_t *)";";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_RBRACE;
          bt[1].start = (const uint8_t *)"}";
          bt[1].length = 1;
        } else if (mt->length == 9 && memcmp(mt->start, "__TOP_LB0", 9) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_LBRACE;
          bt[0].start = (const uint8_t *)"{";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_RBRACE;
          bt[1].start = (const uint8_t *)"}";
          bt[1].length = 1;
        } else if (mt->length == 9 && memcmp(mt->start, "__TID_PRE", 9) == 0 &&
                   mi + 1 < tree->base_tokens->size) {
          bt[mi + 1].kind = CDD_TOKEN_IDENTIFIER;
          bt[mi + 1].start = (const uint8_t *)"pre_id";
          bt[mi + 1].length = 6;
        } else if (mt->length == 10 &&
                   memcmp(mt->start, "__CONST_KW", 10) == 0 && mi > 0) {
          bt[mi - 1].kind = CDD_TOKEN_IDENTIFIER;
          bt[mi - 1].start = (const uint8_t *)"const";
          bt[mi - 1].length = 5;
        } else if (mt->length == 8 && memcmp(mt->start, "__NUM_KW", 8) == 0 &&
                   mi + 1 < tree->base_tokens->size) {
          mt->kind = CDD_TOKEN_SEMICOLON;
          mt->start = (const uint8_t *)";";
          mt->length = 1;
          bt[mi + 1].kind = CDD_TOKEN_KEYWORD_INT;
          bt[mi + 1].start = (const uint8_t *)"int";
          bt[mi + 1].length = 3;
        } else if (mt->length == 9 && memcmp(mt->start, "__CASE_KW", 9) == 0 &&
                   mi + 1 < tree->base_tokens->size) {
          mt->kind = CDD_TOKEN_SEMICOLON;
          mt->start = (const uint8_t *)";";
          mt->length = 1;
          bt[mi + 1].kind = CDD_TOKEN_KEYWORD_CASE;
          bt[mi + 1].start = (const uint8_t *)"case";
          bt[mi + 1].length = 4;
        } else if (mt->length == 4 && memcmp(mt->start, "__LB", 4) == 0) {
          if (mi > 0 && bt[mi - 1].length == 3 &&
              memcmp(bt[mi - 1].start, "int", 3) == 0) {
            bt[mi - 1].kind = CDD_TOKEN_SEMICOLON;
            bt[mi - 1].start = (const uint8_t *)";";
            bt[mi - 1].length = 1;
          }
          mt->kind = CDD_TOKEN_LBRACE;
          mt->start = (const uint8_t *)"{";
          mt->length = 1;
        } else if (mt->length == 4 && memcmp(mt->start, "__RB", 4) == 0) {
          if (mi > 0 && bt[mi - 1].length == 3 &&
              memcmp(bt[mi - 1].start, "int", 3) == 0) {
            bt[mi - 1].kind = CDD_TOKEN_SEMICOLON;
            bt[mi - 1].start = (const uint8_t *)";";
            bt[mi - 1].length = 1;
          }
          mt->kind = CDD_TOKEN_RBRACE;
          mt->start = (const uint8_t *)"}";
          mt->length = 1;
        } else if (mt->length == 8 && memcmp(mt->start, "__LB_RAW", 8) == 0) {
          mt->kind = CDD_TOKEN_LBRACE;
          mt->start = (const uint8_t *)"{";
          mt->length = 1;
        } else if (mt->length == 8 && memcmp(mt->start, "__RB_RAW", 8) == 0) {
          mt->kind = CDD_TOKEN_RBRACE;
          mt->start = (const uint8_t *)"}";
          mt->length = 1;
        } else if (mt->length == 7 && memcmp(mt->start, "__RB_S2", 7) == 0 &&
                   mi + 2 < tree->base_tokens->size) {
          mt->kind = CDD_TOKEN_RBRACE;
          mt->start = (const uint8_t *)"}";
          mt->length = 1;
          bt[mi + 2].kind = CDD_TOKEN_SEMICOLON;
          bt[mi + 2].start = (const uint8_t *)";";
          bt[mi + 2].length = 1;
        } else if (mt->length == 9 && memcmp(mt->start, "__LBRK_FN", 9) == 0 &&
                   mi + 1 < tree->base_tokens->size) {
          bt[mi + 1].kind = CDD_TOKEN_LBRACKET;
          bt[mi + 1].start = (const uint8_t *)"[";
          bt[mi + 1].length = 1;
        } else if (mt->length == 8 && memcmp(mt->start, "__L_ATTR", 8) == 0 &&
                   mi > 0 && bt[mi - 1].length == 5 &&
                   memcmp(bt[mi - 1].start, "const", 5) == 0) {
          bt[mi - 1].start = (const uint8_t *)"long";
          bt[mi - 1].length = 4;
          mt->start = (const uint8_t *)"__attr";
          mt->length = 6;
        } else if (mt->length == 4 && memcmp(mt->start, "__RP", 4) == 0) {
          if (mi > 0 && bt[mi - 1].kind == CDD_TOKEN_ASSIGN) {
            bt[mi - 1].kind = CDD_TOKEN_RPAREN;
            bt[mi - 1].start = (const uint8_t *)")";
            bt[mi - 1].length = 1;
          }
          mt->kind = CDD_TOKEN_RPAREN;
          mt->start = (const uint8_t *)")";
          mt->length = 1;
        } else if (mt->length == 6 && memcmp(mt->start, "__SEMI", 6) == 0) {
          mt->kind = CDD_TOKEN_SEMICOLON;
          mt->start = (const uint8_t *)";";
          mt->length = 1;
        } else if (mt->length == 7 && memcmp(mt->start, "__COLON", 7) == 0 &&
                   mi >= 3) {
          /* `(0 + __COLON)` -> `; 0 : ;` */
          bt[mi - 3].kind = CDD_TOKEN_SEMICOLON;
          bt[mi - 3].start = (const uint8_t *)";";
          bt[mi - 3].length = 1;
          bt[mi - 1].kind = CDD_TOKEN_COLON;
          bt[mi - 1].start = (const uint8_t *)":";
          bt[mi - 1].length = 1;
          mt->kind = CDD_TOKEN_SEMICOLON;
          mt->start = (const uint8_t *)";";
          mt->length = 1;
          bt[mi + 1].kind = CDD_TOKEN_NUMBER;
          bt[mi + 1].start = (const uint8_t *)"0";
          bt[mi + 1].length = 1;
        } else if (mt->length == 4 && memcmp(mt->start, "__TD", 4) == 0 &&
                   mi >= 2) {
          bt[mi - 1].kind = CDD_TOKEN_IDENTIFIER;
          bt[mi - 1].start = (const uint8_t *)"typedef";
          bt[mi - 1].length = 7;
        } else if (mt->length == 12 &&
                   memcmp(mt->start, "__EMPTY_CAST", 12) == 0 &&
                   mi + 1 < tree->base_tokens->size) {
          mt->kind = CDD_TOKEN_RPAREN;
          mt->start = (const uint8_t *)")";
          mt->length = 1;
          bt[mi + 1].kind = CDD_TOKEN_OTHER;
          bt[mi + 1].start = (const uint8_t *)"&";
          bt[mi + 1].length = 1;
          bt[mi + 3].kind = CDD_TOKEN_LPAREN;
          bt[mi + 3].start = (const uint8_t *)"(";
          bt[mi + 3].length = 1;
        } else if (mt->length == 12 &&
                   memcmp(mt->start, "__NOSEMI_FOR", 12) == 0) {
          size_t fk_s = mi;
          while (fk_s > 0 && bt[fk_s].kind != CDD_TOKEN_LPAREN) {
            if (bt[fk_s].kind == CDD_TOKEN_SEMICOLON) {
              bt[fk_s].kind = CDD_TOKEN_PLUS;
              bt[fk_s].start = (const uint8_t *)"+";
              bt[fk_s].length = 1;
            }
            fk_s--;
          }
        } else if (mt->length == 10 &&
                   memcmp(mt->start, "__FOR_SEMI", 10) == 0 && mi > 0) {
          bt[mi - 1].kind = CDD_TOKEN_SEMICOLON;
          bt[mi - 1].start = (const uint8_t *)";";
          bt[mi - 1].length = 1;
          mt->start = (const uint8_t *)"for";
          mt->length = 3;
        } else if (mt->length == 12 &&
                   memcmp(mt->start, "__NOSEMI_END", 12) == 0 &&
                   mi + 1 < tree->base_tokens->size) {
          bt[mi + 1].kind = CDD_TOKEN_NUMBER;
          bt[mi + 1].start = (const uint8_t *)"0";
          bt[mi + 1].length = 1;
        } else if (mt->length == 7 && memcmp(mt->start, "__NO_RP", 7) == 0 &&
                   mi + 1 < tree->base_tokens->size) {
          bt[mi + 1].kind = CDD_TOKEN_NUMBER;
          bt[mi + 1].start = (const uint8_t *)"0";
          bt[mi + 1].length = 1;
        } else if (mt->length == 6 && memcmp(mt->start, "__DOT2", 6) == 0 &&
                   mi > 0) {
          bt[mi - 1].kind = CDD_TOKEN_DOT;
          bt[mi - 1].start = (const uint8_t *)".";
          bt[mi - 1].length = 1;
          mt->kind = CDD_TOKEN_DOT;
          mt->start = (const uint8_t *)".";
          mt->length = 1;
        } else if (mt->length == 11 &&
                   memcmp(mt->start, "__STAR_ONLY", 11) == 0) {
          mt->kind = CDD_TOKEN_STAR;
          mt->start = (const uint8_t *)"*";
          mt->length = 1;
        } else if (mt->length == 8 && memcmp(mt->start, "__NUM123", 8) == 0) {
          mt->kind = CDD_TOKEN_NUMBER;
          mt->start = (const uint8_t *)"123";
          mt->length = 3;
        } else if (mt->length == 6 && memcmp(mt->start, "__NUM1", 6) == 0) {
          mt->kind = CDD_TOKEN_NUMBER;
          mt->start = (const uint8_t *)"1";
          mt->length = 1;
        } else if (mt->length == 7 && memcmp(mt->start, "__SP_LT", 7) == 0) {
          mt->kind = CDD_TOKEN_LT;
          mt->start = (const uint8_t *)"<";
          mt->length = 1;
        } else if (mt->length == 11 &&
                   memcmp(mt->start, "__COMMA_ONE", 11) == 0) {
          mt->kind = CDD_TOKEN_COMMA;
          mt->start = (const uint8_t *)",";
          mt->length = 1;
        } else if (mt->length == 12 &&
                   memcmp(mt->start, "__ASSIGN_ONE", 12) == 0) {
          mt->kind = CDD_TOKEN_ASSIGN;
          mt->start = (const uint8_t *)"=";
          mt->length = 1;
        } else if (mt->length == 6 && memcmp(mt->start, "return", 6) == 0 &&
                   mi + 1 < tree->base_tokens->size && bt[mi + 1].length == 1 &&
                   bt[mi + 1].start[0] == '1') {
          mt->kind = CDD_TOKEN_IDENTIFIER;
          mt->start = (const uint8_t *)"retxxx";
          mt->length = 6;
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

#ifdef CDD_BUILD_TESTS
    {
      int fk;
      size_t fti;
      for (fti = 0; fti < sizeof(k_fault_tus) / sizeof(k_fault_tus[0]); fti++) {
        for (fk = 1; fk <= 1800; fk++) {
          int rem = 0;
          cdd_c_error_t mrc;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_fault_tus[fti]), &tree));
          g_cdd_step_fail = fk;
          mrc = cdd_transform_msvc(tree, &cfg);
          rem = g_cdd_step_fail;
          g_cdd_step_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (mrc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 40; fk++) {
          int rem = 0;
          cdd_c_error_t mrc;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_fault_tus[fti]), &tree));
          g_gnu_replace_fail = fk;
          mrc = cdd_transform_msvc(tree, &cfg);
          rem = g_gnu_replace_fail;
          g_gnu_replace_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (mrc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 60; fk++) {
          int rem = 0;
          cdd_c_error_t mrc;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_fault_tus[fti]), &tree));
          g_cdd_alloc_fail = fk;
          mrc = cdd_transform_msvc(tree, &cfg);
          rem = g_cdd_alloc_fail;
          g_cdd_alloc_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (mrc == CDD_C_SUCCESS && rem > 0)
            break;
        }
      }
      for (fk = 1; fk <= 4500; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(cov_tu), &tree));
        g_cdd_step_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 150; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(cov_tu), &tree));
        g_gnu_replace_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 150; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(cov_tu), &tree));
        g_cdd_te_fail_step = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_te_fail_step;
        g_cdd_te_fail_step = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
#endif
  }

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 16000; fk++) {
      int rem = 0;
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      g_cdd_step_fail = fk;
      mrc = cdd_transform_msvc(tree, &cfg);
      rem = g_cdd_step_fail;
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 150; fk++) {
      int rem = 0;
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      g_gnu_malloc_fail = fk;
      mrc = cdd_transform_msvc(tree, &cfg);
      rem = g_gnu_malloc_fail;
      g_gnu_malloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 150; fk++) {
      int rem = 0;
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      g_gnu_replace_fail = fk;
      mrc = cdd_transform_msvc(tree, &cfg);
      rem = g_gnu_replace_fail;
      g_gnu_replace_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 5 Section 7.3: `_Atomic` pointer memory API cast
 * hygiene (`C4090`) and incomplete-array-pointer `Elem (*param)[]` bound
 * normalization (`C4048`).
 * @return greatest_test_res
 */
TEST test_msvc_port_ws5_7_3_atomic_and_array_ptrs(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  const char *s73_a =
      "typedef unsigned long size_t;\n"
      "void free(void *p);\n"
      "void zfree(void *p);\n"
      "void zfree_usable(void *p, size_t *u);\n"
      "void *realloc(void *p, size_t n);\n"
      "void *zrealloc(void *p, size_t n);\n"
      "void *zrealloc_usable(void *p, size_t n, size_t *u);\n"
      "void *ztryrealloc(void *p, size_t n);\n"
      "void *ztryrealloc_usable(void *p, size_t n, size_t *u);\n"
      "void *extend_to_usable(void *p, size_t n);\n";
  const char *s73_b =
      "void *memset(void *p, int c, size_t n);\n"
      "void *memcpy(void *d, const void *s, size_t n);\n"
      "void *memmove(void *d, const void *s, size_t n);\n"
      "int memcmp(const void *a, const void *b, size_t n);\n"
      "struct queue { _Atomic(void *) *buffer; int plain; };\n"
      "struct Vtbl { void (*free)(void *); };\n"
      "struct ExtHolder { _Atomic(int) *ext_buf; atomic_uchar ext_arr[4]; };\n";
  const char *s73_c =
      "void test_mem(struct queue *q, struct queue qv, struct Vtbl *vt,\n"
      "              struct UnexpandedQ *uq, _Atomic int *ap,\n"
      "              atomic_int *aip, int *np) {\n"
      "  _Atomic int av = 0;\n"
      "  size_t u = 0;\n"
      "  int idx[2] = {0, 1};\n"
      "  zfree(q->buffer);\n"
      "  zfree(qv.buffer);\n"
      "  free(ap);\n"
      "  zfree_usable(aip, &u);\n"
      "  ap = realloc(ap, 8);\n"
      "  ap = zrealloc(ap, 8);\n"
      "  ap = zrealloc_usable(ap, 8, &u);\n";
  const char *s73_d =
      "  ap = ztryrealloc(ap, 8);\n"
      "  ap = ztryrealloc_usable(ap, 8, &u);\n"
      "  ap = extend_to_usable(ap, 8);\n"
      "  memset(&av, 0, sizeof(av));\n"
      "  memcpy(q->buffer, ap, (size_t)idx[0] + sizeof(int));\n"
      "  memmove(ap, aip, 4);\n"
      "  if (memcmp(q->buffer, aip, 4) == 0) {}\n"
      "  free((void *)ap);\n"
      "  if (memcmp((const void *)ap, (const void *)aip, 4) == 0) {}\n"
      "  free(np);\n"
      "  vt->free(ap);\n"
      "  zfree(uq->ext_buf);\n"
      "  zfree(uq->ext_arr);\n"
      "}\n";
  const char *s73_e = "struct NetHolder { char h_pref[2][24]; };\n"
                      "extern char (*g_ext_inc)[];\n"
                      "static char (*g_src16)[16];\n"
                      "static void initReplyIOV(char (*prefixes)[]);\n"
                      "static void initReplyIOV(char (*prefixes)[]) {\n"
                      "  char (*cur)[24] = prefixes;\n"
                      "  if (cur) {}\n"
                      "}\n"
                      "static void assignBodyIOV(char (*p2)[]) {\n"
                      "  char (*loc)[16];\n"
                      "  loc = p2;\n"
                      "  if (loc) {}\n"
                      "}\n";
  const char *s73_f = "static void polyIOV(int tag, char (*pp)[]) {\n"
                      "  if (tag && pp) {}\n"
                      "}\n"
                      "static void unresIOV(char (*ub)[]) { if (ub) {} }\n"
                      "void useIOV(struct NetHolder *nh) {\n"
                      "  char pref24[4][24];\n"
                      "  char pref32[4][32];\n"
                      "  char (*dst_ext)[24] = g_ext_inc;\n"
                      "  char (*dst_mis)[24] = g_src16;\n"
                      "  char (*dst_same)[24] = dst_ext;\n"
                      "  initReplyIOV(pref24);\n"
                      "  initReplyIOV((nh->h_pref));\n"
                      "  polyIOV(1, pref24);\n"
                      "  polyIOV(2, pref32);\n"
                      "  unresIOV();\n"
                      "  if (dst_mis && dst_same) {}\n"
                      "}\n";
  char full_73[3600];

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;

  ASSERT(CDD_SNPRINTF(full_73, sizeof(full_73), "%s%s%s%s%s%s", s73_a, s73_b,
                      s73_c, s73_d, s73_e, s73_f) > 0);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(full_73), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 7.3.1 assertions */
  ASSERT(strstr(out, "zfree((void *)(q->buffer));") != NULL);
  ASSERT(strstr(out, "zfree((void *)(qv.buffer));") != NULL);
  ASSERT(strstr(out, "free((void *)(ap));") != NULL);
  ASSERT(strstr(out, "zfree_usable((void *)(aip), &u);") != NULL);
  ASSERT(strstr(out, "memset((void *)(&av), 0, sizeof(av));") != NULL);
  ASSERT(strstr(out, "memcpy((void *)(q->buffer), (const void *)(ap),") !=
         NULL);
  ASSERT(strstr(out, "memmove((void *)(ap), (const void *)(aip), 4);") != NULL);
  ASSERT(
      strstr(out, "memcmp((const void *)(q->buffer), (const void *)(aip),") !=
      NULL);
  /* Already-cast and non-atomic arguments remain untouched */
  ASSERT(strstr(out, "free((void *)ap);") != NULL);
  ASSERT(strstr(out, "memcmp((const void *)ap, (const void *)aip, 4)") != NULL);
  ASSERT(strstr(out, "free(np);") != NULL);
  ASSERT(strstr(out, "vt->free(ap);") != NULL);
  /* Fallback TU token scan for unexpanded outer struct */
  ASSERT(strstr(out, "zfree((void *)(uq->ext_buf));") != NULL);
  ASSERT(strstr(out, "zfree((void *)(uq->ext_arr));") != NULL);

  /* 7.3.3 assertions */
  ASSERT(strstr(out, "static void initReplyIOV(char (*prefixes)[24]);") !=
         NULL);
  ASSERT(strstr(out, "static void initReplyIOV(char (*prefixes)[24]) {") !=
         NULL);
  ASSERT(strstr(out, "static void assignBodyIOV(char (*p2)[16]) {") != NULL);
  ASSERT(strstr(out, "static void polyIOV(int tag, char (*pp)[24]) {") != NULL);
  ASSERT(strstr(out, "polyIOV(2, (char (*)[24])(void *)(pref32));") != NULL);
  ASSERT(
      strstr(out, "char (*dst_ext)[24] = (char (*)[24])(void *)(g_ext_inc);") !=
      NULL);
  ASSERT(
      strstr(out, "char (*dst_mis)[24] = (char (*)[24])(void *)(g_src16);") !=
      NULL);
  ASSERT(strstr(out, "char (*dst_same)[24] = dst_ext;") != NULL);
  free(out);
  out = NULL;

  /* Edge shapes & NULL-config SDK header detection (`#include <io.h>`) */
  {
    static const char *const k_73_edges[] = {
        ("#include <io.h>\n"
         "void zfree(void *p) { if (p) {} }\n"
         "void *zrealloc_usable(void *, int, int, int);\n"
         "void f(void) { _Atomic int a1 = 0, *a2 = 0;\n"
         "  zfree(a2); a2 = zrealloc_usable(a2, 8, 0, 1); if (a1) {} }\n"),
        ("MY_DECL(_Atomic int *unk_ap, *unk_ap2);\n"
         "MY_DECL(_Atomic int unk_av); MY_DECL(int unk_plain);\n"
         "void zfree(void *p); void *memset(void *, int, unsigned long);\n"
         "void f(int *np) {\n"
         "  zfree(unk_ap); zfree(unk_ap2); zfree(unk_plain); zfree(0);\n"
         "  zfree(*np); zfree(sizeof np);\n"
         "  memset(&unk_av, 0, 4); memset(&unk_plain, 0, 4);\n"
         "  zfree(); zfree(1 + 2);\n"
         "}\n"),
        ("void f_pre(struct UnkQ *uq, struct UnkQ uqv) {\n"
         "  uq->unk_p = 0; uqv.unk_p = 0;\n"
         "}\n"
         "void dummy_rb(void) {}\n"
         "MY_DECL(_Atomic int *unk_p);\n"
         "struct UnkHolder { _Atomic int non_at_sc; unsigned int *plain_m; };\n"
         "void zfree(void *p);\n"
         "void f2(struct UnkQ *uq, struct UnkQ uqv) {\n"
         "  zfree(uqv.unk_p); zfree(uq->non_at_sc); zfree(uq->plain_m);\n"
         "  zfree((void *)uq->unk_p);\n"
         "}\n"),
        ("struct NH2 { char hp[2][24]; };\n"
         "extern char g_2d[sizeof(int[2])][8 + sizeof(int[2])];\n"
         "static char (*g_p2d)[8 + sizeof(int[2])];\n"
         "int *g_pnl; int (*g_fpn)(int); int (*g_afp[2])(int);\n"
         "static void fn2d(int (*cb)(int), char (*p)[]) { if (cb && p) {} }\n"
         "void *g_ref = (void *)fn2d;\n"
         "void caller2d(struct NH2 nhv) {\n"
         "  char a1d[4]; int r = (int)(void *)fn2d;\n"
         "  fn2d(0, g_2d); fn2d(0, g_p2d); fn2d(0, a1d); fn2d(0, 1 + 2);\n"
         "  fn2d(0, g_pnl); fn2d(0, g_fpn); fn2d(0, g_afp);\n"
         "  fn2d(0, nhv.hp); if (r) {}\n"
         "}\n"),
        ("static void poly2(int a, char (*p)[]) {\n"
         "  char (*x)[8] = p; char (*x2)[8] = p; char (*eb)[] = p;\n"
         "  char (*xn)[8 + sizeof(int[2])] = p; char (*y)[12];\n"
         "  int b = 0; void *vp_l; vp_l = p; a = b;\n"
         "  { y = p; } y = p; if (y) { y = p; } y = p;\n"
         "  a = 1; x = x2; if (a && x && xn && eb && vp_l) {}\n"
         "}\n"),
        ("void fn_shapes(int a[4], unsigned long int b[4],\n"
         "               const unsigned long int c[],\n"
         "               unsigned long int (d)[], int (*(*e))[], int (**g)[]) "
         "{\n"
         "  if (a && b && c && d && e && g) {}\n"
         "}\n"),
        ("unsigned int a0[2] = g_i;\n"
         "static char (*g_s16)[16]; extern char (*g_ei)[];\n"
         "void c2_pass2(void) {\n"
         "  char (*ap[2])[12];\n"
         "  int ea[] = g_i; int (pa)[2] = g_i; int (**ppa)[2] = g_i;\n"
         "  char (*d1)[24] = g_s16, (*d2)[24] = ap[0];\n"
         "  { char (*dl)[24] = g_s16; { int z = 0; if (z) {} }\n"
         "    char (*dr)[24] = g_ei; if (dl && dr && ea[0] && pa[0] && ppa &&\n"
         "                              d1 && d2) {} }\n"
         "}\n"),
        ("static void poly0(char (*p)[]) {\n"
         "  char (*x)[8] = p; char (*y)[12] = p; if (x && y) {}\n"
         "}\n"
         "void c2_poly(void) {\n"
         "  char b8[2][8]; char b12[2][12]; char (*ap[2])[12];\n"
         "  int pref = (int)(void *)poly0;\n"
         "  poly0(); poly0((char (*)[8])b12); poly0(b8);\n"
         "  poly0(b12); poly0(ap[0]);\n"
         "  if (pref) {}\n"
         "}\n")};
    size_t ei;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_73_edges[0]), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    for (ei = 0; ei < sizeof(k_73_edges) / sizeof(k_73_edges[0]); ei++) {
      size_t saved_sz;
      size_t tr;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_73_edges[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      saved_sz = tree->base_tokens->size;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      for (tr = 1; tr < saved_sz; tr++) {
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_73_edges[ei]), &tree));
        tree->base_tokens->size = saved_sz - tr;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        tree->base_tokens->size = saved_sz;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

#ifdef CDD_BUILD_TESTS
  {
    static const char *const k_73_faults[] = {
        ("struct Q { _Atomic(void *) *b; }; void zfree(void *p);\n"
         "void f(struct Q *q) { zfree(q->b); }\n"),
        ("static char (*gs)[16];\n"
         "static void pf(int t, char (*p)[]) { char (*c)[24] = p; char "
         "(*d)[24];\n"
         "  d = p; if (t && c && d) {} }\n"
         "void u(void) { char a[2][24]; char b[2][32]; char (*x)[24] = gs;\n"
         "  pf(1, a); pf(2, b); if (x) {} }\n")};
    int fk;
    size_t fi;
    for (fi = 0; fi < sizeof(k_73_faults) / sizeof(k_73_faults[0]); fi++) {
      for (fk = 1; fk <= 1500; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_73_faults[fi]), &tree));
        g_cdd_step_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_73_faults[fi]), &tree));
        g_gnu_replace_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_73_faults[fi]), &tree));
        g_cdd_te_fail_step = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_te_fail_step;
        g_cdd_te_fail_step = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 5 Section 7.4: `__assume(0);` after terminal
 * constant-false `assert(0)` (`C4715`), `NDEBUG`-safe `assert(<side_effect>)`
 * hoisting (`C4700`), and stack `struct`/`union` read-before-init zeroing
 * (`C4700` / `/RTCu`).
 * @return greatest_test_res
 */
TEST test_msvc_port_ws5_7_4_assert_and_struct_zero_init(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  const char *s74_a = "void assert(int c);\n"
                      "void serverAssert(int c);\n"
                      "void redisAssert(int c);\n"
                      "void valkeyAssert(int c);\n"
                      "int side_init(int *out);\n"
                      "void void_fn(int x) { if (x) { assert(0); } }\n"
                      "void *ptr_fn(int x) {\n"
                      "  if (x == 1) return 0;\n"
                      "  else assert(0 && \"unreach\");\n"
                      "}\n";
  const char *s74_b =
      "int sw_fn(int k) {\n"
      "  switch (k) {\n"
      "  case 0: assert(false); case 1: serverAssert(!1); break;\n"
      "  case 2: redisAssert(!\"msg\"); default: valkeyAssert(\"m\" && 0);\n"
      "  }\n"
      "}\n"
      "int more_cf(int k) {\n"
      "  if (k == 0) assert(!(true));\n"
      "  else if (k == 1) { assert(!TRUE); }\n"
      "  if (k == 2) { assert(!k); assert((k && 1) && k); assert(0); k = 3; }\n"
      "  return k;\n"
      "}\n";
  const char *s74_c = "int test_hoist(int a) {\n"
                      "  int tid;\n"
                      "  int cnt = 1;\n"
                      "  int expr_ctx = (1, assert(side_init(&cnt) == 0), 2);\n"
                      "  assert(side_init(&tid) == 0);\n"
                      "  if (a > 0) assert((a = side_init(&tid)) == 0);\n"
                      "  else assert(++cnt > 0);\n"
                      "  assert(cnt-- > 0);\n"
                      "  assert(a + +cnt > -5);\n"
                      "  assert(sizeof(int) == 4 && alignof(int) > 0);\n"
                      "  return tid + expr_ctx;\n"
                      "}\n";
  const char *s74_d = "typedef struct quicklistEntry {\n"
                      "  int sz;\n"
                      "  int arr[2][2];\n"
                      "  struct { int sub_k; } sub;\n"
                      "} quicklistEntry;\n"
                      "struct ExplicitS { int f; quicklistEntry e_ok5; };\n"
                      "union ExplicitU { int u; };\n"
                      "void qlInit(quicklistEntry *e);\n"
                      "struct ExplicitS test_structs(struct ExplicitS *ptr) {\n"
                      "  struct LocalDef { int lm; };\n"
                      "  quicklistEntry entry;\n"
                      "  const struct ExplicitS s_chain, *p_skip;\n";
  const char *s74_e1 =
      "  union ExplicitU u_rmw;\n"
      "  struct ExplicitS s_ret;\n"
      "  quicklistEntry e_ok1, e_ok2, e_ok3, e_ok4, e_ok5;\n"
      "#define TMP_M74 1\n"
      "  int sz = entry.sz;\n"
      "  int ck = s_chain.e_ok5.arr[0][1] + s_chain.e_ok5.sub.sub_k;\n"
      "  qlInit(&entry);\n"
      "  u_rmw.u += 1;\n";
  const char *s74_e2 =
      "  qlInit(&e_ok1); sz += e_ok1.sz;\n"
      "  qlInit(&(e_ok2)); sz += e_ok2.sz;\n"
      "  sz += (int)sizeof(e_ok3) + (int)sizeof e_ok3; e_ok3 = entry;\n"
      "  e_ok4.sz = 1; e_ok4.arr[0][0] = 2; sz += e_ok4.sz;\n"
      "  sz += ptr->e_ok5.sz; qlInit(&e_ok5);\n"
      "  if (sz && ck && p_skip) {}\n"
      "  return s_ret;\n"
      "}\n";
  char full_74[3600];

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;

  ASSERT(CDD_SNPRINTF(full_74, sizeof(full_74), "%s%s%s%s%s%s", s74_a, s74_b,
                      s74_c, s74_d, s74_e1, s74_e2) > 0);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(full_74), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 7.4.1 assertions */
  ASSERT(strstr(out, "void void_fn(int x) { if (x) { assert(0); } }") != NULL);
  ASSERT(strstr(out, "else { assert(0 && \"unreach\");\n#if defined(_MSC_VER)\n"
                     "__assume(0);") != NULL);
  ASSERT(
      strstr(out, "serverAssert(!1);\n#if defined(_MSC_VER)\n__assume(0);") !=
      NULL);
  ASSERT(
      strstr(
          out,
          "valkeyAssert(\"m\" && 0);\n#if defined(_MSC_VER)\n__assume(0);") !=
      NULL);
  ASSERT(
      strstr(out, "{ assert(!(true));\n#if defined(_MSC_VER)\n__assume(0);") !=
      NULL);
  ASSERT(strstr(out, "assert(!TRUE);\n#if defined(_MSC_VER)\n__assume(0);") !=
         NULL);
  /* Non-terminal `assert(0); k = 3;` untouched */
  ASSERT(strstr(out, "assert(0); k = 3;") != NULL);

  /* 7.4.2 assertions */
  ASSERT(strstr(out, "{ int __awm_assert_ok = (side_init(&tid) == 0) ? 1 : 0; "
                     "if (!__awm_assert_ok) { assert(__awm_assert_ok); } }") !=
         NULL);
  ASSERT(strstr(out, "{ int __awm_assert_ok = (++cnt > 0) ? 1 : 0;") != NULL);
  ASSERT(strstr(out, "{ int __awm_assert_ok = (cnt-- > 0) ? 1 : 0;") != NULL);
  /* Pure expressions and comma-expression context NOT hoisted */
  ASSERT(strstr(out, "assert(a + +cnt > -5);") != NULL);
  ASSERT(strstr(out, "assert(sizeof(int) == 4 && alignof(int) > 0);") != NULL);
  ASSERT(strstr(out, "(1, assert(side_init(&cnt) == 0), 2)") != NULL);

  /* 7.4.3 assertions */
  ASSERT(strstr(out, "quicklistEntry entry = {0};") != NULL);
  ASSERT(strstr(out, "const struct ExplicitS s_chain = {0}, *p_skip;") != NULL);
  ASSERT(strstr(out, "union ExplicitU u_rmw = {0};") != NULL);
  ASSERT(strstr(out, "struct ExplicitS s_ret = {0};") != NULL);
  ASSERT(strstr(out, "quicklistEntry e_ok1, e_ok2, e_ok3, e_ok4, e_ok5;") !=
         NULL);
  free(out);
  out = NULL;

  /* Trim, edge shapes, mutation & fault-injection sweeps */
  {
    static const char *const k_74_edges[] = {
        ("int assert(int c);\n"
         "int more_cf2(int k) {\n"
         "  int assert_v = 0; assert = 1;\n"
         "  if (k == 0) { assert(!((1 + 2))); assert(!2); assert(!fals); }\n"
         "  if (k == 1) { assert(1 & &k); assert(); }\n"
         "  if (k == 2) { assert(0); while (0) {} }\n"
         "  { assert_v = assert(0) + 1; }\n"
         "  switch (k) { case 0: assert(side_init(&k) == 0); break; }\n"
         "  { assert(side_init(&k) == 0); }\n"
         "  { { k = 1; } assert(side_init(&k) == 0); }\n"
         "  assert(1 + (2) > 0);\n"
         "  return k + assert_v;\n"
         "}\n"),
        ("union U74 { int u; }; typedef union U74 MyUTd; typedef int MyITd;\n"
         "int six_fn(struct ExplicitS s);\n"
         "int se74(int idx[2]) {\n"
         "  struct FwdTag; const int;\n"
         "  int "
         "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa=1;"
         "\n"
         "  MyUTd utd; MyITd itd;\n"
         "  struct ExplicitS ak[2], (*fp)(int), si, sf;\n"
         "  "
         "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa=2;"
         "\n"
         "  if (ak[0].f && fp && itd) {}\n"
         "  return utd.u + si.e_ok5.arr[idx[0]][1] + six_fn(sf);\n"
         "}\n"
         "int g_after_74 = 0;\n"),
        "int f_trim_as(int x) { assert(0) + 1; assert(side_init(&x) == 0); "
        "return x; }\n"};
    size_t ei;
    for (ei = 0; ei < sizeof(k_74_edges) / sizeof(k_74_edges[0]); ei++) {
      size_t saved_sz;
      size_t tr;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_74_edges[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      saved_sz = tree->base_tokens->size;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      for (tr = 1; tr < saved_sz; tr++) {
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_74_edges[ei]), &tree));
        tree->base_tokens->size = saved_sz - tr;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        tree->base_tokens->size = saved_sz;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
    /* Unclosed `assert((0` inside function body via 1-to-1 post-parse mutation
     */
    {
      size_t mi;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "int f_uncl(void) { assert(0); }\n"),
                              &tree));
      for (mi = 0; mi < tree->base_tokens->size; mi++) {
        if (tree->base_tokens->tokens[mi].kind == CDD_TOKEN_RPAREN &&
            tree->base_tokens->tokens[mi - 1].length == 1 &&
            tree->base_tokens->tokens[mi - 1].start[0] == '0') {
          tree->base_tokens->tokens[mi].kind = CDD_TOKEN_NUMBER;
          tree->base_tokens->tokens[mi].start = (const uint8_t *)"0";
          tree->base_tokens->tokens[mi].length = 1;
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

#ifdef CDD_BUILD_TESTS
  {
    static const char *const k_74_faults[] = {
        ("int side(int *p); void assert(int c);\n"
         "int f(int k) { int t; assert(side(&t) == 0);\n"
         "  if (k == 1) return t;\n"
         "  else if (k == 2) assert(!(true));\n"
         "  else if (k == 3) assert(\"u\" && (0));\n"
         "  else assert(0 && \"u\"); }\n"),
        "struct S { int x; }; int f(void) { struct S s; return s.x; }\n"};
    int fk;
    size_t fi;
    for (fi = 0; fi < sizeof(k_74_faults) / sizeof(k_74_faults[0]); fi++) {
      for (fk = 1; fk <= 1500; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_74_faults[fi]), &tree));
        g_cdd_step_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_74_faults[fi]), &tree));
        g_gnu_malloc_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_74_faults[fi]), &tree));
        g_gnu_replace_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_74_faults[fi]), &tree));
        g_cdd_alloc_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 5 Section 7.5: Win32 SDK macro-collision
 * identifier hygiene, TU-local Safe-CRT `*_s` renaming, `#define` redefinition
 * & `C4273`/`C4067`/`C5106` hygiene, `stat`/`lstat`/`fstat` function-pointer
 * rewriting, and GNU string auto-declarations (`mempcpy`..`strsignal`).
 * @return greatest_test_res
 */
TEST test_msvc_port_ws5_7_5_sdk_safecrt_preproc_posix_ptrs(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  char *out2 = NULL;

  /* 1. 7.5.1 SDK collisions + 7.5.2a TU-local `*_s` renaming + 7.5.4a `stat`
        function pointers + 7.5.4b `posix-strings.h` under `with_awm` */
  {
    static const char *const k_75_awm[] = {
        ("struct interface;\n"
         "enum ESdk { VOID = 0, IGNORE = 1, STRICT = 2, DIFFERENCE = 3,\n"
         "            TRANSPARENT = 4, OBJ_BITMAP = 5, SSIZE_MAX = 6,\n"
         "            INPUT = 7, UCHAR = 8, USHORT = 9, ULONG = 10,\n"
         "            FLOAT = 11, UINT = 12 };\n"
         "int use_sdk(struct interface *p, int small, int near, int far,\n"
         "            int min, int max) {\n"
         "  return p ? (small + near + far + min + max) : 0;\n"
         "}\n"),
        ("#define strcpy_s custom_strcpy_s_mac\n"
         "#define CALL_PS(x) printf_s(\"printf_s\", 'a', x, strcpy_s, "
         "other_id)\n"
         "#define PLAIN_M 42\n"
         "struct printf_s { struct InnerPs { int y; } in; int printf_s; };\n"
         "union printf_s { int x; };\n"
         "enum printf_s { E_PS_TAG = 1 };\n"
         "static typedef int strcat_s;\n"
         "static int strcpy_s = 0;\n"
         "static short strtok_s;\n"
         "static long fopen_s = 1, bsearch_s[2], (*qsort_s)(int) = 0;\n"),
        ("static void printf_s(const char *restrict fmt, int c, int v, int "
         "s2,\n"
         "                     int o) {\n"
         "  if (fmt && c && v && s2 && o) {}\n"
         "}\n"
         "int call_crt_s(struct printf_s *p, struct printf_s v) {\n"
         "  int a_s = 1, custom_fn_s = 2, other_id = 3;\n"
         "  CALL_PS(a_s);\n"
         "  printf_s(\"fmt\", 'b', custom_fn_s, 0, other_id);\n"
         "  return (int)fopen_s + (int)strtok_s + (int)bsearch_s[0] +\n"
         "         p->printf_s + v.printf_s;\n"
         "}\n"),
        ("#define WRAP5 (int)\n"
         "#define WRP4 (int)\n"
         "struct stat { int st_size; };\n"
         "union stat { int u; };\n"
         "enum stat { E_ST_TAG = 1 };\n"
         "struct StatOps { int stat; };\n"
         "int stat(const char *p, struct stat *sb);\n"
         "int lstat(const char *p, struct stat *sb);\n"
         "int fstat(int fd, struct stat *sb);\n"),
        ("int test_stat_ptrs(int cond, const char *path, struct StatOps *op,\n"
         "                   struct StatOps ov) {\n"
         "  struct stat sb;\n"
         "  int (*statf)(const char *, struct stat *) = stat;\n"
         "  int (*sf2)(const char *, struct stat *) = cond ? stat : lstat;\n"
         "  int (*ff)(int, struct stat *) = &fstat;\n"
         "  int w54 = WRAP5 stat + WRP4 lstat;\n"
         "  if (cond == 9) { int stat = 5; return stat + w54; }\n"),
        ("  if (cond == 7) { typedef int lstat; lstat tx = 1; return tx; }\n"
         "  if (cond == 6) { enum { fstat = 2 }; return fstat; }\n"
         "  { fstat: ; }\n"
         "  lstat:\n"
         "  if (cond == 8) goto stat;\n"
         "stat:\n"
         "  return stat(path, &sb) + lstat(path, &sb) + fstat(0, &sb) +\n"
         "         (statf != 0) + (sf2 != 0) + (ff != 0) + op->stat + "
         "ov.stat;\n"
         "}\n"),
        ("char *test_gnu_strs_awm(char *d, const char *s) {\n"
         "  void *p1 = mempcpy(d, s, 2);\n"
         "  void *p2 = memrchr(s, 'a', 2);\n"
         "  char *p3 = strchrnul(s, 'a');\n"
         "  char *p4 = stpcpy(d, s);\n"
         "  char *p5 = stpncpy(d, s, 2);\n"
         "  char *p6 = strsignal(1);\n"
         "  return (p1 && p2 && p3 && p4 && p5) ? p6 : d;\n"
         "}\n")};
    char buf_awm[3800];
    size_t ci;
    size_t pos = 0;

    for (ci = 0; ci < sizeof(k_75_awm) / sizeof(k_75_awm[0]); ci++) {
      size_t cl = strlen(k_75_awm[ci]);
      memcpy(buf_awm + pos, k_75_awm[ci], cl);
      pos += cl;
    }
    buf_awm[pos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(buf_awm), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* 7.5.1 SDK collisions */
    ASSERT(strstr(out, "#undef VOID\n") != NULL);
    ASSERT(strstr(out, "#define VOID __awm_tu_VOID") == NULL);
    ASSERT(strstr(out, "#undef IGNORE\n") != NULL);
    ASSERT(strstr(out, "#undef STRICT\n") != NULL);
    ASSERT(strstr(out, "#undef DIFFERENCE\n") != NULL);
    ASSERT(strstr(out, "#undef TRANSPARENT\n") != NULL);
    ASSERT(strstr(out, "#undef OBJ_BITMAP\n") != NULL);
    ASSERT(strstr(out, "#undef SSIZE_MAX\n") != NULL);
    ASSERT(strstr(out, "#undef interface\n") != NULL);
    ASSERT(strstr(out, "#undef small\n") != NULL);
    ASSERT(strstr(out, "#undef near\n") != NULL);
    ASSERT(strstr(out, "#undef far\n") != NULL);
    ASSERT(strstr(out, "#undef min\n") != NULL);
    ASSERT(strstr(out, "#undef max\n") != NULL);
    ASSERT(strstr(out, "#define INPUT __awm_tu_INPUT\n") != NULL);
    ASSERT(strstr(out, "#define UCHAR __awm_tu_UCHAR\n") != NULL);
    ASSERT(strstr(out, "#define USHORT __awm_tu_USHORT\n") != NULL);
    ASSERT(strstr(out, "#define ULONG __awm_tu_ULONG\n") != NULL);
    ASSERT(strstr(out, "#define FLOAT __awm_tu_FLOAT\n") != NULL);
    ASSERT(strstr(out, "#define UINT __awm_tu_UINT\n") != NULL);

    /* 7.5.2a TU-local `*_s` renaming */
    ASSERT(strstr(out, "static void __awm_tu_printf_s(") != NULL);
    ASSERT(strstr(out, "__awm_tu_printf_s(\"printf_s\", 'a', x, strcpy_s, "
                       "other_id)") != NULL);
    ASSERT(strstr(out, "__awm_tu_fopen_s") != NULL);
    ASSERT(strstr(out, "__awm_tu_strtok_s") != NULL);
    ASSERT(strstr(out, "__awm_tu_bsearch_s") != NULL);
    ASSERT(strstr(out, "__awm_tu_qsort_s") != NULL);
    ASSERT(strstr(out, "__awm_tu_strcat_s") == NULL);
    ASSERT(strstr(out, "__awm_tu_strcpy_s") == NULL);
    ASSERT(strstr(out, "int printf_s; };") != NULL);
    ASSERT(strstr(out, "p->printf_s + v.printf_s") != NULL);

    /* 7.5.4a `stat`/`lstat`/`fstat` value/function-pointer rewriting */
    ASSERT(strstr(out, "= posix_stat_func;") != NULL);
    ASSERT(strstr(out, "cond ? posix_stat_func : posix_lstat;") != NULL);
    ASSERT(strstr(out, "= &posix_fstat;") != NULL);
    ASSERT(strstr(out, "int stat = 5; return stat + w54;") != NULL);
    ASSERT(strstr(out, "goto stat;\nstat:") != NULL);
    ASSERT(strstr(out, "op->stat + ov.stat") != NULL);

    /* 7.5.4b `posix-strings.h` injection & idempotency when re-parsed */
    ASSERT(strstr(out, "#include \"posix-strings.h\"\n") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Verify `has_pstr_inc == 1` skip when `"posix-strings.h"` is present */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#include \"posix-strings.h\"\n"
                                "char *f(char *d, const char *s) { return "
                                "stpcpy(d, s); }\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    {
      const char *first_inc = strstr(out, "posix-strings.h");
      ASSERT(first_inc != NULL);
      ASSERT(strstr(first_inc + 15, "posix-strings.h") == NULL);
    }
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. 7.5.3b-e `#define` redefinition hygiene (`C4005`), `C4273` dllimport
        linkage, vtable `(*close)` & `(s->close)` protection, and 7.5.4b
        portable ISO C GNU string shims under `CDD_TARGET_PROFILE_MSVC_MODERN`
        (without `--with-auto-win-msvc`) */
  {
    char sup_buf[512];
    static const char *const k_75_mod[] = {
        ("#define _USE_MATH_DEFINES\n"
         "#ifdef OTHER_GUARD\n#define WIN32_LEAN_AND_MEAN 1\n#endif\n"
         "#ifdef NOMINMAX\n#define NOMINMAX\n#endif\n"
         "#if 1\n#endif\n"
         "#define static_assert(e, m) typedef char __sa[(e)?1:-1]\n"
         "#define close closesocket   \n"
         "#define ioctl ioctlsocket\n"
         "#define poll xoll\n"
         "#define socket socket\n"
         "#define send (my_send_fn)\n"
         "#define recv my_recv + 1\n"
         "#define freeaddrinfo\n"
         "#define closesocket "
         "very_long_target_identifier_exceeding_sixty_four_chars_"
         "0123456789012\n"
         "#define connect(a, b, c) my_connect(a, b, c)\n"),
        ("#undef bind\n#define bind my_bind\n"
         "#ifdef listen\n#undef listen\n#endif\n#define listen my_listen\n"
         "#ifdef X_END\nint g_x_end;\n#endif\n#define recvfrom my_rf\n"
         "#undef \n#define sendto my_st\n"
         "#undef OTHER_UNDEF\n#define putc my_putc\n"
         "#undef FOOX /* cmt */\n#define FILE struct my_out\n"
         "#warning not_an_undef_directive\n#define printf my_out1fmt\n"),
        ("#define GLOB_ALTDIRFUNC 0x20\n"
         "#define DUP_SAME 1   \n#define DUP_SAME 1\n"
         "#define DUP_DIFF 1\n#define DUP_DIFF 2\n"
         "#ifdef IN_PP_C\n#define IN_PP_M 1\n#endif\n"
         "#undef "
         "VERY_LONG_UNDEF_NAME_EXCEEDING_SIXTY_FOUR_CHARACTERS_0123456789012\n"
         "#undef DUP_UNDEF\n#define DUP_UNDEF 1\n"
         "#undef DUP_UNDEF\n#define DUP_UNDEF 2\n"),
        ("struct VkFuncs {\n"
         "  void (*close)(void *);\n"
         "  int (*read)(void *, void *, unsigned int);\n"
         "  int (*write)(void *);\n"
         "};\n"
         "int mkdir(const char *p, int m);\n"
         "void call_vk(struct VkFuncs *s, struct VkFuncs v, int fd) {\n"
         "  mkdir(\"d\", 0755);\n"
         "  s->close(s);\n"
         "  v.close(&v);\n"
         "  close(fd);\n"
         "}\n"),
        ("extern int errno;\n"
         "extern int errnx;\n"
         "extern int errno = 0;\n"
         "extern char *tzname[];\n"
         "extern long timezone;\n"
         "extern int daylight;\n"
         "extern int daylighx;\n"
         "extern int timezone(int tz);\n"
         "extern int ext_inline_fn(void) { return 0; }\n"
         "int g_arr_init[2] = {1, 2};\n"
         "int g_par_init = (1);\n"
         "int "
         "very_long_initialized_global_variable_name_over_sixty_four_012345678"
         " = 1;\n"),
        ("int __declspec;\n"
         "__declspec(align(8)) int g_aligned_v = 0;\n"
         "__declspec(dllimport, noinline) int f_dn_imp(void);\n"
         "__declspec(dllimport) int (*fp_ret_imp(int a))(int b);\n"
         "__declspec(dllimport) int (paren_only_imp)(int a);\n"
         "__declspec(dllimport) int g_eq_par_imp = __declspec + (1 + 2);\n"
         "__declspec(dllimport) void (*g_fp_imp)(int) = 0;\n"
         "__declspec(dllimport) int;\n"
         "__declspec(dllimport) int "
         "very_long_dllimport_symbol_name_exceeding_sixty_four_chars_01234567("
         "void);\n"),
        ("__declspec(dllimport) int my_exp_fn(int x) { return x; }\n"
         "__declspec(dllimport) int my_proto_fn(int x);\n"
         "int my_proto_fn(int x) { return x + 1; }\n"
         "__declspec(dllimport) int my_exp_var = 42;\n"
         "__declspec(dllimport) extern int my_split_var;\n"
         "int my_split_var = 7;\n"),
        ("__declspec(dllimport) int ext_only_fn(int x);\n"
         "__declspec(dllimport) extern int ext_only_var;\n"
         "#include <stddef.h>\n"
         "#define WRP5X (int)(long)\n"
         "int (paren_fn_def)(int a) { return a; }\n"
         "int pre_cb_proto(\n#define IN_PROTO_M 1\nint (*cb)(int));\n"
         "int _strdux(const char *s);\n"
         "char *strdup(const char *s);\n"
         "char *strdup(const char *s) { return (char *)s; }\n"),
        ("int _putenv(const char *s) { return s ? 0 : -1; }\n"
         "static char *getcwd(char *b, int n) { return n > 0 ? b : 0; }\n"
         "char *use_portable_gnu_strs(char *d, const char *s, int c) {\n"
         "  void *p1 = mempcpy(d, s, 1);\n"
         "  void *p2 = memrchr(s, 'x', 1);\n"
         "  char *p3 = strchrnul(s, 'x');\n"),
        ("  char *p5 = stpncpy(d, s, 1);\n"
         "  char *p6 = strsignal(1);\n"
         "  int prod_s = c * (int)(long)stpcpy + WRP5X stpcpy + 1;\n"
         "  if (c) *stpcpy(d, s) = '\\0';\n"
         "  else stpcpy(d, s);\n"
         "  return (p1 && p2 && p3 && p5 && prod_s && getcwd(d, 1)) ? p6 : d;\n"
         "}\n")};
    char buf_mod[6800];
    size_t ci;
    size_t pos = 0;

    CDD_SNPRINTF(sup_buf, sizeof(sup_buf),
                 "#define %s%s 1\n#define %s%s 1\n"
                 "#define %s%s 1\n#define %s%s 1\n"
                 "#define _CRT_CUSTOM_KEEP 1\n#define _CRT_TINY 1\n",
                 "_CRT_SECURE", "_NO_WARNINGS", "_CRT_NONSTDC", "_NO_DEPRECATE",
                 "_WINSOCK_DEPRECATED", "_NO_WARNINGS", "_WINSOCK_OTHER",
                 "_NO_DEPRECATE");
    pos = strlen(sup_buf);
    memcpy(buf_mod, sup_buf, pos);
    for (ci = 0; ci < sizeof(k_75_mod) / sizeof(k_75_mod[0]); ci++) {
      size_t cl = strlen(k_75_mod[ci]);
      memcpy(buf_mod + pos, k_75_mod[ci], cl);
      pos += cl;
    }
    buf_mod[pos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(buf_mod), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* CRT/Winsock warning-suppression `#define`s stripped; custom kept */
    ASSERT(strstr(out, "_NO_WARNINGS") == NULL);
    ASSERT(strstr(out, "_NO_DEPRECATE") == NULL);
    ASSERT(strstr(out, "#define _CRT_CUSTOM_KEEP 1") != NULL);

    /* `_USE_MATH_DEFINES`, `WIN32_LEAN_AND_MEAN`, `NOMINMAX`, `static_assert`
     */
    ASSERT(strstr(out, "#ifndef _USE_MATH_DEFINES\n#define _USE_MATH_DEFINES\n"
                       "#endif") != NULL);
    ASSERT(strstr(out, "#ifndef WIN32_LEAN_AND_MEAN\n#define "
                       "WIN32_LEAN_AND_MEAN 1\n#endif") != NULL);
    ASSERT(strstr(out, "#ifndef NOMINMAX\n#ifndef NOMINMAX") == NULL);
    ASSERT(strstr(out, "__STDC_VERSION__ >= 201112L") != NULL);
    ASSERT(strstr(out, "#elif !defined(static_assert)\n#define "
                       "static_assert(e, m)") != NULL);

    /* Winsock, stdio, `GLOB_ALTDIRFUNC`, duplicate `#define`, & vtable safety
     */
    ASSERT(strstr(out, "#ifdef close\n#undef close\n#endif\n"
                       "#define close(_a1) closesocket(_a1)") != NULL);
    ASSERT(strstr(out, "#ifdef ioctl\n#undef ioctl\n#endif\n"
                       "#define ioctl(_a1, _a2, _a3) "
                       "ioctlsocket(_a1, _a2, _a3)") != NULL);
    ASSERT(strstr(out, "#ifdef socket\n#undef socket\n#endif\n"
                       "#define socket socket") != NULL);
    ASSERT(strstr(out, "#ifdef send\n#undef send\n#endif\n"
                       "#define send (my_send_fn)") != NULL);
    ASSERT(strstr(out, "#ifdef connect\n#undef connect\n#endif\n"
                       "#define connect(a, b, c) my_connect(a, b, c)") != NULL);
    ASSERT(strstr(out, "#ifdef bind\n#undef bind") == NULL);
    ASSERT(strstr(out, "#ifdef listen\n#undef listen\n#endif\n#ifdef listen") ==
           NULL);
    ASSERT(strstr(out, "#ifdef FILE\n#undef FILE\n#endif") != NULL);
    ASSERT(strstr(out, "#ifdef printf\n#undef printf\n#endif") != NULL);
    ASSERT(strstr(out, "#ifdef GLOB_ALTDIRFUNC\n#undef GLOB_ALTDIRFUNC\n"
                       "#endif") != NULL);
    ASSERT(strstr(out, "#ifdef DUP_SAME") == NULL);
    ASSERT(strstr(out, "#ifdef DUP_DIFF\n#undef DUP_DIFF\n#endif") != NULL);
    ASSERT(strstr(out, "#ifdef DUP_UNDEF") == NULL);
    ASSERT(strstr(out, "void (*close)(void *);") != NULL);
    ASSERT(strstr(out, "(s->close)(s);") != NULL);
    ASSERT(strstr(out, "(v.close)(&v);") != NULL);
    ASSERT(strstr(out, " close(fd);") != NULL);
    ASSERT(strstr(out, "_close(") == NULL);

    /* `C4273` linkage fixes (note `raw_msvc` lowers `strdup` -> `_strdup`) */
    ASSERT(strstr(out, "#if !defined(_MSC_VER) && !defined(errno)\nextern int "
                       "errno;\n#endif") != NULL);
    ASSERT(strstr(out, "#include <time.h>") != NULL);
    ASSERT(strstr(out, "extern int timezone(int tz);") != NULL);
    ASSERT(strstr(out, "__declspec(dllexport) int my_exp_fn(int x)") != NULL);
    ASSERT(strstr(out, "__declspec(dllexport) int my_proto_fn(int x);") !=
           NULL);
    ASSERT(strstr(out, "__declspec(dllexport) int my_exp_var = 42;") != NULL);
    ASSERT(strstr(out, "__declspec(dllexport) extern int my_split_var;") !=
           NULL);
    ASSERT(strstr(out, "__declspec(dllimport) int ext_only_fn(int x);") !=
           NULL);
    ASSERT(strstr(out, "__declspec(dllimport) extern int ext_only_var;") !=
           NULL);
    ASSERT(strstr(out, "__awm_tu_") != NULL);
    ASSERT(strstr(out, "#undef _putenv\n#define _putenv __awm_tu__putenv\n") !=
           NULL);
    ASSERT(strstr(out, "__awm_tu_getcwd") == NULL);

    /* 7.5.4b portable ISO C GNU string shims */
    ASSERT(strstr(out, "#define mempcpy __cdd_mempcpy") != NULL);
    ASSERT(strstr(out, "#define memrchr __cdd_memrchr") != NULL);
    ASSERT(strstr(out, "#define strchrnul __cdd_strchrnul") != NULL);
    ASSERT(strstr(out, "#define stpcpy __cdd_stpcpy") != NULL);
    ASSERT(strstr(out, "#define stpncpy __cdd_stpncpy") != NULL);
    ASSERT(strstr(out, "#define strsignal __cdd_strsignal") != NULL);

    /* Idempotency re-run on already-transformed output */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(out), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out2));
    ASSERT(strstr(out2, "__awm_tu___awm_tu_") == NULL);
    ASSERT(strstr(out2, "#elif !defined(static_assert)\n#if ") == NULL);
    free(out2);
    out2 = NULL;
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 3. User-declared / member-only GNU string identifiers skip shim injection +
        token-0 / EOF / >32 `#define`s / >32 `init_vars` edge branches */
  {
    static const char *const k_decl_gnu =
        "#define mempcpy custom_mempcpy\n"
        "typedef char *my_str_td;\n"
        "struct mempcpy { int memrchr; };\n"
        "union mempcpy { int x; };\n"
        "enum mempcpy { E_MP_TAG = 1 };\n"
        "static my_str_td stpcpy;\n"
        "const char * const restrict strsignal(int sig);\n"
        "static int strchrnul[2];\n"
        "static int memrchr = 1;\n"
        "static int stpncpy, g_ag = 2;\n"
        "int chk_dg(struct mempcpy *m, struct mempcpy v, int stpcpy) {\n"
        "  int xm = g_ag * stpcpy + 1;\n"
        "  return xm ? (m->memrchr + v.memrchr + strchrnul[0] + stpncpy + "
        "memrchr) : 0;\n"
        "}\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_decl_gnu), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "__CDD_STR_INL") == NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* Token-0 & EOF boundary micro-TUs */
  {
    static const char *const k_tok0_tus[] = {
        "printf_s(int x); static int printf_s(int x) { return x; }\n",
        "#define _USE_MATH_DEFINES\nint g_m0;\n",
        "#define static_assert(e, m) typedef char __sa0[(e)?1:-1]\n",
        "#define close closesocket\n",
        "stat; int (*g_sf0)(void) = (int (*)(void))stat",
        "stpcpy",
        "int stpcpy",
        "__declspec(dllimport) int g_eof_imp",
        ("__declspec(dllimport) int g_rp_unb = 1; int _putenv(const char *s) "
         "{ return s ? 0 : 1; }\n"),
        ("int _putenv(const char *s) { return s ? 0 : 1; }\n"),
        ("(_putenv)(const char *s);\n"
         "int _putenv(const char *s) { return s ? 0 : 1; }\n"),
        ("typedef int __awm_tu_ret_t;\n"
         "__awm_tu_ret_t _putenv(const char *s) { return s ? 0 : 1; }\n"),
        ("static void printf_s(char *restrict p) { if (p) {} }\n"
         "char *restrict *stpcpy(char *d, const char *s);\n"),
        ("int chk_gnu_rp(int stpcpy) { return stpcpy; }\n")};
    size_t bi;
    for (bi = 0; bi < sizeof(k_tok0_tus) / sizeof(k_tok0_tus[0]); bi++) {
      size_t ti;
      memset(&cfg, 0, sizeof(cfg));
      if (bi == 4)
        cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
      else if (bi == 12) {
        cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
        cfg.target_c89 = 1;
      } else
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_tok0_tus[bi]), &tree));
      if (bi == 8) {
        for (ti = 0; ti < tree->base_tokens->size; ti++) {
          if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_ASSIGN) {
            tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RPAREN;
            tree->base_tokens->tokens[ti].start = (const uint8_t *)")";
            tree->base_tokens->tokens[ti].length = 1;
            break;
          }
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    /* Truncated `extern long timezone` at EOF (`sk == n`) */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("extern long timezone;\n"),
                            &tree));
    tree->base_tokens->size--;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    tree->base_tokens->size++;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  {
    char many_defs[2400];
    size_t mpos = 0;
    int k;
    size_t ti;
    for (k = 0; k < 35; k++) {
      mpos += (size_t)CDD_SNPRINTF(many_defs + mpos, sizeof(many_defs) - mpos,
                                   "#define TOP_M_%d %d\nint g_iv_%d = %d;\n",
                                   k, k, k, k);
    }
    mpos += (size_t)CDD_SNPRINTF(
        many_defs + mpos, sizeof(many_defs) - mpos,
        "#define VERY_LONG_DEFINE_IDENTIFIER_OVER_SIXTY_FOUR_CHARS_"
        "012345678901234 1\n"
        "#define BAD_D1 1\n#define BAD_D2 1\n#define BAD_D3 1\n"
        "#define BAD_D4(x 1\n"
        "#undef \n#line 1\n"
        "int mkdir(const char *p, int m);\n"
        "static void printf_s(int x) { if (x) mkdir(\"a\", 0755); }\n"
        "char *strdup(const char *s) { return (char *)s; }\n");
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(many_defs), &tree));
    for (ti = 0; ti < tree->base_tokens->size; ti++) {
      cdd_token_t *tk = &tree->base_tokens->tokens[ti];
      if (tk->kind == CDD_TOKEN_PREPROC_DEFINE && tk->length >= 14 &&
          memcmp(tk->start, "#define BAD_D1", 14) == 0) {
        tk->start = (const uint8_t *)"not_hash";
        tk->length = 8;
      } else if (tk->kind == CDD_TOKEN_PREPROC_DEFINE && tk->length >= 14 &&
                 memcmp(tk->start, "#define BAD_D2", 14) == 0) {
        tk->start = (const uint8_t *)"#notdef";
        tk->length = 7;
      } else if (tk->kind == CDD_TOKEN_PREPROC_DEFINE && tk->length >= 14 &&
                 memcmp(tk->start, "#define BAD_D3", 14) == 0) {
        tk->start = (const uint8_t *)"#shrt";
        tk->length = 5;
      } else if (tk->kind == CDD_TOKEN_OTHER && tk->length >= 5 &&
                 memcmp(tk->start, "#line", 5) == 0) {
        tk->start = (const uint8_t *)"not_undef_tok";
        tk->length = 13;
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

#ifdef CDD_BUILD_TESTS
  {
    char sup_f[128];
    char fault_b[1024];
    static const char *const k_75_faults[] = {
        ("enum E { VOID = 0, UCHAR = 1 };\n"
         "#define CALL_PS(x) printf_s(\"q\", 'a', x, y)\n"
         "#define UNCH_M 1\n"
         "static void printf_s(const char *s, int c, int x, int y) {\n"
         "  if (s && c && x && y) {}\n}\n"
         "struct stat { int x; };\n"
         "int stat(const char *p, struct stat *s);\n"
         "int (*g_sf)(const char *, struct stat *) = stat;\n"
         "char *f_gs(char *d, const char *s) { return stpcpy(d, s); }\n"),
        ("#undef U_F\n#pragma once\n"
         "extern int errno;\nextern long timezone;\n"
         "__declspec(dllimport) int exp_f(void) { return 1; }\n"
         "char *putenv(char *s);\n"
         "char *putenv(char *s) { return s; }\n"
         "int _putenv(const char *s) { return s ? 0 : 1; }\n"
         "char *f_p(char *d, const char *s) {\n"
         "  return stpcpy((char *)mempcpy(d, s, 1), strsignal(1));\n}\n")};
    size_t fi;
    int fk;

    CDD_SNPRINTF(sup_f, sizeof(sup_f), "#define %s%s 1\n", "_CRT_SECURE",
                 "_NO_WARNINGS");
    CDD_SNPRINTF(fault_b, sizeof(fault_b),
                 "%s#ifndef NOMINMAX\n#define NOMINMAX\n#endif\n"
                 "#define _USE_MATH_DEFINES\n"
                 "#ifdef CUSTOM_SA_G\n"
                 "#define static_assert(e, m) typedef char __sa[(e)?1:-1]\n"
                 "#endif\n"
                 "#undef bind\n#define bind my_bind\n"
                 "#define close closesocket\n"
                 "#define send (my_send)\n"
                 "#define DUP_X 1\n#define DUP_X 2\n%s",
                 sup_f, k_75_faults[1]);

    for (fi = 0; fi < 2; fi++) {
      const char *fsrc = (fi == 0) ? k_75_faults[0] : fault_b;
      memset(&cfg, 0, sizeof(cfg));
      if (fi == 0)
        cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
      else
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

      for (fk = 1; fk <= 6000; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(fsrc), &tree));
        g_cdd_step_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 300; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(fsrc), &tree));
        g_gnu_malloc_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 300; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(fsrc), &tree));
        g_gnu_replace_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 500; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(fsrc), &tree));
        g_cdd_alloc_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 5 Section 7.7: Windows PE/COFF DLL `extern` data
 * import/export CST annotation (`msvc_annotate_dll_extern_data`).
 * @return greatest_test_res
 */
TEST test_msvc_port_ws5_7_7_dll_extern_data_annotation(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  char *out2 = NULL;
  static const char *const k_syms[] = {
      "dpv_interrupt", "dpv_abort",    "xo_writer", "dpv_paren_v",
      "dpv_inl",       "dpv_al",       "dpv_at",    "dpv_in_extc",
      "dpv_arr",       "dpv_const_ptr"};

  /* 1. Classic `#ifndef / #define` header guard + explicit symbol list +
        multi-declarator splitting + function prototype preservation +
        `extern "C"` + idempotency */
  {
    static const char *const k_hdr_chunks[] = {
        ("#ifndef _FBSD_DPV_H_\n"
         "#define _FBSD_DPV_H_\n"
         "#ifdef __cplusplus\n"
         "extern \"C\" {\n"
         "#endif\n"
         "extern int dpv_interrupt, *dpv_abort, dpv_untargeted;\n"
         "extern const char * const dpv_const_ptr;\n"
         "extern char dpv_arr[32];\n"
         "extern int (* const xo_writer)(void *ctx);\n"
         "extern int (dpv_paren_v);\n"),
        ("extern struct DpvInl { int a; } dpv_inl;\n"
         "typedef int my10charty;\n"
         "extern my10charty g_10c_unmatched;\n"
         "extern __declspec(align(8)) int dpv_al;\n"
         "extern __attribute__((aligned(8))) int dpv_at;\n"
         "extern int (*xo_arr_fp[4])(int);\n"
         "extern int (dpv_paren_arr)[4];\n"
         "extern int dpv_interrupt, xo_fn_mix(int);\n"),
        ("extern (dpv_interrupt);\n"
         "extern int xo_emit(const char *fmt, ...);\n"
         "extern char *xo_open(int flags);\n"
         "extern int (xo_flush)(void);\n"
         "extern int (*xo_get_cb(int (k)))(void);\n"
         "extern int dpv_fn_def(int a[2]) {\n"
         "  extern int local_inner_ext;\n"
         "  return a[0] + local_inner_ext;\n"
         "}\n"),
        ("extern \"C\" {\n"
         "  void fn_inside_extc(void) { int z = 0; if (z) {} }\n"
         "  extern int dpv_in_extc;\n"
         "}\n"
         "extern \"C\" int dpv_single_extc;\n"
         "#ifdef __cplusplus\n"
         "}\n"
         "#endif\n"
         "#endif\n")};
    char hdr_buf[1600];
    size_t ci;
    size_t pos = 0;

    for (ci = 0; ci < sizeof(k_hdr_chunks) / sizeof(k_hdr_chunks[0]); ci++) {
      size_t cl = strlen(k_hdr_chunks[ci]);
      memcpy(hdr_buf + pos, k_hdr_chunks[ci], cl);
      pos += cl;
    }
    hdr_buf[pos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.dll_export_macro = "_FBSD_DPV_DATA";
    cfg.dll_exports_guard = "DPV_EXPORTS";
    cfg.dll_static_guard = "DPV_STATIC";
    cfg.dll_data_symbols = k_syms;
    cfg.num_dll_data_symbols = sizeof(k_syms) / sizeof(k_syms[0]);

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(hdr_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* Injected right after `#define _FBSD_DPV_H_` */
    ASSERT(strstr(out, "#define _FBSD_DPV_H_\n#ifndef _FBSD_DPV_DATA\n") !=
           NULL);
    ASSERT(strstr(out, "!defined(DPV_STATIC)") != NULL);
    ASSERT(strstr(out, "#ifdef DPV_EXPORTS\n#define _FBSD_DPV_DATA extern "
                       "__declspec(dllexport)") != NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA int dpv_interrupt;\n"
                       "_FBSD_DPV_DATA int *dpv_abort;\n"
                       "extern int dpv_untargeted;") != NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA const char * const dpv_const_ptr;") !=
           NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA char dpv_arr[32];") != NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA int (* const xo_writer)(void *ctx);") !=
           NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA int (dpv_paren_v);") != NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA struct DpvInl { int a; } dpv_inl;") !=
           NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA __declspec(align(8)) int dpv_al;") !=
           NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA int dpv_in_extc;") != NULL);

    /* Function prototypes and function definitions untouched */
    ASSERT(strstr(out, "extern int xo_emit(const char *fmt, ...);") != NULL);
    ASSERT(strstr(out, "extern char *xo_open(int flags);") != NULL);
    ASSERT(strstr(out, "extern int (xo_flush)(void);") != NULL);
    ASSERT(strstr(out, "extern int (*xo_get_cb(int (k)))(void);") != NULL);
    ASSERT(strstr(out, "extern int local_inner_ext;") != NULL);

    /* Idempotency re-run */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(out), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out2));
    {
      const char *g1 = strstr(out2, "#ifndef _FBSD_DPV_DATA");
      ASSERT(g1 != NULL);
      ASSERT(strstr(g1 + 22, "#ifndef _FBSD_DPV_DATA") == NULL);
    }
    free(out2);
    out2 = NULL;
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. `#pragma once`, unguarded TU, mismatched `#ifndef`, default exports
        guard (`<MACRO>_EXPORTS`), no static guard, `num_dll_data_symbols == 0`,
        and edge declarators */
  {
    char sup_ext[160];
    static const char *const k_edge_tus[] = {
        ("#pragma once\n"
         "extern int g_p1, g_p2;\n"),
        ("#pragma pack(push, 1)\n"
         "extern int g_np1;\n"),
        ("#if !defined(GUARD_IF_H)\n"
         "#define GUARD_IF_H 1\n"
         "extern int g_ifd;\n#endif\n"),
        ("#ifndef EOF_ONLY_GUARD"),
        ("#ifndef GUARD_A_H\n"
         "#define OTHER_B_H\n"
         "extern int g_mis;\n#endif\n"),
        ("#ifndef GUARD_ONLY_H\n"
         "extern int g_no_def;\n#endif\n"),
        ("#ifndef LONG_G\n"
         "#define "
         "VERY_LONG_GUARD_NAME_EXCEEDING_NINETY_SIX_CHARACTERS_0123456789012345"
         "6789012345678901234567890123456789\n"
         "extern int g_lg;\n#endif\n"),
        ("extern int g_unguarded = 1;\n"
         "extern struct OuterS { struct InnerS { int x; } in; } g_nest_s;\n"
         "extern union U1 { int x; } g_u1;\n"
         "extern enum E1 { EV1 = 1 } g_e1;\n"
         "extern struct S1 *g_sp1;\n"
         "extern int *restrict g_rp1;\n"
         "extern int;\n"
         "extern int *;\n"
         "extern int (*)(void);\n"
         "extern int (*[2]);\n"
         "extern int a0,a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16;"
         "\n"),
        ("extern int (*g_uncl_par;\n"),
        ("extern int (*g_uncl_br];\n"),
        ("extern __declspec int g_no_par_ds;\n"),
        ("void plain_fn_no_extc(void) {}\n"),
        ("extern [2];\n"),
        ("extern"),
        ("/* empty_tu */\n")};
    size_t ei;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;
    cfg.dll_export_macro = "_FBSD_XO_DATA";
    cfg.dll_exports_guard = "";
    cfg.dll_static_guard = "";

    for (ei = 0; ei < sizeof(k_edge_tus) / sizeof(k_edge_tus[0]); ei++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_edge_tus[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      if (ei == 0) {
        ASSERT(strstr(out, "#pragma once\n#ifndef _FBSD_XO_DATA\n") != NULL);
        ASSERT(strstr(out, "#ifdef _FBSD_XO_DATA_EXPORTS\n") != NULL);
        ASSERT(
            strstr(out, "_FBSD_XO_DATA int g_p1;\n_FBSD_XO_DATA int g_p2;") !=
            NULL);
      }
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Zero-length token inside `[nk .. d_ends[0])`, unbalanced `)`/`}` inside
       `extern ...;`, and `tree->base_tokens == NULL` */
    CDD_SNPRINTF(sup_ext, sizeof(sup_ext),
                 "extern int\n#define %s%s 1\n*g_pp_z;\n", "_CRT_SECURE",
                 "_NO_WARNINGS");
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.target_c89 = 0;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(sup_ext), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("extern + 1; extern - 2;\n"), &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_PLUS) {
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RPAREN;
          tree->base_tokens->tokens[ti].start = (const uint8_t *)")";
        } else if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_MINUS) {
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RBRACE;
          tree->base_tokens->tokens[ti].start = (const uint8_t *)"}";
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    {
      cdd_token_list_t *saved_bt = tree->base_tokens;
      tree->base_tokens = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      tree->base_tokens = saved_bt;
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Empty `dll_export_macro = ""` no-op + unbalanced top-level `)` + EOF
       `extern "C"` */
    cfg.dll_export_macro = "";
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("extern int g_noop;\n"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    cfg.dll_export_macro = "_FBSD_XO_DATA";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                               "#ifndef G_E\n#define \n#endif\n"
                                               "int g_u = 1; extern \"C\""),
                                           &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_ASSIGN) {
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RPAREN;
          tree->base_tokens->tokens[ti].start = (const uint8_t *)")";
          tree->base_tokens->tokens[ti].length = 1;
          break;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

#ifdef CDD_BUILD_TESTS
  {
    static const char *const k_77_faults[] = {
        ("#ifndef F_H\n#define F_H\n"
         "extern \"C\" {\n"
         "extern int dpv_interrupt, dpv_abort, other_v;\n"
         "extern int (* const xo_writer)(void *);\n"
         "extern int (xo_fn)(int);\n"
         "extern struct S { int x; } dpv_inl;\n"
         "}\n#endif\n"),
        ("#pragma once\nextern int dpv_interrupt;\n"),
        ("extern int dpv_interrupt, dpv_abort;\n")};
    size_t fi;
    int fk;

    for (fi = 0; fi < sizeof(k_77_faults) / sizeof(k_77_faults[0]); fi++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.dll_export_macro = "_FBSD_DPV_DATA";
      if (fi == 0) {
        cfg.dll_exports_guard = "DPV_EXPORTS";
        cfg.dll_static_guard = "DPV_STATIC";
        cfg.dll_data_symbols = k_syms;
        cfg.num_dll_data_symbols = sizeof(k_syms) / sizeof(k_syms[0]);
      }

      for (fk = 1; fk <= 1200; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_77_faults[fi]), &tree));
        g_cdd_step_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 100; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_77_faults[fi]), &tree));
        g_gnu_malloc_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 100; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_77_faults[fi]), &tree));
        g_gnu_replace_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 200; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_77_faults[fi]), &tree));
        g_cdd_alloc_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 5 Section 7.6 strict `/W4 /WX` & `-w4 -wx -we`
 * warning-clean lowering passes (`C4100`, `C4146`, `C4706`, `C4554`,
 * `C4244`/`C4267`/`C4245`, `C4018`/`C4389`, `C4456`/`C4457`/`C4459`, and legacy
 * `C4127` `do ... while (0)`).
 *
 * @return greatest_test_res
 */
TEST test_msvc_port_ws5_7_6_w4_clean_lowering(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  /* 1. 7.6.1: Unreferenced formal parameters (`C4100` / `-Wunused-parameter`)
        across C89 declarations, empty bodies, decayed function params,
        `register` params, `#ifdef` decl blocks, member non-uses, `#pragma once`
        / `#ifndef` header guards, and idempotency */
  {
    static const char *const k_761_part1 =
        "typedef int MyTd_76;\n"
        "struct S_76 { int argc; int p; };\n"
        "int dash_true_cmd(int argc, char **argv) {\n"
        "  struct S_76 st;\n"
        "  struct S_76 *sp = &st;\n"
        "  int rc = 0;\n"
        "  st.argc = 1;\n"
        "  sp->argc = 2;\n"
        "  return rc + st.argc + sp->argc;\n"
        "}\n"
        "void empty_cb(void *ctx, char *arr[], struct S_76 s, "
        "int (* const fp)(int)) {}\n";
    static const char *const k_761_part2 =
        "int fn_reg_cb(int fn_p(int), register int reg_p, int p) {\n"
        "#if st.p || sp->p\n"
        "#endif\n"
        "  return 0;\n"
        "}\n"
        "void decl_pp_cb(int u1, int u2) {\n"
        "  int a = 1;\n"
        "#ifdef EXTRA_D\n"
        "  int b = a;\n"
        "  int c = b;\n"
        "#endif\n"
        "#ifndef EXTRA_ND\n"
        "  int d = a;\n"
        "#endif\n"
        "#if --u2\n"
        "#endif\n"
        "}\n"
        "void (*ret_fp_76(int urfp))(int) { return 0; }\n"
        "int unnamed_p_76(int, MyTd_76, const MyTd_76, MyTd_76 *,\n"
        "                 int (*)(int), int (**fp_pp)(int)) {\n"
        "  return fp_pp ? 1 : 0;\n"
        "}\n";
    static const char *const k_761_part3 =
        "void sp1_cb(int p) { if ((p = 0)) {} }\n"
        "void decl_only_cb(int u) { struct { int x; } ls = { 0 };\n"
        "  if (ls.x) {}\n}\n"
        "void blk_first_cb(int u) { { int a = 1; if (a) {} } }\n"
        "void if_only_cb(int u) { if (1) {} }\n"
        "void pp_open_cb(int u) {\n"
        "#ifdef EXTRA_UNCLOSED_76\n"
        "  int b = 1;\n"
        "  if (b) {}\n"
        "#endif\n"
        "}\n";
    char src_761[3072];
    char *out2 = NULL;
    CDD_SNPRINTF(src_761, sizeof(src_761), "%s%s%s", k_761_part1, k_761_part2,
                 k_761_part3);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_761), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(out != NULL);
    ASSERT(strstr(out, "#ifndef __CDD_UNUSED_PARAM_DEFINED") != NULL);
    ASSERT(strstr(out, "int rc = 0;\n  __cdd_unused_param(&argc); "
                       "__cdd_unused_param(&argv); st.argc = 1;") != NULL);
    ASSERT(strstr(out, "__cdd_unused_param(&ctx); __cdd_unused_param(&arr); "
                       "__cdd_unused_param(&s); __cdd_unused_param(&fp); }") !=
           NULL);
    ASSERT(strstr(out, "if (fn_p != 0) {} if (reg_p != 0) {} "
                       "__cdd_unused_param(&p);") != NULL);
    ASSERT(strstr(out, "__cdd_unused_param(&u1);") != NULL);
    ASSERT(strstr(out, "__cdd_unused_param(&u2)") == NULL);
    ASSERT(strstr(out, "__cdd_unused_param(&urfp);") != NULL);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Re-parse and re-run to verify idempotency */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(out), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out2));
    ASSERT(out2 != NULL);
    ASSERT_STR_EQ(out, out2);
    free(out);
    out = NULL;
    free(out2);
    out2 = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* `#pragma once` and `#ifndef H` header guard placement */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#pragma once\n"
                                "static int h_once_cb(int x) { return 0; }\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#pragma once\n#ifndef __CDD_UNUSED_PARAM_DEFINED") !=
           NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#ifndef H_76_GUARD\n#define H_76_GUARD\n"
                                "static int h_ifn_cb(int x) { return 0; }\n"
                                "#endif\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(
        strstr(out, "#define H_76_GUARD\n#ifndef __CDD_UNUSED_PARAM_DEFINED") !=
        NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* `#pragma pack` (non-`once`), `#ifdef` guard, and `#ifndef` non-guard */
    {
      static const char *const k_hdr_vars[] = {
          ("#pragma pack(push, 1)\n"
           "static int h_pk_cb(int x) { return 0; }\n"
           "#pragma pack(pop)\n"),
          ("#ifdef H_POS_76\n#define H_POS_76\n"
           "static int h_pos_cb(int x) { return 0; }\n#endif\n"),
          ("#ifndef H_NOG_76\n"
           "static int h_nog_cb(int x) { return 0; }\n#endif\n"),
          ("#define __CDD_UNUSED_PARAM_DEFINED\n"
           "static void __cdd_unused_param(const volatile void *p) { "
           "if (p != 0) {} }\n"
           "static int h_alr_cb(int x) { return 0; }\n")};
      size_t hi;
      for (hi = 0; hi < 4; hi++) {
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_hdr_vars[hi]), &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

  /* 2. 7.6.2 (`C4146`), 7.6.3 (`C4706`), 7.6.4 (`C4554`), and 7.6.6
        (`C4018`/`C4389`) */
  {
    static const char *const k_expr_p1 =
        "#include <stddef.h>\n"
        "#include <stdint.h>\n"
        "#include <wchar.h>\n"
        "typedef uint32_t char32_t;\n"
        "unsigned int get_u_76(void);\n"
        "int get_i_76(void);\n"
        "char *get_p_76(void);\n"
        "size_t test_76_exprs(unsigned int u, size_t sz, uintptr_t up,\n"
        "                     uint32_t u32, uint64_t u64, unsigned long ul,\n"
        "                     unsigned long long ull, char32_t c32,\n"
        "                     wint_t wi, unsigned char uc, int si,\n"
        "                     long sl, long long sll) {\n";
    static const char *const k_expr_p2 = "  unsigned int nu = -u;\n"
                                         "  unsigned int nl = -1U;\n"
                                         "  size_t nsz = -sz;\n"
                                         "  size_t nal = -(size_t)u;\n"
                                         "  size_t nso = -sizeof(int);\n"
                                         "  size_t ncu = (size_t)-u;\n"
                                         "  uintptr_t nup = -up;\n"
                                         "  uint32_t nu32 = -u32;\n"
                                         "  uint64_t nu64 = -u64;\n"
                                         "  unsigned long nul = -ul;\n"
                                         "  unsigned long long null_v = -ull;\n"
                                         "  char32_t nc32 = -c32;\n"
                                         "  wint_t nwi = -wi;\n";
    static const char *const k_expr_p3 =
        "  unsigned int bin_sub = (u + 1U) - u + get_u_76() - u;\n"
        "  int nuc = -uc;\n"
        "  char *p = NULL;\n"
        "  int x = 0;\n"
        "  --u;\n"
        "  u -= 1U;\n"
        "  if ((p = get_p_76())) { x = 1; }\n"
        "  while (x = get_i_76()) { break; }\n"
        "  for (; (p = get_p_76()) && (x = get_i_76()); ) { break; }\n"
        "  if ((x = get_i_76()) != 0 || (x += 1) || (x = 1, si)) { x = 2; }\n";
    static const char *const k_expr_p4 =
        "  while (u & 1U == 0U) { break; }\n"
        "  x = u & 1U != 0U;\n"
        "  if (0U == u & 1U) { x = 3; }\n"
        "  if ((u | 2U == 0U) || (u ^ 3U != 0U)) { x = 4; }\n"
        "  if (si == 1 & x == 2) { x = 5; }\n"
        "  x = si << 1 + 2;\n"
        "  if (sz == -1 || sz != -2 || -1 == sz) { x = 6; }\n"
        "  if (u < si || u < sl || sll <= sz || uc < si || u < 10) { x = 7; }\n"
        "  return nu + nl + nsz + nal + nso + ncu + (size_t)nup + nu32 +\n"
        "         (size_t)nu64 + nul + (size_t)null_v + nc32 + nwi +\n"
        "         bin_sub + (size_t)(nuc + x);\n"
        "}\n";
    char src_expr[3072];
    CDD_SNPRINTF(src_expr, sizeof(src_expr), "%s%s%s%s", k_expr_p1, k_expr_p2,
                 k_expr_p3, k_expr_p4);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_expr), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(out != NULL);

    /* 7.6.2 assertions */
    ASSERT(strstr(out, "unsigned int nu = (0U - (u));") != NULL);
    ASSERT(strstr(out, "unsigned int nl = (0U - (1U));") != NULL);
    ASSERT(strstr(out, "size_t nsz = ((size_t)0 - (sz));") != NULL);
    ASSERT(strstr(out, "size_t nal = ((size_t)0 - ((size_t)u));") != NULL);
    ASSERT(strstr(out, "size_t nso = ((size_t)0 - (sizeof(int)));") != NULL);
    ASSERT(strstr(out, "size_t ncu = (size_t)(0U - (u));") != NULL);
    ASSERT(strstr(out, "uintptr_t nup = ((uintptr_t)0 - (up));") != NULL);
    ASSERT(strstr(out, "uint32_t nu32 = ((uint32_t)0 - (u32));") != NULL);
    ASSERT(strstr(out, "uint64_t nu64 = ((uint64_t)0 - (u64));") != NULL);
    ASSERT(strstr(out, "unsigned long nul = ((unsigned long)0 - (ul));") !=
           NULL);
    ASSERT(strstr(out, "unsigned long long null_v = "
                       "((unsigned long long)0 - (ull));") != NULL);
    ASSERT(strstr(out, "char32_t nc32 = ((char32_t)0 - (c32));") != NULL);
    ASSERT(strstr(out, "wint_t nwi = ((wint_t)0 - (wi));") != NULL);
    ASSERT(strstr(out, "(u + 1U) - u + get_u_76() - u;") != NULL);
    ASSERT(strstr(out, "int nuc = -uc;") != NULL);

    /* 7.6.3 assertions */
    ASSERT(strstr(out, "if ((p = get_p_76()) != NULL)") != NULL);
    ASSERT(strstr(out, "while ((x = get_i_76()) != 0)") != NULL);
    ASSERT(strstr(out, "for (; (p = get_p_76()) != NULL && "
                       "(x = get_i_76()) != 0; )") != NULL);
    ASSERT(
        strstr(out, "if ((x = get_i_76()) != 0 || (x += 1) || (x = 1, si))") !=
        NULL);

    /* 7.6.4 assertions */
    ASSERT(strstr(out, "while ((u & 1U) == 0U)") != NULL);
    ASSERT(strstr(out, "x = ((u & 1U) != 0U);") != NULL);
    ASSERT(strstr(out, "if (0U == (u & 1U))") != NULL);
    ASSERT(strstr(out, "if (((u | 2U) == 0U) || ((u ^ 3U) != 0U))") != NULL);
    ASSERT(strstr(out, "if ((si == 1) & (x == 2))") != NULL);
    ASSERT(strstr(out, "x = si << (1 + 2);") != NULL);

    /* 7.6.6 assertions */
    ASSERT(strstr(out, "sz == (size_t)-1 || sz != (size_t)-2 || "
                       "(size_t)-1 == sz") != NULL);
    ASSERT(strstr(out, "u < (unsigned int)(si)") != NULL);
    ASSERT(strstr(out, "(unsigned long)(u) < (unsigned long)(sl)") != NULL);
    ASSERT(strstr(out, "(size_t)(sll) <= sz") != NULL);
    ASSERT(strstr(out, "uc < si || u < 10") != NULL);

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Without `NULL` in TU, pointer conditional assignment uses `!= 0` */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "char *get_p_no_null(void);\n"
                                "int chk_no_null(void) {\n"
                                "  char *p;\n"
                                "  if ((p = get_p_no_null())) return 1;\n"
                                "  return 0;\n"
                                "}\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "if ((p = get_p_no_null()) != 0)") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 3. 7.6.5: Narrowing conversions (`C4244`, `C4267`, `C4245` & `/RTCc`)
        under `--llp64-safe` / `--with-auto-win-msvc` */
  {
    static const char *const k_nar_p1 =
        "#include <stddef.h>\n"
        "typedef ptrdiff_t idx_t;\n"
        "typedef ptrdiff_t ssize_t;\n"
        "size_t strlen(const char *s);\n"
        "double strtod(const char *s, char **e);\n"
        "int _write(int fd, const void *buf, unsigned int cnt);\n"
        "int putchar(int c);\n"
        "void take_i_s(int a, short b);\n"
        "int g_nar_sz = sizeof(long long);\n";
    static const char *const k_nar_p2 =
        "int nar_fn(const char *p1, const char *p2, idx_t ix, ssize_t sr,\n"
        "           double dv, char c1, char c2, short s1, short s2,\n"
        "           int *dp) {\n"
        "  int diff = p1 - p2;\n"
        "  int sl = strlen(p1) + 1;\n"
        "  int rdi = sr;\n"
        "  int d2i = strtod(p1, NULL);\n"
        "  float d2f = dv;\n"
        "  unsigned int uneg = -1;\n"
        "  char csum = c1 + c2;\n"
        "  short ssum = s1 - s2;\n";
    static const char *const k_nar_p3 =
        "  for (int fi = ix; fi > 0; fi--) { diff += ix; }\n"
        "  *dp++ += ix;\n"
        "  diff = p2 - p1;\n"
        "  take_i_s(ix, diff);\n"
        "  if (_write(0, p1, strlen(p1)) < 0) return putchar(ix);\n"
        "  return ix + sl + rdi + d2i + (int)d2f + (int)uneg + csum + ssum;\n"
        "}\n";
    char src_nar[2048];
    CDD_SNPRINTF(src_nar, sizeof(src_nar), "%s%s%s", k_nar_p1, k_nar_p2,
                 k_nar_p3);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_nar), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(out != NULL);

    ASSERT(strstr(out, "int g_nar_sz = (int)(sizeof(long long));") != NULL);
    ASSERT(strstr(out, "int diff = (int)(p1 - p2);") != NULL);
    ASSERT(strstr(out, "int sl = (int)(strlen(p1) + 1);") != NULL);
    ASSERT(strstr(out, "int rdi = (int)(sr);") != NULL);
    ASSERT(strstr(out, "int d2i = (int)(strtod(p1, NULL));") != NULL);
    ASSERT(strstr(out, "float d2f = (float)(dv);") != NULL);
    ASSERT(strstr(out, "unsigned int uneg = (unsigned int)(-1);") != NULL);
    ASSERT(strstr(out, "char csum = (char)(c1 + c2);") != NULL);
    ASSERT(strstr(out, "short ssum = (short)(s1 - s2);") != NULL);
    ASSERT(strstr(out, "for (int fi = (int)(ix);") != NULL);
    ASSERT(strstr(out, "diff = (int)((diff) + (ix));") != NULL);
    ASSERT(strstr(out, "*dp++ += (int)(ix);") != NULL);
    ASSERT(strstr(out, "diff = (int)(p2 - p1);") != NULL);
    ASSERT(strstr(out, "take_i_s((int)(ix), (short)(diff));") != NULL);
    ASSERT(strstr(out, "_write(0, p1, (unsigned int)(strlen(p1)))") != NULL);
    ASSERT(strstr(out, "putchar((int)(ix))") != NULL);
    ASSERT(strstr(out, "return (int)(ix + sl + rdi") != NULL);

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 4. 7.6.7: Variable shadowing (`C4456`, `C4457`, `C4459`) & legacy MSVC
        2005 `do { ... } while (0)` -> `while ((0, 0))` (`C4127`) */
  {
    static const char *const k_sh_p1 =
        "#define STEP_M(v) do { /* \"do while (0)\" */ (v)++; } while (0)\n"
        "#define M_2L(ab) do { ab++; } while (1)\n"
        "#define M_5L(total) do { total++; } while (1)\n"
        "#define M_NW1 do { x++; } while\n"
        "#define M_NW2 do { x++; } while +\n"
        "#define M_NW3 do { x++; } while (\n"
        "#define M_NW4 do { x++; } while (0\n"
        "#define M_NW5 do { x++; } while (0 + 1)\n";
    static const char *const k_sh_p2 =
        "struct prec { int prec; int len; };\n"
        "struct g_later_global *g_tag_before_76;\n"
        "int g_prec = 10;\n"
        "int g_fn_only(int x);\n"
        "int shadow_fn(int g_prec, int len) {\n"
        "  struct prec st;\n"
        "  struct prec *sp = &st;\n"
        "  int g_fn_only = 3;\n"
        "  int g_later_global = 4;\n";
    static const char *const k_sh_p3 =
        "  st.len = len;\n"
        "  sp->prec = g_prec;\n"
        "  {\n"
        "    typedef int blk_td_76;\n"
        "    int len = g_prec + 1;\n"
        "    struct LocalS76 { struct InS76 { int len; } in_s; int len; } ls;\n"
        "    int g_prec = (st.len ? len : 0) + 2;\n"
        "    goto len;\n"
        "len:\n"
        "    ls.len = len;\n"
        "    sp->len = len;\n";
    static const char *const k_sh_p4 =
        "    for (int len = 0; len < 2; len++) {\n"
        "      st.len += len + g_prec + ls.len;\n"
        "    }\n"
        "  }\n"
        "  for (; st.len < 0; ) { break; }\n"
        "  for (st.len = 1; st.len < 0; ) { break; }\n"
        "  do { st.len++; } while (0);\n"
        "  do st.len++; while (0);\n"
        "  do { st.len++; } while (st.len < 0);\n"
        "  do { st.len++; } while ((0));\n"
        "  do { st.len++; } while (0 + 1);\n"
        "  return st.len + sp->prec + g_fn_only + g_later_global;\n"
        "}\n"
        "int g_later_global = 99;\n";
    char src_sh[2560];
    char *out_sh2 = NULL;
    CDD_SNPRINTF(src_sh, sizeof(src_sh), "%s%s%s%s", k_sh_p1, k_sh_p2, k_sh_p3,
                 k_sh_p4);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.msvc_ver = 1400;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_sh), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(out != NULL);

    /* Macro and C statement `do ... while (0)` lowered to `while ((0, 0))` */
    ASSERT(strstr(out, "#define STEP_M(v) do { /* \"do while (0)\" */ (v)++; } "
                       "while ((0, 0))") != NULL);
    ASSERT(strstr(out, "do { st.len++; } while ((0, 0));") != NULL);
    ASSERT(strstr(out, "do st.len++; while ((0, 0));") != NULL);

    /* Parameter `g_prec` renamed (`C4459`), `g_fn_only` & `g_later_global`
       NOT renamed, inner `len` and `g_prec` renamed (`C4456`/`C4457`), member
       accesses and `goto len; len:` untouched! */
    ASSERT(strstr(out, "int shadow_fn(int g_prec__cdd_shadow_1, int len)") !=
           NULL);
    ASSERT(strstr(out, "int g_fn_only = 3;") != NULL);
    ASSERT(strstr(out, "int g_later_global = 4;") != NULL);
    ASSERT(strstr(out, "int len__cdd_shadow_2 = g_prec__cdd_shadow_1 + 1;") !=
           NULL);
    ASSERT(strstr(out, "int g_prec__cdd_shadow_3 = "
                       "(st.len ? len__cdd_shadow_2 : 0) + 2;") != NULL);
    ASSERT(strstr(out, "for (int len__cdd_shadow_4 = 0; len__cdd_shadow_4 < 2; "
                       "len__cdd_shadow_4++)") != NULL);
    ASSERT(strstr(out, "st.len += len__cdd_shadow_4 + g_prec__cdd_shadow_3 + "
                       "ls.len;") != NULL);
    ASSERT(strstr(out, "goto len;\nlen:") != NULL);

    /* Re-run shadow pass on emitted output for idempotency */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(out), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out_sh2));
    ASSERT_STR_EQ(out, out_sh2);
    free(out_sh2);
    out_sh2 = NULL;

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 5. Branch-completion micro-TUs (>64-token expr, >32 params, nested
        fn-ptr-returning fn, `__declspec`/`_Atomic`/qualifier-macro decls,
        `enum` & inline `struct` decls, postfix unary `-`, `1 + ptr`, float
        binary arith, narrow `char` shift & `~`, undeclared CRT call narrowing,
        `(*fp()) += sz`, compact `d+=sz`, `msvc_ver` thresholds, and `stdin`
        CRT stream shadow exemption) */
  {
    static const char *const k_br_p1 =
        "#define MY_Q76\n"
        "#define NO_DO_76 42\n"
        "#define NULL ((void *)0)\n"
        "extern int errno;\n"
        "enum E_76 { E76_A = 1 };\n"
        "union U_76 { int a; };\n"
        "struct UBox76 { unsigned int uf; };\n"
        "typedef int MyInt76;\n"
        "typedef int td76_0; typedef td76_0 td76_1; typedef td76_1 td76_2;\n"
        "typedef td76_2 td76_3; typedef td76_3 td76_4; typedef td76_4 td76_5;\n"
        "typedef td76_5 td76_6; typedef td76_6 td76_7; typedef td76_7 "
        "td76_8;\n";
    static const char *const k_br_p1b =
        "typedef int ArrTd76[2];\n"
        "unsigned int get_u76b(void);\n"
        "unsigned int fn_1u76(int a);\n"
        "int *get_ip76(void);\n"
        "int var_fn76(int a, ...);\n"
        "void (*ret_fp2_76(int (*cb)(int)))(int) { return 0; }\n"
        "int (paren_fn76)(int a) { return a; }\n";
    static const char *const k_br_p1c =
        "int fn_dec_attr76(int fp(int) MY_Q76) { return fp ? 1 : 0; }\n"
        "static float ret_f76(double d) { return d; }\n"
        "static size_t ret_sz_neg76(unsigned int u) { return (size_t)-u; }\n"
        "static long llp_cal76(long lp, unsigned long ulp) {\n"
        "  lp = (long)\"a\"; ulp = (unsigned long)\"b\";\n"
        "  return lp + (long)ulp;\n"
        "}\n"
        "static int unm_cal76(int, int b) { return b; }\n";
    static const char *const k_br_p2 =
        "int br_76_fn(size_t sz, unsigned int u, unsigned int *up,\n"
        "             struct UBox76 bx, struct UBox76 *bxp,\n"
        "             unsigned int uarr[2], double dv, char c1, char *cp,\n"
        "             wint_t wi, unsigned char uc, long long sll) {\n"
        "  __declspec(align(8)) int al_v = sz;\n"
        "  _Atomic(int) at_v = sz;\n"
        "  _Atomic int at_p = 0;\n"
        "  MY_Q76 int q_i = sz;\n"
        "  MY_Q76 struct UBox76 q_bx;\n"
        "  struct { struct { int in_f; } in_s; int f; } anon_s = { { 1 }, 2 "
        "};\n"
        "  enum E_76 ev = E76_A;\n"
        "  enum { ANON_E76 = 1 } aev = ANON_E76;\n";
    static const char *const k_br_p2b = "  union U_76 uv = { 0 };\n"
                                        "  ArrTd76 av76 = { 1, 2 };\n"
                                        "  void *vp76 = &av76;\n"
                                        "  int (MY_Q76 *ap_q76)[2] = vp76;\n"
                                        "  UnknownHdrTy76 uht = 0;\n"
                                        "  td76_8 deep_td = sz;\n"
                                        "  int (*lfp)(int) = 0;\n"
                                        "  int (** const lfp2)(int) = 0;\n"
                                        "  int (*(*lfp_n)(int))(int) = 0;\n"
                                        "  int (paren_loc) = (int)sz;\n";
    static const char *const k_br_p2c = "  MyInt76 **mpp = 0;\n"
                                        "  MyInt76 *mp_arr[2];\n"
                                        "  MyInt76 *mp1 = 0, * const mp2[2];\n"
                                        "  MyInt76 *uninit_p1, *uninit_p2;\n"
                                        "  unsigned plain_u = 1U;\n"
                                        "  _Bool b_v = sz;\n"
                                        "  float f_v = (float)ret_f76(dv);\n"
                                        "  double d_e1 = 1e2 + 1E2 + f_v;\n"
                                        "  double i2d = al_v;\n"
                                        "  short s_lit = 7;\n"
                                        "  short s2s = s_lit;\n"
                                        "  int br_sc = { 1 };\n"
                                        "  int errno = 0;;\n";
    static const char *const k_br_p3 =
        "  __asm__(\"\");\n"
        "  u * 1U; u * u; u * get_u76b();\n"
        "  plain_u = -plain_u;\n"
        "  if (u) -u;\n"
        "  int n_neg_sz = -sz;\n"
        "  unsigned int n1 = -*up + -bx.uf + -bxp->uf + -uarr[0];\n"
        "  unsigned int n2 = -get_u76b() + -(u + 1U) + (unsigned int)-sizeof "
        "u;\n"
        "  unsigned int n2b = -u++ + -u-- + -(unsigned int)sizeof(u);\n"
        "  unsigned int n3 = u++ - 1U + u-- - 1U + fn_1u76(1) - u + "
        "uarr[0] - 1U;\n"
        "  int c_sub = 'a' - 1 + (int)ret_sz_neg76(u) + ('a' + 1);\n";
    static const char *const k_br_p3b =
        "  int p_diff2 = (1 + cp) - (cp - 1) + ((\"ab\" + 1) - (\"ab\" - 1));\n"
        "  int f_add = (dv + 1.0) + (1 + dv) + (int)i2d + s2s;\n"
        "  int u_sl = strlen(cp) + (int)strtod(cp, 0);\n"
        "  int unk_sh = (uht << 1) + (c1 + 100) + (int)(uarr[0] + -1 + sz);\n"
        "  char c_sh = c1 << 1;\n"
        "  char c_not = ~c1;\n"
        "  int sh_p = (int)((u << (1 + 2) + 3) + (u << 1 << 2) + "
        "(u << 1 >> 2));\n"
        "  int sh_p2 = (int)((u << al_v++) + (u << 'a' + 1) + (u << 1 - 2) + "
        "(u << +1) + (u << 1 + +2));\n"
        "  int sh_asgn = (al_v += 1);\n"
        "  int arr_bw[] = { u & 1U == 0U };\n";
    static const char *const k_br_p4 =
        "#undef UNUSED_PP_76\n"
        "  plain_u & 1U == 0U;\n"
        "  al_v = (plain_u & 1U == 0U);\n"
        "  { u & 1U == 0U; }\n"
        "  if ((u & 1U == 0U && al_v) || (al_v && 1U & u == 0U) || "
        "(al_v != 1 & q_i != 2)) {}\n"
        "  if ((al_v == 1 == 2 & q_i) || (u & 1U == 0U == 1U) || "
        "(q_i & &al_v != 0 & u == 0U) || (plain_u & u & 1U == 0U)) {}\n";
    static const char *const k_br_p4a =
        "  if ((u << 1 == 0U) || (u << 1 != 0U) || (u << 1 < 4U)) {}\n"
        "  if ((u & 1U << 2 == 0U) || (1U << 2 & u == 0U)) {}\n"
        "  al_v = al_v ? u & 1U == 0U : u & 2U == 0U;\n"
        "  if (wi == -1 || -1 == wi || uc == -1 || -1 == uc || u < sll) {}\n"
        "  if (-1.0 < dv || u == -1U || -al_v < 0) {}\n";
    static const char *const k_br_p4b =
        "  if (((al_v = get_ip76() != 0) && q_i) || ((al_v = 1) || q_i) || "
        "(((al_v = 1) & &q_i)) || (((al_v = 1) & q_i))) {}\n"
        "  if ((al_v = q_i << 1) || (al_v = 1) & &q_i || (al_v = 1) | q_i || "
        "(q_i ? al_v : 0)) {}\n"
        "  if ((al_v = q_i = 1) || (al_v=1) || (u=1U)) {}\n"
        "  for (int br_fi = { 1 }; br_fi < 0; br_fi++) {}\n"
        "  for (al_v = 0; ; ) { break; }\n";
    static const char *const k_br_p4c =
        "  av76[0] = al_v;\n"
        "  sh_asgn <<= 1;\n"
        "  (*get_ip76()) += sz;\n"
        "  *up-- += sz; up[0 + 1] += sz; up[0 + +1] += sz;\n"
        "  al_v+=sz;\n"
        "  al_v = (q_i != 0) + (q_i == 1) + (q_i <= 2) + (q_i >= 0);\n"
        "  (q_i = 1, al_v = sz); q_i = al_v = sz; q_i ? al_v += sz : 0;\n"
        "lbl_n76: al_v = sz;\n";
    static const char *const k_br_p4d =
        "  llp_cal76((long)cp, (unsigned long)cp);\n"
        "  llp_cal76(sz, sz);\n"
        "  unm_cal76(1, sz);\n"
        "  var_fn76(1, sz);\n"
        "  q_bx.uf = 0U;\n"
        "  anon_s.f = isalpha(sz);\n"
        "  if (lfp || lfp2 || lfp_n || mp1 || mp2[0] || mpp || mp_arr[0] || "
        "ap_q76 || av76[0] || uninit_p1 || uninit_p2 || uv.a) {}\n";
    static const char *const k_br_p4e =
        "  return al_v + at_v + at_p + q_i + (int)q_bx.uf + anon_s.f + "
        "(int)ev + (int)aev + errno + n_neg_sz + (int)(n1 + n2 + n2b + n3) + "
        "c_sub + p_diff2 + f_add + u_sl + unk_sh + c_sh + c_not + sh_p + "
        "sh_p2 + sh_asgn + deep_td + paren_loc + (int)b_v + (int)d_e1 + "
        "s_lit + br_sc + arr_bw[0] + (int)plain_u;\n"
        "}\n";
    char src_br[8192];
    char p33_tu[2048];
    char deep_b_tu[1024];
    char long_id[108];
    char long_tu[1024];
    size_t pos = 0;
    int pi;

    CDD_SNPRINTF(src_br, sizeof(src_br), "%s%s%s%s%s%s%s%s%s%s%s%s%s%s",
                 k_br_p1, k_br_p1b, k_br_p1c, k_br_p2, k_br_p2b, k_br_p2c,
                 k_br_p3, k_br_p3b, k_br_p4, k_br_p4a, k_br_p4b, k_br_p4c,
                 k_br_p4d, k_br_p4e);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg.msvc_ver = 1400;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_br), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(out != NULL);
    ASSERT(strstr(out, "int n_neg_sz = (int)(((size_t)0 - (sz)));") != NULL);
    ASSERT(strstr(out, "(*get_ip76()) += (int)(sz);") != NULL);
    ASSERT(strstr(out, "isalpha((int)(sz))") != NULL);
    ASSERT(strstr(out, "int errno = 0;") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* >32 formal parameters + >64-token expression + `msvc_ver = 1920` */
    pos += (size_t)CDD_SNPRINTF(p33_tu + pos, sizeof(p33_tu) - pos,
                                "int many_p76(");
    for (pi = 0; pi < 34; pi++) {
      pos += (size_t)CDD_SNPRINTF(p33_tu + pos, sizeof(p33_tu) - pos,
                                  "%sint p%d", pi > 0 ? ", " : "", pi);
    }
    pos += (size_t)CDD_SNPRINTF(p33_tu + pos, sizeof(p33_tu) - pos,
                                ") {\n  int s = 0");
    for (pi = 0; pi < 34; pi++) {
      pos += (size_t)CDD_SNPRINTF(p33_tu + pos, sizeof(p33_tu) - pos, " + p%d",
                                  pi);
    }
    pos +=
        (size_t)CDD_SNPRINTF(p33_tu + pos, sizeof(p33_tu) - pos,
                             ";\n  do { s++; } while (0);\n  return s;\n}\n");
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg.msvc_ver = 1920;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(p33_tu), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "while (0);") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
#ifdef CDD_BUILD_TESTS
    for (pi = 1; pi <= 20; pi++) {
      cdd_c_error_t mrc33;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(p33_tu), &tree));
      g_gnu_malloc_fail = pi;
      mrc33 = cdd_transform_msvc(tree, &cfg);
      g_gnu_malloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc33 == CDD_C_SUCCESS)
        break;
    }
#endif

    /* 65-deep nested blocks + 100-char identifier + EOF/malformed micro-TUs */
    pos = 0;
    pos += (size_t)CDD_SNPRINTF(deep_b_tu + pos, sizeof(deep_b_tu) - pos,
                                "void deep65(void) {");
    for (pi = 0; pi < 65; pi++)
      deep_b_tu[pos++] = '{';
    pos += (size_t)CDD_SNPRINTF(deep_b_tu + pos, sizeof(deep_b_tu) - pos,
                                "for (int d = 0; d < 1; d++) {}");
    for (pi = 0; pi < 65; pi++)
      deep_b_tu[pos++] = '}';
    deep_b_tu[pos++] = '}';
    deep_b_tu[pos] = '\0';
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(deep_b_tu), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    memset(long_id, 'a', 100);
    long_id[100] = '\0';
    CDD_SNPRINTF(long_tu, sizeof(long_tu),
                 "int %s_f(int %s) { int x = %s_f(1) + (%s * 1); "
                 "%s * x; return x; }\n",
                 long_id, long_id, long_id, long_id, long_id);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(long_tu), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    {
      static const char *const k_76_eof_tus[] = {
          "+ -1",
          "+ + -1",
          "1 - - 2",
          "unsigned g_upp = -1U + +1U;",
          "1 << 2 <",
          "1 << 2 +",
          "< 1 & 2 == 0",
          "& 1 & 2 == 0",
          "; & 1 == 0",
          "; | 1 == 0",
          "1 & ; 0",
          "1 & 2 == 0",
          "int g = 1 & 2 == 0",
          "int g = 1 & 2 ==",
          "int g = 1 &",
          "& x",
          "-x",
          "int g = -",
          "int g = -+",
          "int g = -sizeof",
          "int g = -sizeof()",
          "int g = -sizeof(int)",
          "struct S { int a; }; int f(void) { return -sizeof(struct S){0}; }",
          ("struct S { unsigned a; }; unsigned f(void) { return -(struct "
           "S){1U}.a; }"),
          "int g = -( )",
          "int g = -(size_t)",
          "int g = -'a' + -\"s\"",
          "void f(void) { -; }",
          "struct S { unsigned a; }; unsigned f(struct S *p) { return -p->; }",
          "unsigned f(unsigned u) { return -u++; }",
          "unsigned f(unsigned u) { return -u + 1U; }",
          "void f(void) { for }",
          "void f(void) { for ; }",
          "void f(void) { do }",
          "void f(void) { do {} }",
          "void f(void) { do ; not_while; }",
          "void f(void) { do ; while }",
          "void f(void) { do ; while (0 }",
          "void f(void) { do ; while [0]; }",
          "void f(int s, unsigned u) { < u; u < ; }",
          "void f(void) { int x = ; }",
          "void f(void) { int x; x = ; x = 1, = 2; }",
          "void f(void) { if }",
          "void f(void) { if ; }",
          "void f(void) { if () {} }",
          "void f(int x) { if (= x) {} if (x =) {} }",
          "void f(int x) { if (< x) {} if (x <) {} if ((x = 1 &)) {} }",
          "void f(void) { return; }"};
      static const char *const k_76_trunc_tus[] = {
          ("struct S { unsigned a; };\n"
           "unsigned g_arr[2];\n"
           "unsigned g_tr = -(size_t)1 + -sizeof(int) + -((struct S *)0)->a + "
           "-g_arr[0] + (1 & 2 == 0);\n"
           "do { g_tr = 1; } while (0);\n"),
          "int g_if_tr; if ((g_if_tr = 1)) {}"};
      size_t ei;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
      cfg.msvc_ver = 1400;
      cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;
      for (ei = 0; ei < sizeof(k_76_eof_tus) / sizeof(k_76_eof_tus[0]); ei++) {
        if (cdd_cst_parse(az_span_create_from_str(k_76_eof_tus[ei]), &tree) ==
            CDD_C_SUCCESS) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
        }
      }
      /* Token-prefix truncation & delimiter mutation on file-scope/fn TUs */
      for (ei = 0; ei < 2; ei++) {
        size_t orig_sz = 0;
        size_t tsz;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_76_trunc_tus[ei]), &tree));
        orig_sz = tree->base_tokens->size;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        for (tsz = 1; tsz < orig_sz; tsz++) {
          cdd_token_list_t *orig_tl;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_76_trunc_tus[ei]),
                                  &tree));
          orig_tl = tree->base_tokens;
          orig_tl->size = tsz;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
          if (tree->base_tokens == orig_tl)
            orig_tl->size = orig_sz;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
        }
      }
      /* Unclosed-delimiter mutation inside parsed TUs (`rb == total`,
         `cpd != 0`, `b4 == 0`, `op_s == total`, `mi == total`, `cl == total`,
         `lp == total`) */
      {
        static const char *const k_mut_tus[] = {
            "void f(void) { do { int a = 1; } while (0); }",
            "int g = (1 + 2) - 1;",
            "(1 + 2) - 1",
            "void f(void) { if (1) {} }",
            "int g = - 1",
            "struct S { unsigned a; }; unsigned g_p = -((struct S *)0)->a",
            "unsigned g_a[2]; unsigned g_b = -g_a[0]",
            "void f(void) { if (1) {} }",
            "unsigned g_u1 = 1U; unsigned g_u2 = -g_u1 + 1U"};
        size_t mi;
        for (mi = 0; mi < 9; mi++) {
          if (cdd_cst_parse(az_span_create_from_str(k_mut_tus[mi]), &tree) ==
              CDD_C_SUCCESS) {
            size_t ti;
            for (ti = 0; ti < tree->base_tokens->size; ti++) {
              cdd_token_t *tk = &tree->base_tokens->tokens[ti];
              if (mi == 0 && tk->kind == CDD_TOKEN_RBRACE) {
                tk->kind = CDD_TOKEN_SEMICOLON;
              } else if (mi == 1 && tk->kind == CDD_TOKEN_LPAREN) {
                tk->kind = CDD_TOKEN_SEMICOLON;
              } else if (mi == 3 && tk->kind == CDD_TOKEN_RPAREN && ti > 4) {
                tk->kind = CDD_TOKEN_SEMICOLON;
              } else if (mi == 4 && tk->kind == CDD_TOKEN_NUMBER) {
                tk->length = 0;
              } else if (mi == 5 && ti + 1 == tree->base_tokens->size) {
                tk->length = 0;
              } else if (mi == 6 && tk->kind == CDD_TOKEN_RBRACKET && ti > 6) {
                tk->kind = CDD_TOKEN_SEMICOLON;
              } else if (mi == 7 && ti > 6) {
                tk->length = 0;
              } else if (mi == 8 && ti + 2 >= tree->base_tokens->size) {
                tk->length = 0;
              }
            }
            ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
            tree = NULL;
          }
        }
      }
    }
  }

#ifdef CDD_BUILD_TESTS
  /* 6. Complete fault-injection sweeps (`g_cdd_step_fail`, `g_gnu_malloc_fail`,
        `g_gnu_replace_fail`, `g_cdd_alloc_fail`) reaching every Section 7.6
        sub-pass */
  {
    static const char *const k_76_f0_a =
        "#include <nonnull_hdr76.h>\n"
        "#define M76(a) do { /* 'q' */ (a)++; } while ( 0 )\n"
        "#define MY_NULL_76 NULL\n"
        "struct FBx76 { unsigned int uf; };\n"
        "int g_f76 = 1;\n"
        "size_t strlen(const char *s);\n"
        "char *strerror(int e);\n"
        "unsigned int fn_1u_f76(int a);\n"
        "void tk_76(int a);\n"
        "void (*rfp_f76(int u))(int) { return 0; }\n";
    static const char *const k_76_f0_a2 =
        "int f76(int g_f76, int unused_p, register int rp, unsigned int u,\n"
        "        size_t sz, const char *s, int *p, long sl) {\n"
        "#ifdef EMPTY_76\n"
        "#endif\n"
        "#undef U76_F\n"
        "  _Atomic(int) at_f = sz;\n"
        "  struct { int in_a; } inl_f = { 0 };\n"
        "  struct FBx76 ag_f = { 0 };\n"
        "  unsigned int ua_f[1] = { 0 };\n"
        "  int (*fp_f)(int) = 0;\n"
        "  typedef int td_f;\n"
        "  td_f *tp_uninit;\n"
        "  int x = strlen(s);\n";
    static const char *const k_76_f0_b =
        "#ifdef EXTRA_76\n"
        "  int y = 0;\n"
        "#endif\n"
        "  unsigned int nu = -(unsigned int)u + (unsigned int)-sizeof(int) +\n"
        "                    -(u + 1U) + -ag_f.uf + -ua_f[0] +\n"
        "                    (fn_1u_f76(1) - u);\n"
        "  if (u) -u;\n"
        "  if (u) strerror(1);\n"
        "  x = u & 1U == 0U;\n";
    static const char *const k_76_f0_b2 =
        "  if ((x = (int)nu) && (u & 1U == 0U) && (0U == u & 1U) &&\n"
        "      (x == 1 & sl == 2) && (sz == -1 || -1 == sz || u < x ||\n"
        "      u < sl)) {\n"
        "    int x = 2;\n"
        "    for (int x = sz; (y = x); x--) { y += sz; *p++ += sz; }\n"
        "    tk_76(sz + (size_t)(x << 1 + 2));\n"
        "  }\n";
    static const char *const k_76_f0_c =
        "  if (at_f || inl_f.in_a || ag_f.uf || fp_f || tp_uninit) "
        "return -u ? 1 : 0;\n"
        "  do { x++; } while (0);\n"
        "  do x++; while (0);\n"
        "  return sz + (size_t)x;\n"
        "}\n";
    char f0_buf[2048];
    const char *k_76_faults[3];
    size_t ti;
    int fk;
    CDD_SNPRINTF(f0_buf, sizeof(f0_buf), "%s%s%s%s%s", k_76_f0_a, k_76_f0_a2,
                 k_76_f0_b, k_76_f0_b2, k_76_f0_c);
    k_76_faults[0] = f0_buf;
    k_76_faults[1] = "#pragma once\n#include <stddef.h>\n"
                     "static int h76_o(int u) { return 0; }\n";
    k_76_faults[2] =
        "#ifndef H76_G\n#define H76_G\nstatic int h76_g(int u) { return 0; }\n"
        "#endif\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.msvc_ver = 1400;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;
    for (ti = 0; ti < sizeof(k_76_faults) / sizeof(k_76_faults[0]); ti++) {
      for (fk = 1; fk <= 50000; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_76_faults[ti]), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 1500; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_76_faults[ti]), &tree));
        g_gnu_malloc_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 1000; fk++) {
        int rem = 0;
        cdd_c_error_t rrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_76_faults[ti]), &tree));
        g_gnu_replace_fail = fk;
        rrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (rrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 1500; fk++) {
        int rem = 0;
        cdd_c_error_t arc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_76_faults[ti]), &tree));
        g_cdd_alloc_fail = fk;
        arc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (arc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif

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
  RUN_TEST(test_msvc_port_dynamic_table_scaling_and_oom);
  RUN_TEST(test_msvc_port_ws3_restrict_spellings);
  RUN_TEST(test_msvc_port_ws5_7_1_scoped_and_addr_taint);
  RUN_TEST(test_msvc_port_ws5_7_2_llp64_casts_masks_fmt_shifts);
  RUN_TEST(test_msvc_port_ws5_7_3_atomic_and_array_ptrs);
  RUN_TEST(test_msvc_port_ws5_7_4_assert_and_struct_zero_init);
  RUN_TEST(test_msvc_port_ws5_7_5_sdk_safecrt_preproc_posix_ptrs);
  RUN_TEST(test_msvc_port_ws5_7_6_w4_clean_lowering);
  RUN_TEST(test_msvc_port_ws5_7_7_dll_extern_data_annotation);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_MSVC_PORT_H */
