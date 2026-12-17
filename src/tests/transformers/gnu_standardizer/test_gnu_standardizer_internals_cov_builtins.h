/**
 * @file test_gnu_standardizer_internals_cov_builtins.h
 * @brief Builtins, unroll, and expression branch coverage tests for GNU
 * standardizer internals.
 */

#ifndef TEST_GNU_STANDARDIZER_INTERNALS_COV_BUILTINS_H
#define TEST_GNU_STANDARDIZER_INTERNALS_COV_BUILTINS_H

/* clang-format off */
#include "test_gnu_standardizer_internals_coverage.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Unit test test_gnu_standardizer_builtins_and_unroll_edges.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_builtins_and_unroll_edges(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  struct gnu_standardizer_ctx_t gctx;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  /* 1. NULL tree calls */
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(NULL));

  /* 2. Inline asm edge cases on MSVC */
  {
    const char *as1 =
        "void f_asm(unsigned int a, unsigned int b, unsigned int c, "
        "unsigned int d, unsigned int e) {\n"
        "  __asm__ volatile8not(0);\n"
        "  __asm__ __volatile12(0);\n"
        "  asm 123;\n"
        "  asm(123);\n"
        "  asm(\"\" : \"=r\"(a) : \"r\"((b)) : \"nomem8ch\" : : );\n"
        "  asm(\"rdtsc\" : \"=a\"(a), \"=d\"(b), \"=c\"(c), \"()\");\n";
    const char *as2 =
        "  asm(\"cpuid\" : \"=a\"(a), \"=b\"(b), \"=c\"(c), \"=d\"(d), "
        "\"=S\"(e), \"()\" : \"()\");\n"
        "  asm(\"cpuid\" : \"=a\"(a));\n"
        "  asm(\"bswapl %0\");\n"
        "  asm(\"bswapl %0\" : \"()\");\n"
        "}\n";
    char as_buf[1024];
    CDD_SNPRINTF(as_buf, sizeof(as_buf), "%s%s", as1, as2);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(as_buf), &tree));
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Trailing `asm`, trailing rdtsc/cpuid/unrecognized asm without `;`,
       unclosed `(` inside asm operand */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int x; asm"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                               "asm(\"rdtsc\" : \"=a\"(a), "
                                               "\"=d\"(b))"),
                                           &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                               "asm(\"cpuid\" : \"=a\"(a))"),
                                           &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("asm(\"cli\")"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 3. Builtin intrinsic edge cases */
  {
    const char *bi1 =
        "typedef unsigned long long u64_t;\n"
        "typedef unsigned long size_t;\n"
        "void f_bi(size_t *szp, u64_t *u64p, long *lp) {\n"
        "  int r = 0;\n"
        "  __builtin_many({1, 2}, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10);\n"
        "  __builtin_mul_overflow(1, 2);\n"
        "  __builtin_mul_overflow(1, 2, );\n"
        "  __builtin_add_overflow(1, 2, szp);\n"
        "  __builtin_sub_overflow(1, 2, u64p);\n";
    const char *bi2 =
        "  __builtin_mul_overflow(1, 2, lp);\n"
        "  __builtin_xxxx(1);\n"
        "  __builtin_prefetch();\n"
        "  r = __builtin_constant_p();\n"
        "  r = __builtin_constant_p(0X10 + 0B10 * 2 / 1 + ~0 + 'a' + \"s\" + "
        "sizeof r + sizeof(int));\n"
        "  r = __builtin_choose_expr(1, 2);\n"
        "  r = __builtin_types_compatible_p(int);\n"
        "  r = __builtin_types_compatible_p(, int);\n"
        "  r = __builtin_offsetof(struct S);\n"
        "  __builtin_xxxxxxxx(1, 2);\n"
        "}\n";
    char bi_buf[1536];
    CDD_SNPRINTF(bi_buf, sizeof(bi_buf), "%s%s", bi1, bi2);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(bi_buf), &tree));
    /* Run directly without gctx first for gctx==NULL paths */
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(bi_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Long slice (>256 bytes) in __builtin_choose_expr, >128-char id in
       __builtin_constant_p, enum with has_enum_value == 0, typedef with
       NULL type_str, and g_gnu_find_fail */
    {
      char long_bi[1024];
      char id130[136];
      char expr300[320];
      memset(id130, 'Z', 132);
      id130[132] = '\0';
      memset(expr300, '1', 300);
      {
        int p;
        for (p = 1; p < 299; p += 2)
          expr300[p] = '+';
      }
      expr300[300] = '\0';
      CDD_SNPRINTF(
          long_bi, sizeof(long_bi),
          "enum E { EC = 2 }; typedef int TNull1; typedef int TNull2;\n"
          "void f(int v) {\n"
          "  int a = __builtin_constant_p(%s);\n"
          "  int b = __builtin_constant_p(EC);\n"
          "  int c = __builtin_choose_expr(%s + v, %s, 0);\n"
          "  int d = __builtin_types_compatible_p(TNull1, TNull2);\n"
          "}\n",
          id130, expr300, expr300);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(long_bi), &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
      {
        cdd_cst_symbol_t *s_ec = NULL;
        cdd_cst_symbol_t *s_t1 = NULL;
        cdd_cst_symbol_t *s_t2 = NULL;
        if (cdd_cst_scope_lookup_symbol(gctx.sem_env, "EC",
                                        CDD_CST_SYMBOL_ENUM_CONSTANT,
                                        &s_ec) == CDD_C_SUCCESS)
          s_ec->has_enum_value = 0;
        if (cdd_cst_scope_lookup_symbol(gctx.sem_env, "TNull1",
                                        CDD_CST_SYMBOL_TYPEDEF,
                                        &s_t1) == CDD_C_SUCCESS) {
          C_CDD_FREE(s_t1->type_str);
          s_t1->type_str = NULL;
        }
        if (cdd_cst_scope_lookup_symbol(gctx.sem_env, "TNull2",
                                        CDD_CST_SYMBOL_TYPEDEF,
                                        &s_t2) == CDD_C_SUCCESS) {
          C_CDD_FREE(s_t2->type_str);
          s_t2->type_str = NULL;
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins_ctx(tree, &gctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      /* Empty gctx (sem_env == NULL) on __builtin_constant_p(ident) */
      memset(&gctx, 0, sizeof(gctx));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "void f(int v){ int x = __builtin_constant_p(v); }"),
                    &tree));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins_ctx(tree, &gctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 4. Unroll edges: stmt-expr non-expr finals, nested wrapper cur=cur->parent,
        cleanup break/continue in deep switches, local-label single &, cgoto */
  {
    const char *ur1 = "typedef int my_td_t;\n"
                      "struct S0 { int a; int z[0]; int b; };\n"
                      "void f_cln(int *p) { *p = 0; }\n"
                      "void f_ur(int x, int *ptr) {\n"
                      "  int s1 = ({ return; });\n"
                      "  int s2 = ({ goto l1; });\n"
                      "  int s3 = ({ struct S0 sv; });\n"
                      "  int s4 = ({ __int128 iv = 0; });\n"
                      "  int s5 = ({ my_td_t *tp = 0; });\n"
                      "  int s6 = ({ int arr[2] = {0, 1}; arr[0]; });\n";
    const char *ur2 =
        "  l1: ;\n"
        "  switch (x) { default: { int v __attribute((__cleanup__(f_cln))) = "
        "1; continue; } }\n"
        "  for (;;) { break; }\n"
        "  { __label__ L; int y = 0; int *py = ptr + &y; L: goto L; }\n"
        "}\n"
        "void f_cg(int idx) {\n"
        "  void *t1 = &&L_A;\n"
        "  void *arr[] = { &&L_B, [1] = &&L_C };\n"
        "  void *t2 = (idx ? &&L_D : &&L_A);\n"
        "  L_A: L_B: L_C: L_D: goto *t1;\n"
        "}\n"
        "void *f_cg_ret(void) { return &&L_R; L_R: return 0; }\n";
    char ur_buf[1536];
    CDD_SNPRINTF(ur_buf, sizeof(ur_buf), "%s%s", ur1, ur2);
    cfg.fallback_vla_to_malloc = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ur_buf), &tree));
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Nested CST node wrapping lp_parent (`cur = cur->parent;` on L231) */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("void f(void){ int x = ({ 1; }); }"),
                  &tree));
    /* Wrap the statement `int x = ({ 1; });` inside an extra CDD_CST_EXPRESSION
       between CDD_CST_BLOCK and lp_parent */
    {
      cdd_cst_node_t *fn_n = tree->root->children[0].val.node;
      size_t bi;
      for (bi = 0; bi < fn_n->num_children; bi++) {
        if (fn_n->children[bi].kind == CDD_CST_CHILD_NODE &&
            fn_n->children[bi].val.node->kind == CDD_CST_BLOCK) {
          cdd_cst_node_t *blk = fn_n->children[bi].val.node;
          size_t ci;
          for (ci = 0; ci < blk->num_children; ci++) {
            if (blk->children[ci].kind == CDD_CST_CHILD_NODE) {
              cdd_cst_node_t *orig = blk->children[ci].val.node;
              cdd_cst_node_t *wrap = NULL;
              ASSERT_EQ(CDD_C_SUCCESS,
                        cdd_cst_alloc_node(CDD_CST_EXPRESSION, &wrap));
              wrap->parent = blk;
              blk->children[ci].val.node = wrap;
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(wrap, orig));
              break;
            }
          }
          break;
        }
      }
    }
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_builtins_unroll_complete.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_builtins_unroll_complete(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  struct gnu_standardizer_ctx_t gctx;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  /* 1. Empty tree (base_tokens == NULL) */
  {
    cdd_cst_tree_t empty_t;
    memset(&empty_t, 0, sizeof(empty_t));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(&empty_t, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins_ctx(&empty_t, NULL));
  }

  /* 2. Complete builtins.c branches */
  {
    const char *bc1 =
        "enum E { EC = 5 };\n"
        "int g_ec = __builtin_constant_p(EC);\n"
        "void f_bc(int r, int *ip) {\n"
        "  int a = __builtin_constant_p(123 + 077 + ((1)) + (1 % 2));\n"
        "  int b = __builtin_constant_p(!0 + !1);\n"
        "  int c = __builtin_constant_p(1 ... 2);\n"
        "  int d = __builtin_constant_p(foobar);\n"
        "  int e = __builtin_constant_p(sizeof r);\n"
        "  int f = __builtin_constant_p(sizeof((int)));\n"
        "  int g = __builtin_constant_p(undecl_id);\n";
    const char *bc2 = "  __builtin_xxx_overflow(1, 2, ip);\n"
                      "  __builtin_0123456789(1);\n"
                      "  __builtin_01234567890(1, 2, 3);\n"
                      "  __builtin_012345678901234567(int, int);\n"
                      "  asm volatilX(\"nop\");\n"
                      "  asm __volatile__(\"nop\");\n"
                      "  asm __volatile12(\"nop\");\n"
                      "  asm(\"nop\" : [ ) );\n"
                      "  asm(\"\" : : : \"123456\");\n";
    const char *bc3 = "  asm(\"rdtsc\" : \"=a\"(), \"=d\"(r) : );\n"
                      "  asm(\"rdtsc\" : \"=a\"(r ] );\n"
                      "  asm(\"cpuid\");\n"
                      "  asm(\"cpuid\" : \"=a\"(r ] );\n"
                      "  asm(\"cpuid\" : \"=a\"(), \"=b\"(r));\n"
                      "  asm(\"cpuid\" : \"=a\"(r) : \"a\"(r ] );\n"
                      "  asm(\"cpuid\" : \"=a\"(r) : \"a\"(), \"c\"(1));\n"
                      "  r = (asm(\"cpuid\"), 0);\n"
                      "  asm(\"bswapl %0\" : \"+r\"(r ] );\n"
                      "  asm(\"bswapl %0\" : \"+r\"(), \"+r\"(r));\n"
                      "}\n";
    char bc_buf[2048];
    CDD_SNPRINTF(bc_buf, sizeof(bc_buf), "%s%s%s", bc1, bc2, bc3);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(bc_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Unclosed asm("nop", string length < 2, bswap with gctx == NULL,
       token line == 0 in gnu_replace_token_range */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("asm(\"nop\""), &tree));
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("void f(int x){ asm(\"\"); "
                                                    "asm(\"bswapl %0\" : "
                                                    "\"+r\"(x)); }"),
                            &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_STRING) {
          tree->base_tokens->tokens[ti].length = 1;
          break;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("void f(void){ __builtin_trap(); }"),
                  &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].length == 14 &&
            memcmp(tree->base_tokens->tokens[ti].start, "__builtin_trap", 14) ==
                0) {
          tree->base_tokens->tokens[ti + 1].line = 0;
          break;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins_ctx(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* g_gnu_find_fail, >64-token eval OOM, "uint32_t *", gctx->sem_env == NULL,
       and s1->type_str == "" */
    {
      char expr80[256];
      char oom_src[1024];
      int p;
      memset(expr80, ' ', sizeof(expr80));
      for (p = 0; p < 70; p++) {
        expr80[p * 2] = '1';
        expr80[p * 2 + 1] = '+';
      }
      expr80[139] = '\0';

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str(
                  "enum E { EC = 1 }; void f(int *p){ int a = "
                  "__builtin_constant_p(EC); __builtin_add_overflow(1, 2, p); "
                  "int b = __builtin_types_compatible_p(int, int); }"),
              &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
      /* Add variable uint_p with type "uint32_t *" & typedef TEmpty = "" */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_scope_add_symbol(gctx.sem_env, "uint_p",
                                         CDD_CST_SYMBOL_VARIABLE, NULL));
      {
        cdd_cst_symbol_t *su = NULL;
        if (cdd_cst_scope_lookup_symbol(gctx.sem_env, "uint_p",
                                        CDD_CST_SYMBOL_VARIABLE,
                                        &su) == CDD_C_SUCCESS) {
          C_CDD_FREE(su->type_str);
          su->type_str = (char *)calloc(16, 1);
          memcpy(su->type_str, "uint32_t *", 10);
        }
      }
      g_gnu_find_fail = 1;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins_ctx(tree, &gctx));
      g_gnu_find_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      /* uint_p without "unsigned", empty typedef type_str, sem_env == NULL */
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(
                            "typedef int TEmpty; void f(void){ "
                            "__builtin_add_overflow(1, 2, uint_p); int x = "
                            "__builtin_types_compatible_p(TEmpty, int); }"),
                        &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins_ctx(tree, &gctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(
                            "typedef int TEmpty; void f(void){ "
                            "__builtin_add_overflow(1, 2, uint_p); int x = "
                            "__builtin_types_compatible_p(TEmpty, int); }"),
                        &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
      {
        cdd_cst_symbol_t *ste = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_scope_add_symbol(gctx.sem_env, "uint_p",
                                           CDD_CST_SYMBOL_VARIABLE, NULL));
        if (cdd_cst_scope_lookup_symbol(gctx.sem_env, "uint_p",
                                        CDD_CST_SYMBOL_VARIABLE,
                                        &ste) == CDD_C_SUCCESS) {
          C_CDD_FREE(ste->type_str);
          ste->type_str = (char *)calloc(16, 1);
          memcpy(ste->type_str, "uint32_t *", 10);
        }
        if (cdd_cst_scope_lookup_symbol(gctx.sem_env, "TEmpty",
                                        CDD_CST_SYMBOL_TYPEDEF,
                                        &ste) == CDD_C_SUCCESS) {
          C_CDD_FREE(ste->type_str);
          ste->type_str = (char *)calloc(4, 1);
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins_ctx(tree, &gctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      /* Separate g_gnu_find_fail = 1 for overflow and types_compatible_p */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "void f(int *p){ __builtin_add_overflow(1, 2, p); }"),
                    &tree));
      g_gnu_find_fail = 1;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(tree));
      g_gnu_find_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "void f(void){ int b = "
                                  "__builtin_types_compatible_p(int, int); }"),
                              &tree));
      g_gnu_find_fail = 1;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(tree));
      g_gnu_find_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      /* Mutate token inside __builtin_constant_p(x) to 2-char CDD_TOKEN_OTHER
       */
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(
                            "void f(void){ int b = __builtin_constant_p(x); }"),
                        &tree));
      {
        size_t ti;
        for (ti = 0; ti < tree->base_tokens->size; ti++) {
          if (tree->base_tokens->tokens[ti].length == 1 &&
              tree->base_tokens->tokens[ti].start[0] == 'x') {
            tree->base_tokens->tokens[ti].kind = CDD_TOKEN_OTHER;
            tree->base_tokens->tokens[ti].start = (const uint8_t *)"==";
            tree->base_tokens->tokens[ti].length = 2;
            break;
          }
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      /* Separate >64-token OOM in overflow arg3, compatible_p arg1, and arg2 */
      CDD_SNPRINTF(oom_src, sizeof(oom_src),
                   "void f(void){ __builtin_add_overflow(1, 2, %s); }", expr80);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(oom_src), &tree));
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(tree));
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      CDD_SNPRINTF(
          oom_src, sizeof(oom_src),
          "void f(void){ int x = __builtin_types_compatible_p(%s, int); }",
          expr80);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(oom_src), &tree));
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(tree));
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      CDD_SNPRINTF(
          oom_src, sizeof(oom_src),
          "void f(void){ int x = __builtin_types_compatible_p(int, %s); }",
          expr80);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(oom_src), &tree));
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(tree));
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 3. Complete unroll.c branches */
  {
    char big_ur[8192];
    size_t up = 0;
    int k;
    char id130[135];
    memset(id130, 'M', 130);
    id130[130] = '\0';

    /* Global void stmt-expr, >=127-char fn/label, () {} */
    up += (size_t)CDD_SNPRINTF(
        big_ur + up, sizeof(big_ur) - up,
        "typedef int my_td_t;\n"
        "int g_void_se = (({ int a = 1; }), 2);\n"
        "void f_cln(int *p) { *p = 0; }\n"
        "void %s(void) { int v __attribute__((__cleanup__(f_cln))) = 1; return "
        "; }\n"
        "() {}\n",
        id130);
    up += (size_t)CDD_SNPRINTF(big_ur + up, sizeof(big_ur) - up,
                               "void f_u2(int n, int x) {\n"
                               "  int a1 = ({ + 1; });\n"
                               "  int a2 = ({ my_td_t tv; });\n"
                               "  int a3 = ({ %s z; });\n"
                               "  int a4 = ({ non_td z; });\n"
                               "  int a5 = ({ lbl_x + 1; });\n"
                               "  int a6 = ({ ] 1; });\n"
                               "  int a7 = ({ { { int q = 1; } } 2; });\n"
                               "  int a8 = ({ ({ int q = 1; }); 2; });\n",
                               id130);
    up += (size_t)CDD_SNPRINTF(
        big_ur + up, sizeof(big_ur) - up,
        "  for (x = 0; x < 1; x++) ) ;\n"
        "  switch (x) { default: { int __attribute__((__cleanup__(f_cln))) cv "
        "= 1; continue; } }\n"
        "  switch (x) { default: { int __attribute__((__nothrow__(f_cln))) nv "
        "= 1; break } }\n"
        "  for (;;) { int vla_a[n]; break; }\n"
        "  { a1[0]; } a1[0]; (a1[0]);\n"
        "  int z_eq = a1[0];\n");
    /* 34 nested for loops */
    up += (size_t)CDD_SNPRINTF(big_ur + up, sizeof(big_ur) - up, "  ");
    for (k = 0; k < 34; k++) {
      up += (size_t)CDD_SNPRINTF(big_ur + up, sizeof(big_ur) - up, "for(;0;){");
    }
    for (k = 0; k < 34; k++) {
      up += (size_t)CDD_SNPRINTF(big_ur + up, sizeof(big_ur) - up, "}");
    }
    up += (size_t)CDD_SNPRINTF(big_ur + up, sizeof(big_ur) - up, "\n}\n");

    /* Computed goto with >64 labels, duplicate label, >=127-char label,
       `&&123`, `u_arr[&&U_BRK]`, `&&id130` */
    up += (size_t)CDD_SNPRINTF(big_ur + up, sizeof(big_ur) - up,
                               "void f_cg65(int c, void *p) {\n"
                               "  void *u_arr[] = { &&U_A, &&U_B };\n"
                               "  void *u_bk = u_arr[(size_t)0 + 0];\n"
                               "  int u_sub = u_arr[&&U_C];\n"
                               "  void *u_c = c ? &&U_A : &&U_D;\n"
                               "  void *u_long = &&%s;\n"
                               "  int u_num = (1 &&123);\n"
                               "  int non_l = (c && c);\n"
                               "  int sep_amp = (c & &c);\n"
                               "  %s: ;\n"
                               "  L0: L0:\n",
                               id130, id130);
    for (k = 1; k < 66; k++) {
      up += (size_t)CDD_SNPRINTF(big_ur + up, sizeof(big_ur) - up, "  L%d: ;\n",
                                 k);
    }
    up += (size_t)CDD_SNPRINTF(big_ur + up, sizeof(big_ur) - up,
                               "  void *u_over = &&U_OVER;\n"
                               "  goto L0;\n"
                               "  goto *p;\n"
                               "}\n"
                               "void f_cg_trail1(void) { goto }\n"
                               "void f_cg_trail2(void) { ident_end }\n"
                               "void f_cg_trail3(void *p) { goto *p }\n");

    cfg.fallback_vla_to_malloc = 0;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_ur), &tree));
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Malformed stmt-exprs `({ 1; }`, `({ 1; };`, `break` at EOF, `__label__`
       with `x & y` and trailing ident, `[` near EOF, `arr[0];` at token 1 */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int x = ({ 1; }"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("int x = ({ 1; };"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("arr[0]; int b["), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "__label__ L; int z = val & y; tail_id"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("break"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* config == NULL on loop break, `() {}` at token 0, `int ) {}` without `(`,
       `int x = ({` without `}`, `g_gnu_find_fail = 3`, and child_node before
       inner_block in lp_parent */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("void f(void){ for(;;){ break; } }"),
                  &tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("() {}"), &tree));
    memset(&gctx, 0, sizeof(gctx));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int ) {}"), &tree));
    memset(&gctx, 0, sizeof(gctx));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int x = ();"), &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RPAREN) {
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_LBRACE;
          break;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("void f(void){ int x = ({ 1; }); }"),
                  &tree));
    g_gnu_find_fail = 3;
    ASSERT_EQ(CDD_C_ERROR_NOT_FOUND, gnu_standardize_unroll(tree, &cfg));
    g_gnu_find_fail = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Prepend a CDD_CST_UNKNOWN child node before inner_block on lp_parent */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("void f(void){ int x = ({ 1; }); }"),
                  &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_LPAREN &&
            ti + 1 < tree->base_tokens->size &&
            tree->base_tokens->tokens[ti + 1].kind == CDD_TOKEN_LBRACE) {
          size_t cidx = 0;
          cdd_cst_node_t *lpp = NULL;
          cdd_cst_node_t *pre_n = NULL;
          cdd_cst_child_t ch;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_find_node_for_token(tree->root,
                                                &tree->base_tokens->tokens[ti],
                                                &cidx, &lpp));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &pre_n));
          ch.kind = CDD_CST_CHILD_NODE;
          ch.val.node = pre_n;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_splice_children(tree, &lpp, 0, 0, &ch, 1));
          break;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* fsym->type_str == NULL + >64-token return expr with g_cdd_alloc_fail=1,
       plus g_gnu_find_fail = 3 on stmt-expr */
    {
      char ret_oom[512];
      char expr70[160];
      int p;
      for (p = 0; p < 70; p++) {
        expr70[p * 2] = '1';
        expr70[p * 2 + 1] = '+';
      }
      expr70[139] = '\0';
      CDD_SNPRINTF(ret_oom, sizeof(ret_oom),
                   "void f_cln(int *p){*p=0;} int f_ret_oom(void){ int "
                   "__attribute__((cleanup(f_cln))) v = 1; return %s; }",
                   expr70);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(ret_oom), &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
      {
        cdd_cst_symbol_t *sfn = NULL;
        if (cdd_cst_scope_lookup_symbol(gctx.sem_env, "f_ret_oom",
                                        CDD_CST_SYMBOL_FUNCTION,
                                        &sfn) == CDD_C_SUCCESS) {
          C_CDD_FREE(sfn->type_str);
          sfn->type_str = NULL;
        }
      }
      g_cdd_alloc_fail = 1;
      ASSERT_EQ(CDD_C_ERROR_MEMORY, gnu_standardize_unroll_ctx(tree, &gctx));
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      /* Return variable with type_str == "" */
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str(
                  "void f_cln(int *p){*p=0;} void f_re(void){ int "
                  "__attribute__((cleanup(f_cln))) v = 1; return emp_v; }"),
              &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_scope_add_symbol(gctx.sem_env, "emp_v",
                                         CDD_CST_SYMBOL_VARIABLE, NULL));
      {
        cdd_cst_symbol_t *sev = NULL;
        if (cdd_cst_scope_lookup_symbol(gctx.sem_env, "emp_v",
                                        CDD_CST_SYMBOL_VARIABLE,
                                        &sev) == CDD_C_SUCCESS) {
          C_CDD_FREE(sev->type_str);
          sev->type_str = (char *)calloc(4, 1);
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll_ctx(tree, &gctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  PASS();
}

/**
 * @brief Unit test test_gnu_standardizer_expr_complete.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_expr_complete(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  struct gnu_standardizer_ctx_t gctx;
  int fi;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  /* 1. Final 2 branches in gnu_standardizer_unroll.c */
  cfg.fallback_vla_to_malloc = 1;
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_cst_parse(az_span_create_from_str(
                        "void f(int n){ for(;;){ int vla_a[n]; break; } }"),
                    &tree));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  {
    char ret_oom[512];
    char expr70[160];
    int p;
    for (p = 0; p < 70; p++) {
      expr70[p * 2] = '1';
      expr70[p * 2 + 1] = '+';
    }
    expr70[139] = '\0';
    CDD_SNPRINTF(ret_oom, sizeof(ret_oom),
                 "void f_cln(int *p){*p=0;} int f_ret_oom(void){ int "
                 "__attribute__((cleanup(f_cln))) v = 1; return %s; }",
                 expr70);
    for (fi = 1; fi <= 25; fi++) {
      cdd_c_error_t rc_u;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(ret_oom), &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
      {
        cdd_cst_symbol_t *sfn = NULL;
        if (cdd_cst_scope_lookup_symbol(gctx.sem_env, "f_ret_oom",
                                        CDD_CST_SYMBOL_FUNCTION,
                                        &sfn) == CDD_C_SUCCESS) {
          C_CDD_FREE(sfn->type_str);
          sfn->type_str = NULL;
        }
      }
      g_cdd_alloc_fail = fi;
      rc_u = gnu_standardize_unroll_ctx(tree, &gctx);
      g_cdd_alloc_fail = 0;
      ASSERT(rc_u == CDD_C_SUCCESS || rc_u == CDD_C_ERROR_MEMORY);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 2. Function pointer arithmetic, const void *, global Elvis, global i128,
        unnamed struct edges, operator & boundary cases in expr.c */
  {
    const char *ex1 = "typedef void *vptr_td_t;\n"
                      "typedef __int128 i128_td_t;\n"
                      "int foo_se(void);\n"
                      "int g_elv = foo_se() ?: 1;\n"
                      "__int128 gx;\n"
                      "__int128 gy = -gx;\n"
                      "__int128 gz = gx + gy;\n"
                      "struct SDecl { int a; } g_sd;\n";
    const char *ex2 =
        "void f_ex(int (*fp)(int), const void *cvp, void *vp, int *ip,\n"
        "          __int128 ix, unsigned __int128 ux, int c) {\n"
        "  long pdiff;\n"
        "  void *vp2;\n"
        "  int r1 = --c ?: 1;\n"
        "  int r2 = (c - + c) ?: 1;\n"
        "  c = c + + c;\n"
        "  ++c; fp++; ++fp; fp--; --fp;\n"
        "  ++cvp; --cvp;\n"
        "  fp += 1; fp -= 1; cvp += 1;\n";
    const char *ex3 =
        "  fp = fp + 1; fp = 1 + fp; cvp = 1 + cvp; pdiff = fp - fp;\n"
        "  vp = 'a' + vp;\n"
        "  vp = 0; vp + vp; 1 - vp; vp + ip; ip + vp;\n"
        "  sizeof(vptr_td_t) + 1;\n"
        "  ix = c ? -ix : -ix;\n"
        "  { -ix; -ix; ~123; ~c; }\n"
        "  ix = (-ix, -ix);\n";
    const char *ex4 =
        "  __int128 arr128[2];\n"
        "  arr128[0] += (ix + 1);\n"
        "  { vp += 1 } vp += 1; vp2 = vp += 1, vp += arr128[0], c = 0;\n"
        "  ; += 1; vp += ;\n"
        "  ix << = 1; ix < <= 1;\n"
        "  c = (1 == vp + 1) && (1 != vp + 1) && (1 < vp + 1) && (1 > vp + "
        "1);\n";
    const char *ex5 =
        "  c = (gy + gz == ix) || (gy + gz != ix) || (gy + gz < ix) || "
        "(gy + gz > ix);\n"
        "  vp2 = c ? vp + 1 : vp + 1;\n"
        "  { vp + 1 }\n"
        "  vp + ;\n"
        "  c = (1 < = 2) || (2 > = 1) || (1 & & 2) || (1 | | 2) || (1 < < 2);\n"
        "  ux = 1 + ux; ux = ix + ux;\n"
        "  if (c) return -ix ? 1 : 0;\n"
        "  return 0;\n"
        "}\n"
        "struct OuterNest { struct { struct { int in_m; }; int m2; }; };\n"
        "struct { int tail_m; }";
    char ex_buf[3584];
    CDD_SNPRINTF(ex_buf, sizeof(ex_buf), "%s%s%s%s%s", ex1, ex2, ex3, ex4, ex5);
    /* First run expr_ctx BEFORE types_ctx so sem_env has raw `unsigned
     * __int128` */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ex_buf), &tree));
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    gctx.used_int128 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Second run after types_ctx (`cdd_int128_t` / `cdd_uint128_t`) */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ex_buf), &tree));
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    gctx.used_int128 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
    gctx.sem_env = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_scope_add_symbol(gctx.sem_env, "null_ty_sym",
                                       CDD_CST_SYMBOL_VARIABLE, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 3. OOM sweeps & boundary token slices in gnu_standardizer_expr.c */
  /* 3a. OOM on structural anonymous struct/union lowering */
  for (fi = 1; fi <= 8; fi++) {
    cdd_c_error_t rc_e;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "struct Outer { struct { int a; }; };"),
                            &tree));
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    g_gnu_alloc_fail = fi;
    rc_e = gnu_standardize_expr_ctx(tree, &gctx);
    g_gnu_alloc_fail = 0;
    ASSERT(rc_e == CDD_C_SUCCESS || rc_e == CDD_C_ERROR_MEMORY);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "struct Outer { struct { int a; }; };"),
                            &tree));
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    g_cdd_cst_alloc_token_fail = fi;
    rc_e = gnu_standardize_expr_ctx(tree, &gctx);
    g_cdd_cst_alloc_token_fail = 0;
    ASSERT(rc_e == CDD_C_SUCCESS || rc_e == CDD_C_ERROR_MEMORY);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 3b. OOM & g_gnu_find_fail on side-effecting Elvis (L513, L541) and
         binary cdd_int128_t hnode builder (L1398-1402) */
  for (fi = 1; fi <= 10; fi++) {
    cdd_c_error_t rc_e;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "int foo(void); void f(void){ int x = foo() ?: 1; }"),
                      &tree));
    g_gnu_alloc_fail = fi;
    rc_e = gnu_standardize_expr(tree);
    g_gnu_alloc_fail = 0;
    ASSERT(rc_e == CDD_C_SUCCESS || rc_e == CDD_C_ERROR_MEMORY);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(
                      "typedef struct { int lo; } cdd_int128_t;\n"
                      "void f(cdd_int128_t a, cdd_int128_t b) { cdd_int128_t "
                      "c = a + b; }"),
                  &tree));
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    gctx.used_int128 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
    g_cdd_cst_alloc_token_fail = fi;
    rc_e = gnu_standardize_expr_ctx(tree, &gctx);
    g_cdd_cst_alloc_token_fail = 0;
    ASSERT(rc_e == CDD_C_SUCCESS || rc_e == CDD_C_ERROR_MEMORY);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_cst_parse(az_span_create_from_str(
                        "int foo(void); void f(void){ int x = foo() ?: 1; }"),
                    &tree));
  g_gnu_find_fail = 1;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr(tree));
  g_gnu_find_fail = 0;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Elvis splice realloc OOM (L539) with tight UNKNOWN + BLOCK capacities */
  for (fi = 1; fi <= 3; fi++) {
    cdd_c_error_t rc_e;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "int foo(void); void f(void){ int x = foo() ?: 1; }"),
                      &tree));
    {
      cdd_cst_query_result_t bres;
      size_t bi;
      if (cdd_cst_find_nodes_by_type(tree->root, CDD_CST_BLOCK, &bres) ==
          CDD_C_SUCCESS) {
        for (bi = 0; bi < bres.size; bi++)
          bres.nodes[bi]->capacity = bres.nodes[bi]->num_children;
        C_CDD_FREE(bres.nodes);
      }
      if (cdd_cst_find_nodes_by_type(tree->root, CDD_CST_UNKNOWN, &bres) ==
          CDD_C_SUCCESS) {
        for (bi = 0; bi < bres.size; bi++)
          bres.nodes[bi]->capacity = bres.nodes[bi]->num_children;
        C_CDD_FREE(bres.nodes);
      }
    }
    g_cdd_cst_realloc_fail = fi;
    rc_e = gnu_standardize_expr(tree);
    g_cdd_cst_realloc_fail = 0;
    ASSERT(rc_e == CDD_C_SUCCESS || rc_e == CDD_C_ERROR_MEMORY);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* Direct cdd_uint128_t typedef operations (strstr(..., "uint128") != NULL) */
  ASSERT_EQ(
      CDD_C_SUCCESS,
      cdd_cst_parse(
          az_span_create_from_str(
              "typedef struct { int lo; } cdd_uint128_t;\n"
              "void f(cdd_uint128_t u, int x){ u += 1; u = ~u; u = x + u; "
              "u = u + x; }"),
          &tree));
  memset(&gctx, 0, sizeof(gctx));
  gctx.config = &cfg;
  gctx.used_int128 = 1;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &gctx));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Unclosed unnamed struct (mutate '}' to ';') and sem_env==NULL +
   * used_int128=1 */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("struct { int a; }"), &tree));
  {
    size_t ti;
    for (ti = 0; ti < tree->base_tokens->size; ti++) {
      if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RBRACE) {
        tree->base_tokens->tokens[ti].kind = CDD_TOKEN_SEMICOLON;
        break;
      }
    }
  }
  memset(&gctx, 0, sizeof(gctx));
  gctx.config = &cfg;
  gctx.used_int128 = 1;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &gctx));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* g_gnu_find_fail = 1..3 on vp++, ++vp, vp += 1, ~ix, vp + 1 */
  {
    static const char *const ff_cases[] = {
        "void f(void *vp){ vp++; }", "void f(void *vp){ ++vp; }",
        "void f(void *vp){ vp += 1; }", "void f(__int128 ix){ ~ix; }",
        "void f(void *vp){ vp + 1; }"};
    size_t qi;
    for (qi = 0; qi < sizeof(ff_cases) / sizeof(ff_cases[0]); qi++) {
      for (fi = 1; fi <= 3; fi++) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(ff_cases[qi]), &tree));
        memset(&gctx, 0, sizeof(gctx));
        gctx.config = &cfg;
        gctx.used_int128 = 1;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
        g_gnu_find_fail = fi;
        ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &gctx));
        g_gnu_find_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

  /* 3c. Leading/trailing operators, >=96-char vptr, typedef-name tokens,
         long >200-byte LHS/RHS slices, and >64-token eval OOM in += and + */
  {
    char big_ex[4096];
    char id100[108];
    char long_rhs[300];
    char sub70[240];
    int p;
    memset(id100, 'v', 100);
    id100[100] = '\0';
    for (p = 0; p < 90; p++) {
      long_rhs[p * 3] = '1';
      long_rhs[p * 3 + 1] = '0';
      long_rhs[p * 3 + 2] = '*';
    }
    long_rhs[269] = '1';
    long_rhs[270] = '\0';
    sub70[0] = 'a';
    for (p = 0; p < 25; p++) {
      memcpy(sub70 + 1 + p * 3, "[0]", 3);
    }
    sub70[1 + 25 * 3] = '\0';

    CDD_SNPRINTF(
        big_ex, sizeof(big_ex),
        "typedef void *vptr_t;\n"
        "void f_bex(void *%s, void *vp) {\n"
        "  %s++; ++%s;\n"
        "  vptr_t++; ++vptr_t; vptr_t += 1; ~vptr_t;\n"
        "  vptr_t + 1; 1 + vptr_t;\n"
        "  ((((((((((((((((((((((((((((((((((((((((vp))))))))))))))))))))))))))"
        ")))))))))))))) += (%s);\n"
        "  vp = (%s) + vp;\n"
        "  vp = vp + (%s);\n"
        "}\n",
        id100, id100, id100, long_rhs, long_rhs, long_rhs);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(big_ex), &tree));
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    gctx.used_int128 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* >64-token subscript-chain LHS/RHS eval OOM (no binary ops inside!) */
    for (fi = 1; fi <= 4; fi++) {
      CDD_SNPRINTF(big_ex, sizeof(big_ex),
                   "void f(int a){ %s += 1; int x = %s + 1; int y = 1 + %s; }",
                   sub70, sub70, sub70);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(big_ex), &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      gctx.used_int128 = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
      g_cdd_alloc_fail = fi;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &gctx));
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Leading/trailing operators at token 0 and EOF */
    {
      static const char *const frags[] = {
          "++",  "+= 1", "vp += 1", "x +=",  "+ 1",   "x +",
          "-x",  "~",    "x <<=",   "x >>=", "x &",   "x |",
          "x <", "x >",  "x & y",   "x | y", "x < y", "x > y"};
      size_t qi;
      for (qi = 0; qi < sizeof(frags) / sizeof(frags[0]); qi++) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(frags[qi]), &tree));
        memset(&gctx, 0, sizeof(gctx));
        gctx.config = &cfg;
        gctx.used_int128 = 1;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_build_semantic_info_ex(tree, NULL, 0, &gctx.sem_env));
        /* Ensure has_vptr = 1 as well */
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_scope_add_symbol(gctx.sem_env, " dummy_vp",
                                           CDD_CST_SYMBOL_VARIABLE, NULL));
        {
          cdd_cst_symbol_t *svp = NULL;
          if (cdd_cst_scope_lookup_symbol(gctx.sem_env, " dummy_vp",
                                          CDD_CST_SYMBOL_VARIABLE,
                                          &svp) == CDD_C_SUCCESS) {
            C_CDD_FREE(svp->type_str);
            svp->type_str = (char *)calloc(12, 1);
            memcpy(svp->type_str, "void *", 6);
          }
        }
        ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &gctx));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

  PASS();
}

/**
 * @brief Covers remaining GCC 16 branches in `gnu_standardizer_builtins.c`.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_gcc16_builtins_branches(void) {
  static const char *const k_defs[] = {
      "#define BARRIER_EOF_WS    ",
      "#define\tM_TAB_BAR\tasm\t(\t\"\"\t:\t:\t:\t\"memory\"\t)\n",
      "#define M_TRAIL_BS_123 asm \\",
      "#define M_BS_OTHER_123 asm \\xyz\n",
      "#define M_BS_CR_X_1234 asm \\\rx\n",
      "#           define",
      "#\fdefine FOO_BAR_BAZ 1\n",
      "#define UNCLOSED_MACRO(a, b, c\n",
      "#define M_END_ASM_1234 asm\n",
      "#define M_END_ASM2_123 __asm\n",
      "#define M_END_ASM3_123 __asm__\n",
      "#define M_ASM_IDS_1234 asm1 asm_x __asm1 __asm__1 __asm___\n",
      "#define M_VOL_IDS_1234 asm volatile1 asm volatile_ asm __volatile1\n",
      "#define M_VOL_IDS_5678 asm __volatile__1 asm __volatile___\n",
      "#define M_ASM_SH1_1234 asm(\n",
      "#define M_ASM_SH2_1234 asm(123) asm(\"nop\") asm(\"\")\n",
      "#define M_ASM_UNCL1_12 asm(\"\" :",
      "#define M_ASM_UNCL2_12 asm(\"\" :   ",
      "#define M_ASM_COM_1234 asm(\"\" : : : \"memory\", \"memory\")\n",
      "#define M_ASM_CLOB_123 asm(\"\" : : : \"cc_clobber\")\n"};
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  struct gnu_standardizer_ctx_t gctx;
  size_t i;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  for (i = 0; i < sizeof(k_defs) / sizeof(k_defs[0]); i++) {
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_defs[i]), &tree));
    memset(&gctx, 0, sizeof(gctx));
    gctx.config = &cfg;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(tree, &gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("int x;"), &tree));
  tree->base_tokens->tokens[0].kind = CDD_TOKEN_PREPROC_DEFINE;
  tree->base_tokens->tokens[0].start = (const uint8_t *)"define NO_HASH_123456";
  tree->base_tokens->tokens[0].length = 21;
  memset(&gctx, 0, sizeof(gctx));
  gctx.config = &cfg;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(tree, &gctx));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  PASS();
}

/**
 * @brief Covers remaining GCC 16 line and branch gaps in
 * `gnu_standardizer_helpers.c`.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_gcc16_helpers_branches(void) {
  static const struct {
    const char *s1;
    const char *s2;
  } k_pairs[] = {{"_", "a"},  {"a", "_"},  {"L", "\"s\""}, {"L", "'c'"},
                 {"1e", "+"}, {"1E", "-"}, {"0x1p", "+"},  {"0x1P", "-"}};
  cdd_cst_tree_t *tree = NULL;
  cdd_token_t toks[2];
  cdd_token_t kw_tok;
  char out_buf[64];
  int is_kw = 0;
  size_t i;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("int x;"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS,
            gnu_splice_snippet_at(tree, &tree->root, tree->root->num_children,
                                  0, "int y;"));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

  for (i = 0; i < sizeof(k_pairs) / sizeof(k_pairs[0]); i++) {
    memset(toks, 0, sizeof(toks));
    toks[0].kind = CDD_TOKEN_IDENTIFIER;
    toks[0].start = (const uint8_t *)k_pairs[i].s1;
    toks[0].length = strlen(k_pairs[i].s1);
    toks[0].offset = 0;
    toks[1].kind = CDD_TOKEN_IDENTIFIER;
    toks[1].start = (const uint8_t *)k_pairs[i].s2;
    toks[1].length = strlen(k_pairs[i].s2);
    toks[1].offset = toks[0].length + 2;
    ASSERT_EQ(CDD_C_SUCCESS,
              gnu_tokens_to_str(toks, 2, out_buf, sizeof(out_buf)));
  }

  memset(&kw_tok, 0, sizeof(kw_tok));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_is_type_kw_tok(&kw_tok, &is_kw));
  ASSERT_EQ(0, is_kw);

  kw_tok.kind = CDD_TOKEN_KEYWORD_TYPEOF;
  kw_tok.start = (const uint8_t *)"typeof";
  kw_tok.length = 6;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_is_type_kw_tok(&kw_tok, &is_kw));
  ASSERT_EQ(1, is_kw);

  kw_tok.kind = CDD_TOKEN_KEYWORD___AUTO_TYPE;
  kw_tok.start = (const uint8_t *)"__auto_type";
  kw_tok.length = 11;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_is_type_kw_tok(&kw_tok, &is_kw));
  ASSERT_EQ(1, is_kw);
  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_GNU_STANDARDIZER_INTERNALS_COV_BUILTINS_H */
