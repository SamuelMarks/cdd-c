/**
 * @file test_c_lowering_ws5_suites.h
 * @brief WS5 packed/atomic/u8/preproc lowering tests and c_lowering suite
 * registrations.
 */
#ifndef TEST_CDD_TRANSFORM_C_LOWERING_WS5_SUITES_H
#define TEST_CDD_TRANSFORM_C_LOWERING_WS5_SUITES_H

/* clang-format off */
#include "transformers/c_lowering/test_c_lowering_ws4_dce_p2.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Verifies Workstream 5 Section 7.3 in `c_lowering`: `_Atomic` pointer
 * `(void *)`/`(const void *)` casts on memory APIs, `#define _Atomic` /
 * `#define valkey_atomic _Atomic` macro lowering, and 1-byte packed
 * `_Atomic(uint8_t)` / `atomic_uchar` / `atomic_bool` storage preservation.
 * @return greatest_test_res
 */
TEST test_c_lowering_ws5_73_packed_atomic_u8_and_mem_casts(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  const char *c73_a =
      "#include <stdatomic.h>\n"
      "typedef unsigned char uint8_t;\n"
      "typedef unsigned long size_t;\n"
      "#define valkey_atomic _Atomic\n"
      "#define DECL_AT_U8(x) _Atomic ( uint8_t ) x\n"
      "#define DECL_AT_PTR(x) _Atomic(void *) x\n"
      "#define DECL_AT_FP(x) _Atomic(int (*)(int)) x\n"
      "#define NOOP_AT \"_Atomic(int) \\\"q\\\"\" /* _Atomic */ 'a' x_Atomic "
      "_Atomic_y\n";
  const char *c73_b =
      "void free(void *p);\n"
      "void zfree(void *p);\n"
      "void *memset(void *p, int c, size_t n);\n"
      "void *memcpy(void *d, const void *s, size_t n);\n"
      "int memcmp(const void *a, const void *b, size_t n);\n"
      "struct payloadHeader {\n"
      "  _Atomic(uint8_t) type;\n"
      "  atomic_uchar flags;\n"
      "  atomic_bool ok;\n"
      "  uint8_t pad;\n"
      "};\n"
      "struct queue { _Atomic(void *) *buffer; };\n"
      "struct Vtbl { void (*free)(void *); };\n"
      "struct ExtQ { _Atomic(int) *ext_buf; atomic_uchar ext_arr[4]; };\n";
  const char *c73_c1 =
      "int run_q(struct queue *q, struct queue qv, struct payloadHeader *ph,\n"
      "          struct Vtbl *vt, struct UnkQ *uq, _Atomic int *ap,\n"
      "          atomic_int *aip, int *np) {\n"
      "  _Atomic int av = 0;\n"
      "  int old = atomic_fetch_add_explicit(&ph->type, 1, "
      "memory_order_relaxed);\n"
      "  zfree(q->buffer);\n"
      "  zfree(qv.buffer);\n"
      "  free(ap);\n"
      "  memset(&av, 0, sizeof(av));\n";
  const char *c73_c2 =
      "  memcpy(q->buffer, aip, 4);\n"
      "  if (memcmp(q->buffer, ap, 4) == 0) {}\n"
      "  free((void *)ap);\n"
      "  if (memcmp((const void *)ap, (const void *)aip, 4) == 0) {}\n"
      "  free(np);\n"
      "  vt->free(ap);\n"
      "  zfree(uq->ext_buf);\n"
      "  zfree(uq->ext_arr);\n"
      "  return old;\n"
      "}\n";
  static const char *const k_def_edges[] = {
      "#define _Atomic(T) struct { T v; }\nint g;\n",
      "#define _Atomic( ) bad\nint g;\n",
      "#define _Atomic __fallback_at",
      "#define _Atomic(T) T",
      "#define _Atomic",
      "#define _Atomic(",
      "#define _Atomic(\tT_long_0123456789012345678901234567890123456789012345"
      "67890123456789) T",
      "  #  define valkey_atomic2 _Atomic\nvoid fn_at_unnamed(_Atomic int);\n",
      "#define PREFIX_Atomic",
      "#define TAIL_U _Atomic + _a",
      "#define OTHER_U _Alignas(4) _Atomic",
      "#define DBL_U __Atomic + _Atomic",
      "#define SUF_ALNUM _Atomic2 + _Atomic",
      "#define TAB_AT _Atomic\t(int)",
      "#define PAR_STAR _Atomic(int (*)(int) *)",
      "#define BAD_UNCLOSED(x _Atomic",
      "#define END_AT x + _Atomic",
      "#define UNCL_AT _Atomic((int)",
      "#define EMPTY_AT _Atomic( ) x",
      "#define ESC_EOF \"_Atomic\\",
      "#define SLASH_AT 1 / 2 + _Atomic /",
      "#define CMT_STAR /* a * b */ _Atomic\nint g;\n",
      "#define UNTERM_Q \"_Atomic\nint g;\n",
      "#define UNTERM_C /* _Atomic\nint g;\n",
      "typedef int MyAtTd;\n_Atomic int;\nvoid zfree(void *p){if(p){}}\n",
      ("MY_DECL(_Atomic int *unk_ap, *unk_ap2);\n"
       "MY_DECL(_Atomic int unk_av); MY_DECL(int unk_plain);\n"
       "void zfree(void *p); void *memset(void *, int, unsigned long);\n"
       "void f(int *np) {\n"
       "  zfree(unk_ap); zfree(unk_ap2); zfree(unk_plain); zfree(0);\n"
       "  zfree(*np); zfree(sizeof np);\n"
       "  memset(&unk_av, 0, 4); memset(&unk_plain, 0, 4);\n"
       "  zfree(); zfree(1 + 2);\n"
       "}\n"),
      ("void f_pre(struct UnkQ *uq, struct UnkQ uqv) {\n"
       "  uq->after_rb = 0; uqv.after_rb = 0;\n"
       "}\n"
       "void dummy_rb(void) {}\n"
       "MY_DECL(_Atomic int *after_rb);\n"
       "struct ExtQ2 {\n"
       "  _Atomic int non_at_sc;\n"
       "  unsigned int *plain_u;\n"
       "};\n"
       "void zfree(void *p);\n"
       "void f2(struct UnkQ *uq, struct UnkQ uqv) {\n"
       "  zfree(uqv.after_rb); zfree(uq->non_at_sc); zfree(uq->plain_u);\n"
       "  zfree((void *)uq->after_rb);\n"
       "}\n")};
  static const char *const k_oom_defs[] = {
      "#define _Atomic(T) struct { T v; }\nint g;\n",
      "#define _Atomic( ) bad\nint g;\n",
      ("#define M_PTR_012345678901234567890123456789012345 "
       "_Atomic(unsigned long int /* 012345678901234567890123456789012345 */ "
       "*)\n"
       "int g;\n"),
      ("#define M_VAL_012345678901234567890123456789012345678901234 "
       "_Atomic(unsigned long int /* 012345678901234567890123456789012345 */)\n"
       "int g;\n"),
      ("#define M_PRE_0123456789012345678901234567890123456789012345 _Atomic "
       "/* 0123456789012345678901234567890123456789012345678901234567890123 "
       "*/\n"
       "int g;\n")};
  char full_c73[2600];
  size_t di;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.target_c89 = 1;

  ASSERT(CDD_SNPRINTF(full_c73, sizeof(full_c73), "%s%s%s%s", c73_a, c73_b,
                      c73_c1, c73_c2) > 0);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(full_c73), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 1-byte atomic typedefs & lowered packed struct field */
  ASSERT(strstr(out, "#ifndef CDD_STDATOMIC_TYPES_DEFINED") != NULL);
  ASSERT(strstr(out, "typedef volatile unsigned char atomic_bool;") != NULL);
  ASSERT(strstr(out, "typedef volatile unsigned char atomic_uchar;") != NULL);
  ASSERT(strstr(out, "volatile uint8_t type;") != NULL);
  /* 1-byte `uint8_t` temporary inferred for `atomic_fetch_add(&ph->type, 1)` */
  ASSERT(strstr(out, "uint8_t __cdd_at_1;") != NULL);
  /* `#define` atomic lowering */
  ASSERT(strstr(out, "#define valkey_atomic volatile") != NULL);
  ASSERT(strstr(out, "#define DECL_AT_U8(x) volatile uint8_t x") != NULL);
  ASSERT(strstr(out, "#define DECL_AT_PTR(x) void * volatile x") != NULL);
  ASSERT(strstr(out, "#define DECL_AT_FP(x) volatile int (*)(int) x") != NULL);
  /* Memory API `(void *)` / `(const void *)` casts */
  ASSERT(strstr(out, "zfree((void *)(q->buffer));") != NULL);
  ASSERT(strstr(out, "zfree((void *)(qv.buffer));") != NULL);
  ASSERT(strstr(out, "free((void *)(ap));") != NULL);
  ASSERT(strstr(out, "memset((void *)(&av), 0,") != NULL);
  ASSERT(strstr(out, "memcpy((void *)(q->buffer), (const void *)(aip), 4);") !=
         NULL);
  ASSERT(strstr(out, "memcmp((const void *)(q->buffer), (const void *)(ap),") !=
         NULL);
  ASSERT(strstr(out, "free((void *)ap);") != NULL);
  ASSERT(strstr(out, "memcmp((const void *)ap, (const void *)aip, 4)") != NULL);
  ASSERT(strstr(out, "free(np);") != NULL);
  ASSERT(strstr(out, "vt->free(ap);") != NULL);
  ASSERT(strstr(out, "zfree((void *)(uq->ext_buf));") != NULL);
  ASSERT(strstr(out, "zfree((void *)(uq->ext_arr));") != NULL);
  free(out);
  out = NULL;

  for (di = 0; di < sizeof(k_def_edges) / sizeof(k_def_edges[0]); di++) {
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_def_edges[di]), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    if (di == 0)
      ASSERT(strstr(out, "#define _Atomic(T) volatile T\n") != NULL);
    else if (di == 1 || di == 2)
      ASSERT(strstr(out, "#define _Atomic volatile") != NULL);
    else if (di == 3)
      ASSERT(strstr(out, "#define _Atomic(T) volatile T") != NULL);
    free(out);
    out = NULL;
  }

  /* Mutated `CDD_TOKEN_KEYWORD_ATOMIC` coverage */
  {
    size_t mi;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("_Atomic int g_kw_at;\n"),
                            &tree));
    for (mi = 0; mi < tree->base_tokens->size; mi++) {
      if (tree->base_tokens->tokens[mi].length == 7 &&
          memcmp(tree->base_tokens->tokens[mi].start, "_Atomic", 7) == 0) {
        tree->base_tokens->tokens[mi].kind = CDD_TOKEN_KEYWORD_ATOMIC;
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* Token-trim loop on memory API call */
  {
    const char *trim_src = "void zfree(void *p); void f(int *p){ zfree(p); }\n";
    size_t saved_sz;
    size_t tr;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(trim_src), &tree));
    saved_sz = tree->base_tokens->size;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    for (tr = 1; tr < saved_sz; tr++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(trim_src), &tree));
      tree->base_tokens->size = saved_sz - tr;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      tree->base_tokens->size = saved_sz;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 600; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(full_c73), &tree));
      g_cdd_sem_fail_step = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      rem = g_cdd_sem_fail_step;
      g_cdd_sem_fail_step = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    ASSERT_EQ(CDD_C_SUCCESS, test_c_low_sweep_phases(full_c73, &cfg, 0));
    for (fk = 1; fk <= 150; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(full_c73), &tree));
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
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(full_c73), &tree));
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
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(full_c73), &tree));
      g_cdd_alloc_fail = fk;
      frc = cdd_transform_c_lowering(tree, &cfg);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (di = 0; di < sizeof(k_oom_defs) / sizeof(k_oom_defs[0]); di++) {
      for (fk = 1; fk <= 500; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_oom_defs[di]), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_oom_defs[di]), &tree));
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
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_oom_defs[di]), &tree));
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
 * @brief Verifies Workstream 5 Section 7.5.3e: MSVC preprocessor `C4067` and
 * `C5106`/`C5105` sanitization (`c_low_sanitize_msvc_preproc_c4067_c5106`).
 * @return greatest_test_res
 */
TEST test_c_lowering_ws5_75_preproc_c4067_c5106(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  static const char *const k_75_chunks[] = {
      ("#define NO_DEF_LIT \"defined(X)\" + 'a' /* defined(Y) */ // "
       "defined(Z)\n"
       "#define VERY_LONG_MACRO_NAME_EXCEEDING_SIXTY_FOUR_CHARACTERS_LIMIT_"
       "0123456789 (defined(A))\n"
       "#define HAS_AB ( // cmt \\\n a\\b || defined(A) \\\r\n || \"q\"[0] == "
       "'q' || 1 / 2 || \\\n defined(B))\t/* a * b */ // ln   \t\n"
       "#define FN0() (defined(A) || defined(B))\n"
       "#define FN1( x ) (defined(A) && (x))\n"
       "#define FN_EMP_B(defined)   \t\n"
       "#define FN_LONGP("
       "param_name_over_sixty_four_characters_long_01234567890123456789012345"
       ") (defined(A))\n"),
      ("#define FN_OVER256(x) (defined(A) && "
       "(1111111111+2222222222+3333333333+4444444444+5555555555+6666666666+"
       "7777777777+8888888888+9999999999+1111111111+2222222222+3333333333+"
       "4444444444+5555555555+6666666666+7777777777+8888888888+9999999999+"
       "1111111111+2222222222+3333333333+4444444444+5555555555+6666666666+"
       "7777777777+8888888888+9999999999+(x)))\n"),
      ("#define FN2(a, b) (defined(A) && (a) && (b))\n"
       "#define FN_C1(x) (defined(C1) && (x))\n"
       "#define FN_C2(x) (defined(C2) && (x))\n"
       "#define FN_C3(x) (defined(C3) && (x))\n"
       "#define FN_C4(x) (defined(C4) && (x))\n"
       "#define FN_C5(x) (defined(C5) && (x))\n"
       "#define FN_C6(x) (defined(C6) && (x))\n"
       "#define FN_OVER8(x) (defined(C7) && (x))\n"),
      ("#if FN0() && FN1(1 + (2 * 3)) && FN1 + 1 && FN1;   \n"
       "int g_fn_exp = 1;\n"
       "#elif FN1(0);\n"
       "int g_fn_exp = 2;\n"
       "#else EXTRA_ELSE_TOK   \n"
       "int g_fn_exp = 3;\n"
       "#endif FOO_GUARD * MID */ *   \n"
       "#if FN1\n#endif\n"
       "#if PLAIN_X == 1\n"
       "#else /* already_ok */\n"
       "#endif // already_ln\n"),
      ("#ifdef 0\nint g_d0 = 1;\n#endif\n"
       "#ifdef 1 /* ok */\nint g_d1 = 1;\n#endif\n"
       "#ifndef 0\nint g_nd0 = 1;\n#endif\n"
       "#ifndef 1\nint g_nd1 = 1;\n#endif\n"
       "#ifdef (PAR_A)\nint g_pa = 1;\n#endif\n"
       "#ifndef (PAR_B)\nint g_pb = 1;\n#endif\n"),
      ("#ifdef ID_A && ID_B\nint g_ab = 1;\n#endif\n"
       "#ifndef ID_C || ID_D\nint g_cd = 1;\n#endif\n"
       "#ifdef ID_CMT /* trailing_ok */\nint g_ic = 1;\n#endif\n"
       "#ifdef ID_PLAIN\nint g_ip = 1;\n#endif\n")};
  char full_75[3200];
  size_t ci;
  size_t pos = 0;

  for (ci = 0; ci < sizeof(k_75_chunks) / sizeof(k_75_chunks[0]); ci++) {
    size_t cl = strlen(k_75_chunks[ci]);
    memcpy(full_75 + pos, k_75_chunks[ci], cl);
    pos += cl;
  }
  full_75[pos] = '\0';

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(full_75), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

  ASSERT(strstr(out, "#define NO_DEF_LIT") != NULL);
  ASSERT(strstr(out, "#define HAS_AB 1\n#else\n#define HAS_AB 0\n#endif") !=
         NULL);
  ASSERT(strstr(out, "#if ((defined(A) || defined(B))) && "
                     "((defined(A) && ((1 + (2 * 3))))) && FN1 + 1 && FN1\n") !=
         NULL);
  ASSERT(strstr(out, "#elif ((defined(A) && ((0))))\n") != NULL);
  ASSERT(strstr(out, "#else /* EXTRA_ELSE_TOK */") != NULL);
  ASSERT(strstr(out, "#endif /* FOO_GUARD * MID  / * */") != NULL);
  ASSERT(strstr(out, "#if 0\nint g_d0 = 1;") != NULL);
  ASSERT(strstr(out, "#if 1\nint g_d1 = 1;") != NULL);
  ASSERT(strstr(out, "#if 1\nint g_nd0 = 1;") != NULL);
  ASSERT(strstr(out, "#if 0\nint g_nd1 = 1;") != NULL);
  ASSERT(strstr(out, "#if defined(PAR_A)") != NULL);
  ASSERT(strstr(out, "#if !defined(PAR_B)") != NULL);
  ASSERT(strstr(out, "#if defined(ID_A) && ID_B") != NULL);
  ASSERT(strstr(out, "#if !defined(ID_C) || ID_D") != NULL);
  ASSERT(strstr(out, "#ifdef ID_CMT") != NULL);
  ASSERT(strstr(out, "#ifdef ID_PLAIN") != NULL);

  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Malformed/edge directive token slices via post-parse token mutation */
  {
    static const char *const k_mut_pp = "#define M_UNCL(x defined\n"
                                        "#define M_EMP (defined(A))\n"
                                        "#define M_BSL (defined(A))\n"
                                        "#define M_SLH (defined(A))\n"
                                        "#define M_UNCL_CMT 1 /* unclosed\n"
                                        "#define FN_OK(x) (defined(A) && (x))\n"
                                        "#if FN_OK((1)\n"
                                        "#else\n"
                                        "#endif\n"
                                        "#ifdef 0x\n#endif\n"
                                        "#ifdef +\n#endif\n"
                                        "#ifdef \n#endif\n"
                                        "#if;\n#endif\n";
    size_t ti;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_mut_pp), &tree));
    for (ti = 0; ti < tree->base_tokens->size; ti++) {
      cdd_token_t *tk = &tree->base_tokens->tokens[ti];
      if (tk->kind == CDD_TOKEN_PREPROC_DEFINE && tk->length > 14 &&
          memcmp(tk->start, "#define M_EMP", 13) == 0) {
        tk->start = (const uint8_t *)"#define M_EMP defined(A) /* uncl";
        tk->length = 32;
      } else if (tk->kind == CDD_TOKEN_PREPROC_DEFINE && tk->length > 14 &&
                 memcmp(tk->start, "#define M_BSL", 13) == 0) {
        tk->start = (const uint8_t *)"#define M_BSL defined(A) \\";
        tk->length = 26;
      } else if (tk->kind == CDD_TOKEN_PREPROC_DEFINE && tk->length > 14 &&
                 memcmp(tk->start, "#define M_SLH", 13) == 0) {
        tk->start = (const uint8_t *)"#define M_SLH defined(A) /";
        tk->length = 26;
      } else if (tk->kind == CDD_TOKEN_PREPROC_ELSE) {
        tk->start = (const uint8_t *)"#";
        tk->length = 1;
      } else if (tk->kind == CDD_TOKEN_PREPROC_IFDEF && tk->length == 8 &&
                 memcmp(tk->start, "#ifdef +", 8) == 0) {
        /* Test `#ifdef +` plus a 1-char `#` IFDEF on the next `#ifdef ` */
      } else if (tk->kind == CDD_TOKEN_PREPROC_IFDEF && tk->length == 7 &&
                 memcmp(tk->start, "#ifdef ", 7) == 0) {
        tk->start = (const uint8_t *)"# ";
        tk->length = 2;
      }
    }
    if (tree->base_tokens->size > 0) {
      ASSERT_EQ(CDD_C_SUCCESS, c_low_sanitize_msvc_preproc_c4067_c5106(tree));
      /* Exercise `#ifdef ` empty arg separately as well */
      tree->base_tokens->tokens[0].kind = CDD_TOKEN_PREPROC_IFDEF;
      tree->base_tokens->tokens[0].start = (const uint8_t *)"#ifdef ";
      tree->base_tokens->tokens[0].length = 7;
      tree->base_tokens->tokens[tree->base_tokens->size - 1].length = 0;
      ASSERT_EQ(CDD_C_SUCCESS, c_low_sanitize_msvc_preproc_c4067_c5106(tree));
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

#ifdef CDD_BUILD_TESTS
  {
    static const char *const k_75_faults[] = {
        ("#define M_LIT \"q\" /* c */ // l\n"
         "#define HAS_D (defined(A) \\\r\n || \"s\"[0] || /* c */ // l\n"
         " defined(B))   \n"
         "#define F0() (defined(A))\n"
         "#define F1(x) (defined(A) && (x))\n"
         "#if F0() && F1(1);\n#elif F1(0);\n#else EX */\n#endif EN\n"),
        ("#ifdef 0\n#endif\n#ifdef 1 /* c */\n#endif\n"
         "#ifdef (A)\n#endif\n#ifndef B && C\n#endif\n"
         "#ifdef D /* c */\n#endif\n")};
    size_t fi;
    int fk;
    for (fi = 0; fi < sizeof(k_75_faults) / sizeof(k_75_faults[0]); fi++) {
      for (fk = 1; fk <= 800; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_75_faults[fi]), &tree));
        g_cdd_step_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_cdd_step_fail;
        g_cdd_step_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_75_faults[fi]), &tree));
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
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_75_faults[fi]), &tree));
        g_gnu_replace_fail = fk;
        frc = cdd_transform_c_lowering(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (frc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 500; fk++) {
        cdd_c_error_t frc;
        int rem = 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_75_faults[fi]), &tree));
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
 * @brief Suite registration shard 1/8 for `transformer_c_lowering_suite`.
 */
SUITE(transformer_c_lowering_suite) {
  RUN_TEST(test_c_lowering_phase_3_1_modern_and_vla_hybrid);
  RUN_TEST(test_c_lowering_phase_3_2_legacy_msvc_c89);
  RUN_TEST(test_c_lowering_phase_3_3_interop);
  RUN_TEST(test_c_lowering_errors_and_oom);
  RUN_TEST(test_c_lowering_ws5_73_packed_atomic_u8_and_mem_casts);
}

/**
 * @brief Suite registration shard 2/8 for `transformer_c_lowering_p2_suite`.
 */
SUITE(transformer_c_lowering_p2_suite) {
  RUN_TEST(test_c_lowering_complete_coverage);
  RUN_TEST(test_c_lowering_branches_and_pipeline_c89);
  RUN_TEST(test_c_lowering_golden_exhaustive_legacy_modern);
}

/**
 * @brief Suite registration shard 3/8 for `transformer_c_lowering_p3_suite`.
 */
SUITE(transformer_c_lowering_p3_suite) {
  RUN_TEST(test_c_lowering_repro_branch_and_fault_completion);
}

/**
 * @brief Suite registration shard 4/8 for `transformer_c_lowering_p4_suite`.
 */
SUITE(transformer_c_lowering_p4_suite) {
  RUN_TEST(test_c_lowering_modern_branch_completion);
  RUN_TEST(test_c_lowering_legacy_branch_completion);
  RUN_TEST(test_cross_pass_pipeline_and_int128_coverage);
  RUN_TEST(test_c_lowering_repro_8_desig_struct_arrays_and_cl);
}

/**
 * @brief Suite registration shard 5/8 for `transformer_c_lowering_p5_suite`.
 */
SUITE(transformer_c_lowering_p5_suite) {
  RUN_TEST(test_c_lowering_multidim_vla_cl_desig_and_gnu_pipeline);
  RUN_TEST(test_c_lowering_long_tokens_and_attr_caps);
  RUN_TEST(test_c_lowering_const_block_cl_and_nested_file_cl);
  RUN_TEST(test_c_lowering_zero_patch_branch_completion);
  RUN_TEST(test_c_lowering_wave02_typedef_attrs_ckd_and_hoist);
}

/**
 * @brief Suite registration shard 6/8 for `transformer_c_lowering_p6_suite`.
 */
SUITE(transformer_c_lowering_p6_suite) {
  RUN_TEST(test_c_lowering_repro_1_2_3_anon_atomic_c23_safety);
  RUN_TEST(test_c_lowering_repro_4_5_inline_param_watcom_hygiene);
  RUN_TEST(test_c_lowering_repro_6_7_hoisting_for_vla_const_fold);
  RUN_TEST(test_c_lowering_ws4_61_64_hoisting_const_and_str_arrays);
  RUN_TEST(test_c_lowering_ws4_67_ieee754_div0);
}

/**
 * @brief Suite registration shard 7/8 for `transformer_c_lowering_p7_suite`.
 */
SUITE(transformer_c_lowering_p7_suite) {
  RUN_TEST(test_c_lowering_cl_disambig_reparse_and_array_hoist);
  RUN_TEST(test_c_lowering_dynamic_atomic_vars_scaling_and_oom);
  RUN_TEST(test_c_lowering_modern_and_legacy_100pct_completion);
}

/**
 * @brief Suite registration shard 9 for `transformer_c_lowering_p9_suite`.
 */
SUITE(transformer_c_lowering_p9_suite) {
  RUN_TEST(test_c_lowering_repro_branch_and_fault_completion_p2);
}

/**
 * @brief Suite registration shard 10 for `transformer_c_lowering_p10_suite`.
 */
SUITE(transformer_c_lowering_p10_suite) {
  RUN_TEST(test_c_lowering_ws4_65_compound_literals_and_desig_inits);
}

/**
 * @brief Suite registration shard 8/8 for `transformer_c_lowering_p8_suite`.
 */
SUITE(transformer_c_lowering_p8_suite) {
  RUN_TEST(test_c_lowering_ws3_noreturn_restrict_and_inline_hygiene);
  RUN_TEST(test_c_lowering_ws4_66_bool_conversions);
  RUN_TEST(test_c_lowering_ws4_68_const_zero_dce);
  RUN_TEST(test_c_lowering_ws4_69_sa_maxalign_countof_fam_c89);
  RUN_TEST(test_c_lowering_ws5_75_preproc_c4067_c5106);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_C_LOWERING_WS5_SUITES_H */
