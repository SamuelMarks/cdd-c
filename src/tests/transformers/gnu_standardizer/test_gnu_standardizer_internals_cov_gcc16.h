/**
 * @file test_gnu_standardizer_internals_cov_gcc16.h
 * @brief GCC 16 branch and unroll coverage tests and suite definition for GNU
 * standardizer internals.
 */

#ifndef TEST_GNU_STANDARDIZER_INTERNALS_COV_GCC16_H
#define TEST_GNU_STANDARDIZER_INTERNALS_COV_GCC16_H

/* clang-format off */
#include "test_gnu_standardizer_internals_cov_types.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Covers all remaining reachable GCC 16 branches in
 * `gnu_standardizer_types.c` across trivia newlines, declaration context
 * classification, MSVC packed bitfields, BSD pragmas/`__aligned`, C89 macro
 * cleaning/substitution/capacity guards, and attribute lowering modes.
 *
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_types_gcc16_branch_coverage(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg_msvc;
  cdd_transform_config_t cfg_watcom;
  cdd_transform_config_t cfg_c99;
  cdd_transform_config_t cfg_c11;
  struct gnu_standardizer_ctx_t gctx;
  cdd_c_error_t rc;
  size_t si;

  memset(&cfg_msvc, 0, sizeof(cfg_msvc));
  cfg_msvc.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg_msvc.msvc_ver = 1930;

  memset(&cfg_watcom, 0, sizeof(cfg_watcom));
  cfg_watcom.target_profile = CDD_TARGET_PROFILE_WATCOM;
  cfg_watcom.target_c89 = 1;

  memset(&cfg_c99, 0, sizeof(cfg_c99));
  cfg_c99.target_profile = CDD_TARGET_PROFILE_ISO_C99;
  cfg_c99.target_c99 = 1;

  memset(&cfg_c11, 0, sizeof(cfg_c11));

  /* 1. Trivia & preprocessor newline boundary branches */
  {
    size_t orig_len;
    cdd_trivia_t *saved_tr;

    rc = cdd_cst_parse(
        az_span_create_from_str("int a; __attribute__((unused)) int b;\n"),
        &tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    ASSERT(tree->base_tokens->tokens[2].trailing_trivia != NULL);
    orig_len = tree->base_tokens->tokens[2].trailing_trivia->length;
    tree->base_tokens->tokens[2].trailing_trivia->length = 0;
    rc = gnu_standardize_types(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree->base_tokens->tokens[2].trailing_trivia->length = orig_len;
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;

    rc = cdd_cst_parse(
        az_span_create_from_str(
            "#define noinline __attribute__((noinline))\n"
            "int gx;/*\n*/__attribute__((unused)) void f1(void);\n"
            "int gy;\r__attribute__((unused)) void f2(void);\n"
            "__attribute__((unused))\rint gz;\n"),
        &tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    rc = gnu_standardize_types(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;

    rc = cdd_cst_parse(az_span_create_from_str(
                           "#endif\r\n__attribute__((unused)) void f(void);\n"),
                       &tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    saved_tr = tree->base_tokens->tokens[1].leading_trivia;
    tree->base_tokens->tokens[1].leading_trivia = NULL;
    rc = gnu_standardize_types(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree->base_tokens->tokens[1].leading_trivia = saved_tr;
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;

    rc = cdd_cst_parse(
        az_span_create_from_str(
            "#if 1\n__attribute__((vector_size(16)))#endif\nint x;\n"),
        &tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    saved_tr = tree->base_tokens->tokens[1].leading_trivia;
    tree->base_tokens->tokens[1].leading_trivia = NULL;
    rc = gnu_standardize_types(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree->base_tokens->tokens[1].leading_trivia = saved_tr;
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
  }

  /* 2. MSVC branches */
  {
    static const char *const k_msvc_cov[] = {
        "int g; struct __attribute__((packed)) __attribute__((aligned(16))) "
        "S_nl { int x; };\n"
        "void f_blk(void) {\n"
        "  int a;\n"
        "  { int b; } __attribute__((unused)) int x1;\n"
        "  { { int c; } __attribute__((unused)) int x2; }\n"
        "  { int d; } { int e; } __attribute__((unused)) int x3;\n"
        "}\n",
        "__attribute__((unused)) __declspec(dllexport",
        "struct __attribute__((aligned(16))) S_st { int x; } *g_sp;\n"
        "struct __attribute__((aligned(16))) S_ar { int x; } g_sa[2];\n"
        "struct __attribute__((aligned(16))) S_pk { int x; } PACKED;\n"
        "void __attribute__((noinline)) __attribute__((noreturn)) "
        "f_wiped(void);\n",
        "typedef void fn_td_t(void) __attribute__((noreturn));\n"
        "typedef void (*fn_ptr_td_t)(void) __attribute__((noreturn));\n"
        "int f_nonvoid_nr(void) __attribute__((noreturn));\n"
        "typedef int nr_int_td_t __attribute__((noreturn));\n"
        "struct SFwd __attribute__((aligned(16))) *g_sfwd;\n"
        "typedef struct SNoVar { int x; } __attribute__((aligned(16)));\n"
        "__typeof_unqual(const int) g_tu15;\n",
        "struct __attribute__((packed)) S17 {\n"
        "  unsigned a:1; unsigned :0; unsigned :0; unsigned :0; unsigned :0;\n"
        "  unsigned :0; unsigned :0; unsigned :0; unsigned :0; unsigned :0;\n"
        "  unsigned :0; unsigned :0; unsigned :0; unsigned :0; unsigned :0;\n"
        "  unsigned :0; unsigned :0;\n"
        "};\n"
        "struct __attribute__((packed)) S8 { volatile int x; };\n",
        "struct __attribute__((packed)) Su { unsigned };\n"
        "struct __attribute__((packed)) Sui { unsigned int };\n"
        "struct __attribute__((packed)) Suc { unsigned a: };\n"
        "struct __attribute__((packed)) Sw16 { unsigned a:0000000000000001; "
        "};\n"
        "struct __attribute__((packed)) Sun { unsigned a:1 };\n",
        "#pragma\n"
        "#\tpragma\tunroll\n"
        "#pragma unroll 4\n"
        "#pragma unrollX\n"
        "#pragma nounroll 2\n"
        "#pragma nounrollX\n"
        "_Pragma(\"unroll\") _Pragma(\"unrollX\") "
        "_Pragma(\"nounroll\") _Pragma(\"nounrollX\")\n",
        "__aligned(16) void f_bsd_al_fn(void);\n"
        "typedef int bsd_al_int_t __aligned(16);\n"
        "#define noinline\n"
        "#define noinline /* c */\n"
        "#define noinline __attribute__((unused))\n"
        "#define M_TABCP(a, b) f(a,\t##b)\n"
        "#define M_COMSH(a, b) f(a, #b)\n",
        "#define noinline __attribute__((noinline))\n"
        "noinline unsigned f_ni0(int (*foo)(int), int (*longident1)(int)) {\n"
        "  return (unsigned)(foo(noinline) + longident1(noinline));\n"
        "}\n"
        "void __attribute__((noinline)) f_ni_attr(void);\n",
        "(__attribute__((unused)) int g_p0);\n",
        "void f_p1(__attribute__((unused)) int x);\n"
        "void fn10_chars(__attribute__((unused)) int x);\n"
        "typedef struct { int x; } __attribute__((aligned(MY_AL))) TdNonDig;\n"
        "#if 1\n__attribute__((aligned(16)))\n#endif\n"
        "typedef struct { int x; } TdPp;\n"
        "struct __attribute__((aligned(MY_AL))) S_MsvcAgg { int x; } g_sm;\n",
        "void f_pp_post1(void)\n#if 1\n__attribute__((noreturn))\n#endif\n;\n"
        "void f_pp_post2(void)\n#if 1\n__attribute__((noinline))\n#endif\n;\n"
        "void f_pp_post3(void)\n#if 1\n__attribute__((always_inline))\n#endif\n"
        "{}\n"
        "void f_pp_post4(void)\n#if 1\n__attribute__((deprecated))\n#endif\n"
        ";\n"
        "__attribute__((noreturn))\n#if 1\n#endif\nvoid f_pp_pre1(void);\n"
        "__attribute__((noinline))\n#if 1\n#endif\nvoid f_pp_pre2(void);\n"
        "__attribute__((deprecated))\n#if 1\n#endif\nvoid f_pp_pre3(void);\n",
        "__attribute__((always_inline)) int (*g_ai_fp)(void);\n"
        "__attribute__((always_inline)) struct S_ai { int x; };\n"
        "#if 1\n__attribute__((always_inline))\n#endif\nint g_ai_pp;\n"
        "static __extension__ __attribute__((always_inline)) "
        "void f_ai13(void) {}\n",
        "__attribute__((always_inline)) int g_ai_eof"};

    for (si = 0; si < sizeof(k_msvc_cov) / sizeof(k_msvc_cov[0]); si++) {
      rc = cdd_cst_parse(az_span_create_from_str(k_msvc_cov[si]), &tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg_msvc;
      rc = gnu_standardize_types_ctx(tree, &gctx);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }

    /* Second pass on _Pragma("pack()") so PREPROC_PRAGMA has start[0] == '\n'
     */
    rc = cdd_cst_parse(az_span_create_from_str("_Pragma(\"pack()\")\n"), &tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg_msvc;
    rc = gnu_standardize_types_ctx(tree, &gctx);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    rc = gnu_standardize_types_ctx(tree, &gctx);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
  }

  /* 3. ISO C99 and Default C11 branches */
  {
    rc = cdd_cst_parse(
        az_span_create_from_str("int g_c99_al __attribute__((aligned(16)));\n"),
        &tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg_c99;
    rc = gnu_standardize_types_ctx(tree, &gctx);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;

    rc = cdd_cst_parse(
        az_span_create_from_str(
            "__declspec(__attribute__((aligned(16)))) int g_ds_c11;\n"
            "struct __attribute__((aligned(16))) SAlTagOnly { int x; };\n"
            "typedef void (*fn_ptr_td_t)(void) __attribute__((noreturn));\n"
            "void f_pp_c11(void)\n#if 1\n__attribute__((noreturn))\n#endif\n;\n"
            "__attribute__((noreturn))\n#if 1\n#endif\nvoid f_pre_c11(void);\n"
            "int g_nr_var __attribute__((noreturn));\n"),
        &tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg_c11;
    rc = gnu_standardize_types_ctx(tree, &gctx);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
  }

  /* 4. Watcom C89 macro cleaning, declarator detection, substitution, and
        re-sync without sem_env */
  {
    static const char *const k_watcom_cov[] = {
        "#define M_FN(x) (x)\n#define TRAIL_BS \\",
        "#define M_FN(x) (x)\n#define TRAIL_BSCR \\\r",
        "#define M_FN(x) (x)\n#define M_UNESCEOF \"abc\\",
        "#define M_FN(x) (x)\n#define M_SCREOF \"a\\\r",
        "#define M_BSSP(x) \\ (x)\n"
        "#define M_BSCRX(x) \\\r(x)\n"
        "#define M_TABBS(x)\t\\\n(x)\n"
        "#define M_CH(x) ('a' + (x))\n"
        "#define M_UNSTR(x) \"abc\n"
        "#define M_SNL(x) \"a\\\nb\"\n"
        "#define M_SCRX(x) \"a\\\rb\"\n"
        "int g_ch = M_CH(1);\n",
        "#define M_DIVEOF(x) (x)/\n"
        "#define M_UNCBC(x) (x) /* unclosed\n"
        "#define M_STARBC(x) /* a * b */ (x)\n"
        "#define M_DIV(x) ((x) / 2)\n"
        "#define M_LCNL(x) // c \\\n(x)\n"
        "#define M_LCCR(x) (x) // c\r\n"
        "#define M_TRTAB(x) (x)\t\n"
        "int g_dv = M_DIV(4);\n",
        "#define M_EOFC(x) ((x) + 1)\nint g_eofc = M_EOFC(1)",
        "#define noinline __attribute__((noinline))\n"
        "#define M_PPA(x) (x)\n"
        "#define M_PREW(x) (x)\n"
        "#if 1\nvoid M_PPA(int x)\n#endif\n;\n"
        "void noinline M_PREW(int x);\n",
        "#define M1(x) (x)\n"
        "#define M2(x, y) ((x) + (y))\n"
        "void f_dcl(int a, int b, int c, int d) {\n"
        "  a * M1(\"s\"); a * M1('c'); a * M1(a + b); a * M1(a - b);\n"
        "  a * M1(a / b); a * M1(a = b); a * M1(b); a * M2(c * d, b);\n"
        "  (void)M2(1);\n"
        "}\n",
        "#define M_V11(x, ...) eleven_char(x, __VA_ARGS__)\n"
        "#define MV17(p0,p1,p2,p3,p4,p5,p6,p7,p8,p9,p10,p11,p12,p13,p14,p15,"
        "...) (p0)\n"
        "int eleven_char(int a, int b);\n"
        "int f_v17(void) {\n"
        "  return M_V11(1, 2) +\n"
        "         MV17(1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17);\n"
        "}\n",
        "#define F_UNESC(x) \"unclosed\\   \n"
        "#define F_CP_EMP(x) (x, ## )\n"
        "#define F_LPASTE(x) ## x\n"
        "#define F_STR_TAB(x_1) #\tx_1\n"
        "#define F_STR_NOID(x) (# + (x))\n"
        "int F_LPASTE(g_lp) = F_CP_EMP(1) + F_STR_NOID(2);\n"
        "void f_ue(void) { const char *s = F_STR_TAB('\\\\'); F_UNESC(1); "
        "(void)s; }\n",
        "#define F_CHAIN_SH(a, b) a\t##\tb\t#a\n"
        "#define F_ID_SH(a) (pfx #a)\n"
        "#define F_EMPTY_RHS(a) (a ## )\n"
        "void f_sh(void) {\n"
        "  const char *s1 = F_CHAIN_SH(p, q);\n"
        "  const char *s2 = F_ID_SH(hi);\n"
        "  int v = F_EMPTY_RHS(1);\n"
        "  (void)s1; (void)s2; (void)v;\n"
        "}\n",
        "#define M_17P(p0,p1,p2,p3,p4,p5,p6,p7,p8,p9,p10,p11,p12,p13,p14,p15,"
        "p16) 0\n"
        "#define M_LONGP(param_name_exceeding_forty_eight_bytes_limit_here_xx) "
        "0\n"
        "#define M_PTAB(a\t, b) ((a) + (b))\n"
        "#define M_BAD_P(, a) 0\n"
        "#define M_BADVAR(..., extra) 0\n"
        "#define M_COMSTR(a, b) f(a ## b, #a)\n"
        "#define M_EMPFN(x)\n",
        "#define M_UD1(x) (x)\n"
        "#define M_UD2(x) (x)\n"
        "#\n"
        "#undef   \n"
        "#undefX M_UD1\n"
        "#\tundef\tM_UD1\n"
        "#undef M_UD2A\n"
        "#undef M_UD2_\n"
        "#undef M_UD2 \n",
        "#define M_UNBAL(x) 0\n"
        "#define MV_CP2(a, b, ...) f_ub(a, ## __VA_ARGS__)\n"
        "#define M_CP0() f_ub(1, ## 2)\n"
        "#define M_CP2(a, b) f_ub(a, ## b)\n"
        "#define M_CP3(a, b, c) f_ub(a, ## c)\n"
        "int f_ub(int a, int b);\n"
        "void f_unb(void) {\n"
        "  int x = M_UNBAL(]);\n"
        "  MV_CP2(1, 2, 3);\n"
        "  M_CP0(1, 2);\n"
        "  M_CP2(1, 2, 3);\n"
        "  M_CP3(1, 2, 3);\n"
        "  (void)x;\n"
        "}\n",
        "#define M_BREOF(x) void x(void) {}\nM_BREOF(f_breof)",
        "#define M_BLK(x) void x(void) {}\nM_BLK(f_blk_nosem)\nint g_after;\n"};

    for (si = 0; si < sizeof(k_watcom_cov) / sizeof(k_watcom_cov[0]); si++) {
      rc = cdd_cst_parse(az_span_create_from_str(k_watcom_cov[si]), &tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg_watcom;
      rc = gnu_standardize_types_ctx(tree, &gctx);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }

    /* Unbalanced RBRACE at call_bd == 0 and inside macro arg (bd == 0) */
    {
      size_t ti;
      rc = cdd_cst_parse(
          az_span_create_from_str("int a;\n#define M_RBR(x) (x)\nint b;\n"
                                  "int c = M_RBR(@);\n"),
          &tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree->base_tokens->tokens[1].kind = CDD_TOKEN_RBRACE;
      tree->base_tokens->tokens[4].kind = CDD_TOKEN_RBRACE;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].length == 1 &&
            tree->base_tokens->tokens[ti].start[0] == '@') {
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RBRACE;
        }
      }
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg_watcom;
      /* M_RBR(@) expands @ into (@), so use M_ZERO(@) -> 0 for clean reparse */
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;

      rc = cdd_cst_parse(
          az_span_create_from_str("int a;\n#define M_Z(x) 0\nint b;\n"), &tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree->base_tokens->tokens[1].kind = CDD_TOKEN_RBRACE;
      tree->base_tokens->tokens[4].kind = CDD_TOKEN_RBRACE;
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg_watcom;
      rc = gnu_standardize_types_ctx(tree, &gctx);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;

      rc = cdd_cst_parse(
          az_span_create_from_str("#define M_Z(x) 0\nint c = M_Z(@);\n"),
          &tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].length == 1 &&
            tree->base_tokens->tokens[ti].start[0] == '@') {
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RBRACE;
        }
      }
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg_watcom;
      rc = gnu_standardize_types_ctx(tree, &gctx);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }

    /* Mutated token edges: w == 0, dt->length == 0, preproc length == 0 */
    {
      const uint8_t *orig_s1;
      size_t orig_l1;
      size_t orig_l2;
      size_t orig_lp;

      rc = cdd_cst_parse(az_span_create_from_str("#define M_A(x) (x)\n"
                                                 "#define M_B(x) (x)\n"
                                                 "#define M_C(x) (x)\n"
                                                 "#pragma foo\n"
                                                 "int g = M_A(1);\n"),
                         &tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      orig_s1 = tree->base_tokens->tokens[1].start;
      orig_l1 = tree->base_tokens->tokens[1].length;
      tree->base_tokens->tokens[1].start =
          (const uint8_t *)"\\\n#define M_B(x) (x)";
      tree->base_tokens->tokens[1].length = 20;
      orig_l2 = tree->base_tokens->tokens[2].length;
      tree->base_tokens->tokens[2].length = 0;
      orig_lp = tree->base_tokens->tokens[3].length;
      tree->base_tokens->tokens[3].length = 0;

      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg_watcom;
      rc = gnu_standardize_types_ctx(tree, &gctx);
      ASSERT_EQ(CDD_C_SUCCESS, rc);

      tree->base_tokens->tokens[1].start = orig_s1;
      tree->base_tokens->tokens[1].length = orig_l1;
      tree->base_tokens->tokens[2].length = orig_l2;
      tree->base_tokens->tokens[3].length = orig_lp;
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }

    /* Exact capacity-guard branches in gnu_sub_c89_macro_body */
    {
      char id400[404];
      char id362[366];
      char id365[369];
      char cap_src[8192];
      size_t pos = 0;

      memset(id400, 'x', 400);
      id400[400] = '\0';
      memset(id362, 'y', 362);
      id362[362] = '\0';
      memset(id365, 'z', 365);
      id365[365] = '\0';

      pos += (size_t)CDD_SNPRINTF(cap_src + pos, sizeof(cap_src) - pos,
                                  "#define MP_CP(a) a+a+a+a+a+, ## a\n"
                                  "#define MP_ST(a) a+a+a+a+a+## a\n"
                                  "#define MP_SH(a) a+a+a+a+a+#a\n"
                                  "#define MP_LH(a) a+a+a+a+a+a ## q\n"
                                  "#define MP_RH(a) a+a+a+a+a+q ## a\n"
                                  "#define MP_ID(a) a+a+a+a+a+a\n");
      pos += (size_t)CDD_SNPRINTF(
          cap_src + pos, sizeof(cap_src) - pos,
          "#define MV_CP(...) (__VA_ARGS__, __VA_ARGS__, __VA_ARGS__, "
          "__VA_ARGS__, __VA_ARGS__)\n"
          "#define MC_S(a) a+a+a+a+a+a+\"01234567890123456789\"\n"
          "#define MC_P1(a) a+a+a+a+a+a+## id_twenty_chars_long\n"
          "#define MC_ID(a) a+a+a+a+a+a+id_twenty_chars_long\n"
          "#define MC_LH(a) a+a+a+a+a+a+id_twenty_chars_long ## q\n"
          "#define MC_RH(a) a+a+a+a+a+a+q ## id_twenty_chars_long\n");
      pos +=
          (size_t)CDD_SNPRINTF(cap_src + pos, sizeof(cap_src) - pos,
                               "void f_cap(void) {\n"
                               "  MP_CP(%s);\n  MP_ST(%s);\n  MP_SH(%s);\n"
                               "  MP_LH(%s);\n  MP_RH(%s);\n  MP_ID(%s);\n"
                               "  MV_CP(%s + %s);\n"
                               "  MC_S(%s);\n  MC_P1(%s);\n  MC_ID(%s);\n"
                               "  MC_LH(%s);\n  MC_RH(%s);\n"
                               "}\n",
                               id400, id400, id400, id400, id400, id400, id400,
                               id400, id362, id362, id362, id365, id365);

      rc = cdd_cst_parse(az_span_create_from_str(cap_src), &tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg_watcom;
      rc = gnu_standardize_types_ctx(tree, &gctx);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }
  }

  PASS();
}

/**
 * @brief Covers remaining GCC 16 branches in `gnu_standardizer.c` and
 * `gnu_standardizer_ranges.c`.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_gcc16_fn_and_ranges_branches(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  static const char *const k_outer_a =
      "void outer_a(int a, int b) {\n"
      "  int cap = 1;\n"
      "  1 + f_num(0) {}\n"
      "  \"s\" + f_str(0) {}\n"
      "  'c' + f_chr(0) {}\n"
      "  int nf_dots(..., int x) { return x; }\n"
      "  int nf_anon(int, int) { return 0; }\n"
      "  double nf_dbl(void) { return 1.0; }\n"
      "  int nf_ch(char) { return cap; }\n"
      "  int nf_at(void) __attribute__((pure)) { return 0; }\n"
      "  int nf_nx(void) noexcept { return 0; }\n"
      "  (void)a; (void)b; (void)nf_ch('x');\n"
      "}\n";
  static const char *const k_outer_b =
      "void outer_b(int a, int b) {\n"
      "  M m1(a < b) {} M m2(a > b) {} M m3(a == b) {} M m4(a != b) {}\n"
      "  M m5(a + b) {} M m6(a - b) {} M m7(a / b) {} M m8(a : b) {}\n"
      "  M m9(\"s\") {} M m10('c') {} M m11(1) {} M m12(!a) {}\n"
      "}\n";

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_cst_parse(az_span_create_from_str("__extension__ (int){};"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_outer_a), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_outer_b), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_cst_parse(az_span_create_from_str(
                        "void outer_c(void) { int nf_tr(void) { return 0; } }"),
                    &tree));
  {
    cdd_cst_node_t *fn_out = tree->root->children[0].val.node;
    size_t bi;
    for (bi = 0; bi < fn_out->num_children; bi++) {
      if (fn_out->children[bi].kind == CDD_CST_CHILD_NODE &&
          fn_out->children[bi].val.node->kind == CDD_CST_BLOCK) {
        cdd_cst_node_t *blk = fn_out->children[bi].val.node;
        size_t ci;
        cdd_token_t *emp_tk = NULL;
        cdd_cst_node_t *syn_fn = NULL;
        cdd_cst_node_t *sub_u = NULL;
        cdd_token_t *tk_int = NULL;
        cdd_token_t *tk_id = NULL;
        cdd_token_t *tk_lp = NULL;

        for (ci = 0; ci < blk->num_children; ci++) {
          if (blk->children[ci].kind == CDD_CST_CHILD_NODE &&
              blk->children[ci].val.node->kind == CDD_CST_FUNCTION_DEFINITION) {
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_cst_create_token_len(tree, CDD_TOKEN_OTHER, "", 0,
                                               &emp_tk));
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(
                                         blk->children[ci].val.node, emp_tk));
            break;
          }
        }

        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_alloc_node(CDD_CST_FUNCTION_DEFINITION, &syn_fn));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &sub_u));
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_create_token(tree, CDD_TOKEN_KEYWORD_INT, "int", &tk_int));
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "sf_u", &tk_id));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_create_token(tree, CDD_TOKEN_LPAREN, "(", &tk_lp));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(syn_fn, tk_int));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(syn_fn, tk_id));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(syn_fn, tk_lp));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(syn_fn, sub_u));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(blk, syn_fn));
        break;
      }
    }
  }
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_fn(tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  PASS();
}

/**
 * @brief Covers remaining GCC 16 line and branch gaps in
 * `gnu_standardizer_expr.c`.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_gcc16_expr_branches(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  struct gnu_standardizer_ctx_t gctx;
  char id100[104];
  char ty165[172];
  char buf[2048];
  size_t i;

  memset(id100, 'z', 100);
  id100[100] = '\0';
  memset(ty165, 'T', 165);
  ty165[165] = '\0';
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  {
    size_t bp = 0;
    bp += (size_t)CDD_SNPRINTF(
        buf + bp, sizeof(buf) - bp,
        "typedef int ten_char_t; typedef int sev_c_t;\n"
        "struct S_FP { void (*fn)(void); };\n"
        "void *(*vfp)(int); int fn6chr(int); int fn4c(int); int f2(int);\n"
        "void f_vp(void *vp, short *sp, ten_char_t *tp10, sev_c_t *tp7,\n"
        "          struct S_FP fp_s, int x) {\n"
        "  (void)(sp + 1); (void)(tp10 + 1); (void)(tp7 + 1);\n");
    bp += (size_t)CDD_SNPRINTF(
        buf + bp, sizeof(buf) - bp,
        "  (void)(((volatile void *)vp) + 1); (void)(((restrict void "
        "*)vp)+1);\n"
        "  (void)(((__restrict void *)vp)+1); (void)(((__const void *)vp)+1);\n"
        "  (void)(tab_vp + 1); (void)(cstar_vp + 1); (void)(q_vp + 1);\n"
        "  (void)((fp_s).fn + 1); (void)((vfp((1))) + 1);\n"
        "  (void)(fn6chr(1) + 1); (void)(fn4c(1) + 1); (void)(f2(1) + 1);\n"
        "  switch (x) { case (int)-1: break; }\n"
        "  do (int)-1; while (0);\n"
        "  (void)((__extension__) + 1); (void)((undecl_ident) - 1);\n"
        "  (void)((%s) - 1);\n}\n",
        id100);
  }
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(buf), &tree));
  memset(&gctx, 0, sizeof(gctx));
  gctx.config = &cfg;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
  {
    cdd_cst_symbol_t *sym = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_scope_add_symbol(gctx.sem_env, "tab_vp",
                                       CDD_CST_SYMBOL_VARIABLE, NULL));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_scope_lookup_symbol(gctx.sem_env, "tab_vp",
                                          CDD_CST_SYMBOL_VARIABLE, &sym));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_symbol_set_type(sym, "void\t*"));

    sym = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_scope_add_symbol(gctx.sem_env, "cstar_vp",
                                       CDD_CST_SYMBOL_VARIABLE, NULL));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_scope_lookup_symbol(gctx.sem_env, "cstar_vp",
                                          CDD_CST_SYMBOL_VARIABLE, &sym));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_symbol_set_type(sym, "const *"));

    sym = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_scope_add_symbol(gctx.sem_env, "q_vp",
                                       CDD_CST_SYMBOL_VARIABLE, NULL));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_scope_lookup_symbol(gctx.sem_env, "q_vp",
                                          CDD_CST_SYMBOL_VARIABLE, &sym));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_symbol_set_type(
                  sym, "volatile restrict __restrict __const void *"));
  }
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &gctx));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("fp_unb ) + 1;"), &tree));
  memset(&gctx, 0, sizeof(gctx));
  gctx.config = &cfg;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
  {
    cdd_cst_symbol_t *sym = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_scope_add_symbol(gctx.sem_env, "fp_unb",
                                       CDD_CST_SYMBOL_VARIABLE, NULL));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_scope_lookup_symbol(gctx.sem_env, "fp_unb",
                                          CDD_CST_SYMBOL_VARIABLE, &sym));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_symbol_set_type(sym, "void (*)(void)"));
  }
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &gctx));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  {
    static const char *const k_tok0_cases[] = {
        "__extension__ (int)-1; void *vp;", "__extension__ -1; void *vp;",
        "void *vp; int x = (unk_t)-1;"};
    for (i = 0; i < sizeof(k_tok0_cases) / sizeof(k_tok0_cases[0]); i++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_tok0_cases[i]), &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      gctx.used_int128 = 1;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &gctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  {
    static const char *const k_elv_tail1 =
        "  uk(uk0() ?: (int * a ]; );\n"
        "  uk((void (*)(int))uk0() ?: 0);\n"
        "  uk((uk0() * b) ?: 1);\n"
        "  arr[0] = uk0() ?: 1;\n"
        "  static s_imp = uk0() ?: 0;\n"
        "  __extension__ char *p_ext = uk0() ?: 0;\n"
        "  double d_ev = uk0() ?: 0;\n"
        "  register char *p_reg = uk0() ?: 0;\n"
        "  unsigned u_ev = uk0() ?: 0;\n"
        "  auto char *p_aut = uk0() ?: 0;\n"
        "  struct S_Elv { int a; } *q_inl = uk0() ?: 0;\n";
    static const char *const k_elv_tail2 =
        "  uk(uk0() ?: arr[0]); uk(uk0() ?: (struct S_Elv){ 1 });\n"
        "  uk(uk0() ?: 1, 2); (void)(c ? uk0() ?: 1 : 2);\n"
        "  uk0() ?: ; uk(uk0() ?: 123); (uk0() ?: 1);\n"
        "  fn_9chars(uk0() ?: 1); freelocale(uk0() ?: 1);\n"
        "  fn_10chars(uk0() ?: 1); free(uk0() ?: 1); fn4c(uk0() ?: 1);\n"
        "  puts(uk0() ?: 1); strlen(uk0() ?: 1);\n"
        "  strcmp(uk0() ?: 1, \"a\"); fn6chr(uk0() ?: 1);\n"
        "  do { b = 1; } while (uk0() ?: 0);\n"
        "  (void)e_nt; (void)s_imp; (void)p_ext; (void)d_ev;\n"
        "  (void)p_reg; (void)u_ev; (void)p_aut; (void)q_inl;\n}\n";
    CDD_SNPRINTF(buf, sizeof(buf),
                 "long fn_long(void); int fn_null_ty(void);\n"
                 "void f_elv(int *arr, int b, int c) {\n"
                 "  int e_nt = fn_null_ty() ?: 1;\n"
                 "  uk(fn_long() == 0 ?: 1);\n"
                 "  uk(%s() ?: 1);\n"
                 "  %s x_lt = uk0() ?: 0;\n%s%s",
                 id100, ty165, k_elv_tail1, k_elv_tail2);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(buf), &tree));
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
    {
      cdd_cst_symbol_t *fsym = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_scope_lookup_symbol(gctx.sem_env, "fn_null_ty",
                                            CDD_CST_SYMBOL_FUNCTION, &fsym));
      C_CDD_FREE(fsym->type_str);
      fsym->type_str = NULL;
    }
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  {
    static const char *const k_elv_mini[] = {
        "{ uk0() ?: 1; }", "{ uk0() ?: a[0 }",
        "void f(void) { return (void)0 ); }"};
    for (i = 0; i < sizeof(k_elv_mini) / sizeof(k_elv_mini[0]); i++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_elv_mini[i]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr(tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_cst_parse(az_span_create_from_str("{ int x = uk0() ?: 1; }"), &tree));
  tree->base_tokens->tokens[0].kind = CDD_TOKEN_OTHER;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr(tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  {
    static const char *const k_void_fns[] = {
        "void g(void); void f_nx1(int a, noexcept) { return g(); }",
        "void g(void); void f_nx2 noexcept (void) { return g(); }",
        "void g(void); __extension__ (void) { return g(); }",
        "void g(void); () { return g(); }",
        "void g(void); void f1(void) __attribute__((pure)) { return g(); }",
        "void g(void); void fn_13_chars__(void) { return g(); }",
        "void g(void); void f2(void) __attribute((pure)) { return g(); }",
        "void g(void); void fn_11_chars(void) { return g(); }",
        "void g(void); void f_as1(void) __asm__(\"s\") { return g(); }",
        "void g(void); void fn_7chr(void) { return g(); }",
        "void g(void); void f_as2(void) asm(\"s\") { return g(); }",
        "void g(void); struct { int x; } (void) { return g(); }",
        "void g(void); void | f_pipe(void) { return g(); }"};
    for (i = 0; i < sizeof(k_void_fns) / sizeof(k_void_fns[0]); i++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_void_fns[i]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr(tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("int f(void) { return 1; }"),
                          &tree));
  tree->base_tokens->tokens[0].start = (const uint8_t *)"int~";
  tree->base_tokens->tokens[0].length = 4;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr(tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("return 1;"), &tree));
  tree->root->children[0].val.node->kind = CDD_CST_FUNCTION_DEFINITION;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr(tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("{ return 1; }"), &tree));
  {
    cdd_cst_node_t *blk = tree->root->children[0].val.node;
    cdd_cst_node_t *fn_wrap = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_alloc_node(CDD_CST_FUNCTION_DEFINITION, &fn_wrap));
    fn_wrap->parent = tree->root;
    tree->root->children[0].val.node = fn_wrap;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(fn_wrap, blk));
  }
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr(tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  {
    static const char *const k_c89_align[] = {
        "__alignof__",
        "int x = __alignof__ y;",
        "int x = __alignof__(int",
        "int x = __alignof__((int));",
        "int x = __alignof__();",
        "int g_first = (int)__alignof__(int);",
        "int f(int x) { return (int)__alignof__(x); }",
        "enum E x = (int)__alignof__(int);",
        "int g_arr = (int)__alignof__(int[4]);"};
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;
    for (i = 0; i < sizeof(k_c89_align) / sizeof(k_c89_align[0]); i++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_c89_align[i]), &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &gctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }
  PASS();
}

/**
 * @brief Exercises all remaining reachable statement-expression unrolling,
 * scalar declaration classification, final-expression type promotion, split
 * preprocessor/block continuation, and malformed/truncated boundary branches in
 * `gnu_standardizer_unroll.c`.
 *
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_unroll_100_branch_coverage(void) {
  static const char *const k_full_gnu_snips[] = {
      ("struct S { int x; };\n"
       "int fn2(int a, int b);\n"
       "int f_p(struct S *sp, int *arr, int a) {\n"
       "  int r = (a && ({ extern int ex_v; 1; })) +\n"
       "          (a && ({ int typedef td_v; 1; })) +\n"
       "          (a && ({ int ar[2]; 1; })) +\n"
       "          (a && ({ int u, w = 1; w; })) +\n"
       "          (a && ({ int x = fn2(arr[0], 1); sp->x + x; })) +\n"
       "          (a && ({ auto int ax = 1; ax; })) +\n"
       "          (a && ({ int ux; ux = 2; ux; }));\n"
       "  (void)(a ? ({ ; }) : ((void)0));\n"
       "  return r;\n"
       "}\n"),
      ("long g_first = ({ 42; });\n"
       "#if 1\n#endif\n"
       "long g_pp = ({ 42; });\n"
       "long f_cf1(int *arr, int a, int b, long c) {\n"
       "  long x; double d = ({ 1; }); unsigned long u = ({ 1; });\n"
       "  x = ({ 42; }); arr[0] = ({ 1; });\n"
       "  return ({ int long_var = 1; b; }) + ({ a != b; }) + ({ a && b; }) +\n"
       "         ({ a|b; }) + ({ a&+b; }) + ({ a == 0 ? c : x; }) +\n"
       "         (long)d + (long)u;\n"
       "}\n"),
      ("struct S { int x; };\n"
       "long f_cf2(struct S *sp) {\n"
       "  return ({ long lx = 1; sp->x + lx; }) +\n"
       "         ({ short s = 1; s + 1; }) + ({ char ch = 1; ch + 1; }) +\n"
       "         ({ signed char sc = 1; sc + 1; }) +\n"
       "         ({ unsigned char uc = 1; uc + 1; });\n"
       "}\n"),
      "__extension__ __extension__ __extension__ ({ 1; });\n",
      "int g_sc = 1 && ({ int a = 2; a; });\n",
      "((int)({ 1; }));\n",
      "if (({ 1; })) {}\n",
      "{ int a = 1; if (a && ({ int x = 1; x; })) a = 2; }\n",
      ("#define MAP_IDENT_13X(...) __VA_ARGS__\n"
       "int foo(int x); void side_fx(void);\n"
       "int f_e1(int *arr, int a, int b) {\n"
       "  int var_len_13_id = 1;\n"
       "  (\n{ side_fx(); });\n"
       "  { if (a && ({ int x = 1; x; })) return 1; }\n"
       "  return arr[({ int i = 0; i; })] + foo(({ 1; })) +\n"
       "         (a&b + ({ 1; })) + (a|b + ({ 1; })) +\n"
       "         ({ 1; }) + MAP_IDENT_13X({ 2 }) +\n"
       "         (a && ({ ({ 1; }); })) +\n"
       "         (a && ({ MAP_IDENT_13X({ 1 }); })) +\n"
       "         (a && ({ var_len_13_id + 1; }));\n"
       "}\n"),
      ("int f_e2(int s) {\n"
       "  __label__ l0;\n"
       "  int x = ({ 1; }) + ({ int r = 2; if (s) r = 3; r; });\n"
       "#if 1\n"
       "  int y = 0;\n"
       "#endif\n"
       "  int z = ({ 1; }) + ({ int r = 2; if (s) r = 3; r; });\n"
       "  switch (s) {\n"
       "  case 1:\n"
       "    __label__ l1;\n"
       "    x += ({ 1; }) + ({ int r = 2; if (s) r = 3; r; });\n"
       "  l1: break;\n"
       "  }\n"
       "l0: return x + y + z;\n"
       "}\n"),
      ("int f_e3(int a) {\n"
       "  int r1 = a && ({ { a++; } a; });\n"
       "  int r2 = a && ({ ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; 1; });\n"
       "  int r3 = ({ ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; ; "
       "; ; ; ; ; 1; });\n"
       "  int r4 = ({ int v0=1; int v1=1; int v2=1; int v3=1; int v4=1;\n"
       "              int v5=1; int v6=1; int v7=1; int v8=1; int v9=1;\n"
       "              int v10=1; int v11=1; int v12=1; int v13=1; int v14=1;\n"
       "              int v15=1; int v16=1; v16; });\n"
       "  return r1 + r2 + r3 + r4;\n"
       "}\n"),
      ("int f_knr(a)\n"
       "int a;\n"
       "{\n"
       "#ifdef FOO\n"
       "  if (a && ({ int x = 1; x; })) return 1;\n"
       "  ({ if (a) a++; });\n"
       "#endif\n"
       "  while (({ if (a) a--; })) {}\n"
       "  while (({ int r = 0; if (a) r = 1; r; })) { { a--; } }\n"
       "  return 0;\n"
       "}\n"
       "void f_wb(int a, int *arr) {\n"
       "  while (({ int r = 0; if (a) r = 1; r; })) arr[a--] = 1;\n"
       "}\n"),
      ("#ifdef FOO\n"
       "int f_sb(int a) {\n"
       "#else\n"
       "int f_sb(int a) {\n"
       "#endif\n"
       "  if (a && ({ int x = 1; x; })) a++;\n"
       "  int y = ({ int r = 0; if (a) r = 1; r; }) + 1;\n"
       "  return y;\n"
       "}\n"),
      "void f_m1(void) { ({ int x = 1 ), y = 2; }); }\n",
      "void f_m2(void) { ({ int = 1; }); ({ int x = ; 1; }); }\n",
      "void f_m3(void) { ({ () + 1 + 2; }); }\n",
      "void f_m4(void) { ({ [ 1 ; }); ({ int a = 1; a }); }\n",
      "void f_m5(void) { while (({ 1; }); ) {} }\n",
      ("void f_wiped_if(int a) { if (__extension__ a) ({ int r = 0; if (a) "
       "r = 1; r; }); }\n"),
      "void f_m6(int a) { while (({ int r = 0; if (a) r = 1; r; })) a-- ) ; "
      "}\n",
      ("void f_m7(int a) { if (a) {} else noexcept + ({ int r = 0; if (a) r = "
       "1; r; }); }\n"),
      ("void f_m8(int a) { if (a) {} else if ) (({ int r = 0; if (a) r = 1; r; "
       "})) a = 1; }\n"),
      ("void f_m9(int a) { if (a) {} else if (({ int r = 0; if (a) r = 1; r; "
       "})) a = 1; else if a = 2; }\n")};
  static const struct {
    const char *src;
    size_t cut;
  } k_trunc_unroll_snips[] = {
      {"#ifdef FOO\nvoid f_t1(int a) {\n#else\nvoid f_t1(int a) {\n#endif\n"
       "while (({ 1; })) {}\n}\n",
       4},
      {"#ifdef FOO\nvoid f_t2(int a) {\n#else\nvoid f_t2(int a) {\n#endif\n"
       "do {} while (({ 1; }));\n}\n",
       2},
      {"#ifdef FOO\nvoid f_t3(int a) {\n#else\nvoid f_t3(int a) {\n#endif\n"
       "for (; ({ 1; });) {}\n}\n",
       5},
      {"#ifdef FOO\nvoid f_t4(int a) {\n#else\nvoid f_t4(int a) {\n#endif\n"
       "int x = ({ 1; }) + (1);\n}\n",
       4},
      {"#ifdef FOO\nvoid f_t5(int a) {\n#else\nvoid f_t5(int a) {\n#endif\n"
       "({ int r = 0; if (a) r = 1; r; });\n}\n",
       2},
      {"#ifdef FOO\nvoid f_t6(int a) {\n#else\nvoid f_t6(int a) {\n#endif\n"
       "if (a) {} else if (({ int r = 0; if (a) r = 1; r; })) a = 1; "
       "else if (a) {}\n}\n",
       4},
      {"#ifdef FOO\nvoid f_t7(int a) {\n#else\nvoid f_t7(int a) {\n#endif\n"
       "if (a) {} else if (({ int r = 0; if (a) r = 1; r; })) a = 1;\n}\n",
       1}};
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char id125[128];
  char v65[68];
  char ty162[168];
  char dyn_buf[512];
  size_t i;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.msvc_ver = 1930;

  for (i = 0; i < sizeof(k_full_gnu_snips) / sizeof(k_full_gnu_snips[0]); i++) {
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(k_full_gnu_snips[i]), &tree));
    ASSERT(tree != NULL);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* Unmatched '(' inside final statement of ({ ... ; }) for L579 & L590 */
  {
    size_t ti;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "void f_m3u(int a) { ({ @ int a + 1 ] ; }); }\n"),
                      &tree));
    for (ti = 0; ti < tree->base_tokens->size; ti++) {
      if (tree->base_tokens->tokens[ti].length == 1 &&
          tree->base_tokens->tokens[ti].start[0] == '@') {
        tree->base_tokens->tokens[ti].kind = CDD_TOKEN_LPAREN;
        tree->base_tokens->tokens[ti].start = (const uint8_t *)"(";
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  for (i = 0;
       i < sizeof(k_trunc_unroll_snips) / sizeof(k_trunc_unroll_snips[0]);
       i++) {
    size_t cut = k_trunc_unroll_snips[i].cut;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(k_trunc_unroll_snips[i].src), &tree));
    ASSERT(tree != NULL && tree->base_tokens->size > cut);
    tree->base_tokens->size -= cut;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
    tree->base_tokens->size += cut;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  memset(id125, 'a', 125);
  id125[125] = '\0';
  memset(v65, 'v', 65);
  v65[65] = '\0';
  CDD_SNPRINTF(dyn_buf, sizeof(dyn_buf),
               "int f_lg(int b) { int %s = 1; return ({ %s * b; ({ int %s = 1; "
               "1; }); }); }\n",
               id125, id125, v65);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(dyn_buf), &tree));
  ASSERT(tree != NULL);
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "int f_ns(int a, int b) { __auto_type x = ({ "
                              "1; }); return x + ({ a * b; }); }\n"
                              "long f_cf_ns(int a) {\n"
                              "  int ap = a && ({ __attribute__((unused)) "
                              "int x = 1; x; });\n"
                              "  return ap + ({ short s = 1; s + 1; }) +\n"
                              "         ({ char ch = 1; ch + 1; }) +\n"
                              "         ({ signed char sc = 1; sc + 1; }) +\n"
                              "         ({ unsigned char uc = 1; uc + 1; "
                              "});\n}\n"),
                          &tree));
  ASSERT(tree != NULL);
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Split-brace TU-level statements with current_depth > 0 */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "int g_d; if (a && ({ int x = 1; x; })) a++; "
                              "int y = ({ int r = 0; if (a) r = 1; r; }) + 1;"),
                          &tree));
  tree->base_tokens->tokens[0].kind = CDD_TOKEN_LBRACE;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "int g_d; ({ int r = 0; if (a) r = 1; r; });"),
                          &tree));
  tree->base_tokens->tokens[0].kind = CDD_TOKEN_LBRACE;
  tree->base_tokens->size -= 1;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
  tree->base_tokens->size += 1;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(ty162, 't', 162);
  ty162[162] = '\0';
  CDD_SNPRINTF(dyn_buf, sizeof(dyn_buf),
               "void f_ov(void) { %s x = ({ 1; }); }\n", ty162);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(dyn_buf), &tree));
  ASSERT(tree != NULL);
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str("void f_tw(int a) { while (({ int r = "
                                        "0; if (a) r = 1; r; })) { a--; } }\n"),
                &tree));
  ASSERT(tree != NULL);
  tree->base_tokens->size -= 2;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
  tree->base_tokens->size += 2;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str("void f_te(int a) { if (a) {} else if "
                                        "(({ int r = 0; if (a) r = 1; r; })) { "
                                        "a = 1; } }\n"),
                &tree));
  ASSERT(tree != NULL);
  tree->base_tokens->size -= 2;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
  tree->base_tokens->size += 2;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Final 11 GCC 16 branch edges across expr, types, and unroll */
  {
    cdd_transform_config_t c89_cfg;
    cdd_transform_config_t msvc_cfg;
    size_t ci;
    cdd_cst_node_t *fn_n;
    cdd_cst_node_t *dummy_n;

    /* 1. expr.c:744 & 749: child node immediately preceding `(` in void fn */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f_vn(void) { return (void)1; }\n"),
                            &tree));
    fn_n = tree->root->children[0].val.node;
    for (ci = 0; ci < fn_n->num_children; ci++) {
      if (fn_n->children[ci].kind == CDD_CST_CHILD_TOKEN &&
          fn_n->children[ci].val.token->kind == CDD_TOKEN_LPAREN) {
        break;
      }
    }
    ASSERT(ci < fn_n->num_children);
    dummy_n = (cdd_cst_node_t *)calloc(1, sizeof(cdd_cst_node_t));
    ASSERT(dummy_n != NULL);
    dummy_n->kind = CDD_CST_UNKNOWN;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_insert_child_node_at(fn_n, ci, dummy_n));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* 2. expr.c:1288: child node preceding `lhs_start` in Elvis statement */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "void f_el(int c, int a, int b) { int x = 0; "
                          "if (c) { x = 1; } else x = a ?: b; (void)x; }\n"),
                      &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f_el2(int a, int b) { int x; x = a ?: b; "
                                "(void)x; }\n"),
                            &tree));
    {
      cdd_cst_node_t *blk_n = NULL;
      fn_n = tree->root->children[0].val.node;
      for (ci = 0; ci < fn_n->num_children; ci++) {
        if (fn_n->children[ci].kind == CDD_CST_CHILD_NODE &&
            fn_n->children[ci].val.node->kind == CDD_CST_BLOCK) {
          blk_n = fn_n->children[ci].val.node;
          break;
        }
      }
      ASSERT(blk_n != NULL && blk_n->num_children >= 3 &&
             blk_n->children[2].kind == CDD_CST_CHILD_NODE);
      dummy_n = (cdd_cst_node_t *)calloc(1, sizeof(cdd_cst_node_t));
      ASSERT(dummy_n != NULL);
      dummy_n->kind = CDD_CST_UNKNOWN;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_insert_child_node_at(
                                   blk_n->children[2].val.node, 0, dummy_n));
    }
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* 3. types.c:1834 (`#undef` with trailing non-ident chars) & 1891
       (variadic macro with `, ##` and named parameter) under ISO C89 */
    memset(&c89_cfg, 0, sizeof(c89_cfg));
    c89_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    c89_cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(
                      "#define VLOG_CP(fmt, ...) printf(fmt, ## __VA_ARGS__)\n"
                      "void f_v1(void) { VLOG_CP(\"%d\", 1, 2); }\n"
                      "#undef VLOG_CP /* end */\n"
                      "void f_v2(void) {}\n"),
                  &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &c89_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* 4. types.c:3215, 3229, 3250, 3348: `emit_in_place_before_pp` on non-fn */
    memset(&msvc_cfg, 0, sizeof(msvc_cfg));
    msvc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "__attribute__((noreturn))\n#ifdef FOO\n#endif\n"
                          "int g_pp_nr;\n"
                          "__attribute__((noinline))\n#ifdef FOO\n#endif\n"
                          "int g_pp_ni;\n"
                          "__attribute__((deprecated))\n#ifdef FOO\n"
                          "#endif\nint g_pp_dp;\n"),
                      &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &msvc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "__attribute__((noreturn))\n#ifdef FOO\n#endif\n"
                          "int g_pp_nr_c11;\n"),
                      &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* 5. unroll.c:1460 (13-char non-attribute token inside pure-inline
       candidate) & 1929 (zero-length wiped token inside `if (...)`) */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(
            az_span_create_from_str(
                "void f_u13(int a) {\n"
                "  int r = a && ({ int my_var_13char = 1; my_var_13char; });\n"
                "  if (__extension__ a) r = ({ int t = 1; t + 2; });\n"
                "  (void)r;\n}\n"),
            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* 6. expr.c:786/791 (`return g_v();` in void fn with node child before
       `(`), expr.c:1331 (side-effecting Elvis `g_se() ?: b` with node child in
       stmt), types.c:2031 (variadic `, ##` with named param in
       `gnu_expand_c89_macros`), and unroll.c:2154-2155
       (`unroll_scan_substmt_end` step-fail in `while`) */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void g_v(void);\n"
                                "void f_vn2(void) { return g_v(); }\n"),
                            &tree));
    fn_n = tree->root->children[1].val.node;
    for (ci = 0; ci < fn_n->num_children; ci++) {
      if (fn_n->children[ci].kind == CDD_CST_CHILD_TOKEN &&
          fn_n->children[ci].val.token->kind == CDD_TOKEN_LPAREN) {
        break;
      }
    }
    ASSERT(ci < fn_n->num_children);
    dummy_n = (cdd_cst_node_t *)calloc(1, sizeof(cdd_cst_node_t));
    ASSERT(dummy_n != NULL);
    dummy_n->kind = CDD_CST_UNKNOWN;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_insert_child_node_at(fn_n, ci, dummy_n));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "int g_se(void);\n"
                                "void f_el_se(int c, int b) { int x = 0; "
                                "if (c) { x = 1; } else x = g_se() ?: b; "
                                "(void)x; }\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "int g_se(void);\n"
                          "void f_el_se2(int b) { int x; x = g_se() ?: b; "
                          "(void)x; }\n"),
                      &tree));
    {
      cdd_cst_node_t *blk_n = NULL;
      fn_n = tree->root->children[1].val.node;
      for (ci = 0; ci < fn_n->num_children; ci++) {
        if (fn_n->children[ci].kind == CDD_CST_CHILD_NODE &&
            fn_n->children[ci].val.node->kind == CDD_CST_BLOCK) {
          blk_n = fn_n->children[ci].val.node;
          break;
        }
      }
      ASSERT(blk_n != NULL && blk_n->num_children >= 3 &&
             blk_n->children[2].kind == CDD_CST_CHILD_NODE);
      dummy_n = (cdd_cst_node_t *)calloc(1, sizeof(cdd_cst_node_t));
      ASSERT(dummy_n != NULL);
      dummy_n->kind = CDD_CST_UNKNOWN;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_insert_child_node_at(
                                   blk_n->children[2].val.node, 0, dummy_n));
    }
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(
            az_span_create_from_str(
                "#if UNDEF_GUARD_XYZ\n"
                "#define VLOG_CP2(fmt, ...) printf(fmt, ## fmt, __VA_ARGS__)\n"
                "#endif\n"
                "void f_vcp2(void) { VLOG_CP2(\"%d\", 1, 2); }\n"),
            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &c89_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "struct UnrKwS { int v; };\n"
                                "void f_unr_kw(struct UnrKwS sv) {\n"
                                "  struct UnrKwS a = ({ while (0) {} sv; });\n"
                                "  __int128 b = ({ while (0) {} 0; });\n"
                                "  typeof int c = ({ while (0) {} 0; });\n"
                                "  __auto_type d = ({ while (0) {} 0; });\n"
                                "  (void)a; (void)b; (void)c; (void)d;\n"
                                "}\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll_ctx(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    {
      int wh_step;
      for (wh_step = 1; wh_step < 300; wh_step++) {
        cdd_c_error_t wh_rc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str(
                    "void f_wh_se(int c) { int x = 0; "
                    "while (c) x = ({ int t = 1; t + 2; }); (void)x; }\n"),
                &tree));
        CDD_STEP_FAIL_BEGIN(wh_step);
        wh_rc = gnu_standardize_unroll(tree, &cfg);
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (wh_rc == CDD_C_SUCCESS)
          break;
      }
      for (wh_step = 1; wh_step < 150; wh_step++) {
        cdd_c_error_t wh_rc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "void f_cg_sf(void) { void *p = &&L; goto *p; L: "
                              "return; }\n"),
                          &tree));
        CDD_STEP_FAIL_BEGIN(wh_step);
        wh_rc = gnu_standardize_unroll(tree, &cfg);
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (wh_rc == CDD_C_SUCCESS)
          break;
      }
    }

    {
      int nr_p;
      for (nr_p = 0; nr_p < 2; nr_p++) {
        cdd_transform_config_t nr_cfg;
        memset(&nr_cfg, 0, sizeof(nr_cfg));
        nr_cfg.target_profile = (nr_p == 0) ? CDD_TARGET_PROFILE_MSVC_MODERN
                                            : CDD_TARGET_PROFILE_ISO_C89;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "#define EMPTY_LONG_UNREACH_MACRO_NAME_PAD\n"
                              "__attribute__((noreturn)) void die4_fn(void);\n"
                              "int f_nr4_cov(int c) {\n"
                              "  int x123 = 0;\n"
                              "  if (c) { die4_fn(); x123 = 1; }\n"
                              "  return x123;\n"
                              "}\n"),
                          &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &nr_cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }

    /* Multi-declarator __attribute__((deprecated)) (Redis redismodule.h) */
    {
      static const char k_mdep[] =
          "typedef struct { int id; int v; } RmEv;\n"
          "int mk_ev_id(int a, int b);\n"
          "void fn_dep_param(int a, __attribute__((deprecated)) int b);\n"
          "static const RmEv\n"
          "  Ev_Swap = { 1, 1 },\n"
          "  __attribute__((deprecated))\n"
          "  Ev_ReplBackup = { 2, 1 },\n"
          "  Ev_Key = { 3, 1 };\n"
          "int g_md0 = mk_ev_id(1, 2), * __attribute__((deprecated)) g_mdp = "
          "0, g_md_post __attribute__((deprecated)) = 4;\n"
          "int g_md_noid = 1, __attribute__((deprecated));\n";
      static const char k_mdep_eof[] =
          "int g_eof_a = 1, __attribute__((deprecated)) g_eof_b";
      cdd_transform_config_t md_cfg;
      char *md_out = NULL;
      int af_i;
      memset(&md_cfg, 0, sizeof(md_cfg));
      md_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_mdep), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &md_cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &md_out));
      ASSERT(strstr(md_out, "}__declspec") == NULL);
      ASSERT(strstr(md_out, "#pragma deprecated(Ev_ReplBackup)") != NULL);
      ASSERT(strstr(md_out, "#pragma deprecated(g_mdp)") != NULL);
      ASSERT(strstr(md_out, "#pragma deprecated(g_md_post)") != NULL);
      free(md_out);
      md_out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_mdep_eof), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &md_cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      /* Unbalanced '}' and ')' before ',' in multi-declarator scan */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "int g_ub0 @ # , __attribute__((deprecated)) g_ub1;\n"),
                    &tree));
      {
        size_t ti;
        for (ti = 0; ti < tree->base_tokens->size; ti++) {
          if (tree->base_tokens->tokens[ti].length == 1 &&
              tree->base_tokens->tokens[ti].start[0] == '@') {
            tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RBRACE;
          } else if (tree->base_tokens->tokens[ti].length == 1 &&
                     tree->base_tokens->tokens[ti].start[0] == '#') {
            tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RPAREN;
          }
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &md_cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      for (af_i = 1; af_i <= 60; af_i++) {
        cdd_c_error_t af_rc;
        int rem;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "int g_af0 = 1, __attribute__((deprecated)) "
                              "g_af1;\n"),
                          &tree));
        g_cdd_alloc_fail = af_i;
        af_rc = cdd_transform_gnu(tree, &md_cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (af_rc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }

  PASS();
}

/**
 * @brief Executes the transformer_gnu_standardizer_internals_coverage_suite
 * test suite.
 */
SUITE(transformer_gnu_standardizer_internals_coverage_suite) {
  RUN_TEST(test_gnu_standardizer_reach_100_percent_coverage);
  RUN_TEST(test_gnu_standardizer_all_grammar_branches);
  RUN_TEST(test_gnu_standardizer_final_branches);
  RUN_TEST(test_gnu_standardizer_ranges_and_fn_edges);
  RUN_TEST(test_gnu_standardizer_builtins_and_unroll_edges);
  RUN_TEST(test_gnu_standardizer_builtins_unroll_complete);
  RUN_TEST(test_gnu_standardizer_expr_complete);
  RUN_TEST(test_gnu_standardizer_types_complete);
  RUN_TEST(test_gnu_standardizer_percolation_sweeps);
  RUN_TEST(test_gnu_standardizer_c2_reproducer_branches_and_oom);
  RUN_TEST(test_gnu_standardizer_types_gcc16_branch_coverage);
  RUN_TEST(test_gnu_standardizer_gcc16_fn_and_ranges_branches);
  RUN_TEST(test_gnu_standardizer_gcc16_builtins_branches);
  RUN_TEST(test_gnu_standardizer_gcc16_helpers_branches);
  RUN_TEST(test_gnu_standardizer_gcc16_expr_branches);
  RUN_TEST(test_gnu_standardizer_unroll_100_branch_coverage);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_GNU_STANDARDIZER_INTERNALS_COV_GCC16_H */
