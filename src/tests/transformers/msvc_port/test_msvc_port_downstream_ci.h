/**
 * @file test_msvc_port_downstream_ci.h
 * @brief Unit, cross-header, and OOM/step fault-injection coverage tests for
 * downstream CI CST lowering fixes (`redis`/`valkey` non-first union designated
 * initializers, `busybox` `#if` inside `sizeof(union)` and `#undef` hygiene,
 * `dash` dead-branch label pruning and `vfork` `#ifdef __GLIBC__` / `const`
 * pointees, and `memcached` `stat` member disambiguation, cross-header C99
 * anonymous aggregate lowering, and `#define` lexical shadow alpha-renaming).
 */
#ifndef TEST_MSVC_PORT_DOWNSTREAM_CI_H
#define TEST_MSVC_PORT_DOWNSTREAM_CI_H

/* clang-format off */
#include <greatest.h>
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include "c_str_span.h"
#include "cdd_cst_transform.h"
#include "classes/emit/cdd_cst_emit.h"
#include "classes/parse/cdd_cst_parser.h"
#include "functions/parse/fs.h"
#include "transformers/c_lowering/c_lowering_internal.h"
#include "transformers/gnu_standardizer/gnu_standardizer_internal.h"
#include "transformers/msvc_port/msvc_port_internal.h"
#include "transformers/msvc_port/vfork_lowering_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Runs `CDD_STEP_FAIL_BEGIN` and allocator OOM sweeps over
 * `cdd_transform_c_lowering` for `src` under `cfg`.
 *
 * @param[in] src C translation unit source text.
 * @param[in] cfg Active transformation configuration.
 * @return CDD_C_SUCCESS on completion, or error code on unexpected setup error.
 */
static NO_DISCARD cdd_c_error_t
ds_ci_sweep_c_lowering(const char *src, const cdd_transform_config_t *cfg) {
  cdd_cst_tree_t *t = NULL;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  int tot_ms;
  int fi;
  rc = cdd_cst_parse(az_span_create_from_str(src), &t);
  if (rc != CDD_C_SUCCESS)
    return rc;
  CDD_STEP_FAIL_BEGIN(100000);
  rc = cdd_transform_c_lowering(t, cfg);
  tot_ms = 100000 - g_cdd_step_fail;
  CDD_STEP_FAIL_BEGIN(0);
  rc = cdd_c_keep_err(rc, cdd_cst_tree_free(t));
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (fi = 1; fi <= tot_ms; fi++) {
    rc = cdd_cst_parse(az_span_create_from_str(src), &t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    CDD_STEP_FAIL_BEGIN(fi);
    g_cdd_last_alloc_err = cdd_transform_c_lowering(t, cfg);
    CDD_STEP_FAIL_BEGIN(0);
    rc = cdd_cst_tree_free(t);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  for (fi = 1; fi <= 40; fi++) {
    int rem;
    rc = cdd_cst_parse(az_span_create_from_str(src), &t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    g_cdd_alloc_fail = fi;
    g_cdd_last_alloc_err = cdd_transform_c_lowering(t, cfg);
    rem = g_cdd_alloc_fail;
    g_cdd_alloc_fail = 0;
    rc = cdd_cst_tree_free(t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (g_cdd_last_alloc_err == CDD_C_SUCCESS && rem > 0)
      break;
  }
  {
    int fk;
    for (fk = 0; fk < 4; fk++) {
      volatile int *fctr =
          (fk == 0) ? &g_cdd_cst_alloc_node_fail
                    : ((fk == 1) ? &g_cdd_cst_alloc_token_fail
                                 : ((fk == 2) ? &g_cdd_cst_realloc_fail
                                              : &g_cdd_strdup_fail));
      for (fi = 1; fi <= 35; fi++) {
        int rem;
        rc = cdd_cst_parse(az_span_create_from_str(src), &t);
        if (rc != CDD_C_SUCCESS)
          return rc;
        *fctr = fi;
        g_cdd_last_alloc_err = cdd_transform_c_lowering(t, cfg);
        rem = *fctr;
        *fctr = 0;
        rc = cdd_cst_tree_free(t);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (g_cdd_last_alloc_err == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#else
  rc = cdd_cst_parse(az_span_create_from_str(src), &t);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_c_keep_err(cdd_transform_c_lowering(t, cfg), cdd_cst_tree_free(t));
#endif
  return rc;
}

/**
 * @brief Runs `CDD_STEP_FAIL_BEGIN` and allocator OOM sweeps over
 * `cdd_transform_msvc` for `src` under `cfg`.
 *
 * @param[in] src C translation unit source text.
 * @param[in] cfg Active transformation configuration.
 * @return CDD_C_SUCCESS on completion, or error code on unexpected setup error.
 */
static NO_DISCARD cdd_c_error_t
ds_ci_sweep_msvc_port(const char *src, const cdd_transform_config_t *cfg) {
  cdd_cst_tree_t *t = NULL;
  cdd_c_error_t rc;
#ifdef CDD_BUILD_TESTS
  int tot_ms;
  int fi;
  rc = cdd_cst_parse(az_span_create_from_str(src), &t);
  if (rc != CDD_C_SUCCESS)
    return rc;
  CDD_STEP_FAIL_BEGIN(100000);
  rc = cdd_transform_msvc(t, cfg);
  tot_ms = 100000 - g_cdd_step_fail;
  CDD_STEP_FAIL_BEGIN(0);
  rc = cdd_c_keep_err(rc, cdd_cst_tree_free(t));
  if (rc != CDD_C_SUCCESS)
    return rc;
  for (fi = 1; fi <= tot_ms; fi++) {
    rc = cdd_cst_parse(az_span_create_from_str(src), &t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    CDD_STEP_FAIL_BEGIN(fi);
    g_cdd_last_alloc_err = cdd_transform_msvc(t, cfg);
    CDD_STEP_FAIL_BEGIN(0);
    rc = cdd_cst_tree_free(t);
    if (rc != CDD_C_SUCCESS)
      return rc;
  }
  for (fi = 1; fi <= 45; fi++) {
    int rem;
    rc = cdd_cst_parse(az_span_create_from_str(src), &t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    g_cdd_alloc_fail = fi;
    g_cdd_last_alloc_err = cdd_transform_msvc(t, cfg);
    rem = g_cdd_alloc_fail;
    g_cdd_alloc_fail = 0;
    rc = cdd_cst_tree_free(t);
    if (rc != CDD_C_SUCCESS)
      return rc;
    if (g_cdd_last_alloc_err == CDD_C_SUCCESS && rem > 0)
      break;
  }
  {
    int fk;
    for (fk = 0; fk < 3; fk++) {
      volatile int *fctr = (fk == 0) ? &g_cdd_cst_realloc_fail
                                     : ((fk == 1) ? &g_cdd_cst_alloc_token_fail
                                                  : &g_cdd_strdup_fail);
      for (fi = 1; fi <= 35; fi++) {
        int rem;
        rc = cdd_cst_parse(az_span_create_from_str(src), &t);
        if (rc != CDD_C_SUCCESS)
          return rc;
        *fctr = fi;
        g_cdd_last_alloc_err = cdd_transform_msvc(t, cfg);
        rem = *fctr;
        *fctr = 0;
        rc = cdd_cst_tree_free(t);
        if (rc != CDD_C_SUCCESS)
          return rc;
        if (g_cdd_last_alloc_err == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#else
  rc = cdd_cst_parse(az_span_create_from_str(src), &t);
  if (rc != CDD_C_SUCCESS)
    return rc;
  rc = cdd_c_keep_err(cdd_transform_msvc(t, cfg), cdd_cst_tree_free(t));
#endif
  return rc;
}

/**
 * @brief Covers `gnu_tokens_to_str` trailing preprocessor newline handling,
 * `c_lower_designated_inits` non-first union member preservation under
 * `MSVC_MODERN`, and `c_low_dce_replace_and_clean_labels` dead-label pruning.
 *
 * @return Greatest test result.
 */
TEST test_downstream_ci_gnu_desig_and_dce_labels(void) {
  /* 1. gnu_tokens_to_str with trailing/mid preprocessor directive & trivia */
  {
    cdd_token_t tks[6];
    cdd_trivia_t trv;
    char buf[64];
    char tight[16];
    memset(tks, 0, sizeof(tks));
    memset(&trv, 0, sizeof(trv));
    tks[0].kind = CDD_TOKEN_IDENTIFIER;
    tks[0].start = (const uint8_t *)"int";
    tks[0].length = 3;
    tks[1].kind = CDD_TOKEN_PREPROC_ENDIF;
    tks[1].start = (const uint8_t *)"#endif";
    tks[1].length = 6;
    tks[2].kind = CDD_TOKEN_IDENTIFIER;
    tks[2].start = (const uint8_t *)"x";
    tks[2].length = 1;
    tks[3].kind = CDD_TOKEN_IDENTIFIER;
    tks[3].start = (const uint8_t *)"y";
    tks[3].length = 1;
    tks[3].leading_trivia = &trv;
    tks[4].kind = CDD_TOKEN_MINUS;
    tks[4].start = (const uint8_t *)"-";
    tks[4].length = 1;
    tks[4].offset = 10;
    tks[5].kind = CDD_TOKEN_MINUS;
    tks[5].start = (const uint8_t *)"-";
    tks[5].length = 1;
    tks[5].offset = 12;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_tokens_to_str(tks, 2, buf, sizeof(buf)));
    ASSERT_STR_EQ("int\n#endif\n", buf);
    ASSERT_EQ(CDD_C_SUCCESS, gnu_tokens_to_str(tks, 6, buf, sizeof(buf)));
    ASSERT_STR_EQ("int\n#endif\nx y- -", buf);
    tks[3].start = (const uint8_t *)"\\";
    tks[3].length = 1;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_tokens_to_str(tks, 5, buf, sizeof(buf)));
    ASSERT_STR_EQ("int\n#endif\nx-", buf);
    tks[3].length = 0;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_tokens_to_str(tks, 5, buf, sizeof(buf)));
    ASSERT_STR_EQ("int\n#endif\nx-", buf);
    /* Tight buffer: fits `int\n#endif` + NUL (11 bytes), skips trailing `\n` */
    ASSERT_EQ(CDD_C_SUCCESS, gnu_tokens_to_str(tks, 2, tight, 11));
    ASSERT_STR_EQ("int\n#endif", tight);
  }

  /* 2. MSVC_MODERN mixed designated init with non-first union member (`pos_el
   * == NULL`) */
  {
    static const char k_kspec[] = "typedef struct {\n"
                                  "  int flags;\n"
                                  "  union {\n"
                                  "    struct { const char *kw; } kw;\n"
                                  "    struct { int pos; } index;\n"
                                  "  } bs;\n"
                                  "} keySpec;\n"
                                  "static keySpec g_specs[] = {\n"
                                  "  { 1, .bs.index = { 2 } },\n"
                                  "  { 0 }\n"
                                  "};\n";
    cdd_transform_config_t cfg;
    cdd_cst_tree_t *tree = NULL;
    char *out = NULL;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_kspec), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, ".bs.index = { 2 }") != NULL);
    free(out);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  }

  /* 3. Constant-zero DCE pruning of unreferenced labels + live/addr-taken
   * preservation + step/OOM fault injection */
  {
    static const char k_dce_a[] =
        "int dce_lbl_fn(int x) {\n"
        "  void *lp = 0;\n"
        "  int missing_lbl = 0;\n"
        "  if (0) { goto d1; goto d2; goto d3; goto d4; goto d5; goto d6; "
        "goto d7; goto d8; goto d9; }\n"
        "  if (0) { goto "
        "llllllllllllllllllllllllllllllllllllllllllllllll"
        "lllllllllllllllllllllllllllllllllllllllllllllll; }\n"
        "  if (0) { goto dead_semi; goto dead_semi; }\n"
        "  if (0) { goto dead_lbr; } else { x++; }\n"
        "  if (1) { x++; } else { goto dead_rbr; }\n"
        "  while (0) { goto live_lbl; }\n"
        "  if (0) { goto addr_lbl; goto missing_lbl; goto ; }\n";
    static const char k_dce_b[] = "  missing_lbl = x ? missing_lbl : 1;\n"
                                  "  if (x > 5) goto live_lbl;\n"
                                  "  lp = &addr_lbl;\n"
                                  "  x += (lp != 0) + missing_lbl;\n"
                                  "  dead_semi: x++;\n"
                                  "  { dead_lbr: x++; }\n"
                                  "  if (x) { x++; } dead_rbr: x++;\n"
                                  "  live_lbl: addr_lbl: return x;\n"
                                  "}\n";
    char dce_src[1024];
    cdd_transform_config_t cfg;
    cdd_cst_tree_t *tree = NULL;
    char *out = NULL;
    CDD_SNPRINTF(dce_src, sizeof(dce_src), "%s%s", k_dce_a, k_dce_b);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(dce_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "dead_semi:") == NULL);
    ASSERT(strstr(out, "dead_lbr:") == NULL);
    ASSERT(strstr(out, "dead_rbr:") == NULL);
    ASSERT(strstr(out, "live_lbl:") != NULL);
    ASSERT(strstr(out, "addr_lbl:") != NULL);
    free(out);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    ASSERT_EQ(CDD_C_SUCCESS, ds_ci_sweep_c_lowering(dce_src, &cfg));
  }
  PASS();
}

/**
 * @brief Covers cross-header anonymous struct/union lowering under
 * `MSVC_MODERN` + `target_c99` (both pristine and pre-lowered `__cdd_anon_N`
 * headers, owner type matching, and OOM/step/IO failures).
 *
 * @return Greatest test result.
 */
TEST test_downstream_ci_cross_header_anon_aggregates(void) {
  static const char k_hdr_pristine[] =
      "typedef struct mcmc_resp_s {\n"
      "  short type;\n"
      "  union {\n"
      "    struct { const char *rline; int rlen; };\n"
      "    struct { const char *stat; int statlen; };\n"
      "  };\n"
      "} mcmc_resp_t;\n"
      "typedef struct other_s { int rline; } other_t;\n";
  static const char k_hdr_prelowered[] =
      "typedef struct pre_resp_s {\n"
      "  struct { int n1; } sn;\n"
      "  struct { int n2; } not_anon_long_fld;\n"
      "  struct { int n3; } __cdd_anon_1234567890123456789012;\n"
      "  union {\n"
      "    struct { int pval; } __cdd_anon_1;\n"
      "  } __cdd_anon_0;\n"
      "} pre_resp_t;\n";
  static const char k_tu_use[] =
      "#include <stddef.h>\n"
      "#include \"\"\n"
      "#include \"unclosed_q\n"
      "#include \"missing_ds_anon.h\"\n"
      "#include \"ds_mcmc.h\"\n"
      "#include \"ds_pre.h\"\n"
      "int parse_mcmc(mcmc_resp_t *r, other_t *o, pre_resp_t *pr) {\n"
      "  r->rline = \"OK\";\n"
      "  r->stat = \"v\";\n"
      "  o->rline = 3;\n"
      "  pr->pval = 9;\n"
      "  return r->rlen + o->rline + pr->pval;\n"
      "}\n";
  static const char k_tu_nochg[] = "#include \"ds_mcmc.h\"\n"
                                   "int untouched_mcmc(other_t *o) {\n"
                                   "  return unk_ext_ptr->rline + o->rline;\n"
                                   "}\n";
  const char *inc_dirs[2];
  cdd_transform_config_t cfg;
  cdd_cst_tree_t *tree = NULL;
  cdd_cst_scope_env_t *null_sem = NULL;
  char *out = NULL;

  ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("ds_mcmc.h", k_hdr_pristine));
  ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("ds_pre.h", k_hdr_prelowered));

  inc_dirs[0] = "";
  inc_dirs[1] = ".";
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.target_c99 = 1;
  cfg.include_dirs = inc_dirs;
  cfg.num_include_dirs = 2;

  /* Standalone entrypoint under MSVC_MODERN + target_c99 + source_dir miss */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_tu_use), &tree));
  tree->source_dir = "no_such_ds_sdir";
  ASSERT_EQ(CDD_C_SUCCESS,
            c_lower_anon_aggregates_standalone(tree, &cfg, &null_sem));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "r->__cdd_anon_0.__cdd_anon_1.rline = \"OK\";") != NULL);
  ASSERT(strstr(out, "r->__cdd_anon_0.__cdd_anon_2.stat = \"v\";") != NULL);
  ASSERT(strstr(out, "o->rline = 3;") != NULL);
  ASSERT(strstr(out, "pr->__cdd_anon_0.__cdd_anon_1.pval = 9;") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Standalone IO failure (`g_fail_io_after = 99`), empty source_dir, and
   * non-NULL include_dirs with num_include_dirs == 0 */
#ifdef CDD_BUILD_TESTS
  {
    int fi;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_tu_nochg), &tree));
    g_fail_io_after = 99;
    ASSERT_EQ(CDD_C_ERROR_IO,
              c_lower_anon_aggregates_standalone(tree, &cfg, &null_sem));
    g_fail_io_after = -1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    for (fi = 1; fi <= 30; fi++) {
      int rem;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_tu_use), &tree));
      g_cdd_alloc_fail = fi;
      g_cdd_last_alloc_err =
          c_lower_anon_aggregates_standalone(tree, &cfg, &null_sem);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (g_cdd_last_alloc_err == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
#endif
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_tu_nochg), &tree));
  tree->source_dir = "";
  cfg.include_dirs = NULL;
  cfg.num_include_dirs = 0;
  ASSERT_EQ(CDD_C_SUCCESS,
            c_lower_anon_aggregates_standalone(tree, &cfg, &null_sem));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_tu_nochg), &tree));
  cfg.include_dirs = inc_dirs;
  cfg.num_include_dirs = 0;
  ASSERT_EQ(CDD_C_SUCCESS,
            c_lower_anon_aggregates_standalone(tree, &cfg, &null_sem));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_tu_nochg), &tree));
  cfg.include_dirs = NULL;
  cfg.num_include_dirs = 0;
  ASSERT_EQ(CDD_C_SUCCESS,
            c_lower_anon_aggregates_standalone(tree, &cfg, &null_sem));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Full cdd_transform_c_lowering with source_dir + unchanged header TU */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_tu_nochg), &tree));
  tree->source_dir = ".";
  cfg.include_dirs = NULL;
  cfg.num_include_dirs = 0;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "unk_ext_ptr->rline + o->rline;") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  cfg.include_dirs = inc_dirs;
  cfg.num_include_dirs = 2;
  ASSERT_EQ(CDD_C_SUCCESS, ds_ci_sweep_c_lowering(k_tu_use, &cfg));

  /* Also test target_c89 = 1 on MSVC_MODERN standalone + unnamed outer struct
   */
  cfg.target_c99 = 0;
  cfg.target_c89 = 1;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_tu_nochg), &tree));
  ASSERT_EQ(CDD_C_SUCCESS,
            c_lower_anon_aggregates_standalone(tree, &cfg, &null_sem));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_cst_parse(az_span_create_from_str(
                        "struct { union { int u_un; }; } g_un_outer;\n"
                        "int use_un_outer(void) { return g_un_outer.u_un; }\n"),
                    &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "g_un_outer.__cdd_anon_0.u_un") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  remove("ds_mcmc.h");
  remove("ds_pre.h");
  PASS();
}

/**
 * @brief Covers `msvc_port` POSIX `stat` function-pointer disambiguation,
 * `#define` shadow renaming, header-imported vs prototype-param global shadow
 * checks, `#undef ALIGN1`/`fork`, and `vfork_lowering_analyze` `#ifdef
 * __GLIBC__` + `const` pointee preservation.
 *
 * @return Greatest test result.
 */
TEST test_downstream_ci_msvc_port_and_vfork_coverage(void) {
  /* 1. POSIX stat function-pointer disambiguation + ALIGN1/fork #undef */
  {
    static const char k_st_a[] = "stat;\n"
                                 "#define ALIGN1 1\n"
                                 "#define fork() (-1)\n"
                                 "typedef int (*stat_cb_t)(void);\n"
                                 "typedef int fstat;\n"
                                 "enum { lstat = 7 };\n"
                                 "struct mcmc_s { const char *stat; };\n";
    static const char k_st_b[] =
        "stat_cb_t g_nested_cb[1][1] = { { stat } };\n"
        "int take_cb(stat_cb_t cb);\n"
        "int test_stat_disambig(struct mcmc_s *r) {\n"
        "  int a = 0, stat_v = lstat;\n"
        "  fstat td_v = 1;\n"
        "  stat_cb_t arr[2] = { stat, stat };\n"
        "  { r->stat = \"ok\"; }\n"
        "  return take_cb(stat) + take_cb((stat)) + a + stat_v + td_v + "
        "(arr[0] != 0) + (g_nested_cb[0][0] != 0);\n"
        "}\n";
    char st_src[1024];
    cdd_transform_config_t cfg;
    cdd_cst_tree_t *tree = NULL;
    char *out = NULL;
    CDD_SNPRINTF(st_src, sizeof(st_src), "%s%s", k_st_a, k_st_b);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(st_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#undef ALIGN1\n#define ALIGN1") != NULL);
    ASSERT(strstr(out, "#undef fork\n#define fork()") != NULL);
    ASSERT(strstr(out, "const char *stat;") != NULL);
    ASSERT(strstr(out, "posix_stat_func") != NULL);
    free(out);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  }

  /* 2. Header-imported global shadow rename inside `#define`, un-semicoloned
   * X-macro statement disambiguation, and prototype parameter non-shadowing */
  {
    static const char k_sh_hdr[] = "extern struct g_st_s { int g; } stats;\n";
    static const char k_sh_a[] =
        "(int); int pre_inc_fn(int stats, int g_fp_sym) {\n"
        "  return stats + g_fp_sym;\n"
        "}\n"
        "int (*g_fp_sym)(int);\n"
        "#include \"ds_sh_glob.h\"\n"
        "struct stats { int slab_stats[2]; int proxy_req; };\n"
        "void proto_only(int p_arg, int (*fp)(int fp_arg));\n"
        "int fn_self_name(int x);\n"
        "int check_proto(int p_arg, int fn_self_name, int g_fp_sym) {\n"
        "  return p_arg + fn_self_name + g_fp_sym;\n"
        "}\n";
    static const char k_sh_b[] =
        "#define PROXY_FIELDS\n"
        "int agg_stats(struct stats *stats, struct stats *out) {\n"
        "  struct InAggD { int v;\n"
        "#define IN_AGG_M 1\n"
        "  } ia;\n"
        "  PROXY_FIELDS\n"
        "  stats->proxy_req += (ia.v = 0);\n"
        "#define\n"
        "#define stats 0\n"
        "#define BAD5S 0\n"
        "#define UNCL_P(a\n"
        "#define SAME_P(statx, stats, z) (stats + z)\n"
        "#define IMM_S(x)stats\n"
        "#define M_GT(x)>stats\n"
        "#define M_MP(x)a-+stats\n"
        "#define M_ST(x)struct stats\n"
        "#define RET_S() return stats\n"
        "#define HASH1_S(a) stats #a\n"
        "#define EOF_S stats\n";
    static const char k_sh_c[] =
        "#define NO_R(a) (out->stats + (*out).stats + #a + a #\t stats + "
        "a ## stats + stats\t## a + sizeof(struct stats) + "
        "sizeof(union stats) + sizeof(enum stats) + keep_id)\n"
        "#define NO_G(a) do { goto stats; } while (0)\n"
        "#define DO_R(n) \\\r\n\t"
        "(stats->slab_stats[n] + (int)\"stats\"[0] + 's')\n"
        "  return DO_R(0);\n"
        "}\n"
        "int p_arg = 1;\n"
        "int fn_self_name = 2;\n";
    char sh_src[1792];
    const char *inc_dirs[1];
    cdd_transform_config_t cfg;
    cdd_cst_tree_t *tree = NULL;
    char *out = NULL;

    ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("ds_sh_glob.h", k_sh_hdr));
    CDD_SNPRINTF(sh_src, sizeof(sh_src), "%s%s%s", k_sh_a, k_sh_b, k_sh_c);
    inc_dirs[0] = ".";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    cfg.include_dirs = inc_dirs;
    cfg.num_include_dirs = 1;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(sh_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    /* Before `#include`: `pre_inc_fn(int stats, ...)` is NOT renamed */
    ASSERT(strstr(out, "int pre_inc_fn(int stats, int g_fp_sym)") != NULL);
    /* Prototype parameter `p_arg` and function `fn_self_name` NOT shadowed,
     * while function-pointer variable `g_fp_sym` IS shadowed */
    ASSERT(strstr(out, "int check_proto(int p_arg, int fn_self_name, "
                       "int g_fp_sym__cdd_shadow_1)") != NULL);
    /* After `#include`: `agg_stats` parameter `stats` and `DO_R` ARE renamed */
    ASSERT(strstr(out, "int agg_stats(struct stats *stats__cdd_shadow_2,") !=
           NULL);
    ASSERT(strstr(out, "stats__cdd_shadow_2->proxy_req += (ia.v = 0);") !=
           NULL);
    ASSERT(strstr(out, "(stats__cdd_shadow_2->slab_stats[n]") != NULL);
    /* `NO_R`, `SAME_P`, and `#define stats 0` untouched */
    ASSERT(strstr(out, "#define SAME_P(statx, stats, z) (stats + z)") != NULL);
    ASSERT(strstr(out, "out->stats + (*out).stats") != NULL);
    free(out);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    ASSERT_EQ(CDD_C_SUCCESS, ds_ci_sweep_msvc_port(sh_src, &cfg));
    remove("ds_sh_glob.h");
  }

  /* 3. vfork_lowering_analyze `#ifdef __GLIBC__` / `__CYGWIN__` / `__linux__`
   * filtering, `const` pointee preservation, and OOM sweep */
  {
    static const char k_vf_a[] = "#endif\n"
                                 "#else\n"
                                 "#elif UNMATCHED_EL\n"
                                 "#ifdef __GLIBC__\n"
                                 "#ifdef NESTED_G\n"
                                 "extern int *glibc_nested;\n"
                                 "#elif NESTED_EL\n"
                                 "extern int *glibc_elif;\n"
                                 "#else\n"
                                 "extern int *glibc_else;\n"
                                 "#endif\n"
                                 "extern int *dash_errno;\n"
                                 "#elif defined(__CYGWIN__)\n"
                                 "extern int *cyg_errno;\n"
                                 "#elif defined(WIN_ALT)\n"
                                 "extern int *win_alt;\n"
                                 "#else\n"
                                 "extern const char *pathopt;\n"
                                 "#endif\n"
                                 "int vf_helper_fn(void) { return 0; }\n";
    static const char k_vf_b[] =
        "#ifdef __linux__ /* padding comment exceeding 64 bytes for truncation "
        "branch check in vf_pp_is_non_win_only_ifdef */\n"
        "extern int *lin_only;\n"
        "#endif\n"
        "#ifndef SOME_GUARD\n"
        "#if !defined(__GLIBC__)\n"
        "extern int *not_glibc;\n"
        "#endif\n"
        "#if defined(__GLIBC__) || defined(_WIN32)\n"
        "extern int *or_win;\n"
        "#endif\n"
        "extern int\n"
        "#ifdef MID_DECL\n"
        "*mid_var\n"
        "#else\n"
        "*mid_var\n"
        "#endif\n"
        ";\n"
        "#endif\n";
    char vf_src[1024];
    cdd_cst_tree_t *tree = NULL;
    struct vf_state_var_t *vars = NULL;
    size_t count = 0;
    size_t vi;
    int saw_pathopt = 0;
    int saw_dash_errno = 0;
    CDD_SNPRINTF(vf_src, sizeof(vf_src), "%s%s", k_vf_a, k_vf_b);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(vf_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS,
              vf_collect_vars_from_tokens(tree->base_tokens->tokens,
                                          tree->base_tokens->size, 1, &vars,
                                          &count, NULL, NULL, NULL));
    for (vi = 0; vi < count; vi++) {
      if (strcmp(vars[vi].name, "pathopt") == 0) {
        saw_pathopt = 1;
        ASSERT_STR_EQ("const char *", vars[vi].decl_type);
      }
      if (strcmp(vars[vi].name, "dash_errno") == 0 ||
          strcmp(vars[vi].name, "glibc_nested") == 0 ||
          strcmp(vars[vi].name, "glibc_else") == 0 ||
          strcmp(vars[vi].name, "lin_only") == 0) {
        saw_dash_errno = 1;
      }
      C_CDD_FREE(vars[vi].decl_type);
      C_CDD_FREE(vars[vi].name);
      C_CDD_FREE(vars[vi].arr_suffix);
    }
    C_CDD_FREE(vars);
    ASSERT_EQ(1, saw_pathopt);
    ASSERT_EQ(0, saw_dash_errno);
#ifdef CDD_BUILD_TESTS
    {
      int fi;
      for (fi = 1; fi <= 25; fi++) {
        int rem;
        struct vf_state_var_t *ov = NULL;
        size_t oc = 0;
        size_t ovi;
        g_cdd_alloc_fail = fi;
        g_cdd_last_alloc_err = vf_collect_vars_from_tokens(
            tree->base_tokens->tokens, tree->base_tokens->size, 1, &ov, &oc,
            NULL, NULL, NULL);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        for (ovi = 0; ovi < oc; ovi++) {
          C_CDD_FREE(ov[ovi].decl_type);
          C_CDD_FREE(ov[ovi].name);
          C_CDD_FREE(ov[ovi].arr_suffix);
        }
        C_CDD_FREE(ov);
        if (g_cdd_last_alloc_err == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fi = 1; fi <= 250; fi++) {
        int rem;
        struct vf_state_var_t *ov = NULL;
        size_t oc = 0;
        size_t ovi;
        CDD_STEP_FAIL_BEGIN(fi);
        g_cdd_last_alloc_err = vf_collect_vars_from_tokens(
            tree->base_tokens->tokens, tree->base_tokens->size, 1, &ov, &oc,
            NULL, NULL, NULL);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        for (ovi = 0; ovi < oc; ovi++) {
          C_CDD_FREE(ov[ovi].decl_type);
          C_CDD_FREE(ov[ovi].name);
          C_CDD_FREE(ov[ovi].arr_suffix);
        }
        C_CDD_FREE(ov);
        if (g_cdd_last_alloc_err == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
#endif
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  }
  PASS();
}

/**
 * @brief Covers Redis 8.12 MSVC lowering regressions: `int stat` formal
 * parameter shadowing and binary `&` vs unary `&` in
 * `msvc_rewrite_posix_stat_fn_ptrs`, compound-operator token slicing (`<<`,
 * `>>`, `<=`) in `msvc_slice_tokens`, `__stored_key` trailing parameter
 * markers and multi-star cv-qualified function-pointer parameters in
 * `msvc_extract_fn_param_decls`, and `C4319` 64-bit mask / array-index LHS
 * disambiguation (`~(UINT64_C(1) << bit)`, `~((1ULL << 63) >> bit)`,
 * `~(size_t)1`, `bm[idx] &= ~(1 << bit)`).
 *
 * @return Greatest test result.
 */
TEST test_downstream_ci_redis_windows_msvc_fixes(void) {
  static const char k_rw_a[] = "#define __stored_key\n"
                               "#define M_TRAILING_AMP ((long)&)\n"
                               "typedef char *sds;\n"
                               "typedef int (*stat_cb_t)(void);\n"
                               "struct stat { int st_f; };\n"
                               "enum { fstat = 2 };\n"
                               "int g_nested[1][1] = {{1}};\n"
                               "stat_cb_t g_cbs[2] = {0, stat};\n"
                               "int take_cb2(int tag, stat_cb_t cb);\n"
                               "int ext_untyped_mask(int b);\n";
  static const char k_rw_b[] =
      "static __inline int slot_stats(int longer_nm, int peer, int stat) {\n"
      "  int d_a = 0, lstat = 1;\n"
      "  if (peer & stat) return stat;\n"
      "  return longer_nm + d_a + lstat;\n"
      "}\n"
      "static int unshadowed_bitand(int mask) {\n"
      "  stat_cb_t fp = &lstat;\n"
      "  if (!mask) return fstat + take_cb2(1, stat);\n"
      "  return (mask & stat) + (fp != 0);\n"
      "}\n";
  static const char k_rw_c[] =
      "static sds stored_key_fn(void (**const fp)(int), sds key __stored_key,\n"
      "                         const void *raw __stored_key) {\n"
      "  if (fp && raw) {}\n"
      "  return key;\n"
      "}\n"
      "static size_t bitmask_ops(unsigned char *bm, size_t idx, int bit) {\n"
      "  uint64_t word = 7;\n"
      "  size_t bytes = 16;\n"
      "  int arr[4] = {0, 0, 0, 0};\n"
      "  int a = 0;\n"
      "  unsigned int u_tf = true ? 1U : 0U;\n";
  static const char k_rw_d[] =
      "  union { long u_fld; int v; } u_agg;\n"
      "  u_agg.v = (1, a * bit) + ({ int t = 1; t * 2; }) + (u_tf < false);\n"
      "  bm[idx] &= ~(1 << bit);\n"
      "  word &= ~(UINT64_C(1) << bit);\n"
      "  word &= ~((1ULL << 63) >> bit);\n"
      "  word &= ~(ext_untyped_mask(bit) + 1);\n"
      "  bytes = (bytes + 9) & ~(size_t)1;\n"
      "  bytes &= ~(1 << bit);\n"
      "  bytes &= ~((((a=12)) <= bit ? 3 : 5));\n"
      "  arr[bytes & ~3] = u_agg.v;\n"
      "  return bytes + (size_t)word + (size_t)arr[0];\n"
      "}\n";
  static const char k_rw_e[] =
      "static void zzl_next(unsigned char **eptr, unsigned char **sptr) {\n"
      "  unsigned char *_eptr, *_sptr;\n"
      "  _eptr = *sptr;\n"
      "  if (_eptr) { _sptr = _eptr; } else { _sptr = 0; }\n"
      "  *eptr = _eptr;\n"
      "  *sptr = _sptr;\n"
      "}\n";
  static const char k_rw_f[] = "void assert(int c);\n"
                               "static void shadow_assert_fn(int x) {\n"
                               "  int *link = 0;\n"
                               "  if (x) {\n"
                               "    int *link = &x;\n"
                               "    assert(ext_untyped_mask(*link) != 0);\n"
                               "  } else { (void)link; }\n"
                               "}\n";
  static const char k_rw_g[] =
      "static int lua_hdr_num0(void) { return 1; }\n"
      "static int lua_hdr_num1(int v) { return v; }\n"
      "static void lua_header_like(char *h) {\n"
      "  int x = 1;\n"
      "  char c = 0;\n"
      "  *h++=(char)*(char*)&x;\n"
      "  *h--=(char)x;\n"
      "  (*h)=(char)(lua_hdr_num0() + lua_hdr_num1(x) + ((x + 1) - x) + "
      "((x + 1) / 2));\n"
      "  c = (*h++=(char)x) + (*h--=(char)x) + (*h|=(char)x);\n"
      "  (void)c;\n"
      "}\n";
  char src[3584];
  cdd_transform_config_t cfg;
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;

  CDD_SNPRINTF(src, sizeof(src), "%s%s%s%s%s%s%s", k_rw_a, k_rw_b, k_rw_c,
               k_rw_d, k_rw_e, k_rw_f, k_rw_g);
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE;

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "*__awm_sptr = 0;") != NULL);
  ASSERT(strstr(out, "(peer & stat)") != NULL);
  ASSERT(strstr(out, "(mask & stat)") != NULL);
  ASSERT(strstr(out, "&posix_lstat") != NULL);
  ASSERT(strstr(out, "{0, posix_stat_func}") != NULL);
  ASSERT(strstr(out, "__cdd_unused_param(&__stored_key)") == NULL);
  ASSERT(strstr(out, "word &= ~(UINT64_C(1) << bit);") != NULL);
  ASSERT(strstr(out, "word &= ~((1ULL << 63) >> bit);") != NULL);
  ASSERT(strstr(out, "& ~(size_t)1;") != NULL);
  ASSERT(strstr(out, "~((uintptr_t)(1 << bit))") != NULL);
  ASSERT(strstr(out, "< <") == NULL);
  ASSERT(strstr(out, "> >") == NULL);
  ASSERT(strstr(out, "< =") == NULL);
  ASSERT(strstr(out, "*h++=(char)*(char*)&x;") != NULL);
  ASSERT(strstr(out, "*h+=") == NULL);
  ASSERT(
      strstr(out, "__awm_assert_ok = (ext_untyped_mask(*link__cdd_shadow_") !=
      NULL);
  ASSERT(strstr(out, "ext_untyped_mask(*link)") == NULL);

  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Spaced `+ +=`, `#define` edge cases, and >64-tok ptr-add branch coverage */
  {
    static const char k_sp_pl[] =
        "#include \"no_such_local_hdr.h\"\n"
        "#define BAD_LP_MAC(a(b))\n"
        "#define BAD_NL_MAC(a\n"
        "#define BAD_EQ_START(a, b) =a b\n"
        "#define BAD_EQ_END(a, b) a b=\n"
        "void f_sp_pl(char *p, char a) {\n"
        "  int y = (a + += 1);\n"
        "  char z1 = (p + (0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+"
        "0+0+0+0+0+0+0+1)) - ((0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+0+"
        "0+0+0+0+0+0+0+0+0+1) + p);\n"
        "  a + += 1;\n"
        "  (void)y; (void)z1;\n"
        "}\n"
        "#define BAD_EOF_MAC(a";
    const char *empty_inc[1] = {""};
    cdd_transform_config_t sp_cfg = cfg;
    sp_cfg.include_dirs = empty_inc;
    sp_cfg.num_include_dirs = 1u;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_sp_pl), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &sp_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

#ifdef CDD_BUILD_TESTS
  {
    static const char k_mini[] =
        "static __inline int mf(void (**const fp)(int), int stat) {\n"
        "  { typedef int fstat; int td = stat ? fstat : 0; (void)td; }\n"
        "  if ((1 & stat) || &lstat) return stat;\n"
        "  return fp != 0;\n"
        "}\n";
    static const char k_param_fb[] =
        "static int slot_fb(int longer_nm, int peer, int stat,\n"
        "                   unsigned int uw2) {\n"
        "  return stat + longer_nm + peer + (int)uw2;\n"
        "}\n";
    static const char k_cov4[] =
        "#define M_AMP_AMP ((long)&&lbl)\n"
        "struct ExtOpq;\n"
        "static int min(int a, int b) { return a < b ? a : b; }\n"
        "static long cov4(struct ExtOpq *xp, int si, int max) {\n"
        "  struct { int af; } av = {0};\n"
        "#ifdef COV_RB\n"
        "  {\n"
        "#endif\n"
        "  si = 1\n"
        "#ifdef COV_RB\n"
        "  }\n"
        "#endif\n"
        "      + (si < 1U);\n"
        "  if ((si = ({ int q = 0; q; })) < 1U) si = max(si, av.af);\n"
        "  return (xp ? (long)xp->ptr : 0L) + min(si, 1);\n"
        "}\n";
    static const char k_hdr_mm[] =
        "#ifndef TEST_HDR_MM_H\n"
        "#define TEST_HDR_MM_H\n"
        "#ifdef __cplusplus\n"
        "extern \"C\" {\n"
        "#endif\n"
        "inline int roaring_tz_like(unsigned long long v) { return (int)v; }\n"
        "int zbt_range_like(double min, double max);\n"
        "#ifdef __cplusplus\n"
        "}\n"
        "#endif\n"
        "#endif\n";
    static const char k_pragma_mm[] =
        "#pragma once\n"
        "_Noreturn __declspec(noinline) void nr_ds_fn(void);\n"
        "int ext_p_c99(int x);\n"
        "int other_9ch(int x);\n"
        "inline int ext_p_c99(int x) { return x; }\n"
        "int pragma_range_like(double min, double max);\n";
    cdd_cst_scope_env_t empty_sem;
    cdd_cst_scope_t empty_sc;
    int fk;
    memset(&empty_sem, 0, sizeof(empty_sem));
    memset(&empty_sc, 0, sizeof(empty_sc));
    empty_sem.global_scope = &empty_sc;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_param_fb), &tree));
    {
      struct msvc_fn_range_t fn_r;
      struct msvc_scalar_type_t sc_ty;
      int cnn = 0;
      int neg = 0;
      size_t ti;
      size_t uw_tok = 0;
      memset(&fn_r, 0, sizeof(fn_r));
      fn_r.end_tok = tree->base_tokens->size - 1;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_LBRACE &&
            fn_r.body_lb_tok == 0)
          fn_r.body_lb_tok = ti;
        if (tree->base_tokens->tokens[ti].length == 3 &&
            memcmp(tree->base_tokens->tokens[ti].start, "uw2", 3) == 0)
          uw_tok = ti;
      }
      ASSERT(uw_tok > 0);
      ASSERT_EQ(CDD_C_SUCCESS,
                msvc_eval_span_scalar_type(tree->base_tokens->tokens, &fn_r, 1,
                                           &empty_sem, uw_tok, uw_tok + 1,
                                           &sc_ty, &cnn, &neg));
      ASSERT_STR_EQ("unsigned int", sc_ty.surface);
      {
        cdd_cst_tree_t *ptree = NULL;
        static const char k_ptr_bin[] = "static void pbin(void) { (char *)0 + "
                                        "(char *)0; ((char *)0) * 1; }\n";
        struct msvc_fn_range_t pfn;
        size_t pti;
        size_t semi1 = 0;
        size_t semi2 = 0;
        size_t lb = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_ptr_bin), &ptree));
        memset(&pfn, 0, sizeof(pfn));
        pfn.end_tok = ptree->base_tokens->size - 1;
        for (pti = 0; pti < ptree->base_tokens->size; pti++) {
          if (ptree->base_tokens->tokens[pti].kind == CDD_TOKEN_LBRACE &&
              lb == 0) {
            lb = pti;
            pfn.body_lb_tok = pti;
          } else if (lb > 0 && ptree->base_tokens->tokens[pti].kind ==
                                   CDD_TOKEN_SEMICOLON) {
            if (semi1 == 0)
              semi1 = pti;
            else if (semi2 == 0)
              semi2 = pti;
          }
        }
        ASSERT_EQ(CDD_C_SUCCESS,
                  msvc_eval_span_scalar_type(ptree->base_tokens->tokens, &pfn,
                                             1, &empty_sem, lb + 1, semi1,
                                             &sc_ty, &cnn, &neg));
        ASSERT_EQ(CDD_C_SUCCESS,
                  msvc_eval_span_scalar_type(ptree->base_tokens->tokens, &pfn,
                                             1, &empty_sem, semi1 + 1, semi2,
                                             &sc_ty, &cnn, &neg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ptree));
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, msvc_rewrite_posix_stat_fn_ptrs(tree, &empty_sem));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "return stat +") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_cov4), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#undef min\n") != NULL);
    ASSERT(strstr(out, "#undef max\n") == NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_hdr_mm), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "static __inline int roaring_tz_like") != NULL);
    ASSERT(strstr(out, "#undef min") == NULL);
    ASSERT(strstr(out, "#undef max") == NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_pragma_mm), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#undef min") == NULL);
    ASSERT(strstr(out, "#undef max") == NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    for (fk = 1; fk <= 500; fk++) {
      int rem = 0;
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_mini), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      mrc = cdd_transform_msvc(tree, &cfg);
      rem = g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 1500; fk++) {
      int rem = 0;
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      mrc = cdd_transform_msvc(tree, &cfg);
      rem = g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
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
 * @brief Verifies FreeBSD `usr.bin` Unix/DOS/MSVC portability fixes:
 * ISO C89/C99/C11 `stat`/`lstat` function-pointer preservation (`bmake`),
 * pure uppercase inspector macros inside `assert(...)` (`nvi` `engine.c`),
 * and lvalue/unexpanded function-like macro C4244 protection (`nvi`
 * `vs_split.c`).
 * @return greatest_test_res
 */
TEST test_downstream_ci_freebsd_usr_bin_portability(void) {
  static const cdd_target_msvc_profile_t k_profs[4] = {
      CDD_TARGET_PROFILE_ISO_C89, CDD_TARGET_PROFILE_ISO_C99,
      CDD_TARGET_PROFILE_ISO_C11, CDD_TARGET_PROFILE_MSVC_MODERN};
  static const char k_src_a[] =
      "typedef unsigned long size_t;\n"
      "struct stat { int st_mode; };\n"
      "int stat(const char *p, struct stat *sb);\n"
      "int lstat(const char *p, struct stat *sb);\n"
      "int known_int_fn(size_t n) { return (int)n; }\n"
      "struct Scr { size_t t_rows; };\n"
      "int test_fbsd_cases(struct Scr *sp, const char *path, int use_l) {\n"
      "  struct stat st;\n"
      "  int (*fp_var)(size_t) = known_int_fn;\n"
      "  int ab = 1, b = 2, x = 0;\n";
  static const char k_src_b[] =
      "  int rc = (use_l ? lstat : stat)(path, &st);\n"
      "  _TMAP(sp) = use_l ? _HMAP(sp) : _HMAP(sp) + (sp->t_rows - 1);\n"
      "  x = known_int_fn(sp->t_rows) + fp_var(sp->t_rows);\n"
      "  x = "
      "very_long_macro_or_func_identifier_exceeding_ninety_six_bytes_"
      "01234567890123456789012345678901234567(sp->t_rows);\n"
      "  assert(sizeof(int) > 0 && OP_1((ab + b)) == 3);\n"
      "  assert(OUT_MAC(&x) == 0);\n"
      "  assert(ZERO_ARG() == 0);\n"
      "  assert(_123(ab) == 0);\n"
      "  assert(MixFn(ab) == 0);\n"
      "  return rc + x;\n"
      "}\n";
  char src_buf[1024];
  size_t pi;
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  CDD_SNPRINTF(src_buf, sizeof(src_buf), "%s%s", k_src_a, k_src_b);
  for (pi = 0; pi < 4; pi++) {
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = k_profs[pi];
    cfg.with_auto_win_msvc =
        CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE | CDD_AWM_FLAG_BSD_COMPAT;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    if (k_profs[pi] == CDD_TARGET_PROFILE_MSVC_MODERN) {
      ASSERT(strstr(out, "posix_lstat") != NULL);
      ASSERT(strstr(out, "posix_stat_func") != NULL);
    } else {
      ASSERT(strstr(out, "posix_lstat") == NULL);
      ASSERT(strstr(out, "posix_stat_func") == NULL);
    }
    ASSERT(strstr(out, "_TMAP(sp) = (int)") == NULL);
    ASSERT(strstr(out, "assert(sizeof(int) > 0 && OP_1((ab + b)) == 3);") !=
           NULL);
    ASSERT(strstr(out, "__awm_assert_ok = (OUT_MAC(&x) == 0)") != NULL);
    ASSERT(strstr(out, "__awm_assert_ok = (ZERO_ARG() == 0)") != NULL);
    ASSERT(strstr(out, "__awm_assert_ok = (_123(ab) == 0)") != NULL);
    ASSERT(strstr(out, "__awm_assert_ok = (MixFn(ab) == 0)") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE;
    for (fk = 1; fk <= 600; fk++) {
      int rem = 0;
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      mrc = cdd_transform_msvc(tree, &cfg);
      rem = g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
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
 * @brief Verifies additional C89/GNU/MSVC branch edges: multiple global
 * prototypes before `inline`, block-scope `extern fn()`, file-scope vs
 * comma-expression `x = x` self-initialization, `aligned( N )` spacing,
 * non-terminal 4-char `goto` after `noreturn`, weak-symbol pointer inequality,
 * byte-0 Windows SDK typedef collisions, `!stat` / `+stat` / file-scope
 * `(stat)`, `assert(x++ > 0)`, `struct S *p = p`, `IF_*` parameter macros, and
 * CRLF/tab/comment `__attribute__` statement-prefix macros.
 * @return greatest_test_res
 */
TEST test_downstream_ci_branch_edges_and_self_init(void) {
  static const char k_inl_hdr[] = "int target_f(void);\n"
                                  "int same_len(void);\n"
                                  "int other_proto(void);\n";
  static const char k_clow_src[] = "#include \"ds_inl_proto.h\"\n"
                                   "inline int target_f(void) { return 1; }\n"
                                   "int ext_zero(void) { return 7; }\n"
                                   "int call_ext_blk(void) {\n"
                                   "  extern int ext_zero();\n"
                                   "  return ext_zero() + target_f();\n"
                                   "}\n";
  static const char k_gnu_src[] =
      "#define EMPTY_WS   \n"
      "#define MY_SP_ALIGN __attribute__((aligned( 16 )))\n"
      "__attribute__((noreturn)) void die_nr(void);\n"
      "extern void weak_hk(void) __attribute__((weak));\n"
      "MY_SP_ALIGN int g_aligned_v;\n"
      "int f_self(int a, int b, int x) {\n"
      "  int l_self = l_self;\n"
      "  if (!b) return l_self;\n"
      "  return a * b, x = x;\n"
      "}\n"
      "int nr_goto(int c, void (*p)(void)) {\n"
      "  if (c) { die_nr(); goto done; }\n"
      "done:\n"
      "  return (weak_hk != p) + (weak_hk != 0);\n"
      "}\n";
  static const char k_win0_src[] =
      "g_imp = 1;\n"
      "int shadow_imp(void) { int g_imp = 2; return g_imp; }\n"
      "int g_imp = 1;\n";
  static const char k_msvc_a[] =
      "#define PFX_CRLF \\\r\n  __attribute__((unused))\r\n"
      "#define\tPFX_TAB __attribute__((unused))\n"
      "#define PFX_RAW placeholder\n"
      "#define NOP(z)\n"
      "struct stat { int st_mode; };\n"
      "int stat(const char *p, struct stat *sb);\n"
      "typedef int (*stat_bad_t)(stat);\n"
      "struct SelfAgg { int v; };\n"
      "int chk_stat_ops(void) {\n"
      "  int (*fp)(const char *, struct stat *) = +stat;\n"
      "  return (!stat) ? 1 : (fp != 0);\n"
      "}\n";
  static const char k_msvc_b[] =
      "int self_and_assert(int n) {\n"
      "  int i = 0, x = 1;\n"
      "  struct SelfAgg *sp = sp;\n"
      "  PFX_CRLF int y = 2;\n"
      "  PFX_TAB int z = 3;\n"
      "  PFX_RAW int w = 4;\n"
      "  NOP(1) int q_self = q_self;\n"
      "  for (i = 0; i < 1; i++) x = x;\n"
      "  assert(x++ > 0);\n"
      "  return (sp != 0) + x + y + z + w + q_self + n;\n"
      "}\n"
      "int param_edge_fn(int IF_FEATURE(const) a, int MY_ATTR p1,\n"
      "                  int p2 __unused_tag, int p3 UPPER_TAG) {\n"
      "  return a + p1 + p2 + p3;\n"
      "}\n";
  char msvc_buf[1280];
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
  size_t ti;

  /* 1. C89 lowering: header prototype scan & block-scope extern () -> (void) */
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("ds_inl_proto.h", k_inl_hdr));
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_c89 = 1;
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_clow_src), &tree));
  tree->source_dir = ".";
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  remove("ds_inl_proto.h");
  ASSERT(strstr(out, "extern int ext_zero(void);") != NULL);
  ASSERT(strstr(out, "static __inline int target_f") == NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 2. GNU standardizer: file-scope self-init, aligned( 16 ), noreturn goto,
   * weak != p */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_c89 = 1;
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_gnu_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "int l_self = 0;") != NULL);
  ASSERT(strstr(out, "return a * b, x = x;") != NULL);
  ASSERT(strstr(out, "__declspec(align( 16 ))") != NULL);
  ASSERT(strstr(out, "die_nr(); goto done;") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 3. MSVC port: byte-0 Windows SDK collision identifier (`pk == 0`) */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_win0_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 4. MSVC port: `!stat`, `assert(x++ > 0)`, `struct SelfAgg *sp = sp`,
   * `IF_FEATURE`, parameter declarator edges, and multi-line `#define` */
  CDD_SNPRINTF(msvc_buf, sizeof(msvc_buf), "%s%s", k_msvc_a, k_msvc_b);
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc =
      CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE | CDD_AWM_FLAG_BSD_COMPAT;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(msvc_buf), &tree));
  for (ti = 0; ti < tree->base_tokens->size; ti++) {
    if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_PREPROC_DEFINE &&
        strstr((const char *)tree->base_tokens->tokens[ti].start, "PFX_RAW") !=
            NULL) {
      static const char k_coalesced_def[] =
          "#define PFX_RAW __attribute__((unused))\n\n/* non-hash line */\n"
          "#x\n#undefx\n#define_bad\n#define PFX_NOT_CALL(x) x";
      ASSERT_EQ(CDD_C_SUCCESS, replace_token_with_text(
                                   tree, &tree->base_tokens->tokens[ti],
                                   CDD_TOKEN_PREPROC_DEFINE, k_coalesced_def,
                                   strlen(k_coalesced_def)));
      break;
    }
  }
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "!posix_stat_func") != NULL);
  ASSERT(strstr(out, "struct SelfAgg *sp = 0;") != NULL);
  ASSERT(strstr(out, "__awm_assert_ok = (x++ > 0)") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 5. MSVC port: local `unsigned long *p` aliased with unwidened
   * `unsigned long *l` parameter (`memtest_addressing` C4133 guard) */
  {
    static const char k_memtest_ptr_alias[] =
        "struct PtrHolder { unsigned long *p; };\n"
        "int memtest_addr_alias(unsigned long *l, void *vp, unsigned long "
        "words) {\n"
        "  struct PtrHolder sh, *shp = &sh;\n"
        "  unsigned long *arr[2];\n"
        "  unsigned long j, *p, *q;\n"
        "  unsigned long *w;\n"
        "  arr[0] = l;\n"
        "  j = 0;\n"
        "  words = j;\n"
        "  sh.p = l;\n"
        "  shp->p = l;\n"
        "  *p = words;\n"
        "  p = (unsigned long *)vp;\n"
        "  p = l;\n"
        "  *p = (unsigned long)p;\n"
        "  arr[1] = q;\n"
        "  l = q;\n"
        "  *q = (unsigned long)q;\n"
        "  w = NULL;\n"
        "  *w = (unsigned long)vp;\n"
        "  return (int)(*p + *q + *w + j);\n"
        "}\n";
#ifdef CDD_BUILD_TESTS
    int fk;
#endif
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(k_memtest_ptr_alias), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "uintptr_t *w") != NULL);
    ASSERT(strstr(out, "uintptr_t *p") == NULL);
    ASSERT(strstr(out, "uintptr_t *q") == NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("void f_nested_paren_self(int c) {\n"
                                          "  int x = 0;\n"
                                          "  if ((c)) x = x;\n"
                                          "}\n"),
                  &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
#ifdef CDD_BUILD_TESTS
    for (fk = 1; fk <= 600; fk++) {
      int rem = 0;
      cdd_c_error_t mrc;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_memtest_ptr_alias), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      mrc = cdd_transform_msvc(tree, &cfg);
      rem = g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS && rem > 0)
        break;
    }
#endif
  }
  PASS();
}

/**
 * @brief Verifies FreeBSD `libarchive` (`archive_ppmd8.c` /
 * `archive_read_support_filter_gzip.c`) conditional formal parameter skipping
 * and `gh-bc` (`contrib/bc/src/file.c` / `vm.c`) 2-hop `"..."` and `<...>`
 * header function-like macro parameter-elision safety in
 * `msvc_silence_unused_params`, including full branch and step-fault sweeps.
 *
 * @return Greatest test result.
 */
TEST test_downstream_ci_fbsd_pp_params_and_hdr_fn_macros(void) {
  static const char *const k_inc_dirs[] = {"", "test_fbsd_fnmac_tmp/inc"};
  static const char k_inner_ang_h[] =
      "  \n"
      "/* inner angled header */\n"
      "#x\n"
      "#pragma once\n"
      "#defineX 1\n"
      "#define a\n"
      "#define other_fn(x) (x)\n"
      "#define bc_obj_not_fn 1\n"
      "#include <deep_ignored.h>\n"
      "#define bc_vm_putchar(c, t) bc_vm_putchar_impl(c)\n";
  static const char k_inner_quot_h[] =
      "#define bc_quot_fn(a, b) bc_quot_fn_impl(a)\n";
  static const char k_outer_ang_h[] =
      "   \n"
      "/* outer angled header */\n"
      "#if 1\n"
      "#pragma once\n"
      "#include MACRO_INC\n"
      "#include \"\"\n"
      "#include \"unclosed_hdr\n"
      "#include <bc_inner_ang.h>\n"
      "#include \"bc_inner_quot.h\"\n"
      "#define bc_file_puts(f, t, s) bc_file_puts_impl(f, s)\n"
      "#endif\n";
  static const char k_local_quot_h[] =
      "#define local_rel_fn(x, y) local_rel_fn_impl(x)\n";
  static const char k_src_a[] = "#include MACRO_TOP\n"
                                "#include \"\"\n"
                                "#include <missing_bc_hdr.h>\n"
                                "#include <bc_outer_ang.h>\n"
                                "#include \"local_quot.h\"\n"
                                "static void RestoreModel(int *p, int c1\n"
                                "#ifdef PPMD8_FREEZE_SUPPORT\n"
                                "    , int fSuccessor\n"
                                "#endif\n"
                                "#ifndef PPMD8_NO_ALT\n"
                                "    , int altParam\n"
                                "#endif\n"
                                ") {\n"
                                "  *p = c1;\n"
                                "#ifdef PPMD8_FREEZE_SUPPORT\n"
                                "  *p = fSuccessor;\n"
                                "#endif\n"
                                "}\n";
  static const char k_src_b[] =
      "static int peek_at_header(int *f,\n"
      "#ifdef HAVE_ZLIB_H\n"
      "    int *gzip\n"
      "#else\n"
      "    void *state\n"
      "#endif\n"
      ") {\n"
      "#ifndef HAVE_ZLIB_H\n"
      "  (void)state;\n"
      "#endif\n"
      "  return *f;\n"
      "}\n"
      "void bc_file_puts(int *f, int type, const char *s) {\n"
      "#if BC_ENABLE_LINE_LIB\n"
      "  if (f && s) {}\n"
      "#else\n"
      "  if (f && type && s) {}\n"
      "#endif\n"
      "}\n";
  static const char k_src_c[] = "void bc_vm_putchar(int c, int type) {\n"
                                "#if BC_ENABLE_LIBRARY\n"
                                "  if (c) {}\n"
                                "#else\n"
                                "  if (c && type) {}\n"
                                "#endif\n"
                                "}\n"
                                "void bc_quot_fn(int a, int b) {\n"
                                "#ifdef USE_B\n"
                                "  if (a && b) {}\n"
                                "#endif\n"
                                "}\n"
                                "void local_rel_fn(int x, int y) {\n"
                                "#ifdef USE_Y\n"
                                "  if (x && y) {}\n"
                                "#endif\n"
                                "}\n"
                                "void bc_obj_not_fn(int u_real) {\n"
                                "#ifdef NEVER_SET\n"
                                "  if (u_real) {}\n"
                                "#endif\n"
                                "}\n"
                                "void (*ret_fp_unused(int u_fp))(int) {\n"
                                "  return 0;\n"
                                "}\n";
  char src_buf[1536];
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
#ifdef CDD_BUILD_TESTS
  int fk;
#endif

  CDD_SNPRINTF(src_buf, sizeof(src_buf), "%s%s%s", k_src_a, k_src_b, k_src_c);

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_fbsd_fnmac_tmp/inc"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_fbsd_fnmac_tmp/src"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_fbsd_fnmac_tmp/inc/bc_inner_ang.h", k_inner_ang_h));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_fbsd_fnmac_tmp/inc/bc_inner_quot.h", k_inner_quot_h));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      write_to_file("test_fbsd_fnmac_tmp/inc/bc_outer_ang.h", k_outer_ang_h));
  ASSERT_EQ(CDD_C_SUCCESS, write_to_file("test_fbsd_fnmac_tmp/src/local_quot.h",
                                         k_local_quot_h));

  /* Exercise NULL config and empty source_dir branches */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str("#include <windows.h>\n"
                                        "void null_cfg_unused(int u0) {}\n"),
                &tree));
  tree->source_dir = "";
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "__cdd_unused_param(&u0);") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE;
  cfg.include_dirs = k_inc_dirs;
  cfg.num_include_dirs = 2u;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  tree->source_dir = "test_fbsd_fnmac_tmp/src";
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "__cdd_unused_param(&fSuccessor)") == NULL);
  ASSERT(strstr(out, "__cdd_unused_param(&altParam)") == NULL);
  ASSERT(strstr(out, "__cdd_unused_param(&state)") == NULL);
  ASSERT(strstr(out, "__cdd_unused_param(&gzip)") == NULL);
  ASSERT(strstr(out, "__cdd_unused_param(&type)") == NULL);
  ASSERT(strstr(out, "__cdd_unused_param(&b)") == NULL);
  ASSERT(strstr(out, "__cdd_unused_param(&y)") == NULL);
  ASSERT(strstr(out, "__cdd_unused_param(&u_real);") != NULL);
  ASSERT(strstr(out, "__cdd_unused_param(&u_fp);") != NULL);

  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  for (fk = 1; fk <= 2500; fk++) {
    int rem = 0;
    cdd_c_error_t mrc;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
    tree->source_dir = "test_fbsd_fnmac_tmp/src";
    CDD_STEP_FAIL_BEGIN(fk);
    mrc = cdd_transform_msvc(tree, &cfg);
    rem = g_cdd_step_fail;
    CDD_STEP_FAIL_BEGIN(0);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    if (mrc == CDD_C_SUCCESS && rem > 0)
      break;
  }
#endif

  remove("test_fbsd_fnmac_tmp/inc/bc_inner_ang.h");
  remove("test_fbsd_fnmac_tmp/inc/bc_inner_quot.h");
  remove("test_fbsd_fnmac_tmp/inc/bc_outer_ang.h");
  remove("test_fbsd_fnmac_tmp/src/local_quot.h");
  rmdir("test_fbsd_fnmac_tmp/inc");
  rmdir("test_fbsd_fnmac_tmp/src");
  rmdir("test_fbsd_fnmac_tmp");
  PASS();
}

/**
 * @brief Suite runner for downstream CI CST lowering fixes and fault injection.
 */
SUITE(transformer_downstream_ci_suite) {
  RUN_TEST(test_downstream_ci_gnu_desig_and_dce_labels);
  RUN_TEST(test_downstream_ci_cross_header_anon_aggregates);
  RUN_TEST(test_downstream_ci_msvc_port_and_vfork_coverage);
  RUN_TEST(test_downstream_ci_redis_windows_msvc_fixes);
  RUN_TEST(test_downstream_ci_freebsd_usr_bin_portability);
  RUN_TEST(test_downstream_ci_branch_edges_and_self_init);
  RUN_TEST(test_downstream_ci_fbsd_pp_params_and_hdr_fn_macros);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_MSVC_PORT_DOWNSTREAM_CI_H */
