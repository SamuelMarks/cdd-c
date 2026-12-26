/**
 * @file test_gnu_standardizer_internals_cov_types.h
 * @brief Types, percolation sweeps, and C2 reproducer OOM coverage tests for
 * GNU standardizer internals.
 */

#ifndef TEST_GNU_STANDARDIZER_INTERNALS_COV_TYPES_H
#define TEST_GNU_STANDARDIZER_INTERNALS_COV_TYPES_H

/* clang-format off */
#include "test_gnu_standardizer_internals_cov_builtins.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Recursively shrinks `capacity = num_children` on every CST node in
 * `node` so subsequent `cdd_cst_splice_children` calls must `realloc`.
 *
 * @param[in,out] node Subtree root.
 * @return CDD_C_SUCCESS.
 */
static cdd_c_error_t test_shrink_all_caps(cdd_cst_node_t *node) {
  size_t i;
  cdd_c_error_t rc = CDD_C_SUCCESS;
  if (!node)
    return CDD_C_SUCCESS;
  node->capacity = node->num_children;
  for (i = 0; i < node->num_children; i++) {
    if (node->children[i].kind == CDD_CST_CHILD_NODE) {
      rc = (cdd_c_error_t)((int)rc | (int)test_shrink_all_caps(
                                         node->children[i].val.node));
    }
  }
  return rc;
}

/**
 * @brief Unit test test_gnu_standardizer_types_complete.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_types_complete(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  struct gnu_standardizer_ctx_t gctx;
  int fi;

  /* 1. Final Elvis splice realloc OOM (expr.c L539) shrinking ALL nodes */
  for (fi = 1; fi <= 25; fi++) {
    cdd_c_error_t rc_e;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "int foo(void); void f(void){ int x = foo() ?: 1; }"),
                      &tree));
    ASSERT_EQ(CDD_C_SUCCESS, test_shrink_all_caps(tree->root));
    g_cdd_alloc_fail = fi;
    rc_e = gnu_standardize_expr(tree);
    g_cdd_alloc_fail = 0;
    ASSERT(rc_e == CDD_C_SUCCESS || rc_e == CDD_C_ERROR_MEMORY);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. Attribute normalization, decl_start preproc boundary, SAL printf,
        CRT XCU constructor/destructor, typeof C23/empty, __auto_type, #warning
   */
  {
    const char *tp1 =
        "{ int b0; } __attribute__((packed)) struct SPk { int a; };\n"
        "#include <stdio.h>\n"
        "__attribute__((packed)) __attribute__((aligned(4))) struct SPk2 { int "
        "a; };\n"
        "__attribute__((_abcd, __ab_, __ab_c, __abcd_e, "
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
        ")) int g_at1;\n"
        "__attribute__((format(printf, 2, 3))) __attribute__((noinline)) "
        "__declspec(dllexport) __declsp10(0) "
        "void f_sal1(void (*cb)(int), const char *fmt, ...) {}\n"
        "__attribute__((format(printf, 1, 2))) __attribute13(0);\n";
    const char *tp2 =
        "__attribute__((format(printf, 1, 2))) struct SAfter { int a; };\n"
        "__attribute__((format(printf, 9, 10))) void f_sal2(const char *fmt);\n"
        "__attribute__((format(scanf, 1, 2))) void f_sal3(const char *fmt);\n"
        "__attribute__((format(printf, bad_idx, 2))) void f_sal4(const char "
        "*f);\n"
        "__attribute__((format(printf))) void f_sal5(const char *f);\n"
        "__attribute__((constructor)) __attribute__((noinline)) "
        "__declspec(dllexport) __attribute13(0) __declsp10(0) "
        "void f_ctor1(void) { { int x = 1; } }\n";
    const char *tp3 =
        "__attribute__((constructor)) void f_ctor_proto(void);\n"
        "__attribute__((constructor)) int g_not_fn;\n"
        "__inline id_8char __attribute__((always_inline)) void f_ai(void) {}\n"
        "__attribute__((visibility)) int g_vis0;\n"
        "__attribute__((visibility(\"prote99\"))) int g_vis2;\n"
        "__attribute__((section)) int g_sec0;\n"
        "__attribute__((section(123))) int g_sec2;\n"
        "__attribute__((mode)) int g_md0;\n";
    const char *tp4 = "typedef int my_auto_td_t;\n"
                      "void f_auto(int *arr) {\n"
                      "  typeof() x_emp;\n"
                      "  __auto_type a1 = arr[0], a2 = (1 + 2);\n"
                      "  __auto_type a3 = { 1 };\n"
                      "  __auto_type a4 = my_auto_td_t;\n"
                      "}\n"
                      "#\twarning\t\"tabbed msg\" \t\r\n"
                      "#warning\n"
                      "#warningx\n"
                      "#warning unquoted\n";
    char tp_buf[3584];
    CDD_SNPRINTF(tp_buf, sizeof(tp_buf), "%s%s%s%s", tp1, tp2, tp3, tp4);

    /* Run on MSVC Modern */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.msvc_ver = 1900;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(tp_buf), &tree));
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Mutate ';' after constructor attribute to '}' (saw_body == 0 on '}') */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "__attribute__((constructor)) + void f_cs(void) {}"),
                      &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_PLUS) {
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RBRACE;
          break;
        }
      }
    }
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Run with config == NULL (default non-MSVC, non-C89) */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "#define M_NOCFG(a...) a\n"
                          "__attribute__((deprecated)) int g_dep;\n"
                          "__attribute__((aligned + 1)) int g_al_plus;\n"
                          "__attribute__((foo + bar +)) int g_al_8a;\n"
                          "__attribute__((aligned() +)) int g_al_8b;\n"
                          "__attribute__((packed, aligned)) int g_al2;\n"
                          "__attribute__((, packed)) struct SCom { int a; };\n"
                          "#warning \"no_cfg\"\n"
                          "typeof(int) g_ty_nocfg;\n"
                          "int g_bin_nocfg = 0b101;\n"
                          "int w1; int w2; int w3; int w4; int w5;\n"),
                      &tree));
    /* Mutate w1..w5 in base_tokens to 8+ byte CDD_TOKEN_OTHER #warning edges */
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        cdd_token_t *bt = &tree->base_tokens->tokens[ti];
        if (bt->length == 2 && bt->start[0] == 'w') {
          bt->kind = CDD_TOKEN_OTHER;
          if (bt->start[1] == '1') {
            bt->start = (const uint8_t *)"????????";
            bt->length = 8;
          } else if (bt->start[1] == '2') {
            bt->start = (const uint8_t *)"#       ";
            bt->length = 8;
          } else if (bt->start[1] == '3') {
            bt->start = (const uint8_t *)"#warn123";
            bt->length = 8;
          } else if (bt->start[1] == '4') {
            bt->start = (const uint8_t *)"#warning \"unclosed";
            bt->length = 18;
          } else if (bt->start[1] == '5') {
            bt->start = (const uint8_t *)"#warning \"a\"\n";
            bt->length = 13;
          }
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types(tree));
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Wiped 0-length param token before fmt in gnu_inject_printf_sal */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(
            az_span_create_from_str(
                "__attribute__((format(printf, 1, 2))) "
                "void f_w(__attribute__((unused)) const char *fmt, ...);"),
            &tree));
    /* Pre-wipe the inner `__attribute__` token at param_lp + 1 to length 0 */
    {
      size_t ti;
      int seen_attr = 0;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].length == 13 &&
            memcmp(tree->base_tokens->tokens[ti].start, "__attribute__", 13) ==
                0) {
          seen_attr++;
          if (seen_attr == 2) {
            tree->base_tokens->tokens[ti].length = 0;
            break;
          }
        }
      }
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 3. Modern MSVC C23 typeof/typeof_unqual combinations (msvc_ver >= 1939) */
  {
    int c89_f;
    int c99_f;
    for (c89_f = 0; c89_f <= 1; c89_f++) {
      for (c99_f = 0; c99_f <= 1; c99_f++) {
        memset(&cfg, 0, sizeof(cfg));
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
        cfg.msvc_ver = 1940;
        cfg.target_c89 = c89_f;
        cfg.target_c99 = c99_f;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(
                                    "typeof(1) a; __typeof_unqual__(1) b;"),
                                &tree));
        memset(&gctx, 0, sizeof(gctx));
        gctx.config = &cfg;
        ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

  /* 4. EOF / incomplete attribute & SAL & CRT XCU & >128-bit binary & OOM */
  {
    static const char *const eof_cases[] = {
        "__attribute__((packed))",
        "__attribute__((format(printf, 1, 2))) void f_eof",
        "__attribute__((format(printf, 9, 10))) void f_eof(const char *fmt",
        "__attribute__((constructor)) void f_ceof",
        "__attribute__((constructor)) void f_ceof(void)",
        "__attribute__((constructor))"};
    size_t qi;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.msvc_ver = 1310;
    for (qi = 0; qi < sizeof(eof_cases) / sizeof(eof_cases[0]); qi++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(eof_cases[qi]), &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* >128-bit binary literal and 80-bit binary literal under msvc_ver = 1310
     */
    {
      char bin140[180];
      char bin80[120];
      memcpy(bin140, "int x = 0b", 10);
      memset(bin140 + 10, '1', 135);
      memcpy(bin140 + 145, ";", 2);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(bin140), &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      memcpy(bin80, "int x = 0b", 10);
      memset(bin80 + 10, '1', 80);
      memcpy(bin80 + 90, ";", 2);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(bin80), &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      /* g_gnu_find_fail = 1 on >64-bit binary literal (L1147) */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(bin80), &tree));
      g_gnu_find_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, gnu_standardize_types(tree));
      g_gnu_find_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Binary literal replace_token_with_text fail via g_gnu_replace_fail */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int x = 0b1010;"), &tree));
    g_gnu_replace_fail = 1;
    ASSERT_NEQ(CDD_C_SUCCESS, gnu_standardize_types(tree));
    g_gnu_replace_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    {
      char auto_oom[512];
      char sub70[240];
      int p;
      sub70[0] = 'a';
      for (p = 0; p < 25; p++)
        memcpy(sub70 + 1 + p * 3, "[0]", 3);
      sub70[1 + 25 * 3] = '\0';
      CDD_SNPRINTF(auto_oom, sizeof(auto_oom),
                   "void f(int *a){ __auto_type v = %s; }", sub70);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(auto_oom), &tree));
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types(tree));
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 5. Strict ISO C89 variadic macro call-site expansion edges */
  {
    const char *vm1 =
        "#define\tM_TAB(\tfmt_1,\targs_1...\t)\tprintf(fmt_1 ,\t##\targs_1 "
        ")\r\n"
        "#define M_RAW(a_p, ...) printf(a_p ,\t##\tother_1)\n"
        "#define M_VA1(a, ...) fn(a_1, a ,\t##\t__VA_ARGS__, __VA_ARGS__1, "
        "__VA_ARGS___)\n"
        "#define M_ZERO(...) fn(__VA_ARGS__, __VA_ARGS__1, __VA_ARGS___)\n"
        "#define M_SHASH(a, ...) fn(a , # a , __VA_ARGS__)\n"
        "#define M_OBJ 1\n";
    const char *vm2 = "void f_vm(void) {\n"
                      "  M_TAB(\"hi\");\n"
                      "  M_TAB(\"%d\", (1, 2), 3);\n"
                      "  M_TAB(, 1);\n"
                      "  M_TAB(\"x\", );\n"
                      "  M_RAW(\"hi\");\n"
                      "  M_VA1(\"hi\");\n"
                      "  M_VA1(\"hi\", 1);\n"
                      "  M_ZERO();\n"
                      "  M_ZERO(42);\n"
                      "  M_SHASH(1, 2);\n"
                      "  int z = M_OBJ;\n"
                      "  M_TAB;\n"
                      "}\n";
    char vm_buf[1536];
    CDD_SNPRINTF(vm_buf, sizeof(vm_buf), "%s%s", vm1, vm2);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(vm_buf), &tree));
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Separate malformed PREPROC_DEFINE tokens test (also hits L1689 error) */
    {
      static const char *const bad_defs[] = {
          "#define",       "#define ",        "#define M",
          "#define M(",    "#define M(a",     "#define M(a,",
          "#define M(...", "#define M(...) ", "#define M(...)\n"};
      size_t di;
      for (di = 0; di < sizeof(bad_defs) / sizeof(bad_defs[0]); di++) {
        cdd_c_error_t rc_bd;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(
                                    "#define V(...) __VA_ARGS__\nint x;"),
                                &tree));
        /* Mutate `int` token to CDD_TOKEN_PREPROC_DEFINE so Loop 1 sets
           saw_variadic_macro on V(...), and Loop 2 scans bad_defs[di] */
        if (tree->base_tokens->size > 1) {
          tree->base_tokens->tokens[1].kind = CDD_TOKEN_PREPROC_DEFINE;
          tree->base_tokens->tokens[1].start = (const uint8_t *)bad_defs[di];
          tree->base_tokens->tokens[1].length = strlen(bad_defs[di]);
        }
        memset(&gctx, 0, sizeof(gctx));
        gctx.config = &cfg;
        rc_bd = gnu_standardize_types_ctx(tree, &gctx);
        ASSERT_EQ(CDD_C_SUCCESS, rc_bd);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }

    /* Unclosed call `M_ZERO(1`, >=64-char macro name, >256-byte macro body,
       >512-byte arg0, >1024-byte vargs, >2048-byte expansion, and macros OOM */
    {
      char big_vm[8192];
      char m65[70];
      char body300[310];
      char arg600[620];
      char varg1100[1120];
      char arg450[490];
      int p;
      memset(m65, 'M', 65);
      m65[65] = '\0';
      for (p = 0; p < 145; p++) {
        body300[p * 2] = '1';
        body300[p * 2 + 1] = '+';
      }
      body300[289] = '1';
      body300[290] = '\0';
      for (p = 0; p < 290; p++) {
        arg600[p * 2] = '2';
        arg600[p * 2 + 1] = '+';
      }
      arg600[579] = '2';
      arg600[580] = '\0';
      memset(arg450, 'x', 120);
      arg450[120] = '\0';
      for (p = 0; p < 540; p++) {
        varg1100[p * 2] = '3';
        varg1100[p * 2 + 1] = '+';
      }
      varg1100[1079] = '3';
      varg1100[1080] = '\0';

      CDD_SNPRINTF(
          big_vm, sizeof(big_vm),
          "#define %s(a, ...) (a)\n"
          "#define MBIG(a, ...) (%s)\n"
          "#define MEXP(a, ...) (a+a+a+a+"
          "123456789012345678901234567890123456789012345678901234567890"
          "+12345678901234567890123456789012345678901234567890123456789"
          "+12345678901234567890123456789012345678901234567890123456789"
          "+__VA_ARGS__)\n"
          "#define MEXP0(...) (__VA_ARGS__)\n"
          "void f(void) {\n"
          "  MEXP(%s, %s);\n"
          "  MEXP(%s, 1);\n"
          "  MEXP0(%s);\n"
          "}\n"
          "MEXP0(1",
          m65, body300, arg600, varg1100, arg450, varg1100);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(big_vm), &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      /* Variadic macro with cdd_transform_macros OOM (L1689 via FOO(2)) */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "#define M1(a, ...) (a)\n"
                                  "int f(void){ FOO(2); return M1(1, 2); }"),
                              &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      g_cdd_cst_alloc_node_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_MEMORY, gnu_standardize_types_ctx(tree, &gctx));
      g_cdd_cst_alloc_node_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  PASS();
}

/**
 * @brief Sweeps step-faults and token/replace OOM across GNU standardizer
 * passes (`builtins`, `expr`, `types`, `unroll`, `helpers`) to reach 100.0%
 * line and branch coverage.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_percolation_sweeps(void) {
#ifdef CDD_BUILD_TESTS
  extern C_CDD_EXPORT int g_cdd_cst_realloc_fail;
  static const char *const k_gnu_snips[] = {
      /* 0: inline asm shims */
      "void f_asm(int a, unsigned int u) {\n"
      "  __asm__ volatile(\"\" ::: \"memory\"); __asm__(\"pause\");\n"
      "  __asm__(\"rdtsc\" : \"=a\"(u), \"=d\"(u)); (void)__asm__(\"rdtsc\");\n"
      "  __asm__(\"cpuid\" : \"=a\"(a) : \"a\"(0));\n"
      "  __asm__(\"bswap %0\" : \"+r\"(u)); (__asm__(\"int3\"), 0);\n"
      "}\n",
      /* 1: bit/trap/prefetch builtins */
      "void f_bi(int a, int *rp, unsigned int u) {\n"
      "  __builtin_trap(); __builtin_prefetch(rp, 0, 1);\n"
      "  a = __builtin_clz(u) + __builtin_ctz(u) + __builtin_ffs(a) +\n"
      "      __builtin_popcount(u) + __builtin_parity(u) +\n"
      "      __builtin_bswap16(1) + __builtin_bswap32(u) + "
      "(int)__builtin_bswap64(u);\n"
      "}\n",
      /* 1: builtins overflow + choose_expr + constant_p + compat + offsetof */
      "enum E1 { EC1 = 5 }; typedef int td_a; typedef int td_b;\n"
      "struct SOf { int m; };\n"
      "void f_bi2(int a, int *rp) {\n"
      "  __builtin_add_overflow(a, 1, rp); __builtin_sub_overflow(a, 1, rp);\n"
      "  __builtin_mul_overflow(a, 1, rp);\n"
      "  a = __builtin_constant_p(EC1) + __builtin_choose_expr(1, 2, 3) +\n"
      "      __builtin_choose_expr(a, 2, 3) +\n"
      "      __builtin_types_compatible_p(td_a, td_b) +\n"
      "      (int)__builtin_offsetof(struct SOf, m);\n"
      "}\n",
      /* 2: expr unnamed struct/union + elvis side-effect + vptr + i128 */
      "struct SUn { struct { int a; }; union { int b; }; };\n"
      "int f_ex(void *vp, __int128 q) {\n"
      "  int r = f_ex(vp, q) ?: 1;\n"
      "  vp++; ++vp; vp += 1; q = -q; q = q + q;\n"
      "  return r;\n"
      "}\n",
      /* 4: types >64-bit bin/hex/dec + __auto_type + format(printf) */
      "#warning \"msg\"\n"
      "__attribute__((format(printf, 1, 2))) void f_pr(const char *s, ...);\n"
      "__int128 g_b128 = 0b100000000000000000000000000000000000000000000000"
      "00000000000000000ULL;\n"
      "__int128 g_h128 = 0x100000000000000000ULL;\n"
      "__int128 g_d128 = 340282366920938463463374607431768211455ULL;\n"
      "void f_at(int x) { __auto_type y = x; (void)y; }\n",
      /* 5: unroll stmt-expr (file & block, typedef & value) + cleanup return */
      "typedef int u_td_t;\n"
      "int g_se = ({ 42; });\n"
      "void cl_fn(int *p);\n"
      "int (f_un)(int n) {\n"
      "  __attribute__((aligned(8))) int al_v = 0;\n"
      "  __attribute__((cleanup(cl_fn))) int cv = ({ u_td_t t = 1; t; });\n"
      "  int v0 = ({ u_td_t td_last; });\n"
      "  (void)al_v; (void)v0; (void)n;\n"
      "  return cv + 1;\n"
      "}\n"};
  size_t si;
  int fi;
  cdd_cst_scope_t *dummy_sc = NULL;

  ASSERT_EQ(CDD_C_SUCCESS, gnu_opt_scope_for_node(NULL, NULL, &dummy_sc));

  for (si = 0; si < sizeof(k_gnu_snips) / sizeof(k_gnu_snips[0]); ++si) {
    cdd_cst_tree_t *tree = NULL;
    cdd_transform_config_t cfg;
    int total_steps = 0;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.msvc_ver = 1930;

    /* Standalone unroll check on snippet 5 so aligned(8) reaches unroll */
    if (si == 5) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_gnu_snips[si]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Measure exact step count across the GNU passes (after semantic build) */
    {
      struct gnu_standardizer_ctx_t mctx;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_gnu_snips[si]), &tree));
      memset(&mctx, 0, sizeof(mctx));
      mctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &mctx.sem_env));
      CDD_STEP_FAIL_BEGIN(100000);
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(tree, &mctx));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins_ctx(tree, &mctx));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &mctx));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &mctx));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll_ctx(tree, &mctx));
      total_steps = 100000 - g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(mctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    for (fi = 1; fi <= total_steps + 2; ++fi) {
      struct gnu_standardizer_ctx_t lctx;
      cdd_c_error_t p_rc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_gnu_snips[si]), &tree));
      memset(&lctx, 0, sizeof(lctx));
      lctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &lctx.sem_env));
      CDD_STEP_FAIL_BEGIN(fi);
      p_rc = gnu_standardize_asm_ctx(tree, &lctx);
      if (p_rc == CDD_C_SUCCESS)
        p_rc = gnu_standardize_builtins_ctx(tree, &lctx);
      if (p_rc == CDD_C_SUCCESS)
        p_rc = gnu_standardize_types_ctx(tree, &lctx);
      if (p_rc == CDD_C_SUCCESS)
        p_rc = gnu_standardize_expr_ctx(tree, &lctx);
      if (p_rc == CDD_C_SUCCESS)
        p_rc = gnu_standardize_unroll_ctx(tree, &lctx);
      CDD_STEP_FAIL_BEGIN(0);
      g_cdd_last_alloc_err = p_rc;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    for (fi = 1; fi <= 30; ++fi) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_gnu_snips[si]), &tree));
      g_gnu_replace_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_gnu_replace_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_gnu_snips[si]), &tree));
      g_cdd_cst_realloc_fail = fi;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_cdd_cst_realloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }
#endif
  PASS();
}

#ifdef CDD_BUILD_TESTS
/**
 * @brief Runs exhaustive self-terminating fault-injection sweeps (`step`,
 * `replace`, `malloc`, `realloc`, `find`, `alloc_node`) on `snip` with `cfg`.
 *
 * @param[in] snip GNU C source snippet (`< 509` bytes).
 * @param[in] cfg Target transformer configuration.
 * @return CDD_C_SUCCESS or error code if parsing fails.
 */
static cdd_c_error_t
run_c2_fault_sweep_on_snip(const char *snip,
                           const cdd_transform_config_t *cfg) {
  cdd_cst_tree_t *tree = NULL;
  int fi;
  cdd_c_error_t rc;

  rc = cdd_cst_parse(az_span_create_from_str(snip), &tree);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_transform_gnu(tree, cfg);
  rc = cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
  if (rc != CDD_C_SUCCESS && rc != CDD_C_ERROR_PARSE)
    return rc;

  {
    int total_steps = 0;
    struct gnu_standardizer_ctx_t mctx;
    cdd_c_error_t m_rc;
    rc = cdd_cst_parse(az_span_create_from_str(snip), &tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
    memset(&mctx, 0, sizeof(mctx));
    mctx.config = cfg;
    mctx.tree = tree;
    rc = cdd_cst_build_semantic_info_ex(tree, NULL, 0, &mctx.sem_env);
    if (rc != CDD_C_SUCCESS)
      return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
    CDD_STEP_FAIL_BEGIN(100000);
    m_rc = gnu_standardize_asm_ctx(tree, &mctx);
    if (m_rc == CDD_C_SUCCESS)
      m_rc = gnu_standardize_builtins_ctx(tree, &mctx);
    if (m_rc == CDD_C_SUCCESS)
      m_rc = gnu_standardize_types_ctx(tree, &mctx);
    if (m_rc == CDD_C_SUCCESS)
      m_rc = gnu_standardize_ranges_ctx(tree, &mctx);
    if (m_rc == CDD_C_SUCCESS)
      m_rc = gnu_standardize_expr_ctx(tree, &mctx);
    if (m_rc == CDD_C_SUCCESS)
      m_rc = gnu_standardize_unroll_ctx(tree, &mctx);
    total_steps = 100000 - g_cdd_step_fail;
    CDD_STEP_FAIL_BEGIN(0);
    rc = cdd_cst_scope_env_free(mctx.sem_env);
    rc = cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (m_rc != CDD_C_SUCCESS && m_rc != CDD_C_ERROR_PARSE)
      return m_rc;

    for (fi = 1; fi <= total_steps + 2; ++fi) {
      struct gnu_standardizer_ctx_t lctx;
      cdd_c_error_t p_rc;
      rc = cdd_cst_parse(az_span_create_from_str(snip), &tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
      memset(&lctx, 0, sizeof(lctx));
      lctx.config = cfg;
      lctx.tree = tree;
      rc = cdd_cst_build_semantic_info_ex(tree, NULL, 0, &lctx.sem_env);
      if (rc != CDD_C_SUCCESS)
        return cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
      CDD_STEP_FAIL_BEGIN(fi);
      p_rc = gnu_standardize_asm_ctx(tree, &lctx);
      if (p_rc == CDD_C_SUCCESS)
        p_rc = gnu_standardize_builtins_ctx(tree, &lctx);
      if (p_rc == CDD_C_SUCCESS)
        p_rc = gnu_standardize_types_ctx(tree, &lctx);
      if (p_rc == CDD_C_SUCCESS)
        p_rc = gnu_standardize_ranges_ctx(tree, &lctx);
      if (p_rc == CDD_C_SUCCESS)
        p_rc = gnu_standardize_expr_ctx(tree, &lctx);
      if (p_rc == CDD_C_SUCCESS)
        p_rc = gnu_standardize_unroll_ctx(tree, &lctx);
      CDD_STEP_FAIL_BEGIN(0);
      rc = cdd_cst_scope_env_free(lctx.sem_env);
      rc = cdd_c_keep_err(rc, cdd_cst_tree_free(tree));
      if (rc != CDD_C_SUCCESS)
        return rc;
    }
  }

  for (fi = 1; fi <= 200; ++fi) {
    cdd_c_error_t p_rc;
    rc = cdd_cst_parse(az_span_create_from_str(snip), &tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
    g_gnu_replace_fail = fi;
    p_rc = cdd_transform_gnu(tree, cfg);
    if (p_rc == CDD_C_SUCCESS && g_gnu_replace_fail > 0) {
      g_gnu_replace_fail = 0;
      rc = cdd_cst_tree_free(tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
      break;
    }
    g_gnu_replace_fail = 0;
    rc = cdd_cst_tree_free(tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  for (fi = 1; fi <= 150; ++fi) {
    cdd_c_error_t p_rc;
    rc = cdd_cst_parse(az_span_create_from_str(snip), &tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
    g_gnu_malloc_fail = fi;
    p_rc = cdd_transform_gnu(tree, cfg);
    if (p_rc == CDD_C_SUCCESS && g_gnu_malloc_fail > 0) {
      g_gnu_malloc_fail = 0;
      rc = cdd_cst_tree_free(tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
      break;
    }
    g_gnu_malloc_fail = 0;
    rc = cdd_cst_tree_free(tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  for (fi = 1; fi <= 150; ++fi) {
    cdd_c_error_t p_rc;
    rc = cdd_cst_parse(az_span_create_from_str(snip), &tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
    g_cdd_cst_realloc_fail = fi;
    p_rc = cdd_transform_gnu(tree, cfg);
    if (p_rc == CDD_C_SUCCESS && g_cdd_cst_realloc_fail > 0) {
      g_cdd_cst_realloc_fail = 0;
      rc = cdd_cst_tree_free(tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
      break;
    }
    g_cdd_cst_realloc_fail = 0;
    rc = cdd_cst_tree_free(tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  for (fi = 1; fi <= 80; ++fi) {
    cdd_c_error_t p_rc;
    rc = cdd_cst_parse(az_span_create_from_str(snip), &tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
    g_gnu_find_fail = fi;
    p_rc = cdd_transform_gnu(tree, cfg);
    if (p_rc == CDD_C_SUCCESS && g_gnu_find_fail > 0) {
      g_gnu_find_fail = 0;
      rc = cdd_cst_tree_free(tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
      break;
    }
    g_gnu_find_fail = 0;
    rc = cdd_cst_tree_free(tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  for (fi = 1; fi <= 80; ++fi) {
    cdd_c_error_t p_rc;
    rc = cdd_cst_parse(az_span_create_from_str(snip), &tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
    g_gnu_alloc_fail = fi;
    p_rc = cdd_transform_gnu(tree, cfg);
    if (p_rc == CDD_C_SUCCESS && g_gnu_alloc_fail > 0) {
      g_gnu_alloc_fail = 0;
      rc = cdd_cst_tree_free(tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
      break;
    }
    g_gnu_alloc_fail = 0;
    rc = cdd_cst_tree_free(tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }

  for (fi = 1; fi <= 160; ++fi) {
    cdd_c_error_t p_rc;
    rc = cdd_cst_parse(az_span_create_from_str(snip), &tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
    g_cdd_alloc_fail = fi;
    p_rc = cdd_transform_gnu(tree, cfg);
    if (p_rc == CDD_C_SUCCESS && g_cdd_alloc_fail > 0) {
      g_cdd_alloc_fail = 0;
      rc = cdd_cst_tree_free(tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
      break;
    }
    g_cdd_alloc_fail = 0;
    rc = cdd_cst_tree_free(tree);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  return CDD_C_SUCCESS;
}
#endif

/**
 * @brief Exercises branch and fault-injection paths across Watcom C89 macro
 * expansion, `#define` asm barriers, statement-expression lowering modes, Elvis
 * type inference, attribute/pragma lowering, nested-fn filtering, and `void *`
 * arithmetic.
 *
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_c2_reproducer_branches_and_oom(void) {
#ifdef CDD_BUILD_TESTS
  static const char *const k_c2_msvc_snips[] = {
      /* 0: #define asm barriers & edge variants */
      "#define B1(a) \\\n __asm \\\n __volatile \\\r\n (\"\" : : : \"memory\" "
      ")\n"
      "#define B2() \\\r\n asm(\"\" : \"r\"(x))\n"
      "#define noinline __attribute__((noinline))\n"
      "noinline void f_b(void) { __declspec(noinline) int z = 0; (void)z; }\n",
      /* 1a: Elvis inference branches */
      "int int_fn(void);\n"
      "void f_ev1(int *ip, char *cp) {\n"
      "  int r0 = int_fn() ?: 2;\n"
      "  char *r1 = (unk_td_t *)uk0() ?: cp;\n"
      "  static const char *r3 = uk0() ?: \"d\";\n"
      "  const char *r4; r4 = uk1() ?: secure_getenv(\"A\");\n"
      "  uk(uk0() ?: (unk_td_t *)ip); uk(secure_getenv(\"B\") ?: uk2());\n"
      "  strdup(uk3() ?: uk4()); uselocale(uk5() ?: uk6());\n"
      "  (void)r0; (void)r1; (void)r3; (void)r4;\n"
      "}\n",
      /* 1b: void* / fnptr / cast-unary */
      "typedef long my_td_t;\n"
      "void *(*vfp)(int); void (*fp)(void);\n"
      "void f_ev2(const void *cvp, int r0) {\n"
      "  void (*const parr)[2] = 0;\n"
      "  (void)((fp) + 1); (void)((vfp)(1) + 1); (void)(vfp((1)) + 1);\n"
      "  (void)(cvp + 1); (void)(parr + 1);\n"
      "  (void)((my_td_t *)-0); (void)(((int (*)(void))0) - 1);\n"
      "  (void)(__extension__ (my_td_t)-1); (void)((r0) - 1);\n"
      "}\n",
      /* 2a: Packed bitfields */
      "#  pragma nounroll\n"
      "#pragma GCC ivdep\n"
      "#pragma clang loop vectorize(enable)\n"
      "union __attribute__((packed)) U1 { unsigned a:2; };\n"
      "struct __attribute__((packed)) S1 { struct { int x; } a; };\n"
      "struct __attribute__((packed)) S2 { int x; };\n"
      "struct __attribute__((packed)) S3 { unsigned a:5, b:5; };\n"
      "struct __attribute__((packed)) S4 { unsigned int a:3, :2; };\n",
      /* 2a2: Packed bitfield edge forms */
      "struct __attribute__((packed)) SEmp {};\n"
      "struct __attribute__((packed)) SNoC { unsigned a; };\n"
      "struct __attribute__((packed)) SBadW { unsigned a:W; };\n"
      "struct __attribute__((packed)) SZero { unsigned :0; };\n"
      "struct __attribute__((packed)) SPlus { unsigned a:1+1; };\n",
      /* 2b: BSD shorthands, pragmas, neg int128 */
      "struct S5 { unsigned a:4; } __packed, g_s5 = { 1 };\n"
      "struct __attribute__((aligned(8))) { int x; } __packed;\n"
      "typedef struct { int x; } __aligned(16) AS_t;\n"
      "__aligned(16) int g_al; __aligned() int g_al0;\n"
      "void d_v(void) __dead2; int d_i(void) __dead2;\n"
      "int u_v __unused; __int128 g_neg128 = -5;\n"
      "void f_pr(void) {\n"
      "  _Pragma(\"unroll 4\") _Pragma(\"nounroll 2\") "
      "_Pragma(\"GCC ivdep\") _Pragma(\"pack(\\\"1\\\")\")\n"
      "}\n",
      /* 3a: Attributes before/after #endif */
      "#if 1\n__attribute__((aligned(16)))\n#endif\nint g_pp_al;\n"
      "#if 1\n__attribute__((noreturn))\n#endif\nvoid f_pp_nr(void);\n"
      "#if 1\n__attribute__((noinline))\n#endif\nvoid f_pp_ni(void);\n"
      "#if 1\n__attribute__((always_inline))\n#endif\nvoid f_pp_ai(void) {}\n"
      "#if 1\n__attribute__((deprecated))\n#endif\nvoid f_pp_dp(void);\n",
      /* 3b: Attributes inside __declspec */
      "typedef struct __attribute__((aligned(16))) { int x; } AlTd_t;\n"
      "_Alignas(8) void * __attribute__((noreturn)) f_al_star(void);\n"
      "__declspec(__attribute__((noreturn))) void f_ds0(void);\n"
      "__declspec(__attribute__((noinline))) void f_ds1(void);\n"
      "__declspec(__attribute__((always_inline))) void f_ds2(void);\n"
      "__declspec(__attribute__((deprecated))) void f_ds3(void);\n",
      /* 3c: Non-fn & post always_inline */
      "__attribute__((always_inline)) int g_nonfn_ai;\n"
      "static __attribute__((always_inline)) __forceinline void f_fi(void) {}\n"
      "void f_post_ai(void) __attribute__((always_inline)) {}\n",
      /* 4a: Statement expressions pure/nested/loops */
      "typedef int my_t; void side_fx(int);\n"
      "int f_se1(int a) {\n"
      "  struct { int x; } st = {1};\n"
      "  int vp_se = ({ my_t *p_only; });\n"
      "  do { a++; } while (({ int c = a < 2; c; }));\n"
      "  for (; ({ int fc = a < 3; fc; }); a += ({ int fs = 1; fs; })) {}\n"
      "  if ((__extension__ a)) ({ int u; u = 1; side_fx(u); });\n"
      "  if (a && ({ ; int x = 1; int y = x + 1; st.x + a + y; })) a++;\n"
      "  return a + vp_se;\n"
      "}\n",
      /* 4a1: Nested __extension__, pragma empty sibling, call brace after SE */
      "#define MAP_ID(...) __VA_ARGS__\n"
      "int f_se1a(int a) {\n"
      "  struct { int x; } st = {1};\n"
      "#pragma unroll\n"
      "  int z_pr = ({ int q = 1; a; }) + MAP_ID({ 1 });\n"
      "  if (a && ({ int x = 1; __extension__ ({ if (a) x = 2; x; }); }))\n"
      "    z_pr += ({ long lg = 1; st.x + lg; });\n"
      "  return z_pr;\n"
      "}\n",
      /* 4a2: Statement expressions non-scalar pure fallback & #ifdef */
      "int f_se1b(int a, int b) {\n"
      "  static int st_se;\n"
      "  register int r_se = ({ b + 1; });\n"
      "  if (a && ({ static int sv = 1; sv; }) && ({ int *; 1; }) &&\n"
      "      ({ register r_only = 1; r_only; }) &&\n"
      "      ({ lbl_p: 1; }) && ({ int p = (1, 2), q = 3; p + q; })) a++;\n"
      "#ifdef FOO\n"
      "  ({ if (a) b++; b; });\n"
      "  if (({ int px = 1; px; })) a++;\n"
      "#endif\n"
      "  ({ _Bool b_last; }); st_se = 0;\n"
      "  return a + r_se + st_se + (int)sizeof(({ int sx = 1; sx; }));\n"
      "}\n",
      /* 4b: Statement expressions impure while, else-if, casts, parens */
      "int fn_c2(int a, int b);\n"
      "int f_se2(int a, int b) {\n"
      "  while (({ int r = 0; if (a > 5) r = 1; r; })) { a--; }\n"
      "  while (({ int r = 0; if (a > 3) r = 1; r; })) fn_c2((a), b);\n"
      "  if (a == 0) b = 1;\n"
      "  else if (fn_c2((a), ({ int r = 0; if (b) r = 1; r; }) + (1)))\n"
      "    fn_c2((b), 1);\n"
      "  else if ((b == 3)) { { b = 4; } }\n"
      "  else { b = 5; }\n"
      "  return ({ (a) + (b); }) + ({ (fn_c2((a), b)) + 1; }) +\n"
      "         ({ a ? b : 1; }) + ({ a || b; }) + (int)({ (long)a; }) +\n"
      "         (({ (void)a; }), ({ lbl_e: }));\n"
      "}\n",
      /* 4c: Statement expression containing inner #ifdef & static init */
      "int f_se3(int a) {\n"
      "  static int s_init = ({ 1 + 2; });\n"
      "  return s_init + ({\n"
      "#ifdef FOO\n"
      "    a++;\n"
      "#endif\n"
      "    ((a));\n"
      "  });\n"
      "}\n",
      /* 5: Nested function validator branches */
      "int f_nf(int x) {\n"
      "  int nf1(int arr[2], ...) { return arr[0]; }\n"
      "  int nf2(int) { return 0; }\n"
      "  int nf3(int (*cb)(int)) { return cb(x); }\n"
      "  RET_MAC bad1(x) { x++; }\n"
      "  RET_MAC bad2(x, y) { x++; }\n"
      "  RET_MAC bad3(int a, x) { x++; }\n"
      "  int knr(y) int y; { return y; }\n"
      "  return nf1(&x) + nf2(1);\n"
      "}\n"};
  static const char *const k_c2_watcom_snips[] = {
      /* 0a: Watcom C89 macro expansion edge cases */
      "#define EMPTY_OBJ\n"
      "#define M0( ) 42\n"
      "#define M1(a)/*b*/(123 ## a + 1 ## _sfx + #notp + a ##   _end + 9 ##)\n"
      "#define M2(a, b) \\\n(a ## b) // line comment\n"
      "#define M2B(a,b)\\\n(a+b)\n"
      "#define MKP(a, b) ((a) + (b))\n"
      "#define BAD(1) 0\n"
      "#define BAD2(a b) 0\n"
      "void M0(); void M1(int); int MKP(int (*cb)(int), int y);\n"
      "#undef M2_LONGER\n"
      "/* c */ #   undef M2\n",
      /* 0a2: Watcom C89 macro calls & expression statements */
      "typedef int td_p_t;\n"
      "#define M0( ) 42\n"
      "#define M1(a)/*b*/(123 ## a + 1 ## _sfx + #notp + a ##   _end + 9 ##)\n"
      "#define M2(a, b) ((a) + (b))\n"
      "#define MKP(a, b) ((a) + (b))\n"
      "int MKP(td_p_t x, td_p_t y);\n"
      "#undef M2_LONGER\n"
      "/* c */ #   undef M2\n"
      "void f_wm1(int a, int b) {\n"
      "  int x = M0() + M0(1) + M1() + M1(5) + M1(1, 2) + M2(1, 2) +\n"
      "          M0(1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18);\n"
      "  a * M1(1);\n"
      "  a * MKP(a, b);\n"
      "  (void)x;\n"
      "}\n",
      /* 0b: Watcom comma-paste, named variadic, stringification, noinline */
      "#define MC(a, b) fn(a, b, ## b)\n"
      "#define MV(a, rest... ) fn(a, ## rest)\n"
      "#define MS(x) \"lit\\\"##\\\r\nkeep\" #x\n"
      "#define noinline __attribute((noinline))\n"
      "noinline void f_wm2(int *arr) {\n"
      "  int x = MC() + MC(1) + MC(1, 2, 3) + MV() + MV(1) + MV(1, 2);\n"
      "  const char *s = MS(arr[0]);\n"
      "  (void)x; (void)s;\n"
      "}\n",
      /* 1: Watcom __alignof__ contexts */
      "typedef double d_td_t;\n"
      "enum { E_AL = __alignof__(int) };\n"
      "int f_al_ow(int x, int arr[2]) {\n"
      "  int buf[__alignof__(int)];\n"
      "  int v_idx = arr[0] + (int)__alignof__(int);\n"
      "  switch (x) { case __alignof__(int): break; }\n"
      "  return v_idx + (int)__alignof__(int *) + (int)__alignof__(d_td_t) +\n"
      "         (int)__alignof__(arr[0]) + (int)sizeof(buf);\n"
      "}\n",
      /* 2: Watcom file-scope block macro + prototypes/declarator sites */
      "#define MAP(...) __VA_ARGS__\n"
      "#define DECODER(name, values) \\\r\n"
      "  static char *name(int t) { struct {int v; char *s;} a[] = values; "
      "return a[0].s; }\n"
      "#define noinline __attribute__((noinline))\n"
      "#define mac0() 0\n"
      "#define mac1(x) ((x) + 1)\n"
      "#define mac2(x, y) ((x) + (y))\n"
      "typedef int ret_t;\n"
      "void mac0() noinline; void mac1(int) __attribute__((cold));\n"
      "ret_t mac2(int (*cb)(int), int y) { return cb(y); }\n"
      "DECODER(et_t, MAP({{0,\"A\"},{1,\"B\"}}))\n"
      "typedef int (*FnPtr2)(int);\n"};
  static const char *const k_c2_c11_snips[] = {
      "#define noinline\t__attribute__((noinline))\n"
      "__attribute__((aligned(16))) int g_c11_al;\n"
      "struct __attribute__((aligned(16))) SAlC11 { int x; } g_sal;\n"
      "#if 1\n__attribute__(\n(unused))#endif\nvoid f_c11_inl(void);\n"
      "#if 1\n__attribute__((noreturn))\n#endif\nvoid f_c11_nr(void);\n"
      "__attribute__((noreturn)) void f_c11_pre(void);\n"
      "void f_c11_post(void) __attribute__((noreturn));\n"
      "#if 1\nint g_c11_x;\n#endif\n__attribute__((unused)) void "
      "f_c11_u(void);\n"};
  size_t si;
  char tbuf[32];
  int tflag = 0;
  cdd_transform_config_t cfg;

  /* Direct helper edge checks */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, gnu_tokens_to_str(NULL, 0, NULL, 0));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, gnu_tokens_to_str(NULL, 0, tbuf, 0));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_tokens_to_str(NULL, 0, tbuf, sizeof(tbuf)));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, gnu_is_type_kw_tok(NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_is_type_kw_tok(NULL, &tflag));

  memset(&cfg, 0, sizeof(cfg));
  cfg.with_auto_win_msvc = 1;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_is_msvc_target(&cfg, &tflag));
  ASSERT_EQ(1, tflag);

  /* Fault injection on label before `}` in ranges + direct expr_ctx on unwiped
     attributes */
  {
    cdd_cst_tree_t *rt = NULL;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("void f(void) { L: }\n"), &rt));
    g_gnu_replace_fail = 1;
    ASSERT_NEQ(CDD_C_SUCCESS, gnu_standardize_ranges(rt));
    g_gnu_replace_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(rt));

    {
      const char *raw_ex =
          "void g(void);\n"
          "void f_knr(x) int x; { (void)x; return g(); }\n"
          "void f_ex __extension__ (void) { return g(); }\n"
          "void f2(void) { while __extension__ (0) {} return (void)g(); }\n"
          "void f3(char *p) {\n"
          "  __auto_type av = uk0() ?: uk2();\n"
          "  static char *s = uk0() ?: uk2();\n"
          "  s = uk1() ?: secure_getenv(\"X\");\n"
          "  uk((unk_td_t *)uk1() ?: p); uk(uk1() ?: \"lit\");\n"
          "  uk(uk1() ?: (unk_td_t *)p); uk(uk1() ?: duplocale(0));\n"
          "  uk(secure_getenv(\"Y\") ?: uk2()); strdup(uk1() ?: uk2());\n"
          "  (void)av;\n"
          "}\n";
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(raw_ex), &rt));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr(rt));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_ranges(rt));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(rt));
    }

    /* Standalone unroll with pre-existing __cdd_stmt_expr_5, __attribute__,
       & truncated while condition */
    {
      int ufi;
      const char *u_raw =
          "int f(int __cdd_stmt_expr_5) {\n"
          "  if (__cdd_stmt_expr_5 &&\n"
          "      ({ int __attribute__((unused)) au = 1; au; }) &&\n"
          "      ({ int __attribute((unused)) au2 = 1; au2; }) &&\n"
          "      __extension__ ({ int a = 1; a && __extension__ ({ a; }); }))\n"
          "    return __extension__ ({ register int b = 2; b; }) +\n"
          "           __extension__ ({ int c = 3; c; });\n"
          "  return 0;\n"
          "}\n";
      for (ufi = 0; ufi <= 16; ufi++) {
        cdd_c_error_t urc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(u_raw), &rt));
        if (ufi > 0)
          g_gnu_replace_fail = ufi;
        urc = gnu_standardize_unroll(rt, &cfg);
        g_gnu_replace_fail = 0;
        if (ufi == 0)
          ASSERT_EQ(CDD_C_SUCCESS, urc);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(rt));
      }
    }

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("void f(int a) { while (({ int r "
                                              "= 0; if (a) r = 1; r; })) a }"),
                      &rt));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(rt, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(rt));

    /* Preprocessor newline boundary recovery when leading_trivia is absent */
    {
      int nfi;
      const char *nl_src = "__attribute__((visibility(\"default\"))) "
                           "__attribute__((unused)) void f_nl0(void);\n"
                           "__attribute__((packed)) struct SPN { int x; }; "
                           "__attribute__((unused)) void f_nl4(void);\n"
                           "#if 1\nint gx;\n#endif\n"
                           "void f_nl1(void) __attribute__((noinline));\n"
                           "#if 1\nint gy;\n#endif\n"
                           "__attribute__((unused)) void f_nl2(void);\n"
                           "#if 1\n__attribute__(\n(unused))\n#endif\n"
                           "void f_nl3(void);\n";
      for (nfi = -1; nfi <= 42; nfi++) {
        size_t ti;
        cdd_trivia_t *saved_lead[160];
        cdd_trivia_t *saved_trail[160];
        size_t n_save;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(nl_src), &rt));
        n_save = rt->base_tokens->size < 160 ? rt->base_tokens->size : 160;
        for (ti = 0; ti < n_save; ti++) {
          saved_lead[ti] = NULL;
          saved_trail[ti] = NULL;
          if (nfi >= 0 ||
              (rt->base_tokens->tokens[ti].length >= 6 &&
               memcmp(rt->base_tokens->tokens[ti].start, "#endif", 6) == 0)) {
            saved_lead[ti] = rt->base_tokens->tokens[ti].leading_trivia;
            saved_trail[ti] = rt->base_tokens->tokens[ti].trailing_trivia;
            rt->base_tokens->tokens[ti].leading_trivia = NULL;
            rt->base_tokens->tokens[ti].trailing_trivia = NULL;
          }
        }
        memset(&cfg, 0, sizeof(cfg));
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
        cfg.msvc_ver = 1930;
        if (nfi > 0)
          g_gnu_replace_fail = nfi;
        g_cdd_last_alloc_err = cdd_transform_gnu(rt, &cfg);
        g_gnu_replace_fail = 0;
        for (ti = 0; ti < n_save; ti++) {
          if (saved_lead[ti])
            rt->base_tokens->tokens[ti].leading_trivia = saved_lead[ti];
          if (saved_trail[ti])
            rt->base_tokens->tokens[ti].trailing_trivia = saved_trail[ti];
        }
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(rt));
      }
      for (nfi = 1; nfi <= 15; nfi++) {
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str(
                    "int f(int x) { RET_MAC bad1(x) { x++; } return x; }\n"),
                &rt));
        CDD_STEP_FAIL_BEGIN(nfi);
        g_cdd_last_alloc_err = gnu_standardize_fn(rt);
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(rt));
      }
    }
  }

  /* Exhaustive fault sweeps across MSVC, Watcom, and C11 profiles */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.msvc_ver = 1930;
  for (si = 0; si < sizeof(k_c2_msvc_snips) / sizeof(k_c2_msvc_snips[0]);
       ++si) {
    ASSERT_EQ(CDD_C_SUCCESS,
              run_c2_fault_sweep_on_snip(k_c2_msvc_snips[si], &cfg));
  }

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  cfg.target_c89 = 1;
  for (si = 0; si < sizeof(k_c2_watcom_snips) / sizeof(k_c2_watcom_snips[0]);
       ++si) {
    ASSERT_EQ(CDD_C_SUCCESS,
              run_c2_fault_sweep_on_snip(k_c2_watcom_snips[si], &cfg));
  }

  memset(&cfg, 0, sizeof(cfg));
  for (si = 0; si < sizeof(k_c2_c11_snips) / sizeof(k_c2_c11_snips[0]); ++si) {
    ASSERT_EQ(CDD_C_SUCCESS,
              run_c2_fault_sweep_on_snip(k_c2_c11_snips[si], &cfg));
  }
#endif
  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_GNU_STANDARDIZER_INTERNALS_COV_TYPES_H */
