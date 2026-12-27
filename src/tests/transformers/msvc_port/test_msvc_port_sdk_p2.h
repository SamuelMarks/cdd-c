/**
 * @file test_msvc_port_sdk_p2.h
 * @brief Unit tests for MSVC port DLL extern data annotations, /W4 clean
 * lowering, and suite definitions.
 */

#ifndef TEST_CDD_TRANSFORM_MSVC_PORT_SDK_P2_H
#define TEST_CDD_TRANSFORM_MSVC_PORT_SDK_P2_H

/* clang-format off */
#include "transformers/msvc_port/test_msvc_port_sdk_safecrt.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Verifies Workstream 5 Section 7.7: Windows PE/COFF DLL `extern` data
 * import/export CST annotation (`msvc_annotate_dll_extern_data`).
 * @return greatest_test_res
 */
TEST test_msvc_port_ws5_7_7_dll_extern_data_annotation(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  char *out2 = NULL;
  static const char *const k_syms[] = {
      "dpv_interrupt", "dpv_abort",    "xo_writer", "dpv_paren_v",
      "dpv_inl",       "dpv_al",       "dpv_at",    "dpv_in_extc",
      "dpv_arr",       "dpv_const_ptr"};

  /* 1. Classic `#ifndef / #define` header guard + explicit symbol list +
        multi-declarator splitting + function prototype preservation +
        `extern "C"` + idempotency */
  {
    static const char *const k_hdr_chunks[] = {
        ("#ifndef _FBSD_DPV_H_\n"
         "#define _FBSD_DPV_H_\n"
         "#ifdef __cplusplus\n"
         "extern \"C\" {\n"
         "#endif\n"
         "extern int dpv_interrupt, *dpv_abort, dpv_untargeted;\n"
         "extern const char * const dpv_const_ptr;\n"
         "extern char dpv_arr[32];\n"
         "extern int (* const xo_writer)(void *ctx);\n"
         "extern int (dpv_paren_v);\n"),
        ("extern struct DpvInl { int a; } dpv_inl;\n"
         "typedef int my10charty;\n"
         "extern my10charty g_10c_unmatched;\n"
         "extern __declspec(align(8)) int dpv_al;\n"
         "extern __attribute__((aligned(8))) int dpv_at;\n"
         "extern int (*xo_arr_fp[4])(int);\n"
         "extern int (dpv_paren_arr)[4];\n"
         "extern int dpv_interrupt, xo_fn_mix(int);\n"),
        ("extern (dpv_interrupt);\n"
         "extern int xo_emit(const char *fmt, ...);\n"
         "extern char *xo_open(int flags);\n"
         "extern int (xo_flush)(void);\n"
         "extern int (*xo_get_cb(int (k)))(void);\n"
         "extern int dpv_fn_def(int a[2]) {\n"
         "  extern int local_inner_ext;\n"
         "  return a[0] + local_inner_ext;\n"
         "}\n"),
        ("extern \"C\" {\n"
         "  void fn_inside_extc(void) { int z = 0; if (z) {} }\n"
         "  extern int dpv_in_extc;\n"
         "}\n"
         "extern \"C\" int dpv_single_extc;\n"
         "#ifdef __cplusplus\n"
         "}\n"
         "#endif\n"
         "#endif\n")};
    char hdr_buf[1600];
    size_t ci;
    size_t pos = 0;

    for (ci = 0; ci < sizeof(k_hdr_chunks) / sizeof(k_hdr_chunks[0]); ci++) {
      size_t cl = strlen(k_hdr_chunks[ci]);
      memcpy(hdr_buf + pos, k_hdr_chunks[ci], cl);
      pos += cl;
    }
    hdr_buf[pos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.dll_export_macro = "_FBSD_DPV_DATA";
    cfg.dll_exports_guard = "DPV_EXPORTS";
    cfg.dll_static_guard = "DPV_STATIC";
    cfg.dll_data_symbols = k_syms;
    cfg.num_dll_data_symbols = sizeof(k_syms) / sizeof(k_syms[0]);

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(hdr_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* Injected right after `#define _FBSD_DPV_H_` */
    ASSERT(strstr(out, "#define _FBSD_DPV_H_\n#ifndef _FBSD_DPV_DATA\n") !=
           NULL);
    ASSERT(strstr(out, "!defined(DPV_STATIC)") != NULL);
    ASSERT(strstr(out, "#ifdef DPV_EXPORTS\n#define _FBSD_DPV_DATA extern "
                       "__declspec(dllexport)") != NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA int dpv_interrupt;\n"
                       "_FBSD_DPV_DATA int *dpv_abort;\n"
                       "extern int dpv_untargeted;") != NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA const char * const dpv_const_ptr;") !=
           NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA char dpv_arr[32];") != NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA int (* const xo_writer)(void *ctx);") !=
           NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA int (dpv_paren_v);") != NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA struct DpvInl { int a; } dpv_inl;") !=
           NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA __declspec(align(8)) int dpv_al;") !=
           NULL);
    ASSERT(strstr(out, "_FBSD_DPV_DATA int dpv_in_extc;") != NULL);

    /* Function prototypes and function definitions untouched */
    ASSERT(strstr(out, "extern int xo_emit(const char *fmt, ...);") != NULL);
    ASSERT(strstr(out, "extern char *xo_open(int flags);") != NULL);
    ASSERT(strstr(out, "extern int (xo_flush)(void);") != NULL);
    ASSERT(strstr(out, "extern int (*xo_get_cb(int (k)))(void);") != NULL);
    ASSERT(strstr(out, "extern int local_inner_ext;") != NULL);

    /* Idempotency re-run */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(out), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out2));
    {
      const char *g1 = strstr(out2, "#ifndef _FBSD_DPV_DATA");
      ASSERT(g1 != NULL);
      ASSERT(strstr(g1 + 22, "#ifndef _FBSD_DPV_DATA") == NULL);
    }
    free(out2);
    out2 = NULL;
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. `#pragma once`, unguarded TU, mismatched `#ifndef`, default exports
        guard (`<MACRO>_EXPORTS`), no static guard, `num_dll_data_symbols == 0`,
        and edge declarators */
  {
    char sup_ext[160];
    static const char *const k_edge_tus[] = {
        ("#pragma once\n"
         "extern int g_p1, g_p2;\n"),
        ("#pragma pack(push, 1)\n"
         "extern int g_np1;\n"),
        ("#if !defined(GUARD_IF_H)\n"
         "#define GUARD_IF_H 1\n"
         "extern int g_ifd;\n#endif\n"),
        ("#ifndef EOF_ONLY_GUARD"),
        ("#ifndef GUARD_A_H\n"
         "#define OTHER_B_H\n"
         "extern int g_mis;\n#endif\n"),
        ("#ifndef GUARD_ONLY_H\n"
         "extern int g_no_def;\n#endif\n"),
        ("#ifndef LONG_G\n"
         "#define "
         "VERY_LONG_GUARD_NAME_EXCEEDING_NINETY_SIX_CHARACTERS_0123456789012345"
         "6789012345678901234567890123456789\n"
         "extern int g_lg;\n#endif\n"),
        ("extern int g_unguarded = 1;\n"
         "extern struct OuterS { struct InnerS { int x; } in; } g_nest_s;\n"
         "extern union U1 { int x; } g_u1;\n"
         "extern enum E1 { EV1 = 1 } g_e1;\n"
         "extern struct S1 *g_sp1;\n"
         "extern int *restrict g_rp1;\n"
         "extern int;\n"
         "extern int *;\n"
         "extern int (*)(void);\n"
         "extern int (*[2]);\n"
         "extern int a0,a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16;"
         "\n"),
        ("extern int (*g_uncl_par;\n"),
        ("extern int (*g_uncl_br];\n"),
        ("extern __declspec int g_no_par_ds;\n"),
        ("void plain_fn_no_extc(void) {}\n"),
        ("extern [2];\n"),
        ("extern"),
        ("/* empty_tu */\n")};
    size_t ei;

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
    cfg.target_c89 = 1;
    cfg.dll_export_macro = "_FBSD_XO_DATA";
    cfg.dll_exports_guard = "";
    cfg.dll_static_guard = "";

    for (ei = 0; ei < sizeof(k_edge_tus) / sizeof(k_edge_tus[0]); ei++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_edge_tus[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      if (ei == 0) {
        ASSERT(strstr(out, "#pragma once\n#ifndef _FBSD_XO_DATA\n") != NULL);
        ASSERT(strstr(out, "#ifdef _FBSD_XO_DATA_EXPORTS\n") != NULL);
        ASSERT(
            strstr(out, "_FBSD_XO_DATA int g_p1;\n_FBSD_XO_DATA int g_p2;") !=
            NULL);
      }
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Zero-length token inside `[nk .. d_ends[0])`, unbalanced `)`/`}` inside
       `extern ...;`, and `tree->base_tokens == NULL` */
    CDD_SNPRINTF(sup_ext, sizeof(sup_ext),
                 "extern int\n#define %s%s 1\n*g_pp_z;\n", "_CRT_SECURE",
                 "_NO_WARNINGS");
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.target_c89 = 0;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(sup_ext), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("extern + 1; extern - 2;\n"), &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_PLUS) {
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RPAREN;
          tree->base_tokens->tokens[ti].start = (const uint8_t *)")";
        } else if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_MINUS) {
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RBRACE;
          tree->base_tokens->tokens[ti].start = (const uint8_t *)"}";
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    {
      cdd_token_list_t *saved_bt = tree->base_tokens;
      tree->base_tokens = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      tree->base_tokens = saved_bt;
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Empty `dll_export_macro = ""` no-op + unbalanced top-level `)` + EOF
       `extern "C"` */
    cfg.dll_export_macro = "";
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("extern int g_noop;\n"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    cfg.dll_export_macro = "_FBSD_XO_DATA";
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                               "#ifndef G_E\n#define \n#endif\n"
                                               "int g_u = 1; extern \"C\""),
                                           &tree));
    {
      size_t ti;
      for (ti = 0; ti < tree->base_tokens->size; ti++) {
        if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_ASSIGN) {
          tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RPAREN;
          tree->base_tokens->tokens[ti].start = (const uint8_t *)")";
          tree->base_tokens->tokens[ti].length = 1;
          break;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

#ifdef CDD_BUILD_TESTS
  {
    static const char *const k_77_faults[] = {
        ("#ifndef F_H\n#define F_H\n"
         "extern \"C\" {\n"
         "extern int dpv_interrupt, dpv_abort, other_v;\n"
         "extern int (* const xo_writer)(void *);\n"
         "extern int (xo_fn)(int);\n"
         "extern struct S { int x; } dpv_inl;\n"
         "}\n#endif\n"),
        ("#pragma once\nextern int dpv_interrupt;\n"),
        ("extern int dpv_interrupt, dpv_abort;\n")};
    size_t fi;
    int fk;

    for (fi = 0; fi < sizeof(k_77_faults) / sizeof(k_77_faults[0]); fi++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.dll_export_macro = "_FBSD_DPV_DATA";
      if (fi == 0) {
        cfg.dll_exports_guard = "DPV_EXPORTS";
        cfg.dll_static_guard = "DPV_STATIC";
        cfg.dll_data_symbols = k_syms;
        cfg.num_dll_data_symbols = sizeof(k_syms) / sizeof(k_syms[0]);
      }

      for (fk = 1; fk <= 1200; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_77_faults[fi]), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 100; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_77_faults[fi]), &tree));
        g_gnu_malloc_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 100; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_77_faults[fi]), &tree));
        g_gnu_replace_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 200; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_77_faults[fi]), &tree));
        g_cdd_alloc_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 5 Section 7.6 strict `/W4 /WX` & `-w4 -wx -we`
 * warning-clean lowering passes (`C4100`, `C4146`, `C4706`, `C4554`,
 * `C4244`/`C4267`/`C4245`, `C4018`/`C4389`, `C4456`/`C4457`/`C4459`, and legacy
 * `C4127` `do ... while (0)`).
 *
 * @return greatest_test_res
 */
TEST test_msvc_port_ws5_7_6_w4_clean_lowering(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  /* 1. 7.6.1: Unreferenced formal parameters (`C4100` / `-Wunused-parameter`)
        across C89 declarations, empty bodies, decayed function params,
        `register` params, `#ifdef` decl blocks, member non-uses, `#pragma once`
        / `#ifndef` header guards, and idempotency */
  {
    static const char *const k_761_part1 =
        "typedef int MyTd_76;\n"
        "struct S_76 { int argc; int p; };\n"
        "int dash_true_cmd(int argc, char **argv) {\n"
        "  struct S_76 st;\n"
        "  struct S_76 *sp = &st;\n"
        "  int rc = 0;\n"
        "  st.argc = 1;\n"
        "  sp->argc = 2;\n"
        "  return rc + st.argc + sp->argc;\n"
        "}\n"
        "void empty_cb(void *ctx, char *arr[], struct S_76 s, "
        "int (* const fp)(int)) {}\n";
    static const char *const k_761_part2 =
        "int fn_reg_cb(int fn_p(int), register int reg_p, int p) {\n"
        "#if st.p || sp->p\n"
        "#endif\n"
        "  return 0;\n"
        "}\n"
        "void decl_pp_cb(int u1, int u2) {\n"
        "  int a = 1;\n"
        "#ifdef EXTRA_D\n"
        "  int b = a;\n"
        "  int c = b;\n"
        "#endif\n"
        "#ifndef EXTRA_ND\n"
        "  int d = a;\n"
        "#endif\n"
        "#if --u2\n"
        "#endif\n"
        "}\n"
        "void (*ret_fp_76(int urfp))(int) { return 0; }\n"
        "int unnamed_p_76(int, MyTd_76, const MyTd_76, MyTd_76 *,\n"
        "                 int (*)(int), int (**fp_pp)(int)) {\n"
        "  return fp_pp ? 1 : 0;\n"
        "}\n";
    static const char *const k_761_part3 =
        "void sp1_cb(int p) { if ((p = 0)) {} }\n"
        "void decl_only_cb(int u) { struct { int x; } ls = { 0 };\n"
        "  if (ls.x) {}\n}\n"
        "void blk_first_cb(int u) { { int a = 1; if (a) {} } }\n"
        "void if_only_cb(int u) { if (1) {} }\n"
        "void pp_open_cb(int u) {\n"
        "#ifdef EXTRA_UNCLOSED_76\n"
        "  int b = 1;\n"
        "  if (b) {}\n"
        "#endif\n"
        "}\n";
    char src_761[3072];
    char *out2 = NULL;
    CDD_SNPRINTF(src_761, sizeof(src_761), "%s%s%s", k_761_part1, k_761_part2,
                 k_761_part3);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_761), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(out != NULL);
    ASSERT(strstr(out, "#ifndef __CDD_UNUSED_PARAM_DEFINED") != NULL);
    ASSERT(strstr(out, "int rc = 0;\n  __cdd_unused_param(&argc); "
                       "__cdd_unused_param(&argv); st.argc = 1;") != NULL);
    ASSERT(strstr(out, "__cdd_unused_param(&ctx); __cdd_unused_param(&arr); "
                       "__cdd_unused_param(&s); __cdd_unused_param(&fp); }") !=
           NULL);
    ASSERT(strstr(out, "if (fn_p != 0) {} if (reg_p != 0) {} "
                       "__cdd_unused_param(&p);") != NULL);
    ASSERT(strstr(out, "__cdd_unused_param(&u1);") != NULL);
    ASSERT(strstr(out, "__cdd_unused_param(&u2)") == NULL);
    ASSERT(strstr(out, "__cdd_unused_param(&urfp);") != NULL);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Re-parse and re-run to verify idempotency */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(out), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out2));
    ASSERT(out2 != NULL);
    ASSERT_STR_EQ(out, out2);
    free(out);
    out = NULL;
    free(out2);
    out2 = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* `#pragma once` and `#ifndef H` header guard placement */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#pragma once\n"
                                "static int h_once_cb(int x) { return 0; }\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#pragma once\n#ifndef __CDD_UNUSED_PARAM_DEFINED") !=
           NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#ifndef H_76_GUARD\n#define H_76_GUARD\n"
                                "#ifdef H_IN_D\n#endif\n"
                                "#ifndef H_IN_N\n#endif\n"
                                "static int h_ifn_cb(int x) { return 0; }\n"
                                "#endif\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(
        strstr(out, "#define H_76_GUARD\n#ifndef __CDD_UNUSED_PARAM_DEFINED") !=
        NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* `#pragma pack` (non-`once`), `#ifdef` guard, and `#ifndef` non-guard */
    {
      static const char *const k_hdr_vars[] = {
          ("#pragma pack(push, 1)\n"
           "static int h_pk_cb(int x) { return 0; }\n"
           "#pragma pack(pop)\n"),
          ("#ifdef H_POS_76\n#define H_POS_76\n"
           "static int h_pos_cb(int x) { return 0; }\n#endif\n"),
          ("#ifndef H_NOG_76\n"
           "static int h_nog_cb(int x) { return 0; }\n#endif\n"),
          ("#define __CDD_UNUSED_PARAM_DEFINED\n"
           "static void __cdd_unused_param(const volatile void *p) { "
           "if (p != 0) {} }\n"
           "static int h_alr_cb(int x) { return 0; }\n"),
          ("#if __SIZEOF_POINTER__==4\n#define _TIME_BITS 64\n#endif\n"
           "static int h_ftm_cb(int x) { return 0; }\n")};
      size_t hi;
      for (hi = 0; hi < 5; hi++) {
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_hdr_vars[hi]), &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

  /* 2. 7.6.2 (`C4146`), 7.6.3 (`C4706`), 7.6.4 (`C4554`), and 7.6.6
        (`C4018`/`C4389`) */
  {
    static const char *const k_expr_p1 =
        "#include <stddef.h>\n"
        "#include <stdint.h>\n"
        "#include <wchar.h>\n"
        "typedef uint32_t char32_t;\n"
        "unsigned int get_u_76(void);\n"
        "int get_i_76(void);\n"
        "char *get_p_76(void);\n"
        "size_t test_76_exprs(unsigned int u, size_t sz, uintptr_t up,\n"
        "                     uint32_t u32, uint64_t u64, unsigned long ul,\n"
        "                     unsigned long long ull, char32_t c32,\n"
        "                     wint_t wi, unsigned char uc, int si,\n"
        "                     long sl, long long sll) {\n";
    static const char *const k_expr_p2 = "  unsigned int nu = -u;\n"
                                         "  unsigned int nl = -1U;\n"
                                         "  size_t nsz = -sz;\n"
                                         "  size_t nal = -(size_t)u;\n"
                                         "  size_t nso = -sizeof(int);\n"
                                         "  size_t ncu = (size_t)-u;\n"
                                         "  uintptr_t nup = -up;\n"
                                         "  uint32_t nu32 = -u32;\n"
                                         "  uint64_t nu64 = -u64;\n"
                                         "  unsigned long nul = -ul;\n"
                                         "  unsigned long long null_v = -ull;\n"
                                         "  char32_t nc32 = -c32;\n"
                                         "  wint_t nwi = -wi;\n";
    static const char *const k_expr_p3 =
        "  size_t bin_sub = (size_t)((u + 1U) - u + get_u_76() - u) + "
        "(sizeof(size_t) - sizeof(int));\n"
        "  int nuc = -uc;\n"
        "  char *p = NULL;\n"
        "  int x = 0;\n"
        "  --u;\n"
        "  u -= 1U;\n"
        "  if ((p = get_p_76())) { x = 1; }\n"
        "  while (x = get_i_76()) { break; }\n"
        "  for (; (p = get_p_76()) && (x = get_i_76()); ) { break; }\n"
        "  if ((x = get_i_76()) != 0 || (x += 1) || (x = 1, si)) { x = 2; }\n";
    static const char *const k_expr_p4 =
        "  while (u & 1U == 0U) { break; }\n"
        "  x = u & 1U != 0U;\n"
        "  if (0U == u & 1U) { x = 3; }\n"
        "  if ((u | 2U == 0U) || (u ^ 3U != 0U)) { x = 4; }\n"
        "  if (si == 1 & x == 2) { x = 5; }\n"
        "  x = si << 1 + 2;\n"
        "  if (sz == -1 || sz != -2 || -1 == sz) { x = 6; }\n"
        "  if (u < si || u < sl || sll <= sz || uc < si || u < 10) { x = 7; }\n"
        "  return nu + nl + nsz + nal + nso + ncu + (size_t)nup + nu32 +\n"
        "         (size_t)nu64 + nul + (size_t)null_v + nc32 + nwi +\n"
        "         bin_sub + (size_t)(nuc + x);\n"
        "}\n";
    char src_expr[3072];
    CDD_SNPRINTF(src_expr, sizeof(src_expr), "%s%s%s%s", k_expr_p1, k_expr_p2,
                 k_expr_p3, k_expr_p4);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_expr), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(out != NULL);

    /* 7.6.2 assertions */
    ASSERT(strstr(out, "unsigned int nu = (0U - (u));") != NULL);
    ASSERT(strstr(out, "unsigned int nl = (0U - (1U));") != NULL);
    ASSERT(strstr(out, "size_t nsz = ((size_t)0 - (sz));") != NULL);
    ASSERT(strstr(out, "size_t nal = ((size_t)0 - ((size_t)u));") != NULL);
    ASSERT(strstr(out, "size_t nso = ((size_t)0 - (sizeof(int)));") != NULL);
    ASSERT(strstr(out, "size_t ncu = (size_t)(0U - (u));") != NULL);
    ASSERT(strstr(out, "uintptr_t nup = ((uintptr_t)0 - (up));") != NULL);
    ASSERT(strstr(out, "uint32_t nu32 = ((uint32_t)0 - (u32));") != NULL);
    ASSERT(strstr(out, "uint64_t nu64 = ((uint64_t)0 - (u64));") != NULL);
    ASSERT(strstr(out, "unsigned long nul = ((unsigned long)0 - (ul));") !=
           NULL);
    ASSERT(strstr(out, "unsigned long long null_v = "
                       "((unsigned long long)0 - (ull));") != NULL);
    ASSERT(strstr(out, "char32_t nc32 = ((char32_t)0 - (c32));") != NULL);
    ASSERT(strstr(out, "wint_t nwi = ((wint_t)0 - (wi));") != NULL);
    ASSERT(strstr(out, "(u + 1U) - u + get_u_76() - u") != NULL);
    ASSERT(strstr(out, "(sizeof(size_t) - sizeof(int))") != NULL);
    ASSERT(strstr(out, "int nuc = -uc;") != NULL);

    /* 7.6.3 assertions */
    ASSERT(strstr(out, "if ((p = get_p_76()) != NULL)") != NULL);
    ASSERT(strstr(out, "while ((x = get_i_76()) != 0)") != NULL);
    ASSERT(strstr(out, "for (; (p = get_p_76()) != NULL && "
                       "(x = get_i_76()) != 0; )") != NULL);
    ASSERT(
        strstr(out, "if ((x = get_i_76()) != 0 || (x += 1) || (x = 1, si))") !=
        NULL);

    /* 7.6.4 assertions */
    ASSERT(strstr(out, "while ((u & 1U) == 0U)") != NULL);
    ASSERT(strstr(out, "x = ((u & 1U) != 0U);") != NULL);
    ASSERT(strstr(out, "if (0U == (u & 1U))") != NULL);
    ASSERT(strstr(out, "if (((u | 2U) == 0U) || ((u ^ 3U) != 0U))") != NULL);
    ASSERT(strstr(out, "if ((si == 1) & (x == 2))") != NULL);
    ASSERT(strstr(out, "x = si << (1 + 2);") != NULL);

    /* 7.6.6 assertions */
    ASSERT(strstr(out, "sz == (size_t)-1 || sz != (size_t)-2 || "
                       "(size_t)-1 == sz") != NULL);
    ASSERT(strstr(out, "u < (unsigned int)(si)") != NULL);
    ASSERT(strstr(out, "(unsigned long)(u) < (unsigned long)(sl)") != NULL);
    ASSERT(strstr(out, "(size_t)(sll) <= sz") != NULL);
    ASSERT(strstr(out, "uc < si || u < 10") != NULL);

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Without `NULL` in TU, pointer conditional assignment uses `!= 0` */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "char *get_p_no_null(void);\n"
                                "int chk_no_null(void) {\n"
                                "  char *p;\n"
                                "  if ((p = get_p_no_null())) return 1;\n"
                                "  return 0;\n"
                                "}\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "if ((p = get_p_no_null()) != 0)") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 3. 7.6.5: Narrowing conversions (`C4244`, `C4267`, `C4245` & `/RTCc`)
        under `--llp64-safe` / `--with-auto-win-msvc` */
  {
    static const char *const k_nar_p1 =
        "#include <stddef.h>\n"
        "typedef ptrdiff_t idx_t;\n"
        "typedef ptrdiff_t ssize_t;\n"
        "size_t strlen(const char *s);\n"
        "double strtod(const char *s, char **e);\n"
        "int _write(int fd, const void *buf, unsigned int cnt);\n"
        "int putchar(int c);\n"
        "void take_i_s(int a, short b);\n"
        "int g_nar_sz = sizeof(long long);\n";
    static const char *const k_nar_p2 =
        "int nar_fn(const char *p1, const char *p2, idx_t ix, ssize_t sr,\n"
        "           double dv, char c1, char c2, short s1, short s2,\n"
        "           int *dp) {\n"
        "  int diff = p1 - p2;\n"
        "  int sl = strlen(p1) + 1;\n"
        "  int rdi = sr;\n"
        "  int d2i = strtod(p1, NULL);\n"
        "  float d2f = dv;\n"
        "  unsigned int uneg = -1;\n"
        "  char csum = c1 + c2;\n"
        "  short ssum = s1 - s2;\n";
    static const char *const k_nar_p3 =
        "  for (int fi = ix; fi > 0; fi--) { diff += ix; }\n"
        "  *dp++ += ix;\n"
        "  diff = p2 - p1;\n"
        "  take_i_s(ix, diff);\n"
        "  if (_write(0, p1, strlen(p1)) < 0) return putchar(ix);\n"
        "  return ix + sl + rdi + d2i + (int)d2f + (int)uneg + csum + ssum;\n"
        "}\n";
    char src_nar[2048];
    CDD_SNPRINTF(src_nar, sizeof(src_nar), "%s%s%s", k_nar_p1, k_nar_p2,
                 k_nar_p3);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_nar), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(out != NULL);

    ASSERT(strstr(out, "int g_nar_sz = (int)(sizeof(long long));") != NULL);
    ASSERT(strstr(out, "int diff = (int)(p1 - p2);") != NULL);
    ASSERT(strstr(out, "int sl = (int)(strlen(p1) + 1);") != NULL);
    ASSERT(strstr(out, "int rdi = (int)(sr);") != NULL);
    ASSERT(strstr(out, "int d2i = (int)(strtod(p1, NULL));") != NULL);
    ASSERT(strstr(out, "float d2f = (float)(dv);") != NULL);
    ASSERT(strstr(out, "unsigned int uneg = (unsigned int)(-1);") != NULL);
    ASSERT(strstr(out, "char csum = (char)(c1 + c2);") != NULL);
    ASSERT(strstr(out, "short ssum = (short)(s1 - s2);") != NULL);
    ASSERT(strstr(out, "for (int fi = (int)(ix);") != NULL);
    ASSERT(strstr(out, "diff = (int)((diff) + (ix));") != NULL);
    ASSERT(strstr(out, "*dp++ += (int)(ix);") != NULL);
    ASSERT(strstr(out, "diff = (int)(p2 - p1);") != NULL);
    ASSERT(strstr(out, "take_i_s((int)(ix), (short)(diff));") != NULL);
    ASSERT(strstr(out, "_write(0, p1, (unsigned int)(strlen(p1)))") != NULL);
    ASSERT(strstr(out, "putchar((int)(ix))") != NULL);
    ASSERT(strstr(out, "return (int)(ix + sl + rdi") != NULL);

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 4. 7.6.7: Variable shadowing (`C4456`, `C4457`, `C4459`) & legacy MSVC
        2005 `do { ... } while (0)` -> `while ((0, 0))` (`C4127`) */
  {
    static const char *const k_sh_p1 =
        "#define STEP_M(v) do { /* \"do while (0)\" */ (v)++; } while (0)\n"
        "#define M_2L(ab) do { ab++; } while (1)\n"
        "#define M_5L(total) do { total++; } while (1)\n"
        "#define M_NW1 do { x++; } while\n"
        "#define M_NW2 do { x++; } while +\n"
        "#define M_NW3 do { x++; } while (\n"
        "#define M_NW4 do { x++; } while (0\n"
        "#define M_NW5 do { x++; } while (0 + 1)\n";
    static const char *const k_sh_p2 =
        "struct prec { int prec; int len; };\n"
        "struct g_later_global *g_tag_before_76;\n"
        "int g_prec = 10;\n"
        "int g_fn_only(int x);\n"
        "int shadow_fn(int g_prec, int len) {\n"
        "  struct prec st;\n"
        "  struct prec *sp = &st;\n"
        "  int g_fn_only = 3;\n"
        "  int g_later_global = 4;\n";
    static const char *const k_sh_p3 =
        "  st.len = len;\n"
        "  sp->prec = g_prec;\n"
        "  {\n"
        "    typedef int blk_td_76;\n"
        "    int len = g_prec + 1;\n"
        "    struct LocalS76 { struct InS76 { int len; } in_s; int len; } ls;\n"
        "    int g_prec = (st.len ? len : 0) + 2;\n"
        "    goto len;\n"
        "len:\n"
        "    ls.len = len;\n"
        "    sp->len = len;\n";
    static const char *const k_sh_p4 =
        "    for (int len = 0; len < 2; len++) {\n"
        "      st.len += len + g_prec + ls.len;\n"
        "    }\n"
        "  }\n"
        "  for (; st.len < 0; ) { break; }\n"
        "  for (st.len = 1; st.len < 0; ) { break; }\n"
        "  do { st.len++; } while (0);\n"
        "  do st.len++; while (0);\n"
        "  do { st.len++; } while (st.len < 0);\n"
        "  do { st.len++; } while ((0));\n"
        "  do { st.len++; } while (0 + 1);\n"
        "  return st.len + sp->prec + g_fn_only + g_later_global;\n"
        "}\n"
        "int g_later_global = 99;\n";
    char src_sh[2560];
    char *out_sh2 = NULL;
    CDD_SNPRINTF(src_sh, sizeof(src_sh), "%s%s%s%s", k_sh_p1, k_sh_p2, k_sh_p3,
                 k_sh_p4);

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.msvc_ver = 1400;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_sh), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(out != NULL);

    /* Macro and C statement `do ... while (0)` lowered to `while ((0, 0))` */
    ASSERT(strstr(out, "#define STEP_M(v) do { /* \"do while (0)\" */ (v)++; } "
                       "while ((0, 0))") != NULL);
    ASSERT(strstr(out, "do { st.len++; } while ((0, 0));") != NULL);
    ASSERT(strstr(out, "do st.len++; while ((0, 0));") != NULL);

    /* Parameter `g_prec` renamed (`C4459`), `g_fn_only` & `g_later_global`
       NOT renamed, inner `len` and `g_prec` renamed (`C4456`/`C4457`), member
       accesses and `goto len; len:` untouched! */
    ASSERT(strstr(out, "int shadow_fn(int g_prec__cdd_shadow_1, int len)") !=
           NULL);
    ASSERT(strstr(out, "int g_fn_only = 3;") != NULL);
    ASSERT(strstr(out, "int g_later_global = 4;") != NULL);
    ASSERT(strstr(out, "int len__cdd_shadow_2 = g_prec__cdd_shadow_1 + 1;") !=
           NULL);
    ASSERT(strstr(out, "int g_prec__cdd_shadow_3 = "
                       "(st.len ? len__cdd_shadow_2 : 0) + 2;") != NULL);
    ASSERT(strstr(out, "for (int len__cdd_shadow_4 = 0; len__cdd_shadow_4 < 2; "
                       "len__cdd_shadow_4++)") != NULL);
    ASSERT(strstr(out, "st.len += len__cdd_shadow_4 + g_prec__cdd_shadow_3 + "
                       "ls.len;") != NULL);
    ASSERT(strstr(out, "goto len;\nlen:") != NULL);

    /* Re-run shadow pass on emitted output for idempotency */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(out), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out_sh2));
    ASSERT_STR_EQ(out, out_sh2);
    free(out_sh2);
    out_sh2 = NULL;

    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 5. Branch-completion micro-TUs (>64-token expr, >32 params, nested
        fn-ptr-returning fn, `__declspec`/`_Atomic`/qualifier-macro decls,
        `enum` & inline `struct` decls, postfix unary `-`, `1 + ptr`, float
        binary arith, narrow `char` shift & `~`, undeclared CRT call narrowing,
        `(*fp()) += sz`, compact `d+=sz`, `msvc_ver` thresholds, and `stdin`
        CRT stream shadow exemption) */
  {
    static const char *const k_br_p1 =
        "#define MY_Q76\n"
        "#define IF_DESKTOP(x) x\n"
        "#define M_WRAP76(x) do x while (0)\n"
        "#define NO_DO_76 42\n"
        "#define NULL ((void *)0)\n"
        "extern int errno;\n"
        "enum E_76 { E76_A = 1 };\n"
        "union U_76 { int a; };\n"
        "struct UBox76 { unsigned int uf; };\n"
        "typedef int MyInt76;\n"
        "typedef int td76_0; typedef td76_0 td76_1; typedef td76_1 td76_2;\n"
        "typedef td76_2 td76_3; typedef td76_3 td76_4; typedef td76_4 td76_5;\n"
        "typedef td76_5 td76_6; typedef td76_6 td76_7; typedef td76_7 "
        "td76_8;\n";
    static const char *const k_br_p1b =
        "typedef int ArrTd76[2];\n"
        "unsigned int get_u76b(void);\n"
        "unsigned int fn_1u76(int a);\n"
        "int *get_ip76(void);\n"
        "int var_fn76(int a, ...);\n"
        "void (*ret_fp2_76(int (*cb)(int)))(int) { return 0; }\n"
        "int (paren_fn76)(int a) { return a; }\n";
    static const char *const k_br_p1c =
        "int fn_dec_attr76(int fp(int) MY_Q76) { return fp ? 1 : 0; }\n"
        "int xato_p76(unsigned MY_Q76 lower) { return (int)lower; }\n"
        "static float ret_f76(double d) { return d; }\n"
        "static size_t ret_sz_neg76(unsigned int u) { return (size_t)-u; }\n"
        "static long llp_cal76(long lp, unsigned long ulp) {\n"
        "  lp = (long)\"a\"; ulp = (unsigned long)\"b\";\n"
        "  return lp + (long)ulp;\n"
        "}\n"
        "static int unm_cal76(int, int b) { return b; }\n";
    static const char *const k_br_p2 =
        "int br_76_fn(size_t sz, unsigned int u, unsigned int *up,\n"
        "             struct UBox76 bx, struct UBox76 *bxp,\n"
        "             unsigned int uarr[2], double dv, char c1, char *cp,\n"
        "             wint_t wi, unsigned char uc, long long sll) {\n"
        "  __declspec(align(8)) int al_v = sz;\n"
        "  _Atomic(int) at_v = sz;\n"
        "  _Atomic int at_p = 0;\n"
        "  MY_Q76 int q_i = sz;\n"
        "  MY_Q76 struct UBox76 q_bx;\n"
        "  struct { struct { int in_f; } in_s; int f; } anon_s = { { 1 }, 2 "
        "};\n"
        "  enum E_76 ev = E76_A;\n"
        "  enum { ANON_E76 = 1 } aev = ANON_E76;\n";
    static const char *const k_br_p2b =
        "  union U_76 uv = { 0 };\n"
        "  static IF_DESKTOP(long long MY_Q76) int if_loc76;\n"
        "  int IF_NOT_FN76 = 0;\n"
        "  size_t m64_76 = sz & ~(sz + 1U);\n"
        "  ArrTd76 av76 = { 1, 2 };\n"
        "  void *vp76 = &av76;\n"
        "  int (MY_Q76 *ap_q76)[2] = vp76;\n"
        "  UnknownHdrTy76 uht = 0;\n"
        "  td76_8 deep_td = sz;\n"
        "  int (*lfp)(int) = 0;\n"
        "  int (** const lfp2)(int) = 0;\n"
        "  int (*(*lfp_n)(int))(int) = 0;\n"
        "  int (paren_loc) = (int)sz;\n";
    static const char *const k_br_p2c = "  MyInt76 **mpp = 0;\n"
                                        "  MyInt76 *mp_arr[2];\n"
                                        "  MyInt76 *mp1 = 0, * const mp2[2];\n"
                                        "  MyInt76 *uninit_p1, *uninit_p2;\n"
                                        "  unsigned plain_u = 1U;\n"
                                        "  _Bool b_v = sz;\n"
                                        "  float f_v = (float)ret_f76(dv);\n"
                                        "  double d_e1 = 1e2 + 1E2 + f_v;\n"
                                        "  double i2d = al_v;\n"
                                        "  short s_lit = 7;\n"
                                        "  short s2s = s_lit;\n"
                                        "  int br_sc = { 1 };\n"
                                        "  int errno = 0;;\n";
    static const char *const k_br_p3 =
        "  __asm__(\"\");\n"
        "  u * 1U; u * u; u * get_u76b();\n"
        "  plain_u = -plain_u;\n"
        "  if (u) -u;\n"
        "  int n_neg_sz = -sz;\n"
        "  unsigned int n1 = -*up + -bx.uf + -bxp->uf + -uarr[0];\n"
        "  unsigned int n2 = -get_u76b() + -(u + 1U) + (unsigned int)-sizeof "
        "u;\n"
        "  unsigned int n2b = -u++ + -u-- + -(unsigned int)sizeof(u);\n"
        "  unsigned int n3 = u++ - 1U + u-- - 1U + fn_1u76(1) - u + "
        "uarr[0] - 1U;\n"
        "  int c_sub = 'a' - 1 + (int)ret_sz_neg76(u) + ('a' + 1);\n";
    static const char *const k_br_p3b =
        "  int p_diff2 = (1 + cp) - (cp - 1) + ((\"ab\" + 1) - (\"ab\" - 1));\n"
        "  int f_add = (dv + 1.0) + (1 + dv) + (int)i2d + s2s;\n"
        "  int u_sl = strlen(cp) + (int)strtod(cp, 0);\n"
        "  int unk_sh = (uht << 1) + (c1 + 100) + (int)(uarr[0] + -1 + sz);\n"
        "  char c_sh = c1 << 1;\n"
        "  char c_not = ~c1;\n"
        "  int sh_p = (int)((u << (1 + 2) + 3) + (u << 1 << 2) + "
        "(u << 1 >> 2));\n"
        "  int sh_p2 = (int)((u << al_v++) + (u << 'a' + 1) + (u << 1 - 2) + "
        "(u << +1) + (u << 1 + +2));\n"
        "  int sh_asgn = (al_v += 1);\n"
        "  int arr_bw[] = { u & 1U == 0U };\n";
    static const char *const k_br_p4 =
        "#undef UNUSED_PP_76\n"
        "  plain_u & 1U == 0U;\n"
        "  al_v = (plain_u & 1U == 0U);\n"
        "  { u & 1U == 0U; }\n"
        "  if ((u & 1U == 0U && al_v) || (al_v && 1U & u == 0U) || "
        "(al_v != 1 & q_i != 2)) {}\n"
        "  if ((al_v == 1 == 2 & q_i) || (u & 1U == 0U == 1U) || "
        "(q_i & &al_v != 0 & u == 0U) || (plain_u & u & 1U == 0U)) {}\n";
    static const char *const k_br_p4a =
        "  if ((u << 1 == 0U) || (u << 1 != 0U) || (u << 1 < 4U)) {}\n"
        "  if ((u & 1U << 2 == 0U) || (1U << 2 & u == 0U)) {}\n"
        "  al_v = al_v ? u & 1U == 0U : u & 2U == 0U;\n"
        "  if (wi == -1 || -1 == wi || uc == -1 || -1 == uc || u < sll) {}\n"
        "  if (-1.0 < dv || u == -1U || -al_v < 0) {}\n";
    static const char *const k_br_p4b =
        "  if (((al_v = get_ip76() != 0) && q_i) || ((al_v = 1) || q_i) || "
        "(((al_v = 1) & &q_i)) || (((al_v = 1) & q_i))) {}\n"
        "  if ((al_v = q_i << 1) || (al_v = 1) & &q_i || (al_v = 1) | q_i || "
        "(q_i ? al_v : 0)) {}\n"
        "  if ((al_v = q_i = 1) || (al_v=1) || (u=1U)) {}\n"
        "  for (int br_fi = { 1 }; br_fi < 0; br_fi++) {}\n"
        "  for (al_v = 0; ; ) { break; }\n";
    static const char *const k_br_p4c =
        "  av76[0] = al_v;\n"
        "  sh_asgn <<= 1;\n"
        "  (*get_ip76()) += sz;\n"
        "  M_WRAP76({ q_i = 0; al_v += sz; });\n"
        "  M_WRAP76({ (struct UBox76){0}.uf += 1U; al_v += (struct "
        "UBox76){0}.uf });\n"
        "  al_v = (true + false + E76_A + UNDECL_FM76);\n"
        "  *up-- += sz; up[0 + 1] += sz; up[0 + +1] += sz;\n"
        "  al_v+=sz;\n"
        "  al_v = (q_i != 0) + (q_i == 1) + (q_i <= 2) + (q_i >= 0);\n"
        "  (q_i = 1, al_v = sz); q_i = al_v = sz; q_i ? al_v += sz : 0;\n"
        "lbl_n76: al_v = sz;\n";
    static const char *const k_br_p4d =
        "  llp_cal76((long)cp, (unsigned long)cp);\n"
        "  llp_cal76(sz, sz);\n"
        "  unm_cal76(1, sz);\n"
        "  var_fn76(1, sz);\n"
        "  q_bx.uf = 0U;\n"
        "  anon_s.f = isalpha(sz) + (int)if_loc76 + IF_NOT_FN76 + "
        "(int)m64_76;\n"
        "  if (lfp || lfp2 || lfp_n || mp1 || mp2[0] || mpp || mp_arr[0] || "
        "ap_q76 || av76[0] || uninit_p1 || uninit_p2 || uv.a) {}\n";
    static const char *const k_br_p4e =
        "  return al_v + at_v + at_p + q_i + (int)q_bx.uf + anon_s.f + "
        "(int)ev + (int)aev + errno + n_neg_sz + (int)(n1 + n2 + n2b + n3) + "
        "c_sub + p_diff2 + f_add + u_sl + unk_sh + c_sh + c_not + sh_p + "
        "sh_p2 + sh_asgn + deep_td + paren_loc + (int)b_v + (int)d_e1 + "
        "s_lit + br_sc + arr_bw[0] + (int)plain_u;\n"
        "}\n";
    char src_br[8192];
    char p33_tu[2048];
    char deep_b_tu[1024];
    char long_id[108];
    char long_tu[1024];
    size_t pos = 0;
    int pi;

    CDD_SNPRINTF(src_br, sizeof(src_br), "%s%s%s%s%s%s%s%s%s%s%s%s%s%s",
                 k_br_p1, k_br_p1b, k_br_p1c, k_br_p2, k_br_p2b, k_br_p2c,
                 k_br_p3, k_br_p3b, k_br_p4, k_br_p4a, k_br_p4b, k_br_p4c,
                 k_br_p4d, k_br_p4e);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg.msvc_ver = 1400;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_br), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(out != NULL);
    ASSERT(strstr(out, "int n_neg_sz = (int)(((size_t)0 - (sz)));") != NULL);
    ASSERT(strstr(out, "(*get_ip76()) += (int)(sz);") != NULL);
    ASSERT(strstr(out, "isalpha((int)(sz))") != NULL);
    ASSERT(strstr(out, "int errno = 0;") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* >32 formal parameters + >64-token expression + `msvc_ver = 1920` */
    pos += (size_t)CDD_SNPRINTF(p33_tu + pos, sizeof(p33_tu) - pos,
                                "int many_p76(");
    for (pi = 0; pi < 34; pi++) {
      pos += (size_t)CDD_SNPRINTF(p33_tu + pos, sizeof(p33_tu) - pos,
                                  "%sint p%d", pi > 0 ? ", " : "", pi);
    }
    pos += (size_t)CDD_SNPRINTF(p33_tu + pos, sizeof(p33_tu) - pos,
                                ") {\n  int s = 0");
    for (pi = 0; pi < 34; pi++) {
      pos += (size_t)CDD_SNPRINTF(p33_tu + pos, sizeof(p33_tu) - pos, " + p%d",
                                  pi);
    }
    pos +=
        (size_t)CDD_SNPRINTF(p33_tu + pos, sizeof(p33_tu) - pos,
                             ";\n  do { s++; } while (0);\n  return s;\n}\n");
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    cfg.msvc_ver = 1920;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(p33_tu), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "while (0);") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
#ifdef CDD_BUILD_TESTS
    for (pi = 1; pi <= 20; pi++) {
      cdd_c_error_t mrc33;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(p33_tu), &tree));
      g_gnu_malloc_fail = pi;
      mrc33 = cdd_transform_msvc(tree, &cfg);
      g_gnu_malloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc33 == CDD_C_SUCCESS)
        break;
    }
    for (pi = 1; pi <= 600; pi++) {
      static const char *const k_wat_fi =
          "#define IF_DESKTOP(x) x\n"
          "int fp_fi76(int (** const fp)(int)) {\n"
          "  static IF_DESKTOP(long /*c*/) int l_if;\n"
          "  l_if = 0;\n"
          "  return (int)l_if;\n"
          "}\n";
      cdd_c_error_t frc76;
      int rem76 = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_wat_fi), &tree));
      CDD_STEP_FAIL_BEGIN(pi);
      frc76 = cdd_transform_msvc(tree, &cfg);
      rem76 = g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc76 == CDD_C_SUCCESS && rem76 > 0)
        break;
    }
#endif

    /* 65-deep nested blocks + 100-char identifier + EOF/malformed micro-TUs */
    pos = 0;
    pos += (size_t)CDD_SNPRINTF(deep_b_tu + pos, sizeof(deep_b_tu) - pos,
                                "void deep65(void) {");
    for (pi = 0; pi < 65; pi++)
      deep_b_tu[pos++] = '{';
    pos += (size_t)CDD_SNPRINTF(deep_b_tu + pos, sizeof(deep_b_tu) - pos,
                                "for (int d = 0; d < 1; d++) {}");
    for (pi = 0; pi < 65; pi++)
      deep_b_tu[pos++] = '}';
    deep_b_tu[pos++] = '}';
    deep_b_tu[pos] = '\0';
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(deep_b_tu), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    memset(long_id, 'a', 100);
    long_id[100] = '\0';
    CDD_SNPRINTF(long_tu, sizeof(long_tu),
                 "int %s_f(int %s) { int x = %s_f(1) + (%s * 1); "
                 "%s * x; return x; }\n",
                 long_id, long_id, long_id, long_id, long_id);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(long_tu), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    {
      static const char *const k_76_eof_tus[] = {
          "+ -1",
          "+ + -1",
          "1 - - 2",
          "unsigned g_upp = -1U + +1U;",
          "1 << 2 <",
          "1 << 2 +",
          "< 1 & 2 == 0",
          "& 1 & 2 == 0",
          "; & 1 == 0",
          "; | 1 == 0",
          "1 & ; 0",
          "1 & 2 == 0",
          "int g = 1 & 2 == 0",
          "int g = 1 & 2 ==",
          "int g = 1 &",
          "& x",
          "-x",
          "int g = -",
          "int g = -+",
          "int g = -sizeof",
          "int g = -sizeof()",
          "int g = -sizeof(int)",
          "struct S { int a; }; int f(void) { return -sizeof(struct S){0}; }",
          ("struct S { unsigned a; }; unsigned f(void) { return -(struct "
           "S){1U}.a; }"),
          "int g = -( )",
          "int g = -(size_t)",
          "int g = -'a' + -\"s\"",
          "void f(void) { -; }",
          "struct S { unsigned a; }; unsigned f(struct S *p) { return -p->; }",
          "unsigned f(unsigned u) { return -u++; }",
          "unsigned f(unsigned u) { return -u + 1U; }",
          "void f(void) { for }",
          "void f(void) { for ; }",
          "void f(void) { do }",
          "void f(void) { do {} }",
          "void f(void) { do ; not_while; }",
          "void f(void) { do ; while }",
          "void f(void) { do ; while (0 }",
          "void f(void) { do ; while [0]; }",
          "void f(int s, unsigned u) { < u; u < ; }",
          "void f(void) { int x = ; }",
          "void f(void) { int x; x = ; x = 1, = 2; }",
          "void f(void) { if }",
          "void f(void) { if ; }",
          "void f(void) { if () {} }",
          "void f(int x) { if (= x) {} if (x =) {} }",
          "void f(int x) { if (< x) {} if (x <) {} if ((x = 1 &)) {} }",
          "void f(void) { return; }"};
      static const char *const k_76_trunc_tus[] = {
          ("struct S { unsigned a; };\n"
           "unsigned g_arr[2];\n"
           "unsigned g_tr = -(size_t)1 + -sizeof(int) + -((struct S *)0)->a + "
           "-g_arr[0] + (1 & 2 == 0);\n"
           "do { g_tr = 1; } while (0);\n"),
          "int g_if_tr; if ((g_if_tr = 1)) {}"};
      size_t ei;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
      cfg.msvc_ver = 1400;
      cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;
      for (ei = 0; ei < sizeof(k_76_eof_tus) / sizeof(k_76_eof_tus[0]); ei++) {
        if (cdd_cst_parse(az_span_create_from_str(k_76_eof_tus[ei]), &tree) ==
            CDD_C_SUCCESS) {
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
        }
      }
      /* Token-prefix truncation & delimiter mutation on file-scope/fn TUs */
      for (ei = 0; ei < 2; ei++) {
        size_t orig_sz = 0;
        size_t tsz;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_76_trunc_tus[ei]), &tree));
        orig_sz = tree->base_tokens->size;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        for (tsz = 1; tsz < orig_sz; tsz++) {
          cdd_token_list_t *orig_tl;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_76_trunc_tus[ei]),
                                  &tree));
          orig_tl = tree->base_tokens;
          orig_tl->size = tsz;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
          if (tree->base_tokens == orig_tl)
            orig_tl->size = orig_sz;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
        }
      }
      /* Unclosed-delimiter mutation inside parsed TUs (`rb == total`,
         `cpd != 0`, `b4 == 0`, `op_s == total`, `mi == total`, `cl == total`,
         `lp == total`) */
      {
        static const char *const k_mut_tus[] = {
            "void f(void) { do { int a = 1; } while (0); }",
            "int g = (1 + 2) - 1;",
            "(1 + 2) - 1",
            "void f(void) { if (1) {} }",
            "int g = - 1",
            "struct S { unsigned a; }; unsigned g_p = -((struct S *)0)->a",
            "unsigned g_a[2]; unsigned g_b = -g_a[0]",
            "void f(void) { if (1) {} }",
            "unsigned g_u1 = 1U; unsigned g_u2 = -g_u1 + 1U"};
        size_t mi;
        for (mi = 0; mi < 9; mi++) {
          if (cdd_cst_parse(az_span_create_from_str(k_mut_tus[mi]), &tree) ==
              CDD_C_SUCCESS) {
            size_t ti;
            for (ti = 0; ti < tree->base_tokens->size; ti++) {
              cdd_token_t *tk = &tree->base_tokens->tokens[ti];
              if (mi == 0 && tk->kind == CDD_TOKEN_RBRACE) {
                tk->kind = CDD_TOKEN_SEMICOLON;
              } else if (mi == 1 && tk->kind == CDD_TOKEN_LPAREN) {
                tk->kind = CDD_TOKEN_SEMICOLON;
              } else if (mi == 3 && tk->kind == CDD_TOKEN_RPAREN && ti > 4) {
                tk->kind = CDD_TOKEN_SEMICOLON;
              } else if (mi == 4 && tk->kind == CDD_TOKEN_NUMBER) {
                tk->length = 0;
              } else if (mi == 5 && ti + 1 == tree->base_tokens->size) {
                tk->length = 0;
              } else if (mi == 6 && tk->kind == CDD_TOKEN_RBRACKET && ti > 6) {
                tk->kind = CDD_TOKEN_SEMICOLON;
              } else if (mi == 7 && ti > 6) {
                tk->length = 0;
              } else if (mi == 8 && ti + 2 >= tree->base_tokens->size) {
                tk->length = 0;
              }
            }
            ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
            tree = NULL;
          }
        }
      }
    }
  }

  /* 5b. BusyBox prototype trailing attributes (`FAST_FUNC`/`NORETURN`) and
         `UNUSED_PARAM` parameter extraction */
  {
    const char *bb_proto_src =
        "struct S76 { int a; };\n"
        "static int eval76(char *, int) FAST_FUNC;\n"
        "static int dot76(int, char **) FAST_FUNC;\n"
        "static void err76(const char *) FAST_FUNC;\n"
        "static void skip76(ext_td_t *ah UNUSED_PARAM,\n"
        "                   const ext_td_t fl CUSTOM_ATTR,\n"
        "                   struct S76 st UNUSED_PARAM,\n"
        "                   STATE_PARAM unsigned int cnt CUSTOM_ATTR,\n"
        "                   ext_td_t *) {\n"
        "  int v = 1;\n"
        "  switch (v) { default: case 1: do (void *)v; while (0); }\n"
        "}\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(bb_proto_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, ")(intptr_t) FAST_FUNC") == NULL);
    ASSERT(strstr(out, "&UNUSED_PARAM") == NULL);
    ASSERT(strstr(out, "&CUSTOM_ATTR") == NULL);
    ASSERT(strstr(out, "__cdd_unused_param(&ah)") != NULL);
    ASSERT(strstr(out, "__cdd_unused_param(&fl)") != NULL);
    ASSERT(strstr(out, "__cdd_unused_param(&st)") != NULL);
    ASSERT(strstr(out, "__cdd_unused_param(&cnt)") != NULL);
    ASSERT(strstr(out, "(void *)(intptr_t)v") != NULL);
    C_CDD_FREE(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  {
    static const char k_iconv_deref[] =
        "typedef int td_p76;\n"
        "void kn_deref76(int *ip, size_t *sp, size_t n,\n"
        "                int ATTR_UNUSED(u_to), int cb_i(int),\n"
        "                int cb_sz(size_t), int cb_td(td_p76),\n"
        "                int cb_2(int a)) {\n"
        "  { \n#ifndef NO_OMP_76\n    size_t n = 2;\n#endif\n"
        "    *ip = n;\n  }\n"
        "  *sp += n;\n}\n"
        "#if 1\n"
        "void ic_deref76(char **inbuf, size_t *inleft) {\n"
        "  size_t n = 1;\n"
        "  { \n#if defined(_OPENMP)\n    size_t n = 2;\n#endif\n"
        "    *inbuf += n;\n  }\n"
        "  *inleft -= n;\n}\n"
        "#endif\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_iconv_deref), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "*ip = (int)(n);") != NULL);
    ASSERT(strstr(out, "*inbuf += n;") != NULL);
    ASSERT(strstr(out, "*inleft -= n;") != NULL);
    ASSERT(strstr(out, "__cdd_unused_param(&u_to)") != NULL);
    ASSERT(strstr(out, "ATTR_UNUSED != 0") == NULL);
    ASSERT(strstr(out, "if (cb_i != 0) {}") != NULL);
    ASSERT(strstr(out, "if (cb_sz != 0) {}") != NULL);
    ASSERT(strstr(out, "if (cb_td != 0) {}") != NULL);
    ASSERT(strstr(out, "if (cb_2 != 0) {}") != NULL);
    C_CDD_FREE(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

#ifdef CDD_BUILD_TESTS
  /* 6. Complete fault-injection sweeps (`g_cdd_step_fail`, `g_gnu_malloc_fail`,
        `g_gnu_replace_fail`, `g_cdd_alloc_fail`) reaching every Section 7.6
        sub-pass */
  {
    static const char *const k_76_faults[] = {
        ("#include <nonnull_hdr76.h>\n"
         "#define M76(a) do { /* 'q' */ (a)++; } while ( 0 )\n"
         "#define MY_NULL_76 NULL\n"
         "void (*rfp_f76(int u))(int) { return 0; }\n"),
        ("int g_f76 = 1;\n"
         "size_t strlen(const char *s);\n"
         "int f76a(int g_f76, int unused_p, register int rp, size_t sz, const "
         "char *s) {\n"
         "#ifdef EMPTY_76\n#endif\n#undef U76_F\n"
         "  _Atomic(int) at_f = sz; struct { int in_a; } inl_f = { 0 };\n"
         "  typedef int td_f; td_f *tp_u; int (*fp_f)(int) = 0;\n"
         "  int x = strlen(s);\n"
         "  if (at_f || inl_f.in_a || fp_f || tp_u) return rp + x;\n"
         "  return sz + (size_t)x;\n}\n"),
        ("struct FBx76 { unsigned int uf; };\n"
         "char *strerror(int e);\nunsigned int fn_1u_f76(int a);\n"
         "int f76b(unsigned int u, int unused_b) {\n#ifdef EXTRA_76\n  int y = "
         "0;\n#endif\n"
         "  struct FBx76 ag = { 0 }; unsigned int ua[1] = { 0 };\n"
         "  unsigned int nu = -(unsigned int)u + (unsigned int)-sizeof(int) +\n"
         "    -(u + 1U) + -ag.uf + -ua[0] + (fn_1u_f76(1) - u);\n"
         "  if (u) -u;\n  if (u) strerror(1);\n"
         "  return -u ? (int)nu : 0;\n}\n"),
        ("void tk_76(int a);\n"
         "int f76c(unsigned int u, size_t sz, int *p, long sl) {\n"
         "  int x = u & 1U == 0U; int y = 0;\n"
         "  if ((x = (int)u) && (u & 1U == 0U) && (0U == u & 1U) &&\n"
         "      (x == 1 & sl == 2) && (sz == -1 || -1 == sz || u < x || u < "
         "sl)) {\n"
         "    int x = 2;\n"
         "    for (int x = sz; (y = x); x--) { y += sz; *p++ += sz; }\n"
         "    tk_76(sz + (size_t)(x << 1 + 2));\n  }\n"
         "  do { x++; } while (0);\n  do x++; while (0);\n  return x;\n}\n"),
        "#pragma once\n#include <stddef.h>\nstatic int h76_o(int u) { return "
        "0; }\n",
        "#ifndef H76_G\n#define H76_G\nstatic int h76_g(int u) { return 0; "
        "}\n#endif\n",
        ("#define bb_m76(argc, argv) bb_m76(argv)\n"
         "static int bb_m76(int argc, char **argv) { return argv != 0; }\n"
         "static int bb_if76(IF_FOO(int x,) char *p IF_BAR(, char *sc)) {\n"
         "  IF_DESKTOP(long long) int n = 0;\n"
         "  IF_PLAIN int m = 0;\n"
         "  IF_DESKTOP(n += 1;)\n"
         "  return (p != 0) + (int)n + m;\n}\n"),
        ("struct S76 { int a; };\n"
         "static int eval76(char *, int) FAST_FUNC;\n"
         "static int dot76(int, char **) FAST_FUNC;\n"
         "static void err76(const char *) FAST_FUNC;\n"
         "static void skip76(ext_td_t *ah UNUSED_PARAM,\n"
         "                   const ext_td_t fl CUSTOM_ATTR) {\n"
         "  int v = 1;\n"
         "  do (void *)v; while (0);\n}\n"),
        ("typedef int td_p76;\n"
         "void kn_f76(int *ip, size_t *sp, size_t n, int ATTR_UNUSED(ut),\n"
         "            int cbi(int), int cbs(size_t), int cbt(td_p76),\n"
         "            int cb2(int a)) { *ip = n; *sp += n; }\n"
         "#if 1\nvoid ic_f76(char **ib) { size_t n = 1; *ib += n; "
         "}\n#endif\n")};
    size_t ti;
    int fk;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    cfg.msvc_ver = 1400;
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;
    for (ti = 0; ti < sizeof(k_76_faults) / sizeof(k_76_faults[0]); ti++) {
      for (fk = 1; fk <= 10000; fk++) {
        int rem = 0;
        cdd_c_error_t frc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_76_faults[ti]), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        frc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 1500; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_76_faults[ti]), &tree));
        g_gnu_malloc_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 1000; fk++) {
        int rem = 0;
        cdd_c_error_t rrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_76_faults[ti]), &tree));
        g_gnu_replace_fail = fk;
        rrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (rrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 1500; fk++) {
        int rem = 0;
        cdd_c_error_t arc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_76_faults[ti]), &tree));
        g_cdd_alloc_fail = fk;
        arc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (arc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif

  PASS();
}

/**
 * @brief Regression test for GNU Awk (`gawk`) Bison statement-prefix object
 * macros (`YY_IGNORE_MAYBE_UNINITIALIZED_END`) before assignments/declarations
 * and relational `<=` / `>=` comparisons inside `assert(...)`.
 * @return greatest_test_res
 */
TEST test_msvc_port_gawk_prefix_macros_and_rel_assert(void) {
  static const char k_src0_a[] =
      "#define YY_IGN_END \\\r\n\t_Pragma(\"GCC diagnostic pop\")\n"
      "#define YY_IGN_LF \\\n\n\n"
      "#define YY_IGN_R \r\n"
      "#define\tYY_IGN_END\n"
      "#define YY_IGN_END_EX 1\n"
      "#define YY_IGN_END(a) (a)\n"
      "#define YY_AMB\n"
      "#define YY_AMB int\n"
      "#define YY_PRAG __pragma(warning(pop))\n"
      "#define YY_ATTR __attribute__((unused))\n"
      "#define YY_BLK { x++; }\n"
      "#define YY_SEMI ;\n"
      "#define YY_FN(x) (x)\n"
      "#define MY_INT_T int\n";
  static const char k_src0_b[] =
      "typedef int real_td_t;\n"
      "int yychar;\n"
      "int gawk_yyparse(int x) {\n"
      "  int yychar = 0;\n"
      "  if (x > 0) {\n"
      "    YY_IGN_END\n"
      "    yychar = -2;\n"
      "    YY_BLK\n"
      "    yychar = -3;\n"
      "    YY_SEMI\n"
      "    yychar = -4;\n"
      "    YY_PRAG YY_ATTR int inner_v = 1;\n"
      "    real_td_t td_v = 2;\n"
      "    MY_INT_T mac_v = 3;\n"
      "    YY_AMB amb_v = 4;\n"
      "    yychar += inner_v + td_v + mac_v + amb_v;\n"
      "  }\n"
      "  return yychar;\n"
      "}\n";
  const char *k_src1_a =
      "#define UNUSED_PARAM\n"
      "typedef int GawkTd76;\n"
      "void assert(int c);\n"
      "typedef unsigned long long size_t;\n"
      "struct GawkWhy { void **buckets; unsigned int u; };\n"
      "struct GawkNode { int tag; };\n"
      "int gawk_fp_par(int (** const fp)(int), struct GawkNode gn,\n"
      "                GawkTd76 gt UNUSED_PARAM) { return fp ? gn.tag : 0; }\n"
      "unsigned long gawk_hash(unsigned long sz, void *p);\n";
  const char *k_src1_b =
      "int gawk_profile_assert(int lvl, int a, struct GawkNode *sym,\n"
      "                        size_t code1) {\n"
      "  unsigned long h = gawk_hash(1UL, NULL);\n"
      "  sym->ahcode = code1; sym->tag = code1;\n"
      "  assert(lvl >= 0); lvl++; assert(lvl <= 10); assert(= 1);\n"
      "  assert(<= 1); assert(a--);\n"
      "  assert((a <<= 1) != 0); assert((a >>= 1) != 0); assert((a = 3) != "
      "0);\n"
      "  if (sym->buckets != NULL && sym->u != 0U && sym->buckets[0]) return "
      "(int)h;\n"
      "  return lvl + a + sym->tag;\n"
      "}\n";
  char src0_buf[960];
  char src1_buf[1024];
  const char *k_srcs[4];
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  CDD_SNPRINTF(src0_buf, sizeof(src0_buf), "%s%s", k_src0_a, k_src0_b);
  CDD_SNPRINTF(src1_buf, sizeof(src1_buf), "%s%s", k_src1_a, k_src1_b);
  k_srcs[0] = src0_buf;
  k_srcs[1] = src1_buf;
  k_srcs[2] = "int gawk_long_id_edge(void) {\n"
              "  int "
              "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
              "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb;\n"
              "  "
              "cccccccccccccccccccccccccccccccccccccccccccccccc"
              "dddddddddddddddddddddddddddddddddddddddddddddddd\n"
              "  x = 1;\n"
              "  return 0;\n"
              "}\n";
  k_srcs[3] =
      "void assert(int c);\n"
      "int jq_expand_call(int op1, int op2) {\n"
      "  int b = 1;\n"
      "  switch (op1) {\n"
      "  default: assert(0 && \"Unknown function type\"); break;\n"
      "  case 1: {\n"
      "    int b = 2;\n"
      "    switch (op2) {\n"
      "    default: assert(0 && \"Unknown type of parameter\"); break;\n"
      "    case 2: b += 3; break;\n"
      "    case 3: EXT_UNREACH_STMT break;\n"
      "    }\n"
      "    return b;\n"
      "  }\n"
      "  case 4: EXT_UNREACH_STMT break;\n"
      "  }\n"
      "  return b;\n"
      "}\n";

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;

  /* 1. Bison `YY_IGN_END` before `yychar = -2;` must not shadow-rename */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_srcs[0]), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "yychar__cdd_shadow_1") != NULL);
  ASSERT(strstr(out, "yychar__cdd_shadow_2") == NULL);
  C_CDD_FREE(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 2. Relational `assert(lvl >= 0)` / `assert(lvl <= 10)` not hoisted */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_srcs[1]), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "assert(lvl >= 0)") != NULL);
  ASSERT(strstr(out, "assert(lvl <= 10)") != NULL);
  ASSERT(strstr(out, "lvl__cdd_shadow") == NULL);
  ASSERT(strstr(out, "(unsigned int)(sym->buckets)") == NULL);
  ASSERT(strstr(out, "sym->ahcode = (int)") == NULL);
  ASSERT(strstr(out, "sym->tag = (int)(code1)") != NULL);
  ASSERT(strstr(out, "__awm_assert_ok = (a <<= 1 != 0)") != NULL ||
         strstr(out, "__awm_assert_ok = ((a <<= 1) != 0)") != NULL);
  C_CDD_FREE(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 3. >=96-char identifier & non-ID-start token guard */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_srcs[2]), &tree));
  tree->base_tokens->tokens[0].start = (const uint8_t *)"{bad}";
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 3b. Same-line `default: assert(0 && ...); break;` (`jq/src/compile.c`) */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_srcs[3]), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "#endif\n") != NULL);
  ASSERT(strstr(out, "#endif break") == NULL);
  ASSERT(strstr(out, "break__cdd_shadow") == NULL);
  ASSERT(strstr(out, "b__cdd_shadow_") != NULL);
  C_CDD_FREE(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 4. Header-defined `{ ... }` statement-prefix macros (`PRIV_START`) */
  {
    const char *inc_d[1];
    static const char k_priv_tu[] =
        "#define lzma_attribute(x)\n"
        "#define ATTR_UNUSED(p) p\n"
        "#define undef1 __unused\n"
        "#include \"test_privs_pfx.h\"\n"
        "typedef int priv_td_t;\n"
        "int check_perm_priv(int x, const int *filter "
        "lzma_attribute((__unused__)), int server undef1, "
        "priv_td_t ATTR_UNUSED(td_par)) {\n"
        "  int fp = 0;\n"
        "  if (x > 0) {\n"
        "    PRIV_START\n"
        "    fp = 1;\n"
        "    UNKNOWN_EXT_TD inner_u = 2;\n"
        "    fp += inner_u;\n"
        "  }\n"
        "  return fp;\n"
        "}\n";
    ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_priv_pfx_dir"));
    ASSERT_EQ(CDD_C_SUCCESS,
              write_to_file("test_priv_pfx_dir/test_privs_pfx.h",
                            "#define HDR_Q_CONST const\n"
                            "#define OTHER_PRIV { }\n"
                            "#define PRIV_START { if (x < 0) return -1; }\n"));
    inc_d[0] = "test_priv_pfx_dir";
    cfg.include_dirs = inc_d;
    cfg.num_include_dirs = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_priv_tu), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "fp__cdd_shadow") == NULL);
    C_CDD_FREE(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    cfg.include_dirs = NULL;
    cfg.num_include_dirs = 0;
    remove("test_priv_pfx_dir/test_privs_pfx.h");
#ifdef _WIN32
    _rmdir("test_priv_pfx_dir");
#else
    rmdir("test_priv_pfx_dir");
#endif
  }

#ifdef CDD_BUILD_TESTS
  {
    size_t si;
    int fk;
    for (si = 0; si < sizeof(k_srcs) / sizeof(k_srcs[0]); si++) {
      for (fk = 1; fk <= 2500; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_srcs[si]), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        frc = cdd_transform_msvc(tree, &cfg);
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
  PASS();
}

/**
 * @brief Test suite shard 1/4 for MSVC port transformer.
 */
SUITE(transformer_msvc_port_suite) {
  RUN_TEST(test_cdd_transform_msvc);
  RUN_TEST(test_cdd_transform_msvc_context);
  RUN_TEST(test_cdd_transform_msvc_builder_fails);
  RUN_TEST(test_cdd_transform_msvc_auto_win_and_arity);
  RUN_TEST(test_cdd_transform_msvc_llp64_bsd_and_sdk_hygiene);
  RUN_TEST(test_cdd_transform_msvc_toybox_bsd_and_sdk_guards);
}

/**
 * @brief Test suite shard 2/4 for MSVC port transformer.
 */
SUITE(transformer_msvc_port_p2_suite) {
  RUN_TEST(test_cdd_transform_msvc_branch_completion);
  RUN_TEST(test_msvc_port_indirect_calls_and_strerror_bracing);
  RUN_TEST(test_msvc_port_sdk_collisions_and_restrict);
  RUN_TEST(test_msvc_port_llp64_and_watcom_reproducers);
  RUN_TEST(test_msvc_port_edge_branches_and_faults);
  RUN_TEST(test_msvc_port_wave02_linux_error_guards_and_taint);
}

/**
 * @brief Test suite shard 3/4 for MSVC port transformer.
 */
SUITE(transformer_msvc_port_p3_suite) {
  RUN_TEST(test_msvc_port_dynamic_table_scaling_and_oom);
  RUN_TEST(test_msvc_port_ws3_restrict_spellings);
  RUN_TEST(test_msvc_port_ws5_7_1_scoped_and_addr_taint);
  RUN_TEST(test_msvc_port_ws5_7_2_llp64_casts_masks_fmt_shifts);
  RUN_TEST(test_msvc_port_ws5_7_3_atomic_and_array_ptrs);
  RUN_TEST(test_msvc_port_ws5_7_4_assert_and_struct_zero_init);
  RUN_TEST(test_msvc_port_ws5_7_5_sdk_safecrt_preproc_posix_ptrs);
}

/**
 * @brief Test suite shard 4/4 for MSVC port transformer.
 */
SUITE(transformer_msvc_port_p4_suite) {
  RUN_TEST(test_msvc_port_ws5_7_6_w4_clean_lowering);
  RUN_TEST(test_msvc_port_ws5_7_7_dll_extern_data_annotation);
  RUN_TEST(test_msvc_port_gawk_prefix_macros_and_rel_assert);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_MSVC_PORT_SDK_P2_H */
