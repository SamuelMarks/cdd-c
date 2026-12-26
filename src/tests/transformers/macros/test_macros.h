/**
 * @file test_macros.h
 * @brief Unit tests and mocks in test_macros.h.
 */
#ifndef TEST_CDD_TRANSFORM_MACROS_H
#define TEST_CDD_TRANSFORM_MACROS_H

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

/* Moved extern declarations for C89 compliance */
extern C_CDD_EXPORT int g_cdd_cst_alloc_node_fail;
extern C_CDD_EXPORT int g_cdd_cst_realloc_fail;
extern C_CDD_EXPORT int g_cdd_query_err_fail;

/**
 * @brief Test macro transformation of simple AST macros.
 *
 * @return The result of the test.
 */
TEST test_cdd_transform_macros(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = cdd_test_mut_str("#define FOO(a) a + 1\nint main() {\n  "
                                      "return FOO(42);\n}\n");
  char *out = NULL;
  int rc = 0;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));

  rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
  ASSERT_EQ(0, rc);

  rc = cdd_transform_macros(tree, &config);
  ASSERT_EQ(0, rc);

  rc = cdd_cst_emit(tree, &out);
  ASSERT_EQ(0, rc);

  printf("OUT WAS:\n[%s]\n", out);

  ASSERT(strstr(out, "FOO(42)") == NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_cdd_transform_macros_operators.
 * @return Greatest test result.
 */
TEST test_cdd_transform_macros_operators(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "#define STRINGIFY(x) #x\n"
                     "#define CONCAT(a, b) a ## b\n"
                     "int main() {\n"
                     "  STRINGIFY(hello);\n"
                     "  CONCAT(4, 2);\n"
                     "}\n";
  char *out = NULL;
  int rc = 0;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));

  rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
  ASSERT_EQ(0, rc);

  rc = cdd_transform_macros(tree, &config);
  ASSERT_EQ(0, rc);

  rc = cdd_cst_emit(tree, &out);
  ASSERT_EQ(0, rc);

  printf("OUT WAS:\n[%s]\n", out);

  ASSERT(strstr(out, "STRINGIFY(hello)") == NULL);
  ASSERT(strstr(out, "\"hello\"") != NULL);
  ASSERT(strstr(out, "CONCAT(4, 2)") == NULL);
  ASSERT(strstr(out, "42") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test test_cdd_transform_macros_alloc_fails.
 * @return Greatest test result.
 */
TEST test_cdd_transform_macros_alloc_fails(void) {
  cdd_cst_tree_t *tree = NULL;
  const char *code = "#define STRINGIFY(x) #x\n"
                     "#define CONCAT(a, b) a ## b\n"
                     "#define FOO(a) a + 1\n"
                     "int main() {\n"
                     "  STRINGIFY(hello);\n"
                     "  CONCAT(4, 2);\n"
                     "  FOO(42);\n"
                     "}\n";
  int rc = 0;
  int k;
  cdd_transform_config_t config;
  memset(&config, 0, sizeof(config));

  /* Null arg */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_macros(NULL, &config));

  /* Null root */
  {
    cdd_cst_tree_t empty_tree;
    memset(&empty_tree, 0, sizeof(empty_tree));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_transform_macros(&empty_tree, &config));
  }

  for (k = 1; k < 500; k++) {
    tree = NULL;
    g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(code), &tree);
#ifdef CDD_BUILD_TESTS
    /* extern C_CDD_EXPORT int g_cdd_cst_alloc_node_fail; (moved to global) */
    /* extern C_CDD_EXPORT int g_cdd_cst_realloc_fail; (moved to global) */
    g_cdd_cst_alloc_node_fail = k;
    g_cdd_cst_realloc_fail = 0;
#endif
    rc = cdd_transform_macros(tree, &config);
    ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_MEMORY ||
           rc == CDD_C_ERROR_UNKNOWN);
#ifdef CDD_BUILD_TESTS
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_cst_realloc_fail = 0;
#endif
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }

  for (k = 1; k < 500; k++) {
    tree = NULL;
    g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(code), &tree);
#ifdef CDD_BUILD_TESTS
    /* extern C_CDD_EXPORT int g_cdd_cst_alloc_node_fail; (moved to global) */
    /* extern C_CDD_EXPORT int g_cdd_cst_realloc_fail; (moved to global) */
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_cst_realloc_fail = k;
#endif
    rc = cdd_transform_macros(tree, &config);
    ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_MEMORY ||
           rc == CDD_C_ERROR_UNKNOWN);
#ifdef CDD_BUILD_TESTS
    g_cdd_cst_alloc_node_fail = 0;
    g_cdd_cst_realloc_fail = 0;
#endif
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  }

#ifdef CDD_BUILD_TESTS
  {
    /* extern C_CDD_EXPORT int g_cdd_query_err_fail; (moved to global) */

    /* Fail on FOO */
    tree = NULL;
    g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(code), &tree);
    g_cdd_query_err_fail = 1;
    rc = cdd_transform_macros(tree, &config);
    g_cdd_query_err_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

    /* Fail on STRINGIFY (no FOO in code) */
    tree = NULL;
    g_cdd_last_alloc_err = cdd_cst_parse(
        az_span_create_from_str("STRINGIFY(hello); CONCAT(4, 2);"), &tree);
    g_cdd_query_err_fail = 1;
    rc = cdd_transform_macros(tree, &config);
    g_cdd_query_err_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

    /* Fail on CONCAT (no FOO, no STRINGIFY in code) */
    tree = NULL;
    g_cdd_last_alloc_err =
        cdd_cst_parse(az_span_create_from_str("CONCAT(4, 2);"), &tree);
    g_cdd_query_err_fail = 1;
    rc = cdd_transform_macros(tree, &config);
    g_cdd_query_err_fail = 0;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

    tree = NULL;
    g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(code), &tree);
    config.indent_width = -1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &config));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, NULL));
    config.indent_width = 2;
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

    for (k = 1; k <= 120; ++k) {
      tree = NULL;
      g_cdd_last_alloc_err =
          cdd_cst_parse(az_span_create_from_str(code), &tree);
      CDD_STEP_FAIL_BEGIN(k);
      rc = cdd_transform_macros(tree, &config);
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      if (rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
        CDD_STEP_FAIL_BEGIN(0);
        break;
      }
      CDD_STEP_FAIL_BEGIN(0);
    }
  }
#endif
  g_fail_io_after = -1;
  PASS();
}

/**
 * @brief Unit test for selective extension-macro expansion, GNU variadics, and
 * `#include_next` lowering under porting mode.
 *
 * @return Greatest test result.
 */
TEST test_cdd_transform_macros_porting_extensions(void) {
  static const char *const k_lines[] = {
      "#include_next <limits.h>\n",
      "#include_next <stdlib.h>\n",
      "#include_next \"local_next.h\"\n",
      "#include_next <>\n",
      "#include_next \n",
      "  #  include_next <unistd.h>\n",
      "  #  define IND_VAR( ... ) ({ __VA_ARGS__; })\n",
      "#define OBJ_EXT __attribute__((packed))\n",
      "#define BAD_UNCLOSED(a\n",
      "#define \n",
      "#define NAMED_V2(fmt, args... ) printf(fmt, args, ## args , ##fmt)\n",
      "#define NON_PH(a) ({ int _z = (a); /* #notp */ _z; })\n",
      "#define STR_ESC(x, y) ({ const char *_s = #x #notp; (y); })\n",
      "#define DBG(fmt, args...) /* cmt */ printf(fmt, ##args) // trailing\n",
      "#define EMPTY_M   \n",
      "#define VAR_EXT(a, ...) ({ int __v = (a); __v + (__VA_ARGS__); })\n",
      "#define INTOFF ({ int __x = 1; __x++; })\n",
      "#define LITERAL(T) ( T )\n",
      "#define SEC_ATTR(s, a, b) __attribute__((section(#s), a ## b))\n",
      "#define BUF_LIT(s) &(const struct B) { s }\n",
      "#define RET_LIT(s) return (struct B) { s }\n",
      "#define INIT_LIT(s) (struct B) { s }\n",
      "#define IF_BLK_M(x) if ((x)) { (x) = 0; }\n",
      "struct B { const char *p; };\n",
      "SEC_ATTR(mysec, pack, ed) struct P { char c; };\n",
      "OBJ_EXT struct PObj { char c; };\n",
      "void run(void) {\n",
      "  struct B b = LITERAL(struct B){ \"hi\" };\n",
      "  int plain_cast = LITERAL(int) 5;\n",
      "  int se = STR_ESC(\"q\", (1 + 2));\n",
      "  int fn_not_call = VAR_EXT;\n",
      "  const struct B *bp = BUF_LIT(\"yo\");\n",
      "  int v = INTOFF + VAR_EXT((1 + 1), 2) + plain_cast + se +\n",
      "          fn_not_call;\n",
      "  if (b.p && bp && v) {}\n",
      "}\n"};
  char code[2048];
  size_t li;
  size_t pos = 0;
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_c_error_t rc;
  cdd_transform_config_t cfg;
  int k;

  for (li = 0; li < sizeof(k_lines) / sizeof(k_lines[0]); li++) {
    size_t ll = strlen(k_lines[li]);
    memcpy(code + pos, k_lines[li], ll);
    pos += ll;
  }
  code[pos] = '\0';

  memset(&cfg, 0, sizeof(cfg));
  cfg.with_auto_win_msvc = 1;
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  rc = cdd_cst_parse(az_span_create_from_str(code), &tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_transform_macros(tree, &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_cst_emit(tree, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

  ASSERT(strstr(out, "<../include/limits.h>") != NULL);
  ASSERT(strstr(out, "<../ucrt/stdlib.h>") != NULL);
  ASSERT(strstr(out, "#define DBG(fmt, ...) printf(fmt, ##__VA_ARGS__)") !=
         NULL);
  ASSERT(strstr(out, "({ int __x = 1; __x++; })") != NULL);
  ASSERT(strstr(out, "( struct B )") != NULL &&
         strstr(out, "LITERAL(struct B)") == NULL);
  ASSERT(strstr(out, "__attribute__((section(\"mysec\"), packed))") != NULL);
  ASSERT(strstr(out, "&(const struct B) { \"yo\" }") != NULL);
  free(out);

#ifdef CDD_BUILD_TESTS
  for (k = 1; k <= 1500; ++k) {
    tree = NULL;
    g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(code), &tree);
    CDD_STEP_FAIL_BEGIN(k);
  s_rc_mac:
    if (tree) {
      cdd_c_error_t mrc = cdd_transform_macros(tree, &cfg);
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      if (mrc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
        CDD_STEP_FAIL_BEGIN(0);
        break;
      }
    }
    if (0)
      goto s_rc_mac;
    CDD_STEP_FAIL_BEGIN(0);
  }
  for (k = 1; k <= 1500; ++k) {
    tree = NULL;
    g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(code), &tree);
    if (tree) {
      cdd_c_error_t mrc;
      g_cdd_alloc_fail = k;
      mrc = cdd_transform_macros(tree, &cfg);
      g_cdd_alloc_fail = 0;
      g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
      if (mrc == CDD_C_SUCCESS) {
        break;
      }
    }
  }
  g_cdd_alloc_fail = 0;
  /* Unclosed top-level macro invocation + deep `-I` header chain */
  {
    static const char k_uncl[] =
        "#define CRLF_M(x) ({ (x); })\n"
        "#include \"h1.h\"\n"
        "#include_next <unistd.h>\n"
        "#include_next <limits.h>\n"
        "void f(void) { int x = H_CRLF(1, 2) + ZERO_ARG(); if (x) {} }\n"
        "CRLF_M(1\n";
    const char *idirs[1];
    g_cdd_last_alloc_err = makedir("test_mac_d");
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_mac_d/h1.h",
                            "#  define +123\n"
                            "#  define UNCL_P(a\n"
                            "#  define ZERO_ARG() ({ 1; })\n"
                            "#  define H_CRLF(a , b) ({ (a) + (b); })\r\n"
                            "#include \"h2.h\"\n"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_mac_d/h2.h", "#include \"h3.h\"\n"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_mac_d/h3.h", "#include \"h4.h\"\n"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_mac_d/h4.h", "#include \"h5.h\"\n"));
    {
      char huge_h[2300];
      memcpy(huge_h, "#define HUGE_M(x) ", 18);
      memset(huge_h + 18, 'a', 2200);
      memcpy(huge_h + 2218, "\ntypedef int h5_t;\n", 20);
      ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mac_d/h5.h", huge_h));
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_mac_d/unistd.h", "/* unistd */\n"));
    idirs[0] = "test_mac_d";
    cfg.include_dirs = idirs;
    cfg.num_include_dirs = 1;
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_uncl), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    for (k = 1; k <= 300; ++k) {
      tree = NULL;
      g_cdd_last_alloc_err =
          cdd_cst_parse(az_span_create_from_str(k_uncl), &tree);
      if (tree) {
        cdd_c_error_t mrc;
        g_cdd_alloc_fail = k;
        mrc = cdd_transform_macros(tree, &cfg);
        g_cdd_alloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (mrc == CDD_C_SUCCESS)
          break;
      }
    }
    for (k = 1; k <= 300; ++k) {
      tree = NULL;
      g_cdd_last_alloc_err =
          cdd_cst_parse(az_span_create_from_str(k_uncl), &tree);
      if (tree) {
        cdd_c_error_t mrc;
        CDD_STEP_FAIL_BEGIN(k);
        mrc = cdd_transform_macros(tree, &cfg);
        CDD_STEP_FAIL_BEGIN(0);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (mrc == CDD_C_SUCCESS)
          break;
      }
    }
    remove("test_mac_d/h1.h");
    remove("test_mac_d/h2.h");
    remove("test_mac_d/h3.h");
    remove("test_mac_d/h4.h");
    remove("test_mac_d/h5.h");
    remove("test_mac_d/unistd.h");
#ifdef _WIN32
    _rmdir("test_mac_d");
#else
    rmdir("test_mac_d");
#endif
  }
  /* Oversized TU `#define`, 0-arg asm `barrier()`, and nested macro table */
  {
    char bar_src[2400];
    size_t bp = 0;
    static const char k_bar_tail[] =
        "\n#define barrier() ({ __asm__ __volatile__(\"\" : : : \"memory\"); "
        "})\n"
        "#define BAR2() ({ asm volatile(\"\" : : : \"memory\"); })\n"
        "#define OBJ_EXT_B ({ int _ob = 1; _ob; })\n"
        "#define WRAP_INTOFF ({ int _w = OBJ_EXT_B; barrier ( ) + barrier() + "
        "barrier(1) + barrier; _w; })\n"
        "int use_bar(void) { return WRAP_INTOFF; }\n";
    memcpy(bar_src, "#define OVER_TU(x) ", 19);
    memset(bar_src + 19, 'q', 1700);
    bp = 1719;
    memcpy(bar_src + bp, k_bar_tail, sizeof(k_bar_tail));
    cfg.include_dirs = NULL;
    cfg.num_include_dirs = 0;
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(bar_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
    ASSERT(strstr(out, "#define barrier() _ReadWriteBarrier()") != NULL);
    ASSERT(strstr(out, "#define BAR2() _ReadWriteBarrier()") != NULL);
    free(out);
    for (k = 1; k <= 300; ++k) {
      tree = NULL;
      g_cdd_last_alloc_err =
          cdd_cst_parse(az_span_create_from_str(bar_src), &tree);
      if (tree) {
        cdd_c_error_t mrc;
        g_cdd_alloc_fail = k;
        mrc = cdd_transform_macros(tree, &cfg);
        g_cdd_alloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (mrc == CDD_C_SUCCESS)
          break;
      }
    }
    for (k = 1; k <= 300; ++k) {
      tree = NULL;
      g_cdd_last_alloc_err =
          cdd_cst_parse(az_span_create_from_str(bar_src), &tree);
      if (tree) {
        cdd_c_error_t mrc;
        CDD_STEP_FAIL_BEGIN(k);
        mrc = cdd_transform_macros(tree, &cfg);
        CDD_STEP_FAIL_BEGIN(0);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (mrc == CDD_C_SUCCESS)
          break;
      }
    }
  }
  /* Exhaustive edge-case branches across splice, cast-prefix, GNU variadics,
     header scanning, nested 3-hop table resolution, and buffer-cap clamping */
  {
    static const char *const k_edge_snippets[] = {
        "/* trail backslash */ #define TR_BS 1\\",
        "/* trail cr */ #define TR_CR 1\\\r",
        "/* trail crx */ #define TR_CRX 1\\\rx",
        "/* trail slash */ #define TR_SL 1/",
        "/* unclosed cmt */ #define TR_CMT 1 /* abc",
        "#define CR_ONLY 1\r",
        "",
        "#define_not_space 1\n"
        "#define BAD_CL ) { 1 }\n"
        "#define WORD6X(x) foobar(x) { }\n"
        "#define V1_CAST(a, ...) (a)\n"
        "#define NC1_CAST(a) (a + 1\n"
        "#define TIGHT_LIT(T) (T)\n"
        "#define TWO_TOK_CAST(T) (T *)\n"
        "#define NOT_PARAM_CAST(T) (int)\n"
        "#define F_EOF(",
        "#define F_BADP(123) ({ 1; })\n"
        "#define F_GVAR(fmt, args...) ({ int _q = _lead + same + args_more; "
        "printf(fmt, ##other, ##args_more, ##args); _q; })\n"
        "#define BV_VAR(...) ({ __asm__(\"\" : : : \"memory\"); })\n"
        "#define B_NOP() ({ __asm__(\"nop\" : : : \"memory\"); })\n"
        "#define B_CC() ({ __asm__(\"\" : : : \"cc\"); })\n",
        "#define TIGHT_LIT(T) (T)\n"
        "#define PASTE_HEAD(_p) ({ int _z = ##_p; const char *_s = #1 #_p; _z; "
        "})\n"
        "#define STR_BS(x) ({ const char *_s = #x; _s[0]; })\n"
        "#define VA_FAKE(a, ...) ({ int NOT_VA_ARGS = (a); NOT_VA_ARGS + 0 + "
        "(__VA_ARGS__ + 0); })\n"
        "#define HOP0 ({ 1; })\n"
        "#define HOP1 ({ HOP0; })\n"
        "#define HOP2 ({ HOP1; })\n"
        "#define HOP3 ({ HOP2; })\n"
        "int edge_fn(void) {\n"
        "  int a = PASTE_HEAD() + STR_BS(\"a\\\\b\") + VA_FAKE(1) + HOP3;\n"
        "  return a;\n"
        "}\n"
        "TIGHT_LIT(int)"};
    size_t si;
    for (si = 0; si < sizeof(k_edge_snippets) / sizeof(k_edge_snippets[0]);
         si++) {
      tree = NULL;
      if (cdd_cst_parse(az_span_create_from_str(k_edge_snippets[si]), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      }
    }

    /* Oversized `#define` ending directly in `//` comment at cap boundary,
       overlong macro name (>=96), overlong cast-prefix (>63), overlong GNU
       variadic param (>=48), >16 macro params, >128 extension macros, long
       norm_body/substitute/nested/arg buffers, and synthetic base_tokens==NULL
     */
    {
      static char big_tu[72000];
      size_t p = 0;
      int mi;
      /* 1. Oversized line hitting `//` right around 1535 bytes */
      memcpy(big_tu + p, "#define CMT_AT_CAP ", 19);
      p += 19;
      memset(big_tu + p, 'x', 1516);
      p += 1516;
      memcpy(big_tu + p, "// end\n", 7);
      p += 7;
      /* 2. Overlong macro name (100 chars) */
      memcpy(big_tu + p, "#define ", 8);
      p += 8;
      memset(big_tu + p, 'M', 100);
      p += 100;
      memcpy(big_tu + p, " ({ 1; })\n", 10);
      p += 10;
      /* 3. Overlong cast-prefix param (70 chars) */
      memcpy(big_tu + p, "#define BIG_CP(", 15);
      p += 15;
      memset(big_tu + p, 'P', 40);
      p += 40;
      memcpy(big_tu + p, ") (", 3);
      p += 3;
      memset(big_tu + p, 'Q', 70);
      p += 70;
      memcpy(big_tu + p, ")\n", 2);
      p += 2;
      /* 4. Overlong GNU variadic name (52 chars) & >50 char regular param & >16
            params */
      memcpy(big_tu + p, "#define BIG_GV(", 15);
      p += 15;
      memset(big_tu + p, 'v', 52);
      p += 52;
      memcpy(big_tu + p, "...) ({ 1; })\n", 14);
      p += 14;
      p += (size_t)CDD_SNPRINTF(
          big_tu + p, sizeof(big_tu) - p,
          "#define P18(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,"
          "a17,aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa) "
          "({ a1 + a16; })\n");
      /* 5. Near-1024 GNU variadic body & near-1536 expansion / nested bodies */
      memcpy(big_tu + p, "#define LONG_GV(g...) ({ int ", 29);
      p += 29;
      memset(big_tu + p, 'z', 995);
      p += 995;
      memcpy(big_tu + p, " = 1; g; })\n", 12);
      p += 12;
      /* 6. 2050 distinct extension macros to exceed CDD_MAX_EXT_MACROS (2048)
       */
      for (mi = 0; mi < 2050; mi++) {
        p += (size_t)CDD_SNPRINTF(big_tu + p, sizeof(big_tu) - p,
                                  "#define EM_%d ({ %d; })\n", mi, mi);
      }
      /* 7. Call P18 with 18 args (including >256-char arg token expression) and
            include_next unclosed / >192-char header */
      p += (size_t)CDD_SNPRINTF(big_tu + p, sizeof(big_tu) - p,
                                "#include_next <unclosed_hdr\n");
      memcpy(big_tu + p, "#include_next <", 15);
      p += 15;
      memset(big_tu + p, 'h', 200);
      p += 200;
      memcpy(big_tu + p, ".h>\n", 4);
      p += 4;
      p += (size_t)CDD_SNPRINTF(big_tu + p, sizeof(big_tu) - p,
                                "void big_call(void) { int r = P18(");
      memset(big_tu + p, '1', 135);
      p += 135;
      memcpy(big_tu + p, " + ", 3);
      p += 3;
      memset(big_tu + p, '2', 135);
      p += 135;
      p += (size_t)CDD_SNPRINTF(big_tu + p, sizeof(big_tu) - p,
                                ",2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,");
      memset(big_tu + p, '3', 135);
      p += 135;
      memcpy(big_tu + p, " + ", 3);
      p += 3;
      memset(big_tu + p, '4', 135);
      p += 135;
      p += (size_t)CDD_SNPRINTF(big_tu + p, sizeof(big_tu) - p,
                                "); if (r) {} }\n");
      big_tu[p] = '\0';

      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(big_tu), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    }

    /* Substitution / nested body overflow saturation & header-scanner edges */
    {
      char sat_tu[8192];
      char long_id[600];
      const char *idirs2[2];
      int hi;
      memset(long_id, 'A', 590);
      long_id[590] = '\0';
      CDD_SNPRINTF(
          sat_tu, sizeof(sat_tu),
          "#include \"scan_edge.h\"\n"
          "#include_next <stdlib.h>\n"
          "#define BIG_SUB ({ int %s = 1; int %s_2 = 2; %s + %s_2; })\n"
          "#define USE_SUB(a, ...) ({ int _u = BIG_SUB + (a) + (__VA_ARGS__) + "
          "(a) + (__VA_ARGS__) + (a) + (__VA_ARGS__) + %s; _u; })\n"
          "int sat_fn(void) { return USE_SUB(%s, %s); }\n",
          long_id, long_id, long_id, long_id, long_id, long_id, long_id);

      g_cdd_last_alloc_err = makedir("test_mac_e1");
      g_cdd_last_alloc_err = makedir("test_mac_e2");
      ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mac_e1/stdlib.h",
                                             "/* 1 hit non-unistd */\n"));
      {
        char se_buf[8192];
        size_t sp = 0;
        sp += (size_t)CDD_SNPRINTF(
            se_buf + sp, sizeof(se_buf) - sp,
            "#define_bad 1\n"
            "#define\tTAB_DEF ({ 1; })\n"
            "#ifdef X\n"
            "#endif\n"
            "#include_next <limits.h>\n"
            "#include\n"
            "#include 123\n"
            "#include \"\"\n"
            "#include \"unterm_h\n"
            "#include\t\"sub_ang.h\"\n"
            "#include\"sub_ang.h\"\n"
            "#include<sub_ang.h>\n"
            "#include \"sub_ang.h\"\n"
            "#define HDR_GVAR(fmt, args...) \\\r\n  ({ printf(fmt, args); })\n"
            "#define HDR_BS_X \\\rx\n");
        for (hi = 0; hi < 260; hi++) {
          char hpath[64];
          CDD_SNPRINTF(hpath, sizeof(hpath), "test_mac_e1/mh_%d.h", hi);
          ASSERT_EQ(CDD_C_SUCCESS,
                    write_to_file(
                        hpath, (hi == 0) ? "#include \"unterm_at_eof"
                                         : "/* cap */ #define E_EOF ({ 1; })"));
          sp += (size_t)CDD_SNPRINTF(se_buf + sp, sizeof(se_buf) - sp,
                                     "#include \"mh_%d.h\"\n", hi);
        }
        ASSERT_EQ(CDD_C_SUCCESS,
                  write_to_file("test_mac_e1/sub_ang.h",
                                "#define SUB_ESC ({ \"a\\\"b\"; })\n"
                                "#define SUB_CRLF_X \\\rx\n"
                                "#define SUB_A ({ 1; })"));
        ASSERT_EQ(CDD_C_SUCCESS,
                  write_to_file("test_mac_e1/scan_edge.h", se_buf));
      }
      idirs2[0] = "test_mac_e1";
      idirs2[1] = "test_mac_e2";
      cfg.with_auto_win_msvc = 0;
      cfg.include_dirs = idirs2;
      cfg.num_include_dirs = 0;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str("int x;\n"), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, NULL));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
      cfg.with_auto_win_msvc = 1;
      {
        cdd_token_list_t *saved_bt = tree->base_tokens;
        tree->base_tokens = NULL;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
        tree->base_tokens = saved_bt;
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

      cfg.with_auto_win_msvc = 0;
      cfg.num_include_dirs = 2;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(sat_tu), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

      /* Additional macro edge cases: oversized `#include_next`, buffer caps,
         4-pass nested resolution, 18-arg call, `_Bool`/char tokens, NULL dirs
       */
      {
        char ov_tu[8192];
        char id200[204];
        size_t op = 0;
        cdd_transform_config_t cfg_null_d;
        memset(id200, 'z', 200);
        id200[200] = '\0';
        op += (size_t)CDD_SNPRINTF(
            ov_tu + op, sizeof(ov_tu) - op,
            "#   \n"
            "#define\tTAB_TOP ({ 1; })\n"
            "#define BS_CR_ONLY \\\rx\n"
            "#define BAD_P(@) ({ 1; })\n"
            "#define VAR1(a, ...) (a)\n"
            "#define PRE_U() foo_(x) { 1 }\n"
            "#define PRE_SP() { if (1) {} }\n"
            "#define PASTE_LEAD(a)   ## a + ({ 1; })\n"
            "#define PASTE_NOMATCH(a) ({ #notp + a; })\n"
            "#define BAR_ASM() ({ asm volatile(\"\" ::: \"memory\"); })\n");
        op += (size_t)CDD_SNPRINTF(
            ov_tu + op, sizeof(ov_tu) - op,
            "#define G_EXTRA(f, args...) ({ f(1, ##args_sfx, ##args2); })\n"
            "#define ESC_Q_M ({ \"a\\\"b\"; })\n"
            "#define CAST_LONG_M(p) ("
            "very_long_identifier_exceeding_sixty_four_bytes_inside_parens_"
            "0123456789)\n"
            "#define CAST_TAB_M(p) (p\t)\n"
            "#define "
            "P1_LONG(very_long_param_name_exceeding_forty_eight_chars_012345) "
            "({ 1; })\n"
            "#define P18_M(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,"
            "a16,a17,a18) ({ 1; })\n"
            "#define STR_P2(aa, ab) ({ #ab; })\n");
        op += (size_t)CDD_SNPRINTF(ov_tu + op, sizeof(ov_tu) - op,
                                   "#include_next <%s%s%s.h>\n"
                                   "#define GROW_G(a...) ({ "
                                   "a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+"
                                   "a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+"
                                   "a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+"
                                   "a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+"
                                   "a+a+a+%s; })\n",
                                   id200, id200, id200, id200);
        op += (size_t)CDD_SNPRINTF(
            ov_tu + op, sizeof(ov_tu) - op,
            "#define SUB_Z ({ %s + %s; })\n"
            "#define OUT_Z ({ SUB_Z; SUB_Z; SUB_Z; %s; })\n"
            "#define CH5() ({ CH4(); })\n"
            "#define CH4() ({ CH3(); })\n"
            "#define CH3() ({ CH2(); })\n"
            "#define CH2() ({ CH1(); })\n"
            "#define CH1() ({ 1; })\n"
            "#define BIG_V(...) ({ __VA_ARGS__+__VA_ARGS__+__VA_ARGS__+"
            "__VA_ARGS__+__VA_ARGS__+__VA_ARGS__+__VA_ARGS__+__VA_ARGS__+"
            "%s; })\n",
            id200, id200, id200, id200);
        op += (size_t)CDD_SNPRINTF(
            ov_tu + op, sizeof(ov_tu) - op,
            "#define BIG_P(p) ({ p+p+p+p+p+p+p+p+%s; })\n"
            "#define V_TAIL(a, ...) ({ a + __VA_ARGS__; })\n"
            "#define M18(a) ({ a; })\n"
            "void run_ov(void) {\n"
            "  const char *s = \"hi\";\n"
            "  char c = 'q';\n"
            "  __int128 i128 = 0;\n"
            "  int x = PASTE_LEAD(1) + PASTE_NOMATCH(2) + V_TAIL(1, 2, 3);\n"
            "  int y = M18(1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19);\n"
            "  STR_P2(1, 2);\n"
            "  BIG_V(%s);\n"
            "  BIG_P(%s + %s);\n"
            "  (void)s; (void)c; (void)i128; (void)x; (void)y;\n"
            "}\n",
            id200, id200, id200, id200);

        memset(&cfg_null_d, 0, sizeof(cfg_null_d));
        cfg_null_d.with_auto_win_msvc = 1;
        cfg_null_d.include_dirs = NULL;
        cfg_null_d.num_include_dirs = 0;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(ov_tu), &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg_null_d));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(
                                    "#define E0_W ({ 1; })\nint w = E0_W;\n"),
                                &tree));
        tree->base_tokens->tokens[1].length = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg_null_d));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

        cfg_null_d.include_dirs = idirs2;
        cfg_null_d.num_include_dirs = 0;
        tree = NULL;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("#include_next <limits.h>\n"),
                          &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg_null_d));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

        tree = NULL;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("#include_next <limits.h>\n"),
                          &tree));
        /* Whitespace-only directive exercises `w == 0` trim boundary */
        tree->base_tokens->tokens[0].start = (const uint8_t *)"   ";
        tree->base_tokens->tokens[0].length = 3;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg_null_d));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

        /* Tab-whitespace directives, comment `*` non-end, >192-char scanned
           `#include`, and byte-level `cap` boundaries in substitute/nested */
        {
          char tab_tu[8192];
          char big_inc_h[512];
          char s220[224];
          size_t tp = 0;
          memset(s220, 'k', 220);
          s220[220] = '\0';
          CDD_SNPRINTF(big_inc_h, sizeof(big_inc_h),
                       "\t#\tinclude \"%s.h\"\n"
                       "#define H_INNER() ({ 1; })\n",
                       s220);
          ASSERT_EQ(CDD_C_SUCCESS,
                    write_to_file("test_mac_e1/tab_inc.h", big_inc_h));

          tp += (size_t)CDD_SNPRINTF(
              tab_tu + tp, sizeof(tab_tu) - tp,
              "#include \"tab_inc.h\"\n"
              "#\tinclude_next\t<limits.h>\n"
              "#\tdefine CMT_STAR ({ 1; }) /* a * b */\t\n"
              "#define CL_TAB1() ((struct S)\t{ 0 })\n"
              "#define CL_TAB2() +\t(struct S){ 0 }\n"
              "#define CP_TAB(T) (\tT\t)\n"
              "#\tdefine V_TAB1(\ta\t,\t...\t)\t({ a; })\t\n"
              "#define V_TAB2(a, args...\t) printf(a, ##\targs)\n"
              "#define PASTE_TAB(a, b) ({ int x = a\t##\tb; x; })\n");
          tp += (size_t)CDD_SNPRINTF(
              tab_tu + tp, sizeof(tab_tu) - tp,
              "#define N_IN() ({ %s; })\n"
              "#define N_WRAP() ({ N_IN\t(\t); N_IN(); N_IN(); N_IN();"
              "0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+"
              "0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0; "
              "})\n",
              s220);
          tp += (size_t)CDD_SNPRINTF(
              tab_tu + tp, sizeof(tab_tu) - tp,
              "#define CAP_SUB(p, q) ({ p+p+p+p+p+p+p+#q+"
              "0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0; })\n"
              "#define CAP_STR(p, q) ({ p+p+p+p+p+p+"
              "0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+"
              "0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+"
              "0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+"
              "#q; })\n"
              "void use_tabs(void) {\n"
              "  int a = PASTE_TAB(1, 2) + N_WRAP();\n"
              "  CAP_SUB(%s, %s);\n"
              "  CAP_STR(%s, %s);\n"
              "  (void)a;\n"
              "}\n",
              s220, s220, s220, s220);

          cfg_null_d.include_dirs = idirs2;
          cfg_null_d.num_include_dirs = 2;
          tree = NULL;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(tab_tu), &tree));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg_null_d));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          remove("test_mac_e1/tab_inc.h");
        }
      }

      for (hi = 0; hi < 260; hi++) {
        char hpath[64];
        CDD_SNPRINTF(hpath, sizeof(hpath), "test_mac_e1/mh_%d.h", hi);
        remove(hpath);
      }
      remove("test_mac_e1/stdlib.h");
      remove("test_mac_e1/sub_ang.h");
      remove("test_mac_e1/scan_edge.h");
#ifdef _WIN32
      _rmdir("test_mac_e1");
      _rmdir("test_mac_e2");
#else
      rmdir("test_mac_e1");
    _rmdir_unused_lbl:
      if (0)
        goto _rmdir_unused_lbl;
      rmdir("test_mac_e2");
#endif
    }
  }
#else
  k = 0;
  if (k)
    k = 0;
#endif
  PASS();
}

/**
 * @brief Verifies included-only macro harvesting, preprocessor `#if` branch
 * tracking, `CDD_BI_INLINE` and function declarator protection, `,
 * ##__VA_ARGS__` comma elision, transitive `asm` extension macros, and
 * `#endif` newline preservation.
 *
 * @return Greatest test result.
 */
TEST test_cdd_transform_macros_branch_and_decl_protection(void) {
  static const char *const k_tu_lines[] = {
      "#include \"active_hdr.h\"\n",
      "#if 0\n",
      "#include \"sdscompat.h\"\n",
      "#define BAD_IF0(x) ({ (x) + 999; })\n",
      "#endif\n",
      "#ifdef __sun\n",
      "#define BAD_SUN(x) ({ (x) + 888; })\n",
      "#endif\n",
      "#if defined(_MSC_VER) && defined(_M_IX86)\n",
      "#define BAD_X86(x) ({ (x) + 777; })\n",
      "#endif\n",
      "#if BYTE_ORDER == BIG_ENDIAN || defined(__BIG_ENDIAN__)\n",
      "#define BAD_BE(x) ({ (x) + 666; })\n",
      "#elif defined(__GNUC__)\n",
      "#define BAD_GNUC(x) ({ (x) + 555; })\n",
      "#elif BYTE_ORDER == LITTLE_ENDIAN && (1 + 2 * 3 - 1 == 6) && "
      "((8 >> 1) == (2 << 1)) && (7 & 3) && (1 | 2) && (3 ^ 1) && "
      "(5 > 2) && (2 < 5) && (5 >= 5) && (2 <= 2) && (3 != 4) && "
      "(4 / 2 == 2) && (5 % 3 == 2) && (1 / 0 == 0) && (1 % 0 == 0) && "
      "(!0 && ~0 && -1 && +1UL) && !__has_builtin(foo) && defined _WIN32\n",
      "#define ACTIVE_LE(x) ({ (x) + 10; })\n",
      "#endif\n",
      "#if defined(XXH_INLINE_ALL)\n",
      "#define BAD_XXH(x) ({ (x) + 444; })\n",
      "#endif\n",
      "#define CDD_BI_INLINE __inline__ __attribute__((unused))\n",
      "#define adjust_uint(n) (n)\n",
      "#define pw_encrypt(a, b, c) ({ pw_encrypt(a, b); })\n",
      "#define SIT(c, s) ({ (c) + (s); })\n",
      "#define FAIL(msg, ...) log_w(\"Reason: \" #msg, ##__VA_ARGS__)\n",
      "#define barrier() asm volatile (\"\":::\"memory\")\n",
      "#define ASSIGN_CONST_PTR(p, v) do { *(void**)(p) = (void*)(v); "
      "barrier(); } while (0)\n",
      "#define SET_PTR_TO_GLOBALS(x) ASSIGN_CONST_PTR(&g, x)\n",
      "typedef struct { int a; } my_t;\n",
      "static CDD_BI_INLINE int __cdd_builtin_ctz(unsigned x) { return (int)x; "
      "}\n",
      "unsigned long adjust_uint(unsigned long n) { return n; }\n",
      "extern char *pw_encrypt(const char *clear, const char *salt, int c);\n",
      "extern \"C\" int SIT(int c, int s) __attribute__((unused));\n",
      "static int SIT(int c, int syntax) { return c + syntax; }\n",
      "void *g;\n",
      "int suppressint;\n",
      "void run_repros(void *x) {\n",
      "  int a = BAD_IF0(1) + BAD_SUN(1) + BAD_X86(1) + BAD_BE(1) + "
      "BAD_GNUC(1) + BAD_XXH(1) + ACTIVE_LE(2) + sds_ok(3);\n",
      "  my_t m1 = adjust_uint(const my_t){ 1 };\n",
      "  int arr_cl = sizeof(adjust_uint(int[2]){ 1, 2 });\n",
      "  FAIL(\"only one arg\");\n",
      "  FAIL(\"two\", 42);\n",
      "  SET_PTR_TO_GLOBALS(x);\n",
      "#ifdef FOO\n",
      "  a = 1;\n",
      "#endif\n",
      "  INTOFF;\n",
      "  (void)a; (void)m1; (void)arr_cl;\n",
      "}\n"};
  static const char *const k_active_hdr_lines[] = {
      "/*\n#include \"sdscompat.h\"\n#define sdslen hi_sdslen\n*/\n",
      "// top line comment\n",
      "#ifndef ACTIVE_HDR_H\n",
      "#define ACTIVE_HDR_H\n",
      "#define NEG_SYM -1\n",
      "#define TEMP_A(x) ({ (x); })\n",
      "#define TEMP_B(x) ({ (x); })\n",
      "#undef TEMP_A\n",
      "#undef TEMP_B\n",
      "#\tundef\n",
      "#in\n#line 1\n#ident \"x\"\n",
      "#if 0\n#ifdef INACT_IFD\n#elif 1\n#endif\n#undef KEEP_EXT\n#endif\n",
      "#ifdef\n#endif\n",
      "#include \"unterm_comment.h\"\n",
      "#define sds_ok(x) ({ (x) + 1; })\n",
      "#define REDEF_E(x) ({ (x); })\n",
      "#define REDEF_E(x) sds_ok(x)\n",
      "#define REDEF_E2(x) ({ (x); })\n",
      "#define REDEF_E2(x) ({ (x) + 1; })\n",
      "#define REDEF_M(x) ({ (x); })\n",
      "#define OTHER_EXT() ({ 2; })\n",
      "#define REDEF_M(x) 1\n",
      "#define INTOFF ({ suppressint++; 0; })\n",
      "int hdr_code = 4 / 2; /* mid comment */ // end line\n",
      "#endif\n",
      "// eof comment without newline"};
  char k_active_hdr[1024];
  size_t hpos = 0;
  char tu_buf[3072];
  size_t pos = 0;
  size_t li;
  const char *idirs[2];
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  for (li = 0; li < sizeof(k_tu_lines) / sizeof(k_tu_lines[0]); li++) {
    size_t l = strlen(k_tu_lines[li]);
    memcpy(tu_buf + pos, k_tu_lines[li], l);
    pos += l;
  }
  tu_buf[pos] = '\0';

  for (li = 0; li < sizeof(k_active_hdr_lines) / sizeof(k_active_hdr_lines[0]);
       li++) {
    size_t l = strlen(k_active_hdr_lines[li]);
    memcpy(k_active_hdr + hpos, k_active_hdr_lines[li], l);
    hpos += l;
  }
  k_active_hdr[hpos] = '\0';

  g_cdd_last_alloc_err = makedir("test_mac_sc_src");
  g_cdd_last_alloc_err = makedir("test_mac_sc_hire");
  /* Put rogue `sdscompat.h` and conflicting `active_hdr.h` in `-I` dir 0, while
     `tree->source_dir` ("test_mac_sc_src") holds the real `active_hdr.h`! */
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_mac_sc_hire/sdscompat.h",
                          "#define sds_ok(x) ({ (x) + 99999; })\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_mac_sc_hire/active_hdr.h",
                                         "#include \"sdscompat.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_mac_sc_src/active_hdr.h", k_active_hdr));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_mac_sc_src/unterm_comment.h",
                          "int uc_line /* unclosed eof comment"));

  idirs[0] = "test_mac_sc_hire";
  idirs[1] = "test_mac_sc_src";
  memset(&cfg, 0, sizeof(cfg));
  cfg.with_auto_win_msvc = 1;
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.msvc_ver = 1400;
  cfg.include_dirs = idirs;
  cfg.num_include_dirs = 2;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(tu_buf), &tree));
  tree->source_dir = "test_mac_sc_src";
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

  /* 4a: unincluded sdscompat.h NOT harvested; local active_hdr.h won */
  ASSERT(strstr(out, "99999") == NULL);
  ASSERT(strstr(out, "({ (3) + 1; })") != NULL);
  /* 4b: inactive `#if 0`, `__sun`, `_M_IX86`, `BIG_ENDIAN`, `__GNUC__`,
     `XXH_INLINE_ALL` NOT expanded; `ACTIVE_LE` IS expanded; `CDD_BI_INLINE`
     preserved! */
  ASSERT(strstr(out, "BAD_IF0(1)") != NULL);
  ASSERT(strstr(out, "BAD_SUN(1)") != NULL);
  ASSERT(strstr(out, "BAD_X86(1)") != NULL);
  ASSERT(strstr(out, "BAD_BE(1)") != NULL);
  ASSERT(strstr(out, "BAD_GNUC(1)") != NULL);
  ASSERT(strstr(out, "BAD_XXH(1)") != NULL);
  ASSERT(strstr(out, "({ (2) + 10; })") != NULL);
  ASSERT(strstr(out, "static CDD_BI_INLINE int __cdd_builtin_ctz") != NULL);
  /* 4c: function definitions & prototypes untouched! */
  ASSERT(strstr(out, "unsigned long adjust_uint(unsigned long n)") != NULL);
  ASSERT(strstr(out, "extern char *pw_encrypt(const char *clear") != NULL);
  ASSERT(strstr(out, "static int SIT(int c, int syntax)") != NULL);
  /* 4d: `, ##__VA_ARGS__` elided comma on 1-arg call, preserved on 2-arg call
   */
  ASSERT(strstr(out, "log_w(\"Reason: \" \"\\\"only one arg\\\"\")") != NULL);
  ASSERT(strstr(out, "log_w(\"Reason: \" \"\\\"two\\\"\", 42)") != NULL);
  /* 4e: transitive `SET_PTR_TO_GLOBALS(x)` -> `ASSIGN_CONST_PTR` -> `barrier`
   */
  ASSERT(strstr(out, "asm volatile (\"\":::\"memory\")") != NULL);
  /* 4f: newline preserved after `#endif` before expanded `INTOFF` */
  ASSERT(strstr(out, "#endif\n  ({ suppressint++; 0; });") != NULL);
  free(out);
  out = NULL;

  /* Full pipeline (`CDD_PASS_MACROS | CDD_PASS_GNU | CDD_PASS_C_LOWERING`) on
     4e + 4f + Watcom/ISO-C99 profiles + declarator/cast-prefix edge branches */
  {
    static const char k_pipe_src[] =
        "#include \"active_hdr.h\"\n"
        "#define barrier() asm volatile (\"\":::\"memory\")\n"
        "#define ASSIGN_CONST_PTR(p, v) do { *(void**)(p) = (void*)(v); "
        "barrier(); } while (0)\n"
        "#define SET_PTR_TO_GLOBALS(x) ASSIGN_CONST_PTR(&g, x)\n"
        "void *g;\nint suppressint;\n"
        "void f(void *x) {\n#ifdef FOO\n  suppressint = 1;\n#endif\n"
        "  INTOFF;\n  SET_PTR_TO_GLOBALS(x);\n}\n";
    static const char *const k_wc_lines[] = {
        "int PROF_M(int a);\n",
        "#elif 1\n#else\n#endif\n",
        "#\tif defined(__WATCOMC__) || (__STDC_VERSION__ >= 199901L)\n",
        "#define PROF_M(x) ({ (x) + 1; })\n",
        "#else\n",
        "#define PROF_M(x) ({ (x) + 2; })\n",
        "#endif\n",
        "#if __STDC__ && ( 1UL ) && (0 && 1 || 1) && !_LEAD_U && !seven77\n",
        "#define PASTE_VA(a, ...) ({ int _v = a ## _s; log_v(_v , ## ",
        "__VA_ARGS__); _v; })\n",
        "#define ONLY_PVA(a, ...) log_v(a ## _s, ## __VA_ARGS__)\n",
        "#define PASTE_NV(a, b) ({ int a##b = 1; a##b; })\n",
        "#define PASTE_V1(a, ...) ({ int _v = a ## __VA_ARGS__1; _v; })\n",
        "#define RAW_VA(...) ##__VA_ARGS__ ({ 0; })\n",
        "#define NO_CMA_VA(a, ...) ({ fn(a ##__VA_ARGS__); })\n",
        "#define NOT_VA1(a, ...) a ## __VA_ARGS__X\n",
        "#define NOT_VA2(a, ...) a ## __VA_ARGS___\n",
        "#define NOT_VA3(a, ...) a ## __VA_ARGS__1\n",
        "#endif\n",
        "#if !defined ( UNK_W ) && !defined()\n#endif\n",
        "#if (1\n#endif\n#if defined(X\n#endif\n",
        "#if FN_PP((1)) || FN_PP(1\n#endif\n#if @\n#endif\n",
        "#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n",
        "#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n",
        "#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n",
        "#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n",
        "#endif\n",
        "#define CP(T) (T)\n",
        "#define OBJ_EXT ({ 7; })\n",
        "#define WRAP_OBJ (OBJ_EXT + 1)\n",
        "#define MID_Q(x) 'c' + \"e\\\"f\"[0] + PROF_M + PROF_M (x)\n",
        "#define UNTERM_Q \"unclosed\n",
        "#define STR_LIT_M(x) ({ const char *s = \"a\\\"x\" #x; char c = ",
        "'\\''; (void)c; s[0]; })\n",
        "#define NEST_STR(a, b) STR_LIT_M(a)\n",
        "#define CALL_N() NEST_STR( \"p\\\"q\" ,\t((1, 'z'))\t)\n",
        "#define SUB_VA(a, ...) PASTE_VA(a, __VA_ARGS__)\n",
        "#define CALL_SV() SUB_VA(1, 2, 3)\n",
        "#define VA0(...) ({ 0; __VA_ARGS__; })\n",
        "#define CALL_VA0() "
        "VA0(1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18)\n",
        "#define BIG_EXP(x) ({ x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x; })\n",
        "#define CYC_A(x) ({ CYC_B(x); })\n",
        "#define CYC_B(x) ({ CYC_A(x); })\n",
        "#define UNCLOSED_CALL() __extension__ NEST_STR(1, 2\n",
        "#define ZERO_P() ({ 0; })\n",
        "#define CALL_ZP_BAD() ZERO_P(1)\n",
        "typedef int td_t;\n",
        "__attribute__((const)) int PROF_M(int a) __asm__;\n",
        "ZERO_P() int PROF_M(int a), g_after_pm;\n",
        "int PROF_M(int a) __attribute__((aligned(8)));\n",
        "struct S PROF_M(int a);\n",
        "__int128 PROF_M(int a);\n",
        "int edge_calls(void) {\n",
        "  { PROF_M(1); }\n",
        "  { { } PROF_M(1); }\n",
        "#pragma pack()\n",
        "  PROF_M(1);\n",
        "  @ PROF_M(1);\n",
        "  (void)CP(const unsigned long *){ 0 };\n",
        "  (void)CP(union U){ 0 };\n",
        "  (void)CP(__int128){ 0 };\n",
        "  (void)CP(int[2]){ 0 };\n",
        "  (void)CP(int]){ 0 };\n",
        "  (void)CP(int[a]){ 0 };\n",
        "  (void)CP(int[*]){ 0 };\n",
        "  (void)CP(struct B bad_param){ 0 };\n",
        "  (void)CP(td_t bad_p2){ 0 };\n",
        "  (void)CP(int[2){ 0 };\n",
        "  (void)CP(123){ 0 };\n",
        "lbl: PROF_M(2);\n",
        "  ((1)) PROF_M(2);\n",
        "  \"str\" PROF_M(2);\n",
        "  static \"str\" PROF_M(2);\n",
        "  if PROF_M(2); else PROF_M(2);\n",
        "  do PROF_M(2); while (0);\n",
        "  (void)PASTE_VA(1);\n",
        "  (void)PASTE_VA(1, 2, 3);\n",
        "  (void)ONLY_PVA(1);\n",
        "  (void)PASTE_NV(u, v);\n",
        "  (void)PASTE_V1(u);\n",
        "  (void)RAW_VA();\n",
        "  (void)NO_CMA_VA(1);\n",
        "  (void)CALL_N();\n",
        "  "
        "(void)BIG_EXP(\"12345678901234567890123456789012345678901234567890\"",
        "\"12345678901234567890123456789012345678901234567890\");\n",
        "  if (0) goto PROF_M(2);\n",
        "  return PROF_M(3);\n",
        "}\n",
        "int PROF_M(int a) __attribute__("};
    char k_wat_c99[3584];
    size_t wpos = 0;
    for (li = 0; li < sizeof(k_wc_lines) / sizeof(k_wc_lines[0]); li++) {
      size_t l = strlen(k_wc_lines[li]);
      memcpy(k_wat_c99 + wpos, k_wc_lines[li], l);
      wpos += l;
    }
    k_wat_c99[wpos] = '\0';
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_pipe_src), &tree));
    tree->source_dir = "test_mac_sc_src";
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_transform_pipeline(
            tree, CDD_PASS_MACROS | CDD_PASS_GNU | CDD_PASS_C_LOWERING, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#endif\n") != NULL);
    ASSERT(strstr(out, "_ReadWriteBarrier()") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    cfg.with_auto_win_msvc = 0;
    cfg.msvc_ver = 0;
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "\"top_str\" M();\n"
                                "#if _MSC_VER >= 1900\n#define M2() ({1;})\n"
                                "#endif\n"
                                ") M();\n"
                                "int M() __asm__"),
                            &tree));
    tree->parent_preproc_ctx = "#define M() ({1;})\n";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                               "#define M() ({1;})\n"
                                               "#define UT_BACK \"abc\\\n"),
                                           &tree));
    tree->base_tokens->tokens[1].length--;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    tree = NULL;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("#define M() ({1;})\nM"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    cfg.target_profile = CDD_TARGET_PROFILE_DEFAULT;
    cfg.with_auto_win_msvc = 1;
    cfg.include_dirs = NULL;
    cfg.num_include_dirs = 0;
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("#include \"active_hdr.h\"\n"
                                          "#if defined(_MSC_VER)\n#endif\n"),
                  &tree));
    tree->source_dir = "test_mac_sc_src";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    cfg.include_dirs = idirs;
    cfg.num_include_dirs = 2;
    cfg.with_auto_win_msvc = 0;

    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_wat_c99), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
    cfg.target_c99 = 0;
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_wat_c99), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c99 = 1;
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_wat_c99), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    cfg.with_auto_win_msvc = 1;

    /* Cover DEFAULT profile with AWM, tab around ##__VA_ARGS__, #if
       comparison true/false arms, #ifdef/#undef digit identifiers, inactive
       #else, star inside doc comment, asm(...) barrier, empty nested macro arg,
       and >33 nested macro arguments */
    {
      static const char *const k_pp_parts[] = {
          "/** * */\n#pragma p\n#if _MSC_VER\n#endif\n"
          "#define F_1 1\n#ifdef F_1\n#endif\n#undef F_1\n"
          "#if (1\t!=\t1) || (1 != 2 && 1 <= 2 && !(3 <= 2) && 1 < 2 && "
          "!(2 < 1) && 2 > 1 && !(1 > 2))\n#endif\n"
          "#if 0\n#else\n#endif\n"
          "#if 0\n#if 0\n#else\n#endif\n#endif\n",
          "#define TAB_VA(a, ...) log_v(a,\t##\t__VA_ARGS__)\n"
          "#define SUB_E(a, b) ({ (a) + (b); })\n"
          "#define CALL_E() SUB_E(, 1)\n"
          "#define CALL_19() SUB_E(1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,"
          "17,18,19)\n"};
      static const char k_mac_calls[] =
          "#define ASM_BAR() asm(\"\" ::: \"memory\")\n"
          "void f_rem(void) {\n"
          "  TAB_VA(1);\n  ASM_BAR();\n  (void)CALL_E();\n  (void)CALL_19();\n"
          "}\n";
      char pp_buf[768];
      cdd_transform_config_t dcfg;
      CDD_SNPRINTF(pp_buf, sizeof(pp_buf), "%s%s", k_pp_parts[0],
                   k_pp_parts[1]);
      memset(&dcfg, 0, sizeof(dcfg));
      dcfg.target_profile = CDD_TARGET_PROFILE_DEFAULT;
      dcfg.with_auto_win_msvc = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_mac_calls), &tree));
      tree->parent_preproc_ctx = pp_buf;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &dcfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      dcfg.with_auto_win_msvc = 0;
      dcfg.target_c89 = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_mac_calls), &tree));
      tree->parent_preproc_ctx = pp_buf;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &dcfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

#ifdef CDD_BUILD_TESTS
    {
      int sf;
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
      cfg.target_c99 = 0;
      for (sf = 1; sf <= 650; sf++) {
        cdd_c_error_t mrc;
        tree = NULL;
        g_cdd_last_alloc_err =
            cdd_cst_parse(az_span_create_from_str(tu_buf), &tree);
        if (tree) {
          tree->source_dir = "test_mac_sc_src";
          tree->parent_preproc_ctx = "#include \"active_hdr.h\"\n";
          tree->parent_preproc_dir = "test_mac_sc_src";
          CDD_STEP_FAIL_BEGIN(sf);
          mrc = cdd_transform_macros(tree, &cfg);
          CDD_STEP_FAIL_BEGIN(0);
          g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
          if (mrc == CDD_C_SUCCESS)
            break;
        }
      }
      for (sf = 1; sf <= 300; sf++) {
        cdd_c_error_t mrc;
        tree = NULL;
        g_cdd_last_alloc_err =
            cdd_cst_parse(az_span_create_from_str(tu_buf), &tree);
        if (tree) {
          tree->source_dir = "test_mac_sc_src";
          g_cdd_alloc_fail = sf;
          mrc = cdd_transform_macros(tree, &cfg);
          g_cdd_alloc_fail = 0;
          g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
          if (mrc == CDD_C_SUCCESS)
            break;
        }
      }
    }
#endif
  }

  remove("test_mac_sc_hire/sdscompat.h");
  remove("test_mac_sc_hire/active_hdr.h");
  remove("test_mac_sc_src/unterm_comment.h");
  remove("test_mac_sc_src/active_hdr.h");
#ifdef _WIN32
  _rmdir("test_mac_sc_hire");
  _rmdir("test_mac_sc_src");
#else
  rmdir("test_mac_sc_hire");
  rmdir("test_mac_sc_src");
#endif
  PASS();
}

/**
 * @brief Covers Wave 02 macro argument preprocessor tokens, comma-in-`#ifdef`
 * bailout, trailing prototype attribute identifiers, and nested body cap.
 *
 * @return Greatest test result.
 */
TEST test_cdd_transform_macros_wave02_pp_args_and_attrs(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  static const char k_pp_mac[] =
      "#define STMT_ADD(a, b) ({ int _x = (a); _x + (b); })\n"
      "int STMT_ADD(int a, int b) FAST_FUNC;\n"
      "int f_pp_args(int x) {\n"
      "  int r1 = STMT_ADD(\n"
      "#ifdef FOO_A\n"
      "    x, 1\n"
      "#else\n"
      "    x, 2\n"
      "#endif\n"
      "  );\n"
      "  int r2 = STMT_ADD(x\n"
      "#pragma once\n"
      "  , 3\n"
      "#pragma once\n"
      "  );\n"
      "  int r3 = STMT_ADD(\n"
      "#pragma once\n"
      "    x,\n"
      "#pragma once\n"
      "    4);\n"
      "  while (0) {}\n"
      "  return r1 + r2 + r3;\n"
      "}\n";

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_pp_mac), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(out != NULL);
  ASSERT(strstr(out, "int STMT_ADD(int a, int b) FAST_FUNC;") != NULL);
  free(out);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Nested statement-expression macro body exceeding 2048-byte row buffer */
  {
    char big_m[2600];
    size_t p = 0;
    int bi;
    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p,
                              "#define SUB_BIG(x) ({ int _s = (x)");
    for (bi = 0; bi < 85; bi++) {
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, " + 123456789");
    }
    p += (size_t)CDD_SNPRINTF(
        big_m + p, sizeof(big_m) - p,
        "; _s; })\n"
        "#define TOP_BIG(y) ({ int _t = SUB_BIG(y) + SUB_BIG(y) + SUB_BIG(y); "
        "_t; })\n"
        "int use_big(int v) { return TOP_BIG(v); }\n");
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_m), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

#ifdef CDD_BUILD_TESTS
  {
    int sf;
    for (sf = 1; sf <= 120; sf++) {
      cdd_c_error_t mrc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_pp_mac), &tree));
      CDD_STEP_FAIL_BEGIN(sf);
      mrc = cdd_transform_macros(tree, &cfg);
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (mrc == CDD_C_SUCCESS)
        break;
    }
  }
#endif
  {
    static const char k_mac_e1[] =
        "#define FN_TOP_D(x) ({ (x); })\n"
        "int FN_TOP_D(int a);\n"
        "call_zero();\n"
        "#define CALL_EXPR(a) (fp)(a)\n"
        "#define CAST_PAR(x) ((struct S))(x){0}\n"
        "#define STR_ESC(s) #s\n"
        "#define STR_OVF(s) ({ const char *_q = #s #s #s #s #s; _q[0]; })\n"
        "#define PP_JOIN(a, b) ({ (a) + (b); })\n"
        "#define M_UND_RNG(v) ({ int _ur = (v); _ur; })\n"
        "int g_before_undef = M_UND_RNG(5);\n"
        "#undef M_UND_RNG\n";
    static const char k_mac_e2[] =
        "int M_UND_RNG(int x) { return x; }\n"
        "#define M_UND_RNG(v) ({ int _ur2 = (v) + 1; _ur2; })\n"
        "int g_after_redef = M_UND_RNG(6);\n"
        "#undef M_UND_RNG\n"
        "int f_mextra(int (*fp)(int), struct S *p) {\n"
        "  const char *e = STR_ESC(\"a\\\\b\");\n"
        "  do PP_JOIN(1, 2) while (0);\n"
        "  (void)PP_JOIN(\n#ifndef F_IFN\n#ifdef F_IFD\n#undef F_U\n"
        "(A)+(a)+(_)+(1)+(-1)+@\n"
        "#endif\n#endif\n, 2);\n"
        "#ifdef OUT_P\n  (void)PP_JOIN(1\n#endif\n, 2);\n"
        "  if (1) return CALL_EXPR(1) + (e != 0) + PP_JOIN(p->x,\n"
        "#pragma message(\"hi\")\n"
        "  2);\n"
        "  return 0;\n"
        "}\n";
    char *many_syms = (char *)malloc(196608);
    size_t mp = 0;
    int si;
    char big_id[460];
    ASSERT(many_syms != NULL);
    memset(big_id, 'a', 450);
    big_id[450] = '\0';
    mp += (size_t)CDD_SNPRINTF(many_syms + mp, 196608 - mp, "%s", k_mac_e1);
    for (si = 0; si < 8200; si++) {
      mp += (size_t)CDD_SNPRINTF(many_syms + mp, 196608 - mp,
                                 "#define SYM_%d %d\n", si, si);
    }
    CDD_SNPRINTF(many_syms + mp, 196608 - mp, "%sint g_sov = STR_OVF(%s);\n",
                 k_mac_e2, big_id);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(many_syms), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    free(many_syms);
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int FN_CTX_D(int a);\n"),
                            &tree));
    tree->parent_preproc_ctx = "#define FN_CTX_D(x) ({ (x); })\n";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* 9-hop `#include` chain (`depth > 8`) and `g_cdd_step_fail` on
       `macro_visited_lookup_or_add` */
    {
      int hi;
      const char *hop_dirs[1];
      cdd_transform_config_t hcfg;
      ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_mac_hops"));
      for (hi = 0; hi < 10; hi++) {
        char hp[64];
        char htxt[128];
        CDD_SNPRINTF(hp, sizeof(hp), "test_mac_hops/hop_%d.h", hi);
        if (hi < 9) {
          CDD_SNPRINTF(htxt, sizeof(htxt), "#include \"hop_%d.h\"\n", hi + 1);
        } else {
          CDD_SNPRINTF(htxt, sizeof(htxt), "#define DEEP_HOP() ({ 1; })\n");
        }
        ASSERT_EQ(CDD_C_SUCCESS, write_to_file(hp, htxt));
      }
      hop_dirs[0] = "test_mac_hops";
      memset(&hcfg, 0, sizeof(hcfg));
      hcfg.include_dirs = hop_dirs;
      hcfg.num_include_dirs = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str("#include \"hop_0.h\"\nint x;\n"),
                    &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &hcfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
#ifdef CDD_BUILD_TESTS
      for (hi = 1; hi <= 60; hi++) {
        cdd_c_error_t hrc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str("#include \"hop_0.h\"\nint x;\n"),
                      &tree));
        CDD_STEP_FAIL_BEGIN(hi);
        hrc = cdd_transform_macros(tree, &hcfg);
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (hrc == CDD_C_SUCCESS)
          break;
      }
#endif
      for (hi = 0; hi < 10; hi++) {
        char hp[64];
        CDD_SNPRINTF(hp, sizeof(hp), "test_mac_hops/hop_%d.h", hi);
        remove(hp);
      }
#ifdef _WIN32
      _rmdir("test_mac_hops");
#else
      rmdir("test_mac_hops");
#endif
    }
  }
  PASS();
}

/**
 * @brief Verifies target-architecture preprocessor provenance tracking (`5.8`)
 * preventing inline expansion of outer `is_arch_conditional` macros (`INIT_G`,
 * `SET_OFFSET_PTR_TO_GLOBALS`) while lowering header `barrier` definitions.
 *
 * @return Greatest test result.
 */
TEST test_cdd_transform_macros_ws3_arch_conditional_hygiene(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  const char *inc_dirs[1];
  char *out = NULL;
  FILE *fp = NULL;
  static const char k_bb_h1[] =
      "#define barrier() __asm__ __volatile__(\"\":::\"memory\")\n"
      "#define mem_barrier __asm__ __volatile__(\"\":::\"memory\")\n"
      "#define MEM_BARRIER __asm__ __volatile__(\"\":::\"memory\")\n"
      "#define not_a_bar __asm__ __volatile__(\"\":::\"memory\")\n";
  static const char k_bb_h1b[] =
      "#define ASSIGN_CONST_PTR(p, v) do { *(void **)(p) = (v); barrier(); } "
      "while (0)\n"
      "#define EARLY_WRAP_FN() do { SET_OFFSET_PTR_TO_GLOBALS(0); } while (0)\n"
      "#define EARLY_WRAP_OBJ() do { ARCH_OBJ_BAR; } while (0)\n"
      "#define EARLY_NO_PAR(x) (sizeof(SET_OFFSET_PTR_TO_GLOBALS) + "
      "sizeof(ASSIGN_CONST_PTR) + (x))\n"
      "#ifdef __riscv\n"
      "#ifdef INNER_PLAIN_COND\n"
      "#endif\n"
      "#define RISCV_FLAG 1\n"
      "#endif\n";
  static const char k_bb_h2[] =
      "#if defined(i386) || defined(__x86_64__)\n"
      "#define ARCH_GLOBAL_PTR_OFF 128\n"
      "#define SET_OFFSET_PTR_TO_GLOBALS(x) do { *(void **)&ptr_to_globals = "
      "(void *)((char *)(x) + 128); barrier(); } while (0)\n"
      "#elif defined(__aarch64__)\n"
      "#define ARCH_GLOBAL_PTR_OFF 64\n"
      "#define SET_OFFSET_PTR_TO_GLOBALS(x) ASSIGN_CONST_PTR(&ptr_to_globals, "
      "x)\n"
      "#else\n"
      "#define ARCH_GLOBAL_PTR_OFF 0\n"
      "#define SET_OFFSET_PTR_TO_GLOBALS(x) ASSIGN_CONST_PTR(&ptr_to_globals, "
      "x)\n"
      "#endif\n";
  static const char k_bb_h3[] =
      "#ifdef RISCV_FLAG\n"
      "#define RISCV_WRAP(x) do { ASSIGN_CONST_PTR(&ptr_to_globals, x); } "
      "while (0)\n"
      "#else\n"
      "#define RISCV_WRAP(x) do { ASSIGN_CONST_PTR(&ptr_to_globals, x); } "
      "while (0)\n"
      "#endif\n"
      "#define USE_ARCH_OFF(p) do { *(char **)(p) += ARCH_GLOBAL_PTR_OFF; "
      "barrier(); } while (0)\n";
  static const char k_bb_h4[] =
      "#if defined(_M_X64) || defined(__x86_64__)\n"
      "#define ARCH_CAST_P(T) (T)\n"
      "#define ARCH_OBJ_BAR barrier()\n"
      "#endif\n"
      "#define WRAP_ARCH_OBJ() do { ARCH_OBJ_BAR; } while (0)\n"
      "#define REF_ARCH_NO_PAREN(v) (sizeof(SET_OFFSET_PTR_TO_GLOBALS) + "
      "({ int _q = (v); _q; }))\n"
      "#define INIT_G() do { SET_OFFSET_PTR_TO_GLOBALS(xzalloc(32)); } while "
      "(0)\n";
  static const char k_awk_c[] =
      "#include \"libbb_ws3.h\"\n"
      "#if 0\n"
      "#elif defined(_M_X64)\n"
      "#define TU_ARCH_WRAP(p) ASSIGN_CONST_PTR(p, 0)\n"
      "#endif\n"
      "void awk_main(void *ptr_to_globals) {\n"
      "  int r_np;\n"
      "  INIT_G();\n"
      "  USE_ARCH_OFF(&ptr_to_globals);\n"
      "  RISCV_WRAP(0);\n"
      "  TU_ARCH_WRAP(&ptr_to_globals);\n"
      "  WRAP_ARCH_OBJ();\n"
      "  EARLY_WRAP_FN();\n"
      "  EARLY_WRAP_OBJ();\n"
      "  r_np = (int)REF_ARCH_NO_PAREN(1) + (int)EARLY_NO_PAR(2);\n"
      "  if (r_np) ptr_to_globals = 0;\n"
      "}\n";
  char full_hdr[2560];

#ifdef _WIN32
  _mkdir("test_ws3_bb");
#else
  mkdir("test_ws3_bb", 0755);
#endif
  CDD_SNPRINTF(full_hdr, sizeof(full_hdr), "%s%s%s%s%s", k_bb_h1, k_bb_h1b,
               k_bb_h2, k_bb_h3, k_bb_h4);
#if defined(_MSC_VER)
  if (fopen_s(&fp, "test_ws3_bb/libbb_ws3.h", "wb") != 0)
    fp = NULL;
#else
  fp = fopen("test_ws3_bb/libbb_ws3.h", "wb");
#endif
  ASSERT(fp != NULL);
  fwrite(full_hdr, 1, strlen(full_hdr), fp);
  fclose(fp);

  inc_dirs[0] = "test_ws3_bb";
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = 1;
  cfg.include_dirs = inc_dirs;
  cfg.num_include_dirs = 1;

  /* 1. Transforming the header itself lowers `barrier()`, `barrier`,
        `mem_barrier`, and `MEM_BARRIER` to `_ReadWriteBarrier()` */
  {
    cdd_cst_tree_t *bt = NULL;
    char *bo = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#define barrier __asm__ __volatile__(\"\""
                                ":::\"memory\")\n"),
                            &bt));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(bt, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(bt, &bo));
    ASSERT(strstr(bo, "#define barrier _ReadWriteBarrier()") != NULL);
    free(bo);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(bt));
  }
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(full_hdr), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "#define barrier() _ReadWriteBarrier()") != NULL);
  ASSERT(strstr(out, "#define mem_barrier _ReadWriteBarrier()") != NULL);
  ASSERT(strstr(out, "#define MEM_BARRIER _ReadWriteBarrier()") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 2. Transforming `awk.c` keeps `INIT_G()`, `USE_ARCH_OFF(...)`,
        `RISCV_WRAP(...)`, and `TU_ARCH_WRAP(...)` unexpanded at call sites */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_awk_c), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "INIT_G();") != NULL);
  ASSERT(strstr(out, "USE_ARCH_OFF(&ptr_to_globals);") != NULL);
  ASSERT(strstr(out, "RISCV_WRAP(0);") != NULL);
  ASSERT(strstr(out, "TU_ARCH_WRAP(&ptr_to_globals);") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 3. Arch-conditional `((void *)...)` (`libarchive` `Ppmd7_GetPtr`) stays
        unexpanded while non-arch-conditional `((void *)...)` expands */
  {
    static const char k_ppmd_c[] =
        "#ifdef _M_IX86\n"
        "#define PPMD_32BIT 1\n"
        "#endif\n"
        "#ifdef PPMD_32BIT\n"
        "#define Ppmd7_GetPtr(p, ptr) (ptr)\n"
        "#else\n"
        "#define Ppmd7_GetPtr(p, offs) ((void *)((p) + (offs)))\n"
        "#endif\n"
        "#define PLAIN_VPTR(p, offs) ((void *)((p) + (offs)))\n"
        "void *use_ppmd(char *b, int o) {\n"
        "  void *a = Ppmd7_GetPtr(b, o);\n"
        "  return a ? a : PLAIN_VPTR(b, o);\n"
        "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_ppmd_c), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_macros(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "void *a = Ppmd7_GetPtr(b, o);") != NULL);
    ASSERT(strstr(out, ": PLAIN_VPTR(b, o)") == NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

#ifdef CDD_BUILD_TESTS
  {
    int sf;
    for (sf = 1; sf <= 220; sf++) {
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_awk_c), &tree));
      CDD_STEP_FAIL_BEGIN(sf);
      mrc = cdd_transform_macros(tree, &cfg);
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS)
        break;
    }
    for (sf = 1; sf <= 60; sf++) {
      cdd_c_error_t mrc;
      static const char k_mini_a[] = "#define E_A() ARCH_F ()\n"
                                     "#ifdef _M_X64\n"
                                     "#define ARCH_F() ({ 1; })\n"
                                     "#endif\n"
                                     "int x = E_A();\n";
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_mini_a), &tree));
      CDD_STEP_FAIL_BEGIN(sf);
      mrc = cdd_transform_macros(tree, &cfg);
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS)
        break;
    }
  }
#endif

  remove("test_ws3_bb/libbb_ws3.h");
#ifdef _WIN32
  _rmdir("test_ws3_bb");
#else
  rmdir("test_ws3_bb");
#endif
  PASS();
}

/**
 * @brief Test suite for Macro AST transformation.
 */
SUITE(transformer_macros_suite) {
  RUN_TEST(test_cdd_transform_macros);
  RUN_TEST(test_cdd_transform_macros_operators);
  RUN_TEST(test_cdd_transform_macros_alloc_fails);
  RUN_TEST(test_cdd_transform_macros_porting_extensions);
  RUN_TEST(test_cdd_transform_macros_branch_and_decl_protection);
  RUN_TEST(test_cdd_transform_macros_wave02_pp_args_and_attrs);
  RUN_TEST(test_cdd_transform_macros_ws3_arch_conditional_hygiene);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_MACROS_H */
