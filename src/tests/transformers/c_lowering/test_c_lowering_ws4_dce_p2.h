/**
 * @file test_c_lowering_ws4_dce_p2.h
 * @brief WS4 _Bool conversions, IEEE-754 div-by-zero, const-zero DCE,
 * _Static_assert, and FAM C89 tests.
 */
#ifndef TEST_CDD_TRANSFORM_C_LOWERING_WS4_DCE_P2_H
#define TEST_CDD_TRANSFORM_C_LOWERING_WS4_DCE_P2_H

/* clang-format off */
#include "transformers/c_lowering/test_c_lowering_ws4_dce_p1.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Verifies Workstream 4 section 6.6: `_Bool` and `bool` semantic type
 * recording across variables, parameters, struct fields, typedefs, and function
 * return types, C89 `_Bool` -> `unsigned char` lowering (including `#define`
 * bodies and `<stdbool.h>`), and pointer / wide-scalar `((expr) != 0)`
 * normalization across `MSVC_MODERN` (`C4047` fix) and C89 profiles.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_ws4_66_bool_conversions(void) {
  static const char *const k_chunks_66[] = {
      "#include <stdbool.h>\n"
      "#define DASH_BOOL_66 _Bool /* _Bool comment */ // _Bool tail\n"
      "#define DASH_BCAST_66(v) ((_Bool)(v))\n"
      "#define DASH_STR_66 \"_Bool\" '_'\n"
      "typedef _Bool my_bool_66;\n"
      "typedef const my_bool_66 cbool_66;\n"
      "struct SubB66 { bool sb; };\n"
      "struct BSt66 { _Bool b1; int mid; bool b2; struct SubB66 sub; char *p;"
      " };\n"
      "typedef union { bool ub; int ui; } BUni66;\n",

      "int take_proto66(int k, _Bool f1, bool, const char * const p, int a[2],"
      " ...);\n"
      "bool is_ok66(int v) { return v > 0; }\n"
      "_Bool ret_ptr66(char *p) { return p; }\n"
      "my_bool_66 ret_wide66(unsigned long long u) { return u; }\n"
      "int take_def66(bool f1, my_bool_66 f2) { return (int)f1 + (int)f2; }\n"
      "static bool g_bptr66 = \"abc\";\n"
      "static _Bool g_bzero66 = 0;\n",

      "int ws4_66_main(char *p, void *vp, unsigned long long u64, double d,"
      " int n, struct BSt66 *stp) {\n"
      "  _Bool b1 = p, b2 = 1, *bp = &b1;\n"
      "  bool b3 = true, b4 = false, b5 = (p != 0), b6 = !p;\n"
      "  bool b7 = (n > 0 && n <= 9) || (n < -1 || n >= 20);\n"
      "  my_bool_66 bw1 = (1ULL << 32), bw2 = 0.25, bw3 = d;\n"
      "  bool b8 = b1, b9 = is_ok66(n), b10 = (n, p);\n",

      "  bool b11 = (n ? true : false), b12 = (n ? p : 0);\n"
      "  bool b13 = ((n == 1) & 2), b14 = (n + 1);\n"
      "  bool barr[3] = { p, 1, [2] = vp };\n"
      "  struct BSt66 s1 = { p, 4, .b2 = u64, .sub = { vp }, .p = p };\n"
      "  BUni66 u1 = { p }, u2 = { .ub = vp };\n"
      "  int c_sz = (int)sizeof(_Bool) + (int)_Alignof(_Bool);\n",

      "  b1 = vp;\n"
      "  b1 = take_def66(vp, d);\n"
      "  *bp = p;\n"
      "  s1.b2 = p;\n"
      "  stp->b1 = u64;\n"
      "  barr[0] = d;\n"
      "  s1 = (struct BSt66){ .b1 = p, .b2 = 0 };\n"
      "  c_sz += (int)(_Bool)p + (int)(bool)u64 + (int)(bool)*bp;\n"
      "  c_sz += (int)(bool)(void *)p + (int)(bool)stp->p + (int)(bool)(p++);\n"
      "  c_sz += take_proto66(1, p, u64, p, 0, 9) + take_def66(vp, d);\n"
      "  return c_sz + b2 + b3 + b4 + b5 + b6 + b7 + bw1 + bw2 + bw3 + b8 +\n"
      "         b9 + b10 + b11 + b12 + b13 + b14 + barr[1] + u1.ui + u2.ui;\n"
      "}\n"};
  cdd_cst_type_info_t tinfo;
  char *src_buf = NULL;
  size_t total_len = 0;
  size_t ci;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  /* 1. Primitive `_Bool` & `bool` ABI size/alignment */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_eval_primitive_type("_Bool", CDD_CST_ABI_LLP64, &tinfo));
  ASSERT_EQ(1u, tinfo.size);
  ASSERT_EQ(1u, tinfo.alignment);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_eval_primitive_type("bool", CDD_CST_ABI_LP64, &tinfo));
  ASSERT_EQ(1u, tinfo.size);
  ASSERT_EQ(1u, tinfo.alignment);

  for (ci = 0; ci < sizeof(k_chunks_66) / sizeof(k_chunks_66[0]); ci++)
    total_len += strlen(k_chunks_66[ci]);
  src_buf = (char *)malloc(total_len + 1);
  ASSERT(src_buf != NULL);
  src_buf[0] = '\0';
  for (ci = 0; ci < sizeof(k_chunks_66) / sizeof(k_chunks_66[0]); ci++)
    CDD_STRCAT(src_buf, total_len + 1, k_chunks_66[ci]);

  /* 2. `MSVC_MODERN`: pointer rvalues normalized (`C4047` fix), `_Bool` and
        wide scalars left native C11 */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.msvc_ver = 1944;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "_Bool b1 = ((p) != 0)") != NULL);
  ASSERT(strstr(out, "return ((p) != 0);") != NULL);
  ASSERT(strstr(out, "return u;") != NULL);
  ASSERT(strstr(out, "bw1 = (1ULL << 32)") != NULL);
  ASSERT(strstr(out, "b1 = ((vp) != 0);") != NULL);
  ASSERT(strstr(out, "(_Bool)((p) != 0)") != NULL);
  ASSERT(strstr(out, "take_proto66(1, ((p) != 0), u64") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 3. C89 profiles (`MSVC_LEGACY`, `WATCOM`, `ISO_C89`): `_Bool` ->
        `unsigned char`, `<stdbool.h>` lowered, and BOTH pointer and wide-scalar
        rvalues normalized to `((expr) != 0)` */
  {
    static const cdd_target_msvc_profile_t k_c89_p[] = {
        CDD_TARGET_PROFILE_MSVC_LEGACY, CDD_TARGET_PROFILE_WATCOM,
        CDD_TARGET_PROFILE_ISO_C89};
    size_t pi;
    for (pi = 0; pi < sizeof(k_c89_p) / sizeof(k_c89_p[0]); pi++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = k_c89_p[pi];
      cfg.target_c89 = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      /* `_Bool` replaced in declarations AND `#define` body, preserved in str
       */
      ASSERT(strstr(out, "#define DASH_BOOL_66 unsigned char") != NULL);
      ASSERT(strstr(out, "#define DASH_BCAST_66(v) ((unsigned char)(v))") !=
             NULL);
      ASSERT(strstr(out, "\"_Bool\"") != NULL);
      ASSERT(strstr(out, "typedef unsigned char my_bool_66;") != NULL);
      /* Wide scalars & floats normalized on C89 */
      ASSERT(strstr(out, "(((1ULL << 32)) != 0)") != NULL ||
             strstr(out, "((1ULL << 32) != 0)") != NULL);
      ASSERT(strstr(out, "((0.25) != 0)") != NULL);
      ASSERT(strstr(out, "return ((u) != 0);") != NULL);
      ASSERT(strstr(out, "((u64) != 0)") != NULL);
      /* Already-boolean `0`, `1`, `true`, `false`, `!p`, `p != 0` NOT wrapped
       */
      ASSERT(strstr(out, "((1) != 0)") == NULL);
      ASSERT(strstr(out, "((0) != 0)") == NULL);
      ASSERT(strstr(out, "((true) != 0)") == NULL);
      ASSERT(strstr(out, "((false) != 0)") == NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }
  free(src_buf);
  src_buf = NULL;

  /* 4. Bare C23 `bool` / `true` / `false` without `<stdbool.h>` on C89 + edge
        cases (6-hop typedef, unsized `bool[]`, 2D `bool[2][2]`, cast prefixes/
        postfixes, `1e2`, `0x1`, ternary in assignment, `#define _Bool`,
        included-header bool typedef/param, and malformed boundary inputs) */
  {
    static const char *const k_edge_66[] = {
        ("char *nest_b66(bool x);\n"
         "bool c23_b_fn(char *ptr4, unsigned long long w) {\n"
         "  bool ok = ptr4, nb = nest_b66(nest_b66(nest_b66(ptr4)));\n"
         "  ok = (w >>= 1); ok = (w += 2); ok = (w = 5);\n"
         "  ok = w ? ptr4 : 0;\n"
         "  w ? ok = ptr4 : 0;\n"
         "  if ((ok = ptr4)) { ok = (w ? (w > 1 ? ptr4 : 0) : ptr4); }\n"
         "  return (ok + nb) ? true : false;\n"
         "}\n"),

        ("extern \"C\" { inline int ext_c_inl66(void) { return 0; } }\n"
         "#define _Bool\n"
         "#define UNCL66(x _Bool\n"
         "#define DIVB66 (other + (_Bool)(1 / 2))\n"
         "#define UCM66 _Bool /* *a\n"
         "typedef int MACRO66 UPPER66; */\n"
         "typedef cyc_b_66 cyc_a_66;\n"
         "typedef cyc_a_66 cyc_b_66;\n"
         "cyc_b_66 cyc6_fn66(cyc_b_66 a) { return a; }\n"
         "int edge66_td(bool x) { cyc_b_66 v = cyc6_fn66(1); return (int)x + "
         "(int)sizeof(v); }\n"),

        "#define END66 _Bool",

        ("struct E66 { bool a; int b; };\n"
         "bool edge66_a(char *p, int n) {\n"
         "  bool ba1[] = { p, [1] = p, }, ba2[1][1] = { { 1 } };\n"
         "  bool *bpa[] = { 0 };\n"
         "  int **ipp = { 0 };\n"
         "  struct E66 s = { .missing = 1, .a = p, 2, 3 };\n"
         "  ba1[0] = 1e2; ba1[1] = 0x1; ba1[0] = (n ^ 2); ba1[1] = (n | 2);\n"
         "  ba1[0] = (n <= 9); ba1[1] = (n > 0 && n < 9);\n"
         "  ba1[0] = (n == 1); ba1[1] = (n + -1); ba1[0] = (!n + 2);\n"
         "  return (ba1[0] + ba2[0][0] + s.b + (ipp != bpa)) ? 0 : 1;\n"
         "}\n"),

        ("struct E66b { bool a; int b; int (*fn)(int); };\n"
         "int zero_arg66(void) { return 0; }\n"
         "int edge66_b(char *p, int (*fp)(int), char **pp, struct E66b *sp) {\n"
         "  struct E66b sv = { 0, 0, 0 };\n"
         "  int r = zero_arg66() + sv.fn(1) + sp->fn(1);\n"
         "  return r + (int)(bool)sizeof(p) + (int)(bool)(struct E66b){ 1, 2 "
         "}.b\n"
         "         + (int)(bool)fp(1) + (int)(bool)pp[0] + (int)(bool)p++\n"
         "         + (int)(bool)p-- + (int)(bool)(p + 1) + (int)(bool)(p+1)\n"
         "         + (int)(bool)r+-1 + (int)(bool)'a' + (int)(bool)\"s\";\n"
         "}\n"),

        ("#define bool unsigned char\n"
         "bool def_b_66 = 0;\n"),

        ("typedef unsigned char bool;\n"
         "bool td_b_66 = 0;\n"),

        ("int hdr_b_fn66(_Bool x);\n"
         "int call_hdr_b66(char *p) { return hdr_b_fn66(p); }\n"),

        "{ _Bool }",
        "= { _Bool };",
        "() { _Bool }",
        "; () { _Bool }",
        ") { _Bool }",
        "void m66(void) { M66() { _Bool x = 0; (void)x; } M66(1) { _Bool y = "
        "0; (void)y; } *(p) = { 0 }; unk_v = { 0 }; }",
        ", no_prev66 = { 0 }; _Bool x;",
        "; = _Bool;",
        "_Bool x =",
        "_Bool g_eof66 = 2",
        "_Bool g_c_eof1 = (bool)+",
        "_Bool g_c_eof2 = (bool)(",
        "void c_eof3(void) { _Bool b; (bool)(); (void)b; }",
        "_Bool g_c_eof4 = (bool)(int)",
        "struct S66e { _Bool a; }; struct S66e g_s66e; _Bool g_c_eof5 = "
        "(bool)g_s66e.",
        "struct S66f { _Bool a; }; void c_eof6(struct S66f s) { _Bool b = "
        "(bool)s.0; (void)b; }",
        "char *g_p66; _Bool g_c_eof7 = (bool)g_p66+",
        "char *g_p66b; _Bool g_c_eof8 = (bool)g_p66b",
        "void fb_arr_edge(char *p) { bool ba[4] = { , [1] p, [2] }; (void)ba; "
        "}",
        "struct S66m { bool a; int b; }; void fm66(void) { struct S66m s = { , "
        ".0 = 1, .a, .a.b }; (void)s; }",
        "_Bool g_eof_kw; bool",
        "_Bool g_id_eof66 = fn_eof"};
    size_t ei;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_edge_66[0]), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "typedef unsigned char bool;") != NULL);
    ASSERT(strstr(out, "((ptr4) != 0)") != NULL);
    ASSERT(strstr(out, "(((w >>= 1)) != 0)") != NULL ||
           strstr(out, "((w >>= 1) != 0)") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    for (ei = 1; ei < sizeof(k_edge_66) / sizeof(k_edge_66[0]); ei++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_edge_66[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Stray file-scope `}` token & truncated `return p` without `;`/`}` */
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("int z66; _Bool x;"), &tree));
    tree->base_tokens->tokens[1].kind = CDD_TOKEN_RBRACE;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Truncated `return 1` without `;` or `}` at EOF on `MSVC_MODERN` */
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.target_c89 = 0;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("_Bool f_eof66(void) { return 1; }"),
                  &tree));
    tree->base_tokens->tokens[tree->base_tokens->size - 3].length = 0;
    tree->base_tokens->tokens[tree->base_tokens->size - 3].kind =
        CDD_TOKEN_OTHER;
    tree->base_tokens->tokens[tree->base_tokens->size - 2].length = 0;
    tree->base_tokens->tokens[tree->base_tokens->size - 2].kind =
        CDD_TOKEN_OTHER;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;

    /* Header-only `_Bool` typedef and `_Bool` parameter discovery (TU mentions
       no `_Bool`/`bool`/`true`/`false` tokens directly) */
    {
      const char *inc_dirs[1] = {"."};
      FILE *fh1 = fopen("c66_tmp_h1.h", "wb");
      FILE *fh2 = fopen("c66_tmp_h2.h", "wb");
      ASSERT(fh1 != NULL && fh2 != NULL);
      fputs("typedef _Bool hdr_b66_td;\nstatic _Bool hb_a[1] = { 0 }, hb_b = { "
            "0 };\n",
            fh1);
      fclose(fh1);
      fputs("void hdr_only_fn66(_Bool x);\n", fh2);
      fclose(fh2);
      cfg.include_dirs = inc_dirs;
      cfg.num_include_dirs = 1;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "#include \"c66_tmp_h1.h\"\n"
                        "void u1_66(char *p) { hdr_b66_td x = p; (void)x; }\n"),
                    &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "((p) != 0)") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(
                            "#include \"c66_tmp_h2.h\"\n"
                            "void u2_66(char *p) { hdr_only_fn66(p); }\n"),
                        &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "hdr_only_fn66(((p) != 0))") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      remove("c66_tmp_h1.h");
      remove("c66_tmp_h2.h");
    }
  }

#ifdef CDD_BUILD_TESTS
  /* 5. Fault-injection sweep across 6.6 paths (including micro-snippet for
        `c_low_rewrite_preproc_define_bool_kw`, `g_cdd_sem_fail_step`, and
        `g_cdd_te_fail_step`) */
  {
    static const char *const k_faults_66[] = {
        "#include <stdio.h>\n"
        "#define DB66 _Bool /* c */ // t\n"
        "#define DBC66(x) ((_Bool)\"s\"'c'(x))\n"
        "_Bool g_db66;\n",

        "void mf66(char *p) { M66(1) { _Bool x = (bool)p; (void)x; } }\n",

        ("#include <stdbool.h>\n"
         "typedef _Bool mb66;\n"
         "struct SubF66 { bool sb; };\n"
         "struct SB66 { bool a; struct SubF66 sub; };\n"
         "bool fb66(char *p, void *vp, mb66 q) {\n"
         "  bool x = p, ar[2] = { p, [1] = p }, au[] = { p };\n"
         "  struct SB66 s = { .a = p, .sub = { p } };\n"
         "  x = (q + 1); x = (q ? p : vp);\n"
         "  x = (bool)sizeof(p) + (bool)(struct SB66){ 0 }.a + (bool)ar[0];\n"
         "  return q ? (p, p) : s.a;\n"
         "}\n"),

        ("int cal66(UnkP66 u, bool a, int * const p, int b[2], ...);\n"
         "bool r66(char *p) {\n"
         "  bool fa[2] = { p, p }, fb = { p };\n"
         "  cal66(0, p, 0, 0, 1);\n"
         "  return (bool)p++ + fa[0] + fb;\n"
         "}\n")};
    size_t fi;
    {
      int sfk;
      for (sfk = 1; sfk <= 200; sfk++) {
        cdd_cst_scope_env_t *senv = NULL;
        cdd_c_error_t src;
        int srem;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_66[2]), &tree));
        g_cdd_sem_fail_step = sfk;
        src = cdd_cst_build_semantic_info_ex(tree, NULL, 0, &senv);
        srem = g_cdd_sem_fail_step;
        g_cdd_sem_fail_step = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(senv));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (src == CDD_C_SUCCESS && srem > 0)
          break;
      }
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;
    for (fi = 0; fi < sizeof(k_faults_66) / sizeof(k_faults_66[0]); fi++) {
      int fk;
      ASSERT_EQ(CDD_C_SUCCESS,
                test_c_low_sweep_phases(k_faults_66[fi], &cfg, 0));
      for (fk = 1; fk <= 400; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_66[fi]), &tree));
        g_cdd_te_fail_step = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_te_fail_step;
        g_cdd_te_fail_step = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 300; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_66[fi]), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 200; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_66[fi]), &tree));
        g_gnu_replace_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 200; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_66[fi]), &tree));
        g_cdd_sem_fail_step = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_sem_fail_step;
        g_cdd_sem_fail_step = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 200; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_66[fi]), &tree));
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
  }
#endif

  PASS();
}

/**
 * @brief Covers Workstream 4 Section 6.7 IEEE-754 compile-time & runtime
 * floating-point division-by-zero lowering (`#define` macros, file-scope static
 * & struct initializers, `float`/`double`/`long double`, hex floats, and
 * `C4723` zero-initialized variable divisions via `__awm_fzero_val`).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_ws4_67_ieee754_div0(void) {
  static const char *const k_chunks_67[] = {
      "#define REDISMODULE_POSITIVE_INFINITE (1.0/0.0)\n"
      "#define REDISMODULE_NEGATIVE_INFINITE (-1.0/0.0)\n"
      "#define VALKEYMODULE_POSITIVE_INFINITE (+1.0 / +0.0)\n"
      "#define VALKEYMODULE_NEGATIVE_INFINITE (-(1.0/0.0))\n"
      "#define MY_NAN_67 (0.0/0.0)\n"
      "#define MY_NZERO_67 (1.0/-0.0)\n"
      "#define MY_PZERO_67 (-1.0/-0.0)\n",

      "#define MY_FN_INF67(a, b) ((a)[0] - 1.0/0.0 + (b) + 1.0f/0.0f + "
      "1.0L/0.0L + .5/.0 + 1e0/0e-0 + 0x1.0p0/0x0.0p0 + 0x0.0p0/0x0.0p0)\n"
      "#define MY_SKIP67 \"1.0/0.0\" '/' /* 1.0/0.0 */ \\\r\n"
      "  (2.0 / 4.0 + 1 / 0 + -x67 / 2) // 1.0/0.0\n"
      "#define MY_DIVEQ67(x) ((x) /= 2.0)\n"
      "#define MY_UNCL_CMT67 1.0 /* unclosed\n"
      "int end_cmt67; */\n",

      "struct InfS67 { double a; double b; double c; float f; long double l; "
      "};\n"
      "static double g_pinf67 = +1.0/0.0, g_ninf67 = -1.0/0.0;\n"
      "static double g_nan67 = -0.0/0.0, g_rneg67 = 1.0/-0.0;\n"
      "static struct InfS67 g_st67 = {\n"
      "  1.0/0.0, -(1.0/0.0), 0.0/-0.0, -1.0f/0.0f, 0.0L/0.0L\n"
      "};\n",

      "double g_rz_glob = 0.0;\n"
      "double run_ieee67(double x, double *outp) {\n"
      "  double R_Zero, R_PosInf, R_NegInf, R_Nan;\n"
      "  double z_addr = 0.0, z_pre = 0.0, z_pre2 = 0.0;\n"
      "  double z_post = 0.0, z_post2 = 0.0, z_comp = 0.0, z_re = 0.0;\n"
      "  R_Zero = 0.0; R_Zero = -0.0;\n"
      "  R_PosInf = 1.0 / R_Zero + 1.0 / +R_Zero;\n"
      "  R_NegInf = -1.0 / R_Zero + 1.0 / -R_Zero;\n"
      "  R_Nan = R_Zero / R_Zero;\n",

      "  *outp = *(double *)&z_addr;\n"
      "  ++z_pre; --z_pre2; z_post++; z_post2--; z_comp += 1.0; z_re = 2.0;\n"
      "  return (x / 0.0) + (x / -0.0) + (1.0 / g_rz_glob) + R_PosInf +\n"
      "         R_NegInf + R_Nan + (1.0 / z_addr) + (1.0 / z_pre) +\n"
      "         (1.0 / z_pre2) + (1.0 / z_post) + (1.0 / z_post2) +\n"
      "         (1.0 / z_comp) + (1.0 / z_re) + g_pinf67 + g_ninf67 +\n"
      "         g_nan67 + g_rneg67 + g_st67.a + (double)g_st67.f +\n"
      "         (double)g_st67.l;\n"
      "}\n"};
  static const cdd_target_msvc_profile_t k_profs[] = {
      CDD_TARGET_PROFILE_MSVC_MODERN, CDD_TARGET_PROFILE_MSVC_LEGACY,
      CDD_TARGET_PROFILE_WATCOM, CDD_TARGET_PROFILE_ISO_C89};
  char *src_buf = NULL;
  size_t total_len = 0;
  size_t ci, pi;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  for (ci = 0; ci < sizeof(k_chunks_67) / sizeof(k_chunks_67[0]); ci++)
    total_len += strlen(k_chunks_67[ci]);
  src_buf = (char *)malloc(total_len + 1);
  ASSERT(src_buf != NULL);
  src_buf[0] = '\0';
  for (ci = 0; ci < sizeof(k_chunks_67) / sizeof(k_chunks_67[0]); ci++)
    CDD_STRCAT(src_buf, total_len + 1, k_chunks_67[ci]);

  /* 1. Preserved unchanged on `ISO_C11` */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "#define REDISMODULE_POSITIVE_INFINITE (1.0/0.0)") !=
         NULL);
  ASSERT(strstr(out, "R_PosInf = 1.0 / R_Zero") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 2. Lowered across `MSVC_MODERN`, `MSVC_LEGACY`, `WATCOM`, and `ISO_C89` */
  for (pi = 0; pi < sizeof(k_profs) / sizeof(k_profs[0]); pi++) {
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = k_profs[pi];
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#define REDISMODULE_POSITIVE_INFINITE "
                       "(((double)((float)(1e+300))))") != NULL);
    ASSERT(strstr(out, "#define REDISMODULE_NEGATIVE_INFINITE "
                       "((-((double)((float)(1e+300)))))") != NULL);
    ASSERT(
        strstr(out, "#define MY_NAN_67 (((double)((float)(1e+300) * 0.0f)))") !=
        NULL);
    ASSERT(strstr(out, "((float)(1e+300))") != NULL);
    ASSERT(strstr(out, "((long double)((float)(1e+300)))") != NULL);
    ASSERT(strstr(out, "\"1.0/0.0\"") != NULL);
    ASSERT(strstr(out, "__awm_fzero_val(R_Zero)") != NULL);
    ASSERT(strstr(out, "__awm_fzero_val(-R_Zero)") != NULL);
    ASSERT(strstr(out, "__awm_fzero_val(0.0)") != NULL);
    ASSERT(strstr(out, "__awm_fzero_val(-0.0)") != NULL);
    ASSERT(strstr(out, "__awm_fzero_val(z_addr)") == NULL);
    ASSERT(strstr(out, "__awm_fzero_val(z_re)") == NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }
  free(src_buf);
  src_buf = NULL;

  /* 3. Boundary & table-cap edge snippets */
  {
    static const char *const k_edge_67[] = {
        "1.0 / 0.0;",
        "-1.0 / 0.0;",
        "+1.0 / 0.0;",
        "1.0 /",
        "1.0 / -",
        "/ 0.0;",
        "#define /* / */",
        "#define /* / */ id_eof67",
        "#define DEF_DOT_EOF67 /* / */ .",
        "#define DEF_DOT_ID67 /* / */ .abc",
        "#define DEF_SUB_ADJ67 (2.0-1.0/0.0)\n",
        "#define DEF_NUM_DIVEQ67 (1.0 /= 2.0)\n",
        "#define DEF_LINE_CMT67 // /\n1.0/0.0\n",
        "#define DEF_EOF_SLASH67 1.0 /",
        "#define DEF_EOF_SIGN67 1.0 / -",
        "#define DEF_EOF_PLUS67 +",
        "#define DEF_UNCL_FN67(a 1.0/0.0",
        "#define DEF_TRAIL_WS67 1.0/0.0   \\\n   ",
        "#define DEF_LONG_NUM67 "
        "123456789012345678901234567890123456789012345678901234567890123456.0/"
        "0.0\n",
        "int g_int_z67 = x67 / 0.0;\n",
        "void fz_post67(int x) { double z = 0.0, z2 = 1.0; int b = x / 0; "
        "double a = 1.0 / z(1) + 1.0 / z2; (void)a; (void)b; }\n",
        "struct ZP67 { double x; };\n"
        "double fz_cap67(struct ZP67 z0) {\n"
        "  double a0=0.0,a1=0.0,a2=0.0,a3=0.0,a4=0.0,a5=0.0,a6=0.0,a7=0.0;\n"
        "  double a8=0.0,a9=0.0,b0=0.0,b1=0.0,b2=0.0,b3=0.0,b4=0.0,b5=0.0;\n"
        "  double b6=0.0;\n"
        "  { double inner_z = 0.0; (void)inner_z; }\n"
        "  return 1.0 / z0.x + "
        "a0+a1+a2+a3+a4+a5+a6+a7+a8+a9+b0+b1+b2+b3+b4+b5+b6;\n"
        "}\n"};
    size_t ei;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    for (ei = 0; ei < sizeof(k_edge_67) / sizeof(k_edge_67[0]); ei++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_edge_67[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    /* Truncated in-block EOF tokens (wipe trailing `;}` post-parse) */
    {
      static const char *const k_trunc_67[] = {
          "double fz_eof_id(void) { double z = 0.0; return 1.0 / z; }",
          "void fz_eof_amp(void) { double z = 0.0; (void)&z; }",
          "void fz_eof_asgn(void) { double z = 0.0; }",
          "void fz_eof_asgn2(void) { double z = -0.0; }",
          "void fz_eof_id2(void) { double z; }",
          "double fz_eof_post(void) { double z = 0.0; return 1.0 / z; }"};
      for (ei = 0; ei < sizeof(k_trunc_67) / sizeof(k_trunc_67[0]); ei++) {
        size_t sz;
        size_t wipe = (ei == 5) ? 2u : ((ei == 1 || ei == 3) ? 4u : 3u);
        size_t wi;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_trunc_67[ei]), &tree));
        sz = tree->base_tokens->size;
        for (wi = 1; wi <= wipe; wi++) {
          tree->base_tokens->tokens[sz - wi].length = 0;
          tree->base_tokens->tokens[sz - wi].kind = CDD_TOKEN_OTHER;
        }
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str("double g_zeof67 = 0.0"),
                              &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

#ifdef CDD_BUILD_TESTS
  /* 4. Fault-injection sweep across 6.7 paths */
  {
    static const char *const k_faults_67[] = {
        "#define DF67(a) (\"s\" + -1.0 / -0.0 + 2.0 / 3.0) /* c */\n",
        "static double gf67 = -1.0 / -0.0;\n"
        "double ff67(double x) {\n"
        "  double z = +0.0, y = 0.0;\n"
        "  (void)&y;\n"
        "  return (-1.0 / 0.0) + (x / -0.0) + (1.0 / -z);\n"
        "}\n"};
    size_t fi;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    for (fi = 0; fi < sizeof(k_faults_67) / sizeof(k_faults_67[0]); fi++) {
      int fk;
      for (fk = 1; fk <= 600; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_67[fi]), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 120; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_67[fi]), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 120; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_67[fi]), &tree));
        g_gnu_replace_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 120; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_67[fi]), &tree));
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
  }
#endif

  PASS();
}

/**
 * @brief Covers Workstream 4 Section 6.8 constant-zero dead-branch elimination
 * (`if (0)`, `if (!ENABLE_FOO)`, `if (1) ... else ...`, standalone `while (0)`
 * excluding `do ... while (0)`, constant ternary `0 ? dead : live` /
 * `1 ? live : dead`, `-I` `autoconf.h` `#define` indexing, and label/PP
 * preservation).
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_ws4_68_const_zero_dce(void) {
  static const char k_autoconf_68[] = "#ifndef AUTOCONF_68_H\n"
                                      "#define AUTOCONF_68_H 1\n"
                                      "#define ENABLE_FEATURE_CLEAN_UP 0\n"
                                      "#define CONFIG_GUNZIP_Z 0\n"
                                      "#define ENABLE_ACTIVE_68 1\n"
                                      "#ifdef COND_MMU_68\n"
                                      "#define BB_MMU_68 0\n"
                                      "#else\n"
                                      "#define BB_MMU_68 1\n"
                                      "#endif\n"
                                      "#endif\n";
  static const char k_hdr_nonguard_68[] = "#ifndef PART_68\n"
                                          "#define PART_68 1\n"
                                          "#endif\n"
                                          "#define AFTER_PART_68 0\n";
  static const char k_hdr_else_68[] = "#ifndef ELSE_TOP_68\n"
                                      "#define ELSE_TOP_68 1\n"
                                      "#else\n"
                                      "#define ELSE_TOP_68 0\n"
                                      "#endif\n";
  static const char *const k_chunks_68[] = {
      "#include \"hdr_ng_68.h\"\n"
      "#include \"hdr_el_68.h\"\n"
      "#define IN_TU_ZERO_68 0\n"
      "#ifdef TU_COND_68\n"
      "#define TU_COND_MAC_68 0\n"
      "#endif\n"
      "void reset_ino_dev_hashtable(void);\n"
      "void sed_free_and_close_stuff(void);\n"
      "int unpack_Z_stream(void);\n"
      "int dead_rhs68(void);\n"
      "int dead_else68(void);\n"
      "int dead_tern68(void);\n"
      "int live_fn68(int v) { return v + 1; }\n",

      "int run_dce68(int x) {\n"
      "  int r = 0;\n"
      "  if (0) reset_ino_dev_hashtable();\n"
      "  if ((0)) { sed_free_and_close_stuff(); }\n"
      "  if (!1) reset_ino_dev_hashtable(); else r += live_fn68(1);\n"
      "  if (!ENABLE_ACTIVE_68) sed_free_and_close_stuff();\n"
      "  else if (0 && unpack_Z_stream()) reset_ino_dev_hashtable();\n"
      "  else r += live_fn68(2);\n",

      "  if (1 || dead_rhs68()) r += live_fn68(3); else r += dead_else68();\n"
      "  if (ENABLE_ACTIVE_68 == 1) { r += live_fn68(4); } else { r += "
      "dead_else68(); }\n"
      "  if (ENABLE_ACTIVE_68) r += live_fn68(5);\n"
      "  if (ENABLE_FEATURE_CLEAN_UP) { sed_free_and_close_stuff(); }\n"
      "  if (IN_TU_ZERO_68) {\n"
      "    int x7chars = 0;\n"
      "    (void)x7chars;\n"
      "#ifdef INNER_BAL_68\n"
      "    sed_free_and_close_stuff();\n"
      "#else\n"
      "#endif\n"
      "  }\n",

      "  while (0) { r += unpack_Z_stream(); }\n"
      "  while (CONFIG_GUNZIP_Z) unpack_Z_stream();\n"
      "  while (x < 0) { break; }\n"
      "  do { r += live_fn68(6); } while (0);\n",

      "  r += (0 ? dead_tern68() : live_fn68(7));\n"
      "  r += (1 ? live_fn68(8) : dead_tern68());\n"
      "  r = ENABLE_FEATURE_CLEAN_UP <= 0 ? live_fn68(r) : dead_tern68();\n"
      "  r <<= 0 ? dead_tern68() : 0;\n"
      "  r += (0 ? (1 ? dead_tern68() : dead_rhs68()) : (1 ? live_fn68(9) : "
      "dead_tern68()));\n"
      "  if (0) { keep_lbl68: r++; }\n"
      "  if (x == 99) goto keep_lbl68;\n"
      "  switch (x) {\n"
      "    if (0) { case 77: r += 10; break; }\n"
      "    if (0) { default: break; }\n"
      "  }\n"
      "  return ENABLE_FEATURE_CLEAN_UP ? dead_tern68() : r;\n"
      "}\n"};
  const char *inc_d[1] = {"."};
  FILE *fh = NULL;
  char *src_buf = NULL;
  size_t total_len = 0, ci;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  fh = fopen("autoconf.h", "wb");
  ASSERT(fh != NULL);
  fputs(k_autoconf_68, fh);
  fclose(fh);
  fh = fopen("hdr_ng_68.h", "wb");
  ASSERT(fh != NULL);
  fputs(k_hdr_nonguard_68, fh);
  fclose(fh);
  fh = fopen("hdr_el_68.h", "wb");
  ASSERT(fh != NULL);
  fputs(k_hdr_else_68, fh);
  fclose(fh);

  for (ci = 0; ci < sizeof(k_chunks_68) / sizeof(k_chunks_68[0]); ci++)
    total_len += strlen(k_chunks_68[ci]);
  src_buf = (char *)malloc(total_len + 1);
  ASSERT(src_buf != NULL);
  src_buf[0] = '\0';
  for (ci = 0; ci < sizeof(k_chunks_68) / sizeof(k_chunks_68[0]); ci++)
    CDD_STRCAT(src_buf, total_len + 1, k_chunks_68[ci]);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.include_dirs = inc_d;
  cfg.num_include_dirs = 1;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

  /* Dead calls inside `if (0)` / `else` / `while (0)` / `0 ? ...` are
     completely pruned (only their top-level prototypes remain!) */
  ASSERT(strstr(out, "reset_ino_dev_hashtable();") == NULL);
  ASSERT(strstr(out, "sed_free_and_close_stuff();") == NULL);
  ASSERT(strstr(out, "unpack_Z_stream()") == NULL);
  ASSERT(strstr(out, "dead_rhs68()") == NULL);
  ASSERT(strstr(out, "dead_else68()") == NULL);
  ASSERT(strstr(out, "dead_tern68()") == NULL);
  /* `do { ... } while (0);` and labeled/switch blocks are preserved! */
  ASSERT(strstr(out, "do { r += live_fn68(6); } while (0);") != NULL);
  ASSERT(strstr(out, "keep_lbl68:") != NULL);
  ASSERT(strstr(out, "case 77:") != NULL);
  ASSERT(strstr(out, "default:") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;
  free(src_buf);
  src_buf = NULL;
  remove("autoconf.h");
  remove("hdr_ng_68.h");
  remove("hdr_el_68.h");

  /* Edge, preprocessor-split, and malformed boundary snippets */
  {
    static const char *const k_edge_68[] = {
        "int no_dce_tokens68 = 1;\n",
        "int top_tern68 = 0 ? 10 : 20, top_t2 = 1 ? 30 : 40;\n",
        "int top_pp_tern68 =\n#ifdef TP68\n1\n#else\n0\n#endif\n? 1 : 2;\n",
        "void split_pp68(int x) {\n"
        "#ifdef SP68\n  if (x) {\n#else\n  if (!x) {\n#endif\n"
        "    x++;\n  }\n"
        "  if (0) { int t = (x ? 1 : 2); (void)t; }\n"
        "#ifdef UNB_A\n  if (0) { x = 1;\n#endif\n"
        "#ifdef UNB_B\n  }\n#endif\n"
        "#ifdef UNB_C\n  if (0) { x = 1;\n#else\n  }\n#endif\n"
        "}\n",
        "void many_do68(void){\n"
        "do{}while(0);do{}while(0);do{}while(0);do{}while(0);do{}while(0);\n"
        "do{}while(0);do{}while(0);do{}while(0);do{}while(0);do{}while(0);\n"
        "do{}while(0);do{}while(0);do{}while(0);do{}while(0);do{}while(0);\n"
        "do{}while(0);do{}while(0);do{}while(0);do{}while(0);do{}while(0);\n"
        "do{}while(0);do{}while(0);do{}while(0);do{}while(0);do{}while(0);\n"
        "do{}while(0);do{}while(0);do{}while(0);do{}while(0);do{}while(0);\n"
        "do{}while(0);do{}while(0);do{}while(0);}\n",
        "int bad_t1 = ? 1 : 2;",
        "int bad_t2 = 1 ? 2;",
        "int bad_t3 = (1 ? 2);",
        "int bad_t4 = 1 ? : 2;",
        "int bad_t5 = 0 ? 1 : ;",
        "int bad_t6 = 0 ? 1 : 2 ? 3 : 4;",
        "0 ? 1 : 2;",
        "= 0 ? 1 : 2;",
        "<= 0 ? 1 : 2;",
        "int adj_le68 = 1<=0 ? 1 : 2;",
        "int eof_t1 = 1 ? 2",
        "int eof_t2 = 0 ? 1 : 2",
        "#ifdef P68\nint pp_u68 = 0 ? 1 :\n#endif\n2;\n",
        "#else\nvoid orphan_el68(void) { if (0) {} }\n#endif\n",
        "void unp_t68(int x) {\n"
        "  int a = 0 ? 1 : x ? 2 : 3;\n"
        "  int b = (x ? 0 ? 1 : 2 : 3);\n"
        "  if (0) { x = x ? 1 : 2; }\n"
        "  while (x) { do {} break; }\n"
        "  do {} x++;\n"
        "  if (x == 7) goto wl68;\n"
        "  while (0) { wl68: x++; }\n"
        "  if (x == 8) goto l0_68;\n"
        "  if (0) { l0_68: x++; } else { x--; }\n"
        "  if (x == 9) goto l1_68;\n"
        "  if (1) { x++; } else { l1_68: x--; }\n"
        "  (void)a; (void)b;\n"
        "}\n",
        "void bad_if68(void) { if; if (); while; while (); "
        "while (0) } void bad_if68b(void) { if (0) } "
        "void bad_if68c(void) { if (0) {} else } "
        "void bad_if68d(void) { if (1) {} else }"};
    size_t ei;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    for (ei = 0; ei < sizeof(k_edge_68) / sizeof(k_edge_68[0]); ei++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_edge_68[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    /* Truncated `if (0)` / `if (0) a(); else` / `if (1) a(); else` / `while
       (0)` without body at EOF */
    {
      static const char *const k_trunc_68[] = {
          "void t68_a(void) { if (0) ; }",
          "void t68_b(void) { if (0) {} else ; }",
          "void t68_c(void) { if (1) {} else ; }",
          "void t68_d(void) { while (0) ; }",
          "void t68_e(void) { while ; }",
          "void t68_f(void) { if ; }",
          "void t68_g(void) { if (1) ; do {} ; }",
          "void t68_h(void) { while (0) ; }",
          "void t68_i(void) { if (0) ; }"};
      for (ei = 0; ei < sizeof(k_trunc_68) / sizeof(k_trunc_68[0]); ei++) {
        size_t sz, wi;
        size_t wipe = (ei >= 7) ? 3u : 2u;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_trunc_68[ei]), &tree));
        sz = tree->base_tokens->size;
        for (wi = 1; wi <= wipe; wi++) {
          tree->base_tokens->tokens[sz - wi].length = 0;
          tree->base_tokens->tokens[sz - wi].kind = CDD_TOKEN_OTHER;
        }
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

#ifdef CDD_BUILD_TESTS
  /* Fault-injection sweep across 6.8 paths */
  {
    static const char *const k_faults_68[] = {
        "#define FZ68 0\n"
        "int ff68(int x) {\n"
        "  do { x++; } while (0);\n"
        "  while (0) { x++; }\n"
        "  if (FZ68) x++; else x += 2;\n"
        "  if (0) x++;\n"
        "  if (1) x++; else x += 3;\n"
        "  return (0 ? x : 1) + (1 ? 2 : x);\n"
        "}\n"};
    size_t fi;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    for (fi = 0; fi < sizeof(k_faults_68) / sizeof(k_faults_68[0]); fi++) {
      int fk;
      for (fk = 1; fk <= 2500; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_68[fi]), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 120; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_68[fi]), &tree));
        g_cdd_sem_fail_step = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_sem_fail_step;
        g_cdd_sem_fail_step = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 200; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_68[fi]), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 120; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_68[fi]), &tree));
        g_gnu_replace_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 120; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_68[fi]), &tree));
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
  }
#endif

  PASS();
}

/**
 * @brief Covers Workstream 4 Section 6.9: universal `static_assert` /
 * `_Static_assert` lowering (1-arg -> 2-arg on `MSVC_MODERN`/`ISO_C99`,
 * file/block typedef + struct/union bit-field on C89), `cdd_max_align_t` union
 * fallback, C23 `_Countof`/`countof` & `<stdcountof.h>`, structural FAM
 * (`T f[];`/`T f[0];` -> `T f[1];` on C89 and MSVC `C4815` aligned union stack
 * wrapper without `#pragma warning`), C89 `va_copy` shim, `f()` -> `f(void)`,
 * and `main` explicit `return 0;`.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_ws4_69_sa_maxalign_countof_fam_c89(void) {
  static const char *const k_mod_69[] = {
      "#include <stdcountof.h>\n"
      "#define MACRO_MA_69 max_align_t\n"
      "static_assert(sizeof(int) >= 2);\n"
      "_Static_assert(sizeof(char) == 1);\n"
      "static_assert((1, 2) == 2, \"comma_expr\");\n"
      "_Static_assert(1 == 1, \"already_2arg\");\n",

      "typedef struct hnswNodeLayer { int num_links; } hnswNodeLayer;\n"
      "typedef struct hnswNode {\n"
      "  void *vector;\n"
      "  int level;\n"
      "  hnswNodeLayer layers[];\n"
      "} hnswNode;\n"
      "struct ZeroFam69 { int n; char buf[0]; };\n"
      "struct NonFam69 { int max_align_t; int countof; int _Countof; "
      "int query; int arr[4]; void (*cb)(int a[]); };\n",

      "int use_fam_69(hnswNode *p, struct NonFam69 *nf, hnswNode other) {\n"
      "  int items[5] = {1, 2, 3, 4, 5};\n"
      "  int grid[2][3] = {{1, 2, 3}, {4, 5, 6}};\n"
      "  max_align_t ma = {0};\n"
      "  hnswNode query;\n"
      "  const hnswNode q_init = { .level = 3 };\n"
      "  hnswNode q_copy = other;\n"
      "  struct ZeroFam69 zf;\n"
      "  struct NonFam69 nf_v = { { 0 } };\n"
      "  typedef hnswNode *hnswNodePtr;\n"
      "  hnswNodePtr p_td = p;\n"
      "  int v_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa = 0;\n",

      "  if (p_td) query.level = 0; else query.level = 1;\n"
      "  for (; zf.n < 0;) {}\n",

      "  query.level = (int)_Countof(items) + (int)countof(grid[countof(items) "
      "- 4]);\n"
      "  zf.n = nf->max_align_t + nf->countof + nf->_Countof + nf->query + "
      "nf_v.query + v_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa;\n"
      "  { int query = 10; zf.n += query; }\n"
      "  if (zf.n < 0) goto query;\n"
      "query:\n"
      "  return (int)sizeof(ma) + (zf.n ? query : q_init).level +\n"
      "         q_copy.level + (p == &query ? 1 : 0);\n"
      "}\n"};
  static const char *const k_c89_69[] = {
      "#include <stdarg.h>\n"
      "#include <stdcountof.h>\n"
      "#include \"ext_fam69.h\"\n"
      "static_assert(sizeof(int) >= 2);\n"
      "struct _gl_verify_type {\n"
      "  _Static_assert(sizeof(char) == 1, \"gl_verify\");\n"
      "  static_assert(1 == 1);\n"
      "  int _gl_dummy;\n"
      "};\n",

      "struct C89FamA { int h; char tail[]; };\n"
      "struct C89FamB { int h; int tail[0]; };\n"
      "void flushall();\n"
      "static int cdopt();\n"
      "static int docd();\n"
      "static int has_body_arg();\n"
      "int hdr_takes_arg();\n"
      "typedef void (*generic_fp69)();\n"
      "TOP_MACRO_69();\n",

      "static int cdopt() { return 2; }\n"
      "static int docd(int x) { return x + 1; }\n"
      "static int has_body_arg(int y) { return y; }\n"
      "int sum_va69(int n, ...) {\n"
      "  va_list ap;\n"
      "  va_start(ap, n);\n"
      "  extern int blk_proto69();\n"
      "  va_list cp;\n"
      "  va_copy(cp, ap);\n"
      "  va_copy(cp, ap);\n"
      "  int v = va_arg(cp, int);\n"
      "  va_end(cp);\n"
      "  va_end(ap);\n"
      "  return v + blk_proto69() + cdopt() + docd(3) + has_body_arg(1);\n"
      "}\n",

      "void flushall() {\n"
      "  int a69[4] = {1, 2, 3, 4};\n"
      "  int b69[_Countof(a69)];\n"
      "  max_align_t ma;\n"
      "  b69[0] = (int)sizeof(struct { _Static_assert(1, \"e\"); int d; });\n"
      "  _Static_assert(sizeof(a69) >= 4);\n"
      "  ExtFam69 ef;\n"
      "  struct C89FamA loc_in_tu;\n"
      "  ef.hdr = b69[0] + (int)sizeof(ma); (void)loc_in_tu;\n"
      "}\n"
      "int main() {\n"
      "  flushall();\n"
      "}\n"};
  static const char k_ext_hdr_69[] =
      "typedef struct ExtFam69 { int hdr; double items[]; } ExtFam69;\n"
      "int hdr_takes_arg(int z);\n";
  const char *inc_d[1] = {"."};
  FILE *fh = NULL;
  char *src_buf = NULL;
  size_t total_len = 0, ci, pi;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  /* 1. `MSVC_MODERN` & `ISO_C99` & `ISO_C11` verification */
  for (ci = 0; ci < sizeof(k_mod_69) / sizeof(k_mod_69[0]); ci++)
    total_len += strlen(k_mod_69[ci]);
  src_buf = (char *)malloc(total_len + 1);
  ASSERT(src_buf != NULL);
  src_buf[0] = '\0';
  for (ci = 0; ci < sizeof(k_mod_69) / sizeof(k_mod_69[0]); ci++)
    CDD_STRCAT(src_buf, total_len + 1, k_mod_69[ci]);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "/* <stdcountof.h> lowered */") != NULL);
  ASSERT(strstr(out, "_Static_assert(sizeof(int) >= 2, \"static_assert\");") !=
         NULL);
  ASSERT(strstr(out, "_Static_assert(sizeof(char) == 1, \"static_assert\");") !=
         NULL);
  ASSERT(strstr(out, "_Static_assert((1, 2) == 2, \"comma_expr\");") != NULL);
  ASSERT(strstr(out, "#ifndef CDD_MAX_ALIGN_T_DEFINED") != NULL);
  ASSERT(strstr(out, "cdd_max_align_t ma") != NULL);
  ASSERT(strstr(out, "nf->max_align_t") != NULL);
  ASSERT(strstr(out, "nf->countof") != NULL);
  ASSERT(strstr(out, "nf->_Countof") != NULL);
  ASSERT(strstr(out, "((size_t)(sizeof(items) / sizeof((items)[0])))") != NULL);
  ASSERT(strstr(out, "char buf[];") != NULL);
  ASSERT(strstr(out, "union { hnswNode node; unsigned char __cdd_fam_pad["
                     "sizeof(hnswNode) + sizeof(hnswNodeLayer)]; } "
                     "__cdd_fam_query;") != NULL);
  ASSERT(strstr(out, "(__cdd_fam_query.node).level") != NULL);
  ASSERT(strstr(out, "&(__cdd_fam_query.node)") != NULL);
  ASSERT(strstr(out, "int query = 10; zf.n += query;") == NULL);
  ASSERT(strstr(out, "int query = 10; (__cdd_fam_zf.node).n += query;") !=
         NULL);
  ASSERT(strstr(out, "#pragma warning") == NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* `ISO_C99` also gets 2-arg `_Static_assert` and `cdd_max_align_t`, while
     `ISO_C11` keeps native `max_align_t` and `buf[0]` untouched */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "_Static_assert(sizeof(int) >= 2, \"static_assert\");") !=
         NULL);
  ASSERT(strstr(out, "#ifndef CDD_MAX_ALIGN_T_DEFINED") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "#ifndef CDD_MAX_ALIGN_T_DEFINED") == NULL);
  ASSERT(strstr(out, "max_align_t ma") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;
  free(src_buf);
  src_buf = NULL;

  /* 2. C89 profiles (`MSVC_LEGACY`, `WATCOM`, `ISO_C89`) verification */
  fh = fopen("ext_fam69.h", "wb");
  ASSERT(fh != NULL);
  fputs(k_ext_hdr_69, fh);
  fclose(fh);

  total_len = 0;
  for (ci = 0; ci < sizeof(k_c89_69) / sizeof(k_c89_69[0]); ci++)
    total_len += strlen(k_c89_69[ci]);
  src_buf = (char *)malloc(total_len + 1);
  ASSERT(src_buf != NULL);
  src_buf[0] = '\0';
  for (ci = 0; ci < sizeof(k_c89_69) / sizeof(k_c89_69[0]); ci++)
    CDD_STRCAT(src_buf, total_len + 1, k_c89_69[ci]);

  {
    static const cdd_target_msvc_profile_t k_c89_p[] = {
        CDD_TARGET_PROFILE_MSVC_LEGACY, CDD_TARGET_PROFILE_WATCOM,
        CDD_TARGET_PROFILE_ISO_C89};
    for (pi = 0; pi < sizeof(k_c89_p) / sizeof(k_c89_p[0]); pi++) {
      const char *inc_pos, *va_pos;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = k_c89_p[pi];
      cfg.include_dirs = inc_d;
      cfg.num_include_dirs = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      /* Bit-field `_Static_assert` inside `struct _gl_verify_type` and anon */
      ASSERT(strstr(out, "unsigned int __cdd_sa_") != NULL);
      ASSERT(strstr(out, ": ((sizeof(char) == 1) ? 1 : -1);") != NULL);
      ASSERT(strstr(out, "typedef char __cdd_sa_") != NULL);
      /* Trailing FAM `[]` and `[0]` lowered to `[1]` */
      ASSERT(strstr(out, "char tail[1];") != NULL);
      ASSERT(strstr(out, "int tail[1];") != NULL);
      /* External-header FAM struct wrapped on `MSVC_LEGACY` */
      if (k_c89_p[pi] == CDD_TARGET_PROFILE_MSVC_LEGACY) {
        ASSERT(strstr(out, "__cdd_fam_ef") != NULL);
        ASSERT(strstr(out, "sizeof(ExtFam69)") != NULL ||
               strstr(out, "sizeof (ExtFam69)") != NULL);
      }
      /* `#ifndef va_copy` placed AFTER `#include <stdarg.h>` */
      inc_pos = strstr(out, "#include <stdarg.h>");
      va_pos = strstr(out, "#ifndef va_copy");
      ASSERT(inc_pos != NULL && va_pos != NULL && va_pos > inc_pos);
      /* `f()` -> `f(void)` when 0-arg, preserved when >=1 arg or macro/fp */
      ASSERT(strstr(out, "void flushall(void);") != NULL);
      ASSERT(strstr(out, "static int cdopt(void);") != NULL);
      ASSERT(strstr(out, "static int cdopt(void) {") != NULL);
      ASSERT(strstr(out, "extern int blk_proto69(void);") != NULL ||
             strstr(out, "extern int blk_proto69 (void);") != NULL);
      ASSERT(strstr(out, "static int docd();") != NULL);
      ASSERT(strstr(out, "static int has_body_arg();") != NULL);
      ASSERT(strstr(out, "int hdr_takes_arg();") != NULL);
      ASSERT(strstr(out, "typedef void (*generic_fp69)();") != NULL);
      ASSERT(strstr(out, "TOP_MACRO_69();") != NULL);
      /* `main()` -> `main(void)` + explicit `return 0;` */
      ASSERT(strstr(out, "int main(void) {") != NULL);
      ASSERT(strstr(out, "flushall(); return 0;") != NULL ||
             strstr(out, "flushall();\n return 0;") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }
  free(src_buf);
  src_buf = NULL;
  remove("ext_fam69.h");

  /* 3. `main` `return 0;`, `countof` shadowing, local `max_align_t`, and
        malformed/truncated boundary snippets */
  {
    static const char *const k_edge_69[] = {
        /* Local `typedef` of `max_align_t` + user `countof` function */
        "typedef double max_align_t;\n"
        "int countof(int x) { return x; }\n"
        "int f_td_ma69(void) { max_align_t m = 0; return countof((int)m); }\n",
        /* User `countof` variable */
        "int countof = 3;\n"
        "int f_var_co69(void) { return countof; }\n",
        /* User `#define countof` + `#define va_copy` */
        "#define OTHER_M69 1\n"
        "#define countof(x) (sizeof(x))\n"
        "#define va_copy(d, s) ((d) = (s))\n"
        "void f_def_co69(int *a, int d, int s) { "
        "(void)countof(a); va_copy(d, s); }\n",
        /* `_Countof` malformed/multi-arg/member cases */
        "struct SC69 { int _Countof; };\n"
        "void f_bad_co69(struct SC69 s) { (void)s._Countof; "
        "_Countof; _Countof(); _Countof(1, 2); }\n",
        /* `main` already returning (with label & PP) -> no extra `return 0` */
        "int main(int c, char **v) {\n"
        "  (void)v;\n"
        "done_lbl:\n"
        "  return c ? 1 : 0;\n"
        "#ifdef TRAILING_PP_69\n"
        "#endif\n"
        "}\n",
        /* Empty `main` */
        "int main(void) {}\n",
        /* `main` ending in compound block */
        "int main(int c, char **v) { (void)v; if (c) { c = 0; } }\n",
        /* `main` ending in `if (c) return 1;` -> needs `return 0;` */
        "int main(int c, char **v) { (void)v; if (c) return 1; }\n",
        /* `main` ending in `_Noreturn` helper and standard `exit(0)` */
        "_Noreturn void exitshell69(int s);\n"
        "int main(void) { exitshell69(0); }\n",
        "void exit(int s);\n"
        "int main(void) { exit(0); }\n",
        /* `void main` & `void *fn()` & multi-decl `void f1(), f2();` */
        "void *ptr_fn69() { return (void *)0; }\n"
        "void f_m1_69(), f_m2_69();\n"
        "int g_eq_fn69 = sizeof(int);\n"
        "void main(void) { (void)ptr_fn69(); }\n",
        /* Implicit-int `main() {}` at token 0 + `(void)` call/proto */
        "main() {}",
        "struct FP69 { int (*zfn69)(int); };\n"
        "int zfn69();\n"
        "int zfn69(void) { struct FP69 s = {0}; (void)zfn69; "
        "return s.zfn69 ? s.zfn69(1) : 0; }\n",
        "_Countof(a);", "max_align_t g_top_ma69;",
        "struct MultiFam69 { char a[], b[]; char c[0 + 1]; char d[0], e[0]; };",
        "int f4_69(); int fvp_69(); int f1_69();\n"
        "void call_4v69(int xxxx) { f4_69(xxxx); fvp_69(void + 1); f1_69(1); "
        "}\n",
        "struct FB69 { int a; char b[]; };\n"
        "void fb69(void) { int x = { 1; }; (void)x; }\n",
        "void work(void);\n"
        "__declspec(noreturn) int main(void) { work(); }\n",
        "typedef struct { union { int same_u69; }; } TdA69;\n"
        "typedef struct { union { int same_u69; }; } TdB69;\n"
        "void f_tdu69(TdB69 b) { b.same_u69 = 1; }\n",
        "void f_td69(void){int size_t[2]={[1]=7};(void)size_t;}",
        "void fv_id69(void) { int va_copy = 1; (void)va_copy; }\n"
        "int g_call69 = fv_id69_init();\n"
        "typedef int main(void);",
        "int main(void);\n"
        "int bad_af69() )",
        "int main(void) { int x = 0; (void)x; [[unused]] }",
        "int main(void) { [[unused]] }",
        "int main(void) {\n#ifdef M_PP69\n#endif\n [[unused]] return\n"
        "#ifdef M_PP69B\n#endif\n 0; }\n",
        "int main(void) { ; }", "int main(void) { x69; }",
        "int main(int *p, char **v) { (void)v; *p = 1; }",
        "int main(void) { int x; x = 1; }",
        "[[unused]] _Noreturn void die1(void);\n"
        "_Noreturn void die2(void) { for (;;) {} }\n"
        "void work(void);\n"
        "int main(void) { work(); }\n",
        /* Local struct with FAM inside nested scope + pointers/arrays/static */
        "void f_local_fam69(void) {\n"
        "  { struct LocF69 { int a; char b[]; };\n"
        "    static struct LocF69 st_f;\n"
        "    struct LocF69 *ptr_f = &st_f;\n"
        "    typedef struct LocF69 TdLocF69;\n"
        "    struct LocF69 lf1, lf2;\n"
        "    (void)ptr_f; (void)lf1; (void)lf2;\n"
        "  }\n"
        "}\n",
        /* Non-zero / float / malformed struct brackets & static_assert edges */
        "struct BadBr69 { int a[1.0]; int b[2]; };\n"
        "static_assert; static_assert(); _Static_assert(1"};
    size_t ei;
    for (ei = 0; ei < sizeof(k_edge_69) / sizeof(k_edge_69[0]); ei++) {
      static const cdd_target_msvc_profile_t k_ep[3] = {
          CDD_TARGET_PROFILE_MSVC_MODERN, CDD_TARGET_PROFILE_MSVC_LEGACY,
          CDD_TARGET_PROFILE_ISO_C89};
      for (pi = 0; pi < 3; pi++) {
        memset(&cfg, 0, sizeof(cfg));
        cfg.target_profile = k_ep[pi];
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_edge_69[ei]), &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        if (pi == 1 && (ei == 4 || ei == 8 || ei == 10)) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
          if (ei == 4) {
            /* Already has `return`, no second `return 0;` appended */
            ASSERT(strstr(out, "return 0;") == NULL);
          } else if (ei == 8) {
            ASSERT(strstr(out, "#if !defined(_MSC_VER)") != NULL);
          } else if (ei == 10) {
            ASSERT(strstr(out, "void *ptr_fn69(void)") != NULL);
            ASSERT(strstr(out, "return 0; }") == NULL);
          }
          free(out);
          out = NULL;
        }
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
    /* Truncated post-parse EOF tokens for 6.9 helpers */
    {
      static const char *const k_trunc_69[] = {
          "void ft1(void) { _Countof(a); }",
          "static_assert(1);",
          "struct FT3 { char a[]; };",
          "struct FT4 { char a[0]; };",
          "void ft5(void) { va_copy(a, b); }",
          "int ft6(); void ft6_u(void) { ft6(); (void)ft6; }",
          "int fve_69(); void cve69(void) { fve_69(void); }",
          "struct F7{int a;char b[];};void f7(void){struct F7 q;q;}",
          "int main(void) {}"};
      for (ei = 0; ei < sizeof(k_trunc_69) / sizeof(k_trunc_69[0]); ei++) {
        size_t orig_sz, cut;
        for (pi = 0; pi < 2; pi++) {
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_trunc_69[ei]), &tree));
          orig_sz = tree->base_tokens->size;
          for (cut = 1; cut < orig_sz; cut++) {
            cdd_cst_tree_t *t2 = NULL;
            size_t wi;
            ASSERT_EQ(
                CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_trunc_69[ei]), &t2));
            for (wi = cut; wi < orig_sz; wi++) {
              t2->base_tokens->tokens[wi].length = 0;
              t2->base_tokens->tokens[wi].kind = CDD_TOKEN_OTHER;
            }
            memset(&cfg, 0, sizeof(cfg));
            cfg.target_profile = (pi == 0) ? CDD_TARGET_PROFILE_MSVC_MODERN
                                           : CDD_TARGET_PROFILE_MSVC_LEGACY;
            ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(t2, &cfg));
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(t2));
          }
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
        }
      }
    }
  }

#ifdef CDD_BUILD_TESTS
  /* 4. Fault-injection sweep across all 6.9 paths (Modern & Legacy C89) */
  {
    static const char *const k_faults_69[] = {
        "#include <stdcountof.h>\n"
        "#define M_MA69 max_align_t\n"
        "WRAP_PTR_69(int *) g_atp69;\n"
        "static_assert(sizeof(int) >= 2);\n"
        "typedef struct FNode69 { int lv; char d[]; } FNode69;\n"
        "struct ZF69 { int a; int b[0]; };\n"
        "int ff_mod69(FNode69 o) {\n"
        "  int a[3] = {1, 2, 3};\n"
        "  max_align_t m = {0};\n"
        "  FNode69 q;\n"
        "  FNode69 q2 = {0};\n"
        "  FNode69 q3 = o;\n"
        "  q.lv = (int)_Countof(a) + (int)countof(a);\n"
        "  return q.lv + q2.lv + q3.lv + (int)sizeof(m);\n"
        "}\n",
        "#include <stdarg.h>\n"
        "struct V69 { _Static_assert(1, \"v\"); int d; };\n"
        "struct CF69 { int h; char t[]; int z[0]; };\n"
        "_Noreturn void die69(int s);\n"
        "void helper69();\n"
        "void helper69(void);\n"
        "void helper69() { max_align_t m; (void)m; }\n"
        "int vfn69(int n, ...) {\n"
        "  va_list a, b; va_start(a, n); va_copy(b, a);\n"
        "  va_end(b); va_end(a); helper69(); return n;\n"
        "}\n"
        "int main() { if (vfn69(1, 2) < 0) die69(1); helper69(); }\n",
        "_Noreturn void die69b(int s); int main() { lbl69: die69b(0); }\n",
        ("int sha3_td69(int s) { enum { NR69 = 2 }; s++; typedef int T69; "
         "static const T69 a[NR69] = { 1, 2 }; return a[0] + s; }\n")};
    size_t fi;
    for (fi = 0; fi < sizeof(k_faults_69) / sizeof(k_faults_69[0]); fi++) {
      int fk;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = (fi == 0) ? CDD_TARGET_PROFILE_MSVC_MODERN
                                     : CDD_TARGET_PROFILE_MSVC_LEGACY;
      for (fk = 1; fk <= 2500; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_69[fi]), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 200; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_69[fi]), &tree));
        g_cdd_sem_fail_step = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_sem_fail_step;
        g_cdd_sem_fail_step = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 250; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_69[fi]), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 200; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_69[fi]), &tree));
        g_gnu_replace_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 600; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_69[fi]), &tree));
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
  }
#endif

  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_C_LOWERING_WS4_DCE_P2_H */
