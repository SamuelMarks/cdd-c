/**
 * @file test_c_lowering_ws3_hygiene.h
 * @brief Wave 02 typedef/ckd/hoist, compound-literal disambiguation, atomic
 * scaling, and WS3 hygiene tests.
 */
#ifndef TEST_CDD_TRANSFORM_C_LOWERING_WS3_HYGIENE_H
#define TEST_CDD_TRANSFORM_C_LOWERING_WS3_HYGIENE_H

/* clang-format off */
#include "transformers/c_lowering/test_c_lowering_repro_faults.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Covers Wave 02 trailing-attribute typedefs, function-pointer
 * `FAST_FUNC` typedefs, multi-`#if` macro-call hoisting deduplication and
 * depth cap, `<stdckdint.h>` runtime shim emission, and nested anonymous
 * positional struct initializers.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_wave02_typedef_attrs_ckd_and_hoist(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  static const char k_td_ckd_a1[] =
      "// line comment followed by blank line\n\n"
      "#include <stdckdint.h>\n"
      "typedef double dbl_kw_t;\n"
      "typedef union UTag ut_a_t FIX_ALIASING;\n"
      "typedef enum ETag et_a_t FIX_ALIASING;\n"
      "struct ModAnon { struct { int ma; }; int mb; };\n"
      "typedef int aliased_i_t FIX_ALIASING;\n"
      "typedef int aliased_i_t FIX_ALIASING;\n";
  static const char k_td_ckd_a2[] =
      "typedef int aliased_u_t FIX_ALIASING;\n"
      "typedef char FAR charf;\n"
      "typedef int FAR intf;\n"
      "typedef int WORD _123;\n"
      "typedef void (*fp_a_t)(void *) FAST_FUNC;\n"
      "typedef void (*fp_a_t)(void *) FAST_FUNC;\n"
      "typedef void (*fp_b_t)(int, int) FAST_FUNC;\n"
      "typedef int __declspec(align(8)) al_i_t;\n";
  static const char k_td_ckd_b[] =
      "#define M_OPTS_OR (opts || 1)\n"
      "int g_fold_inc =\n"
      "#include \"dummy_opts.inc\"\n"
      "0;\n"
      "int call_multi(int a, int b, int c, int d, int e, int f);\n"
      "int test_hoist(void) {\n"
      "  int r = 0;\n"
      "  (void)ckd_add(&r, r, 3);\n"
      "  (void)ckd_mul(&r, r, 10);\n"
      "  return call_multi(\n"
      "#ifdef C1\n    1,\n#else\n    0,\n#endif\n"
      "#ifdef C1\n    2,\n#else\n    0,\n#endif\n"
      "#ifdef C2\n    3,\n#else\n    0,\n#endif\n"
      "#ifdef C3\n    4,\n#else\n    0,\n#endif\n"
      "#ifdef C4\n    5,\n#else\n    0,\n#endif\n"
      "#ifdef C5\n    6\n#else\n    0\n#endif\n"
      "  );\n"
      "}\n";
  char k_td_ckd[1200];
  static const char k_leg_anon_a[] =
      "typedef int MyPtrTd;\n"
      "struct AnonPos { struct { struct { int a; }; }; int b; };\n"
      "struct AnonEmp { struct { }; int c; };\n"
      "struct AnonBf { int : 4; int d; };\n"
      "struct ClHolder { int *p; };\n"
      "static struct ClHolder g_cl_arr[1] = { { (int [2]){ 1, 2 } } };\n";
  static const char k_leg_anon_b[] =
      "int f_leg(int n) {\n"
      "  struct AnonPos s = { .b = 2, 1 };\n"
      "  struct AnonPos s2 = { n, 2 };\n"
      "  struct AnonEmp se = { n };\n"
      "  struct AnonBf sb = { n };\n"
      "  MAC_BRC(1, { 2 });\n"
      "  for (MyPtrTd *fp = 0; fp != 0; fp++) {}\n"
      "  s.b += s2.a + se.c + sb.d + (g_cl_arr[0].p != 0);\n"
      "  MyPtrTd *mp = 0;\n"
      "  return s.b + (mp != 0);\n"
      "}\n";
  char k_leg_anon[768];
  CDD_SNPRINTF(k_leg_anon, sizeof(k_leg_anon), "%s%s", k_leg_anon_a,
               k_leg_anon_b);

  CDD_SNPRINTF(k_td_ckd, sizeof(k_td_ckd), "%s%s%s", k_td_ckd_a1, k_td_ckd_a2,
               k_td_ckd_b);
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_td_ckd), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(out != NULL);
  ASSERT(strstr(out, "aliased_u_t") != NULL);
  ASSERT(strstr(out, "typedef int FAR intf;") != NULL);
  ASSERT(strstr(out, "fp_b_t") != NULL);
  ASSERT(strstr(out, "#define ckd_add(r, a, b) __cdd_ckd_add(r, a, b)") !=
         NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.target_c89 = 1;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_leg_anon), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.target_c89 = 0;
    for (fk = 1; fk <= 220; fk++) {
      cdd_c_error_t frc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_td_ckd), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      frc = cdd_transform_c_lowering(tree, &cfg);
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (frc == CDD_C_SUCCESS)
        break;
    }
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.target_c89 = 1;
    for (fk = 1; fk <= 500; fk++) {
      cdd_c_error_t frc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_leg_anon), &tree));
      g_cdd_alloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (frc == CDD_C_SUCCESS)
        break;
    }
    ASSERT_EQ(CDD_C_SUCCESS, test_c_low_sweep_phases(k_leg_anon, &cfg, 0));
  }
#endif

  /* Watcom static-initializer string+offset hoist & remaining modern/legacy
     edge branches */
  {
    static const char k_wat_str_a[] =
        "restrict int *g_r0;\n"
        "#define B_REG \"2\"\n"
        "[[nodiscard\n// line comment before newline\n]] int f_nd_cmt(void);\n"
        "typedef unsigned long MY_UL;\n"
        "typedef struct STag MY_ST;\n"
        "typedef union UTag MY_UT;\n"
        "typedef enum ETag MY_ET;\n"
        "typedef int (not_fp_t) FAST_FUNC;\n"
        "typedef void ((not_star_fp))(int) FAST_FUNC;\n"
        "struct WCmd { const char *name; int id; };\n"
        "static const char *g_wnn = \"str\" + sizeof(int);\n"
        "static const struct WCmd g_wtab[] = {\n"
        "  { B_REG \".\" + 1, 1 },\n"
        "  { \"a\" \"b\" + 1, 4 },\n"
        "#if 1\n  { \"plain\" + 2, 2 }\n#endif\n"
        "};\n";
    static const char k_wat_str_b[] =
        "#define M_NO_OPTS 1\n"
        "int g_f_no = \n#include \"d_no.inc\"\n0;\n"
        "typedef int np_td_t;\n"
        "struct PairI { int a; };\n"
        "int f_wat_str(struct PairI *p, struct PairI q, int (restrict)) {\n"
        "  np_td_t nullptr = 1;\n"
        "  struct PairI s1 = { q.a };\n"
        "  struct PairI s2 = { p->a };\n"
        "  struct PairI sarr[1] = { [0] = { 1 } };\n";
    static const char k_wat_str_c[] =
        "  static int no_init;\n"
        "  static const struct WCmd loc_b = { B_REG \"\" + 1, 3 };\n"
        "  const char *auto_s = \"abc\" + 1;\n"
        "  for (const ExtUnkTd *ep = 0; ep != 0; ep++) {}\n"
        "  no_init += nullptr + s1.a + s2.a + sarr[0].a + loc_b.id + "
        "(auto_s != 0) + M_RESTRICT(restrict);\n"
        "  const ExtUnkTd *ep2 = 0;\n"
        "  return no_init + (ep2 != 0) + (g_wnn != 0);\n"
        "}\n";
    static const char k_hoist_elif[] =
        "int call2(int a, int b);\n"
        "int f_helif(void) {\n"
        "  return call2(\n"
        "#if defined(C1)\n    1,\n#elif defined(C2)\n    2,\n#endif\n"
        "#if defined(C3)\n#else\n    3\n#endif\n"
        "  );\n"
        "}\n";
    char wat_all[1600];
    CDD_SNPRINTF(wat_all, sizeof(wat_all), "%s%s%s", k_wat_str_a, k_wat_str_b,
                 k_wat_str_c);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(wat_all), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "__cdd_wstr_0") != NULL);
    ASSERT(strstr(out, "__cdd_wstr_3") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Zeroed `;` after inner anonymous struct + file-scope stray `}` token */
    {
      size_t ti;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "int z0; struct Az { struct { int a; }; int b; };\n"),
                    &tree));
      tree->base_tokens->tokens[1].kind = CDD_TOKEN_RBRACE;
      for (ti = 2; ti + 1 < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RBRACE &&
            tree->base_tokens->tokens[ti + 1].kind == CDD_TOKEN_SEMICOLON) {
          tree->base_tokens->tokens[ti + 1].length = 0;
          break;
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_hoist_elif), &tree));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Cover remaining modern & legacy micro-branches */
    {
      static const char k_rem_c89[] = "struct PairArr { int a; };\n"
                                      "struct PairArr g_pair;\n"
                                      "struct PairUndef;\n"
                                      "int f_c89_dot(void) {\n"
                                      "  void *vp_dot[1] = { &g_pair.a };\n"
                                      "  (void)vp_dot;\n"
                                      "  return 0;\n"
                                      "}\n"
                                      "int f_c89_arr(struct PairArr *p) {\n"
                                      "  void *vp_arr[1] = { &p->a };\n"
                                      "  struct PairUndef su2 = { (*p).a };\n"
                                      "  struct PairUndef su = { p->a };\n"
                                      "  int ab = 1, cd = 2;\n"
                                      "  int x = 1;\n"
                                      "  x++;\n"
                                      "  int y = (ab+cd)+1;\n"
                                      "  int arr[1+2 + (1<<2)] = { 0 };\n"
                                      "  (void)su; (void)su2; (void)vp_arr;\n"
                                      "  return x + y + arr[0];\n"
                                      "}\n";
      static const char k_rem_td_a[] =
          "[[/* blk */\nnodiscard]] int f_blk_nd(void);\n"
          "typedef int my_base_td;\n"
          "typedef unsigned long int *my_ul_ptr_td;\n"
          "typedef const my_base_td MY_CT_MAC;\n"
          "typedef int (*my_fp_cb_t)(int (*cb)(void)) FAST_FUNC;\n"
          "typedef int (*my_fp_cb_t)(int (*cb)(void)) FAST_FUNC;\n"
          "typedef unsigned long fn_plain_t(int) FAST_FUNC;\n";
      static const char k_rem_td_b[] =
          "typedef int ((*(fp_nest_t)))(int) FAST_FUNC;\n"
          "typedef int bad_unbal_t(int) FAST_FUNC;\n"
          "static const char *g_se_w = ({ int _w = 0; \"abc\" + 1; });\n"
          "void f_rem_kw(void) {\n"
          "  NoSuchTd nullptr = 0;\n"
          "  int *p = (restrict p);\n"
          "  int *(restrict);\n"
          "  (void)nullptr; (void)p; (void)g_se_w;\n"
          "}\n";
      char k_rem_td[768];
      char big_hoist[2400];
      size_t hp = 0;
      int bi;
      char long_id[72];
      char long_def[320];

      CDD_SNPRINTF(k_rem_td, sizeof(k_rem_td), "%s%s", k_rem_td_a, k_rem_td_b);

      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      cfg.target_c89 = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_rem_c89), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
      cfg.target_c89 = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_rem_td), &tree));
      {
        size_t ubi;
        for (ubi = 0; ubi + 1 < tree->base_tokens->size; ubi++) {
          if (tree->base_tokens->tokens[ubi].length == 11 &&
              memcmp(tree->base_tokens->tokens[ubi].start, "bad_unbal_t", 11) ==
                  0) {
            tree->base_tokens->tokens[ubi + 1].kind = CDD_TOKEN_RPAREN;
            break;
          }
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str("int *restrict"), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "int g_i0 =\n#include \"d0.inc\"\n0;\n"),
                              &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "void f_rb(void) {}\n"
                                  "int g_irb =\n#include \"d1.inc\"\n0;\n"
                                  "int g_iid =\n#include \"d2.inc\"\ng_irb;\n"),
                              &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      memset(long_id, 'a', 66);
      long_id[66] = '\0';
      memset(long_def, 'x', 265);
      long_def[265] = '\0';
      hp += (size_t)CDD_SNPRINTF(
          big_hoist + hp, sizeof(big_hoist) - hp,
          "#define LDEF %s\n"
          "int g_ild =\n#include \"d3.inc\"\n0;\n"
          "%s inline int f_lin(void) { return 0; }\n"
          "int call_v(int a, ...);\n"
          "void f_bh(void) {\n"
          "  call_v(\n#if defined(C1)\n#if 0\n99,\n#endif\n#endif\n1);\n"
          "  call_v(\n#if defined(C1)\n1,\n#endif\n"
          "#if defined(C2)\n2,\n#elif defined(C3)\n3\n#endif\n);\n"
          "  call_v(\n#if defined(C1)\n1,\n#elif defined(C2)\n2,\n#endif\n"
          "#if defined(C1)\n3\n#else\n4\n#endif\n);\n"
          "  call_v(\n#ifdef O1\n#ifdef I1\n1\n#elif defined(I2)\n2\n"
          "#else\n3\n#endif\n#endif\n);\n"
          "  call_v(\n#if 1\n1);\n#endif\n"
          "  call_v(\n",
          long_def, long_id);
      for (bi = 0; bi < 9; bi++) {
        hp += (size_t)CDD_SNPRINTF(
            big_hoist + hp, sizeof(big_hoist) - hp,
            "#ifdef B%d\n1,\n#elif defined(X%d)\n2,\n#else\n3,\n#endif\n", bi,
            bi);
      }
      hp += (size_t)CDD_SNPRINTF(big_hoist + hp, sizeof(big_hoist) - hp,
                                 "0);\n  call_v(\n#if defined(E0)\n0\n");
      for (bi = 1; bi <= 16; bi++) {
        hp += (size_t)CDD_SNPRINTF(big_hoist + hp, sizeof(big_hoist) - hp,
                                   "#elif defined(E%d)\n%d\n", bi, bi);
      }
      CDD_SNPRINTF(big_hoist + hp, sizeof(big_hoist) - hp,
                   "#else\n99\n#endif\n);\n}\n");
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(big_hoist), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "struct UnkFldS { int a; };\n"
                        "void f_unk_fld(void) { struct UnkFldS s = { .b = 1 }; "
                        "(void)s; }\n"),
                    &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "void f_ext_unk(int v) { struct ExtUnkS s = { .b = v "
                        "}; (void)s; }\n"),
                    &tree));
      tree->parent_preproc_ctx = "struct ExtUnkS { int a; };\n";
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

#ifdef CDD_BUILD_TESTS
    {
      int fk;
      cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
      for (fk = 1; fk <= 320; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(wat_all), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        frc = cdd_transform_c_lowering(tree, &cfg);
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
      for (fk = 1; fk <= 180; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(wat_all), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        size_t ti;
        cdd_c_error_t frc;
        tree = NULL;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "struct Az { struct { int a; }; int b; };\n"),
                          &tree));
        for (ti = 0; ti + 1 < tree->base_tokens->size; ti++) {
          if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RBRACE &&
              tree->base_tokens->tokens[ti + 1].kind == CDD_TOKEN_SEMICOLON) {
            tree->base_tokens->tokens[ti + 1].length = 0;
            break;
          }
        }
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        if (frc == CDD_C_SUCCESS)
          break;
      }
    }
#endif
  }
  PASS();
}

/**
 * @brief Verifies compound-literal `{ ... }` vs. block disambiguation
 * (`diff_main.c:582`), external/local syntactic `typedef` compound literals,
 * inter-pass CST reparsing + `const` stripping between aggregate decomposition
 * and C89 mixed-declaration hoisting, hoisted `const` arrays, sized
 * string-literal array initializers, and `iso-c11`/`iso-c99` keyword passes.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_cl_disambig_reparse_and_array_hoist(void) {
  static const char *const k_r1 =
      "typedef int wchar_t;\n"
      "struct diff_result { int left; int right; };\n"
      "struct diff_state { int a; int b; };\n"
      "struct diff_state *find_state(const struct diff_state *k);\n"
      "int run_diff(struct diff_result *result, int a, int b) {\n"
      "  const struct diff_state key_ref = { a, b };\n"
      "  struct diff_state *found = find_state(&key_ref);\n"
      "  const int local_masks[] = { a, b };\n";
  static const char *const k_r2 =
      "  *result = (struct diff_result){ 0 };\n"
      "  struct diff_state state = { a + 1, b + 1 };\n"
      "  const int hoisted_const_arr[] = { 10, 20, 30 };\n"
      "  __const int h_carr2[2] = { a, b };\n"
      "  __const__ int h_carr3[2] = { a, b };\n"
      "  const char *hoisted_ptrs[] = { \"x\", \"y\" };\n"
      "  char empty_buf[16] = \"\";\n"
      "  const char tag_buf[4] = \"abc\";\n"
      "  wchar_t wide_buf[6] = L\"hi\";\n"
      "  ZSTD_outBuffer zout = (const ZSTD_outBuffer){ a, b, 0 };\n";
  static const char *const k_r3 =
      "  typedef struct diff_result LocalRes_t;\n"
      "  enum { E_CL_V = 1 };\n"
      "  *result = (LocalRes_t){ 1, 2 };\n"
      "  if ((void)0, ((struct diff_result){ 0 }).left || h_carr2[0] ||\n"
      "      h_carr3[0] || found || local_masks[0] || hoisted_const_arr[0] ||\n"
      "      hoisted_ptrs[0] || empty_buf[0] || tag_buf[0] ||\n"
      "      wide_buf[0] || zout.a || E_CL_V) {\n"
      "    return state.a;\n"
      "  }\n"
      "  return state.b;\n"
      "}\n";
  static const char *const k_c99_alignas =
      "#define CL_SZ 64\n"
      "struct Q { _Alignas((CL_SZ)) int head; };\n"
      "int _Alignas = 1 + 2;\n";
  static const char *const k_c11_tls =
      "__thread int g_t1;\n_Thread_local int g_t2;\n";
  char k_c89_repro[2048];
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  /* Exercise malformed/nested compound-literal parser disambiguation paths */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "void fp(void) { g((S){ 0 }); x = (S){ 1; }; "
                              "y = (S){ { 1; } }; }"),
                          &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;
  ASSERT_NEQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                              "void fp2(void) { z = (S){ 0"),
                                          &tree));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_cst_parse(az_span_create_from_str("_Alignas(64 int x;"), &tree));
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  CDD_SNPRINTF(k_c89_repro, sizeof(k_c89_repro), "%s%s%s", k_r1, k_r2, k_r3);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  cfg.target_c89 = 1;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_c89_repro), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "state; 0 }") == NULL);
  ASSERT(strstr(out, "(struct diff_result)") == NULL);
  ASSERT(strstr(out, "empty_buf = \"\"") == NULL);
  ASSERT(strstr(out, "__cdd_str_") != NULL);
  ASSERT(strstr(out, ": ()0;") == NULL);
  ASSERT(strstr(out, ": (char)0;") != NULL);
  ASSERT(strstr(out, "const int hoisted_const_arr[") == NULL);
  ASSERT(strstr(out, "const struct diff_state key_ref") == NULL);
  C_CDD_FREE(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  {
    static const char k_cond_bison_mac[] =
        "#ifndef YY_IGNORE_USELESS_CAST_BEGIN\n"
        "# define YY_IGNORE_USELESS_CAST_BEGIN\n"
        "# define YY_IGNORE_USELESS_CAST_BEGIN_EXTRA 1\n"
        "#endif\n"
        "#ifndef YY_IGNORE_MAYBE_UNINITIALIZED_END\n"
        "#define YY_IGNORE_MAYBE_UNINITIALIZED_END\n"
        "#endif\n"
        "void f_bison_mac(void) {\n"
        "  short yyssa[4];\n"
        "  short *yyssp = yyssa;\n"
        "  int yyerror_range[3];\n"
        "  YY_IGNORE_USELESS_CAST_BEGIN *yyssp = 1;\n"
        "  YY_IGNORE_MAYBE_UNINITIALIZED_END yyerror_range[2] = 7;\n"
        "  (void)yyssp; (void)yyerror_range;\n"
        "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_cond_bison_mac), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "*yyssp = 1;") != NULL);
    ASSERT(strstr(out, "yyerror_range[2] = 7;") != NULL);
    C_CDD_FREE(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
#ifdef CDD_BUILD_TESTS
    ASSERT_EQ(CDD_C_SUCCESS,
              test_c_low_sweep_phases(k_cond_bison_mac, &cfg, 0));
#endif
  }

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str("_Alignas(16) int g_a_c11;\n"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
  cfg.target_c99 = 1;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_c99_alignas), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "__attribute__((__aligned__((CL_SZ))))") != NULL);
  C_CDD_FREE(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_c11_tls), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg.target_c89 = 1;
    for (fk = 1; fk <= 1200; fk++) {
      cdd_c_error_t frc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_c89_repro), &tree));
      g_cdd_alloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 1500; fk++) {
      cdd_c_error_t frc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_c89_repro), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      frc = cdd_transform_c_lowering(tree, &cfg);
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 80; fk++) {
      cdd_c_error_t frc;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_c99_alignas), &tree));
      g_cdd_alloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 80; fk++) {
      cdd_c_error_t frc;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_c99_alignas), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      frc = cdd_transform_c_lowering(tree, &cfg);
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 60; fk++) {
      cdd_c_error_t frc;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_c11_tls), &tree));
      g_cdd_alloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
  }
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 1 (`3.5`) dynamic heap scaling of `atomic_vars`
 * beyond 64 `_Atomic` variables (including >=95-char identifier guard and
 * `g_gnu_malloc_fail` OOM percolation).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_dynamic_atomic_vars_scaling_and_oom(void) {
  char src_buf[4096];
  size_t pos = 0;
  int idx;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  pos +=
      (size_t)CDD_SNPRINTF(src_buf + pos, sizeof(src_buf) - pos,
                           "_Atomic int "
                           "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                           "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa;\n"
                           "_Atomic int ");
  for (idx = 0; idx < 70; idx++) {
    pos += (size_t)CDD_SNPRINTF(src_buf + pos, sizeof(src_buf) - pos, "%sav_%d",
                                (idx == 0) ? "" : ", ", idx);
  }
  pos += (size_t)CDD_SNPRINTF(
      src_buf + pos, sizeof(src_buf) - pos,
      ";\nint bump_av69(void) { av_69 += 1; return av_69; }\n");

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.target_c89 = 1;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(out != NULL);
  ASSERT(strstr(out, "atomic_fetch_add(&(av_69), (1))") != NULL);
  ASSERT(strstr(out, "atomic_load(&(av_69))") != NULL);
  C_CDD_FREE(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  {
    static const char k_ten_at[] =
        "_Atomic int a0, a1, a2, a3, a4, a5, a6, a7, a8;\n"
        "_Atomic int b0;\n";
    int fk;
    for (fk = 1; fk <= 20; fk++) {
      cdd_c_error_t frc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_ten_at), &tree));
      g_gnu_malloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      g_gnu_malloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
  }
#endif
  PASS();
}

/**
 * @brief Completes 100% line and branch coverage across `c_lowering_modern.c`
 * (`_Thread_local` / `_Alignas` profile edges) and `c_lowering_legacy.c`
 * (MSVC_MODERN positional anonymous aggregate init, syntactic compound-literal
 * typedef disambiguation, `__const`/`__const__` aggregate stripping, wide
 * string & multi-declarator char-array hoisting, 2D array hoisting, and
 * multi-token semicolon hoisting).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_modern_and_legacy_100pct_completion(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;

  /* 1. `c_lowering_modern.c:3067-3096`: `__thread`/`_Thread_local` under NULL
        config, ISO_C99, and ISO_C11; `_Alignas` under ISO_C99 including
        non-paren, short EOF, unclosed paren, and `g_cdd_step_fail`. */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "__thread int g_t1;\n_Thread_local int g_t2;\n"
                              "_Alignas(16) int g_a1;\n"),
                          &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                             "__thread int g_tl_c11;\n"
                                             "_Alignas(16) int g_a_c11;\n"),
                                         &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;
#ifdef CDD_BUILD_TESTS
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("__thread int g_tl_c11;\n"),
                          &tree));
  g_gnu_replace_fail = 1;
  ASSERT_NEQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  g_gnu_replace_fail = 0;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;
#endif

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("__thread int g_t1;\n"
                                                  "_Alignas int g_nop;\n"
                                                  "_Alignas(16\n"),
                          &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("_Alignas(1)"), &tree));
  tree->base_tokens->size = 1;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  tree->base_tokens->size = 4;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 60; fk++) {
      cdd_c_error_t frc;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                                 "_Alignas((16)) int g_al;\n"),
                                             &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      frc = cdd_transform_c_lowering(tree, &cfg);
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }
  }
#endif

  /* 2. `c_lowering_legacy.c:2841, 2863-2877`: WATCOM (`is_legacy_c89 == 1`,
        `native_anon == 1`) non-constant positional initializer on struct with
        nested anonymous union/struct (both unnamed leaf and named leaf)! */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  {
    static const char k_mod_anon[] =
        "struct HasAnon {\n"
        "  struct { struct { int named_leaf; }; int mid; };\n"
        "  int tail;\n"
        "};\n"
        "int f_mod_anon(int v) {\n"
        "  struct HasAnon h = { v, 2 };\n"
        "  return h.tail;\n"
        "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_mod_anon), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
#ifdef CDD_BUILD_TESTS
    {
      int fk;
      for (fk = 1; fk <= 450; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_mod_anon), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 300; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_mod_anon), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
#endif
  }

  /* Direct `c_lower_legacy_passes` on `__const` / `__const__` local structs so
     `c_lower_modern_passes` does not pre-rewrite `__const` -> `const` */
  {
    struct c_lowering_ctx_t lctx;
    static const char k_raw_const[] =
        "struct SevenCh { int x; };\n"
        "struct NineChars { int x; };\n"
        "int f_rc(int v) {\n"
        "  const int carr[2] = { v, 1 };\n"
        "  __const struct SevenCh s1 = { v }, s1b = { v };\n"
        "  __const__ struct NineChars s2 = { v };\n"
        "  return carr[0] + s1.x + s1b.x + s2.x;\n"
        "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_raw_const), &tree));
    memset(&lctx, 0, sizeof(lctx));
    lctx.tree = tree;
    lctx.config = &cfg;
    lctx.is_legacy_c89 = 1;
    lctx.is_iso_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info(tree, &lctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, c_lower_legacy_passes(&lctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
#ifdef CDD_BUILD_TESTS
    {
      int fk;
      for (fk = 1; fk <= 20; fk++) {
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_raw_const), &tree));
        memset(&lctx, 0, sizeof(lctx));
        lctx.tree = tree;
        lctx.config = &cfg;
        lctx.is_legacy_c89 = 1;
        lctx.is_iso_c89 = 1;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_build_semantic_info(tree, &lctx.sem_env));
        g_gnu_replace_fail = fk;
        frc = c_lower_legacy_passes(&lctx);
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS)
          break;
      }
    }
#endif
  }

  /* 3. `c_low_is_syntactic_cl_typedef`, `__const`/`__const__` local struct,
        compound-literal continuations, wide/multi char arrays, 2D array
        hoisting, and `st_e->length > 1` semicolon hoisting under C89 */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  cfg.target_c89 = 1;
  {
    static const char *const k_leg_parts[] = {
        "enum { MY_EC_CL = 1 };\n"
        "struct SConst { int x; };\n"
        "int fn_sym_cl(int a) { return a; }\n"
        "void sink_cl(int a, ...);\n"
        "int test_leg_cov(int v) {\n"
        "  typedef struct SConst LocalTd;\n"
        "  __const struct SConst sc1 = { v };\n"
        "  __const__ struct SConst sc2 = { v };\n"
        "  struct SConst * const scp = 0;\n"
        "  int var_sym_cl = 0;\n"
        "  int arr[4];\n",
        "  LocalTd lt = (const LocalTd){ 1 };\n"
        "  v++;\n"
        "  sink_cl(1, (ExtClTd){ 0 }, (ExtClTd){ 0 });\n"
        "  arr[0] = (ExtClTd){ 0 }.f;\n"
        "  arr[1] = (ExtClTd *){ 0 }->f;\n"
        "  arr[2] = arr[(ExtClTd){ 0 }];\n"
        "  { ExtClTd e_in = { (ExtClTd){ 0 } }; v += (e_in.f); }\n"
        "  v += ((ExtClTd){ 0 } ? 1 : 0);\n"
        "  v += (v ? (ExtClTd){ 0 } : 0);\n"
        "  v += (ExtClArr[2]){ 1, 2 }[0];\n",
        "  v += (const ExtClPtr * const){ 0 } != 0;\n"
        "  wchar_t ws[8] = L\"hi\";\n"
        "  char s1[4] = \"a\", s2[4] = \"b\";\n"
        "  char *parr[2] = 0;\n"
        "  int na1[2] = v;\n"
        "  int na2[2] = (v);\n"
        "  int na3[2] = fn_sym_cl(v);\n"
        "  int mat[2][2] = { { 1, 2 }, { 3, 4 } };\n"
        "  return sc1.x + sc2.x + (scp != 0) + var_sym_cl + lt.x + ws[0] + "
        "s1[0] + s2[0] + (parr[0] != 0) + na1[0] + na2[0] + na3[0] + "
        "mat[0][0] + v;\n"
        "}\n"};
    char k_leg_cov[1536];
    static const char k_cl_edges[] =
        "enum { EC_E = 1 };\n"
        "int fn_e(void) { return 0; }\n"
        "void f_cl_edges(int var_e) {\n"
        "  (void){ 0 };\n"
        "  (void *){ 0 };\n"
        "  (void + 1){ 0 };\n"
        "  (123){ 0 };\n"
        "  (ExtBad + 1){ 0 }, (ExtBad + 1){ 0 }.f;\n"
        "  (ExtBad + 1){ 0 }->f;\n"
        "  (ExtBadBr[2){ 0 };\n"
        "  WRAP_MAC(ExtPref){ 0 };\n"
        "  (var_e){ 0 };\n"
        "  (EC_E){ 0 };\n"
        "  (fn_e){ 0 };\n"
        "  var_e++;\n"
        "  (ExtPlus){ 0 } + 1;\n"
        "  (ExtOther){ 0 } ^ 1;\n"
        "  int post_bad_cl = var_e;\n"
        "  if (post_bad_cl) { int inner_d = 1; var_e += inner_d; }\n"
        "}\n";
    CDD_SNPRINTF(k_leg_cov, sizeof(k_leg_cov), "%s%s%s", k_leg_parts[0],
                 k_leg_parts[1], k_leg_parts[2]);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_leg_cov), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_cl_edges), &tree));
    /* Also test wiped token inside `(const ExtTd)` */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Unclosed `{` and EOF after `}` on syntactic compound literal + `st_e`
       with `length > 1` semicolon */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("(ExtEof){ 0 }"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("(ExtUnc){ 0 }"), &tree));
    tree->base_tokens->size--;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    tree->base_tokens->size++;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f_w1(void) { (ExtWipe pad_w *){ 0 }; }"),
                            &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].length == 5 &&
            memcmp(tree->base_tokens->tokens[ti].start, "pad_w", 5) == 0) {
          tree->base_tokens->tokens[ti].length = 0;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "void f_semi2(int x) { x++; int y = x, z = x; }"),
                      &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_SEMICOLON &&
            ti > 10) {
          tree->base_tokens->tokens[ti].start = (const uint8_t *)"; ";
          tree->base_tokens->tokens[ti].length = 2;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

#ifdef CDD_BUILD_TESTS
    {
      static const char k_str_hoist_oom[] =
          "void f_sh(int v) {\n"
          "  v++;\n"
          "  char a[4] = \"x\", b[4] = \"y\";\n"
          "  (const ExtTdArr[2]){ 1, 2 };\n"
          "}\n";
      static const char k_semi_oom[] =
          "void f_so(int x) { x++; int y = x, z = x; }\n";
      int fk;
      for (fk = 1; fk <= 550; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_str_hoist_oom), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 750; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_str_hoist_oom), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 450; fk++) {
        int rem = 0;
        size_t ti;
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_semi_oom), &tree));
        for (ti = 0; ti < tree->base_tokens->size; ti++) {
          if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_SEMICOLON &&
              ti > 10) {
            tree->base_tokens->tokens[ti].start = (const uint8_t *)"; ";
            tree->base_tokens->tokens[ti].length = 2;
          }
        }
        CDD_STEP_FAIL_BEGIN(fk);
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 650; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_cl_edges), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        frc = cdd_transform_c_lowering(tree, &cfg);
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
  PASS();
}

/**
 * @brief Verifies Workstream 3 (`5.3`, `5.7`) `[[noreturn]]` / `_Noreturn`
 * postfix normalization and non-`void` MSVC `C4646` omission, `restrict` /
 * `__restrict` / `__restrict__` lowering, and duplicate `STATIC` / `inline` /
 * `__forceinline` prevention across split-brace conditionals and `-I` headers.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_ws3_noreturn_restrict_and_inline_hygiene(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  const char *inc_d[3];
  char *out = NULL;
  FILE *fh = NULL;
  static const char k_hdr[] =
      "#ifndef C_LOW_WS3_ST_H\n"
      "#define C_LOW_WS3_ST_H\n"
      "\n"
      "#\n"
      "int hdr_non_pp_decl;\n"
      " \t#define\n"
      "#define_bad 1\n"
      "#define WS3_HDR_STATIC \\\r\n  abcdef abcdefgh static\r\n"
      "#define WS3_HDR_EXT \\\n  abcdefghij abcdefghijklm extern\n"
      "#define WS3_HDR_INL1 inline\n"
      "#define WS3_HDR_INL2 __inline\n"
      "#define WS3_HDR_INL3 __inline__\n"
      "#define WS3_HDR_FINL __forceinline\n"
      "#define WS3_HDR_AI always_inline";
  static const char k_hdr_cr[] = "#define WS3_CR_EOF 1 \\\r";
  static const char k_hdr_bs[] = "#define WS3_BS_EOF 1 \\";
  static const char k_s1[] = "#include <stdio.h>\n"
                             "#include \"missing_ws3_hdr.h\"\n"
                             "#include \"c_low_ws3_cr.h\"\n"
                             "#include \"c_low_ws3_bs.h\"\n"
                             "#include \"c_low_ws3_st.h\"\n"
                             "#define KEEP_RESTR(x) int x;\n"
                             "#define TU_ST_MAC static\n"
                             "#define TU_INL_MAC __inline__\n"
                             "KEEP_RESTR(restrict)\n"
                             "#ifdef SPLIT_COND\n"
                             "int pre_split(int a) {\n"
                             "#else\n"
                             "int pre_split(int a) {\n"
                             "#endif\n"
                             "  return a > 0 ? 1 : 0;\n"
                             "}\n";
  static const char k_s2[] =
      "void exraise_post(int code) _Noreturn;\n"
      "void exraise_attr(int code) [[noreturn]];\n"
      "[[maybe_unused]] void mu_nr_fn(int c) _Noreturn;\n"
      "__declspec(noinline) void ten_fn_nam(int c) _Noreturn;\n"
      "__attribute__((noinline)) void thirteen_name(int c) _Noreturn;\n"
      "char ch_nr_fn(int c) _Noreturn;\n"
      "_Noreturn static int sh_open_fail(const char *s);\n"
      "[[noreturn]] void *die_ptr(int n);\n";
  static const char k_s2b[] =
      "void (*fp_nr_v)(void) _Noreturn;\n"
      "_Noreturn int non_fn_nr_v;\n"
      "_Noreturn struct S_nr_tag { int a; };\n"
      "WS3_HDR_STATIC inline int hdr_stat_fn(int v) { return v + 1; }\n"
      "WS3_HDR_EXT inline int hdr_ext_fn(int v) { return v; }\n"
      "WS3_HDR_STATIC WS3_HDR_FINL inline int hdr_finl_fn(int v) { return v; "
      "}\n"
      "static WS3_HDR_INL1 WS3_HDR_INL2 WS3_HDR_INL3 WS3_HDR_AI inline int "
      "hdr_all_inl(int v) { return v; }\n";
  static const char k_s3[] =
      "TU_ST_MAC inline int tu_st_fn(int x) { return x; }\n"
      "static TU_INL_MAC inline int tu_inl_fn(int x) { return x; }\n"
      "STATIC\n"
      "#ifdef OPT_G\n"
      "#endif\n"
      "__inline__ int pp_mid_inl(int x) { return x; }\n"
      "static __inline __forceinline int dup_proto(int x);\n"
      "static __inline __forceinline int dup_def(int x) { return x; }\n"
      "static inline __forceinline int dup_inl_proto(int x);\n";
  static const char k_s4a[] =
      "__inline__ __forceinline int us2_finl_proto(int x);\n"
      "__forceinline inline int finl_first_proto(int x);\n"
      "inline __inline int inl_us1_proto(int x);\n"
      "inline __inline__ int inl_us2_proto(int x);\n"
      "inline __forceinline int unqual_finl_proto(int x);\n"
      "inline __forceinline int unqual_finl_def(int x) { return x; }\n";
  static const char k_s4b[] = "inline int plain_inl_proto(int x);\n"
                              "__inline int raw_us_proto(int x);\n"
                              "__inline int raw_us_def(int x) { return x; }\n"
                              "#undef SOME_UND\n"
                              "void after_und_nr(void) _Noreturn;\n"
                              "#undef SOME_UND2\n"
                              "inline int after_undef_fn(int x) { return x; }\n"
                              "void r_fn(char *restrict a, char *__restrict b, "
                              "char *__restrict__ c);\n";
  char full_src[4096];
  static const cdd_target_msvc_profile_t k_profs[] = {
      CDD_TARGET_PROFILE_MSVC_MODERN, CDD_TARGET_PROFILE_MSVC_LEGACY,
      CDD_TARGET_PROFILE_ISO_C99, CDD_TARGET_PROFILE_ISO_C89,
      CDD_TARGET_PROFILE_WATCOM};
  size_t pi;

#if defined(_MSC_VER)
  if (fopen_s(&fh, "c_low_ws3_st.h", "wb") != 0)
    fh = NULL;
#else
  fh = fopen("c_low_ws3_st.h", "wb");
#endif
  ASSERT(fh != NULL);
  fwrite(k_hdr, 1, strlen(k_hdr), fh);
  fclose(fh);

#if defined(_MSC_VER)
  if (fopen_s(&fh, "c_low_ws3_cr.h", "wb") != 0)
    fh = NULL;
#else
  fh = fopen("c_low_ws3_cr.h", "wb");
#endif
  ASSERT(fh != NULL);
  fwrite(k_hdr_cr, 1, strlen(k_hdr_cr), fh);
  fclose(fh);

#if defined(_MSC_VER)
  if (fopen_s(&fh, "c_low_ws3_bs.h", "wb") != 0)
    fh = NULL;
#else
  fh = fopen("c_low_ws3_bs.h", "wb");
#endif
  ASSERT(fh != NULL);
  fwrite(k_hdr_bs, 1, strlen(k_hdr_bs), fh);
  fclose(fh);

  CDD_SNPRINTF(full_src, sizeof(full_src), "%s%s%s%s%s%s", k_s1, k_s2, k_s2b,
               k_s3, k_s4a, k_s4b);
  inc_d[0] = "";
  inc_d[1] = "no_such_ws3_inc_dir";
  inc_d[2] = ".";

  for (pi = 0; pi < sizeof(k_profs) / sizeof(k_profs[0]); pi++) {
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = k_profs[pi];
    cfg.include_dirs = inc_d;
    cfg.num_include_dirs = 3;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(full_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* Zero postfix `_Noreturn` or `[[noreturn]]` on any profile */
    ASSERT(strstr(out, ") _Noreturn") == NULL);
    ASSERT(strstr(out, "[[noreturn]]") == NULL);
    /* Zero duplicate `static` after `WS3_HDR_STATIC` or `STATIC` */
    ASSERT(strstr(out, "WS3_HDR_STATIC static") == NULL);
    ASSERT(strstr(out, "STATIC\n#ifdef OPT_G\n#endif\nstatic") == NULL);
    /* Zero duplicate `__inline __forceinline` on lowered profiles */
    if (k_profs[pi] != CDD_TARGET_PROFILE_ISO_C99) {
      ASSERT(strstr(out, "__inline __forceinline") == NULL);
    }

    if (k_profs[pi] == CDD_TARGET_PROFILE_MSVC_MODERN ||
        k_profs[pi] == CDD_TARGET_PROFILE_MSVC_LEGACY) {
      ASSERT(strstr(out, "__declspec(noreturn) void exraise_post") != NULL);
      ASSERT(strstr(out, "__declspec(noreturn) void exraise_attr") != NULL);
      /* Non-void functions omit `__declspec(noreturn)` (`C4646`) */
      ASSERT(strstr(out, "__declspec(noreturn) static int sh_open_fail") ==
             NULL);
      ASSERT(strstr(out, "__declspec(noreturn) void *die_ptr") == NULL);
      ASSERT(strstr(out, "char *__restrict a") != NULL);
      ASSERT(strstr(out, "char *__restrict b") != NULL);
      ASSERT(strstr(out, "char *__restrict c") != NULL);
    } else if (k_profs[pi] == CDD_TARGET_PROFILE_ISO_C99) {
      ASSERT(strstr(out, "_Noreturn void exraise_post") != NULL);
      ASSERT(strstr(out, "_Noreturn void exraise_attr") != NULL);
      ASSERT(strstr(out, "char *restrict c") != NULL);
    } else {
      ASSERT(strstr(out, "__restrict") == NULL);
    }

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* Edge cases: token-0 postfix noreturn, `{` boundary, `#define` boundary,
   * EOF without `;`, `(_Noreturn);`, non-fn `inline int v;`, NULL include_dirs,
   * unterminated `#include "`, and ISO C89 legacy `_Noreturn`. */
  {
    static const char *const k_edges[] = {
        "void f0_nr(void) _Noreturn;\n",
        "[[maybe_unused]] void mu0_nr(void) _Noreturn;\n",
        "void wrap_b(void) { void f_lb(void) _Noreturn; }\n",
        "#define E_M1 1\nvoid f_pp_nr(void) _Noreturn;\n",
        "_Noreturn int eof_var_no_semi",
        "(_Noreturn);\n",
        "inline int non_fn_inl_var;\n",
        "#include <stdio.h>\ninline int af_inc(int x) { return x; }\n"
        "#define AF_DEF 1\ninline int af_def(int x) { return x; }\n",
        "typedef int ty_len10_t;\ntypedef int ty_len13_type;\n"
        "double inline f_d6(void) { return 0.0; }\n"
        "unsigned inline f_u8(void) { return 0u; }\n"
        "ty_len10_t inline f_t10(void) { return 0; }\n"
        "ty_len13_type inline f_t13(void) { return 0; }\n",
        "#include \"unterm_inc\n#include \"c_low_ws3_st.h\"\n"
        "UNKNOWN_Q_WS3 inline int f_unq(int x) { return x; }\n"};
    size_t ei;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    for (ei = 0; ei < sizeof(k_edges) / sizeof(k_edges[0]); ei++) {
      cfg.include_dirs =
          (ei + 1 == sizeof(k_edges) / sizeof(k_edges[0])) ? inc_d : NULL;
      cfg.num_include_dirs = cfg.include_dirs ? 3u : 0u;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_edges[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    {
      struct c_lowering_ctx_t lctx;
      memset(&lctx, 0, sizeof(lctx));
      lctx.config = &cfg;
      lctx.is_msvc = 0;
      lctx.is_legacy_c89 = 1;
      lctx.is_iso_c89 = 1;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str("_Noreturn void f_l89(void);\n"), &tree));
      lctx.tree = tree;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &lctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, c_lower_legacy_passes(&lctx));
      C_CDD_FREE(lctx.atomic_vars);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

#ifdef CDD_BUILD_TESTS
  {
    static const char k_flt_nr[] = "void fp1(void) [[noreturn]];\n"
                                   "void fp2(void) _Noreturn;\n"
                                   "__restrict__ char *rp_v;\n";
    static const char k_flt_hdr[] =
        "#include \"c_low_ws3_st.h\"\n"
        "WS3_HDR_STATIC inline int f_flt(int x) { return x; }\n";
    int fk;
    size_t m_i;
    for (m_i = 0; m_i < 2; m_i++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = (m_i == 0) ? CDD_TARGET_PROFILE_MSVC_MODERN
                                      : CDD_TARGET_PROFILE_ISO_C99;
      for (fk = 1; fk <= 160; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_flt_nr), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_flt_nr), &tree));
        g_cdd_alloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.include_dirs = inc_d;
    cfg.num_include_dirs = 3;
    for (fk = 1; fk <= 260; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_flt_hdr), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      frc = cdd_transform_c_lowering(tree, &cfg);
      rem = g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 140; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_flt_hdr), &tree));
      g_cdd_alloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }

    for (fk = 1; fk <= 40; fk++) {
      struct c_lowering_ctx_t lctx;
      cdd_c_error_t frc;
      memset(&lctx, 0, sizeof(lctx));
      lctx.config = &cfg;
      lctx.is_msvc = 1;
      lctx.is_legacy_c89 = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "_Noreturn __inline__ void leg_nr_fn(void) "
                                  "{}\n"),
                              &tree));
      lctx.tree = tree;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &lctx.sem_env));
      CDD_STEP_FAIL_BEGIN(fk);
      frc = c_lower_legacy_passes(&lctx);
      CDD_STEP_FAIL_BEGIN(0);
      C_CDD_FREE(lctx.atomic_vars);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS)
        break;
    }

    /* Conditional-only block-local variable silencing (`#ifdef` / `#ifndef`) */
    {
      static const char k_cond_p1[] =
          "typedef int my_opt_td;\n"
          "struct OptS { int optval; };\n"
          "void unk_call_opt(int v);\n"
          "int g_top_opt = 1;\n"
          "int f_cond_opt(struct OptS *sp) {\n"
          "  ;\n"
          "  [[nodiscard]] int optval = 1;\n"
          "  struct OptS sv;\n"
          "  const my_opt_td *tv = 0;\n"
          "  int uncond_v = 2;\n"
          "  int plain_u = 3;\n"
          "  int arr_d[2];\n"
          "  int "
          "llllllllllllllllllllllllllllllllllllllllllllllllllllllllllllllll = "
          "0;\n"
          "  llllllllllllllllllllllllllllllllllllllllllllllllllllllllllllllll"
          "(1);\n";
      static const char k_cond_p2[] =
          "  unk_call_opt(sp->optval + (*sp).optval);\n"
          "  *sp = (struct OptS){ 0 };\n"
          "  for (int fj = 0; fj < 1; fj++) { plain_u += fj; }\n"
          "#ifdef IP_BIND_ADDRESS_NO_PORT\n"
          "#ifndef INNER_OPT_G\n"
          "  unk_call_opt(optval + (int)sizeof(optval));\n"
          "#endif\n"
          "#endif\n"
          "#ifndef NO_SV_G\n"
          "  unk_call_opt(sv.optval);\n"
          "#endif\n"
          "#ifdef USE_TV_G\n"
          "  if (tv != 0) { unk_call_opt(*tv); }\n"
          "#endif\n";
      static const char k_cond_p3[] = "#ifdef OPT_UNCOND_G\n"
                                      "  int k8_guarded = 4;\n"
                                      "  uncond_v++;\n"
                                      "#else\n"
                                      "#endif\n"
                                      "#ifdef OPT_K8_USE\n"
                                      "  unk_call_opt(k8_guarded);\n"
                                      "#endif\n"
                                      "  (void)arr_d;\n"
                                      "  return uncond_v + plain_u;\n"
                                      "}\n";
      char k_cond_loc[1024];
      char *cout = NULL;
      size_t saved_n = 0;
      size_t tr_k;
      int sn_len = CDD_SNPRINTF(k_cond_loc, sizeof(k_cond_loc), "%s%s%s",
                                k_cond_p1, k_cond_p2, k_cond_p3);
      ASSERT(sn_len > 0);
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_cond_loc), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      saved_n = tree->base_tokens->size;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &cout));
      ASSERT(strstr(cout, "(void)optval;\n#ifdef IP_BIND_ADDRESS_NO_PORT") !=
             NULL);
      ASSERT(strstr(cout, "(void)sv;\n#ifndef NO_SV_G") != NULL);
      ASSERT(strstr(cout, "(void)tv;\n#ifdef USE_TV_G") != NULL);
      ASSERT(strstr(cout, "(void)uncond_v;") == NULL);
      ASSERT(strstr(cout, "(void)plain_u;") == NULL);
      ASSERT(strstr(cout, "(void)k8_guarded;") == NULL);
      free(cout);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      for (tr_k = 1; tr_k < saved_n; tr_k++) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_cond_loc), &tree));
        tree->base_tokens->size = saved_n - tr_k;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        tree->base_tokens->size = saved_n;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
      for (fk = 1; fk <= 500; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_cond_loc), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_cond_loc), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_cond_loc), &tree));
        g_gnu_replace_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif

  remove("c_low_ws3_st.h");
  remove("c_low_ws3_cr.h");
  remove("c_low_ws3_bs.h");
  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_C_LOWERING_WS3_HYGIENE_H */
