/**
 * @file test_gnu_standardizer_int128_vptr.h
 * @brief Unit tests for GNU standardizer 128-bit integer ops, lexical
 * void-pointer math, and builtins coverage.
 */

#ifndef TEST_CDD_TRANSFORM_GNU_STANDARDIZER_INT128_VPTR_H
#define TEST_CDD_TRANSFORM_GNU_STANDARDIZER_INT128_VPTR_H

/* clang-format off */
#include "transformers/gnu_standardizer/test_gnu_standardizer.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Unit test for lexical extensions (`0b...`, `\e`, `#warning`), `void *`
 * arithmetic, and `__int128` operator lowering.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_lexical_vptr_and_int128_ops(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t config;
  const char *code =
      "#warning \"portability notice\"\n"
      "int run_ext(void *buf, const void *end) {\n"
      "  int mask = 0b10101100;\n"
      "  const char *ansi = \"\\e[31mred\\\\e\";\n"
      "  char esc_ch = '\\e';\n"
      "  __int128 a = 1;\n"
      "  __int128 b = 2;\n"
      "  __int128 c;\n"
      "  buf += 4;\n"
      "  buf++;\n"
      "  c = a + b;\n"
      "  a += b;\n"
      "  if (c < a) { buf = buf + 2; }\n"
      "  return (int)(end - buf) + mask + (int)ansi[0] + (int)esc_ch;\n"
      "}\n";
  memset(&config, 0, sizeof(config));
  config.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  config.msvc_ver = 1310;

  ASSERT_EQ(0, cdd_cst_parse(az_span_create_from_str(code), &tree));
  ASSERT_EQ(0, cdd_transform_gnu(tree, &config));
  ASSERT_EQ(0, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "#include <cdd_int128.h>") != NULL);
  ASSERT(strstr(out, "#pragma message(\"warning: portability notice\")") !=
         NULL);
  ASSERT(strstr(out, "0xac") != NULL);
  ASSERT(strstr(out, "\"\\033[31mred\\\\e\"") != NULL);
  ASSERT(strstr(out, "'\\033'") != NULL);
  ASSERT(strstr(out, "buf = (void *)((char *)(buf) + (4))") != NULL);
  ASSERT(strstr(out, "cdd_int128_add(") != NULL);
  ASSERT(strstr(out, "cdd_int128_cmp(") != NULL);
  ASSERT(strstr(out, "((void *)((char *)(buf) + (2)))") != NULL);
  ASSERT(strstr(out, "((const char *)(end) - (const char *)(buf))") != NULL);

  free(out);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
  PASS();
}

/**
 * @brief Golden CST transformation and OOM percolation suite across
 * `--target-msvc=legacy`, `--target-msvc=modern`, and `--target-c89`.
 * @return Greatest test result.
 */
TEST test_gnu_standardizer_golden_legacy_modern_and_oom(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
  int flag = 0;

  /* 1. Direct entry-point wrappers & helper profile predicates */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, gnu_is_msvc_target(NULL, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, gnu_is_strict_iso_c89(NULL, NULL));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_is_msvc_target(NULL, &flag));
  ASSERT_EQ(0, flag);
  ASSERT_EQ(CDD_C_SUCCESS, gnu_is_strict_iso_c89(NULL, &flag));
  ASSERT_EQ(0, flag);
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_is_strict_iso_c89(&cfg, &flag));
  ASSERT_EQ(0, flag);
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  ASSERT_EQ(CDD_C_SUCCESS, gnu_is_strict_iso_c89(&cfg, &flag));
  ASSERT_EQ(1, flag);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("int x = 1;\n"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(tree));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr(tree));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_ranges(tree));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types(tree));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll(tree, &cfg));
  {
    uint64_t hi = 0, lo = 0;
    const char *inf_t = NULL;
    char ebuf[32];
    struct gnu_standardizer_ctx_t tmp_gctx;
    cdd_cst_scope_env_t null_env;
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_parse_bin_128_literal(NULL, 0, NULL, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_parse_bin_128_literal(NULL, 0, &hi, NULL));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_parse_bin_128_literal(NULL, 0, &hi, &lo));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_parse_bin_128_literal("0b1'01ULL", 9, &hi, &lo));
    ASSERT_EQ(5U, (unsigned int)lo);

    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_eval_expr_type_scoped(NULL, NULL, NULL, 0, 0, NULL, 0, NULL));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_eval_expr_type_scoped(NULL, NULL, NULL, 0, 0, ebuf,
                                        sizeof(ebuf), &flag));
    memset(&null_env, 0, sizeof(null_env));
    memset(&tmp_gctx, 0, sizeof(tmp_gctx));
    tmp_gctx.sem_env = &null_env;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_eval_expr_type_scoped(
                                 &tmp_gctx, NULL, tree->base_tokens->tokens, 1,
                                 0, ebuf, sizeof(ebuf), &flag));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_infer_type(tree->base_tokens->tokens,
                                            tree->base_tokens->size, &inf_t));
  }
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("1 + 2"), &tree));
  {
    const char *inf_t = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_infer_type(tree->base_tokens->tokens, 3, &inf_t));
    ASSERT_STR_EQ("int", inf_t);
  }
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 2. MSVC Legacy golden: rdtsc/cpuid/bswap asm, builtins, void* & int128 */
  {
    const char *p1 =
        "#warning \"check legacy\"\n"
        "typedef int my_i32_t;\n"
        "int g_se = ({ int t = 4; t + 2; });\n"
        "struct WrapU { union { int u_a; long u_b; }; };\n"
        "int msvc_gold(void *vp, const void *cvp, int dyn) {\n"
        "  unsigned int lo = 0, hi = 0, eax = 0, ebx = 0, ecx = 0, edx = 0;\n";
    const char *p2 =
        "  unsigned long long v64 = 0b1000000000000000000000000000000000ULL;\n"
        "  long long s64 = 0b1011LL;\n"
        "  unsigned __int128 big = "
        "0b100000000000000000000000000000000000000000000000000000000000000000;"
        "\n"
        "  __int128 sa = 0, sb = 0;\n"
        "  __asm__ volatile(\"rdtsc\" : \"=a\"(lo), \"=d\"(hi));\n"
        "  __asm__(\"rdtsc\");\n";
    const char *p3 = "  __asm__(\"cpuid\" : \"=a\"(eax), \"=b\"(ebx), "
                     "\"=c\"(ecx), \"=d\"(edx) : \"a\"(1));\n"
                     "  __asm__(\"cpuid\" : : \"a\"(0));\n"
                     "  __asm__(\"bswapl %0\" : \"+r\"(eax));\n"
                     "  __asm__(\"bswapq %0\" : \"+r\"(v64));\n"
                     "  vp++; ++vp; cvp--; --cvp; vp += 4; cvp -= 2;\n"
                     "  vp = 2 + vp;\n";
    const char *p4 = "  sa += sb; sa -= sb; sa *= sb; sa /= sb; sa %= sb;\n"
                     "  sa &= sb; sa |= sb; sa ^= sb; sa <<= 2; big >>= 1;\n"
                     "  sa = -sb; big = ~big;\n"
                     "  sa = (sa * sb) ^ (sa << 1);\n"
                     "  if (sa <= sb || big != big) { ({ lo++; }); }\n";
    const char *p5 = "  int c1 = __builtin_choose_expr(dyn, 10, 20);\n"
                     "  int c2 = __builtin_types_compatible_p(my_i32_t, int);\n"
                     "  int ov = __builtin_sadd_overflow(1, 2, &c1) + "
                     "__builtin_usubll_overflow(4ULL, 1ULL, &v64);\n"
                     "  int bits = __builtin_parity(3) + __builtin_ffs(4) + "
                     "__builtin_clzll(8ULL) + __builtin_ctzll(8ULL) + "
                     "__builtin_popcountll(7ULL) + __builtin_bswap16(258);\n"
                     "  __builtin_prefetch(vp, 0, 3);\n"
                     "  return c1 + c2 + ov + bits + (int)s64;\n}\n";
    char full_src[3072];
    const char *fp = full_src;
    CDD_SNPRINTF(full_src, sizeof(full_src), "%s%s%s%s%s", p1, p2, p3, p4, p5);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.msvc_ver = 1310;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(fp), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#pragma message(\"warning: check legacy\")") != NULL);
    ASSERT(strstr(out, "__cdd_stmt_fn_0") != NULL);
    ASSERT(strstr(out, "__cdd_anon_") != NULL);
    ASSERT(strstr(out, "#pragma warning") == NULL);
    ASSERT(strstr(out, "__rdtsc()") != NULL);
    ASSERT(strstr(out, "__cpuid(") != NULL);
    ASSERT(strstr(out, "UI64") != NULL);
    ASSERT(strstr(out, "I64") != NULL);
    ASSERT(strstr(out, "cdd_int128_neg") != NULL);
    ASSERT(strstr(out, "cdd_uint128_not") != NULL);
    ASSERT(strstr(out, "cdd_int128_shl") != NULL);
    ASSERT(strstr(out, "cdd_uint128_shr") != NULL);
    free(out);
    out = NULL;

#ifdef CDD_BUILD_TESTS
    {
      int k;
      for (k = 1; k <= 45; k++) {
        cdd_cst_tree_t *ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(fp), &ot));
        g_cdd_alloc_fail = k;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));
      }
    }
#endif
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 3. Strict ISO C89 golden: variadic macro call-site expansion, escape char
        ranges, forward computed gotos, and non-MSVC #warning */
  {
    const char *c89_a = "#warning plain_warn\n"
                        "#define LOGA(fmt, args...) call_log(fmt, ##args)\n"
                        "#define LOGB(fmt, ...) call_log(fmt, __VA_ARGS__)\n"
                        "#define LOGR(...) raw_log(__VA_ARGS__)\n"
                        "struct HasAnonU { union { int ua; }; };\n";
    const char *c89_b =
        "int c89_fn(int ch) {\n"
        "  void *lbl = &&fwd_lbl;\n"
        "  LOGA(\"only\");\n"
        "  LOGA(\"two\", 1);\n"
        "  LOGB(\"one\");\n"
        "  LOGB(\"more\", 2, 3);\n"
        "  LOGR(9);\n"
        "  switch (ch) {\n"
        "    case '\\a' ... '\\b': return 1;\n"
        "    case '\\t' ... '\\n': return 2;\n"
        "    case '\\v' ... '\\r': return 3;\n"
        "    case '\\e': case '\\\\': case '\\'': case '\\\"': case '\\?':\n"
        "    case '\\010' ... '\\011': case '\\z': return 4;\n"
        "    default: break;\n"
        "  }\n"
        "  goto *lbl;\n"
        "fwd_lbl:\n"
        "  return 0;\n"
        "}\n";
    char c89_src[1536];
    const char *cp = c89_src;
    CDD_SNPRINTF(c89_src, sizeof(c89_src), "%s%s", c89_a, c89_b);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(cp), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "/* #warning plain_warn */") != NULL);
    ASSERT(strstr(out, "call_log(\"only\")") != NULL);
    ASSERT(strstr(out, "call_log(\"two\", 1)") != NULL);
    ASSERT(strstr(out, "raw_log(9)") != NULL);
    ASSERT(strstr(out, "_cdd_anon_") != NULL);
    ASSERT(strstr(out, "__cdd_cgoto_dispatch") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 4. Modern MSVC golden */
  {
    const char *mod_src =
        "int mod_fn(char *d, const char *s) {\n"
        "  __builtin_memcpy(d, s, 4);\n"
        "  __builtin_memmove(d, s, 4);\n"
        "  __builtin_memset(d, 0, 4);\n"
        "  if ((int)__builtin_strlen(d) < 0) __builtin_trap();\n"
        "  return (int)__builtin_bswap64(1ULL);\n"
        "}\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(mod_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "memcpy(d, s, 4)") != NULL);
    ASSERT(strstr(out, "__debugbreak") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Unit test test_gnu_builtins_expr_types_complete_coverage.
 * @return Greatest test result.
 */
TEST test_gnu_builtins_expr_types_complete_coverage(void) {
  cdd_cst_tree_t *tc_tree = NULL;
  char *tc_out = NULL;
  cdd_transform_config_t tc_cfg;

  /* 1. Null and contextless entry points for builtins & inline asm */
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(NULL));
  ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(NULL, NULL));
  {
    const char *ctx0_src =
        "int ctx0(int x) {\n"
        "  __asm__(\"yield\");\n"
        "  __asm__(\"\" : : : \"memory\");\n"
        "  return __builtin_ffs(x) + __builtin_constant_p(42) +\n"
        "         __builtin_constant_p(x) + (int)(long)__builtin_alloca(4);\n"
        "}\n";
    struct gnu_standardizer_ctx_t empty_gctx;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ctx0_src), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_asm_ctx(tc_tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&empty_gctx, 0, sizeof(empty_gctx));
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("int k0 = 0;\n"), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS,
              gnu_standardize_builtins_ctx(tc_tree, &empty_gctx));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;
  }

  /* 2a. Inline ASM variants across MSVC_MODERN, ISO_C89, and Default */
  {
    const char *a1 =
        "int asm_all(void) {\n"
        "  unsigned int lo = 0, hi = 0, ea = 0, eb = 0, ec = 0, ed = 0;\n"
        "  asm volatile(\"\" : : : \"memory\");\n"
        "  __asm __volatile__(\"pause\");\n"
        "  __asm__(\"yield\");\n"
        "  asm(\"rep; nop\");\n"
        "  __asm(\"rep;nop\");\n";
    const char *a2 =
        "  __asm__(\"rdtsc\" : \"=a\"(lo), \"=d\"(hi));\n"
        "  { __asm__(\"rdtsc\" : \"=a\"(lo), \"=d\"(hi)) }\n"
        "  __asm__(\"rdtsc\" : \"=a\"(lo));\n"
        "  __asm__(\"rdtsc\");\n"
        "  __asm__(\"cpuid\" : \"=a\"(ea), \"=b\"(eb), \"=c\"(ec), \"=d\"(ed)"
        " : \"a\"(1) : \"cc\");\n";
    const char *a3 = "  __asm__(\"cpuid\" : \"=a\"(ea) : \"a\"(0));\n"
                     "  __asm__(\"cpuid\" : \"=a\"(ea));\n"
                     "  __asm__(\"bswap %0\" : \"+r\"(ea));\n"
                     "  __asm__(\"cli\");\n"
                     "  { __asm__(\"cli\") }\n"
                     "  __asm__ goto(\"cli\" : : : \"memory\" : end_lbl);\n"
                     "  asm();\n"
                     "end_lbl:\n"
                     "  return (int)(lo + hi + ea + eb + ec + ed);\n}\n";
    char asm_buf[2048];
    const char *asm_p = asm_buf;
    CDD_SNPRINTF(asm_buf, sizeof(asm_buf), "%s%s%s", a1, a2, a3);

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(asm_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "_ReadWriteBarrier()") != NULL);
    ASSERT(strstr(tc_out, "_mm_pause()") != NULL);
    ASSERT(strstr(tc_out, "__rdtsc()") != NULL);
    ASSERT(strstr(tc_out, "__cpuid(") != NULL);
    ASSERT(strstr(tc_out, "!defined(_MSC_VER)") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    tc_cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(asm_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "((void)0)") != NULL);
    ASSERT(strstr(tc_out, "defined(__GNUC__)") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(asm_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "((void)0)") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;
  }

  /* 2b. Complete __builtin_* suite on MSVC_MODERN and ISO_C89 */
  {
    const char *b1 =
        "enum { BI_EC = 3 };\n"
        "typedef long bi_long_t;\n"
        "struct BiS { int a; int f; };\n"
        "int bi_fn(int x, unsigned int u, long sl, unsigned long ul,\n"
        "          long long sll, unsigned long long ull, char *d,\n"
        "          const char *s, size_t n) {\n"
        "  int arr[2] = { 1, 2 };\n"
        "  unsigned short u16 = 7;\n"
        "  int r = 0;\n";
    const char *b2 =
        "  r += __builtin_clz(u) + __builtin_clzl(ul) + __builtin_clzll(ull);\n"
        "  r += __builtin_ctz(u) + __builtin_ctzl(ul) + __builtin_ctzll(ull);\n"
        "  r += __builtin_ffs(x) + __builtin_ffsl(sl) + __builtin_ffsll(sll);\n"
        "  r += __builtin_popcount(u) + __builtin_popcountl(ul) +\n"
        "       __builtin_popcountll(ull);\n";
    const char *b3 =
        "  r += __builtin_parity(u) + __builtin_parityl(ul) +\n"
        "       __builtin_parityll(ull);\n"
        "  r += (int)__builtin_bswap16(u16) + (int)__builtin_bswap32(u) +\n"
        "       (int)__builtin_bswap64(ull);\n"
        "  r += __builtin_sadd_overflow(x, 1, &x) +\n"
        "       __builtin_saddl_overflow(sl, 1L, &sl) +\n"
        "       __builtin_saddll_overflow(sll, 1LL, &sll);\n";
    const char *b4 = "  r += __builtin_uadd_overflow(u, 1U, &u) +\n"
                     "       __builtin_uaddl_overflow(ul, 1UL, &ul) +\n"
                     "       __builtin_uaddll_overflow(ull, 1ULL, &ull);\n"
                     "  r += __builtin_ssub_overflow(x, 1, &x) +\n"
                     "       __builtin_ssubl_overflow(sl, 1L, &sl) +\n"
                     "       __builtin_ssubll_overflow(sll, 1LL, &sll);\n";
    const char *b5 = "  r += __builtin_usub_overflow(u, 1U, &u) +\n"
                     "       __builtin_usubl_overflow(ul, 1UL, &ul) +\n"
                     "       __builtin_usubll_overflow(ull, 1ULL, &ull);\n"
                     "  r += __builtin_smul_overflow(x, 2, &x) +\n"
                     "       __builtin_smull_overflow(sl, 2L, &sl) +\n"
                     "       __builtin_smulll_overflow(sll, 2LL, &sll);\n";
    const char *b6 = "  r += __builtin_umul_overflow(u, 2U, &u) +\n"
                     "       __builtin_umull_overflow(ul, 2UL, &ul) +\n"
                     "       __builtin_umulll_overflow(ull, 2ULL, &ull);\n"
                     "  r += __builtin_add_overflow(x, 1, &x) +\n"
                     "       __builtin_sub_overflow(ul, 1UL, &ul) +\n"
                     "       __builtin_mul_overflow(sll, 2LL, &sll) +\n"
                     "       __builtin_add_overflow(ull, 1ULL, &ull);\n";
    const char *b7 =
        "  if (x == -99) __builtin_unreachable();\n"
        "  if (x == -98) __builtin_trap();\n"
        "  __builtin_prefetch(d);\n"
        "  __builtin_prefetch(d, 0, 2);\n"
        "  r += __builtin_constant_p(42) + __builtin_constant_p(x);\n"
        "  r += __builtin_choose_expr(1, arr[0] + 1, arr[1] + 2);\n"
        "  r += __builtin_choose_expr(0, arr[0], arr[1]);\n"
        "  r += __builtin_choose_expr(x, 10, 20);\n";
    const char *b8 =
        "  r += __builtin_choose_expr(0x1, 3, 4) +\n"
        "       __builtin_choose_expr(0b0, 5, 6) +\n"
        "       __builtin_choose_expr(!0 + -1 + sizeof(int) + 'a' + BI_EC,\n"
        "                             7, 8);\n"
        "  r += __builtin_types_compatible_p(int, int) +\n"
        "       __builtin_types_compatible_p(int, long) +\n"
        "       __builtin_types_compatible_p(long, bi_long_t);\n";
    const char *b9 = "  r += (int)__builtin_offsetof(struct BiS, f);\n"
                     "  if (__builtin_alloca(n) != 0) {\n"
                     "    __builtin_memcpy(d, s, 4);\n"
                     "    __builtin_memset(d, 0, 4);\n"
                     "    __builtin_memmove(d, s, 4);\n"
                     "    r += (int)__builtin_strlen(d);\n"
                     "  }\n"
                     "  return r;\n}\n";
    char bi_buf[4096];
    const char *bi_p = bi_buf;
    CDD_SNPRINTF(bi_buf, sizeof(bi_buf), "%s%s%s%s%s%s%s%s%s", b1, b2, b3, b4,
                 b5, b6, b7, b8, b9);

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(bi_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "_alloca") != NULL);
    ASSERT(strstr(tc_out, "__assume(0)") != NULL);
    ASSERT(strstr(tc_out, "__debugbreak()") != NULL);
    ASSERT(strstr(tc_out, "((size_t)&(((struct BiS *)0)->f))") != NULL);
    ASSERT(strstr(tc_out, "__cdd_builtin_smul_overflow") != NULL);
    ASSERT(strstr(tc_out, "__cdd_builtin_umul_overflow") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    tc_cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(bi_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "alloca(n)") != NULL);
    ASSERT(strstr(tc_out, "abort()") != NULL);
    ASSERT(strstr(tc_out, "((void)0)") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;
  }

  /* 3. Expressions: fp/const void* arith, full __int128 ops, Elvis, anon,
        and __alignof on MSVC vs ISO_C89 */
  {
    const char *e1 =
        "struct Anon1 { struct { int a1; }; union { int a2; long a3; }; };\n"
        "struct Anon2 { struct { int b1; }; union { char b2; int b3; }; };\n"
        "int g_al_a = (int)__alignof(int);\n"
        "int g_al_b = (int)__alignof__(long);\n"
        "int expr_all(void (*fp)(void), const void *cvp, const void *cvp2,\n"
        "             int x, int y) {\n";
    const char *e2 = "  __int128 sa = 0, sb = 1, sc = 0;\n"
                     "  unsigned __int128 ua = 2, ub = 1, uc = 0;\n"
                     "  long pdiff;\n"
                     "  int cmp = 0, el1, el2, el3;\n"
                     "  fp = fp + 1; fp = 1 + fp; fp = fp - 1;\n"
                     "  cvp = cvp + 1; cvp = 1 + cvp; cvp = cvp - 1;\n"
                     "  pdiff = (long)(cvp - cvp2);\n";
    const char *e3 = "  fp += 2; fp -= 2; cvp += (1 + 1); cvp -= 2;\n"
                     "  fp++; ++fp; fp--; --fp;\n"
                     "  cvp++; ++cvp; cvp--; --cvp;\n"
                     "  sc = sa + sb; sc = sa - sb; sc = sa * sb;\n"
                     "  sc = sa / sb; sc = sa % sb;\n"
                     "  sc = sa & sb; sc = sa | sb; sc = sa ^ sb;\n"
                     "  sc = sa << 2; sc = sa >> 2;\n";
    const char *e4 = "  uc = ua + ub; uc = ua - ub; uc = ua * ub;\n"
                     "  uc = ua / ub; uc = ua % ub;\n"
                     "  uc = ua & ub; uc = ua | ub; uc = ua ^ ub;\n"
                     "  uc = ua << 2; uc = ua >> 2;\n"
                     "  cmp += (sa == sb); cmp += (sa != sb);\n"
                     "  cmp += (sa < sb); cmp += (sa <= sb);\n"
                     "  cmp += (sa > sb); cmp += (sa >= sb);\n";
    const char *e5 = "  cmp += (ua == ub); cmp += (ua != ub);\n"
                     "  cmp += (ua < ub); cmp += (ua <= ub);\n"
                     "  cmp += (ua > ub); cmp += (ua >= ub);\n"
                     "  sa += sb; sa -= sb; sa *= sb; sa /= sb; sa %= sb;\n"
                     "  sa &= sb; sa |= sb; sa ^= sb; sa <<= 2; sa >>= 2;\n"
                     "  ua += ub; ua -= ub; ua *= ub; ua /= ub; ua %= ub;\n"
                     "  ua &= ub; ua |= ub; ua ^= ub; ua <<= 2; ua >>= 2;\n";
    const char *e6 = "  sc = -sa; sc = ~sa; uc = -ua; uc = ~ua;\n"
                     "  if (sa) { cmp++; }\n"
                     "  if (ua) { cmp++; }\n"
                     "  while (sa) { break; }\n"
                     "  while (sa > sb) { break; }\n"
                     "  el1 = --x ?: y;\n"
                     "  el2 = (x = 1) ?: y;\n"
                     "  el3 = ++x ?: y;\n"
                     "  return cmp + el1 + el2 + el3 + (int)pdiff;\n}\n";
    char ex_buf[3584];
    const char *ex_p = ex_buf;
    CDD_SNPRINTF(ex_buf, sizeof(ex_buf), "%s%s%s%s%s%s", e1, e2, e3, e4, e5,
                 e6);

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    tc_cfg.msvc_ver = 1900;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ex_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "__alignof") != NULL);
    ASSERT(strstr(tc_out, "__cdd_anon_") != NULL);
    ASSERT(strstr(tc_out, "#pragma warning") == NULL);
    ASSERT(strstr(tc_out, "const char *") != NULL);
    ASSERT(strstr(tc_out, "const void *") != NULL);
    ASSERT(strstr(tc_out, "cdd_int128_mod") != NULL);
    ASSERT(strstr(tc_out, "cdd_int128_shr") != NULL);
    ASSERT(strstr(tc_out, "cdd_uint128_mod") != NULL);
    ASSERT(strstr(tc_out, "cdd_uint128_shr") != NULL);
    ASSERT(strstr(tc_out, "__cdd_cond_") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    tc_cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ex_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "_cdd_anon_") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;
  }

  /* 4a. Attributes & #warning across MSVC_LEGACY, ISO_C89, and Default C11 */
  {
    const char *t1 = "#warning \"quoted msg\"\n"
                     "#warning bare_msg\n"
                     "#  warning   spaced_msg   \n"
                     "__attribute__((unused)) int g_lead;\n"
                     "int g_al_def __attribute__((aligned));\n"
                     "int g_al_16 __attribute((aligned(16)));\n"
                     "int g_sec __attribute__((section(\".mysec\"))) = 1;\n"
                     "int g_wk __attribute__((weak)) = 2;\n"
                     "int g_us __attribute__((used)) = 3;\n";
    const char *t2 =
        "void fn_nr(void) __attribute__((noreturn));\n"
        "void fn_nr2(void) __attribute((noreturn));\n"
        "int fn_ni(int a) __attribute__((noinline)) { return a; }\n"
        "static int fn_ai0(void) __attribute__((always_inline)) { return 0; }\n"
        "static inline int fn_ai1(void) __attribute__((always_inline)) {\n"
        "  return 1;\n}\n";
    const char *t3 =
        "static __inline int fn_ai2(void) __attribute__((always_inline)) {\n"
        "  return 2;\n}\n"
        "static __inline__ int fn_ai3(void) __attribute__((always_inline)) {\n"
        "  return 3;\n}\n"
        "int fn_vd(void) __attribute__((visibility(\"default\"))) {\n"
        "  return 1;\n}\n"
        "int fn_vh(void) __attribute__((visibility(\"hidden\"))) {\n"
        "  return 2;\n}\n";
    const char *t4 =
        "int fn_wur(void) __attribute__((warn_unused_result)) { return 3; }\n"
        "void fn_f1(const char *fmt, ...)\n"
        "    __attribute__((format(printf, 1, 2)));\n"
        "void fn_f2(void (*cb)(int), const char *fmt, ...)\n"
        "    __attribute__((format(printf, 2, 3)));\n"
        "void fn_fs(const char *fmt, ...)\n"
        "    __attribute__((format(scanf, 1, 2)));\n"
        "void init_proto(void) __attribute__((constructor));\n"
        "void fini_proto(void) __attribute__((destructor));\n";
    char ty_buf[3072];
    const char *ty_p = ty_buf;
    CDD_SNPRINTF(ty_buf, sizeof(ty_buf), "%s%s%s%s", t1, t2, t3, t4);

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ty_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "#pragma message(\"warning: quoted msg\")") != NULL);
    ASSERT(strstr(tc_out, "#pragma message(\"warning: bare_msg\")") != NULL);
    ASSERT(strstr(tc_out, "__declspec(align(16))") != NULL);
    ASSERT(strstr(tc_out, "__declspec(allocate(\".mysec\"))") != NULL);
    ASSERT(strstr(tc_out, "__declspec(noreturn)") != NULL);
    ASSERT(strstr(tc_out, "__declspec(noinline)") != NULL);
    ASSERT(strstr(tc_out, "__forceinline") != NULL);
    ASSERT(strstr(tc_out, "__declspec(dllexport)") == NULL);
    ASSERT(strstr(tc_out, "_Check_return_") != NULL);
    ASSERT(strstr(tc_out, "_Printf_format_string_") != NULL);
    ASSERT(strstr(tc_out, ".CRT$XCU") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    tc_cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ty_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "/* #warning") != NULL);
    ASSERT(strstr(tc_out, "/* aligned(16) */") != NULL);
    ASSERT(strstr(tc_out, "/* noreturn */") != NULL);
    ASSERT(strstr(tc_out, "/* always_inline */") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ty_p), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "_Alignas(16)") != NULL);
    ASSERT(strstr(tc_out, "_Noreturn") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;
  }

  /* 4b. Binary literals (msvc_ver 1300 vs 1900), C23 typeof (msvc_ver 1940),
         and , ##args variadic macros under target_c89 = 1 */
  {
    const char *bin_src = "unsigned long long b1 = 0B1010'0101ULL;\n"
                          "unsigned long long b2 = 0b11ull;\n"
                          "long long b3 = 0b11ll;\n"
                          "long long b4 = 0B101LL;\n"
                          "int b5 = 0b110;\n";
    const char *tf_src = "int base_v = 7;\n"
                         "typeof(base_v) tv1 = 8;\n"
                         "__typeof__(base_v) tv2 = 9;\n";
    const char *vm_src = "#define VMA(fmt, args...) vm_fn(fmt, ##args)\n"
                         "#define VMB( fmt, rest) vm_fn(fmt, ## rest, 0)\n"
                         "int vm_entry(void) {\n"
                         "  VMA(\"a\");\n"
                         "  VMA(\"b\", 1, 2);\n"
                         "  VMB(\"c\");\n"
                         "  VMB(\"d\", 9);\n"
                         "  return 0;\n}\n";

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    tc_cfg.msvc_ver = 1300;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(bin_src), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "0xa5UI64") != NULL);
    ASSERT(strstr(tc_out, "0x3UI64") != NULL);
    ASSERT(strstr(tc_out, "0x3I64") != NULL);
    ASSERT(strstr(tc_out, "0x5I64") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    tc_cfg.msvc_ver = 1900;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(bin_src), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "0xa5ULL") != NULL);
    ASSERT(strstr(tc_out, "0x3ull") != NULL);
    ASSERT(strstr(tc_out, "0x3ll") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    tc_cfg.msvc_ver = 1940;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(tf_src), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "typeof(base_v)") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;

    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    tc_cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(vm_src), &tc_tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tc_tree, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tc_tree, &tc_out));
    ASSERT(strstr(tc_out, "vm_fn(\"a\")") != NULL);
    ASSERT(strstr(tc_out, "vm_fn(\"b\", 1, 2)") != NULL);
    ASSERT(strstr(tc_out, "vm_fn(\"c\", 0)") != NULL);
    ASSERT(strstr(tc_out, "vm_fn(\"d\", 9, 0)") != NULL);
    free(tc_out);
    tc_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tc_tree));
    tc_tree = NULL;
  }

  /* 5. OOM / fault-injection sweeps across builtins, exprs, and types */
#ifdef CDD_BUILD_TESTS
  {
    const char *oom_bi1 = "struct OS { int f; };\n"
                          "int obi(int x, unsigned int u, char *p) {\n"
                          "  unsigned int lo = 0, hi = 0;\n"
                          "  __asm__ volatile(\"\" : : : \"memory\");\n"
                          "  __asm__(\"pause\");\n"
                          "  __asm__(\"rdtsc\" : \"=a\"(lo), \"=d\"(hi));\n"
                          "  __asm__(\"cpuid\" : \"=a\"(lo) : \"a\"(0));\n"
                          "  __asm__(\"bswap %0\" : \"+r\"(u));\n"
                          "  __asm__(\"cli\");\n";
    const char *oom_bi2 =
        "  if (x < -9) { __builtin_unreachable(); __builtin_trap(); }\n"
        "  __builtin_prefetch(p);\n"
        "  return __builtin_smul_overflow(x, 2, &x) +\n"
        "         __builtin_add_overflow(x, 1, &x) +\n"
        "         __builtin_choose_expr(1, 3, 4) +\n"
        "         __builtin_constant_p(x) +\n"
        "         __builtin_types_compatible_p(int, int) +\n"
        "         (int)__builtin_offsetof(struct OS, f) +\n"
        "         (int)(long)__builtin_alloca(4);\n}\n";
    const char *oom_ex = "struct OAnon { union { int u; }; };\n"
                         "int oex(void *vp, int x) {\n"
                         "  __int128 sa = 0, sb = 1;\n"
                         "  int r = (--x) ?: 2;\n"
                         "  vp++; ++vp; vp += 1; vp = vp + 1;\n"
                         "  sa += sb; sa = -sb; sa = sa + sb;\n"
                         "  return r + (int)__alignof__(int);\n}\n";
    const char *oom_ty1 =
        "#warning \"oom_w\"\n"
        "#define OVM(f, args...) ofn(f, ##args)\n"
        "int g_ov = 0b101ULL;\n"
        "int g_oa __attribute__((aligned(16)));\n"
        "int g_os __attribute__((section(\".s\"))) = 1;\n"
        "void o_nr(void) __attribute__((noreturn));\n"
        "int o_ni(void) __attribute__((noinline)) { return 0; }\n"
        "static inline int o_ai(void) __attribute__((always_inline)) {\n"
        "  return 1;\n}\n";
    const char *oom_ty2a =
        "#define OVM2(f, args...) printf(f, ##args)\r\n"
        "int o_vd(void) __attribute__((visibility(\"default\"))) {\n"
        "  return 2;\n}\n"
        "int o_wk __attribute__((weak)) = 0;\n"
        "int o_mx __attribute__((mode(XX))) = 0;\n"
        "int o_wr(void) __attribute__((warn_unused_result)) { return 1; }\n"
        "void o_fm(const char *p, ...) __attribute__((format(printf, 1, 2)));\n"
        "void o_ip(void) __attribute__((constructor));\n";
    const char *oom_ty2b =
        "__int128 o_bigb = "
        "0b10000000000000000000000000000000000000000000000000000000000000001;\n"
        "int o_b64 = 0b100000000000000000000000000000000LL;\n"
        "int o_arr[4]; typeof(o_arr) o_arr2;\n"
        "int o_m(void) { while (o_bigb < 0) {} OVM(\"a\", 1); "
        "return __builtin_choose_expr(0b1, 1, 2); }\n";
    char oom_bi_buf[1024];
    char oom_ty_buf[1536];
    const char *oom_cases[4];
    int oom_c89[4];
    size_t ci;
    int fi;

    CDD_SNPRINTF(oom_bi_buf, sizeof(oom_bi_buf), "%s%s", oom_bi1, oom_bi2);
    CDD_SNPRINTF(oom_ty_buf, sizeof(oom_ty_buf), "%s%s%s", oom_ty1, oom_ty2a,
                 oom_ty2b);
    oom_cases[0] = oom_bi_buf;
    oom_c89[0] = 0;
    oom_cases[1] = oom_ex;
    oom_c89[1] = 0;
    oom_cases[2] = oom_ty_buf;
    oom_c89[2] = 0;
    oom_cases[3] = oom_ty_buf;
    oom_c89[3] = 1;

    for (ci = 0; ci < 4; ci++) {
      memset(&tc_cfg, 0, sizeof(tc_cfg));
      if (oom_c89[ci]) {
        tc_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
        tc_cfg.target_c89 = 1;
      } else {
        tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
        tc_cfg.msvc_ver = 1300;
      }
      for (fi = 1; fi <= 30; fi++) {
        cdd_cst_tree_t *ot = NULL;

        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_gnu_alloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_gnu_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));

        ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_gnu_replace_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));

        ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_gnu_bld_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_gnu_bld_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));

        ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_cdd_alloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));

        ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_cdd_strdup_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_cdd_strdup_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));

        ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_cdd_cst_alloc_token_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_cdd_cst_alloc_token_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));

        ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_cdd_cst_realloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_cdd_cst_realloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));

        ot = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(oom_cases[ci]), &ot));
        g_cdd_cst_alloc_node_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(ot, &tc_cfg);
        g_cdd_cst_alloc_node_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(ot));
      }
    }
  }
#endif

  /* Focused edge cases and micro-OOM sweeps for builtins, expr, and types */
  {
    char long_asm[512];
    char pad_a[270];
    const char *micro_cases[] = {
        "void f(int n, int *p) { __builtin_unreachable( /* c */  ); "
        "__asm__(\"cli\"); __builtin_alloca(n); "
        "__builtin_add_overflow(1, 2, p); }\n",
        "void f(__int128 a, __int128 b) { __int128 c = ~a; "
        "for (; (~a), (a + b), 0; ) {} }\n",
        "const char *g_esc = \"\\e\"; "
        "__inline__ int f_ai(void) __attribute__((always_inline, deprecated)) "
        "{ return 0; }\n",
        "#define MV(f, a...) fn(f, ##a)\nvoid h(void) { MV(1, 2); }\n",
        "void f_vptr(void **pp, void *arr[2]) { "
        "*pp += (__extension__ 4); (__extension__ arr[0]) += 2; "
        "if ((*pp += 1)) {} }\n",
        "__attribute__((aligned(8))) int g_lead_al;\n"
        "void f_p_attr(int x __attribute__((unused)));\n"
        "int g_70 "
        "__attribute__((__custom_attribute_name_that_definitely_exceeds_sixty_"
        "four_characters_limit__));\n"
        "__attribute__((format(printf, 1, 2))) int g_fmt_lead;\n",
        "void f_fmt_hi(const char *s) __attribute__((format(printf, 5, 6)));\n"
        "void f_fmt_w(const char *s, ...) "
        "__attribute__((format(printf, 00000000000000001, 2)));\n"
        "int g_ctor_var __attribute__((constructor));\n"
        "int g_b_sfx = 0b1010uuuuuuuuuuuuuuuuuu;\n"
        "extern int ga_e, gb_e; int g_elv_top = (ga_e + gb_e) ?: 3;\n"
        "void f_elv_nest(int a, int b) { for (; (a + b) ?: 0; ) {} "
        "if ((__auto_type x = 1)) {} }\n",
        "_Pragma(\"pack 1\") struct PkMicro { char a; int b; } "
        "_Pragma(\"pack 0\");\n"};
    size_t mi;
    int fi;
    cdd_cst_tree_t *mt = NULL;

    memset(pad_a, 'x', 262);
    pad_a[262] = '\0';
    CDD_SNPRINTF(long_asm, sizeof(long_asm),
                 "void f(void) { __asm__ goto (\"%s\" : : : : lbl); lbl: ; }\n",
                 pad_a);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(long_asm), &mt));
    memset(&tc_cfg, 0, sizeof(tc_cfg));
    tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(mt, &tc_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

    /* Direct gnu_standardize_builtins for 0b1, empty choose_expr arg, wiped tok
     */
    mt = NULL;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "int x = __builtin_choose_expr(0 + 1, 2 + 3, 4) + "
                          "__builtin_choose_expr(0b1, 1, 2) + "
                          "__builtin_choose_expr(, 3, 4);\n"),
                      &mt));
    mt->base_tokens->tokens[6].length = 0;
    mt->base_tokens->tokens[10].length = 0;
    ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins(mt));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

    /* Empty root with unclosed call, unclosed struct {, and msvc_ver=1940 OOM
     */
    {
      cdd_cst_tree_t empty_tr;
      cdd_cst_node_t dummy_root;
      struct gnu_standardizer_ctx_t empty_gctx;
      cdd_transform_config_t iso_c89_cfg;
      memset(&empty_tr, 0, sizeof(empty_tr));
      memset(&dummy_root, 0, sizeof(dummy_root));
      memset(&empty_gctx, 0, sizeof(empty_gctx));
      memset(&iso_c89_cfg, 0, sizeof(iso_c89_cfg));
      iso_c89_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      iso_c89_cfg.target_c89 = 1;
      empty_tr.root = &dummy_root;
      empty_gctx.tree = &empty_tr;
      empty_gctx.config = &iso_c89_cfg;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_lexer_tokenize(az_span_create_from_str(
                                 "struct { int a; __builtin_add_overflow(1"),
                             &empty_tr.base_tokens));
      g_cdd_last_alloc_err =
          gnu_standardize_builtins_ctx(&empty_tr, &empty_gctx);
      g_cdd_last_alloc_err = gnu_standardize_expr_ctx(&empty_tr, &empty_gctx);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_lexer_free_token_list(empty_tr.base_tokens));

      mt = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str("__typeof__(int) y;\n"), &mt));
      memset(&tc_cfg, 0, sizeof(tc_cfg));
      tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      tc_cfg.msvc_ver = 1940;
      g_gnu_replace_fail = 1;
      g_cdd_last_alloc_err = cdd_transform_gnu(mt, &tc_cfg);
      g_gnu_replace_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

      mt = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str("void f(__int128 a, __int128 b) { "
                                            "a = a + (0 + b); }\n"),
                    &mt));
      mt->base_tokens->tokens[16].length = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(mt, &tc_cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));
    }

    for (mi = 0; mi < sizeof(micro_cases) / sizeof(micro_cases[0]); mi++) {
      memset(&tc_cfg, 0, sizeof(tc_cfg));
      if (mi == 3) {
        tc_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
        tc_cfg.target_c89 = 1;
      } else {
        tc_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
        tc_cfg.msvc_ver = 1300;
      }
      mt = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(micro_cases[mi]), &mt));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(mt, &tc_cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

#ifdef CDD_BUILD_TESTS
      for (fi = 1; fi <= 25; fi++) {
        mt = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(micro_cases[mi]), &mt));
        g_gnu_replace_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(mt, &tc_cfg);
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

        mt = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(micro_cases[mi]), &mt));
        g_gnu_malloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(mt, &tc_cfg);
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

        mt = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(micro_cases[mi]), &mt));
        g_cdd_alloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(mt, &tc_cfg);
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

        mt = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(micro_cases[mi]), &mt));
        g_cdd_cst_alloc_token_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(mt, &tc_cfg);
        g_cdd_cst_alloc_token_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));

        mt = NULL;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(micro_cases[mi]), &mt));
        g_cdd_cst_realloc_fail = fi;
        g_cdd_last_alloc_err = cdd_transform_gnu(mt, &tc_cfg);
        g_cdd_cst_realloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(mt));
      }
#endif
    }
  }

  PASS();
}

/**
 * @brief Covers braceless `if`/`else`/`while`/`for`/`case` statement
 * expressions (with loop `break`/`continue`, `else if (({ ... }))`, and
 * discarded value), Elvis RHS pointer/array type inference & `case`/`else`
 * wrapping, `__builtin_cpu_supports`, and non-nested block macro headers.
 *
 * @return Greatest test result.
 */
TEST test_gnu_unroll_elvis_and_braceless_branches(void) {
  static const char *const k_lines[] = {
      "void do_void(void) {}\n",
      "int run_all(int c, const char *p_str) {\n",
      "  char arr_fb[4];\n",
      "  const char *r = 0;\n",
      "  int x = 0;\n",
      "  { int tag CUSTOM_FOR(x = 0; x < 1) { x++; } }\n",
      "  { (1 + int)x = 1; }\n",
      "  if ((x < c)) x = 1;\n",
      "  x += __builtin_cpu_supports(\"avx2\");\n",
      "  r = ext_unk_s(c) ?: \"lit\";\n",
      "  r = ext_unk_p(c) ?: p_str;\n",
      "  r = ext_unk_a(c) ?: arr_fb;\n",
      "  switch (c) {\n",
      "  case 1: r = ext_unk_c(c) ?: \"c1\"; break;\n",
      "  case 2: x = ({ int v2 = 2; v2; }); break;\n",
      "  default: ({ do_void(); }); break;\n",
      "  }\n",
      "  if (c > 9) r = p_str;\n",
      "  else r = ext_unk_e(c) ?: \"el\";\n",
      "  if (c == 1) ({ int d1 = 3; d1 + 1; });\n",
      "  else ({ for (; c < 0; ) { break; } do_void(); });\n",
      "  while (c > 100) ({ if (c == 101) break; c--; });\n",
      "  while (c > 200) x = ({ int wv = 1; wv; });\n",
      "  for (; c > 300; c--) x = ({ int fv = 2; fv; });\n",
      "  for (; c > 400; c--) ({ do_void(); });\n",
      "  if (c == 2) {\n",
      "    x = 2;\n",
      "  } else if (c == 3)\n",
      "    x = ({ int e3 = 3; e3; }) + ({ int e3b = 1; e3b; });\n",
      "  else if (({ int ch = (c == 4); ch; }) && (c == 4)) {\n",
      "    if (c) { x = 4; }\n",
      "  } else if (({ int ch2 = (c == 5); ch2; }))\n",
      "    x = 5;\n",
      "  else\n",
      "    ({ if (c < 0) return 0; });\n",
      "  ({ int disc = 7; disc; });\n",
      "  return x + (r != 0);\n",
      "}\n"};
  char src[2560];
  size_t li;
  size_t pos = 0;
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  for (li = 0; li < sizeof(k_lines) / sizeof(k_lines[0]); li++) {
    size_t ll = strlen(k_lines[li]);
    memcpy(src + pos, k_lines[li], ll);
    pos += ll;
  }
  src[pos] = '\0';

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  ASSERT(strstr(out, "const char * __cdd_cond_") != NULL);
  ASSERT(strstr(out, "if (d1 + 1) {}") != NULL);
  ASSERT(strstr(out, "if (disc) {}") != NULL);
  ASSERT(strstr(out, "((void)__cdd_stmt_expr_") == NULL);
  free(out);

  /* Malformed/unterminated statement-expression sub-statement edge cases */
  {
    static const char *const k_edges[] = {
        "void f(int c) { if (1) {} else x = ({ int a = 1; a; }) }\n",
        "void f(int c) { if (1) {} else x = (({ int a = 1; a; })) }\n",
        "void f(int c) { if (1) {} else if (({ int a = 1; a; })) x = (1) }\n",
        "void f(int c) { (if (1) {} else if (({ int a = 1; a; })) x = 1) }\n",
        ("void f(int c) { if (1) {} else if (({ int a = 1; a; })) { x = 1; } "
         "else x = ({ int b = 2; b; }); }\n")};
    size_t ei;
    for (ei = 0; ei < sizeof(k_edges) / sizeof(k_edges[0]); ei++) {
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_edges[ei]), &tree));
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    }
  }

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 1800; fk++) {
      cdd_c_error_t grc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      grc = cdd_transform_gnu(tree, &cfg);
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (grc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 1200; fk++) {
      cdd_c_error_t grc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      g_cdd_alloc_fail = fk;
      grc = cdd_transform_gnu(tree, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (grc == CDD_C_SUCCESS)
        break;
    }
    /* Targeted micro fault-injection sweeps for cpu_supports, elvis, braceless
     */
    {
      static const char *const k_micro[] = {
          "int f(void) { return __builtin_cpu_supports(\"sse2\"); }\n",
          "const char *f(const char *p) { return ext_fn(1) ?: p; }\n",
          "void f(int c) { if (c) ({ 1 + 2; }); }\n"};
      size_t mi;
      cdd_c_error_t grc;
      for (mi = 0; mi < 3; mi++) {
        for (fk = 1; fk <= 600; fk++) {
          int rem_s;
          tree = NULL;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro[mi]), &tree));
          CDD_STEP_FAIL_BEGIN(fk);
          grc = cdd_transform_gnu(tree, &cfg);
          rem_s = g_cdd_step_fail;
          CDD_STEP_FAIL_BEGIN(0);
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          if (grc == CDD_C_SUCCESS && rem_s > 0)
            break;
        }
        for (fk = 1; fk <= 160; fk++) {
          tree = NULL;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro[mi]), &tree));
          g_cdd_alloc_fail = fk;
          grc = cdd_transform_gnu(tree, &cfg);
          g_cdd_alloc_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          if (grc == CDD_C_SUCCESS)
            break;
        }
        for (fk = 1; fk <= 10; fk++) {
          tree = NULL;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro[mi]), &tree));
          g_gnu_find_fail = fk;
          grc = cdd_transform_gnu(tree, &cfg);
          g_gnu_find_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          if (grc == CDD_C_SUCCESS)
            break;
        }
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Covers remaining GNU standardizer branches across `\e` escapes,
 * `for(;;)` nested-fn disambiguation, empty `{}` contexts, cast-as-lvalue
 * prefixes, Elvis `else` wrapping, `void` return forms, `_Pragma` / BSD
 * attributes / `aligned(sizeof(...))`, and `else if (({ ... }))` unrolling.
 *
 * @return Greatest test result.
 */
TEST test_gnu_zero_patch_branch_completion(void) {
  static const char *const k_snips[] = {
      /* 1. gnu_standardizer.c L140 `for (;;)` without `=` & cleanup top-level
            `break;` with `num_ctrl == 0` */
      "void cln_fn(int *p) { (void)p; }\n"
      "void outer_for_inf(void) {\n"
      "  __attribute__((cleanup(cln_fn))) int cx = 0;\n"
      "  for (;;) { break; }\n"
      "  if (cx) break;\n"
      "}\n",
      /* 2. gnu_standardizer_ranges.c empty `{}` after `else`, `}`, `do`, 2-char
            struct tag, `(x) {}` at token 0, and unbalanced `) {}` */
      "(x) {}\n", "void ) {}\n",
      "struct S2 {};\n"
      "void range_empty_ctx(int c) {\n"
      "  if (c) {} else {}\n"
      "  { {} }\n"
      "  do {} while (0);\n"
      "}\n",
      /* 3. gnu_standardizer_expr.c cast-as-lvalue prefixes, Elvis with child
            block before `else` and non-semi tail, void return variants, and
            `void *` `+` then `-` */
      "typedef int _my_i_t;\n"
      "int ext_i(void);\n"
      "void v_helper(void) {}\n"
      "void *v_ptr_fn(void) { return (void *)0; }\n"
      "struct RBox { int v; } rbox_fn(void) { struct RBox r = {0}; return r; "
      "}\n",
      "typedef int _my_i_t;\n"
      "int ext_i(void);\n"
      "void v_helper(void) {}\n"
      "void (paren_void_fn)(int c) {\n"
      "  int x = 0;\n"
      "  int *p = &x, *q = &x, *r = &x;\n"
      "  void *vp = &x;\n"
      "  if (c) {} (int *)p = q;\n"
      "lbl: (_my_i_t *)p = q;\n"
      "  x = 1, (int *)p = q;\n"
      "  r = (int *)p = q;\n"
      "  if ((1 + 2)x == 0) {}\n"
      "  if (c) { x = 1; } else p = ext_i() ?: q;\n"
      "  if (ext_i() ?: 1) { x = 2; }\n"
      "  vp = vp + 4 - 2;\n"
      "  if (r && vp) return (v_helper());\n"
      "}\n",
      "void ret_eof(void) { return v_helper()",
      "void knr_like() { return; }\n"
      "(bad_fn)(void) { return 1; }\n",
      /* 4. gnu_standardizer_types.c `aligned(...)`, `_Pragma`, `__packed`,
            `__aligned`, `__dead2`, `\e` escapes */
      "__packed int g_pack_tok0;\n"
      "_Pragma(\"comment(user, \\\"a\\\\b\\\")\")\n"
      "_Pragma(\"pack()\")\n"
      "_Pragma(\"pack 1\")\n"
      "_Pragma(\"pack 0\")\n"
      "__attribute__((aligned(12345678901234567890123456789012345))) int "
      "a_big;\n"
      "__attribute__((aligned(sizeof))) int a_sz1;\n"
      "__attribute__((aligned(sizeof[2]))) int a_sz2;\n",
      "__attribute__((aligned(sizeof(struct "
      "VeryLongStructTypeNameExceedingSixtyFourBytesInBufferCapacityTest)))) "
      "int a_sz_long;\n"
      "__attribute__((aligned(MY_ALIGN_A + MY_ALIGN_B + MY_ALIGN_C + "
      "MY_ALIGN_D + MY_ALIGN_E + MY_ALIGN_F + MY_ALIGN_G))) int a_dyn_long;\n"
      "struct A0 { int x; } __aligned(0);\n"
      "void die_c89(void) __dead2;\n"
      "const char *ge = \"\\\\e\\e[31m\\x1b\";\n"
      "char gec = '\\e';\n",
      "struct PackEof { int x; } __packed", "struct Pack6 { int x; } PACKED;",
      "struct PackNo8 { int x; } notpack8;",
      "struct PackNo6 { int x; } notpk6;", "struct AlEof1 { int x; } __aligned",
      "struct AlEof2 { int x; } __aligned 4;",
      "struct AlEof3 { int x; } __aligned((16)", "__attribute__((aligned((16",
      "_Pragma", "_Pragma(", "_Pragma(123)", "_Pragma(\"hi\" extra)",
      /* 5. gnu_standardizer_unroll.c token-0 `({ ... })`, braceless no-semi,
            `[0] = ({ ... })`, `else if (({ ... }))` chains, post-`}` `({ })` */
      "({ 1; });\n", "({ 1; })",
      "void unroll_edges(int c, int *arr) {\n"
      "  if (c) ({ 1 });\n"
      "  if (({ int _h = c; { int _b = 1; _h += _b; } _h; })) arr[0] = 1;\n"
      "  arr[0] = ({ int _v = 2; _v; });\n"
      "  if (c) arr[0] = (1) + ({ int _w = 3; _w; });\n"
      "  if (c == 0) {\n"
      "    arr[0] = 0;\n"
      "  } else if (({ int _e1 = c; _e1 > 0; }))\n"
      "    arr[0] = (1 + arr[0]);\n"
      "  else if ((c < -1)) {\n"
      "    { arr[0] = 2; }\n"
      "  } else\n"
      "    arr[0] = 3;\n"
      "  if (c == 9) {} else ({ arr[0] = 4; });\n"
      "  { { arr[0] = 5; } ({ int _af = 6; _af; }); }\n"
      "}\n",
      "void unroll_trunc1(int c) { if (0) {} else if (({ int x = c; x; }) }",
      "void unroll_trunc2(int c) { if (0) {} else if (({ int x = c; x; })) { { "
      "int a = 1; } } }",
      "void unroll_trunc3(int c) { if (0) {} else if (({ int x = c; x; })) y = "
      "1 }",
      "void unroll_trunc4(int c) { if (0) {} else if (({ int x = c; x; })) }",
      "void unroll_trunc5(int c) { if (0) {} else if (({ int x = c; x; })) ) ; "
      "}",
      "void unroll_trunc6(int c) { if (c) y = ({ int x = c; x; }) }",
      "void unroll_trunc7(int c) { if (c) (y = ({ int x = c; x; })) }",
      "void unroll_trunc8(int c) { if (0) {} else if (({ int x = c; x; })) y = "
      "1; else if }",
      "void unroll_trunc9(int c) { if (0) {} else if (({ int x = c; x; })) y = "
      "1; else if ( }",
      "void unroll_trunc10(int c) { if (0) {} else if (({ int x = c; x; })) { "
      "y = 1; } else }",
      "__packed struct LeadPack0 { char a; };\n", "int __aligned",
      "int _Pragma;\n_Pragma(\"/* \\\" \\\\ \\t */\")\n",
      "int g_al1 __attribute__((aligned(ALIGNO)));\n"
      "int g_al2 __attribute__((aligned(sizeof(int) * 2)));\n"
      "int g_al3 __attribute__((aligned(sizeof(struct "
      "very_long_struct_tag_name_exceeding_sixty_four_bytes_limit_here))));\n"
      "int g_al4 __aligned(sizeof(size_t));\n"
      "int g_al5 __aligned(sizeof(double));\n",
      "struct { int x; } *ret_anon_ptr_fn(void) { return 0; }\n"
      "void g_vfn(void);\n"
      "void noexcept fn_noex_pre(void) { return g_vfn(); }\n"
      "void f_ret_unterm(void) { return g_vfn()) }\n",
      "int ext_elv_fn(void);\n"
      "void expr_and_ranges_edges(char *p, char *q, int c) {\n"
      "  { int a = 1; (void)a; } {}\n"
      "  ((char *)p = q);\n"
      "  (char * __unused)p = q;\n"
      "  (char * _Pragma(\"pack()\"))p = q;\n"
      "  (__extension__ char *)p = q;\n"
      "  if (c) { c = 1; } else c = ext_elv_fn() ?: 2;\n"
      "  switch (c) { case 1: c = ~0 + noexcept + (ext_elv_fn() ?: 2); break; "
      "}\n"
      "}\n",
      "void unroll_more_edges1(int c, int *arr) {\n"
      "  if (noexcept) c = ({ 1; });\n"
      "  if (sizeof(struct { int a; })) c = ({ 1; });\n"
      "  (void)0, c = ({ 2; });\n"
      "  struct { int a; } (*fp)(void) = ({ (void *)0; });\n"
      "  if (c) c = ({ 1; }) + arr[0];\n"
      "  if (c) c = ({ 1; }) + 0 { int z_sbd = 1; (void)z_sbd; }\n"
      "  (void)fp;\n"
      "}\n",
      "void unroll_more_edges2(int c) {\n"
      "  int k;\n"
      "  if (c) for (k = ({ 0; }); k < 1; k++) { int z = 1; (void)z; }\n"
      "  if (0) {} else if (({ 1; })) for (k = 0; k < 1; k++) { int w = 1; "
      "(void)w; }\n"
      "  { ({ 1; }); ({ 2; }); { int q = 0; (void)q; } ({ 3; }); lbl_u: ({ 4; "
      "}); }\n"
      "}\n",
      "void unroll_lone_break(void) { break; }\n"};
  size_t si, mi;
  {
    cdd_cst_tree_t *t_null = NULL;
    cdd_transform_config_t cfg_vla_fb;
    size_t saved_u, trim_u;
    if (cdd_cst_parse(az_span_create_from_str(
                          "void f(int n) { while (1) { int a[n]; break; } }\n"),
                      &t_null) == CDD_C_SUCCESS &&
        t_null) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(t_null, NULL));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(t_null));
    }
    memset(&cfg_vla_fb, 0, sizeof(cfg_vla_fb));
    cfg_vla_fb.fallback_vla_to_malloc = 1;
    t_null = NULL;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "void f(int n) { while (1) { int a[n]; break; } }\n"
                          "void f2(int n) { int outer_v[n]; { return; } }\n"),
                      &t_null));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(t_null, &cfg_vla_fb));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(t_null));

    /* GCC-16 branch completion: aligned(sizeof(void*)) on non-MSVC, >256-char
       `_Pragma`, `_mm_pause`/`((void)0)` inside `({ ... })`, loop/switch/
       continue inside `({ ... });`, top-level `)`/`(x)` before `({ ... });`,
       and `for`/`MACR5` braceless `({ ... })` headers */
    {
      char long_prag[360];
      size_t pk;
      static const char *const k_gcc_br[] = {
          "struct AlP { int x; } __attribute__((aligned(sizeof(void *))));\n",
          "void fp(void) { ({ __asm__ __volatile__(\"pause\"); }); "
          "({ __asm__ __volatile__(\"\" : : : \"memory\"); }); }\n",
          "void fl(int c) {\n"
          "  int x = 0;\n"
          "  if (c) ({ while (0) { break; } });\n"
          "  if (c) ({ do { break; } while (0); });\n"
          "  if (c) ({ switch (c) { default: break; } });\n"
          "  while (c) if (c) ({ continue; });\n"
          "  for (; c; ) ({ c = 0; });\n"
          "  MACR5(1) ({ c = 0; });\n"
          "  foo(1) ({ c = 0; });\n"
          "  for (; c; ) x = ({ 1; });\n"
          "  MACR5(1) x = ({ 1; });\n"
          "  foo(1) x = ({ 1; });\n"
          "  (void)x;\n"
          "}\n",
          "_Pragma(\"GCC diagnostic push\")\n"
          "_Pragma(\"clang diagnostic pop\")\n"
          "_Pragma(\"G\")\n"
          "_Pragma(\"GCCX\")\n"
          "_Pragma(\"clangX\")\n",
          "#define GN_MAC(v) (v)\n"
          "void *fn_nest_and_lbl(int c) {\n"
          "#pragma p\n"
          "  {}\n"
          "  if GN_MAC(c) { c = 1; }\n"
          "  switch (c) { case GN_MAC(1): { c = 2; break; } }\n"
          "  if (c == 77) return &&unseen_ret;\n"
          "  {\n"
          "    void *p = &&lbl;\n"
          "    void *qp = (&&unseen_paren);\n"
          "    void *q = (c ? &&unseen1 : &&unseen2);\n"
          "    int r = (1 && lbl) || ((c) && lbl) || (c && lbl);\n"
          "    (void)qp; (void)q; (void)r;\n"
          "  lbl:\n"
          "    if (c > 9) goto *p;\n"
          "  }\n"
          "  return 0;\n"
          "}\n",
          ") ({ int a = 1; a; });\n",
          "(c) ({ int a = 1; a; });\n",
          "int UNDECL_ELV(int);\n"
          "void f_elvis_and_amp(int *p) {\n"
          "  static double sx = UNDECL_ELV_NO_DECL(1) ?: 2.0;\n"
          "  double dx = UNDECL_ELV_NO_DECL(1) ?: 2.0;\n"
          "  int *vp = &*p + ({ int z = 0; z; });\n"
          "  int y = 1 |+2 + ({ int z = 1; z; });\n"
          "  if (sx > 0.0 || dx > 0.0 || y > 0 || vp != 0) y = 0;\n"
          "}\n"};
      size_t gi, gm;
      memcpy(long_prag, "_Pragma(\"", 9);
      for (pk = 0; pk < 270; pk++)
        long_prag[9 + pk] = 'p';
      memcpy(long_prag + 279, "\")\nint gp_x;\n", 14);
      long_prag[292] = '\0';
      for (gm = 0; gm < 3; gm++) {
        cdd_transform_config_t gcfg;
        cdd_cst_tree_t *gt = NULL;
        memset(&gcfg, 0, sizeof(gcfg));
        gcfg.target_profile = (gm == 0)
                                  ? CDD_TARGET_PROFILE_MSVC_LEGACY
                                  : (gm == 1 ? CDD_TARGET_PROFILE_WATCOM
                                             : CDD_TARGET_PROFILE_ISO_C99);
        gcfg.target_c89 = 1;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(long_prag), &gt));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(gt, &gcfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(gt));
        for (gi = 0; gi < sizeof(k_gcc_br) / sizeof(k_gcc_br[0]); gi++) {
          gt = NULL;
          if (cdd_cst_parse(az_span_create_from_str(k_gcc_br[gi]), &gt) ==
                  CDD_C_SUCCESS &&
              gt) {
            ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(gt, &gcfg));
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(gt));
          }
        }
      }
    }

    /* Trim inside second `else if (` to cover `sk < total` on `ipd > 0` */
    t_null = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str(
                      "void f(int c) { if (0) {} else if (({ int x = c; x; })) "
                      "c = 1; else if (c > 0) c = 2; }"),
                  &t_null));
    saved_u = t_null->base_tokens->size;
    for (trim_u = 1; trim_u <= 10 && trim_u < saved_u; trim_u++) {
      cdd_cst_tree_t *tu2 = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str(
                  "void f(int c) { if (0) {} else if (({ int x = c; x; })) "
                  "c = 1; else if (c > 0) c = 2; }"),
              &tu2));
      tu2->base_tokens->size = saved_u - trim_u;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tu2, &cfg_vla_fb));
      tu2->base_tokens->size = saved_u;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tu2));
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(t_null));

    /* SunPro `_Pragma("pack 1")` / `_Pragma("pack 0")` under ISO_C11 (with
       post-`;` `#pragma pack(pop)` movement, non-pack `_Pragma` preservation,
       `#pragma unroll` preservation, non-`;` follower, and EOF `pack 0`) */
    {
      cdd_transform_config_t iso_c11_cfg;
      cdd_cst_tree_t *tpk = NULL;
      char *pk_out = NULL;
      const char *pk_semi = NULL;
      const char *pk_pop = NULL;
      memset(&iso_c11_cfg, 0, sizeof(iso_c11_cfg));
      iso_c11_cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "#pragma unroll\n"
                        "_Pragma(\"once\")\n"
                        "_Pragma(\"pack 1\") struct Blk2P { char a; int b; } "
                        "_Pragma(\"pack 0\");\n"
                        "_Pragma(\"pack 1\")\nstruct Blk2N { char a; };\n"
                        "_Pragma(\"pack 0\")\nint g_after_pk;\n"),
                    &tpk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tpk, &iso_c11_cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tpk, &pk_out));
      ASSERT(strstr(pk_out, "#pragma unroll") != NULL);
      ASSERT(strstr(pk_out, "_Pragma(\"once\")") != NULL);
      ASSERT(strstr(pk_out, "#pragma pack(push, 1)") != NULL);
      pk_semi = strstr(pk_out, "int b; }");
      pk_pop = strstr(pk_out, "#pragma pack(pop)");
      ASSERT(pk_semi != NULL);
      ASSERT(pk_pop != NULL);
      ASSERT(strchr(pk_semi, ';') != NULL);
      ASSERT(strchr(pk_semi, ';') < pk_pop);
      free(pk_out);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tpk));

      tpk = NULL;
      pk_out = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str("_Pragma(\"pack 0\")"), &tpk));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tpk, &iso_c11_cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tpk, &pk_out));
      ASSERT(strstr(pk_out, "#pragma pack(pop)") != NULL);
      free(pk_out);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tpk));
    }
  }
  for (mi = 0; mi < 5; mi++) {
    cdd_transform_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    if (mi == 0) {
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
      cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    } else if (mi == 1) {
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      cfg.target_c89 = 1;
    } else if (mi == 2) {
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.target_c89 = 1;
    } else if (mi == 3) {
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.target_c99 = 1;
    } else {
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    }
    for (si = 0; si < sizeof(k_snips) / sizeof(k_snips[0]); si++) {
      cdd_cst_tree_t *tree = NULL;
      if (cdd_cst_parse(az_span_create_from_str(k_snips[si]), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        cdd_c_error_t grc = cdd_transform_gnu(tree, &cfg);
        ASSERT(grc == CDD_C_SUCCESS || grc == CDD_C_ERROR_PARSE);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      }
    }
  }
  PASS();
}

/**
 * @brief Unit test for `CDD_BI_INLINE` builtin shims and `#define` memory
 * barrier rewriting across MSVC and OpenWatcom/C89 targets.
 *
 * @return Greatest test result.
 */
TEST test_gnu_builtin_shims_and_define_barrier(void) {
  cdd_transform_config_t cfg;
  char *out = NULL;
  cdd_c_error_t rc;
  const char *bi_p1 =
      "#define barrier() asm volatile (\"\":::\"memory\")\n"
      "#define mb_full() __asm__ __volatile__ (\"\" : : : \"memory\")\n"
      "int f_bi(unsigned int u, unsigned long long ull, int a, int *rp,\n"
      "         unsigned int *urp) {\n"
      "  int r = __builtin_ctz(u) + __builtin_clz(u) + __builtin_ffs(a) +\n"
      "          __builtin_popcount(u) + __builtin_parity(u) +\n"
      "          (int)__builtin_bswap16(1) + (int)__builtin_bswap32(u) +\n"
      "          (int)__builtin_bswap64(ull);\n";
  const char *bi_p2 = "  r += __builtin_add_overflow(a, 1, rp);\n"
                      "  r += __builtin_sub_overflow(a, 1, rp);\n"
                      "  r += __builtin_mul_overflow(a, 2, rp);\n"
                      "  r += __builtin_add_overflow(u, 1U, urp);\n"
                      "  r += __builtin_mul_overflow(u, 2U, urp);\n"
                      "  barrier();\n"
                      "  return r;\n"
                      "}\n";

  /* MSVC target */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.msvc_ver = 1930;
  rc = run_gnu_test_snippet(bi_p1, bi_p2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "#if defined(_MSC_VER) || defined(__WATCOMC__)") != NULL);
  ASSERT(strstr(out, "#define CDD_BI_INLINE __inline") != NULL);
  ASSERT(strstr(out, "static CDD_BI_INLINE") != NULL);
  ASSERT(strstr(out, "static __inline__") == NULL);
  ASSERT(strstr(out, "#define barrier() _ReadWriteBarrier()") != NULL);
  ASSERT(strstr(out, "#define mb_full() _ReadWriteBarrier()") != NULL);
  ASSERT(strstr(out, "asm volatile") == NULL);
  free(out);

  /* OpenWatcom target */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  cfg.target_c89 = 1;
  rc = run_gnu_test_snippet(bi_p1, bi_p2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "#if defined(_MSC_VER) || defined(__WATCOMC__)") != NULL);
  ASSERT(strstr(out, "#define CDD_BI_INLINE __inline") != NULL);
  ASSERT(strstr(out, "static CDD_BI_INLINE") != NULL);
  ASSERT(strstr(out, "static __inline__") == NULL);
  ASSERT(strstr(out, "#define barrier() ((void)0)") != NULL);
  ASSERT(strstr(out, "#define mb_full() ((void)0)") != NULL);
  ASSERT(strstr(out, "asm volatile") == NULL);
  free(out);

  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_GNU_STANDARDIZER_INT128_VPTR_H */
