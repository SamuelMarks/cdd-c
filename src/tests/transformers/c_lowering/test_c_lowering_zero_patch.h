/**
 * @file test_c_lowering_zero_patch.h
 * @brief Multi-dimensional VLA, zero-patch branch completion, and
 * reproducer 1..8 tests for c_lowering.
 */
#ifndef TEST_CDD_TRANSFORM_C_LOWERING_ZERO_PATCH_H
#define TEST_CDD_TRANSFORM_C_LOWERING_ZERO_PATCH_H

/* clang-format off */
#include "transformers/c_lowering/test_c_lowering_legacy_branches.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Regression and OOM test for multi-pass `_Atomic(T)` + `default: }` +
 * multi-dimensional VLA indexing + designated compound literals + non-returning
 * VLA scope exit.
 * @return Greatest test result.
 */
TEST test_c_lowering_multidim_vla_cl_desig_and_gnu_pipeline(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* 1. Multi-pass GNU + C89 pipeline: `_Atomic(int)`, `default: }`, `else {`,
        nested-bracket 2D VLA `m[a[0]][1]`, 1D slice `m[0]`, and designated
        compound literal with nested `{ ... }` and `( ... )` */
  {
    const char *s1 = "#include <stdio.h>\n"
                     "#include <stdckdint.h>\n"
                     "struct Inner { int k; };\n"
                     "struct Outer { struct Inner in; int v; int w; };\n"
                     "_Atomic(int) g_at = 0;\n";
    const char *s2 =
        "int pipeline_fn(int n, int *a) {\n"
        "  struct abcd { int z; };\n"
        "  int v1[n];\n"
        "  int m[n][2];\n"
        "  int *slice;\n"
        "  struct Outer o = (struct Outer){ 0, (1 + 2), .in = { 1 }, .v = (2 + "
        "3), .in.k };\n"
        "  v1[0] = o.v;\n"
        "  a[0] = v1[0];\n"
        "  m[a[0]][1] = v1[0];\n"
        "  slice = m[0];\n"
        "  switch (n) { case 1: g_at += 1; break; default: }\n"
        "  if (n > 2) { return m[0][1] + (slice != 0); } else { return g_at; "
        "}\n"
        "}\n";
    char full_s[1536];
    CDD_SNPRINTF(full_s, sizeof(full_s), "%s%s", s1, s2);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.vla_mode = CDD_VLA_MODE_MALLOC;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(full_s), &tree));
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_transform_pipeline(tree, CDD_PASS_GNU | CDD_PASS_C_LOWERING, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    ASSERT(strstr(out, "#include <stdio.h>") != NULL);
    ASSERT(strstr(out, "volatile int g_at = 0;") != NULL);
    ASSERT(strstr(out, "default: ;") != NULL);
    ASSERT(strstr(out, "m[(((a[0])) * (2) + (1))]") != NULL);
    ASSERT(strstr(out, "__cdd_ci_1.in.k = 1;") != NULL);
    ASSERT(strstr(out, "__cdd_ci_1.v = (2 + 3);") != NULL);

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. Truncated multi-dim VLA subscript token-boundary guards */
  {
    size_t saved_sz;
    size_t trim;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    for (trim = 5; trim <= 12; trim++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "void tf1(int n){int m[n][2];m[0+1][1]=1;}"),
                              &tree));
      saved_sz = tree->base_tokens->size;
      tree->base_tokens->size = saved_sz - trim;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      tree->base_tokens->size = saved_sz;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

#ifdef CDD_BUILD_TESTS
  /* 3. OOM sweeps for `default: }`, 2D VLA subscript rewrite, and non-returning
        VLA scope-exit `free(...)` */
  {
    int fail_at;
    int fk;
    const char *gnu_lbl_src = "void f(int x) { switch (x) { default: } }\n";
    const char *vla_oom_src =
        "void vf(int n) { int v[n]; int m[n][2]; m[0][1] = 5; v[0] = m[0][1]; "
        "}\n";
    const char *vla_min_src = "void vf_min(int n) { int v[n]; }\n";
    for (fk = 0; fk < 2; fk++) {
      for (fail_at = 1; fail_at <= 20; fail_at++) {
        cdd_c_error_t rc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(gnu_lbl_src), &tree));
        if (fk == 0)
          g_cdd_alloc_fail = fail_at;
        else
          g_cdd_cst_alloc_token_fail = fail_at;
        rc = cdd_transform_gnu(tree, NULL);
        g_cdd_alloc_fail = 0;
        g_cdd_cst_alloc_token_fail = 0;
        ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_MEMORY);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.vla_mode = CDD_VLA_MODE_MALLOC;
    for (fk = 0; fk < 2; fk++) {
      for (fail_at = 1; fail_at <= 60; fail_at++) {
        cdd_c_error_t rc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(vla_oom_src), &tree));
        if (fk == 0)
          g_cdd_alloc_fail = fail_at;
        else
          g_cdd_cst_alloc_token_fail = fail_at;
        rc = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_alloc_fail = 0;
        g_cdd_cst_alloc_token_fail = 0;
        ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_MEMORY);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(vla_min_src), &tree));
        if (fk == 0)
          g_cdd_alloc_fail = fail_at;
        else
          g_cdd_cst_alloc_token_fail = fail_at;
        rc = cdd_transform_c_lowering(tree, &cfg);
        g_cdd_alloc_fail = 0;
        g_cdd_cst_alloc_token_fail = 0;
        ASSERT(rc == CDD_C_SUCCESS || rc == CDD_C_ERROR_MEMORY);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }
#endif

  PASS();
}

/**
 * @brief Covers >=31-char designated array index, >=127-char VLA function name,
 * and >=63-char C23 attribute identifier truncation bounds.
 * @return Greatest test result.
 */
TEST test_c_lowering_long_tokens_and_attr_caps(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char id132[136];
  char attr70[72];
  char src[1024];

  memset(id132, 'f', 132);
  id132[132] = '\0';
  memset(attr70, 'a', 70);
  attr70[70] = '\0';

  CDD_SNPRINTF(
      src, sizeof(src),
      "[[%s]] [[gnu::%s]] void %s(int n) {\n"
      "  int v[n];\n"
      "  static int arr[4] = { [00000000000000000000000000000000001] = 7 };\n"
      "  v[0] = arr[1];\n"
      "}\n",
      attr70, attr70, id132);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
  cfg.target_c89 = 1;
  cfg.vla_mode = CDD_VLA_MODE_MALLOC;

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  PASS();
}

/**
 * @brief Covers nested parens/braces in file-scope compound-literal cast
 * stripping and block-scope `const` struct compound-literal hoisting.
 * @return Greatest test result.
 */
TEST test_c_lowering_const_block_cl_and_nested_file_cl(void) {
  static const char k_src[] =
      "struct Inner { int x; };\n"
      "struct Outer { struct Inner in; };\n"
      "static struct Outer g_o = (struct Outer /* ( */){ { 7 } };\n"
      "static struct Outer g_p = (typeof(g_o)){ { 9 } };\n"
      "int use_cl(int y) {\n"
      "  const struct Inner *p = &(const struct Inner){ y };\n"
      "  return p->x + g_o.in.x + g_p.in.x;\n"
      "}\n";
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.target_c89 = 1;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  ASSERT(strstr(out, "struct Inner __cdd_cl_") != NULL);
  free(out);
  PASS();
}

/**
 * @brief Covers remaining C99/C11 lowering branches across 2D/5D VLAs,
 * preprocessor-branched duplicate typedefs, `const` integer folding caps,
 * `/ 0.0` edge cases, mixed positional + designated struct initializers on
 * modern MSVC, and local struct/array designated-initializer edge cases.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_zero_patch_branch_completion(void) {
  /* 1. Modern MSVC mixed positional + designated struct initializer (Redis
        `dictType commandTableDictType`) + `_Atomic` under modern+target_c89/c99
   */
  {
    static const char *const k_rd_lines[] = {
        "typedef struct dictType {\n"
        "  void *hashFunction;\n"
        "  void *keyDup;\n"
        "  void *valDup;\n"
        "  int force_full_rehash;\n"
        "} dictType;\n",
        "static dictType purePos = { 0, 0, 0, 0 };\n"
        "static dictType pureDesig = { .hashFunction = 0, .force_full_rehash = "
        "1 };\n"
        "dictType commandTableDictType = {\n"
        "  (void *)0,\n"
        "  .force_full_rehash = 1\n"
        "};\n",
        "struct NestWrap { struct { int a; } s; int b; };\n"
        "struct NestWrap nw = { { 1 }, .b = 2 };\n"
        "_Atomic int g_at = 0;\n"
        "int read_at(void) { return atomic_load(&g_at) + "
        "purePos.force_full_rehash + pureDesig.force_full_rehash + nw.b; }\n"};
    char k_redis_dict[1024];
    size_t rli, rpos = 0;
    cdd_cst_tree_t *tree = NULL;
    char *out = NULL;
    cdd_transform_config_t cfg;
    int m;

    for (rli = 0; rli < sizeof(k_rd_lines) / sizeof(k_rd_lines[0]); rli++) {
      size_t rll = strlen(k_rd_lines[rli]);
      memcpy(k_redis_dict + rpos, k_rd_lines[rli], rll);
      rpos += rll;
    }
    k_redis_dict[rpos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_redis_dict), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    ASSERT(strstr(out, "commandTableDictType = { (void *)0, 0, 0, 1 }") !=
           NULL);
    ASSERT(strstr(out, "pureDesig = { .hashFunction = 0") != NULL);
    free(out);

#ifdef CDD_BUILD_TESTS
    {
      int fk;
      for (fk = 1; fk <= 5000; fk++) {
        cdd_c_error_t frc;
        tree = NULL;
        g_cdd_last_alloc_err =
            cdd_cst_parse(az_span_create_from_str(k_redis_dict), &tree);
        if (tree) {
          CDD_STEP_FAIL_BEGIN(fk);
          frc = cdd_transform_c_lowering(tree, &cfg);
          CDD_STEP_FAIL_BEGIN(0);
          g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
          if (frc == CDD_C_SUCCESS)
            break;
        }
      }
    }
#endif

    for (m = 0; m < 2; m++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
      if (m == 0)
        cfg.target_c89 = 1;
      else
        cfg.target_c99 = 1;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_redis_dict), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    }
  }

  /* 2. 2D/5D VLA modes (NULL config, both dims dynamic, legacy malloc, modern
        alloca), duplicate typedef branches, >128 typedefs, >64 const ints,
        34-deep `#ifdef`, `/ 0.0` edges */
  {
    char big_mod[16384];
    size_t p = 0;
    int idx;
    cdd_cst_tree_t *tree = NULL;
    cdd_transform_config_t cfg;

    p += (size_t)CDD_SNPRINTF(
        big_mod + p, sizeof(big_mod) - p,
        "#endif\n"
        "struct BeforeTd { int a; } typedef int td_after_brace;\n"
        "#ifdef BR_A\n"
        "typedef int br_diff_t;\n"
        "#elif BR_B\n"
        "typedef long br_diff_t;\n"
        "#else\n"
        "typedef short br_diff_t;\n"
        "#endif\n"
        "typedef struct DupPtrS { int a; } *DupPtrT;\n"
        "typedef struct DupPtrS { int a; } *DupPtrT;\n");
    p += (size_t)CDD_SNPRINTF(
        big_mod + p, sizeof(big_mod) - p,
        "typedef int ;\n"
        "typedef int *;\n"
        "typedef ) int ( bad_td_t;\n"
        "typedef int "
        "very_long_typedef_identifier_exceeding_ninety_five_characters_limit_"
        "012345678901234567890123456789;\n");
    p += (size_t)CDD_SNPRINTF(
        big_mod + p, sizeof(big_mod) - p,
        "typedef int top_then_br_t;\n"
        "#ifdef BR_TOP\n"
        "typedef int top_then_br_t;\n"
        "#endif\n"
        "#ifdef BR_SAME\n"
        "typedef int same_br_t;\n"
        "typedef int same_br_t;\n"
        "#endif\n"
        "extern inline void ext_before_inl(void) {}\n"
        "struct BeforeTd * inline ptr_ret_inl(void) { return 0; }\n"
        "inline struct { int a; } g_inl_struct;\n"
        "inline int (*g_inl_fp)(void) = 0;\n"
        "void f_unterm_td(void) { typedef int }\n"
        "inline ) void bad_inl_p(void) {}\n"
        "inline int bad_inl_brace {}\n");
    p += (size_t)CDD_SNPRINTF(
        big_mod + p, sizeof(big_mod) - p,
        "static const imp_c = 1;\n"
        "static const int kCastSz = (int)(uint64_t)sizeof(int);\n"
        "static const int kSixNonKw = foobar;\n"
        "static const int kSixFnCall = size_t(1);\n"
        "static const int 123 = 4;\n"
        "static const int kEmptyRhs = ;\n"
        "static const int * = 0;\n"
        "static const int "
        "very_long_const_identifier_exceeding_ninety_five_characters_limit_"
        "012345678901234567890123456789 = 1;\n");
    p += (size_t)CDD_SNPRINTF(
        big_mod + p, sizeof(big_mod) - p,
        "static const int kLongRhs = "
        "very_long_rhs_identifier_exceeding_ninety_six_characters_limit_"
        "01234567890123456789012345678901234;\n"
        "static int g_arr_cl[2] = (int[2]){ 1, 2 };\n"
        "struct ClS { int a; };\n"
        "static struct ClS g_cl_comma = (struct ClS){ 1 }, g_cl_two = { 2 "
        "};\n");
    for (idx = 0; idx < 35; idx++) {
      p += (size_t)CDD_SNPRINTF(big_mod + p, sizeof(big_mod) - p,
                                "#ifdef PP_D_%d\n", idx);
    }
    for (idx = 0; idx < 35; idx++) {
      p += (size_t)CDD_SNPRINTF(big_mod + p, sizeof(big_mod) - p, "#endif\n");
    }
    for (idx = 0; idx < 132; idx++) {
      p += (size_t)CDD_SNPRINTF(big_mod + p, sizeof(big_mod) - p,
                                "typedef int td_cap_%d;\n", idx);
    }
    for (idx = 0; idx < 68; idx++) {
      p += (size_t)CDD_SNPRINTF(big_mod + p, sizeof(big_mod) - p,
                                "static const int k_cap_%d = %d;\n", idx, idx);
    }
    p += (size_t)CDD_SNPRINTF(big_mod + p, sizeof(big_mod) - p,
                              "void vla_and_fdiv(int n, int m) {\n"
                              "  int v5[n][2][2][2][2];\n"
                              "  char v2_const[n][16];\n"
                              "  char v2_cfirst[4][n];\n"
                              "  char v2_dyn[n][m];\n"
                              "  double d1 = 1 / 2;\n"
                              "  double d2 = 1.0 / 2.0;\n"
                              "  double d_neg_assign = -1.0 / 0.0;\n"
                              "  double d3 = 1.0 + -1.0 / 0.0;\n"
                              "  double d3b = 2.0 - 1.0 / 0.0;\n"
                              "  double d3c = n / 0.0 + 1.0 / m;\n");
    p += (size_t)CDD_SNPRINTF(
        big_mod + p, sizeof(big_mod) - p,
        "  double d4 = "
        "123456789012345678901234567890123456789012345678901234567890123456.0 "
        "/ 0.0;\n"
        "  double d5 = 1.0 / 0.000000000000000000000000000000000;\n"
        "  { -1.0 / 0.0; }\n"
        "  v5[0][0][0][0][0] = (int)(v2_const[0][0] + v2_dyn[0][0] + d1 + d2 + "
        "d3 + d4 + kCastSz + g_arr_cl[0] + g_cl_comma.a + g_cl_two.a);\n"
        "}\n");

    /* NULL config (including `_Atomic` runtime shim without config) */
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                               "_Atomic int g_null_at = 1;\n"),
                                           &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_mod), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    /* Legacy + malloc + AWM */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.target_c89 = 1;
    cfg.vla_mode = CDD_VLA_MODE_MALLOC;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_mod), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    /* Modern + alloca + AWM */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.vla_mode = CDD_VLA_MODE_ALLOCA;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_mod), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    /* Truncated EOF snippets for modern & legacy scanners */
    {
      static const char *const k_trunc[] = {
          "/ 0.0",
          "1.0 /",
          "typedef int unterm_td",
          "const int unterm_ci = 1",
          "const int kB = 4; int arr[kB",
          "const int kB = 4; int arr[kB]",
          "int g_cl_u = (int * const",
          "struct S { int a; } g = (struct S",
          "struct S { int a; } g = (struct S){ 1",
          "inline int unclosed_inl_eof",
          "void f_abs_arr(int *[4]); int inline extern post_ext_inl(void);\n"
          "inline int proto_msvc_leg(void);\n"
          "union UConst { int a; };\n"
          "const float kCf = 1.0f;\n"
          "const double kCd = 2.0;\n"
          "const union UConst kCu = { 0 };\n"};
      size_t ti;
      cdd_transform_config_t leg_cfg, iso_cfg;
      memset(&leg_cfg, 0, sizeof(leg_cfg));
      leg_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
      leg_cfg.target_c89 = 1;
      memset(&iso_cfg, 0, sizeof(iso_cfg));
      iso_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      iso_cfg.target_c89 = 1;
      for (ti = 0; ti < sizeof(k_trunc) / sizeof(k_trunc[0]); ti++) {
        tree = NULL;
        if (cdd_cst_parse(az_span_create_from_str(k_trunc[ti]), &tree) ==
                CDD_C_SUCCESS &&
            tree) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        }
        tree = NULL;
        if (cdd_cst_parse(az_span_create_from_str(k_trunc[ti]), &tree) ==
                CDD_C_SUCCESS &&
            tree) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &leg_cfg));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        }
        tree = NULL;
        if (cdd_cst_parse(az_span_create_from_str(k_trunc[ti]), &tree) ==
                CDD_C_SUCCESS &&
            tree) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &iso_cfg));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        }
      }
      {
        size_t saved_cl, trim_cl;
        tree = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str(
                          "struct S { int a; }; struct S g = (struct S){ 1 };"),
                      &tree));
        saved_cl = tree->base_tokens->size;
        for (trim_cl = 1; trim_cl <= 6 && trim_cl < saved_cl; trim_cl++) {
          tree->base_tokens->size = saved_cl - trim_cl;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        }
        tree->base_tokens->size = saved_cl;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      }
    }
  }

  /* 3. Legacy C89 local array & struct designated-initializer edge cases */
  {
    static const char *const k_ld_lines[] = {
        "inline int proto_wat(void);\n"
        "struct SubU { union { int ua; struct { int x; } ub; } u; int tail; "
        "};\n"
        "struct TwoF { int a; int b; };\n"
        "void leg_edges(int dyn, int *idx_arr) {\n"
        "  int a_nested[6] = { [idx_arr[0]] = dyn, [4] = 1, [1] = 2, };\n"
        "  int a_mal[4] = { [0 + 1, [1] + 2, dyn };\n",
        "  struct TwoF tf_fixed[4] = { [2] = { 1, 2 }, { (dyn + 1), }, "
        "{ 1, 2, 3 }, };\n"
        "  struct TwoF *tf_non_arr = 0;\n"
        "  struct SubU su = {\n"
        "#ifndef USE_ALT_SU\n",
        "    { .ua = (dyn + 1), .ub = { 2 }, ."
        "a123456789.b123456789.c123456789.d123456789.e123456789.f123456789."
        "g123456789.h123456789.i123456789.j123456789.k123456789.l123456789."
        "m123456789 = 2, .",
        "a.b.c.d.e.f.g.h.i.j.k.l.m.n.o.p.q.r.s.t.u.v.w.x.y.z."
        "a.b.c.d.e.f.g.h.i.j.k.l.m.n.o.p.q.r.s.t.u.v.w.x.y.z."
        "a.b.c.d.e.f.g.h.i.j.k.l.m.n.o.p = 3, .bad_no_eq, 99, },\n"
        "#elif OTHER_SU\n"
        "    { .ua = 0 },\n"
        "#endif\n",
        "    .tail = dyn,\n"
        "    .orphan_dot,\n"
        "    ."
        "a123456789.b123456789.c123456789.d123456789.e123456789.f123456789."
        "g123456789.h123456789.i123456789.j123456789.k123456789.l123456789."
        "m123456789 = 1,\n",
        "    { ."
        "a123456789.b123456789.c123456789.d123456789.e123456789.f123456789."
        "g123456789.h123456789.i123456789.j123456789.k123456789.l123456789."
        "m123456789 = 2 },\n",
        "    { ."
        "a.b.c.d.e.f.g.h.i.j.k.l.m.n.o.p.q.r.s.t.u.v.w.x.y.z."
        "a.b.c.d.e.f.g.h.i.j.k.l.m.n.o.p.q.r.s.t.u.v.w.x.y.z."
        "a.b.c.d.e.f.g.h.i.j.k.l.m.n.o.p = 3 },\n"
        "  };\n"
        "  if (a_nested[0] || a_mal[0] || tf_fixed[0].a || tf_non_arr || "
        "su.tail) {}\n"
        "}\n"};
    char k_leg_desig[2048];
    size_t lli, lpos = 0;
    cdd_cst_tree_t *tree = NULL;
    cdd_transform_config_t cfg;
    for (lli = 0; lli < sizeof(k_ld_lines) / sizeof(k_ld_lines[0]); lli++) {
      size_t lll = strlen(k_ld_lines[lli]);
      memcpy(k_leg_desig + lpos, k_ld_lines[lli], lll);
      lpos += lll;
    }
    k_leg_desig[lpos] = '\0';
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_leg_desig), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

    /* Additional legacy initializer & `#pragma` inside `{ ... }` branches */
    {
      static const char *const k_more_leg[] = {
          "struct InA { int v[2]; };\n"
          "struct OutA { struct InA in; int y; };\n"
          "struct TwoF make_tf(int x);\n"
          "struct SubU {\n"
          "  union { int ua; struct { int x; } ub; } u;\n"
          "  int tail;\n"
          "};\n"
          "struct TwoF { int a; int b; };\n",
          "void leg_more_fn(int dyn, int *arr0) {\n"
          "  struct TwoF p0 = { 1, 2 };\n"
          "  struct TwoF tf_var[] = { p0, make_tf(dyn), { 1 } + dyn, { , dyn } "
          "};\n"
          "  struct OutA oa[] = { { { { dyn, 1 } }, arr0[0] } };\n"
          "  int a_hi[] = { [3] = dyn, 7 };\n"
          "  int a_empty[] = { [0] = };\n"
          "  int a_mal_un[] = { [0 + 1 };\n"
          "  int (*p_arr)[2] = { [0] = dyn };\n"
          "  struct TwoF non_br = { [0] = dyn };\n",
          "  struct TwoF tf_expr = { dyn + 1, 2 };\n"
          "  struct SubU su_pos = { { dyn, 1 }, 2 };\n"
          "  struct SubU su_plus = { { .ua = dyn } + 0, 2 };\n"
          "  struct SubU su_gap = { { .ua = dyn, , .ub = { 1 } }, 2 };\n"
          "  struct TwoF tf_prag = {\n"
          "#pragma pack()\n"
          "    .a = dyn,\n"
          "#pragma pack()\n"
          "    .b = 1\n"
          "  };\n"
          "  (void)tf_var; (void)oa; (void)a_hi; (void)a_empty;\n"
          "  (void)p_arr; (void)non_br; (void)tf_expr; (void)su_pos;\n"
          "  (void)su_plus; (void)su_gap; (void)tf_prag;\n"
          "}\n"};
      char mleg[1536];
      size_t mi_l, mp = 0;
      for (mi_l = 0; mi_l < sizeof(k_more_leg) / sizeof(k_more_leg[0]);
           mi_l++) {
        size_t ml = strlen(k_more_leg[mi_l]);
        memcpy(mleg + mp, k_more_leg[mi_l], ml);
        mp += ml;
      }
      mleg[mp] = '\0';
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(mleg), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

      {
        static const char k_pp_edges[] = "extern \"C\" { int g_cpp_ext; }\n"
                                         "#else\n"
                                         "#endif\n"
                                         "#ifdef TOP_SPLIT\n"
                                         "void f_top_sp(int n) {\n"
                                         "#else\n"
                                         "void f_top_sp(int n) {\n"
                                         "#endif\n"
                                         "  int v[n];\n"
                                         "  v[0] = 1;\n"
                                         "}\n";
        static const char *const k_tok0_for[2] = {
            "{ for (int i = 0; i < 1; i++) {} }\n",
            ") { for (int i = 0; i < 1; i++) {} }\n"};
        size_t t0i;
        FILE *fh = fopen("c_low_ext_inl.h", "wb");
        const char *inc_d[1];
        cdd_transform_config_t icfg;
        ASSERT(fh != NULL);
        fputs("#ifndef C_LOW_EXT_INL_H\n#define C_LOW_EXT_INL_H\nint "
              "hdr_inl_fn(int a);\n#endif\n",
              fh);
        fclose(fh);
        inc_d[0] = ".";
        memset(&icfg, 0, sizeof(icfg));
        icfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
        icfg.msvc_ver = 1310;
        icfg.include_dirs = inc_d;
        icfg.num_include_dirs = 1;
        tree = NULL;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "#include \"c_low_ext_inl.h\"\n"
                              "inline int hdr_inl_fn(int a) { return a; }\n"),
                          &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &icfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        remove("c_low_ext_inl.h");

        tree = NULL;
        if (cdd_cst_parse(az_span_create_from_str(k_pp_edges), &tree) ==
                CDD_C_SUCCESS &&
            tree) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        }
        for (t0i = 0; t0i < 2; t0i++) {
          tree = NULL;
          if (cdd_cst_parse(az_span_create_from_str(k_tok0_for[t0i]), &tree) ==
                  CDD_C_SUCCESS &&
              tree) {
            ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          }
        }
      }
    }
  }
  PASS();
}

/**
 * @brief Verifies minimal reproducers 1 (C11 anonymous struct/union members),
 * 2 (C11 `_Atomic` profile preservation, struct members, pointer-to-atomic,
 * lexical scoping, and `atomic_*_explicit` / CAS lowering), and 3 (C23
 * `nullptr` & `constexpr` identifier safety).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_repro_1_2_3_anon_atomic_c23_safety(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* 1. Anonymous struct/union members: untouched on iso-c99, modern, legacy,
        watcom; rewritten to `__anon_N` on strict iso-c89 */
  {
    static const char k_anon_src[] =
        "struct Node {\n"
        "  int kind;\n"
        "  union {\n"
        "    double score;\n"
        "    struct { char *p; } str;\n"
        "    struct { int nested_v; };\n"
        "  };\n"
        "};\n"
        "typedef struct { union { int uid; double ud; }; } TdAnon;\n"
        "struct Other { double score; };\n"
        "double use_anon(struct Node *n, struct Node *arr, int j, struct Other "
        "*o) {\n"
        "  struct Node s = { 0 };\n"
        "  TdAnon ta = { 0 };\n"
        "  n->score = 1.0;\n"
        "  n->str.p = 0;\n"
        "  n->nested_v = 4;\n"
        "  arr[j].score = 2.0;\n"
        "  s.score = 3.0;\n"
        "  ta.uid = 7;\n"
        "  return n->score + arr[j].score + s.score + o->score + ta.uid;\n"
        "}\n";
    cdd_target_msvc_profile_t keep_profs[4];
    cdd_target_msvc_profile_t flat_profs[2];
    int pi;
    keep_profs[0] = CDD_TARGET_PROFILE_ISO_C99;
    keep_profs[1] = CDD_TARGET_PROFILE_ISO_C11;
    keep_profs[2] = CDD_TARGET_PROFILE_MSVC_MODERN;
    keep_profs[3] = CDD_TARGET_PROFILE_WATCOM;

    for (pi = 0; pi < 4; pi++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = keep_profs[pi];
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_anon_src), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "_cdd_anon_") == NULL);
      ASSERT(strstr(out, "__cdd_anon_") == NULL);
      ASSERT(strstr(out, "n->score = 1.0;") != NULL);
      ASSERT(strstr(out, "n->str.p = 0;") != NULL);
      ASSERT(strstr(out, "arr[j].score = 2.0;") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    flat_profs[0] = CDD_TARGET_PROFILE_ISO_C89;
    flat_profs[1] = CDD_TARGET_PROFILE_MSVC_LEGACY;
    for (pi = 0; pi < 2; pi++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = flat_profs[pi];
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_anon_src), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "#pragma warning") == NULL);
      ASSERT(strstr(out, "__cdd_anon_0;") != NULL ||
             strstr(out, "} __cdd_anon_") != NULL);
      ASSERT(strstr(out, ".score") != NULL);
      ASSERT(strstr(out, "arr[j].__cdd_anon_") != NULL);
      ASSERT(strstr(out, "n->__cdd_anon_") != NULL);
      ASSERT(strstr(out, "s.__cdd_anon_") != NULL);
      ASSERT(strstr(out, "ta.__cdd_anon_") != NULL);
      ASSERT(strstr(out, "o->score") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 2. C11 `_Atomic`: preserved on `iso-c99`; lowered cleanly on MSVC/Watcom */
  {
    static const char *const k_at_lines[] = {
        "#include <stdatomic.h>\n"
        "struct Q {\n"
        "  _Atomic(size_t) head;\n"
        "  _Atomic int is_fetching_slots;\n"
        "  _Atomic int PLACEHOLDER_COUNT;\n"
        "};\n"
        "static _Atomic(size_t) *used_memory_per_thr = 0;\n"
        "_Atomic int g_aval = 1;\n",
        "enum { PLACEHOLDER_COUNT = 5 };\n"
        "int test_atomics(struct Q *q, int idx) {\n"
        "  int is_fetching_slots = 0;\n"
        "  int exp = 1;\n"
        "  is_fetching_slots += 1;\n"
        "  used_memory_per_thr[idx] += 8;\n",
        "  atomic_store_explicit(&g_aval, 2, memory_order_release);\n"
        "  exp = (int)atomic_load_explicit(&g_aval, memory_order_acquire);\n"
        "  exp += (int)atomic_exchange_explicit(&g_aval, 3, "
        "memory_order_acq_rel);\n"
        "  exp += (int)atomic_fetch_add_explicit(&g_aval, 1, "
        "memory_order_relaxed);\n"
        "  exp += (int)atomic_fetch_sub_explicit(&g_aval, 1, "
        "memory_order_relaxed);\n",
        "  exp += (int)atomic_fetch_or_explicit(&g_aval, 2, "
        "memory_order_relaxed);\n"
        "  exp += (int)atomic_fetch_and_explicit(&g_aval, 3, "
        "memory_order_relaxed);\n"
        "  exp += (int)atomic_fetch_xor_explicit(&g_aval, 1, "
        "memory_order_relaxed);\n"
        "  if (atomic_compare_exchange_weak(&g_aval, &exp, 4)) exp++;\n"
        "  if (atomic_compare_exchange_strong(&g_aval, &exp, 5)) exp++;\n",
        "  if (atomic_compare_exchange_weak_explicit(&g_aval, &exp, 6, "
        "memory_order_seq_cst, memory_order_relaxed)) exp++;\n"
        "  if (atomic_compare_exchange_strong_explicit(&g_aval, &exp, 7, "
        "memory_order_seq_cst, memory_order_relaxed)) exp++;\n"
        "  return is_fetching_slots + PLACEHOLDER_COUNT + exp + "
        "(int)q->head;\n"
        "}\n"};
    char at_src[2048];
    size_t li, pos = 0;
    for (li = 0; li < sizeof(k_at_lines) / sizeof(k_at_lines[0]); li++) {
      size_t ll = strlen(k_at_lines[li]);
      memcpy(at_src + pos, k_at_lines[li], ll);
      pos += ll;
    }
    at_src[pos] = '\0';

    /* `iso-c99`: `_Atomic` and `<stdatomic.h>` untouched */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(at_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#include <stdatomic.h>") != NULL);
    ASSERT(strstr(out, "_Atomic(size_t) head;") != NULL);
    ASSERT(strstr(out, "atomic_fetch_add_explicit(&g_aval") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* `watcom` & `modern`: lowered to `volatile` with proper scoping & CAS */
    for (li = 0; li < 2; li++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = (li == 0) ? CDD_TARGET_PROFILE_MSVC_MODERN
                                     : CDD_TARGET_PROFILE_WATCOM;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(at_src), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "#include <stdatomic.h>") == NULL);
      ASSERT(strstr(out, "volatile size_t head;") != NULL);
      ASSERT(strstr(out, "atomic_load(&(head))") == NULL);
      ASSERT(strstr(out, "static volatile size_t *used_memory_per_thr") !=
             NULL);
      ASSERT(strstr(out, "used_memory_per_thr[idx] += 8;") != NULL);
      ASSERT(strstr(out, "is_fetching_slots += 1;") != NULL);
      ASSERT(strstr(out, "enum { PLACEHOLDER_COUNT = 5 };") != NULL);
      ASSERT(strstr(out, "atomic_load(&(PLACEHOLDER_COUNT))") == NULL);
      ASSERT(strstr(out, "atomic_compare_exchange_") == NULL);
      ASSERT(strstr(out, "__awm_atom_cas_ret(") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 3. C23 `nullptr` & `constexpr` identifier safety */
  {
    static const char k_c23_id_src[] = "static char *const nullptr = 0;\n"
                                       "static int constexpr;\n"
                                       "void g_np(char *const *p);\n"
                                       "int f_c23_ids(void) {\n"
                                       "  constexpr = 0;\n"
                                       "  g_np(&nullptr);\n"
                                       "  return constexpr + (nullptr != 0);\n"
                                       "}\n";
    static const char k_c23_member_src[] =
        "struct HasC23Names { int nullptr; int constexpr; };\n"
        "int use_c23_members(struct HasC23Names *p) {\n"
        "  struct HasC23Names s = { 0, 0 };\n"
        "  p->nullptr = 1;\n"
        "  s.constexpr = 2;\n"
        "  return p->nullptr + s.constexpr;\n"
        "}\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_c23_id_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "static char *const nullptr = 0;") != NULL);
    ASSERT(strstr(out, "g_np(&nullptr);") != NULL);
    ASSERT(strstr(out, "static int constexpr;") != NULL);
    ASSERT(strstr(out, "constexpr = 0;") != NULL);
    ASSERT(strstr(out, "((void *)0)") == NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_c23_member_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "int nullptr;") != NULL);
    ASSERT(strstr(out, "int constexpr;") != NULL);
    ASSERT(strstr(out, "p->nullptr = 1;") != NULL);
    ASSERT(strstr(out, "s.constexpr = 2;") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Verifies minimal reproducers 4a (`STATIC inline` / `inline STATIC`
 * macro storage-class preservation), 4b (`unsigned char [__min_size(32)]`
 * unnamed multi-token array parameter decay), 5a (OpenWatcom `__has_include`),
 * 5b (MSVC invalid-UTF8 comment hygiene), and 5c (`#if`-in-macro-arg hoisting).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_repro_4_5_inline_param_watcom_hygiene(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* 4a & 4b: `STATIC inline`, `inline STATIC`, and `unsigned char [...]` */
  {
    static const char k_inl_arr_src[] =
        "#define STATIC static\n"
        "#define PRIVATE static\n"
        "#define LOCAL static\n"
        "#define __min_size(x) static (x)\n"
        "STATIC inline int patmatch(char *p) { return *p; }\n"
        "inline STATIC char *getpwd(void) { return 0; }\n"
        "PRIVATE inline int priv_fn(void) { return 1; }\n"
        "LOCAL inline int loc_fn(void) { return 2; }\n"
        "void SHA256_Final(unsigned char [__min_size(32)], void *);\n"
        "void SHA512_Final(const unsigned long int [static 8]);\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_inl_arr_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "static STATIC") == NULL);
    ASSERT(strstr(out, "STATIC static __inline") == NULL);
    ASSERT(strstr(out, "__inline STATIC static") == NULL);
    ASSERT(strstr(out, "static PRIVATE") == NULL);
    ASSERT(strstr(out, "static LOCAL") == NULL);
    ASSERT(strstr(out, "STATIC __inline int patmatch") != NULL);
    ASSERT(strstr(out, "__inline STATIC char *getpwd") != NULL);
    ASSERT(strstr(out, "unsigned *") == NULL);
    ASSERT(strstr(out, "unsigned char *") != NULL);
    ASSERT(strstr(out, "const unsigned long int *") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 5a, 5b & 5c: Watcom `__has_include`, invalid UTF-8 comments, `#if` in
        macro call argument lists */
  {
    static const char *const k_hyg_lines[] = {
        "/* ISO-8859-1 Bj\xf6rn and valid UTF-8 \xc3\xb6 \xe2\x82\xac "
        "\xf0\x9f\x98\x80 and bad \x80 \xc0x \xe0\x80x \xf0\x80\x80x \xf8 */\n"
        "// line comment with \xf6 byte\n"
        "#define CALL_M(a, b) ((a) + (b)) /* macro comment \xf6 */\n"
        "#ifdef __has_include\n"
        "#if __has_include(<stdio.h>) && "
        "__has_include(\"cdd_build_c3_watcom_test_hdr.h\")\n"
        "int g_hi_ok = 1;\n"
        "#elif __has_include(<nonexistent_watcom_xyz_hdr.h>)\n"
        "int g_hi_ok = 2;\n"
        "#endif\n"
        "#endif\n",
        "#ifndef __has_include\n"
        "int g_no_hi = 1;\n"
        "#endif\n"
        "#if defined(__has_include) && !__has_include(\"missing_wat_hdr.h\")\n"
        "int g_def_hi = 1;\n"
        "#endif\n"
        "int mac_pp_fn(int a, int b, int c) {\n"
        "  int r1 = CALL_M(a,\n"
        "#if 0\n"
        "    b\n"
        "#else\n"
        "    c\n"
        "#endif\n"
        "  );\n",
        "  int r2 = CALL_M(a,\n"
        "#if 1\n"
        "    b\n"
        "#else\n"
        "    c\n"
        "#endif\n"
        "  );\n"
        "  int r3 = CALL_M(a,\n"
        "#ifdef USE_B_ARG\n"
        "    b\n"
        "#else\n"
        "    c\n"
        "#endif\n"
        "  );\n"
        "  return r1 + r2 + r3;\n"
        "}\n"};
    const char *inc_dirs[1];
    FILE *fh = fopen("cdd_build_c3_watcom_test_hdr.h", "wb");
    char hyg_src[1536];
    size_t hli, hpos = 0;
    ASSERT(fh != NULL);
    fputs("int wat_hdr_ok;\n", fh);
    fclose(fh);
    inc_dirs[0] = ".";
    for (hli = 0; hli < sizeof(k_hyg_lines) / sizeof(k_hyg_lines[0]); hli++) {
      size_t hll = strlen(k_hyg_lines[hli]);
      memcpy(hyg_src + hpos, k_hyg_lines[hli], hll);
      hpos += hll;
    }
    hyg_src[hpos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg.include_dirs = inc_dirs;
    cfg.num_include_dirs = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(hyg_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    remove("cdd_build_c3_watcom_test_hdr.h");

    ASSERT(strstr(out, "__has_include") == NULL);
    ASSERT(strstr(out, "#if 1 && 1") != NULL);
    ASSERT(strstr(out, "#elif 0") != NULL);
    ASSERT(strstr(out, "\\xf6") != NULL);
    ASSERT(memchr(out, 0xf6, strlen(out)) == NULL);
    /* Valid UTF-8 sequences preserved */
    ASSERT(strstr(out, "\xc3\xb6") != NULL);
    /* `#ifdef USE_B_ARG` hoisted outside `CALL_M(...)` */
    ASSERT(strstr(out, "#ifdef USE_B_ARG\nCALL_M(") != NULL ||
           strstr(out, "CALL_M(a, b)") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Verifies minimal reproducers 6a–6e (C++ keyword C identifiers,
 * `*const` pointer hoisting, mid-block `#define` dependency, multi-declarator &
 * mid-block unsized arrays, full-extent `for (int ci = ...)` renaming) and
 * 7a–7d (`sizeof`-macro non-VLA, `<alloca.h>` guard, `#if USE_VLA` conditional
 * VLA scoping, `case K:` & `"ab" || 0` constant folding).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_repro_6_7_hoisting_for_vla_const_fold(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* 6a, 6b, 6c, 6d, 6e */
  {
    static const char *const k_h_lines[] = {
        "void *xmalloc(int n);\n"
        "void g_use(int v);\n"
        "void h_use(int v);\n"
        "int hoist_repros(int n, int *p, char *str, char *bp, int cond, int c, "
        "int c2) {\n"
        "  int x = 1;\n"
        "  (void)x;\n"
        "  char *template = (char *)xmalloc(n);\n"
        "  char **new = (char **)xmalloc(n);\n"
        "  int class = 4;\n"
        "  int delete = 5;\n",
        "  int *const q = p;\n"
        "  const int *r = p;\n"
        "  if (!bp) return -1;\n"
        "#define ARBITRARY_LIMIT 101\n"
        "#define ADD_LIM(v) ((v) + ARBITRARY_LIMIT)\n"
        "  char buf[ARBITRARY_LIMIT];\n"
        "  char buf2[ADD_LIM(2)];\n"
        "#undef ARBITRARY_LIMIT\n",
        "  char *s = str, *formats[] = { \"a\", \"b\" };\n"
        "  unsigned long a[] = { 1, 2, 3 };\n"
        "  char *labels[] = { \"x\", \"y\", \"z\" };\n"
        "  for (int ci = c; ci <= c2; ci++) if (cond) g_use(ci); else "
        "h_use(ci);\n"
        "  for (int ci = 0; ci < c2; ci++) if (cond) { int k = c; h_use(k + "
        "ci); } else { g_use(ci); }\n"
        "  return (template != 0) + (new != 0) + class + delete + *q + *r + "
        "buf[0] + buf2[0] + (s != 0) + (formats[0] != 0) + (int)a[0] + "
        "(labels[2] != 0);\n"
        "}\n"};
    char h_src[2048];
    size_t li, pos = 0;
    const char *def_pos, *use_pos;
    for (li = 0; li < sizeof(k_h_lines) / sizeof(k_h_lines[0]); li++) {
      size_t ll = strlen(k_h_lines[li]);
      memcpy(h_src + pos, k_h_lines[li], ll);
      pos += ll;
    }
    h_src[pos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(h_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* 6a: `template =` and `new =` preserved */
    ASSERT(strstr(out, "char *template;") != NULL ||
           strstr(out, "char * template;") != NULL);
    ASSERT(strstr(out, "template = (char *)xmalloc(n);") != NULL);
    ASSERT(strstr(out, "new = (char **)xmalloc(n);") != NULL);
    ASSERT(strstr(out, "class = 4;") != NULL);
    ASSERT(strstr(out, "delete = 5;") != NULL);
    /* 6b: `*const q` hoisted as `int *q;` + `q = p;`, `const int *r` kept */
    ASSERT(strstr(out, "int * const q;") == NULL);
    ASSERT(strstr(out, "int *const q;") == NULL);
    ASSERT(strstr(out, "int *q;") != NULL || strstr(out, "int * q;") != NULL);
    ASSERT(strstr(out, "q = p;") != NULL);
    ASSERT(strstr(out, "const int *r;") != NULL ||
           strstr(out, "const int * r;") != NULL);
    /* 6c: `ARBITRARY_LIMIT` NEVER appears before `#define ARBITRARY_LIMIT` */
    def_pos = strstr(out, "#define ARBITRARY_LIMIT");
    use_pos = strstr(out, "ARBITRARY_LIMIT");
    ASSERT(def_pos != NULL && use_pos > def_pos);
    ASSERT(strstr(out, "char buf[101];") != NULL);
    ASSERT(strstr(out, "char buf2[((2) + 101)];") != NULL);
    /* 6d: `formats[2]`, `a[3]`, `labels[3]` + clean element assignments */
    ASSERT(strstr(out, "*formats[2];") != NULL);
    ASSERT(strstr(out, "unsigned long a[3];") != NULL);
    ASSERT(strstr(out, "*labels[3];") != NULL);
    ASSERT(strstr(out, "formats[0] = \"a\";") != NULL);
    ASSERT(strstr(out, "a[2] = 3;") != NULL);
    ASSERT(strstr(out, "labels[2] = \"z\";") != NULL);
    /* 6e: colliding second `for (int ci = ...)` renamed in both `if` & `else`
     */
    ASSERT(strstr(out, "h_use(k + __cdd_for_ci_1)") != NULL);
    ASSERT(strstr(out, "g_use(__cdd_for_ci_1)") != NULL);

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 7a, 7b, 7c, 7d: VLA macro bounds, `<alloca.h>` guard, `#if USE_VLA`,
        `case K:` & `"ab" || 0` folding */
  {
    static const char *const k_vcf_lines[] = {
        "#define cast_int(i) ((int)(i))\n"
        "#define numints cast_int(sizeof(double)/sizeof(int))\n"
        "#define BOUND(s) ((s) * 2)\n"
        "const int K = 3;\n"
        "static const int NEED_OPTIONS = \"ab\" || 0;\n"
        "static const int NO_OPTS = \"\" && 0;\n"
        "int test_vla_cf(int n, int x) {\n"
        "  unsigned int a[numints];\n"
        "  static char sbuf[sizeof(\"Sig\") + BOUND(4)];\n",
        "#if USE_VLA\n"
        "  char msg_ctxt_id[n];\n"
        "  msg_ctxt_id[0] = 1;\n"
        "#else\n"
        "  char fbuf[16];\n"
        "  char *msg_ctxt_id = fbuf;\n"
        "  msg_ctxt_id[0] = 2;\n"
        "#endif\n"
        "  a[0] = (unsigned int)sbuf[0] + (unsigned int)msg_ctxt_id[0];\n"
        "  switch (x) {\n"
        "  case K: return (int)a[0] + NEED_OPTIONS + NO_OPTS;\n"
        "  default: return 0;\n"
        "  }\n"
        "}\n"};
    char k_vla_cf_src[1536];
    size_t vli, vpos = 0;
    const char *if_vla_pos, *decl_msg_pos;
    for (vli = 0; vli < sizeof(k_vcf_lines) / sizeof(k_vcf_lines[0]); vli++) {
      size_t vll = strlen(k_vcf_lines[vli]);
      memcpy(k_vla_cf_src + vpos, k_vcf_lines[vli], vll);
      vpos += vll;
    }
    k_vla_cf_src[vpos] = '\0';

    /* Test on `iso-c89` with `CDD_VLA_MODE_ALLOCA` (verifies `<alloca.h>`) */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.vla_mode = CDD_VLA_MODE_ALLOCA;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_vla_cf_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* 7a: `a[numints]` and `static char sbuf[...]` untouched */
    ASSERT(strstr(out, "unsigned int a[numints];") != NULL);
    ASSERT(strstr(out, "static char sbuf[sizeof(\"Sig\") + BOUND(4)];") !=
           NULL);
    /* 7b: `<alloca.h>` guard injected */
    ASSERT(strstr(out, "#include <alloca.h>") != NULL);
    ASSERT(strstr(out, "defined(__APPLE__)") != NULL);
    /* 7c: `char *msg_ctxt_id` stays INSIDE `#if USE_VLA` */
    if_vla_pos = strstr(out, "#if USE_VLA");
    decl_msg_pos = strstr(out, "msg_ctxt_id");
    ASSERT(if_vla_pos != NULL && decl_msg_pos != NULL &&
           decl_msg_pos > if_vla_pos);
    /* 7d: `case 3:` and `NEED_OPTIONS = 1;` */
    ASSERT(strstr(out, "case 3:") != NULL);
    ASSERT(strstr(out, "static const int NEED_OPTIONS = 1;") != NULL);
    ASSERT(strstr(out, "static const int NO_OPTS = 0;") != NULL);

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Verifies minimal reproducers 8a–8d (>324-entry dynamic heap arrays &
 * nested `.member` non-designator safety, `(struct S){}` empty compound
 * literals, `BZ_API(fn)(void)` macro-wrapped functions, `modern` & `iso-c99`
 * designated-initializer conservatism, `#if` preservation in array
 * initializers, `const` struct field casts, `BC_LEX_KW_ENTRY` & `.u.range.min`
 * lowering, and `LITERAL(Subexp){ ... }` unbraced `if`/`else` & `#ifdef`
 * compound literals).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_repro_8_desig_struct_arrays_and_cl(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* 8a: >324-entry `configs[]` with `server.always_show_logo` + >324-entry
         `[329] = 42` designated array (dynamic heap buffers!) */
  {
    struct c_low_strbuf_t big_sb;
    int k;
    memset(&big_sb, 0, sizeof(big_sb));
    ASSERT_EQ(CDD_C_SUCCESS,
              c_low_sb_append(&big_sb,
                              "struct Srv { int always_show_logo; };\n"
                              "extern struct Srv server;\n"
                              "int createBoolConfig(const char *s, int v);\n"
                              "static int g_sparse[335] = { [0] = 1, [330] = "
                              "77 };\n"
                              "void init_cfgs(void) {\n"
                              "  int configs[] = {\n"));
    for (k = 0; k < 330; k++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                c_low_sb_append(&big_sb, "    createBoolConfig(\"x\", "
                                         "server.always_show_logo),\n"));
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              c_low_sb_append(&big_sb, "  };\n  (void)configs;\n}\n"));

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_sb.data), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "configs[0] =") == NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_sb.data), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, ", 77 }") != NULL);
    ASSERT(strstr(out, "configs[329] =") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_free(&big_sb));
  }

  /* 8b: `(struct S){}` -> `{ 0 }`, `BZ_API(BZ2_bzlibVersion)(void)` untouched,
         `modern` & `iso-c99` preserve `{ { .s = "x", .sub = (E[]){{ .s = "y" }}
         } }` while `modern` normalizes `{ MAKE_ARG(1, 2), .subargs = 0 }` */
  {
    static const char k_8b_src[] =
        "#define BZ_API(func) func\n"
        "#define MAKE_ARG(a, b) (a), (b)\n"
        "struct S { int x; };\n"
        "typedef struct E { const char *s; struct E *sub; } E;\n"
        "struct Arg { int a; int b; void *subargs; };\n"
        "const char *BZ_API(BZ2_bzlibVersion)(void) { return \"1.0.8\"; }\n"
        "void test_8b(struct S *r) {\n"
        "  *r = (struct S){};\n"
        "  E arr[] = { { .s = \"x\", .sub = (E[]){ { .s = \"y\" } } } };\n"
        "  struct Arg ag = { MAKE_ARG(1, 2), .subargs = 0 };\n"
        "  (void)arr; (void)ag;\n"
        "}\n";
    int p_idx;
    for (p_idx = 0; p_idx < 2; p_idx++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = (p_idx == 0) ? CDD_TARGET_PROFILE_MSVC_MODERN
                                        : CDD_TARGET_PROFILE_ISO_C99;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_8b_src), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "_pad") == NULL);
      ASSERT(strstr(out, "(struct S){ 0 }") != NULL);
      ASSERT(strstr(out, "const char *BZ_API(BZ2_bzlibVersion)(void)") != NULL);
      ASSERT(strstr(out, ".s = \"x\"") != NULL);
      ASSERT(strstr(out, "arr[0] =") == NULL);
      if (p_idx == 0) {
        ASSERT(strstr(out, "{ (1), (2), 0 }") != NULL);
      }
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 8c & 8d: Watcom / C89 designated struct arrays, `#ifdef` inside arrays,
     `const void *const dfa`, `BC_LEX_KW_ENTRY`, `.u.range.min`, plain C89
     positional preservation, `o = { 1, 0, { 0 }, 0, 0 }`, and
     `LITERAL(Subexp){ ... }` in unbraced `if`/`else` & `#ifdef` */
  {
    static const char *const k_8cd_lines[] = {
        "#define CFUNC_PASTE(fn, nm, ar) { .fptr = { .a ## ar = fn }, nm, ar "
        "}\n"
        "struct cfn_t { union { int a1; int a2; } fptr; const char *nm; int "
        "ar; };\n"
        "static const struct cfn_t g_cfns[] = { CFUNC_PASTE(7, \"neg\", 1) "
        "};\n",
        "#define BC_LEX_KW_ENTRY(a, b, c) { .data = (b) | (c), .name = a }\n"
        "#define LITERAL(T) (T)\n"
        "struct entry { const char *k; int v; };\n"
        "static const struct entry tab[] = { { \"a\", 1 }, { \"b\", 2 } };\n"
        "struct Kw { const char *name; int data; };\n"
        "static const struct Kw g_kw[] = {\n"
        "#ifdef HAVE_IF_KW\n"
        "  BC_LEX_KW_ENTRY(\"if\", 1, 2),\n"
        "#endif\n"
        "  BC_LEX_KW_ENTRY(\"for\", 4, 8)\n"
        "};\n",
        "struct Range { int min; int max; };\n"
        "struct Spec { int kind; union { struct Range range; int single; } u; "
        "};\n"
        "static const struct Spec g_sp = { .kind = 1, .u.range.min = 2, "
        ".u.range.max = 9 };\n"
        "struct opts { int a; int b; int arr[2]; int c; int d; };\n"
        "typedef struct { int a; const void *const dfa; } ctx_t;\n"
        "struct Filter { int id; int init; };\n"
        "typedef struct { int nodes; int maxstk; int hasmin; } Subexp;\n",
        "Subexp build_sub(int cond, Subexp lh, Subexp rh, const void *dfa, int "
        "dyn) {\n"
        "  struct opts o_const = { 1, 0, { 0 }, 0, 0 };\n"
        "  struct opts o_dyn = { dyn, 0, { 0 }, 0, 0 };\n"
        "  ctx_t mctx = { .dfa = dfa };\n"
        "  struct Filter filters[2] = { { .id = 1, .init = 0 }, { .id = 2, "
        ".init = dyn } };\n"
        "  struct Spec lsp = { .kind = dyn, .u.range.min = 3, .u.range.max = 7 "
        "};\n",
        "#ifdef USE_FAST_SUB\n"
        "  Subexp s_br = LITERAL(Subexp){ lh.nodes, rh.maxstk, rh.hasmin || "
        "lh.hasmin };\n"
        "#else\n"
        "  Subexp s_br = (Subexp){ 0, 0, 0 };\n"
        "#endif\n"
        "  (void)o_const; (void)o_dyn; (void)mctx; (void)filters; (void)lsp; "
        "(void)s_br; (void)tab; (void)g_kw; (void)g_sp;\n"
        "  if (cond)\n"
        "    return LITERAL(Subexp){ lh.nodes, rh.maxstk, rh.hasmin || "
        "lh.hasmin };\n"
        "  else\n"
        "    return (Subexp){ rh.nodes, lh.maxstk, 0 };\n"
        "}\n"};
    char s_8cd[3072];
    size_t li, pos = 0;
    for (li = 0; li < sizeof(k_8cd_lines) / sizeof(k_8cd_lines[0]); li++) {
      size_t ll = strlen(k_8cd_lines[li]);
      memcpy(s_8cd + pos, k_8cd_lines[li], ll);
      pos += ll;
    }
    s_8cd[pos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(s_8cd), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* Token-pasting `#define CFUNC_PASTE` call lowered & `#define` intact */
    ASSERT(strstr(out, "#define CFUNC_PASTE(fn, nm, ar)") != NULL);
    ASSERT(strstr(out, "{ { 7 }, \"neg\", 1 }") != NULL);

    /* Plain valid C89 positional tables & constant local structs untouched */
    ASSERT(strstr(out,
                  "static const struct entry tab[] = { { \"a\", 1 }, { \"b\", "
                  "2 } };") != NULL);
    ASSERT(strstr(out, "struct opts o_const = { 1, 0, { 0 }, 0, 0 };") != NULL);
    /* Dynamic struct with `{ 0 }` sub-array NEVER emits `.arr = { 0 };` */
    ASSERT(strstr(out, ".arr = { 0 }") == NULL);
    /* `#ifdef HAVE_IF_KW` preserved on its own line + `BC_LEX_KW_ENTRY` lowered
     */
    ASSERT(strstr(out, "#ifdef HAVE_IF_KW\n") != NULL);
    ASSERT(strstr(out, "{ \"if\", (1) | (2) }") != NULL);
    /* Nested `.u.range.min` lowered both globally and locally */
    ASSERT(strstr(out, "{ 1, { { 2, 9 } } }") != NULL);
    ASSERT(strstr(out, "lsp.u.range.min = 3;") != NULL);
    ASSERT(strstr(out, "lsp.u.range.max = 7;") != NULL);
    /* Top-level `const` field cast */
    ASSERT(strstr(out, "*(void **)&mctx.dfa = (void *)dfa;") != NULL);
    /* Local designated struct array lowered to leaf assignments */
    ASSERT(strstr(out, "filters[0].id = 1;") != NULL);
    ASSERT(strstr(out, "filters[1].init = dyn;") != NULL);
    ASSERT(strstr(out, "filters[0] = {") == NULL);
    /* `LITERAL(Subexp){ ... }` lowered field-by-field, `||` intact, unbraced
       `if`/`else` wrapped in `{ ... }` */
    ASSERT(strstr(out, "| |") == NULL);
    ASSERT(strstr(out, "rh.hasmin || lh.hasmin") != NULL);
    ASSERT(strstr(out, ".nodes = lh.nodes;") != NULL);
    ASSERT(strstr(out, "if (cond) {") != NULL);
    ASSERT(strstr(out, "else {") != NULL);

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

#ifdef CDD_BUILD_TESTS
    /* Step-fail and alloc-fail fault-injection sweep on 8c/8d constructs
       split into compact TUs to avoid O(N^4) AST token-lookup blowup */
    {
      static const char *const k_8cd_parts[] = {
          "#define BC_LEX_KW_ENTRY(a, b, c) { .data = (b) | (c), .name = a }\n"
          "struct Kw { const char *name; int data; };\n"
          "static const struct Kw g_kw[] = {\n#ifdef HAVE_IF_KW\n"
          "  BC_LEX_KW_ENTRY(\"if\", 1, 2),\n#endif\n"
          "  BC_LEX_KW_ENTRY(\"for\", 4, 8)\n};\n",
          "struct Range { int min; int max; };\n"
          "struct Spec { int kind; union { struct Range range; int s; } u; };\n"
          "static const struct Spec g_sp = { .kind = 1, .u.range.min = 2, "
          ".u.range.max = 9 };\n"
          "void f_sp(int dyn) { struct Spec l = { .kind = dyn, "
          ".u.range.min = 3, .u.range.max = 7 }; (void)l; (void)g_sp; }\n",
          "struct opts { int a; int arr[2]; int c; };\n"
          "typedef struct { int a; const void *const dfa; } ctx_t;\n"
          "struct Filter { int id; int init; };\n"
          "void f_om(const void *dfa, int dyn) {\n"
          "  struct opts od = { dyn, { 0 }, 0 };\n"
          "  ctx_t mc = { .dfa = dfa };\n"
          "  struct Filter fl[2] = { { .id = 1, .init = 0 }, "
          "{ .id = 2, .init = dyn } };\n"
          "  (void)od; (void)mc; (void)fl;\n}\n",
          "#define LITERAL(T) (T)\n"
          "typedef struct { int nodes; int maxstk; int hasmin; } Subexp;\n"
          "Subexp f_sub(int c, Subexp a, Subexp b) {\n"
          "#ifdef F\n  Subexp s = LITERAL(Subexp){ a.nodes, b.maxstk, "
          "b.hasmin || a.hasmin };\n#else\n  Subexp s = (Subexp){ 0, 0, 0 };\n"
          "#endif\n  (void)s;\n  if (c) return LITERAL(Subexp){ a.nodes, "
          "b.maxstk, 1 };\n  else return (Subexp){ b.nodes, a.maxstk, 0 };\n"
          "}\n"};
      size_t pi;
      for (pi = 0; pi < sizeof(k_8cd_parts) / sizeof(k_8cd_parts[0]); pi++) {
        int fk;
        ASSERT_EQ(CDD_C_SUCCESS,
                  test_c_low_sweep_phases(k_8cd_parts[pi], &cfg, 0));
        for (fk = 1; fk <= 180; fk++) {
          cdd_c_error_t frc;
          int rem;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_8cd_parts[pi]), &tree));
          g_cdd_alloc_fail = fk;
          frc = cdd_transform_c_lowering(tree, &cfg);
          rem = g_cdd_alloc_fail;
          g_cdd_alloc_fail = 0;
          ASSERT(frc == CDD_C_SUCCESS || frc == CDD_C_ERROR_MEMORY);
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (rem > 0)
            break;
        }
      }
    }
#endif
  }

  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_C_LOWERING_ZERO_PATCH_H */
