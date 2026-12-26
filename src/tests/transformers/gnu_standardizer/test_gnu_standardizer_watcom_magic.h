/**
 * @file test_gnu_standardizer_watcom_magic.h
 * @brief Unit tests for GNU standardizer Watcom macros, magic identifiers,
 * wave-02, and alignment/Elvis lowering.
 */

#ifndef TEST_CDD_TRANSFORM_GNU_STANDARDIZER_WATCOM_MAGIC_H
#define TEST_CDD_TRANSFORM_GNU_STANDARDIZER_WATCOM_MAGIC_H

/* clang-format off */
#include "transformers/gnu_standardizer/test_gnu_standardizer_int128_vptr.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Unit test for Watcom macro expansion, `##` pasting, prototype skip,
 * and `__func__` pooled-token variadic expansion without UB pointer math.
 *
 * @return Greatest test result.
 */
TEST test_gnu_watcom_macros_and_magic_func(void) {
  cdd_transform_config_t cfg;
  char *out = NULL;
  cdd_c_error_t rc;
  const char *s1;
  const char *s2;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  cfg.target_c89 = 1;

  /* 1a: Variadic macro with pooled __func__ replacement */
  s1 = "#define cant_happen(format, ...) r_fatal(format, __VA_ARGS__)\n"
       "void r_fatal(const char *fmt, ...);\n"
       "void f(void) {\n"
       "  cant_happen(\"%s\", __func__);\n"
       "  cant_happen(\"%s %d\", __func__, 7);\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "r_fatal(\"%s\", \"f\")") != NULL);
  ASSERT(strstr(out, "r_fatal(\"%s %d\", \"f\", 7)") != NULL);
  ASSERT(strstr(out, "cant_happen(\"%s\"") == NULL);
  free(out);

  /* 1b: Multi-arg substitution ZVINIT & INC */
  s1 = "#define ZVINIT(flags, num, ptr) {(flags), (double)(num), {(ptr)}}\n"
       "#define INC(idx, inc) ((idx) = ((idx) + (inc)) & 0xff)\n"
       "struct zvalue { int f; double n; struct { void *p; } u; };\n"
       "static struct zvalue u = ZVINIT(0, 0.0, 0);\n"
       "void g(int x, int step) { INC(x, step); }\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "{(0), (double)(0.0), {(0)}}") != NULL);
  ASSERT(strstr(out, "((x) = ((x) + (step)) & 0xff)") != NULL);
  ASSERT(strstr(out, "struct zvalue") != NULL);
  ASSERT(strstr(strstr(out, "struct zvalue"), "(num)") == NULL);
  ASSERT(strstr(strstr(out, "struct zvalue"), "(ptr)") == NULL);
  ASSERT(strstr(strstr(out, "struct zvalue"), "(inc)") == NULL);
  free(out);

  /* 1b: ## token pasting and # stringification */
  s1 = "#define ALLOC(name) (act_##name*)alloc(sizeof(act_##name))\n"
       "#define STR(x) #x\n"
       "typedef struct { int v; } act_foo;\n"
       "void *alloc(unsigned long n);\n"
       "void *h(const char **sp) {\n"
       "  *sp = STR(hi \"there\");\n"
       "  return ALLOC(foo);\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "(act_foo*)alloc(sizeof(act_foo))") != NULL);
  ASSERT(strstr(out, "\"hi \\\"there\\\"\"") != NULL);
  free(out);

  /* 1b: Function prototype declarator must NEVER be macro-expanded */
  s1 = "#define pw_encrypt(clear, salt, cleanup) pw_encrypt(clear, salt)\n"
       "extern char *pw_encrypt(const char *clear, const char *salt, "
       "int cleanup);\n"
       "char *call_pw(const char *a, const char *b) {\n"
       "  return pw_encrypt(a, b, 1);\n"
       "}\n";
  s2 = "#undef pw_encrypt\n"
       "char *pw_encrypt(const char *clear, const char *salt, "
       "int cleanup) { return (char *)clear; }\n";
  rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "extern char *pw_encrypt(const char *clear, const char "
                     "*salt, int cleanup);") != NULL);
  ASSERT(strstr(out, "return pw_encrypt(a, b)") != NULL);
  ASSERT(strstr(out, "pw_encrypt(a, b, 1)") == NULL);
  free(out);

  /* 1b + 3: DECODER(et_type, MAP({{...}})) followed by file-scope typedef */
  s1 = "#define MAP(...) __VA_ARGS__\n"
       "#define DECODER(name, values) \\\n"
       "  /* keep */ static char *name(int type) { \\\n"
       "    struct {int v; char *s;} a[] = values; return a[0].s; }\n"
       "DECODER(et_type, MAP({{0,\"NONE\"},\n{1,\"REL\"}}))\n"
       "typedef int (*FnPtr)(int, int);\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "static char *et_type(int type)") != NULL);
  ASSERT(strstr(out, "{{0,\"NONE\"},") != NULL);
  ASSERT(strstr(out, "typedef int (*FnPtr)(int, int);") != NULL);
  ASSERT(strstr(out, "__cdd_stmt_expr") == NULL);
  free(out);

  PASS();
}

/**
 * @brief Covers Wave 02 C++ empty-method qualifiers, LLP64 `*l` builtin
 * promotion, multi-token `((void *)p)` arithmetic, 10+-digit decimal 64-bit
 * integer suffixes, and ternary Mode-1 braceless-`if` statement expressions.
 *
 * @return Greatest test result.
 */
TEST test_gnu_wave02_cxx_quals_builtins_vptr_s64_and_unroll(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  cdd_c_error_t rc;

  /* 1. C++ method qualifiers before empty `{}` in `gnu_standardizer_ranges.c`
   */
  {
    static const char *const k_rng_cases[] = {
        "const {}",
        "struct S { void f1() const & noexcept override final {} void f2() "
        "volatile && {} };\n"};
    size_t ri;
    for (ri = 0; ri < 2; ri++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_rng_cases[ri]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_ranges(tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, ri == 0 ? "{ 0 }" : "{}") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 1b. Pre-merged `((void *)p)` and `((const void *)p)` single tokens */
  {
    static const char k_pre_vp[] =
        "int f_pvp(char *p) { return (VP_TOK + 1) != (CVP_TOK + 2); }\n";
    size_t ti;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_pre_vp), &tree));
    for (ti = 0; ti < tree->base_tokens->size; ti++) {
      cdd_token_t *tk = &tree->base_tokens->tokens[ti];
      if (tk->length == 6 && memcmp(tk->start, "VP_TOK", 6) == 0) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  replace_token_with_text(tree, tk, CDD_TOKEN_OTHER,
                                          "((void *)p)", 11));
      } else if (tk->length == 7 && memcmp(tk->start, "CVP_TOK", 7) == 0) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  replace_token_with_text(tree, tk, CDD_TOKEN_OTHER,
                                          "((const void *)p)", 17));
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. LLP64 `__builtin_*l` 64-bit operand promotion + multi-token `((void
     *)p)`
        + 10+-digit decimal 64-bit literals + `#ifdef` macro skip */
  {
    const char *s1 = "#ifdef OPT_M\n"
                     "#define SKIP_SIMPLE(a) ((a) + 1)\n"
                     "#define KEEP_VAR(a, ...) fn_v(a, ##__VA_ARGS__)\n"
                     "#define KEEP_BR(a) { int _z = (a); (void)_z; }\n"
                     "#endif\n"
                     "#endif\n"
                     "typedef unsigned long long uint64_t;\n"
                     "typedef unsigned long long size_t;\n"
                     "typedef long long ptrdiff_t;\n"
                     "typedef long long intptr_t;\n"
                     "typedef long long off_t;\n"
                     "int fn_v(int a, ...);\n";
    const char *s2_a =
        "long long f_b64(long long ll_v, uint64_t u64_v, size_t sz_v,\n"
        "                ptrdiff_t pd_v, intptr_t ip_v, off_t off_v,\n"
        "                int i_v, char *p) {\n"
        "  void *v1 = ((void *)p) + 1;\n"
        "  const void *v2 = ((const void *)p) + 2;\n"
        "  long long k1 = 5000000000;\n"
        "  long long k2 = 2147483648;\n";
    const char *s2_b =
        "  long long k3 = 1000000000;\n"
        "  long long k4 = 1234567890L;\n"
        "  int b = __builtin_clzl(ll_v) + __builtin_ctzl(u64_v) +\n"
        "          __builtin_ffsl(off_v) + __builtin_popcountl(sz_v) +\n"
        "          __builtin_parityl(pd_v) + __builtin_clzl(ip_v) +\n"
        "          __builtin_clzl(i_v);\n"
        "  KEEP_VAR(1);\n"
        "  return k1 + k2 + k3 + k4 + b + (v1 != v2);\n"
        "}\n";
    char s2[1024];
    CDD_SNPRINTF(s2, sizeof(s2), "%s%s", s2_a, s2_b);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    ASSERT(strstr(out, "5000000000LL") != NULL);
    ASSERT(strstr(out, "2147483648LL") != NULL);
    ASSERT(strstr(out, "(char *)(((void *)p)) + (1)") != NULL);
    ASSERT(strstr(out, "(const char *)(((const void *)p)) + (2)") != NULL);
    free(out);
    out = NULL;

    /* Legacy `msvc_ver = 1300` -> `I64`, `msvc_ver = 0` `MSVC_LEGACY`, `WATCOM`
       + AWM, and `ISO_C89` (`gnu_expand_c89_macros`) */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.msvc_ver = 1300;
    rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    ASSERT(strstr(out, "5000000000I64") != NULL);
    free(out);
    out = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    free(out);
    out = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    free(out);
    out = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;
    rc = run_gnu_test_snippet(
        "#ifndef OPT_IFN\n#define SK_IFN(a) ((a) + 2)\n#endif\n", s2, &cfg,
        &out);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    free(out);
    out = NULL;

    rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    free(out);
    out = NULL;

#ifdef CDD_BUILD_TESTS
    {
      int fk;
      static const char k_b64_short[] =
          "typedef long long size_t;\n"
          "int fb(size_t s, char *p) {\n"
          "  long long k = 5000000000;\n"
          "  unsigned long long ku = 18446744073709551615;\n"
          "  void *v = ((void *)p) + 1;\n"
          "  return __builtin_clzl(s) + __builtin_ffsll(s) + (int)(k + ku) + "
          "(v != 0);\n"
          "}\n";
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.msvc_ver = 1920;
      for (fk = 1; fk <= 1500; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_b64_short), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        frc = cdd_transform_gnu(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 300; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_b64_short), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_gnu(tree, &cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
    }
#endif
  }

  /* 3. Ternary Mode-1 braceless-`if` statement expression, `#ifdef`-embedded
        `has_child_block == 0` statement expressions, and `const` type strip */
  {
    static const char k_tern_se[] =
        "int f_tern(int c, int *p) {\n"
        "  const int kc = 3;\n"
        "  int *const kp = p;\n"
        "  int r1 = ({ const int ic = kc; ic; });\n"
        "  int *r2 = ({ int * const ip = kp; ip; });\n"
        "  int r3 = 0\n"
        "#ifdef A\n"
        "  + ({ int pa = 1; pa; })\n"
        "#endif\n"
        "  ;\n"
        "  int r4 = 0\n"
        "#ifdef A\n"
        "  + ({ int pb = 1; while (0) {} pb; })\n"
        "#endif\n"
        "  ;\n"
        "  return c ? r1 + r3 + r4 + (r2 != 0) : ({ int a = 0; if (c) a = 5; "
        "if (c) a += 2; a; });\n"
        "}\n"
        "void f_vr(void) { return ({ while (0) {} }); }\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_tern_se), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "? (void)(") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

#ifdef CDD_BUILD_TESTS
    {
      int fk;
      for (fk = 1; fk <= 250; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_tern_se), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_gnu(tree, &cfg);
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
      for (fk = 1; fk <= 250; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_tern_se), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_gnu(tree, &cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
      for (fk = 1; fk <= 350; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_tern_se), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        frc = cdd_transform_gnu(tree, &cfg);
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
    }
#endif
  }

  /* 4. Conditional duplicate `#define` guard in `gnu_expand_c89_macros` */
  {
    static const char k_dup_def_a[] =
        "#define   \n"
        "# define x 1\n"
        "#\tdefine\tother_mac 2\n"
        "#define nest_msg2(...) ((void)0)\n"
        "#define nest_msg_x(...) ((void)0)\n"
        "#if TEST_DEBUG\n"
        "#define nest_msg(...) do { bad_depth++; } while (0)\n"
        "#define obj_dup(...) do { bad_obj++; } while (0)\n";
    static const char k_dup_def_b[] =
        "#define once_blk(...) do { ok_once++; } while (0)\n"
        "#else\n"
        "#define nest_msg(...) ((void)0)\n"
        "#define obj_dup\n"
        "#endif\n"
        "int f_dup_def(void) {\n"
        "  int ok_once = 0;\n"
        "  nest_msg(1);\n"
        "  once_blk(1);\n"
        "  return ok_once;\n"
        "}\n";
    char k_dup_def[640];
    CDD_SNPRINTF(k_dup_def, sizeof(k_dup_def), "%s%s", k_dup_def_a,
                 k_dup_def_b);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_dup_def), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "nest_msg(1);") != NULL);
    ASSERT(strstr(out, "do { ok_once++; } while (0);") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Unbalanced `{`/`}` and `(`/`)` macro bodies (FreeBSD `uname.c`
       `NATIVE_SYSCTL2_GET` + `NATIVE_SET` pattern) must not be expanded in
       isolation under Watcom/C89 */
    {
      static const char k_unbal_a[] =
          "#define LIT_DELIM(x) ((x) ? \"{\\\"(\" : (int)'}')\n"
          "#define UNBAL_RB(x) } (x)\n"
          "#define UNBAL_RP(x) ) (x)\n"
          "#define UNBAL_LP(x) ((x)\n"
          "#define NATIVE_GET(var) static void native_##var(void) { int m[] = "
          "{ 1 }; (void)m;\n";
      static const char k_unbal_b[] =
          "#define NATIVE_SET return; } struct __hack\n"
          "NATIVE_GET(sysname) {\n"
          "} NATIVE_SET;\n"
          "int f_unbal_chk(int v) { (void)LIT_DELIM(v); return 0; }\n"
          "#define UNCL_Q(x) \"abc\\";
      char k_unbal[640];
      CDD_SNPRINTF(k_unbal, sizeof(k_unbal), "%s%s", k_unbal_a, k_unbal_b);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_unbal), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "NATIVE_GET(sysname)") != NULL);
      ASSERT(strstr(out, "NATIVE_SET;") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 5. Builtins long edge-cases, fused const-void-ptr, unroll `*const`,
        computed-goto `&&label` boundary tokens, and `#ifdef` while-cond */
  {
    static const char k_gs_e1[] =
        "#define V_NL(f, a...) p(f, ##a)\n"
        "#ifdef C_MAC\n"
        "#define cp_m(a, b) fn_cp(a , ## b)\n"
        "#define blk_m(a) do { (void)(a); } while (0)\n"
        "#endif\n"
        "#define CVP_M(x) ((const void *)(x))\n"
        "void ) f_bad_rp(void) { return g(); }\n"
        "void ((*(*f_fp2(void))(int)))(int) { return 0; }\n";
    static const char k_gs_e2[] =
        "void (*f_ret_vfp(void))(void) { return 0; }\n"
        "void f_v_ret_br(void) { return { 1 }; return (); }\n"
        "int f_bclz(long x) {\n"
        "  void *fp = (void *)&__builtin_clzl;\n"
        "  long long n1 = 1000000000;\n"
        "  unsigned long long n2 = 10000000000000000000;\n"
        "  return __builtin_clzl() + __builtin_clzl(x, 1) + (fp != 0) + "
        "(int)(n1 + n2);\n"
        "}\n";
    static const char k_gs_e3[] =
        "int f_cgoto_ext(int c, int *arr, const char *p) {\n"
        "  void *tbl[2] = { &&L1, &&L2 };\n"
        "  int b = ('a' && c) + (\"s\" && c) + (arr[0] && c) + ((c) && 1);\n"
        "  int *const kpc = arr;\n"
        "  int *r_kpc = ({ int *const ic = kpc; ic; });\n"
        "  const void *cv = CVP_M(p) + 1;\n"
        "  if (c) L1: b++; else L2: b--;\n"
        "#ifdef CG_PP\n  L3: b++;\n#endif\n"
        "  goto *tbl[c & 1];\n"
        "  return b + (r_kpc != 0) + (cv != 0);\n"
        "}\n";
    static const char k_gs_e4[] =
        "int f_wh_pp(int n) {\n"
        "  int s = __extension__ ({ int e = 1; e; });\n"
        "  const int r1 = ({ while (0) {} undecl_f1(); });\n"
        "  int * const r2 = ({ while (0) {} undecl_f2(); });\n"
        "  int *const r3 = ({ while (0) {} undecl_f3(); });\n";
    static const char k_gs_e5[] =
        "#ifdef SP_BLK\n"
        "  if (1) {\n"
        "    s += ({ int a = 1; a; });\n"
        "    while (({ int k = n--; while (0) {} k; }) > 0) s++;\n"
        "#else\n"
        "  if (0) {\n"
        "#endif\n"
        "  }\n"
        "  if (n > 0) ({ int d = 1; while (0) {} s += d; })\n"
        "  if (n > 1) s += ({ int d2 = 1; while (0) {} d2; });\n"
        "  return s + r1 + (r2 != 0) + (r3 != 0);\n"
        "}\n";
    char gs_all[2200];
    char gs_45[900];
    CDD_SNPRINTF(gs_45, sizeof(gs_45), "%s%s", k_gs_e4, k_gs_e5);
    CDD_SNPRINTF(gs_all, sizeof(gs_all), "%s%s%s%s", k_gs_e1, k_gs_e2, k_gs_e3,
                 gs_45);

    /* NULL config run */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("#define V_NL(f, a...) p(f, ##a)\n"
                                          "long long g_nl = 5000000000;\n"),
                  &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Standard non-MSVC config on 10-digit literal */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_DEFAULT;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("long long g_st = 5000000000;\n"),
                      &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Watcom + MSVC runs on `gs_all` */
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(gs_all), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.msvc_ver = 1920;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(gs_all), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "static __attribute__((always_inline))\n"
                                "  inline int nl_ai_fn(void) { return 1; }\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "__forceinline") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Standalone fused `((const void *)` without `void *` token pair, and
       synthetic unclosed `__builtin_clzl(` */
    {
      size_t ti;
      cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(
                            "#define CVP_ONLY(x) ((const void *)(x))\n"
                            "const char *f_cvpo(const char *p) { "
                            "return (const char *)(CVP_ONLY(p) + 1); }\n"),
                        &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
      cfg.msvc_ver = 1920;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "int f_uclz(long x) { return __builtin_clzl(x); }\n"),
                    &tree));
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].length == 14 &&
            memcmp(tree->base_tokens->tokens[ti].start, "__builtin_clzl", 14) ==
                0) {
          tree->base_tokens->tokens[ti + 3].kind = CDD_TOKEN_SEMICOLON;
          break;
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str("__builtin_clzl"), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Split-brace `!has_child_block`, ternary `is_braceless_if` edge forms,
       LHS decl kinds, `#ifdef` stack overflow, and void-return delimiters */
    {
      static const char k_split_se[] =
          "int f_split_se(int x) {\n"
          "  int a = (0\n#ifdef F_SPL\n"
          "  + ({ __typeof__(int) t = 1; t + x; })\n"
          "  );\n"
          "  while (({ __typeof__(int) w = 1; if (a) a -= w; a > 0; })) a--;\n"
          "  if (x) ({ a + 1; });\n"
          "  ({ if (x) a = 2; a + 1; });\n"
          "  ({ });\n#endif\n"
          "  return a;\n}\n";
      static const char k_unr_ext_a[] =
          "#else\n#endif\n"
          "return 0;\n"
          "int unk_se_a(void); struct SGs unk_se_b(void);\n"
          "__int128 unk_se_c(void); int unk_se_d(void);\n"
          "struct SGs { int v; };\n"
          "void f_top_ve(void) { return (__typeof__(int))0, (void)0; }\n"
          "void MY_STAR_AT((int *)) f_at_st(void) {}\n"
          "void f_ve3(int *p) { return (void)p[0]; }\n"
          "void f_ve4(void) { return (void)(struct SGs){0}.v; }\n"
          "void f_ve5(void) { return rp_mut_tok; }\n"
          "int (*f_fp_ret(int a))(int *(*cb)(void)) { (void)a; return 0; }\n";
      static const char k_unr_ext_b1[] =
          "int f_unr_lhs(int x) {\n"
          "  unsigned __typeof__(int) tv = ({ unk_se_a(); });\n"
          "  struct SGs sv = ({ unk_se_b(); });\n"
          "  __int128 iv = ({ unk_se_c(); });\n"
          "  int av[1] = ({ 0; });\n"
          "  __auto_type au = ({ unk_se_d(); });\n"
          "  int mt = x ?\n    1 :\n    ({ if (x) tv = 2; tv; });\n"
          "  public: tv = x && ({ if (x) tv = 5; tv; });\n";
      static const char k_unr_ext_b2[] =
          "  int t1 = x ? ({ if ((x)) tv = 3; tv; }) : 0;\n"
          "  int t2 = x ? ({ if; 1; }) : 0;\n"
          "  int t3 = x ? ({ if x + 1 + 2; 1; }) : 0;\n"
          "  int t4 = x ? ({ if () tv = 1; 1; }) : 0;\n"
          "  int t5 = x ? ({ if (x); 1; }) : 0;\n"
          "  int t6 = x ? ({ if (uncl_mut_tok) tv = 1; 1; }) : 0;\n"
          "  if (x) ; else tv = ({ if (x) tv = 4; tv + 1; });\n"
          "  return tv + sv.v + (int)iv + av[0] + au + mt + t1 + t2 + t3 + t4 "
          "+ t5 + t6;\n"
          "}\n";
      char unr_b_only[768];
      char unr_buf[2400];
      size_t up = 0;
      int pi;
      CDD_SNPRINTF(unr_b_only, sizeof(unr_b_only), "%s%s", k_unr_ext_b1,
                   k_unr_ext_b2);
      for (pi = 0; pi < 18; pi++) {
        up += (size_t)CDD_SNPRINTF(unr_buf + up, sizeof(unr_buf) - up,
                                   "#ifdef PP_%d\n", pi);
      }
      for (pi = 0; pi < 18; pi++) {
        up += (size_t)CDD_SNPRINTF(unr_buf + up, sizeof(unr_buf) - up,
                                   "#endif\n");
      }
      CDD_SNPRINTF(unr_buf + up, sizeof(unr_buf) - up, "%s%s", k_unr_ext_a,
                   unr_b_only);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_split_se), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(unr_buf), &tree));
      {
        size_t mti;
        for (mti = 0; mti + 1 < tree->base_tokens->size; mti++) {
          if (tree->base_tokens->tokens[mti].length == 10 &&
              memcmp(tree->base_tokens->tokens[mti].start, "rp_mut_tok", 10) ==
                  0) {
            tree->base_tokens->tokens[mti].kind = CDD_TOKEN_RPAREN;
          } else if (tree->base_tokens->tokens[mti].length == 12 &&
                     memcmp(tree->base_tokens->tokens[mti].start,
                            "uncl_mut_tok", 12) == 0) {
            tree->base_tokens->tokens[mti + 1].kind = CDD_TOKEN_RBRACKET;
          }
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
#ifdef CDD_BUILD_TESTS
      {
        int fk;
        for (fk = 1; fk <= 400; fk++) {
          int rem = 0;
          cdd_c_error_t frc;
          tree = NULL;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_split_se), &tree));
          CDD_STEP_FAIL_BEGIN(fk);
          frc = cdd_transform_gnu(tree, &cfg);
          rem = g_cdd_step_fail;
          CDD_STEP_FAIL_BEGIN(0);
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          if (frc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 120; fk++) {
          int rem = 0;
          cdd_c_error_t frc;
          tree = NULL;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f_wl_se(int x) { while (x) x = ({ if (x) "
                                "x = 2; x + 1; }); }\n"),
                            &tree));
          CDD_STEP_FAIL_BEGIN(fk);
          frc = cdd_transform_gnu(tree, &cfg);
          rem = g_cdd_step_fail;
          CDD_STEP_FAIL_BEGIN(0);
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          if (frc == CDD_C_SUCCESS && rem > 0)
            break;
        }
      }
#endif
    }

#ifdef CDD_BUILD_TESTS
    {
      int fk;
      for (fk = 1; fk <= 420; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(gs_45), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_gnu(tree, &cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
      for (fk = 1; fk <= 800; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(gs_45), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        frc = cdd_transform_gnu(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
#endif
  }

  PASS();
}

/**
 * @brief Verifies `extern "C" { inline ... }` disambiguation, dynamic heap
 * scaling of nested-function variable capture tables (>8 inner & >8 outer
 * locals), macro-valued `aligned(EXPR)` arithmetic/header folding across
 * `modern`/`legacy`/`iso-c11`/`iso-c99`, and GNU Elvis `x ?: y` unbraced
 * control-flow wrapping, short-circuit/loop deferral, and bidirectional type
 * unification.
 *
 * @return Greatest test result.
 */
TEST test_gnu_extern_c_inline_align_expr_and_elvis_ctrl(void) {
  static const char *const k_ec1 =
      "extern \"C\" {\n"
      "  inline int getline_sim(char **lineptr) {\n"
      "    int (*self_ref)(char **) = getline_sim;\n"
      "    return (lineptr && self_ref) ? 1 : 0;\n"
      "  }\n"
      "  void outer_in_ec(void) {\n"
      "    int a0 = 1, a1 = 2, a2 = 3, a3 = 4, a4 = 5;\n"
      "    int a5 = 6, a6 = 7, a7 = 8, a8 = 9, a9 = 10;\n";
  static const char *const k_ec2 =
      "    int inner_fn(int x) {\n"
      "      int i0 = 0, i1 = 1, i2 = 2, i3 = 3, i4 = 4;\n"
      "      int i5 = 5, i6 = 6, i7 = 7, i8 = 8, i9 = 9;\n"
      "      return x + a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7 + a8 + a9 +\n"
      "             i0 + i1 + i2 + i3 + i4 + i5 + i6 + i7 + i8 + i9 + g_ec;\n"
      "    }\n"
      "    a0 = inner_fn(a0);\n"
      "  }\n"
      "}\n";
  static const char *const k_al1 = "#include \"test_al_hop1.h\"\n"
                                   "#include \"test_al_missing.h\"\n"
                                   "#include <sys_al_hdr.h>\n"
                                   "  #  define FN_LIKE_AL(x) (x)\n"
                                   "  #  define EMPTY_AL   \n"
                                   "#define LOCAL_AL_SUFFIX 128\n"
                                   "#define LOCAL_AL /* block comment */ \\\r\n"
                                   "  (2 * HOP2_BASE) /* mid */ \\\n"
                                   "  + 0 // line cmt\n";
  static const char *const k_al1b = "#define EXPR_AL (((1UL << 5) | (16 ^ 0)) "
                                    "& ~0UL) + (+16 - (-0)) / 1 % 65\n"
                                    "#define EXPR_SHR (128 >> 1)\n"
                                    "#define BAD_DIV0 (64 / 0)\n"
                                    "#define BAD_MOD0 (64 % 0)\n"
                                    "#define BAD_AND (64 && 1)\n"
                                    "#define BAD_OR (64 || 1)\n"
                                    "#define BAD_UNCLOSED (64 + 1\n"
                                    "#define BAD_TRAIL 64 foo   \n"
                                    "#define CYC_A CYC_B\n"
                                    "#define CYC_B CYC_A\n";
  static const char *const k_al2 =
      "struct __attribute__((aligned(LOCAL_AL))) S_LocalAl { int x; };\n"
      "struct __attribute__((aligned(EXPR_AL))) S_ExprAl { int x; };\n"
      "struct __attribute__((aligned(EXPR_SHR))) S_ShrAl { int x; };\n"
      "struct __attribute__((aligned(sizeof(int *)))) S_PtrAl { int x; };\n"
      "struct __attribute__((aligned(sizeof((int))))) S_ParAl { int x; };\n"
      "struct __attribute__((aligned())) S_Def16Al { int x; };\n";
  static const char *const k_al3 =
      "struct __attribute__((aligned(EXT_SYM_AL))) S_ExtAl { int x; };\n"
      "typedef struct __attribute__((aligned(EXT_SYM_AL))) { int x; } TdExt;\n"
      "int g_bad1 __attribute__((aligned(BAD_DIV0)));\n"
      "int g_bad1m __attribute__((aligned(BAD_MOD0)));\n"
      "int g_bad1a __attribute__((aligned(BAD_AND)));\n"
      "int g_bad1o __attribute__((aligned(BAD_OR)));\n"
      "int g_bad2 __attribute__((aligned(BAD_UNCLOSED)));\n"
      "int g_bad3 __attribute__((aligned(BAD_TRAIL)));\n";
  static const char *const k_al4 =
      "int g_bad4 __attribute__((aligned(CYC_A)));\n"
      "int g_bad5 __attribute__((aligned(@)));\n"
      "int g_long_al __attribute__((aligned("
      "LONG_SYM_1 + LONG_SYM_2 + LONG_SYM_3 + LONG_SYM_4 + LONG_SYM_5 + "
      "LONG_SYM_6)));\n"
      "struct BsdAl { int x; } __aligned(LOCAL_AL);\n";
  static const char *const k_ev1 =
      "typedef int wchar_t;\n"
      "struct Holder { const char *str; };\n"
      "int ret_int_fn(void);\n"
      "int *unk_intp(void);\n"
      "const char *get_s(int k);\n"
      "void f_elvis_ctrl(int c, int c2, struct Holder *obj,\n"
      "                  const char **out_p, const wchar_t *ws) {\n"
      "  const char *p = 0;\n"
      "  const char *arr[2];\n"
      "  const wchar_t *wp = 0;\n"
      "  int i;\n"
      "  int ri = ret_int_fn() ?: 7;\n"
      "  register const char *rp = unk_intp() ?: p;\n";
  static const char *const k_ev2 =
      "  if (c) p = get_s(1) ?: \"a\";\n"
      "  else if (c2) wp = wcschr(ws, 0) ?: L\"wide\";\n"
      "  else p = unk_intp() ?: \"b\";\n"
      "  while (c > 10) p = unk_intp() ?: \"w\";\n"
      "  for (i = 0; i < 1; i++) p = unk_intp() ?: \"f\";\n"
      "  do p = unk_intp() ?: \"d\"; while (0);\n"
      "  while ((p = get_s(6) ?: 0) != 0) { break; }\n"
      "  for (i = 0; (c && (get_s(7) ?: 0)); i++) { break; }\n"
      "  for (i = 0; (c ? (get_s(16) ?: 0) : 0); i++) { break; }\n";
  static const char *const k_ev3 =
      "  p = (c && (get_s(8) ?: \"and\")) ? \"t\" : \"f\";\n"
      "  p = (c || (get_s(9) ?: \"or\")) ? \"t\" : \"f\";\n"
      "  p = c ? (get_s(10) ?: \"q1\") : (get_s(11) ?: \"q2\");\n"
      "  p = get_s(12) ?: get_s(13) ?: \"chain\";\n"
      "  obj->str = unk_intp() ?: \"unify_rhs\";\n"
      "  arr[0] = unk_intp() ?: \"idx_rhs\";\n"
      "  *out_p = unk_intp() ?: p;\n"
      "  switch (c + ri) { case 1: p = get_s(14) ?: \"cs\"; break; }\n"
      "  if (c) if (c2) { p = get_s(15) ?: \"br\"; }\n"
      "  if (unk_intp() ?: L\"wide\") p = rp;\n"
      "  if (wp || arr[0]) p = 0;\n"
      "}\n";
  char k_ext_c[1280];
  char k_al_src[2304];
  char k_elvis_src[2304];
  const char *inc_dirs[2] = {NULL, "test_al_inc"};
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  size_t pi;
  static const cdd_target_msvc_profile_t k_al_profs[4] = {
      CDD_TARGET_PROFILE_MSVC_MODERN, CDD_TARGET_PROFILE_MSVC_LEGACY,
      CDD_TARGET_PROFILE_ISO_C11, CDD_TARGET_PROFILE_ISO_C99};

  CDD_SNPRINTF(k_ext_c, sizeof(k_ext_c), "%s%s", k_ec1, k_ec2);
  CDD_SNPRINTF(k_al_src, sizeof(k_al_src), "%s%s%s%s", k_al1, k_al1b, k_al2,
               k_al3);
  {
    size_t cur_al = strlen(k_al_src);
    CDD_SNPRINTF(k_al_src + cur_al, sizeof(k_al_src) - cur_al, "%s", k_al4);
  }
  CDD_SNPRINTF(k_elvis_src, sizeof(k_elvis_src), "%s%s%s", k_ev1, k_ev2, k_ev3);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.target_c89 = 1;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_ext_c), &tree));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_transform_pipeline(tree,
                                   CDD_PASS_GNU | CDD_PASS_C_LOWERING |
                                       CDD_PASS_MSVC_PORT | CDD_PASS_EXTERN_C,
                                   &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "getline_sim") != NULL);
  ASSERT(strstr(out, "struct __cdd_frame_inner_fn") != NULL);
  C_CDD_FREE(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_al_inc"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_al_inc/test_al_hop1.h",
                                         "#include \"test_al_hop2.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_al_inc/test_al_hop2.h",
                                         "#define HOP2_BASE 32\n"));
  for (pi = 0; pi < 4; pi++) {
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = k_al_profs[pi];
    cfg.include_dirs = inc_dirs;
    cfg.num_include_dirs = 2;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_al_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    if (pi < 2) {
      ASSERT(strstr(out, "__declspec(align(64))") != NULL);
      ASSERT(strstr(out, "__declspec(align(EXT_SYM_AL))") != NULL);
    } else {
      ASSERT(strstr(out, "__attribute__((__aligned__(64)))") != NULL);
      ASSERT(strstr(out, "__attribute__((__aligned__(EXT_SYM_AL)))") != NULL);
    }
    C_CDD_FREE(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_elvis_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "if (c) { const char * __cdd_cond_") != NULL);
  ASSERT(strstr(out, "else if (c2) { wchar_t * __cdd_cond_") != NULL);
  ASSERT(strstr(out, "const wchar_t * __cdd_cond_") != NULL);
  ASSERT(strstr(out, "while (c > 10) { const char * __cdd_cond_") != NULL);
  ASSERT(strstr(out, "do { const char * __cdd_cond_") != NULL);
  ASSERT(strstr(out, "!= 0) ? __cdd_cond_") != NULL);
  ASSERT(strstr(out, "int * __cdd_cond_") == NULL);
  C_CDD_FREE(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Exercise `sem_env == NULL` fallback in `expr_known_ptr_return_fn` and
     `extern "C"` nested trampoline ancestor walk */
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_cst_parse(az_span_create_from_str(
                        "void f_nosem(void *vp, char *cp, wchar_t *wp) {\n"
                        "  vp = malloc(4) ?: vp;\n"
                        "  cp = strdup(cp) ?: cp;\n"
                        "  wp = wcschr(wp, 0) ?: wp;\n"
                        "  vp = unk_fn(1) ?: malloc(4);\n"
                        "}\n"),
                    &tree));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str(
                    "extern \"C\" {\n"
                    "  { void f_tr_ec(void) {} void (*fp)(void) = f_tr_ec; }\n"
                    "}\n"),
                &tree));
  ASSERT_EQ(CDD_C_ERROR_SYSTEM, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    const char *fi_arr[3];
    size_t si;
    fi_arr[0] = k_ext_c;
    fi_arr[1] = k_al_src;
    fi_arr[2] = k_elvis_src;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.include_dirs = inc_dirs;
    cfg.num_include_dirs = 2;
    for (si = 0; si < 3; si++) {
      for (fk = 1; fk <= 800; fk++) {
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(fi_arr[si]), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_gnu(tree, &cfg);
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS)
          break;
      }
      for (fk = 1; fk <= 1200; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(fi_arr[si]), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        frc = cdd_transform_gnu(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif

  remove("test_al_inc/test_al_hop1.h");
  remove("test_al_inc/test_al_hop2.h");
#ifdef _WIN32
  _rmdir("test_al_inc");
#else
  rmdir("test_al_inc");
#endif
  PASS();
}

/**
 * @brief Completes 100% line and branch coverage across `gnu_standardizer.c`,
 * `gnu_standardizer_unroll.c`, `gnu_standardizer_expr.c`, and
 * `gnu_standardizer_types.c` (alignment macro header folding, Elvis control
 * flow & type unification, `else` stmt-expr step-fail, C++ qualified nested
 * function check, and `c_lower_anon_aggregates_standalone` OOM).
 *
 * @return Greatest test result.
 */
TEST test_gnu_align_elvis_and_multihop_branch_completion(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  const char *inc_dirs[3];
  char hdr_defs[2048];
  size_t hp = 0;
  int hi;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_al_cov/sub"));

  /* 1. Synthetic `CDD_CST_CHILD_NODE` at `children[1]` of `FUNCTION_DEFINITION`
        (`gnu_standardizer.c:174`) */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "void outer_fn(void) { int inner(void) { return "
                              "1; } inner(); }\n"),
                          &tree));
  {
    cdd_cst_node_t *fn_n = tree->root->children[0].val.node;
    cdd_cst_node_t *dummy_n = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &dummy_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_insert_child_node_at(fn_n, 1, dummy_n));
  }
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 2. `else` unbraced statement expression under `g_cdd_step_fail`
        (`gnu_standardizer_unroll.c:2328`) +
     `c_lower_anon_aggregates_standalone` OOM (`c_lowering_legacy.c:1771`) */
#ifdef CDD_BUILD_TESTS
  {
    int fk;
    static const char k_else_se[] =
        "int f_else_se(int c) { int x = 0; if (c) x = 1; else x = ({ int y = "
        "2; if (c) y = 3; y; }); return x; }\n";
    static const char k_anon_leg[] =
        "struct S { union { int a; long b; }; };\n";
    for (fk = 1; fk <= 260; fk++) {
      int rem = 0;
      cdd_c_error_t frc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_else_se), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      frc = cdd_transform_gnu(tree, &cfg);
      rem = g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    for (fk = 1; fk <= 20; fk++) {
      int rem = 0;
      cdd_cst_scope_env_t *null_sem = NULL;
      cdd_c_error_t frc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_anon_leg), &tree));
      g_cdd_alloc_fail = fk;
      frc = c_lower_anon_aggregates_standalone(tree, &cfg, &null_sem);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  }
#endif

  /* 3. Multi-hop alignment macro headers & constant expression evaluator
        (`gnu_standardizer_types.c:23-585, 3937-3977`) */
  hp += (size_t)CDD_SNPRINTF(hdr_defs + hp, sizeof(hdr_defs) - hp,
                             "  \t\n"
                             "int non_hash;\n"
                             "#pragma once\n"
                             "#define_bad 1\n"
                             "#\tdefine\tAL_OTHER 8\n"
                             "#define AL_TARGET_EXTRA 8\n"
                             "#define AL_TARGET_UNDER_ 8\n"
                             "#define AL_TARGET(x) x\n"
                             "#define AL_EMPTY\n");
  hp += (size_t)CDD_SNPRINTF(
      hdr_defs + hp, sizeof(hdr_defs) - hp,
      "#define AL_BS1 \\\n/* lead */ 16 /* mid * cmt */ \\\r\n + 16 // end \t\n"
      "#define AL_NOSP 16/*c*/+16\\\n+16\\\r+16\n"
      "#define AL_BS_SP 32 \\\n  + 32   \t\n"
      "#define AL_TAB_B\t16\n"
      "#define AL_CR_END 16\r\n"
      "#define AL_BAD_BS 16 \\ + 16\n"
      "#define AL_PAREN_SP ( 16 \t )\n"
      "#define AL_TABS \t16\t+\t16\n"
      "#define AL_TARGET2 99\n"
      "#define AL_CR_BS_MID 16\\\r+ 16\n"
      "#define AL_TR_TAB 16\t\n"
      "#define _AL_UNDER 32\n"
      "#define AL_TRAIL_JUNK 16 @\n");
  hp += (size_t)CDD_SNPRINTF(
      hdr_defs + hp, sizeof(hdr_defs) - hp,
      "#define AL_CAP_BS "
      "1111111111111111111111111111111111111111111111111111111111111111"
      "111111111111111111111111111111111111111111111111111111111111111\\\n1\n"
      "#define AL_CAP_CM "
      "1111111111111111111111111111111111111111111111111111111111111111"
      "111111111111111111111111111111111111111111111111111111111111111/*c*/1\n"
      "#define AL_UNTERM 64 /* unterm");
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_al_cov/al_defs.h", hdr_defs));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_al_cov/al_eof_def.h", "#define"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_al_cov/al_eof_emp.h", "#define AL_EOF_NAME"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_al_cov/al_eof_cr.h",
                                         "#define AL_CR_ONLY 16\r"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_al_cov/al_eof_cr_bs.h",
                                         "#define AL_CR_BS_EOF 32\\\r"));
  ASSERT_EQ(CDD_C_SUCCESS,
            write_to_file("test_al_cov/al_eof_bs.h", "#define AL_EOF_BS 16\\"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_al_cov/al_two_inc.h",
                    "#include \"al_defs.h\"\n#include \"al_eof_def.h\"\n"));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_al_cov/al_eof_ws.h", "   "));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_al_cov/al_eof_hash.h", "#   "));

  /* >18 headers + cycle + 9-hop chain + angle/malformed includes */
  for (hi = 0; hi < 20; hi++) {
    char pbuf[64];
    char cbuf[256];
    CDD_SNPRINTF(pbuf, sizeof(pbuf), "test_al_cov/chain_%d.h", hi);
    if (hi == 0) {
      CDD_SNPRINTF(
          cbuf, sizeof(cbuf),
          "#include \"\"\n#include \"unclosed\n#include 123\n"
          "#include <llllllllllllllllllllllllllllllllllllllllllllllllllllllllll"
          "llllllllllllllllllllllllllllllllllllllllllllllllllllllllllllllllllll"
          "llllll.h>\n"
          "#include \t <chain_1.h>\n");
    } else if (hi < 19) {
      CDD_SNPRINTF(cbuf, sizeof(cbuf),
                   "#include \"chain_%d.h\"\n#include \"chain_%d.h\"\n", hi - 1,
                   hi + 1);
    } else {
      CDD_SNPRINTF(cbuf, sizeof(cbuf), "#define AL_DEEP_NOT_FOUND 1\n");
    }
    ASSERT_EQ(CDD_C_SUCCESS, write_to_file(pbuf, cbuf));
  }
  {
    char many_inc[1024];
    size_t mp = 0;
    for (hi = 0; hi < 20; hi++) {
      mp += (size_t)CDD_SNPRINTF(many_inc + mp, sizeof(many_inc) - mp,
                                 "#include \"chain_%d.h\"\n", hi);
    }
    ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_al_cov/fanout.h", many_inc));
  }

  inc_dirs[0] = NULL;
  inc_dirs[1] = "test_al_cov";
  inc_dirs[2] = "test_al_cov/sub";
  cfg.include_dirs = inc_dirs;
  cfg.num_include_dirs = 3;

  {
    static const char *const k_al_parts[] = {
        "#include \"\"\n"
        "#include \"unclosed_tu\n"
        "#include MACRO_HDR_TOK\n"
        "#include <llllllllllllllllllllllllllllllllllllllllllllllllllllllllll"
        "llllllllllllllllllllllllllllllllllllllllllllllllllllllllllllllllllll"
        ".h>\n"
        "#include \"al_eof_def.h\"\n"
        "#include \"al_eof_emp.h\"\n"
        "#include \"al_eof_cr.h\"\n"
        "#include \"al_eof_cr_bs.h\"\n"
        "#include \"al_eof_bs.h\"\n"
        "#include \"al_two_inc.h\"\n"
        "#include \"fanout.h\"\n",
        "struct __attribute__((aligned(AL_BS1))) S_bs1 { int x; };\n"
        "struct __attribute__((aligned(AL_NOSP))) S_nosp { int x; };\n"
        "struct __attribute__((aligned(AL_TARGET))) S_tgt { int x; };\n"
        "struct __attribute__((aligned(AL_CR_BS_MID))) S_crm { int x; };\n"
        "struct __attribute__((aligned(AL_CR_BS_EOF))) S_cre { int x; };\n",
        "struct __attribute__((aligned(AL_TR_TAB))) S_trt { int x; };\n"
        "struct __attribute__((aligned(AL_TAB_B))) S_tabb { int x; };\n"
        "struct __attribute__((aligned(AL_BAD_BS))) S_bbs { int x; };\n"
        "struct __attribute__((aligned(AL_PAREN_SP))) S_psp { int x; };\n"
        "struct __attribute__((aligned(AL_TABS))) S_tbs { int x; };\n",
        "struct __attribute__((aligned(_AL_UNDER))) S_und { int x; };\n"
        "struct __attribute__((aligned(AL_CR_ONLY))) S_cro { int x; };\n"
        "struct __attribute__((aligned(AL_EOF_BS))) S_ebs { int x; };\n"
        "struct __attribute__((aligned(AL_CAP_BS))) S_cbs { int x; };\n"
        "struct __attribute__((aligned(AL_CAP_CM))) S_ccm { int x; };\n"
        "struct __attribute__((aligned(AL_UNTERM))) S_unt { int x; };\n"
        "struct __attribute__((aligned(AL_EMPTY))) S_emp { int x; };\n",
        "struct __attribute__((aligned(AL_EOF_NAME))) S_eofn { int x; };\n"
        "struct __attribute__((aligned(AL_TRAIL_JUNK))) S_junk { int x; };\n"
        "struct __attribute__((aligned(AL_MISSING_XYZ))) S_miss { int x; };\n"
        "struct __attribute__((aligned(( +32u | 64l ) ^ (1 << 6) ^ "
        "(128 >> 1) & (32 + 32 - 0) * 2 / 2 % 128))) S_ops { int x; };\n"
        "struct __attribute__((aligned(-1))) S_neg { int x; };\n"
        "struct __attribute__((aligned(~0))) S_not { int x; };\n",
        "struct __attribute__((aligned(+@))) S_ubad { int x; };\n"
        "struct __attribute__((aligned(16 + @))) S_rbad { int x; };\n"
        "struct __attribute__((aligned(16 @))) S_epbad { int x; };\n"
        "struct __attribute__((aligned((16 / 0)))) S_div0 { int x; };\n"
        "struct __attribute__((aligned((16 % 0)))) S_mod0 { int x; };\n"
        "struct __attribute__((aligned((16 || 8)))) S_lor { int x; };\n"
        "struct __attribute__((aligned((16 && 8)))) S_land { int x; };\n",
        "struct __attribute__((aligned((16 < 32)))) S_lt { int x; };\n"
        "struct __attribute__((aligned((16 > 8)))) S_gt { int x; };\n"
        "struct __attribute__((aligned((16 - 16)))) S_zero { int x; };\n"
        "struct __attribute__((aligned(((((((((((16)))))))))))) S_dep { int x; "
        "};\n"
        "struct __attribute__((aligned(@))) S_at { int x; };\n"
        "struct __attribute__((aligned(sizeof(int) + (4)))) S_bad_sz { int x; "
        "};\n",
        "struct __attribute__((aligned(alignof(double)))) S_alof { int x; };\n"
        "struct __attribute__((aligned(_Alignof(double)))) S_calof { int x; "
        "};\n"
        "typedef struct __attribute__((aligned(alignof(int)))) S_td_al { int "
        "x; } S_td_al_t;\n"
        "struct __attribute__((aligned("
        "LLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLL"
        "LLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLLL + 1)))"
        " S_127 { int x; };\n"};
    char k_al_all[3400];
    CDD_SNPRINTF(k_al_all, sizeof(k_al_all), "%s%s%s%s%s%s%s%s", k_al_parts[0],
                 k_al_parts[1], k_al_parts[2], k_al_parts[3], k_al_parts[4],
                 k_al_parts[5], k_al_parts[6], k_al_parts[7]);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_al_all), &tree));
    tree->source_dir = "test_al_cov";
    /* Also test unclosed `(` in macro body (`*p != ')'`) */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    tree->source_dir = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Null `cfg` and `cfg.include_dirs == NULL` with `tree->source_dir` */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(
                      "#include \"al_eof_ws.h\"\n"
                      "#include \"al_eof_hash.h\"\n"
                      "#include \"al_eof_cr.h\"\n"
                      "#define AL_UNCLOSED_P (16 + 16\n"
                      "struct __attribute__((aligned(AL_UNCLOSED_P))) S_up { "
                      "int x; };\n"
                      "struct __attribute__((aligned(AL_EOF_CR))) S_ecr { int "
                      "x; };\n"
                      "struct __attribute__((aligned(EXT_NO_CFG))) S_nc { int "
                      "x; };\n"),
                  &tree));
    tree->source_dir = "test_al_cov";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, NULL));
    tree->source_dir = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Fresh parse for `cfg != NULL` with `cfg.include_dirs == NULL` + empty
       `include_dirs` (`num_include_dirs == 0`) */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(
                      "#include \"al_defs.h\"\n"
                      "struct __attribute__((aligned(AL_TAB_B))) S_n1 { int x; "
                      "};\n"),
                  &tree));
    tree->source_dir = "test_al_cov";
    {
      cdd_transform_config_t ninc_cfg;
      memset(&ninc_cfg, 0, sizeof(ninc_cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &ninc_cfg));
    }
    tree->source_dir = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(
                      "struct __attribute__((aligned(EXT_N0))) S_n0 { int x; "
                      "};\n"),
                  &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(
                      "struct __attribute__((aligned(EXT_N0))) S_n0 { int x; "
                      "};\n"),
                  &tree));
    {
      cdd_transform_config_t ninc2;
      memset(&ninc2, 0, sizeof(ninc2));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &ninc2));
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(
                      "struct __attribute__((aligned(EXT_N0))) S_n0 { int x; "
                      "};\n"),
                  &tree));
    {
      cdd_transform_config_t zero_cfg;
      memset(&zero_cfg, 0, sizeof(zero_cfg));
      zero_cfg.include_dirs = inc_dirs;
      zero_cfg.num_include_dirs = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &zero_cfg));
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

#ifdef CDD_BUILD_TESTS
    {
      static const char k_al_oom[] =
          "#include \"chain_1.h\"\n"
          "#include <al_defs.h>\n"
          "struct __attribute__((aligned(+AL_BS1))) S_o { int x; };\n";
      int fk;
      for (fk = 1; fk <= 500; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_al_oom), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_gnu(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 500; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_al_oom), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        frc = cdd_transform_gnu(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
#endif
  }

  /* 4. Elvis `expr_infer_elvis_type` & control-flow header short-circuit
        completion (`gnu_standardizer_expr.c`) */
  {
    static const char *const k_el_parts[] = {
        "struct BoxP { char *p; };\n"
        "int *ret_intp(void);\n"
        "void test_elvis_cov(struct BoxP *bp, char **out_pp, void *vp, char "
        "*cp, int c, int L) {\n"
        "  struct BoxP b;\n"
        "  char *p1;\n"
        "  char *p2;\n"
        "  int xi;\n"
        "  void *mv = unk_vfn() ?: mempcpy(vp, cp, 1);\n"
        "  void *mv2 = mempcpy(vp, cp, 1) ?: vp;\n",
        "  const void *wv = unk_wfn() ?: wcschr(0, 0);\n"
        "  const void *wl = unk_w2() ?: L\"wide\";\n"
        "  int nl = unk_i() ?: L + 1;\n"
        "  register char *rp = unk_r() ?: cp;\n"
        "  auto char *ap = unk_a() ?: cp;\n"
        "  static char *sp;\n"
        "  b.p = unk_f1() ?: cp;\n"
        "  bp->p = unk_f2() ?: cp;\n"
        "  p1 = p2 = unk_f3() ?: cp;\n"
        "  *out_pp = unk_f4() ?: cp;\n",
        "  p1 = unk_f5() ?: cp;\n"
        "  { long xl; xl = ret_intp() ?: 0; xl++; }\n"
        "  xi = ret_intp() ?: 0;\n"
        "  p1 = ret_intp() ?: cp;\n"
        "  p1 = (char *)(ret_intp() ?: 1L);\n"
        "  p1 = (char *)(ret_intp() ?: vp);\n"
        "  p1 = (char *)(ret_intp() ?: cp);\n"
        "  if ((xi = unk_c1() ?: 1) != 0) xi++;\n"
        "  if ((c)) *out_pp = unk_c2() ?: cp;\n"
        "  while (c) { p1 = unk_c3() ?: cp; break; }\n"
        "  if (c) while (0) p1 = unk_c3b() ?: cp;\n",
        "  if (c) for (; 0; ) p1 = unk_c3c() ?: cp;\n"
        "  if (!c && (unk_h1() ?: 1)) xi++;\n"
        "  if (({ int z = 1; z; }) && (unk_h1b() ?: 1)) xi++;\n"
        "  if (c || (unk_h2() ?: 1)) xi++;\n"
        "  if (c ? (unk_h3() ?: 1) : 0) xi++;\n"
        "  if (c & (unk_h4() ?: 1)) xi++;\n"
        "  for (xi = (unk_fi() ?: 1); c && (unk_fc() ?: 0); ) break;\n"
        "  xi = (!c && (unk_b1() ?: 1)) + (c || (unk_b2() ?: 1)) + (c & "
        "(unk_b3() ?: 1)) + (unk_l1() ?: L + 1);\n"
        "  switch (c) { case 1: for (xi = 0; xi < (unk_sw() ?: 1); xi++) {} }\n"
        "}\n"};
    char k_elvis_cov[1600];
    CDD_SNPRINTF(k_elvis_cov, sizeof(k_elvis_cov), "%s%s%s%s", k_el_parts[0],
                 k_el_parts[1], k_el_parts[2], k_el_parts[3]);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_elvis_cov), &tree));
    /* Also exercise wiped token (`length == 0`) before `=` and after `if (c)`
     */
    {
      size_t ti;
      for (ti = 0; ti + 2 < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].length == 2 &&
            memcmp(tree->base_tokens->tokens[ti].start, "sp", 2) == 0 &&
            tree->base_tokens->tokens[ti + 1].kind == CDD_TOKEN_SEMICOLON) {
          /* Leave `sp;` untouched */
          break;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Synthetic wiped-token & non-LPAREN `if` token in statement for remaining
       micro-branches in `gnu_standardizer_expr.c` */
    {
      static const char *const k_syn_parts[] = {
          "void f_syn(int c, char *cp) {\n"
          "  int pad1; int pad2; char *p;\n"
          "  static pad_w char *spw = unk_spw() ?: cp;\n"
          "  static imp_p = unk_imp() ?: 1;\n"
          "  int 123 = unk_num() ?: 1;\n"
          "  if = unk_ifeq() ?: 1;\n"
          "  if + p = unk_ifpl() ?: cp;\n",
          "  pad1 = p = unk_s1() ?: cp;\n"
          "  if (c) pad1 = p = unk_s2() ?: cp;\n"
          "  pad2 = unk_s5() ?: 1;\n"
          "  if (c) pad2 = unk_s6() ?: 1;\n"
          "  MY_MAC(if, unk_s3() ?: 1);\n"
          "  if (c) p = unk_nosemi() ?: cp\n"
          "}\n"};
      char syn_buf[640];
      size_t ti;
      CDD_SNPRINTF(syn_buf, sizeof(syn_buf), "%s%s", k_syn_parts[0],
                   k_syn_parts[1]);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(syn_buf), &tree));
      for (ti = 0; ti + 1 < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].length == 4 &&
            memcmp(tree->base_tokens->tokens[ti].start, "pad1", 4) == 0 &&
            tree->base_tokens->tokens[ti + 1].kind == CDD_TOKEN_ASSIGN) {
          tree->base_tokens->tokens[ti].length = 0;
          tree->base_tokens->tokens[ti + 1].length = 0;
        } else if (tree->base_tokens->tokens[ti].length == 4 &&
                   memcmp(tree->base_tokens->tokens[ti].start, "pad2", 4) ==
                       0 &&
                   tree->base_tokens->tokens[ti + 1].kind == CDD_TOKEN_ASSIGN) {
          tree->base_tokens->tokens[ti].length = 0;
        } else if (tree->base_tokens->tokens[ti].length == 5 &&
                   memcmp(tree->base_tokens->tokens[ti].start, "pad_w", 5) ==
                       0) {
          tree->base_tokens->tokens[ti].length = 0;
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    }
    tree = NULL;

    /* Synthetic `if` followed by child node (`L1272`) & unclosed `if (`
       with child node (`L1281, L1282, L1313`) inside function blocks */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "void f_unc(int x) { if (1) x = unk_unc() ?: 1; }"),
                      &tree));
    {
      size_t ti;
      size_t if_idx = 0;
      cdd_cst_node_t *st_n = NULL;
      cdd_cst_node_t *dn = NULL;
      size_t ci;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_KEYWORD_IF) {
          ASSERT_EQ(CDD_C_SUCCESS,
                    gnu_find_node(tree->root, &tree->base_tokens->tokens[ti],
                                  &if_idx, &st_n));
          tree->base_tokens->tokens[ti + 3].kind = CDD_TOKEN_PLUS;
          break;
        }
      }
      ASSERT(st_n != NULL);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &dn));
      for (ci = if_idx + 4; ci < st_n->num_children; ci++) {
        if (st_n->children[ci].kind == CDD_CST_CHILD_TOKEN) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(
                                       dn, st_n->children[ci].val.token));
        }
      }
      st_n->num_children = if_idx + 4;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_insert_child_node_at(st_n, st_n->num_children, dn));
    }
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr(tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f_nd(void) { if + (unk_nd() ?: 1); }"),
                            &tree));
    {
      size_t ti;
      size_t if_idx = 0;
      cdd_cst_node_t *st_n = NULL;
      cdd_cst_node_t *dn = NULL;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_KEYWORD_IF) {
          ASSERT_EQ(CDD_C_SUCCESS,
                    gnu_find_node(tree->root, &tree->base_tokens->tokens[ti],
                                  &if_idx, &st_n));
          break;
        }
      }
      ASSERT(st_n != NULL);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &dn));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_insert_child_node_at(st_n, if_idx + 1, dn));
    }
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr(tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Direct `gnu_standardize_expr` (`sem_env == NULL`) with bare known
       pointer-returning identifiers on RHS to exercise
       `expr_known_ptr_return_fn`
       (`void *`, `wchar_t *`, `char *`) and `if (kp)` */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void *f_nosem(void *vp, char *cp, int q) {\n"
                                "  if (q == 1) return unk1() ?: mempcpy;\n"
                                "  if (q == 2) return unk2() ?: wcschr;\n"
                                "  if (q == 3) return unk3() ?: strdup;\n"
                                "  return mempcpy ?: vp;\n"
                                "}\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr(tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  for (hi = 0; hi < 20; hi++) {
    char pbuf[64];
    CDD_SNPRINTF(pbuf, sizeof(pbuf), "test_al_cov/chain_%d.h", hi);
    remove(pbuf);
  }
  remove("test_al_cov/fanout.h");
  remove("test_al_cov/al_defs.h");
  remove("test_al_cov/al_eof_def.h");
  remove("test_al_cov/al_eof_emp.h");
  remove("test_al_cov/al_eof_cr.h");
  remove("test_al_cov/al_eof_cr_bs.h");
  remove("test_al_cov/al_eof_bs.h");
  remove("test_al_cov/al_two_inc.h");
  remove("test_al_cov/al_eof_ws.h");
  remove("test_al_cov/al_eof_hash.h");
#ifdef _WIN32
  _rmdir("test_al_cov/sub");
  _rmdir("test_al_cov");
#else
  rmdir("test_al_cov/sub");
  rmdir("test_al_cov");
#endif
  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_GNU_STANDARDIZER_WATCOM_MAGIC_H */
