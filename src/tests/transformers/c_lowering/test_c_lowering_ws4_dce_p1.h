/**
 * @file test_c_lowering_ws4_dce_p1.h
 * @brief WS4 hoisting, const-folding, string arrays, compound literals, and
 * designated initializer tests.
 */
#ifndef TEST_CDD_TRANSFORM_C_LOWERING_WS4_DCE_P1_H
#define TEST_CDD_TRANSFORM_C_LOWERING_WS4_DCE_P1_H

/* clang-format off */
#include "transformers/c_lowering/test_c_lowering_ws3_hygiene.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Verifies Workstream 4 sections 6.1 through 6.4: inter-pass reparsing
 * after nested non-constant aggregate decomposition and multi-declarator comma
 * splitting, `-I` header `#define` macro types, syntactic `IDENT1 IDENT2` /
 * `IDENT1 * IDENT2` hoisting, label/`case`/`default` hoisting, `#if`/`#elif`/
 * `#else` guard coalescing, split-brace `#ifdef` functions, `const` array &
 * top-level pointer `const` stripping, and 1D/2D narrow/wide string-initialized
 * array hoisting + OOM/step fault injection.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_ws4_61_64_hoisting_const_and_str_arrays(void) {
  static const char k_hdr_b[] =
      "#include \"c_low_ws4_hdr_a.h\"\n"
      "#define _OBSTACK_CHUNK_SIZE_T size_t\n"
      "#define RE_TRANSLATE_TYPE unsigned char *\n"
      "#define STRUCT_INNER_PTR const struct Ws4In *\n"
      "#define NON_TYPE_STMT_MAC ws4_nop()\n"
      "#define HDR_DESIG_ENT(v) { .x = (v), .y = 1 }\n"
      "#define BAD_STAR_MAC *int\n"
      "#define DANGLING_TAG_MAC struct\n"
      "#define PUNCT_MAC int + 1\n";
  static const char k_hdr_a[] = "#include \"c_low_ws4_hdr_b.h\"\n"
                                "#include <c_low_ws4_hdr_b.h>\n"
                                "#define ALIAS_CHUNK_T _OBSTACK_CHUNK_SIZE_T\n";
  static const char *const k_ws4_chunks[] = {
      "#include \"c_low_ws4_hdr_a.h\"\n"
      "#include <nonexistent_ws4_hdr.h>\n"
      "struct Ws4In { int x; int y; };\n"
      "struct Ws4Out { struct Ws4In in; int z; };\n"
      "struct timespec_m { long sec; long nsec; };\n"
      "struct timeval_m { long sec; long usec; };\n"
      "typedef const char *cstr_td_t;\n"
      "enum Ws4E { WS4_EVAL = 2 };\n"
      "void ws4_nop(void);\n"
      "const struct Ws4In *ws4_find(const struct Ws4In *k);\n",
      "int ws4_fn1(int a, int b, const char *p0, const char *p1) {\n"
      "  char top_par[] = (\"top\");\n"
      "  char top_non_str[] = (1 ? \"x\" : \"y\");\n"
      "  const struct Ws4In k_cst = { 1, 2 }, k_mut = { a, b };\n"
      "  const struct Ws4Out o1 = { { a, b }, a + b };\n"
      "  const struct Ws4In k_ref = { a, b }, *found = ws4_find(&k_ref);\n"
      "  const char *const ptrs[2] = { p0, p1 };\n",
      "  struct Ws4Out o2 = { .in = (struct Ws4In){ a, b }, .z = 3 };\n"
      "  struct BlkIn { int u; };\n"
      "  typedef struct { struct BlkIn bi; int w; } BlkOutTd;\n"
      "  BlkOutTd const bo = { { a }, b };\n"
      "  return (int)top_par[0] + (int)top_non_str[0] + o1.z + bo.w +\n"
      "         (found != 0) + k_cst.x + k_mut.y + (ptrs[0] != 0) + o2.in.x;\n"
      "}\n",
      "int ws4_fn2(int a, int b, must *mp) {\n"
      "  ws4_nop();\n"
      "  RE_TRANSLATE_TYPE xlat = 0;\n"
      "  ALIAS_CHUNK_T csz = 16;\n"
      "  STRUCT_INNER_PTR sip = 0;\n"
      "  awk_value_t result;\n"
      "  awk_value_t const res_init = 1;\n"
      "  awk_value_t res_arr[2];\n"
      "  must *lmp = mp;\n"
      "  must *const cmp = mp;\n"
      "  a * b;\n"
      "  WS4_EVAL * a;\n"
      "  ws4_nop * 0;\n"
      "  NON_TYPE_STMT_MAC;\n",
      "  for (idx_t idx = 0; idx < 2; idx++) { a += (int)idx; }\n"
      "  for (must *it = mp; it != 0; it++) { b++; }\n"
      "  { ws4_nop(); }\n"
      "  xo_ssize_t rc_xo = 1;\n"
      "  if (a > 0)\n"
      "    ws4_nop();\n"
      "  uintmax_t um = 2;\n"
      "lbl_one:\n"
      "  int after_lbl_init = 1;\n"
      "lbl_two:\n"
      "  int after_lbl_uninit;\n"
      "  after_lbl_uninit = 2;\n"
      "lbl_three:\n"
      "  typedef int lbl_td_t;\n"
      "  lbl_td_t after_td = 3;\n",
      "  switch (a) {\n"
      "  case (1 ? 1 : 0):\n"
      "    int sw_a = 3;\n"
      "    b += sw_a;\n"
      "    break;\n"
      "  default:\n"
      "    int sw_b;\n"
      "    sw_b = 4;\n"
      "    b += sw_b;\n"
      "    break;\n"
      "  }\n"
      "  _Static_assert(sizeof(int) >= 2, \"int_ok\");\n"
      "  static_assert(sizeof(char) == 1);\n"
      "  (void)xlat; (void)csz; (void)sip; (void)result; (void)res_init;\n"
      "  (void)res_arr; (void)lmp; (void)cmp; (void)rc_xo; (void)um;\n"
      "  return a + b + after_lbl_init + after_lbl_uninit + after_td;\n"
      "}\n",
      "int ws4_fn3(int a, int b) {\n"
      "  int outer_i = 0;\n"
      "  ws4_nop();\n"
      "#ifdef HAVE_CLOCK_GETTIME\n"
      "  struct timespec_m the_time;\n"
      "  the_time.sec = a;\n"
      "  int g_coal = 1;\n"
      "  for (int mux_i = 0; mux_i < 1; mux_i++) { a += mux_i; }\n"
      "  for (int outer_i = 0; outer_i < 1; outer_i++) {\n"
      "    for (idx_t outer_i = 0; outer_i < 1; outer_i++) { b++; }\n"
      "  }\n"
      "#elif defined(HAVE_GETTIMEOFDAY)\n"
      "  struct timeval_m the_time;\n"
      "  the_time.usec = b;\n",
      "#else\n"
      "  long the_time = 0;\n"
      "  for (long mux_i = 0; mux_i < 1; mux_i++) { b += (int)mux_i; }\n"
      "#endif\n"
      "#ifdef EMPTY_IF_BR\n"
      "  ws4_nop();\n"
      "#elif defined(MID_EMPTY_ELIF)\n"
      "  ws4_nop();\n"
      "#else\n"
      "  int else_only_decl = 9;\n"
      "  a += else_only_decl;\n"
      "#endif\n",
      "#ifdef FOO_SP\n"
      "  if (a > 0) {\n"
      "#elif defined(BAR_SP)\n"
      "  if (b > 0) {\n"
      "#else\n"
      "  if (a == 0) {\n"
      "#endif\n"
      "    ws4_nop();\n"
      "    int in_sp = 5;\n"
      "    a += in_sp;\n"
      "  }\n"
      "  int after_sp = 6;\n"
      "  (void)outer_i; (void)g_coal; (void)the_time;\n"
      "  return a + b + after_sp;\n"
      "}\n",
      "int ws4_fn4(int n) {\n"
      "  while (n > 0) {\n"
      "    n--;\n"
      "    const unsigned long backlight_ioctls[3] = { 1UL, 2UL, 3UL };\n"
      "    unsigned char const dummy[4] = { 1, 2, 3, 4 };\n"
      "    __const int gc1[2] = { 1, 2 };\n"
      "    __const__ int gc2[2] = { 3, 4 };\n"
      "    const unsigned int table[2][4] = {\n"
      "      { 1, 2, 3, 4 }, { 5, 6, 7, 8 }\n"
      "    };\n"
      "    const char *argv_p[3] = { \"a\", \"b\", 0 };\n",
      "    const char *const names_cp[2] = { \"u\", \"v\" };\n"
      "    const char *const p_scalar = \"hi\";\n"
      "    char buf16[16] = \"\";\n"
      "    char buf4[4] = \"abcd\";\n"
      "    char tag[] = \"BSD\";\n"
      "    const char msg[] = \"hello\" \" \" \"world\\n\";\n"
      "    signed char esc[] = "
      "(\"a\\101\\x42\\u0043\\U00000044\\\n\\\r\nz\");\n"
      "    unsigned char br_s[] = { \"hi\", };\n"
      "    char empty_br[2] = { };\n",
      "    wchar_t ws[] = L\"hi\";\n"
      "    char16_t u16s[] = u\"ab\" u\"c\";\n"
      "    char32_t u32s[] = U\"xy\";\n"
      "    char u8s[] = u8\"ok\";\n"
      "    char names2d[2][8] = { \"foo\", \"bar\" };\n"
      "    cstr_td_t ptr_arr[] = { \"only_ptr\" };\n",
      "    if (backlight_ioctls[0] && dummy[0] && gc1[0] && gc2[0] &&\n"
      "        table[1][3] && argv_p[0] && names_cp[0] && p_scalar &&\n"
      "        buf16[15] == 0 && buf4[3] == 'd' && tag[2] == 'D' &&\n"
      "        msg[11] == '\\n' && esc[0] == 'a' && br_s[1] == 'i' &&\n"
      "        empty_br[0] == 0 && ws[0] && u16s[2] && u32s[1] && u8s[0] &&\n"
      "        names2d[1][0] == 'b' && ptr_arr[0]) {\n"
      "      buf16[0] = 'X';\n"
      "    }\n"
      "  }\n"
      "  return n;\n"
      "}\n"};
  char full_src[8192];
  size_t ci;
  size_t woff = 0;
  const char *inc_d[1];
  FILE *hf = NULL;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  hf = fopen("c_low_ws4_hdr_b.h", "wb");
  ASSERT(hf != NULL);
  ASSERT_EQ(strlen(k_hdr_b), fwrite(k_hdr_b, 1, strlen(k_hdr_b), hf));
  ASSERT_EQ(0, fclose(hf));

  hf = fopen("c_low_ws4_hdr_a.h", "wb");
  ASSERT(hf != NULL);
  ASSERT_EQ(strlen(k_hdr_a), fwrite(k_hdr_a, 1, strlen(k_hdr_a), hf));
  ASSERT_EQ(0, fclose(hf));

  for (ci = 0; ci < sizeof(k_ws4_chunks) / sizeof(k_ws4_chunks[0]); ci++) {
    size_t clen = strlen(k_ws4_chunks[ci]);
    ASSERT(woff + clen + 1 < sizeof(full_src));
    memcpy(full_src + woff, k_ws4_chunks[ci], clen);
    woff += clen;
  }
  full_src[woff] = '\0';

  inc_d[0] = ".";
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  cfg.target_c89 = 1;
  cfg.include_dirs = inc_d;
  cfg.num_include_dirs = 1;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(full_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

  /* 6.1 assertions: nested decomposition, const strip, dependent ordering */
  ASSERT(strstr(out, "o1.in.x = a;") != NULL);
  ASSERT(strstr(out, "o1.in.y = b;") != NULL);
  ASSERT(strstr(out, "bo.bi.u = a;") != NULL);
  ASSERT(strstr(out, "const struct Ws4In k_cst = { 1, 2 };") != NULL);
  {
    const char *p_kref = strstr(out, "k_ref.x = a;");
    const char *p_fnd = strstr(out, "found = ws4_find(&k_ref);");
    ASSERT(p_kref != NULL && p_fnd != NULL && p_kref < p_fnd);
  }
  ASSERT(strstr(out, "const char *ptrs[2]") != NULL);
  ASSERT(strstr(out, "const char *const ptrs") == NULL);

  /* 6.2 assertions: macro types, syntactic decls, labels, PP guards, split */
  ASSERT(strstr(out, "RE_TRANSLATE_TYPE xlat;") != NULL);
  ASSERT(strstr(out, "ALIAS_CHUNK_T csz;") != NULL);
  ASSERT(strstr(out, "awk_value_t result;") != NULL);
  ASSERT(strstr(out, "must *lmp;") != NULL);
  ASSERT(strstr(out, "const must *cmp;") == NULL);
  ASSERT(strstr(out, "must *cmp;") != NULL);
  ASSERT(strstr(out, "idx_t idx;") != NULL);
  ASSERT(strstr(out, "xo_ssize_t rc_xo;") != NULL);
  ASSERT(strstr(out, "uintmax_t um;") != NULL);
  ASSERT(strstr(out, "lbl_two:\n  ;") != NULL ||
         strstr(out, "lbl_two: ;") != NULL);
  ASSERT(strstr(out, "__cdd_for_mux_i") == NULL);
  ASSERT(strstr(out, "int after_sp;") != NULL);
  ASSERT(strstr(out, "int in_sp;") != NULL);

  /* 6.3 assertions: const array & pointer const stripping + 2D byte copy */
  ASSERT(strstr(out, "unsigned long backlight_ioctls[3];") != NULL);
  ASSERT(strstr(out, "const unsigned long backlight_ioctls") == NULL);
  ASSERT(strstr(out, "unsigned char dummy[4];") != NULL);
  ASSERT(strstr(out, "unsigned int table[2][4];") != NULL);
  ASSERT(strstr(out, "const char *argv_p[3];") != NULL);
  ASSERT(strstr(out, "const char *names_cp[2];") != NULL);
  ASSERT(strstr(out, "const char *p_scalar;") != NULL);
  ASSERT(strstr(out, "table[__cdd_k_") == NULL);

  /* 6.4 assertions: string array sizing, zero illegal array `=`, 2D copy */
  ASSERT(strstr(out, "char top_par[] = \"top\";") != NULL);
  ASSERT(strstr(out, "char tag[4];") != NULL);
  ASSERT(strstr(out, "char msg[13];") != NULL);
  ASSERT(strstr(out, "signed char esc[7];") != NULL);
  ASSERT(strstr(out, "unsigned char br_s[3];") != NULL);
  ASSERT(strstr(out, "wchar_t ws[3];") != NULL);
  ASSERT(strstr(out, "char16_t u16s[4];") != NULL);
  ASSERT(strstr(out, "char32_t u32s[3];") != NULL);
  ASSERT(strstr(out, "char u8s[3];") != NULL);
  ASSERT(strstr(out, "buf16 = \"\"") == NULL);
  ASSERT(strstr(out, "names2d[__cdd_k_") == NULL);
  ASSERT(strstr(out, "cstr_td_t ptr_arr[1];") != NULL);

  C_CDD_FREE(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Direct macro-type, include-hop, and edge-case branch coverage */
  {
    static const char *const k_hop_hdrs[7] = {
        "#include \"c_low_ws4_h1.h\"\n#include MACRO_H\n#include \"\"\n",
        "#include \"c_low_ws4_h2.h\"\n#include \"unterm\r\n",
        "#include \"c_low_ws4_h3.h\"\n#include \"unterm2\n",
        "#include \"c_low_ws4_h4.h\"\n",
        "#include \"c_low_ws4_h5.h\"\n",
        "#include \"c_low_ws4_h6.h\"\n",
        "#include \"c_low_ws4_h0.h\"\n#define WS4_HOP6_TY int\n"};
    static const char k_mac_e1[] =
        "#include \"c_low_ws4_h0.h\"\n"
        "#include \""
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.h"
        "\"\n"
        "#define M_D0 M_D1\n"
        "#define M_D1 M_D2\n"
        "#define M_D2 M_D3\n"
        "#define M_D3 M_D4\n"
        "#define M_D4 int\n"
        "#define M_EMPTY\n"
        "#define M_STAR_BAD *int\n"
        "#define M_TAG_STAR struct *\n"
        "#define M_WORD_TAG_STAR const struct *\n";
    static const char k_mac_e2[] =
        "#define M_TAG_END union\n"
        "#define M_WORD_TAG_END const struct\n"
        "#define M_TAB_TY unsigned\tint\n"
        "#define M_PUNCT int +\n"
        "#define M_FUNC(x) int\n"
        "#define M_STRUCT_OK struct Ws4EdgeS *\n"
        "#define M_OUT_AGG struct Ws4EdgeS\n"
        "#define M_LONG_W "
        "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz"
        "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz\n"
        "enum Ws4EdgeE { WS4_EE0 = 1 };\n"
        "#define M_ENUM_TY enum Ws4EdgeE\n"
        "typedef int u32;\n"
        "#define M_U32 u32\n";
    static const char k_mac_e3[] =
        "struct Ws4EdgeS { int v; int w; };\n"
        "typedef struct Ws4EdgeS Ws4EdgeTd;\n"
        "#define M_TD_OK const Ws4EdgeTd *\n"
        "int f_m_edges(int x, const char *p0, const char *p1) {\n"
        "  char top_p1[] = (\"a\"), top_p2[] = (\"b\");\n"
        "  char top_ns[] = (p0[0]);\n"
        "  struct Ws4EdgeS kz0 = { .v = 0 }, kz1 = { x, 1 };\n"
        "  const int ca1[2] = { x, 1 }, *const cap2[2] = { p0, p1 };\n"
        "  M_OUT_AGG mo = { x, 2 };\n"
        "  Ws4EdgeTd __const eo1 = { x, 3 };\n"
        "  Ws4EdgeTd __const__ eo2 = { x, 4 };\n";
    static const char k_mac_e4[] =
        "  x++;\n"
        "#undef\n"
        "#define BLK_ALIAS M_ENUM_TY\n"
        "#define BLK_FN_A M_FUNC\n"
        "#define BLK_SELF_F(z) int\n"
        "#define BLK_USE_F BLK_SELF_F\n"
        "  BLK_ALIAS ba = WS4_EE0;\n"
        "  BLK_FN_A(1) bf = 0; BLK_USE_F(1) bf2 = 0;\n"
        "  M_TAB_TY tu = 1; M_U32 u3v = 2;\n"
        "  M_STRUCT_OK p1s = 0; M_TD_OK p2s = 0;\n"
        "  M_D0(x); M_EMPTY; M_STAR_BAD; M_TAG_STAR; M_WORD_TAG_STAR;\n"
        "  M_TAG_END; M_WORD_TAG_END; M_LONG_W; M_PUNCT 1; M_FUNC(1) y = 2;\n";
    static const char k_mac_e5[] =
        "  must **mpp = 0; must *mp1, *mp2; must *mp3; must *mpa[2];\n"
        "  must *(not_id2); awk_value_t av1, av2;\n"
        "  int ma = 1, mt[2][2] = { { 1, 2 }, { 3, 4 } };\n"
        "  char p_expr = (\"a\")[0];\n"
        "  char b_expr[2] = { \"a\"[0], 0 };\n"
        "  char s_oct1[] = \"\\1\\12\\x41g\\u041\\U000041\\r9\";\n"
        "  switch (x) { case 1 ? 2 : 3: x++; break; default: ; }\n";
    static const char k_mac_e6[] =
        "#ifdef FOO_SP2\n  if (x > 0) { ws4_nop();\n#else\n  if (x < 0) "
        "{\n#endif\n"
        "    int sp2_v = 1; x += sp2_v; }\n"
        "  (void)top_p1; (void)top_p2; (void)top_ns; (void)kz0; (void)kz1;\n"
        "  (void)ca1; (void)cap2; (void)mo; (void)eo1; (void)eo2; (void)ba;\n"
        "  (void)bf; (void)bf2; (void)tu; (void)u3v; (void)p1s; (void)p2s;\n"
        "  (void)y; (void)mpp; (void)mp1; (void)mp2; (void)mp3; (void)mpa;\n"
        "  (void)av1; (void)av2; (void)ma; (void)mt; (void)p_expr;\n"
        "  (void)b_expr; (void)s_oct1;\n"
        "  return x;\n}\n";
    char mac_edges[4096];
    const char *inc_mix[2];
    cdd_transform_config_t cfg_sdir;
    int hi;
    for (hi = 0; hi < 7; hi++) {
      char hnm[32];
      CDD_SNPRINTF(hnm, sizeof(hnm), "c_low_ws4_h%d.h", hi);
      hf = fopen(hnm, "wb");
      ASSERT(hf != NULL);
      ASSERT_EQ(strlen(k_hop_hdrs[hi]),
                fwrite(k_hop_hdrs[hi], 1, strlen(k_hop_hdrs[hi]), hf));
      ASSERT_EQ(0, fclose(hf));
    }
    CDD_SNPRINTF(mac_edges, sizeof(mac_edges), "%s%s%s%s%s%s", k_mac_e1,
                 k_mac_e2, k_mac_e3, k_mac_e4, k_mac_e5, k_mac_e6);
    inc_mix[0] = "";
    inc_mix[1] = ".";
    memset(&cfg_sdir, 0, sizeof(cfg_sdir));
    cfg_sdir.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg_sdir.target_c89 = 1;
    cfg_sdir.include_dirs = inc_mix;
    cfg_sdir.num_include_dirs = 2;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(mac_edges), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg_sdir));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Also exercise `tree->source_dir != NULL`, `""`, and `NULL` cfg */
    memset(&cfg_sdir, 0, sizeof(cfg_sdir));
    cfg_sdir.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg_sdir.target_c89 = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(mac_edges), &tree));
    tree->source_dir = ".";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg_sdir));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    cfg_sdir.include_dirs = inc_mix;
    cfg_sdir.num_include_dirs = 2;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(mac_edges), &tree));
    tree->source_dir = "";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg_sdir));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    cfg_sdir.num_include_dirs = 0;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(mac_edges), &tree));
    tree->source_dir = "";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg_sdir));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Exercise `unterm_eof` inside `c_lower_legacy_passes` with source_dir */
    {
      struct c_lowering_ctx_t nctx;
      memset(&nctx, 0, sizeof(nctx));
      memset(&cfg_sdir, 0, sizeof(cfg_sdir));
      cfg_sdir.target_profile = CDD_TARGET_PROFILE_WATCOM;
      cfg_sdir.target_c89 = 1;
      nctx.config = &cfg_sdir;
      nctx.is_legacy_c89 = 1;
      nctx.is_iso_c89 = 1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                                 "#include \"c_low_ws4_h0.h\"\n"
                                                 "#include \"unterm_eof"),
                                             &tree));
      tree->source_dir = ".";
      nctx.tree = tree;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &nctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, c_lower_legacy_passes(&nctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(nctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Malformed/truncated syntactic decl heads, deep PP stacks, and edges */
    {
      static const char *const k_trunc_ws4[] = {
          "void f(void) { for (must *; 0; ) {} }",
          "void f(void) { for (must const; 0; ) {} }",
          "void f(void) { default; }",
          "void f(void) { default }",
          "void f(void) { case 1 }",
          "void f(int *a) { switch (a[0]) { case a[0]: case ): a[0]++; } }",
          "void f(int x) { x++; { int y; } }",
          "void f(int x) { x++; if (x) { int y; } }",
          "void f(int x) { x++; do { int y; } }",
          "void f(int x) { x++; typedef struct { int a; } LocTd; LocTd z; }",
          "void f(int x) { x++; int : 0; must *mp_fn(void); }",
          "void f(void) { char p[] = (\"a\" + (1, 2)); char q[] = (\"a\") + 1; "
          "}",
          "void f(int x) { x++; char e1[] = ; int u1[] = x; int u2[] = { }; }",
          "void f(int x) { x++;\n#else\n int s = 1;\n#endif\n }",
          "void f(int x) {\n"
          "#if 1\n#elif 1\n#elif 1\n#elif 1\n#elif 1\n#elif 1\n#elif 1\n"
          "#elif 1\n#elif 1\n int b9 = x;\n#endif\n }",
          "void f(int x) {\n"
          "#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n"
          "#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#if 1\n#elif 1\n"
          "  { for (int b17 = 0; b17 < x; b17++) {\n"
          "#if 1\n    for (int d18 = 0; d18 < x; d18++) {}\n#endif\n  } }\n"
          "#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n"
          "#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n"
          "#endif\n}",
          "void f(int x) {\n"
          "#ifdef A\n  for (int sb = 0; sb < x; sb++) {}\n"
          "  for (int sb = 0; sb < x; sb++) {}\n#endif\n"
          "#ifndef B\n  for (int gb = 0; gb < x; gb++) {}\n#endif\n"
          "#ifdef C\n  for (int gb = 0; gb < x; gb++) {}\n#endif\n"
          "  int ci = 0;\n#else\n#endif\n"
          "  for (int ci = 0; ci < x; ci++) { for (int no_s) {} for (ci) {} "
          "}\n}",
          "void f(int x) {\n"
          "#ifdef SPO\n  if (x > 0) {\n#ifdef SPI\n#endif\n"
          "#else\n  if (x < 0) {\n#pragma pack()\n#endif\n"
          "#ifdef POST_SP\n    int pv = 1;\n#endif\n    x++; int v = 1; }\n}",
          "#include \"c_low_ws4_hdr_b.h\"\n"
          "struct Ws4In { int x; int y; };\n"
          "enum { ws4_low_e = 5 };\n"
          "typedef int my_cast_td_t;\n"
          "static const struct Ws4In g_htab[] = { HDR_DESIG_ENT(2) };\n"
          "void f(void) { struct Ws4In c = { (my_cast_td_t)ws4_low_e, 2 }; "
          "(void)c; (void)g_htab; }",
          "struct Ws4Tmp { int a; };\n"
          "struct Ws4OnlyIn { struct Ws4Tmp in; };\n"
          "void f(int x, const char *p0, const char *p1) {\n"
          "  [[maybe_unused]] const struct Ws4Tmp w0 = { 1 }, w1 = { x };\n"
          "  struct Ws4OnlyIn dz0 = { { 0 }, x }, dz1 = { { x } };\n"
          "  const char *const cp0[2] = { \"a\", \"b\" }, *const cp1[2] = { "
          "p0, p1 };\n"
          "  (void)w0; (void)w1; (void)dz0; (void)dz1; (void)cp0; "
          "(void)cp1;\n}",
          "void f(void) { int u = (union UnkExtU){ 1 }.k + (struct UnkExtS){ 1 "
          "}.k; (void)u; }",
          "void f(int x) {\n"
          "  x++;\n"
          "  char p2[] = (\"a\") + 0; char p3[] = (\"a\") + (\"b\");\n"
          "  char sw[] = \"a\" inline \"b\";\n"
          "  char sl[] = L \"b\"; char sx[] = xx\"b\";\n"
          "  char s1c[] = x\"b\"; char s3c[] = xyz\"b\";\n"
          "  char se0[] = \"a\\\"\"; char se1[] = \"a\\0!\";\n"
          "  char se2[] = \"a\\09\"; char se3[] = \"a\\777\";\n"
          "  char se4[] = \"a\\u04g\"; char se5[] = \"a\\\r\";\n"
          "  char se6[] = \"a\\\rx\"; char se7[] = \"a\\7\";\n"
          "  char se8[] = \"a\\x41\"; char se9[] = \"a\\u004\";\n}",
          "#define M_FN_AGG(a) a\n#define M_EMP_AGG\n"
          "void f(int x) { int a = (const M_FN_AGG){ x }; int b = (const "
          "M_EMP_AGG){ x }; (void)a; (void)b; }",
          "void f(void) {\nint x = 1;\nx++;\n"
          "#ifdef "
          "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
          "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
          "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
          "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n"
          "int y = 2;\n#endif\n}"};
      size_t ti;
      cdd_transform_config_t cfg_iso;
      memset(&cfg_iso, 0, sizeof(cfg_iso));
      cfg_iso.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      cfg_iso.target_c89 = 1;
      cfg_iso.include_dirs = inc_d;
      cfg_iso.num_include_dirs = 1;
      for (ti = 0; ti < sizeof(k_trunc_ws4) / sizeof(k_trunc_ws4[0]); ti++) {
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_trunc_ws4[ti]), &tree));
        if (ti >= 6 && ti <= 8 && tree->base_tokens->size >= 4) {
          tree->base_tokens->tokens[tree->base_tokens->size - 2].kind =
              CDD_TOKEN_SEMICOLON;
        }
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg_iso));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }

#ifdef CDD_BUILD_TESTS
    /* Compact header-free + subdir-header micro-snippet fault sweeps hitting
       every error check in `c_lower_legacy_passes`! */
    {
      static const char *const k_micro_faults[] = {
          "#include \"c_low_ws4_sub/sub.h\"\nint g_hdr_only;\n",
          "struct FsS { int a; };\n"
          "void fm_sp1(int a) { const struct FsS k0 = { 1 }, k1 = { a }; "
          "(void)k0; (void)k1; }\n",
          "struct FsS { int a; };\n"
          "void fm_sp2(int a) { struct FsS k0 = { a }, k1 = { 1 }; (void)k0; "
          "(void)k1; }\n",
          "void fm_sa(void) { _Static_assert(1, \"ok\"); }\n",
          "#define ALIAS_M0 size_t\n"
          "#define LOC_M1 ALIAS_M0\n"
          "struct FsS { int a; int b; };\n"
          "int fm1(int a, int b) {\n"
          "  const int ar0[2] = { a, b }, ar1[2] = { 1, 2 };\n"
          "  struct FsS clv = { .a = (struct FsS){ a, b }.a, .b = 1 };\n"
          "  return ar0[0] + ar1[0] + clv.a;\n}\n",
          "#define RE_XLAT_M unsigned char *\n"
          "int fm2(int a, must *mp) {\n"
          "  char top_par[] = (\"tp\");\n"
          "  int i = 0;\n"
          "  a += i;\n"
          "#define IN_BLK_TY RE_XLAT_M\n"
          "  IN_BLK_TY x = 0;\n"
          "  must * const * pp = 0;\n"
          "  awk_value_t const v = 1;\n"
          "#ifdef G_FOR\n  for (int gi = 0; gi < 1; gi++) {}\n#endif\n"
          "  for (int i = 0; i < 1; i++) { for (idx_t i = 0; i < 1; i++) {} }\n"
          "  int\n#ifdef PP_D\n#endif\n  ppv = 1;\n"
          "#ifdef PP_TD\n  typedef int my_td_t;\n#endif\n"
          "  return (int)top_par[0] + a + (x != 0) + (pp != 0) + (int)v + "
          "ppv;\n}\n",
          "int fm3(int n) {\n"
          "  n++;\n"
          "  char eb[2] = { };\n"
          "  char eb_c[2] = { , };\n"
          "  char s1[] = { \"hi\", };\n"
          "  char s2[] = ((\"ab\"));\n"
          "  wchar_t s3[] = L\"a\" L\"b\";\n"
          "  char s4[] = \"u\" \"v\";\n"
          "  char32_t s5[] = U\"a\";\n"
          "  char s6[] = u8\"a\";\n"
          "  char s7[] = xy\"a\";\n"
          "  return n + eb[0] + eb_c[0] + s1[0] + s2[0] + (int)s3[0] + s4[0] "
          "+\n"
          "         (int)s5[0] + s6[0] + s7[0];\n}\n"};
      size_t fsi;
      cdd_transform_config_t cfg_noinc;
      ASSERT_EQ(CDD_C_SUCCESS, makedirs("c_low_ws4_sub"));
      hf = fopen("c_low_ws4_sub/sub.h", "wb");
      ASSERT(hf != NULL);
      ASSERT_EQ(strlen(k_hdr_b), fwrite(k_hdr_b, 1, strlen(k_hdr_b), hf));
      ASSERT_EQ(0, fclose(hf));
      memset(&cfg_noinc, 0, sizeof(cfg_noinc));
      cfg_noinc.target_profile = CDD_TARGET_PROFILE_WATCOM;
      cfg_noinc.target_c89 = 1;
      for (fsi = 0; fsi < sizeof(k_micro_faults) / sizeof(k_micro_faults[0]);
           fsi++) {
        const cdd_transform_config_t *use_fcfg = (fsi == 0) ? &cfg : &cfg_noinc;
        int fk;
        for (fk = 1; fk <= 4000; fk++) {
          struct c_lowering_ctx_t lctx;
          cdd_c_error_t frc;
          int rem = 0;
          memset(&lctx, 0, sizeof(lctx));
          lctx.config = use_fcfg;
          lctx.is_legacy_c89 = 1;
          lctx.is_iso_c89 = 1;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro_faults[fsi]),
                                  &tree));
          lctx.tree = tree;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info_ex(
                                       tree, fsi == 0 ? inc_d : NULL,
                                       fsi == 0 ? 1 : 0, &lctx.sem_env));
          g_cdd_step_fail = fk;
          frc = c_lower_legacy_passes(&lctx);
          rem = g_cdd_step_fail;
          g_cdd_step_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (frc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 800; fk++) {
          struct c_lowering_ctx_t lctx;
          cdd_c_error_t frc;
          int rem = 0;
          memset(&lctx, 0, sizeof(lctx));
          lctx.config = use_fcfg;
          lctx.is_legacy_c89 = 1;
          lctx.is_iso_c89 = 1;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro_faults[fsi]),
                                  &tree));
          lctx.tree = tree;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info_ex(
                                       tree, fsi == 0 ? inc_d : NULL,
                                       fsi == 0 ? 1 : 0, &lctx.sem_env));
          g_gnu_malloc_fail = fk;
          frc = c_lower_legacy_passes(&lctx);
          rem = g_gnu_malloc_fail;
          g_gnu_malloc_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (frc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 400; fk++) {
          struct c_lowering_ctx_t lctx;
          cdd_c_error_t frc;
          int rem = 0;
          memset(&lctx, 0, sizeof(lctx));
          lctx.config = use_fcfg;
          lctx.is_legacy_c89 = 1;
          lctx.is_iso_c89 = 1;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro_faults[fsi]),
                                  &tree));
          lctx.tree = tree;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info_ex(
                                       tree, fsi == 0 ? inc_d : NULL,
                                       fsi == 0 ? 1 : 0, &lctx.sem_env));
          g_gnu_replace_fail = fk;
          frc = c_lower_legacy_passes(&lctx);
          rem = g_gnu_replace_fail;
          g_gnu_replace_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (frc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 400; fk++) {
          struct c_lowering_ctx_t lctx;
          cdd_c_error_t frc;
          int rem = 0;
          memset(&lctx, 0, sizeof(lctx));
          lctx.config = use_fcfg;
          lctx.is_legacy_c89 = 1;
          lctx.is_iso_c89 = 1;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro_faults[fsi]),
                                  &tree));
          lctx.tree = tree;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info_ex(
                                       tree, fsi == 0 ? inc_d : NULL,
                                       fsi == 0 ? 1 : 0, &lctx.sem_env));
          g_gnu_bld_fail = fk;
          frc = c_lower_legacy_passes(&lctx);
          rem = g_gnu_bld_fail;
          g_gnu_bld_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (frc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 400; fk++) {
          struct c_lowering_ctx_t lctx;
          cdd_c_error_t frc;
          int rem = 0;
          memset(&lctx, 0, sizeof(lctx));
          lctx.config = use_fcfg;
          lctx.is_legacy_c89 = 1;
          lctx.is_iso_c89 = 1;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_micro_faults[fsi]),
                                  &tree));
          lctx.tree = tree;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info_ex(
                                       tree, fsi == 0 ? inc_d : NULL,
                                       fsi == 0 ? 1 : 0, &lctx.sem_env));
          g_cdd_alloc_fail = fk;
          frc = c_lower_legacy_passes(&lctx);
          rem = g_cdd_alloc_fail;
          g_cdd_alloc_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(lctx.sem_env));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (frc == CDD_C_SUCCESS && rem > 0)
            break;
        }
      }
      remove("c_low_ws4_sub/sub.h");
      ASSERT_EQ(0, rmdir("c_low_ws4_sub"));
    }
#endif
    for (hi = 0; hi < 7; hi++) {
      char hnm[32];
      CDD_SNPRINTF(hnm, sizeof(hnm), "c_low_ws4_h%d.h", hi);
      remove(hnm);
    }
  }

  remove("c_low_ws4_hdr_a.h");
  remove("c_low_ws4_hdr_b.h");
  PASS();
}

/**
 * @brief Verifies Workstream 4 section 6.5: external unparsed struct typedef
 * compound literals (`ZSTD_outBuffer`, `ZSTD_inBuffer`, arbitrary unparsed
 * typedefs), macro-wrapped `LITERAL(Type){...}`, nested/lvalue/address-of/
 * `return` and array compound literals, multi-line `#define` compound-literal
 * helpers (`LZMA_NEXT_CODER_INIT`) and call-site expansions, static/local
 * `[TOK - FIRST] = val` and `[LO ... HI] = val` array designators, `#ifdef`
 * conditional struct field designators (`dash` `struct output`), and `{}`
 * lowering across all target profiles.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_ws4_65_compound_literals_and_desig_inits(void) {
  static const char k_hdr_65[] =
      "struct HdrFwd65 {\n#ifdef NO_SUCH_H65\n  int a;\n#endif\n};\n"
      "#define HDR_PAIR_CL (struct Pair65){ .x = 7, .y = 8 }\n"
      "#define HDR_OFF_65 (10 - 7)\n";
  static const char *const k_chunks_65[] = {
      "#include \"c_low_ws4_65.h\"\n"
      "#define LITERAL_65(T) (T)\n"
      "#define EMPTY_MAC_65\n"
      "#define EARLY_LATE_CL (struct Late65){ .a = 9 }\n"
      "enum Tok65 { TOK_FIRST_65 = 100, TOK_ADD_65 = 103, TOK_SUB_65 = 105 };\n"
      "struct Pair65 { int x; int y; };\n"
      "struct Late65 { int a; };\n"
      "struct OuterCL65 { struct Pair65 *p; int v; };\n",

      "typedef struct { void *coder; int init; long id; } lzma_next_coder65;\n"
      "#define LZMA_NEXT_CODER_INIT65 \\\n"
      "  (lzma_next_coder65){ \\\n"
      "    .coder = 0, /* comment */ \\\n"
      "    .init = 0, \\\n"
      "    .id = -1 \\\n"
      "  }\n"
      "#define LZMA_ZERO_INIT65 (lzma_next_coder65){ 0 }\n"
      "#define SCALAR_CL_MAC65 (int){ 12 }\n"
      "#define SCALAR_EMPTY_MAC65 (int){}\n",

      "#define MAKE_PAIR65(u, v) ((struct Pair65){ .x = (u), .y = (v) })\n"
      "#define MAKE_PAIR_POS65(u, v) (struct Pair65){ (u), (v) }\n"
      "#define MAKE_POLY65(u) (struct Pair65){ .x = (u) + 1, .y = 2 }\n"
      "#define MAKE_ARR_CL65(u) (const int[]){ (u), 9 }\n"
      "typedef union { int u0; long u1; } Uni65;\n"
      "#define MAKE_UNI65(u) (Uni65){ .u0 = (u) }\n"
      "#define MAKE_UNI_POS65(u) (Uni65){ (u) }\n",

      "#define DEF_ACTIVE_65 1\n"
      "struct dash_out65 {\n"
      "#ifdef USE_GLIBC_STDIO_65\n"
      "  void *stream;\n"
      "#else\n"
      "  char *nextc;\n"
      "  char *end;\n"
      "#ifndef DEF_ACTIVE_65\n"
      "  int dead_f;\n"
      "#else\n"
      "  char buf_inline[4];\n"
      "#endif\n"
      "#if 0\n"
      "  int dead_zero;\n"
      "#endif\n"
      "#if 1\n"
      "  int fd, flags;\n"
      "#endif\n"
      "#endif\n"
      "};\n",

      "struct dash_out65 g_dout65 = { .end = 0, .fd = 1, .flags = 2 };\n"
      "struct HdrFwd65 *g_hfp65;\n"
      "static struct Pair65 g_byval1 = (struct Pair65){ .y = 9, .x = 8 };\n"
      "static struct Pair65 g_byval2 = ((struct Pair65){ .y = 4, .x = 3 });\n"
      "static lzma_next_coder65 g_lz65 = LZMA_NEXT_CODER_INIT65;\n"
      "static struct Pair65 g_mp65 = MAKE_PAIR65(11, 22);\n"
      "static const int g_ops65[] = {\n"
      "  [TOK_ADD_65 - TOK_FIRST_65] = 42,\n"
      "  [TOK_SUB_65 - TOK_FIRST_65] = 99,\n"
      "  [0 ... 1] = 7,\n"
      "  [HDR_OFF_65 + 3] = 55\n"
      "};\n",

      "static const struct Pair65 g_rng_st65[] = {\n"
      "  [1 ... 2] = { .y = 6, .x = 5 }\n"
      "};\n"
      "static const int g_exprs65[] = {\n"
      "  [(+1 + 0x2 + 010 + 0b11 - 4) * 2 / 2 % 9] = 1,\n"
      "  [(1 << 2) | (8 >> 1) ^ 1 & 3] = 2,\n"
      "  [((1 < 2) + (2 <= 2) + (3 > 2) + (3 >= 3) + (1 == 1) + (1 != 2))] = "
      "3,\n"
      "  [(true && !false) ? ('b' - 'a' + '\\n' - 10 + '\\r' - 13 + '\\t' - 9 +"
      " '\\x01' + '\\01' + '\\\\' - '\\\\') : 0] = 4,\n"
      "  [(0 ? (1 + 2) : (1 || unknown_sym)) + (0 && unknown_sym)] = 5\n"
      "};\n",

      "void other_scope_fn65(void) { int ExtOtherScope65 = 1; "
      "(void)ExtOtherScope65; }\n"
      "struct Pair65 ws4_65_ret_fn(int a, int b) {\n"
      "  return (struct Pair65){ .y = b, .x = a };\n"
      "}\n"
      "int ws4_65_main(void *a, unsigned long b, char *s1, char *s2) {\n"
      "  ZSTD_outBuffer zob;\n"
      "  ZSTD_inBuffer zib;\n"
      "  UnparsedExt65 u1, u2;\n"
      "  ExtOtherScope65 u3;\n"
      "  lzma_next_coder65 lz;\n",

      "  struct OuterCL65 ocl;\n"
      "  struct Pair65 *pp;\n"
      "  const int *cip;\n"
      "  int const *icp;\n"
      "  char **cpp;\n"
      "  const char **ccpp;\n"
      "  int rng_loc[] = { [1 ... 3] = (int)b, [TOK_ADD_65 - TOK_FIRST_65] = "
      "4 };\n"
      "  struct Pair65 rng_st_loc[] = { [0 ... 1] = { (int)b, 2 }, "
      "[2 ... 3] = { 0 }, [0 ... 1].x = 9 };\n"
      "  static struct Pair65 st_loc = (struct Pair65){ .y = 2, .x = 1 };\n"
      "  static struct Pair65 s_mp65 = MAKE_PAIR65(1, 2);\n"
      "  struct Late65 lt_v;\n",

      "  zob = (ZSTD_outBuffer){ a, b, 0 };\n"
      "  zib = (ZSTD_inBuffer){ a, b, 0 };\n"
      "  u1 = (UnparsedExt65){ (int)b, 2 };\n"
      "  u2 = (UnparsedExt65){ .k = (int)b };\n"
      "  u3 = (ExtOtherScope65){ (int)b, 1 };\n"
      "  lz = LZMA_NEXT_CODER_INIT65;\n"
      "  lz = LZMA_ZERO_INIT65;\n"
      "  lt_v = EARLY_LATE_CL;\n"
      "  ocl = (struct OuterCL65){ .p = &(struct Pair65){ (int)b, 5 }, .v = "
      "LITERAL_65(struct Pair65 const){ 1, 2 }.x };\n",

      "  pp = &MAKE_PAIR65((int)b, 7);\n"
      "  pp = &(struct Pair65){ (int)b, 8 };\n"
      "  cip = (const int[]){ 1, 2, 3 };\n"
      "  icp = (int const[]){ [1 ... 2] = (int)b };\n"
      "  cpp = (char *[]){ s1, s2, 0 };\n"
      "  ccpp = (const char *const[]){ \"u\", \"v\" };\n"
      "  if (UNDECL_FLAG_65) {}\n",

      "  return ((struct Pair65){ (int)b, 3 }).x + MAKE_PAIR_POS65(1, 2).y +\n"
      "         MAKE_POLY65((int)b).x + MAKE_ARR_CL65((int)b)[0] + HDR_PAIR_CL"
      ".x + SCALAR_CL_MAC65 + SCALAR_EMPTY_MAC65 + MAKE_UNI65(1).u0 +\n"
      "         MAKE_UNI_POS65(2).u0 + cip[0] + icp[1] + (cpp[0] != 0) +\n"
      "         (ccpp[0] != 0) + rng_loc[2] + rng_st_loc[1].x + st_loc.x +\n"
      "         s_mp65.x + (int)zob.size + (int)zib.size + ocl.p->x + lt_v.a +"
      " (u1, u2, u3, lz, pp != 0, &(struct HdrFwd65){ .a = 1 } != g_hfp65);\n"
      "}\n"};
  FILE *hf;
  char *src_buf = NULL;
  size_t total_len = 0;
  size_t ci;
  const char *inc_d[1] = {"."};
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  int prof_i;

  hf = fopen("c_low_ws4_65.h", "wb");
  ASSERT(hf != NULL);
  ASSERT_EQ(strlen(k_hdr_65), fwrite(k_hdr_65, 1, strlen(k_hdr_65), hf));
  ASSERT_EQ(0, fclose(hf));

  for (ci = 0; ci < sizeof(k_chunks_65) / sizeof(k_chunks_65[0]); ci++)
    total_len += strlen(k_chunks_65[ci]);
  src_buf = (char *)malloc(total_len + 1);
  ASSERT(src_buf != NULL);
  src_buf[0] = '\0';
  for (ci = 0; ci < sizeof(k_chunks_65) / sizeof(k_chunks_65[0]); ci++)
    CDD_STRCAT(src_buf, total_len + 1, k_chunks_65[ci]);

  for (prof_i = 0; prof_i < 2; prof_i++) {
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile =
        (prof_i == 0) ? CDD_TARGET_PROFILE_WATCOM : CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;
    cfg.include_dirs = inc_d;
    cfg.num_include_dirs = 1;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* 1. Multi-line `#define LZMA_NEXT_CODER_INIT65` helper synthesized */
    ASSERT(strstr(out, "__cdd_cl_fn_LZMA_NEXT_CODER_INIT65(void)") != NULL);
    ASSERT(strstr(out, "__cdd_cl_fn_MAKE_PAIR65(int u, int v)") != NULL);
    /* 2. `ZSTD_outBuffer` & `ZSTD_inBuffer` decomposed member-by-member */
    ASSERT(strstr(out, ".dst = a;") != NULL);
    ASSERT(strstr(out, ".src = a;") != NULL);
    ASSERT(strstr(out, ".size = b;") != NULL);
    /* 3. Static `[TOK_ADD_65 - TOK_FIRST_65] = 42` & `[0 ... 1] = 7` lowered */
    ASSERT(strstr(out, "{ 7, 7, 0, 42, 0, 99, 55 }") != NULL);
    /* 4. Conditional `#ifdef` `struct dash_out65` lowered positionally */
    ASSERT(strstr(out, "g_dout65 = { 0, 0, 0, 1, 2 }") != NULL);
    /* 5. File-scope & `static` by-value `(struct Pair65){...}` unwrapped */
    ASSERT(strstr(out, "g_byval1 = { 8, 9 }") != NULL);
    ASSERT(strstr(out, "g_byval2 = { 3, 4 }") != NULL);
    /* 6. Pointee `const` preserved on `const char *const[]` -> `const char *`
     */
    ASSERT(strstr(out, "const char * __cdd_cl_") != NULL ||
           strstr(out, "const char *__cdd_cl_") != NULL);
    /* 7. `if (UNDECL_FLAG_65) {}` preserved untouched */
    ASSERT(strstr(out, "if (UNDECL_FLAG_65) {}") != NULL);

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }
  free(src_buf);
  src_buf = NULL;

  /* Bullet 5: Empty `{}` initializer lowering across ALL target profiles */
  {
    static const char k_empty_br_a[] =
        "struct EIn { int a; };\n"
        "struct EOut { struct EIn in; int b; };\n"
        "struct EIn g_eb1 = {};\n"
        "struct EOut g_eb2 = { {}, {} };\n"
        "struct EIn g_eb3 = (struct EIn){};\n"
        "void empty_fn(void) {}\n"
        "int test_eb(int x) {\n"
        "  mbstate_t mbst = {};\n"
        "  struct EOut eo = { {}, {} };\n"
        "  mbst = (mbstate_t){};\n"
        "  if (x) {}\n"
        "  while (0) {}\n"
        "  for (; 0; ) {}\n";
    static const char k_empty_br_b[] =
        "  switch (x) { default: break; }\n"
        "  switch (x) {}\n"
        "  TEST_BLK(\"suite\", (1)) { while (x) {} }\n"
        "  { void inner_emp() {} int se = ({ while (x) {} 1; }); (void)se; }\n"
        "  if (x < 0) return (int)sizeof (struct EIn){};\n"
        "  return eo.b + (int)sizeof(mbst);\n"
        "}\n"
        "struct EIn ret_eb(void) { return (struct EIn){}; }\n";
    char k_empty_br[768];
    static const cdd_target_msvc_profile_t k_profs[] = {
        CDD_TARGET_PROFILE_DEFAULT,     CDD_TARGET_PROFILE_MSVC_MODERN,
        CDD_TARGET_PROFILE_MSVC_LEGACY, CDD_TARGET_PROFILE_WATCOM,
        CDD_TARGET_PROFILE_ISO_C89,     CDD_TARGET_PROFILE_ISO_C99,
        CDD_TARGET_PROFILE_ISO_C11};
    size_t pi;
    CDD_SNPRINTF(k_empty_br, sizeof(k_empty_br), "%s%s", k_empty_br_a,
                 k_empty_br_b);
    for (pi = 0; pi < sizeof(k_profs) / sizeof(k_profs[0]); pi++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = k_profs[pi];
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_empty_br), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "= {}") == NULL);
      ASSERT(strstr(out, "{ {}") == NULL);
      ASSERT(strstr(out, "void empty_fn(void) {}") != NULL);
      ASSERT(strstr(out, "if (x) {}") != NULL);
      ASSERT(strstr(out, "while (x) {}") != NULL);
      ASSERT(strstr(out, "while (x) { 0 }") == NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* Edge-case branch exercisers for `c_low_eval_const_int_expr`, negative /
     invalid array designators, macro CL edge shapes, and scope filtering */
  {
    static const char *const k_edge_65[] = {
        /* Division/modulo by zero, out-of-bounds shift, float, call, bad
           ternary, trailing tokens, dynamic local array index */
        "int foo65(int);\n"
        "#define EMP_M65\n"
        "#define FN_M65(a) (a)\n"
        "static int b1[] = { [1 / 0] = 1, [1 % 0] = 1, [1 + foo65(1)] = 1 };\n"
        "static int b2[] = { [(1 << 70) + (1 << -1) + (8 >> -1)] = 1 };\n"
        "static int b3[] = { [1.5] = 1, [foo65(1)] = 1, [3 ... 1] = 1 };\n",

        "int foo65(int);\n"
        "#define EMP_M65\n"
        "#define FN_M65(a) (a)\n"
        "static int b4[] = { [1 2] = 1, [1 ? 2] = 1, [1 ? 2 3] = 1 };\n"
        "static int b5[] = { [0 ? 2] = 1, [(1 + 2)] = 1, [] = 1, [1] };\n"
        "static int b6[] = { [EMP_M65] = 1, [FN_M65] = 1 };\n"
        "static int b7[] = { [foo65(1) ... 2] = 1, [0 ... foo65(1)] = 1,\n"
        "                    [-1 ... 1] = 1, [(1 ? (1 || 2) : 3)] = 1 };\n",

        /* Short-circuit skip over nested parens, brackets, ternaries, and
           lower-precedence operators + local macro in constant expr */
        "#define REC_M0 1\n"
        "#define REC_M1 (REC_M0 + 1)\n"
        "#define BAD_BODY_M +\n"
        "int fn_sc65a(int v, int arr_p[4]) {\n"
        "#define LOC_IDX_65 2\n"
        "  int loc_a[] = {\n"
        "    [0 ? (arr_p[0] + (1 ? 2 : 3)) : (1 || (arr_p[1] + 2) | 4)] = 1,\n"
        "    [1 ? (0 && (v ? 1 : 2) & 3) : (v + 1)] = 2,\n"
        "    [LOC_IDX_65 + REC_M1 + ('\\0' + '\\'' - '\\'' + '\\0z')] = 3,\n"
        "    [BAD_BODY_M] = 4, [v] = 5\n"
        "  };\n"
        "  return loc_a[0];\n"
        "}\n",

        "enum ESc65 { ESC_V = 2 };\n"
        "int fn_sc65b(int v) {\n"
        "  int x0 = (v ? (UnkColon65){ 0 } : (UnkColon65){ 1 }, 0);\n"
        "  int (*p1) = (v){ 1 };\n"
        "  int (*p2) = (ESC_V){ 1 };\n"
        "  int (*p3) = (fn_sc65b){ 1 };\n"
        "  int *p4 = (void){ 1 };\n"
        "  int x1 = (UnkArr65[2]){ 1, 2 }[0];\n"
        "  int x2 = (UnkTd65 * const){ 0 } != 0;\n"
        "  int x3 = (const UnkTd65 + 1){ 0 };\n"
        "  (UnkColon65){ 0 } = (UnkColon65){ 1 };\n"
        "  return (p1 != 0) + (p2 != 0) + (p3 != 0) + (p4 != 0) +\n"
        "         x0 + x1 + x2 + x3;\n"
        "}\n",

        /* Macro CL edge forms: variadic, non-CL parens, semicolon body, void
           cast, array field param, uncalled func macro */
        "struct ArrFld65 { int a[2]; };\n"
        "#define VAR_CL65(...) (struct ArrFld65){ 0 }\n"
        "#define EMPTY_PAR_65 (){ 0 }\n"
        "#define NOT_CL1_65 (1 + 2)\n"
        "#define NOT_CL2_65 (int)(1)\n"
        "#define NOT_CL3_65 (int){ 1; }\n"
        "#define NOT_CL4_65 (void){ 0 }\n"
        "#define NOT_CL5_65 (int){ 0 } + 1\n"
        "#define NOT_TY_CL65 (1 + 2){ 0 }\n"
        "#define NOT_TY2_CL65 (UnkExt65 + 1){ 0 }\n"
        "#define CST_UNK_CL65 (const UnkExt65){ 0 }\n",

        "struct ArrFld65b { int a[2]; };\n"
        "#define EXT_PTR_CL65 (UnkExt65 * const){ 0 }\n"
        "#define EXT_ARR_CL65 (UnkExt65[2]){ 0 }\n"
        "#define ARR_FLD_CL65(x) (struct ArrFld65b){ .a = (x) }\n"
        "#define UNCALLED_FCL65(x) (UnkExt65){ (x) }\n"
        "#define STR_CL65(x) (UnkExt65){ #x }\n"
        "int use_edge_m65(void) {\n"
        "  int u = UNCALLED_FCL65;\n"
        "  int w = UNCALLED_FCL65(1, 2);\n"
        "  int s = STR_CL65(1);\n"
        "  return (EXT_PTR_CL65 != 0) + (EXT_ARR_CL65[0], u + w + s);\n"
        "}\n",

        "struct PairE65 { int x; int y; };\n"
        "typedef union { int u0; long u1; } UniE65;\n"
        "typedef int MyInt65;\n"
        "struct EmptyS65 { int : 4; };\n"
        "#define TAB_CL65 \\\n\t(const struct PairE65){ .x = 1, .y = 2 }\n"
        "#define BAD_F_CL65(u) (struct PairE65){ .missing = (u) }\n"
        "#define EMPTY_VAL_CL65(u) (struct PairE65){ .x = }\n"
        "#define TWO_UNI65(u) (UniE65){ (u), 0 }\n"
        "#define MANY17_65(p0,p1,p2,p3,p4,p5,p6,p7,p8,p9,pa,pb,pc,pd,pe,pf,pg)"
        " (struct PairE65){ .x = (p0), .y = (pg) }\n",

        "typedef int MyInt65b;\n"
        "#define MYINT_CL65 (MyInt65b){ 5 }\n"
        "#define MYINT_F_CL65(x) (MyInt65b){ (x) }\n"
        "#define EARLY_TD_CL65 (LateInt65){ 5 }\n"
        "typedef int LateInt65;\n"
        "struct EmptyS65b {};\n"
        "#define EMPTY_S_CL65(x) (struct EmptyS65b){ (x) }\n"
        "#define ZOB_CL65(p) (ZSTD_outBuffer){ (p), 0, 0 }\n"
        "union EmptyU65 {\n#ifdef NO_65\n  int a;\n#endif\n};\n"
        "union EmptyU65 gu65 = { .a = 0 };\n",

        "struct CndFwd65;\n"
        "struct CndFwd65 {\n"
        "#ifdef UNDEF_OUTER_65\n"
        "#ifdef UNDEF_INNER_65\n  int d1;\n#else\n  int d2;\n#endif\n"
        "#else\n#define IN_ST_65 1\n  int : 4;\n  int ok1;\n#endif\n"
        "};\n"
        "struct CndFwd65 g_cf65 = { .ok1 = 1 };\n"
        "struct PairE65 { int x; int y; };\n"
        "static struct PairE65 g_cm1 = (struct PairE65){ 1, 2 }, g_cm2 = { 3, "
        "4 };\n",

        "static int e_c1[] = {\n"
        "  [(~0 & 1) + 0B10 + 0b10U + '\\xAF' - '\\xaf' + '\\077' - 63] = 1,\n"
        "  [(1<2) + (2>1) + (1&2) + (1|2)] = 2,\n"
        "  [(1 && 2) + (1 && 0) + (0 || 2) + (0 || 0) + (2 < -1) + (2 > -1)] ="
        " 3\n};\n",

        "#define SELF_REC65b SELF_REC65b\n"
        "static int e_c2[] = { [1 >> 70] = 1 };\n"
        "static int e_c3[] = { [1 ? (1 / 0) : 2] = 1 };\n"
        "static int e_c4[] = { [SELF_REC65b] = 1 };\n",

        "struct PairE65 { int x; int y; };\n"
        "int fn_more65a(int v, struct PairE65 s) {\n"
        "  int a1[] = { [(1 || v ? 1 : 2)] = 1, [(0 ? v ? 1 : 2 : 3)] = 2,\n"
        "               [(0 && v || 1)] = 3, [3 ... 1] = v, [s.x] = v,\n"
        "               [v ... 2] = v, [0 ... v] = v, [-1 ... 1] = v,\n"
        "               [-1] = v };\n"
        "  return a1[0];\n}\n",

        "struct PairE65 { int x; int y; };\n"
        "int fn_more65b(int v, struct PairE65 s) {\n"
        "  const int *e_arr = (const int[]){};\n"
        "  const int *s_arr = (const int [ ]){ [2] = 1, [0] = 2, [-1] = 3 };\n"
        "  const int *d_arr = (const int[]){ [s.x] = 1, [v] = 2 };\n"
        "  int *p_cst = (int * const){ 0 };\n"
        "  return e_arr[0] + s_arr[0] + d_arr[0] + (p_cst != 0);\n}\n"};
    size_t ei;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.msvc_ver = 1400;
    cfg.target_c89 = 1;
    for (ei = 0; ei < sizeof(k_edge_65) / sizeof(k_edge_65[0]); ei++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_edge_65[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Direct sub-slice tests on `c_low_eval_const_int_expr` for unclosed `(`,
       trailing wiped tokens, and 2-dot non-ellipsis */
    {
      struct c_lowering_ctx_t dctx;
      long ev = 0;
      int eok = 0;
      memset(&dctx, 0, sizeof(dctx));
      dctx.config = &cfg;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                                 "int x = (1 + 2) + (1 || 2);"),
                                             &tree));
      dctx.tree = tree;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &dctx.sem_env));
      /* Slice `(1 + 2` omitting closing `)` -> `st.ok == 0` */
      ASSERT_EQ(CDD_C_SUCCESS, c_low_eval_const_int_expr(
                                   &dctx, NULL, NULL, tree->base_tokens->tokens,
                                   3, 7, 0, &ev, &eok));
      ASSERT_EQ(0, eok);
      /* Replace `)` (`tok[7]`) with NUMBER in `3..8` -> non-`)` token after
         subexpression */
      tree->base_tokens->tokens[7].kind = CDD_TOKEN_NUMBER;
      ASSERT_EQ(CDD_C_SUCCESS, c_low_eval_const_int_expr(
                                   &dctx, NULL, NULL, tree->base_tokens->tokens,
                                   3, 8, 0, &ev, &eok));
      ASSERT_EQ(0, eok);
      /* Wipe `2` (`tok[13]`) of `(1 || 2)` in `10..14` -> skip_dead hits
         wiped tail `st->pos >= st->end` */
      tree->base_tokens->tokens[13].length = 0;
      ASSERT_EQ(CDD_C_SUCCESS, c_low_eval_const_int_expr(
                                   &dctx, NULL, NULL, tree->base_tokens->tokens,
                                   10, 14, 0, &ev, &eok));
      ASSERT_EQ(1, eok);
      ASSERT_EQ(1L, ev);
      /* Non-identifier/non-number primary `int` (`tok[0]`) -> `eok == 0` */
      ASSERT_EQ(CDD_C_SUCCESS, c_low_eval_const_int_expr(
                                   &dctx, NULL, NULL, tree->base_tokens->tokens,
                                   0, 1, 0, &ev, &eok));
      ASSERT_EQ(0, eok);
      /* Unknown identifier `x` (`tok[1]`) with `mac_tab == NULL` */
      ASSERT_EQ(CDD_C_SUCCESS, c_low_eval_const_int_expr(
                                   &dctx, NULL, NULL, tree->base_tokens->tokens,
                                   1, 2, 0, &ev, &eok));
      ASSERT_EQ(0, eok);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(dctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      /* Direct `0 ? 2 )` slice (missing `:` before `)`) + fault-injection on
         `c_low_eval_const_int_expr` unary & short-circuit skip_dead */
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "int y = (0 ? 2 : 3) + ((1 ? (0 && 1) : (1 "
                                  "|| 2)) + (-1));"),
                              &tree));
      dctx.tree = tree;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_build_semantic_info_ex(tree, NULL, 0, &dctx.sem_env));
      /* Replace `:` (`tok[7]`) kind with `RPAREN` in `0 ? 2 :` slice `4..8` */
      tree->base_tokens->tokens[7].kind = CDD_TOKEN_RPAREN;
      ASSERT_EQ(CDD_C_SUCCESS, c_low_eval_const_int_expr(
                                   &dctx, NULL, NULL, tree->base_tokens->tokens,
                                   4, 8, 0, &ev, &eok));
      ASSERT_EQ(0, eok);
#ifdef CDD_BUILD_TESTS
      {
        int cfk;
        for (cfk = 1; cfk <= 80; cfk++) {
          cdd_c_error_t crc;
          g_cdd_step_fail = cfk;
          crc = c_low_eval_const_int_expr(
              &dctx, NULL, NULL, tree->base_tokens->tokens, 11,
              tree->base_tokens->size - 1, 0, &ev, &eok);
          g_cdd_step_fail = 0;
          if (crc == CDD_C_SUCCESS)
            break;
        }
      }
#endif
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(dctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

#ifdef CDD_BUILD_TESTS
  /* Fault-injection sweeps (`g_cdd_step_fail`, `g_gnu_malloc_fail`,
     `g_gnu_replace_fail`, `g_gnu_bld_fail`, `g_cdd_alloc_fail`) over 6.5 paths
   */
  {
    static const char *const k_faults_65[] = {
        "typedef struct { int x; int y; } PairF65;\n"
        "#define INIT_PF65 (PairF65){ .x = 1, .y = 2 }\n"
        "#define MK_PF65(a, b) ((PairF65){ .x = (a), .y = (b) })\n"
        "#define SC_PF65 (int){ 3 }\n"
        "#define ZB_PF65 (PairF65){ 0 }\n"
        "static PairF65 g_pf1 = INIT_PF65;\n"
        "static PairF65 g_pf2 = MK_PF65(1, 2);\n"
        "static PairF65 g_pf3 = ((PairF65){ .x = 3, .y = 4 });\n",

        "typedef struct { int x; int y; } PairF65b;\n"
        "#define INIT_PF65b (PairF65b){ .x = 1, .y = 2 }\n"
        "#define MK_PF65b(a, b) ((PairF65b){ .x = (a), .y = (b) })\n"
        "#define POLY_PF65(a) (PairF65b){ .x = (a) + 1, .y = 2 }\n"
        "#define OB_EXT_PF65 (UnkF65){ 1, 2 }\n"
        "int flt_65_a(void *p, unsigned long n) {\n"
        "  ZSTD_outBuffer zb = (ZSTD_outBuffer){ p, n, 0 };\n"
        "  UnkF65 uk = OB_EXT_PF65;\n"
        "  PairF65b *pp = &MK_PF65b(1, 2), *pp2 = &INIT_PF65b;\n"
        "  return POLY_PF65((int)n).x + (int)zb.size + (uk, pp != pp2);\n}\n",

        "int flt_65_arr(unsigned long n) {\n"
        "  const int *ap = (const int[]){ [0 ... 1] = (int)n };\n"
        "  const char **cp = (const char *const[]){ \"a\" };\n"
        "  UnkF65 u1 = (UnkF65){ (int)n, 2 };\n"
        "  UnkF65 *up = (UnkF65 * const){ 0 };\n"
        "  return ap[0] + (cp[0] != 0) + (u1, up != 0);\n}\n",

        "#define IDX_M65 (1 + 1)\n"
        "enum E65 { EF65 = 10, EA65 = 12 };\n"
        "struct Cnd65 {\n"
        "#ifdef IDX_M65\n  int a[2]; int b;\n#else\n  int dead;\n#endif\n"
        "#ifndef NO_SUCH_65\n  int c;\n#endif\n"
        "#if 0\n  int d0;\n#endif\n};\n"
        "struct Cnd65 g_cnd65 = { .b = 3, .c = 4 };\n"
        "static const struct Cnd65 g_ca65[] = {\n"
        "  [0 ... 1] = { .b = 1 }, [EA65 - EF65 + IDX_M65] = { .c = 2 }\n};\n",

        "struct Cnd65b { int b; int c; };\n"
        "int flt_65_b(int v) {\n"
        "  int la[] = { [0 ... 1] = v, [(1 ? 2 : v) + (0 ? v : 1)] = 3,\n"
        "               [(1 || v) + (0 && v)] = 4 };\n"
        "  struct Cnd65b lca[] = { [0 ... 1] = { .b = v }, [2 ... 3] = { 0 },\n"
        "                          [0 ... 1].c = v };\n"
        "  return la[0] + lca[0].b;\n}\n",

        "struct Eb65 { int a; };\n"
        "struct Eb65 g_eb65 = (struct Eb65){};\n"
        "struct Eb65 ret_eb65(void) { return (struct Eb65){}; }\n"
        "int flt_65_c(int x) {\n"
        "  struct Eb65 e = {};\n"
        "  e = (struct Eb65){};\n"
        "  if (x) {}\n"
        "  while (0) {}\n"
        "  for (; 0; ) {}\n"
        "  switch (x) {}\n"
        "  TEST_BLK65(\"t\") { while (x) {} }\n"
        "  return e.a + (int)sizeof (struct Eb65){};\n"
        "}\n"};
    size_t fi;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg.target_c89 = 1;
    for (fi = 0; fi < sizeof(k_faults_65) / sizeof(k_faults_65[0]); fi++) {
      int fk;
      ASSERT_EQ(CDD_C_SUCCESS,
                test_c_low_sweep_phases(k_faults_65[fi], &cfg, 0));
      for (fk = 1; fk <= 600; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_faults_65[fi]), &tree));
        g_gnu_malloc_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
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
            cdd_cst_parse(az_span_create_from_str(k_faults_65[fi]), &tree));
        g_gnu_replace_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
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
            cdd_cst_parse(az_span_create_from_str(k_faults_65[fi]), &tree));
        g_gnu_bld_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_bld_fail;
        g_gnu_bld_fail = 0;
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
            cdd_cst_parse(az_span_create_from_str(k_faults_65[fi]), &tree));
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

  remove("c_low_ws4_65.h");
  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_C_LOWERING_WS4_DCE_P1_H */
