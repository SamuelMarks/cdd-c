/**
 * @file test_c_lowering_legacy_branches.h
 * @brief Modern/legacy branch completion and cross-pass int128 pipeline tests
 * for c_lowering.
 */
#ifndef TEST_CDD_TRANSFORM_C_LOWERING_LEGACY_BRANCHES_H
#define TEST_CDD_TRANSFORM_C_LOWERING_LEGACY_BRANCHES_H

/* clang-format off */
#include "transformers/c_lowering/test_c_lowering.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Unit test test_c_lowering_modern_branch_completion.
 * @return Greatest test result.
 */
TEST test_c_lowering_modern_branch_completion(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  int fi;

  /* 1. Helper edge calls: c_low_prepend_root(empty_root_null, NULL),
        c_low_slice_text(cap==0), detached wiped & unwiped tokens in span */
  {
    cdd_cst_tree_t t_no_root;
    char sb[8];
    memset(&t_no_root, 0, sizeof(t_no_root));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              c_low_prepend_root(&t_no_root, "int x;"));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int x;"), &tree));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, c_low_prepend_root(tree, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              c_low_slice_text(tree->base_tokens->tokens, 0, 1, sb, 0));
    ASSERT_EQ(CDD_C_SUCCESS, c_low_slice_text(tree->base_tokens->tokens, 2, 1,
                                              sb, sizeof(sb)));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Detached wiped (length == 0) token inside span */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("[[ a b c ]] int x;"), &tree));
    /* Detach `a` (wiping length=0) from CST node */
    {
      size_t cidx = 0;
      cdd_cst_node_t *pn = NULL;
      if (cdd_cst_find_node_for_token(tree->root, &tree->base_tokens->tokens[2],
                                      &cidx, &pn) == CDD_C_SUCCESS &&
          pn) {
        tree->base_tokens->tokens[2].length = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_remove_child(pn, cidx));
      }
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. C23 attributes, digit separators, thread_local, array params, VLAs */
  {
    const char *m1 =
        "#include <stdckdint.h>\n"
        "enum E { EV_C = 4 };\n"
        "thread_local int id_twelve_ch = 0;\n"
        "[[_abcd]] [[__ab_]] [[__abc__]] [[gnu:one]] [[gnu::123]] [[123]] "
        "int g_at;\n"
        "int f_ap1(int a[static 4], int b[__restrict 4], int c[restrict 4],\n"
        "          int d[const 4], int e[volatile 4], int m[2][3]);\n"
        "int f_ap2(int n, int a[n][n], int b[sizeof(int)], int "
        "c[sizeof((int))],\n"
        "          int d[sizeof n], int e[EV_C], int (fp)[4], [4],\n"
        "          int p5[id5ch], int p6[id_6ch], int p8[id_8char], int "
        "p10[id_10chars]);\n";
    const char *m2 = "void f_void_helper(void) {}\n"
                     "void f_vla_void(int n) {\n"
                     "  int a[n];\n"
                     "  if (n == 1) return f_void_helper();\n"
                     "  return;\n"
                     "}\n"
                     "int f_vla_edges(int n, int **pp, int x) {\n"
                     "  typedef int t6name;\n"
                     "  t6name b_vla[n];\n"
                     "  int a[n];\n"
                     "  int *p_vla[n];\n"
                     "  int fixed_arr[4];\n"
                     "  { int br_vla[n]; } x = *pp[n];\n"
                     "  if (*pp[n]) {}\n"
                     "  x = x + *pp[n] - *pp[n];\n";
    const char *m3 =
        "  int s0 = (int)sizeof fixed_arr[0] + (int)sizeof(x);\n"
        "  int s1 = (int)sizeof(fixed_arr);\n"
        "  int s2 = (int)sizeof(int);\n"
        "  int s3 = (int)sizeof + 1;\n"
        "  for (x = 0; x < 2; x++) ) ;\n"
        "  if (x == 9) break;\n"
        "  switch (x) { default: { int sv[n]; continue; } }\n"
        "  while (x > 0) { int wv[n]; if (x == 1) break + 1; break; }\n"
        "  return s0 + s1 + s2 + s3 + a[0] + b_vla[0] + (p_vla[0] != 0);\n"
        "}\n";
    char m_buf[3072];
    CDD_SNPRINTF(m_buf, sizeof(m_buf), "%s%s%s", m1, m2, m3);

    /* Test across Modern MSVC (HYBRID), ISO C89, and C99/default profiles */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.vla_mode = CDD_VLA_MODE_HYBRID;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(m_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.vla_mode = CDD_VLA_MODE_ALLOCA;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(m_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "[[noreturn]] [[fallthrough]] [[__abc_d]] void "
                                "f_nr(int a[restrict 4]);\n"
                                "restrict int *gp;\n"
                                "_Thread_local int gtl;\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Void VLA return OOM sweep (hits L804-811!) */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.vla_mode = CDD_VLA_MODE_MALLOC;
    {
      int saw_rep_err = 0;
      int saw_mal_err = 0;
      for (fi = 1; fi <= 8; fi++) {
        cdd_c_error_t rc_v;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(
                                    "void f_vr(int n) { int a[n]; return; }"),
                                &tree));
        g_gnu_replace_fail = fi;
        rc_v = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_replace_fail = 0;
        if (rc_v == CDD_C_ERROR_MEMORY)
          saw_rep_err = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_v);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(
                                    "void f_vr(int n) { int a[n]; return; }"),
                                &tree));
        g_gnu_malloc_fail = fi;
        rc_v = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_malloc_fail = 0;
        if (rc_v == CDD_C_ERROR_MEMORY)
          saw_mal_err = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_v);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
      ASSERT_EQ(1, saw_rep_err);
      ASSERT_EQ(1, saw_mal_err);
    }
  }

  /* 3. Complex & Atomic exhaustive operator / boundary / OOM cases */
  {
    const char *ca1a =
        "#include <complex.h>\n"
        "void f_ca(float _Complex f1, float _Complex f2, float _Complex f3,\n"
        "          double _Complex z1, double _Complex z2, double _Complex "
        "z3,\n"
        "          long double _Complex lz, long int_not_long_dbl _Complex "
        "oz,\n"
        "          int cond) {\n"
        "  float _Complex fw = 1.0Fi + 2.0fJ + 3.0I + 4.0j;\n";
    const char *ca1b =
        "  double r = creal(z1) + cimag(z1) + crealf(f1) + cimagf(f1);\n"
        "  fw = conjf(f1); z1 = conj(z2);\n"
        "  fw = 1.0f + 1.0f / f3; z1 = 1.0 + 1.0 / z3;\n"
        "  z1 = 1.0 + 1.0 * z3; cond = (1.0 == 1.0 + z3) + (1.0 == 1.0 - z3);\n"
        "  fw = (f1 + f2) + (f2 - f3);\n"
        "  z1 = z1 + (z2 / z3) - (z1 * z2);\n";
    const char *ca2a =
        "  int ia = 1, ib = 2;\n"
        "  int awm_cmake = 0, awm_cadd = 0, awm_csub = 0, awm_cmul = 0, "
        "awm_cdiv = 0;\n"
        "  z1 = cond ? z1 + z2 : z2 + z3;\n"
        "  cond = (z1 + z2 ? 1 : 0);\n"
        "  { int b0 = 0; } z1 + z2;\n"
        "  z1 = z1 + z2, z2 + z3;\n"
        "  cond = (ia == ib + z2); cond = (ia != ib + z2);\n"
        "  cond = (z1 + ia == ib); cond = (z1 + ia != ib);\n";
    const char *ca2b =
        "  int awm_cmakeX = 0, awm_caddX = 0;\n"
        "  cond = (0 | z1 + z2 | 0) + (1 & z1 + z2 & 1) + (1 % z1 + z2 % 1);\n"
        "  z1 = @ 1 + z1; z1 = z1 + z2 @;\n"
        "  z1 = ia - ib * z2; z1 = z1 + ia - ib;\n"
        "  { z1 + z2 } z1 + ;\n"
        "  z1 = awm_cmake + z1; z1 = z1 + awm_cmake; z1 = awm_cadd + z1;\n"
        "  z1 = awm_cmakeX + z1; z1 = z1 + awm_cmakeX;\n"
        "  z1 = awm_caddX + z1; z1 = z1 + awm_caddX;\n"
        "  fw = f1 + (f2 + f3); fw = f1 + 1.0fJ;\n"
        "  z1 = z1 + awm_csub; z1 = z1 + awm_cmul; z1 = z1 + awm_cdiv;\n"
        "  z1 = 0X1i + 01i + 1i; z1 = z1 + 1.0; z1 = f1 + z2;\n";
    const char *ca3a = "  _Atomic int ax = 1, ay = 2;\n"
                       "  _Atomic(int) *ap = 0;\n"
                       "  struct { int ax; } sa;\n"
                       "  int arr[4]; int nx = 0;\n"
                       "  { *ax; }\n"
                       "  sa.ax = 1; ++nx; -nx; + + ax; ax + +; ax + = 1;\n"
                       "  --ax; ax--;\n"
                       "  ax -= 1; ax |= 2; ax &= 3; ax ^= 4; ax *= 2;\n";
    const char *ca3b =
        "  ax += arr[0]; ax = arr[0];\n"
        "  (ax += 1, ax = 2, nx = 0);\n"
        "  arr[(ax = 1)] = arr[(ax += 1)];\n"
        "  { ax = 1 } { ax += 1 }\n"
        "  if (cond) return (z1 == z2);\n"
        "  return 0;\n"
        "}\n"
        "_Complex double f_creal_ret(double _Complex z1) { return z1 + z1; }\n"
        "void f_atom_param(_Atomic int ap_v) { int y = ap_v; }\n";
    char ca_buf[3584];
    CDD_SNPRINTF(ca_buf, sizeof(ca_buf), "%s%s%s%s%s%s", ca1a, ca1b, ca2a, ca2b,
                 ca3a, ca3b);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ca_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* config == NULL on <complex.h> without complex vars (hits L1071 & L1213!)
     */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                               "#include <complex.h>\nint x;"),
                                           &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* With --with-auto-win-msvc on <complex.h> */
    cfg.with_auto_win_msvc = 1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                               "#include <complex.h>\nint x;"),
                                           &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    cfg.with_auto_win_msvc = 0;

    /* Wiped leading token `[[maybe_unused]] + z1;` and `[[maybe_unused]] z1 +
       z2;` at token 0 (hits L1248, L1251-1252, L1303-1304!) */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(
            az_span_create_from_str(
                "[[maybe_unused]] + 1; double _Complex z1, z2; void f(void){ "
                "[[maybe_unused]] z1 + z2; }"),
            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "[[maybe_unused]] + z1; double _Complex z1;"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* OOM on creal(z1) and atomic rvalue load cdd_pool_string_safe (L1717) */
    {
      int saw_rep_err = 0;
      int saw_alloc_err = 0;
      for (fi = 1; fi <= 32; fi++) {
        cdd_c_error_t rc_c;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str(
                    "double _Complex z1; double f(void){ return creal(z1); }"),
                &tree));
        g_gnu_replace_fail = fi;
        rc_c = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_replace_fail = 0;
        if (rc_c == CDD_C_ERROR_MEMORY)
          saw_rep_err = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_c);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "_Atomic int ax; int f(void){ return ax; }"),
                          &tree));
        g_cdd_alloc_fail = fi;
        rc_c = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_alloc_fail = 0;
        if (rc_c == CDD_C_ERROR_MEMORY)
          saw_alloc_err = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_c);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "_Atomic int ax; int f(void){ return ax; }"),
                          &tree));
        g_gnu_replace_fail = fi;
        rc_c = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_replace_fail = 0;
        if (rc_c != CDD_C_ERROR_MEMORY)
          ASSERT_EQ(CDD_C_SUCCESS, rc_c);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
      ASSERT_EQ(1, saw_rep_err);
      ASSERT_EQ(1, saw_alloc_err);
    }

    /* () {} at token 0 hits back == 0 in c_lower_vlas */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("() { int x; }"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 4. Large overflow/cap & EOF boundary snippets (>128 digit sep, >32 VLAs,
        >32 loops, >64 complex/atomic vars, >=95-char names, EOF fragments) */
  {
    char big_m[12288];
    size_t p = 0;
    int k;
    char id125[130];
    char sep140[160];
    memset(id125, 'V', 125);
    id125[125] = '\0';
    sep140[0] = '1';
    sep140[1] = '\'';
    memset(sep140 + 2, '9', 140);
    sep140[142] = '\0';

    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p,
                              "z1 + z2;\n"
                              "short _Complex z1, z2;\n"
                              "_Atomic int %s;\n"
                              "() { int v_anon[n]; return 1; }\n"
                              "int ) { int v_bad[n]; }\n"
                              "int g_sep = %s;\n"
                              "int f_lng_b(int %s, int a[%s]);\n"
                              "void %s(int n) { int a[n]; }\n"
                              "void f_many(int n) {\n"
                              "  for (({ int q = 1; }); 0; ) {}\n"
                              "  int %s[n];\n"
                              "  int init_vla[n] = { 0 };\n",
                              id125, sep140, id125, id125, id125, id125);
    /* >256-byte spaced multi-dim VLA expression */
    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "  int vbig[");
    for (k = 0; k < 45; k++)
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "n + ");
    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "1][");
    for (k = 0; k < 45; k++)
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "n + ");
    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "1];\n");
    for (k = 0; k < 34; k++) {
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "  int v%d[n];\n",
                                k);
    }
    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "  ");
    for (k = 0; k < 34; k++)
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "for(;0;){");
    for (k = 0; k < 34; k++)
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "}");
    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p, "\n");
    for (k = 0; k < 66; k++) {
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p,
                                "  double _Complex cz%d;\n", k);
    }
    p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p,
                              "  double _Complex %s, cz_fn(int);\n", id125);
    for (k = 0; k < 66; k++) {
      p += (size_t)CDD_SNPRINTF(big_m + p, sizeof(big_m) - p,
                                "  _Atomic int av%d, avb%d;\n", k, k);
    }
    p += (size_t)CDD_SNPRINTF(
        big_m + p, sizeof(big_m) - p,
        "  _Atomic int , %s, ;\n"
        "  _Atomic int { int b; };\n"
        "  int sz_other = (int)sizeof(n) + (int)sizeof(n + 1);\n"
        "  cz0 = cz1 + cz2 + cz3 + cz4 + cz5 + cz6 + cz7 + cz8 + cz9 + cz10 + "
        "cz11 + cz12 + cz13 + cz14 + cz15 + cz16 + cz17 + cz18;\n"
        "}\n",
        id125);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.vla_mode = CDD_VLA_MODE_MALLOC;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_m), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Valid-parse + base_tokens->size truncation by 1 token to exercise EVERY
       unclosed / EOF loop exit cleanly! */
    {
      static const char *const trunc_frags[] = {
          "[ [x]]",
          "[[nodiscard]]",
          "[[gnu::a]]",
          "int f(int a[static 4]);",
          "int f(int a[]);",
          "int f(int a[static 4][3]);",
          "int f(int a[static 4] + 1);",
          "void f(int n){ int a[n]; sizeof a; }",
          "void f(int n){ int a[n]; sizeof(a); }",
          "void f(int n){ int a[n]; return 1; }",
          "void f(int n){ while(1){ int a[n]; break; } }",
          "void f(int n){ int a[n][]; }",
          "void f(int n){ int a[n]; }",
          "{ [0]; }",
          "double _Complex g_top;",
          "signed _Complex g_sc;",
          "char double _Complex g_cdc;",
          "+ _Complex g_pc;",
          "_Complex g_bare_c;",
          "int g_cr0 = creal(1); double _Complex gz; int g_cr1 = creal;",
          "double _Complex gz; int g_cr2 = creal(gz);",
          "_Atomic(int) gx;",
          "_Atomic int gx;",
          "_Atomic int ax; void f(void){ ++ax; }",
          "_Atomic int ax; void f(void){ ax++; }",
          "_Atomic int ax; void f(void){ ax += 1; }",
          "_Atomic int ax; void f(void){ ax = 1; }",
          "_Atomic int ax; void f(struct S *sp){ sp->ax; &ax; int *ax; }",
          "double _Complex z1, z2; int g = z1 + z2;"};
      size_t qi;
      size_t cut;
      for (qi = 0; qi < sizeof(trunc_frags) / sizeof(trunc_frags[0]); qi++) {
        for (cut = 0; cut <= 4; cut++) {
          size_t orig_sz;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(trunc_frags[qi]), &tree));
          orig_sz = tree->base_tokens->size;
          if (cut > 0 && tree->base_tokens->size > cut) {
            tree->base_tokens->size -= cut;
          }
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
          tree->base_tokens->size = orig_sz;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
        }
      }
    }

    /* Mutate ']' inside param lists & ')' inside _Atomic(int) */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "int f1(int a[4]); int f2(int b[static 4][3]); "
                                "int f3(int c[, int d); _Atomic(int) gx;"),
                            &tree));
    {
      size_t ti;
      int rb_seen = 0;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RBRACKET) {
          rb_seen++;
          if (rb_seen == 1 || rb_seen == 3) {
            tree->base_tokens->tokens[ti].kind = CDD_TOKEN_IDENTIFIER;
          }
        } else if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RPAREN &&
                   ti > 0 &&
                   tree->base_tokens->tokens[ti - 1].kind ==
                       CDD_TOKEN_KEYWORD_INT) {
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_IDENTIFIER;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Stray '}' at cur_depth == 0 / brace_d == 0 and '{' at token 0 +
     * fsym->type_str == NULL */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "_Atomic int ax; + void f_nt(int n){ int "
                                "a[n]; }"),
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
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* int a[n]; at token 0..4 with '{' mutated to ';' after cur_depth = 1 */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("{ int a[n]; }"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Exhaustively exercises remaining branches and OOM error paths in
 * `c_lowering_legacy.c`.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_legacy_branch_completion(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  size_t si;
  int fi;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.msvc_ver = 1310;

  /* 1. tree->base_tokens == NULL and size == 0 guards */
  {
    cdd_token_list_t *saved_bt = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int x;"), &tree));
    saved_bt = tree->base_tokens;
    tree->base_tokens = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    tree->base_tokens = saved_bt;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(""), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. msvc_ver matrix (0, 1310, 1600, 1920) + Watcom + ISO C89 */
  {
    const int vers[] = {0, 1310, 1600, 1920};
    for (si = 0; si < sizeof(vers) / sizeof(vers[0]); si++) {
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
      cfg.msvc_ver = vers[si];
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "inline void fv(void) { const char *s = \"%zu %lld\"; "
                        "unsigned long long u = 1ULL + 2LL + 100; }"),
                    &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    cfg.msvc_ver = 1310;
  }

  /* 3. Deep 66-brace nesting + stray '}' + top-level '{' / '()' */
  {
    char deep[512];
    size_t p = 0;
    int k;
    p += (size_t)CDD_SNPRINTF(deep, sizeof(deep), "void fd(void) ");
    for (k = 0; k < 66; k++)
      deep[p++] = '{';
    p += (size_t)CDD_SNPRINTF(deep + p, sizeof(deep) - p,
                              " for (int i = 0; i < 1; i++) {} ");
    for (k = 0; k < 66; k++)
      deep[p++] = '}';
    deep[p] = '\0';
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(deep), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Stray '}' at brace_d == 0 via token mutation + () { __func__ } + ) { */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(
            az_span_create_from_str(
                "+ (void) { const char *f = __func__; } int (*fp(void))(int) { "
                "return 0; }"),
            &tree));
    tree->base_tokens->tokens[0].kind = CDD_TOKEN_RBRACE;
    tree->base_tokens->tokens[2].length = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("+ { int x; }"), &tree));
    tree->base_tokens->tokens[0].kind = CDD_TOKEN_RPAREN;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* `int a ) { int x; }` so i >= 2 and back reaches 0 without '(' */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int a(void) { int x; }"),
                            &tree));
    tree->base_tokens->tokens[2].kind = CDD_TOKEN_IDENTIFIER;
    tree->base_tokens->tokens[3].kind = CDD_TOKEN_IDENTIFIER;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* `+ () {}` with rp == i + 1 in c_lower_compound_literals */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("void f(int x) {}"), &tree));
    tree->base_tokens->tokens[1].kind = CDD_TOKEN_PLUS;
    tree->base_tokens->tokens[3].kind = CDD_TOKEN_RPAREN;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 4. Compound literals & const_init_expr exhaustive edges */
  {
    char id125[130];
    char cl_buf[2048];
    const char *cl_snips[] = {
        "(int){1};",
        "int g0; int *gp = &(int){1}; void f0(void){} int g1 = (int){2};",
        "void f_sz(void) { int s = sizeof(int){1}; sizeox(1); } int fr(void) "
        "{ return(1); }",
        "void f00(void){}",
        "{ int x = 1; }",
        "int x; { int y = 1; }",
        "void f_cl(void) { (int){1}; int s0 = 0; (int){2}; { int s1 = 0; } "
        "(int){3}; if ((1)) (int){4}; }",
        "void f_arr_cl(void) { int *p = (int[]){{1}, (2)}; int *q = "
        "(int[ ]){}; int *r = (int[2]){ , 1 }; int *z = (int[2]){}; }"};
    memset(id125, 'Z', 125);
    id125[125] = '\0';
    for (si = 0; si < sizeof(cl_snips) / sizeof(cl_snips[0]); si++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(cl_snips[si]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Post-parse token mutations for unclosed '(' / '()' / '(int){1' / 'x {' */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("(int)x;"), &tree));
    tree->base_tokens->tokens[2].kind = CDD_TOKEN_IDENTIFIER;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("(int){1};"), &tree));
    tree->base_tokens->tokens[5].kind = CDD_TOKEN_IDENTIFIER;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("(int){}"), &tree));
    tree->base_tokens->size = 4;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    tree->base_tokens->size = 5;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("void f(void){int a;}"), &tree));
    /* x { int a; }: make tokens[0]=IDENT "x", tokens[1]=LBRACE '{' */
    tree->base_tokens->tokens[0].kind = CDD_TOKEN_IDENTIFIER;
    tree->base_tokens->tokens[1].kind = CDD_TOKEN_LBRACE;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    CDD_SNPRINTF(cl_buf, sizeof(cl_buf),
                 "typedef int my_td_t;\n"
                 "enum MyE { E_C = 3 };\n"
                 "int g_ord_var = 7;\n"
                 "int %s = 1;\n"
                 "void f_ce(int sizeox) {\n"
                 "  int a1[2] = { sizeof((int)), sizeof 1 };\n"
                 "  int a2[2] = { E_C, (my_td_t)2 };\n"
                 "  int a3[2] = { g_ord_var, sizeox };\n"
                 "  int a4[2] = { sizeox, 1 };\n"
                 "  int a5[2] = { %s, 1 };\n"
                 "}\n",
                 id125, id125);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(cl_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 5. Designated initializers (file/static/local array, struct, union, 65
        fields, long path, bitfields, malformed syntax, and OOM) */
  {
    char big_st[4096];
    char id98[104];
    char fpath_chain[256];
    size_t p = 0;
    int k;
    const char *di_snips[] = {
        "struct Pt { int x; int y; }; const struct Pt cp = { .y = 2 }; "
        "static struct Pt sp = { .x = 1 };",
        "struct UnknownT ut = { .x = 1 }; struct EmptyS {}; struct EmptyS es "
        "= { .x = 1 }; void fu(void) { struct UnknownL ul = { .x = 1 }; }",
        "int dot_num = { .123 };",
        "int multi_d = { .x = 1 }, other_v;",
        "struct Pt { int x; int y; }; void f(int v) { struct Pt p = { 1, 2 }; "
        "struct Pt (p2) = { .x = v }; {} int a[2] = { [0] = 1 }; }",
        "void f(void) { [[maybe_unused]] int a[2] = { [0] = 1 }; }",
        "void f(int v) { static int sa[4] = { [2] = 5, [1] = 3, 4 }; int "
        "la[2] = { v, 1 }; }",
        "int ga[4] = { , [0] = 1 }; int gb[4] = { [0] }; int gc[4] = { [0 1] "
        "= 2 }; int gd[4] = { [0] + 2 };",
        "int ge[200] = { [127] = 1, 2 }; int gf[200] = { [130] = 1 }; int "
        "gg[200] = { [0] = 1, [130] = 2 }; int gh[4] = { [ ] = 1 };",
        "void f(int v) { int b1[3] = { , [0] = {1}, [1] = b1[0] }; int b3[2] "
        "= { [0] + 1 }; int b4[2] = { [[maybe_unused]] , [0] = 1 }; int b5[2] "
        "= { [0] }; }",
        "struct Pt { int x; int y; }; union U { int a; float b; }; union U gu "
        "= { .a = 1 }; void f(void) { static struct Pt s = { .y = 1 }; struct "
        "Pt c = { .y = 2 }; union U lu = { .a = 3 }; }",
        "int g_not_td = 0; struct Bf { int : 4; int x; }; void f(int v) { "
        "struct Bf b = { v, 2, 3 }; struct Bf b2 = { [[maybe_unused]] , .x = v "
        "}; struct Bf b3 = { .bad + v }; g_not_td nv = { .x = v }; }",
        "struct S1 { int a; }; struct S2 { int a[2]; int b; }; int g_arr[2]; "
        "struct S1 gs1 = { .zzz = 1 }; struct S2 gs2 = { , .a = {1}, .b = "
        "g_arr[0], 99 }; struct S2 gs3 = { ., . + 1 = 2, .a + 1 };",
        "struct S2g { int a[2]; int b; }; void f(int v, int *arr) { struct "
        "S2g s = { , .a = {1}, .b = arr[0] + (v), .bad }; }"};

    for (si = 0; si < sizeof(di_snips) / sizeof(di_snips[0]); si++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(di_snips[si]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Post-parse mutations for unclosed init / dot_eof / !found_id / unclosed [
     */
    {
      size_t ti;
      for (ti = 4; ti <= 9; ti++) {
        size_t orig_n;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str("int u = { .x = 1 };"),
                                &tree));
        orig_n = tree->base_tokens->size;
        tree->base_tokens->size = ti;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        tree->base_tokens->size = orig_n;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str("int u = { .x = 1 };"), &tree));
      tree->base_tokens->tokens[1].kind = CDD_TOKEN_KEYWORD_INT;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f(int v) { int b2[2] = { [0] = v }; }"),
                            &tree));
    /* Mutate `]` inside `[0] = v` so `rbk` hits `ee` */
    {
      size_t ti;
      int rbc = 0;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RBRACKET) {
          rbc++;
          if (rbc == 2)
            tree->base_tokens->tokens[ti].kind = CDD_TOKEN_NUMBER;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    memset(id98, 'm', 98);
    id98[98] = '\0';
    fpath_chain[0] = '\0';
    {
      size_t fp_pos = 0;
      for (k = 0; k < 12; k++) {
        fp_pos += (size_t)CDD_SNPRINTF(
            fpath_chain + fp_pos, sizeof(fpath_chain) - fp_pos, ".abcdefghij");
      }
      fp_pos += (size_t)CDD_SNPRINTF(
          fpath_chain + fp_pos, sizeof(fpath_chain) - fp_pos, ".a.b.c.d.e");
    }

    /* >64 struct fields + >=95-char var name + >128-char multi-segment .path */
    p += (size_t)CDD_SNPRINTF(big_st, sizeof(big_st), "struct Big66 {");
    for (k = 0; k < 66; k++) {
      p += (size_t)CDD_SNPRINTF(big_st + p, sizeof(big_st) - p, " int f%d;", k);
    }
    p += (size_t)CDD_SNPRINTF(
        big_st + p, sizeof(big_st) - p,
        " }; struct Big66 gb66 = { .f0 = 1 };\n"
        "void f_long(int v) { int %s[2] = { [0] = 1 }; struct Big66 lv = { "
        "%s = v }; }\n",
        id98, fpath_chain);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_st), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* OOM on file-scope array designator (L628), positional struct (L881),
       and local non-const struct designator (L807) */
    {
      int saw1 = 0, saw2 = 0, saw3 = 0;
      for (fi = 1; fi <= 16; fi++) {
        cdd_c_error_t rc_o;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                                   "int ga[3] = { [1] = 2 };"),
                                               &tree));
        g_gnu_replace_fail = fi;
        rc_o = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_replace_fail = 0;
        if (rc_o == CDD_C_ERROR_MEMORY)
          saw1 = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_o);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str(
                          "struct Pt { int x; int y; }; struct Pt gp = { .y = "
                          "2 };"),
                      &tree));
        g_gnu_replace_fail = fi;
        rc_o = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_replace_fail = 0;
        if (rc_o == CDD_C_ERROR_MEMORY)
          saw2 = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_o);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str(
                    "struct Pt { int x; }; void f(int v) { struct Pt p = { .x "
                    "= v }; }"),
                &tree));
        g_gnu_replace_fail = fi;
        rc_o = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_replace_fail = 0;
        if (rc_o == CDD_C_ERROR_MEMORY)
          saw3 = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_o);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
      ASSERT_EQ(1, saw1);
      ASSERT_EQ(1, saw2);
      ASSERT_EQ(1, saw3);
    }
  }

  /* 6. Mixed declarations & for-init hoister exhaustive edges + OOM */
  {
    char loops35[4096];
    char id60[65];
    size_t p = 0;
    int k;
    const char *md_snips[] = {
        "void f(void) { for; int x = 1; int y = 2; }",
        "void f(void) { for (int = 0; ; ) {} for (int , j = 0; ; ) {} }",
        "void f(void) { for (int i, a[2] = {0}, ****************p = 0, (q) = "
        "0, * = 0, k = ; ; ) {} }",
        "void f(void) { for (int * = 0; ; ) {} }",
        "struct S { int i; }; void f(struct S s, struct S *sp) { int j = 0; "
        "for (int i = 0; i < 1; i++) {} for (int i = 0; i < 1; i++) { s.i = "
        "sp->i + i + j; } }",
        "int ga[][2] = { {1, 2}, {3, 4} }; union { int a; } gu; union U { int "
        "a; }; enum E { E0 }; MAC55 fn1 { int a; } MAC4 fn2 { int b; }",
        "void f(void) { int a = { 1 }; if (1) { int c = 0; } __declspec(align("
        "(16))) int dx = 2; }",
        "typedef int mt; void f(void) { int x = 0; mt = 1; mt(1); mt; mt + 1; "
        "mt - 1; mt.f; mt->f; mt: ; }",
        "typedef int mytype10_t; enum E { E0 }; struct St { int x; }; void "
        "f(void) { int a = 1; a++; enum E e = E0; struct St; int [2]; "
        "unsigned int; unsigned int = 1; unsigned int , z = 2; unsigned int "
        "[2]; const int (y) = 3; const mytype10_t (x) = 2; int (*fp)(int) = 0; "
        "int * = 1; int k = ; int w = 1, [[maybe_unused]]; int m = "
        "[[maybe_unused]] 3; }",
        "struct P { int x; }; void f(void) { int a = 1; a++; struct P p1 = "
        "{0}, p2 = {0}; }"};

    for (si = 0; si < sizeof(md_snips) / sizeof(md_snips[0]); si++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(md_snips[si]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Fresh CST parse per truncation point for colliding `for` & `__declspec`
     */
    {
      const char *trunc_src[] = {
          "void f(void) { for (int i = 0; i < 1; i++) {} for (int i = 0; i < "
          "1; i++) { i++; } }",
          "void f(void) { for (int i = 0; i < 1; i++) {} for (int i = 0; i < "
          "1; i++) i++; }",
          "void f(void) { int a = 1; a++; __declspec(align((16))) int dx = 2; "
          "}"};
      for (si = 0; si < 3; si++) {
        size_t ti, max_n = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(trunc_src[si]), &tree));
        max_n = tree->base_tokens->size;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        for (ti = 5; ti < max_n; ti++) {
          size_t orig_n;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(trunc_src[si]), &tree));
          orig_n = tree->base_tokens->size;
          tree->base_tokens->size = ti;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
          tree->base_tokens->size = orig_n;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
        }
      }
      /* Unclosed __declspec((16) before `;` in mid-block decl */
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str(
                  "void f(void) { int a = 1; a++; __declspec(align(16)) int dx "
                  "= 2; }"),
              &tree));
      {
        size_t ti;
        for (ti = 0; ti < tree->base_tokens->size; ti++) {
          if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RPAREN && ti > 5)
            tree->base_tokens->tokens[ti].kind = CDD_TOKEN_IDENTIFIER;
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f(void) { for (int i = 0; ; ) {} }"),
                            &tree));
    /* Mutate `;` inside `for` to identifier so `semi >= rp_for` */
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_SEMICOLON)
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_IDENTIFIER;
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(
            az_span_create_from_str("void f(void) { for ( ; ; ) {} }"), &tree));
    tree->base_tokens->tokens[5].kind = CDD_TOKEN_SEMICOLON;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Raw _Alignas token without '(' leaves ft == "_Alignas" in mixed_decls */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f(void) { int a = 1; _Alignas x; }"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* >34 distinct for-loop vars in one block + >=56-char loop var */
    memset(id60, 'v', 60);
    id60[60] = '\0';
    p += (size_t)CDD_SNPRINTF(loops35, sizeof(loops35),
                              "void fl(void) { for (int %s = 0; ; ) break; ",
                              id60);
    for (k = 0; k < 35; k++) {
      p += (size_t)CDD_SNPRINTF(loops35 + p, sizeof(loops35) - p,
                                "for (int v%d = 0; v%d < 1; v%d++) {} ", k, k,
                                k);
    }
    p += (size_t)CDD_SNPRINTF(loops35 + p, sizeof(loops35) - p, "}");
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(loops35), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* OOM on hoisted mid-block static declaration (L1301-1302) */
    {
      int saw_st = 0;
      for (fi = 1; fi <= 10; fi++) {
        cdd_c_error_t rc_s;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str(
                    "void f(void) { int a = 1; a++; static int sx = 2; }"),
                &tree));
        g_gnu_replace_fail = fi;
        rc_s = cdd_transform_c_lowering(tree, &cfg);
        g_gnu_replace_fail = 0;
        if (rc_s == CDD_C_ERROR_MEMORY)
          saw_st = 1;
        else
          ASSERT_EQ(CDD_C_SUCCESS, rc_s);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
      ASSERT_EQ(1, saw_st);
    }
  }

  /* 7. Line comments, printf format strings, and legacy dialect EOF edges */
  {
    const char *ld_snips[] = {
        "//",
        "//only_cr\r",
        "//cr\r\nint x;",
        "// a*b */ *\nint x;",
        "void f(void) { const char *a = \"\"; const char *b = \"abcd\"; "
        "const char *c = \"%-+ #0*.9zu %! %: %zx %zX %zo %zi %tz %llx %llX "
        "%llo %lli %llz %ly %jd %ji %ju %jx %jX %jz %%\"; }",
        "_Alignas x; int p1; _Alignof x; int p2; _Static_assert x; int p3;",
        "_Static_assert(1);"};
    for (si = 0; si < sizeof(ld_snips) / sizeof(ld_snips[0]); si++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(ld_snips[si]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Truncated string literals ending at '\\', '%', and '%-' */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(
                      "const char *s1 = \"a%\\\\\"; const char *s2 = \"ab%z\"; "
                      "const char *s3 = \"ab%-z\";"),
                  &tree));
    {
      size_t ti;
      int sc = 0;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_STRING) {
          sc++;
          if (sc == 1)
            tree->base_tokens->tokens[ti].length = 4; /* `"ab\` */
          else if (sc == 2)
            tree->base_tokens->tokens[ti].length = 4; /* `"ab%` */
          else if (sc == 3)
            tree->base_tokens->tokens[ti].length = 5; /* `"ab%-` */
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    {
      const char *kw_trunc[] = {"_Alignas((16)) int x;",
                                "int a = (int)_Alignof((int));",
                                "_Static_assert((1), \"m\");"};
      for (si = 0; si < 3; si++) {
        size_t ti, orig_n;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(kw_trunc[si]), &tree));
        orig_n = tree->base_tokens->size;
        for (ti = 1; ti < orig_n; ti++) {
          tree->base_tokens->size = ti;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        }
        tree->base_tokens->size = orig_n;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

  PASS();
}

/**
 * @brief Covers cross-pass CST synchronization, `cdd_cst_reparse_in_place`,
 * `__int128` scalar literal initializers, mid-block tag/aggregate hoisting,
 * and OOM/branch paths across `gnu_standardizer` and `c_lowering`.
 *
 * @return Greatest test result.
 */
TEST test_cross_pass_pipeline_and_int128_coverage(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  int fi;

  /* 1. Direct cdd_cst_reparse_in_place NULL + OOM + success */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_cst_reparse_in_place(NULL));
  for (fi = 1; fi <= 25; fi++) {
    cdd_c_error_t rc_rp;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int x = 1;\n"), &tree));
    g_cdd_alloc_fail = fi;
    rc_rp = cdd_cst_reparse_in_place(tree);
    g_cdd_alloc_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    if (rc_rp == CDD_C_SUCCESS)
      break;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, rc_rp);
  }

  /* 2. Multi-pass pipeline synchronization + OOM across passes */
  {
    char pipe_src[1536];
    const char *p1 = "int g_vla_bound = 4;\n"
                     "int gv1 = 1, gv2 = 2;\n"
                     "static void cl_fn(int *p) { if (p) *p = 0; }\n"
                     "int pipe_fn(int n) {\n"
                     "  int outer_t = n + 1;\n"
                     "  int se = ({ outer_t * 3; });\n"
                     "  int sep = 1'000 + 0x1'00uLL;\n"
                     "  unsigned __int128 u_pos = 10, u_neg = -5, u_expr = se "
                     "+ 1;\n"
                     "  __int128 s_neg = -7, s_pos = 8;\n";
    const char *p2 =
        "  unsigned __int128 u_big = 0x1'0000'0000'0000'0000ULL;\n"
        "  unsigned __int128 u_sum = u_pos + -u_big;\n"
        "  int tc = __builtin_types_compatible_p(gv1, gv2);\n"
        "  int vla[g_vla_bound];\n"
        "  vla[0] = se + sep + tc + (int)u_sum.low + (int)s_neg.low + "
        "(int)s_pos.low + (int)u_neg.low + (int)u_expr.low;\n"
        "  struct MidS { int x; int y; };\n"
        "  union MidU { int a; };\n"
        "  enum MidE { ME_1 = 1 };\n";
    const char *p3 = "  typedef int mid_td_t;\n"
                     "  static int mid_stat = 3;\n"
                     "  struct MidS ms = { .y = 20, .x = 10 };\n"
                     "  struct MidS ms2 = (struct MidS){ 5, 6 };\n"
                     "  union MidU mu = (union MidU){ 9 };\n"
                     "  int arr[3] = { 1, 2, 3 };\n"
                     "  mid_td_t sc_cl = (int){ n + 2 };\n"
                     "  int emp_cl = (int){};\n"
                     "  double _Complex z = 1.0 + 2.0i;\n"
                     "  int __attribute__((cleanup(cl_fn))) g = 5;\n"
                     "  if (n > 99) {}\n"
                     "  return vla[0] + ms.x + ms2.y + mu.a + arr[0] + sc_cl + "
                     "emp_cl + mid_stat + ME_1 + (int)awm_creal(z) + g;\n"
                     "}\n";
    CDD_SNPRINTF(pipe_src, sizeof(pipe_src), "%s%s%s", p1, p2, p3);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.target_c89 = 1;
    cfg.with_auto_win_msvc = 1;

    for (fi = 1; fi <= 160; fi++) {
      cdd_c_error_t rc_p;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(pipe_src), &tree));
      g_cdd_alloc_fail = fi;
      rc_p = cdd_transform_pipeline(
          tree, CDD_PASS_GNU | CDD_PASS_C_LOWERING | CDD_PASS_MSVC_PORT, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (rc_p == CDD_C_SUCCESS)
        break;
    }

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(pipe_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_transform_pipeline(
                  tree, CDD_PASS_GNU | CDD_PASS_C_LOWERING | CDD_PASS_MSVC_PORT,
                  &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 3. Edge branches in __int128 initializers, cleanup returns, and stmt_0 CL
   */
  {
    const char *edges[] = {
        "int x = 1;\n",
        "typedef unk_nm alias_t;\n"
        "int unk_nm = 1;\n"
        "int c_tc = __builtin_types_compatible_p(alias_t, alias_t);\n",
        "__int128 fn128(__int128 p);\n"
        "__int128 g_br = { 1, 0 };\n"
        "__int128 g_fl = 1.5;\n"
        "float g_10f = 10f;\n"
        "__int128 g_pexpr = 1 + 2;\n"
        "__int128 g_nsemi = -7;\n"
        "__int128 g_huge = 9999999999999999999999999999999999999;\n"
        "__int128 g_nhuge = -999999999999999999999999999;\n"
        "__int128 g_nexpr = -1 + 2;\n"
        "int hex_bad = 0x;\n"
        "unsigned __int128 f_chain(unsigned __int128 a, unsigned __int128 b, "
        "unsigned __int128 c) { return a + b - c; }\n",
        "int shadow_t = 0;\n"
        "int f_sh(void) { typedef int shadow_t; return "
        "__builtin_types_compatible_p(shadow_t, shadow_t); }\n",
        "__int128 g_eof = 10",
        "__int128 g_neof = -5",
        "__int128 g_meof = -",
        "__int128 g_aeof =",
        "void cl(int *p) {}\n"
        "void f_BraceRet(int n) {\n"
        "  int __attribute__((cleanup(cl))) x = 1;\n"
        "  int v[n];\n"
        "  { return; }\n"
        "  { int __attribute__((cleanup(cl))) y = 2; return; }\n"
        "  if (n) {} return;\n"
        "}\n",
        "void cl(int *p) {}\n"
        "void f_InnerOnly(int n) {\n"
        "  { int __attribute__((cleanup(cl))) y = 2; int v2[n]; return; }\n"
        "}\n"
        "void f_OuterVlaInnerRet(int n) {\n"
        "  int v1[n];\n"
        "  { return; }\n"
        "}\n"
        "void f_CondEndRet(int n) {\n"
        "  int __attribute__((cleanup(cl))) x = 1;\n"
        "  if (n) return;\n"
        "}\n"
        "void f_AfterRet(void) {\n"
        "  int __attribute__((cleanup(cl))) x = 1;\n"
        "  return; x = 2;\n"
        "}\n",
        "int f_stmt0_cl(int n) {\n"
        "  n++;\n"
        "  lbl7chr: { n++; }\n"
        "  struct S { int v; };\n"
        "  union U { int v; };\n"
        "  typedef struct { int q; } td_agg_t;\n"
        "  struct { int anon_q; };\n"
        "  struct S s_init = { 1 };\n"
        "  int m1 = 1, arr2[2] = { 3, 4 };\n"
        "  return s_init.v + m1 + arr2[0];\n"
        "}\n"
        "void f_tag_var(void) { int a = 1; a++; struct S { int v; } sv; sv.v = "
        "a; }\n"};
    const char *cl_direct =
        "int f_cld(int n) {\n"
        "  struct S { int v; };\n"
        "  union U { int v; };\n"
        "  n++;\n"
        "  lbl7chr: { n++; }\n"
        "  typedef struct { int q; } td_agg_t;\n"
        "  struct { int anon_q; };\n"
        "  struct MidT { int z; };\n"
        "  int m1 = 1, arr2[2] = { 3, 4 };\n"
        "  return m1 + arr2[0] + (int){} + (struct S){ n }.v + "
        "(union U){ n }.v;\n"
        "}\n";
    size_t ei;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.target_c89 = 1;
    cfg.fallback_vla_to_malloc = 1;
    cfg.vla_mode = CDD_VLA_MODE_MALLOC;
    for (ei = 0; ei < sizeof(edges) / sizeof(edges[0]); ei++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(edges[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_transform_pipeline(tree, CDD_PASS_GNU | CDD_PASS_C_LOWERING,
                                       &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      for (fi = 1; fi <= 300; fi++) {
        cdd_c_error_t rc_e;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(edges[ei]), &tree));
        g_cdd_alloc_fail = fi;
        rc_e = cdd_transform_pipeline(tree, CDD_PASS_GNU | CDD_PASS_C_LOWERING,
                                      &cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (rc_e == CDD_C_SUCCESS)
          break;
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(cl_direct), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    for (fi = 1; fi <= 200; fi++) {
      cdd_c_error_t rc_d;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(cl_direct), &tree));
      g_cdd_alloc_fail = fi;
      rc_d = cdd_transform_c_lowering(tree, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (rc_d == CDD_C_SUCCESS)
        break;
    }

    /* Truncated return without trailing `}` in gnu_standardizer_unroll */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "void cl(int *p) {} void f_RetNoBrace(void) { int "
                          "__attribute__((cleanup(cl))) x = 1; return; }"),
                      &tree));
    tree->base_tokens->size--;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    tree->base_tokens->size++;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Direct C_LOWERING global-var VLA bound + NULL-config GNU unroll + "u" */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(
            az_span_create_from_str(
                "int g_vb = 4; void fv(void) { int a[g_vb]; a[0] = 1; }\n"),
            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "void cl(int *p){} void fn(void){ int "
                          "__attribute__((cleanup(cl))) x = 1; return; }\n"),
                      &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Synthetic suffix-only CDD_TOKEN_NUMBER "u" for cdd_cst_type_eval.c */
    {
      cdd_token_t su_tok;
      char tbuf[32];
      memset(&su_tok, 0, sizeof(su_tok));
      su_tok.kind = CDD_TOKEN_NUMBER;
      su_tok.start = (const uint8_t *)"u";
      su_tok.length = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_eval_tokens_type(NULL, NULL, &su_tok, 1,
                                         CDD_CST_TYPE_MODE_RVALUE, tbuf,
                                         sizeof(tbuf), NULL));
    }
  }

  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_C_LOWERING_LEGACY_BRANCHES_H */
