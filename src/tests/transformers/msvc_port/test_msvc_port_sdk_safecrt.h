/**
 * @file test_msvc_port_sdk_safecrt.h
 * @brief Unit tests for MSVC port SDK hygiene, atomics, array pointers,
 * assertions, and SafeCRT lowering.
 */

#ifndef TEST_CDD_TRANSFORM_MSVC_PORT_SDK_SAFECRT_H
#define TEST_CDD_TRANSFORM_MSVC_PORT_SDK_SAFECRT_H

/* clang-format off */
#include "transformers/msvc_port/test_msvc_port_llp64_casts.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Unit test for LLP64 pointer-cast widening, Windows SDK typedef
 * collision scoping, `stdout = fdopen(...)`, 2-arg `getmode`, and BSD
 * `sockaddr.*_len` / `dirent.d_namlen` lowering.
 *
 * @return Greatest test result.
 */
TEST test_cdd_transform_msvc_llp64_bsd_and_sdk_hygiene(void) {
  static const char *const k_lines[] = {
      "typedef unsigned int WORD;\n",
      "typedef int HFILE;\n",
      "#if __GNUC__ >= 8\n",
      "typedef void (*nt__fn_ptr_cast_t)(void);\n",
      "#else\n",
      "typedef void* nt__fn_ptr_cast_t;\n",
      "typedef void* other_vp_t;\n",
      "typedef char* char_vp_t;\n",
      "#endif\n",
      "struct SAddr { int sin_len; int port; };\n",
      "enum { E_MS = 1 };\n",
      "struct DirEnt { char d_name[32]; int d_namlen; };\n",
      "void *RM_Alloc(size_t n) { return 0; }\n",
      "void flushall(void) {}\n",
      "int demo(struct SAddr *sa, struct DirEnt *dp, char *p, int fd) {\n",
      "  int _sptr = 1;\n",
      "  char arr_buf[4];\n",
      "  struct SAddr sarr[1];\n",
      "  struct DirEnt dval;\n",
      "  int arch64 = (sizeof(long) == 8) || (sizeof(unsigned long) == 8) ||\n",
      "               (sizeof(char) == 1);\n",
      "  unsigned long faddr = (unsigned long)RM_Alloc;\n",
      "  unsigned long paddr = (unsigned long)p;\n",
      "  unsigned long aaddr = (unsigned long)arr_buf;\n",
      "  unsigned long iaddr = (unsigned long)fd + (unsigned long)E_MS;\n",
      "  long saddr = (long)&_sptr;\n",
      "  unsigned long naddr = (unsigned long)NULL;\n",
      "  int m = getmode(sa, 0644);\n",
      "  sarr[0].sin_len = (int)(sizeof(*sa));\n",
      "  sa->sin_len = sizeof(*sa);\n",
      "  (void)(sa->sin_len = 1);\n",
      "  dp->d_namlen = 1;\n",
      "  stdout = fdopen((fd), \"w\"); stdin = fdopen(fd, \"r\");\n",
      "  stdout = fdopen(fd); m = fdopen(fd, \"r\");\n",
      "  stderr = fdopen(fd, \"w\"); flushall();\n",
      "  return (int)(sa->sin_len +\n",
      "               ((struct SAddr *)(unsigned long)p)->sin_len +\n",
      "               sarr[0].sin_len + sa->port + dp->d_namlen +\n",
      "               dval.d_namlen + arch64 + faddr + paddr + aaddr +\n",
      "               iaddr + saddr + naddr + m);\n",
      "}\n"};
  char src[2048];
  size_t li;
  size_t pos = 0;
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_c_error_t rc;
  cdd_transform_config_t cfg;

  for (li = 0; li < sizeof(k_lines) / sizeof(k_lines[0]); li++) {
    size_t ll = strlen(k_lines[li]);
    memcpy(src + pos, k_lines[li], ll);
    pos += ll;
  }
  src[pos] = '\0';

  memset(&cfg, 0, sizeof(cfg));
  cfg.with_auto_win_msvc =
      (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE | CDD_AWM_FLAG_BSD_COMPAT);
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

  rc = cdd_cst_parse(az_span_create_from_str(src), &tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_transform_msvc(tree, &cfg);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = cdd_cst_emit(tree, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  g_cdd_last_alloc_err = cdd_cst_tree_free(tree);

  ASSERT(strstr(out, "#include <stdint.h>") != NULL);
  ASSERT(strstr(out, "#define WORD __awm_tu_WORD") != NULL);
  ASSERT(strstr(out, "#define HFILE __awm_tu_HFILE") != NULL);
  ASSERT(strstr(out, "typedef void* nt__fn_ptr_cast_t;") == NULL);
  ASSERT(strstr(out, "awm_user_flushall") != NULL);
  ASSERT(strstr(out, "__awm_sptr") != NULL);
  ASSERT(strstr(out, "sizeof(void *) == 8") != NULL);
  ASSERT(strstr(out, "(uintptr_t)RM_Alloc") != NULL);
  ASSERT(strstr(out, "(uintptr_t)p") != NULL);
  ASSERT(strstr(out, "(intptr_t)&__awm_sptr") != NULL);
  ASSERT(strstr(out, "bsd_getmode") != NULL);
  ASSERT(strstr(out, "posix_dup2(( fd ), 1)") != NULL);
  ASSERT(strstr(out, "posix_dup2(fd, 0)") != NULL);
  ASSERT(strstr(out, "posix_dup2(fd, 2)") != NULL);
  ASSERT(strstr(out, "strlen((dp)->d_name)") != NULL);
  ASSERT(strstr(out, "((void)(sizeof ( * sa )))") != NULL);

  free(out);

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 2500; ++fk) {
      tree = NULL;
      g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(src), &tree);
      if (tree) {
        CDD_STEP_FAIL_BEGIN(fk);
        rc = cdd_transform_msvc(tree, &cfg);
        CDD_STEP_FAIL_BEGIN(0);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
    for (fk = 1; fk <= 1200; ++fk) {
      tree = NULL;
      g_cdd_last_alloc_err = cdd_cst_parse(az_span_create_from_str(src), &tree);
      if (tree) {
        g_cdd_alloc_fail = fk;
        rc = cdd_transform_msvc(tree, &cfg);
        g_cdd_alloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
    /* Also sweep `with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE` (sem_env == NULL)
     */
    {
      static const char k_tiny_m[] = "struct S { int sin_len; }; void f(struct "
                                     "S *s) { s->sin_len = 1; }\n";
      cdd_transform_config_t cfg_no_llp;
      memset(&cfg_no_llp, 0, sizeof(cfg_no_llp));
      cfg_no_llp.with_auto_win_msvc = CDD_AWM_FLAG_BSD_COMPAT;
      for (fk = 1; fk <= 80; ++fk) {
        tree = NULL;
        g_cdd_last_alloc_err =
            cdd_cst_parse(az_span_create_from_str(k_tiny_m), &tree);
        if (tree) {
          CDD_STEP_FAIL_BEGIN(fk);
          rc = cdd_transform_msvc(tree, &cfg_no_llp);
          CDD_STEP_FAIL_BEGIN(0);
          g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
          if (rc == CDD_C_SUCCESS)
            break;
        }
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Verifies Workstream 5 Section 7.3: `_Atomic` pointer memory API cast
 * hygiene (`C4090`) and incomplete-array-pointer `Elem (*param)[]` bound
 * normalization (`C4048`).
 * @return greatest_test_res
 */
TEST test_msvc_port_ws5_7_3_atomic_and_array_ptrs(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  const char *s73_a =
      "typedef unsigned long size_t;\n"
      "void free(void *p);\n"
      "void zfree(void *p);\n"
      "void zfree_usable(void *p, size_t *u);\n"
      "void *realloc(void *p, size_t n);\n"
      "void *zrealloc(void *p, size_t n);\n"
      "void *zrealloc_usable(void *p, size_t n, size_t *u);\n"
      "void *ztryrealloc(void *p, size_t n);\n"
      "void *ztryrealloc_usable(void *p, size_t n, size_t *u);\n"
      "void *extend_to_usable(void *p, size_t n);\n";
  const char *s73_b =
      "void *memset(void *p, int c, size_t n);\n"
      "void *memcpy(void *d, const void *s, size_t n);\n"
      "void *memmove(void *d, const void *s, size_t n);\n"
      "int memcmp(const void *a, const void *b, size_t n);\n"
      "struct queue { _Atomic(void *) *buffer; int plain; };\n"
      "struct Vtbl { void (*free)(void *); };\n"
      "struct ExtHolder { _Atomic(int) *ext_buf; atomic_uchar ext_arr[4]; };\n";
  const char *s73_c =
      "void test_mem(struct queue *q, struct queue qv, struct Vtbl *vt,\n"
      "              struct UnexpandedQ *uq, _Atomic int *ap,\n"
      "              atomic_int *aip, int *np) {\n"
      "  _Atomic int av = 0;\n"
      "  size_t u = 0;\n"
      "  int idx[2] = {0, 1};\n"
      "  zfree(q->buffer);\n"
      "  zfree(qv.buffer);\n"
      "  free(ap);\n"
      "  zfree_usable(aip, &u);\n"
      "  ap = realloc(ap, 8);\n"
      "  ap = zrealloc(ap, 8);\n"
      "  ap = zrealloc_usable(ap, 8, &u);\n";
  const char *s73_d =
      "  ap = ztryrealloc(ap, 8);\n"
      "  ap = ztryrealloc_usable(ap, 8, &u);\n"
      "  ap = extend_to_usable(ap, 8);\n"
      "  memset(&av, 0, sizeof(av));\n"
      "  memcpy(q->buffer, ap, (size_t)idx[0] + sizeof(int));\n"
      "  memmove(ap, aip, 4);\n"
      "  if (memcmp(q->buffer, aip, 4) == 0) {}\n"
      "  free((void *)ap);\n"
      "  if (memcmp((const void *)ap, (const void *)aip, 4) == 0) {}\n"
      "  free(np);\n"
      "  vt->free(ap);\n"
      "  zfree(uq->ext_buf);\n"
      "  zfree(uq->ext_arr);\n"
      "}\n";
  const char *s73_e = "struct NetHolder { char h_pref[2][24]; };\n"
                      "extern char (*g_ext_inc)[];\n"
                      "static char (*g_src16)[16];\n"
                      "static void initReplyIOV(char (*prefixes)[]);\n"
                      "static void initReplyIOV(char (*prefixes)[]) {\n"
                      "  char (*cur)[24] = prefixes;\n"
                      "  if (cur) {}\n"
                      "}\n"
                      "static void assignBodyIOV(char (*p2)[]) {\n"
                      "  char (*loc)[16];\n"
                      "  loc = p2;\n"
                      "  if (loc) {}\n"
                      "}\n";
  const char *s73_f = "static void polyIOV(int tag, char (*pp)[]) {\n"
                      "  if (tag && pp) {}\n"
                      "}\n"
                      "static void unresIOV(char (*ub)[]) { if (ub) {} }\n"
                      "void useIOV(struct NetHolder *nh) {\n"
                      "  char pref24[4][24];\n"
                      "  char pref32[4][32];\n"
                      "  char (*dst_ext)[24] = g_ext_inc;\n"
                      "  char (*dst_mis)[24] = g_src16;\n"
                      "  char (*dst_same)[24] = dst_ext;\n"
                      "  initReplyIOV(pref24);\n"
                      "  initReplyIOV((nh->h_pref));\n"
                      "  polyIOV(1, pref24);\n"
                      "  polyIOV(2, pref32);\n"
                      "  unresIOV();\n"
                      "  if (dst_mis && dst_same) {}\n"
                      "}\n";
  char full_73[3600];

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;

  ASSERT(CDD_SNPRINTF(full_73, sizeof(full_73), "%s%s%s%s%s%s", s73_a, s73_b,
                      s73_c, s73_d, s73_e, s73_f) > 0);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(full_73), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 7.3.1 assertions */
  ASSERT(strstr(out, "zfree((void *)(q->buffer));") != NULL);
  ASSERT(strstr(out, "zfree((void *)(qv.buffer));") != NULL);
  ASSERT(strstr(out, "free((void *)(ap));") != NULL);
  ASSERT(strstr(out, "zfree_usable((void *)(aip), &u);") != NULL);
  ASSERT(strstr(out, "memset((void *)(&av), 0, sizeof(av));") != NULL);
  ASSERT(strstr(out, "memcpy((void *)(q->buffer), (const void *)(ap),") !=
         NULL);
  ASSERT(strstr(out, "memmove((void *)(ap), (const void *)(aip), 4);") != NULL);
  ASSERT(
      strstr(out, "memcmp((const void *)(q->buffer), (const void *)(aip),") !=
      NULL);
  /* Already-cast and non-atomic arguments remain untouched */
  ASSERT(strstr(out, "free((void *)ap);") != NULL);
  ASSERT(strstr(out, "memcmp((const void *)ap, (const void *)aip, 4)") != NULL);
  ASSERT(strstr(out, "free(np);") != NULL);
  ASSERT(strstr(out, "vt->free(ap);") != NULL);
  /* Fallback TU token scan for unexpanded outer struct */
  ASSERT(strstr(out, "zfree((void *)(uq->ext_buf));") != NULL);
  ASSERT(strstr(out, "zfree((void *)(uq->ext_arr));") != NULL);

  /* 7.3.3 assertions */
  ASSERT(strstr(out, "static void initReplyIOV(char (*prefixes)[24]);") !=
         NULL);
  ASSERT(strstr(out, "static void initReplyIOV(char (*prefixes)[24]) {") !=
         NULL);
  ASSERT(strstr(out, "static void assignBodyIOV(char (*p2)[16]) {") != NULL);
  ASSERT(strstr(out, "static void polyIOV(int tag, char (*pp)[24]) {") != NULL);
  ASSERT(strstr(out, "polyIOV(2, (char (*)[24])(void *)(pref32));") != NULL);
  ASSERT(
      strstr(out, "char (*dst_ext)[24] = (char (*)[24])(void *)(g_ext_inc);") !=
      NULL);
  ASSERT(
      strstr(out, "char (*dst_mis)[24] = (char (*)[24])(void *)(g_src16);") !=
      NULL);
  ASSERT(strstr(out, "char (*dst_same)[24] = dst_ext;") != NULL);
  free(out);
  out = NULL;

  /* Edge shapes & NULL-config SDK header detection (`#include <io.h>`) */
  {
    static const char *const k_73_edges[] = {
        ("#include <io.h>\n"
         "void zfree(void *p) { if (p) {} }\n"
         "void *zrealloc_usable(void *, int, int, int);\n"
         "void f(void) { _Atomic int a1 = 0, *a2 = 0;\n"
         "  zfree(a2); a2 = zrealloc_usable(a2, 8, 0, 1); if (a1) {} }\n"),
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
         "  uq->unk_p = 0; uqv.unk_p = 0;\n"
         "}\n"
         "void dummy_rb(void) {}\n"
         "MY_DECL(_Atomic int *unk_p);\n"
         "struct UnkHolder { _Atomic int non_at_sc; unsigned int *plain_m; };\n"
         "void zfree(void *p);\n"
         "void f2(struct UnkQ *uq, struct UnkQ uqv) {\n"
         "  zfree(uqv.unk_p); zfree(uq->non_at_sc); zfree(uq->plain_m);\n"
         "  zfree((void *)uq->unk_p);\n"
         "}\n"),
        ("struct NH2 { char hp[2][24]; };\n"
         "extern char g_2d[sizeof(int[2])][8 + sizeof(int[2])];\n"
         "static char (*g_p2d)[8 + sizeof(int[2])];\n"
         "int *g_pnl; int (*g_fpn)(int); int (*g_afp[2])(int);\n"
         "static void fn2d(int (*cb)(int), char (*p)[]) { if (cb && p) {} }\n"
         "void *g_ref = (void *)fn2d;\n"
         "void caller2d(struct NH2 nhv) {\n"
         "  char a1d[4]; int r = (int)(void *)fn2d;\n"
         "  fn2d(0, g_2d); fn2d(0, g_p2d); fn2d(0, a1d); fn2d(0, 1 + 2);\n"
         "  fn2d(0, g_pnl); fn2d(0, g_fpn); fn2d(0, g_afp);\n"
         "  fn2d(0, nhv.hp); if (r) {}\n"
         "}\n"),
        ("static void poly2(int a, char (*p)[]) {\n"
         "  char (*x)[8] = p; char (*x2)[8] = p; char (*eb)[] = p;\n"
         "  char (*xn)[8 + sizeof(int[2])] = p; char (*y)[12];\n"
         "  int b = 0; void *vp_l; vp_l = p; a = b;\n"
         "  { y = p; } y = p; if (y) { y = p; } y = p;\n"
         "  a = 1; x = x2; if (a && x && xn && eb && vp_l) {}\n"
         "}\n"),
        ("void fn_shapes(int a[4], unsigned long int b[4],\n"
         "               const unsigned long int c[],\n"
         "               unsigned long int (d)[], int (*(*e))[], int (**g)[]) "
         "{\n"
         "  if (a && b && c && d && e && g) {}\n"
         "}\n"),
        ("unsigned int a0[2] = g_i;\n"
         "static char (*g_s16)[16]; extern char (*g_ei)[];\n"
         "void c2_pass2(void) {\n"
         "  char (*ap[2])[12];\n"
         "  int ea[] = g_i; int (pa)[2] = g_i; int (**ppa)[2] = g_i;\n"
         "  char (*d1)[24] = g_s16, (*d2)[24] = ap[0];\n"
         "  { char (*dl)[24] = g_s16; { int z = 0; if (z) {} }\n"
         "    char (*dr)[24] = g_ei; if (dl && dr && ea[0] && pa[0] && ppa &&\n"
         "                              d1 && d2) {} }\n"
         "}\n"),
        ("static void poly0(char (*p)[]) {\n"
         "  char (*x)[8] = p; char (*y)[12] = p; if (x && y) {}\n"
         "}\n"
         "void c2_poly(void) {\n"
         "  char b8[2][8]; char b12[2][12]; char (*ap[2])[12];\n"
         "  int pref = (int)(void *)poly0;\n"
         "  poly0(); poly0((char (*)[8])b12); poly0(b8);\n"
         "  poly0(b12); poly0(ap[0]);\n"
         "  if (pref) {}\n"
         "}\n")};
    size_t ei;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_73_edges[0]), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    for (ei = 0; ei < sizeof(k_73_edges) / sizeof(k_73_edges[0]); ei++) {
      size_t saved_sz;
      size_t tr;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_73_edges[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      saved_sz = tree->base_tokens->size;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      for (tr = 1; tr < saved_sz; tr++) {
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_73_edges[ei]), &tree));
        tree->base_tokens->size = saved_sz - tr;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        tree->base_tokens->size = saved_sz;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

#ifdef CDD_BUILD_TESTS
  {
    static const char *const k_73_faults[] = {
        ("struct Q { _Atomic(void *) *b; }; void zfree(void *p);\n"
         "void f(struct Q *q) { zfree(q->b); }\n"),
        ("static char (*gs)[16];\n"
         "static void pf(int t, char (*p)[]) { char (*c)[24] = p; char "
         "(*d)[24];\n"
         "  d = p; if (t && c && d) {} }\n"
         "void u(void) { char a[2][24]; char b[2][32]; char (*x)[24] = gs;\n"
         "  pf(1, a); pf(2, b); if (x) {} }\n")};
    int fk;
    size_t fi;
    for (fi = 0; fi < sizeof(k_73_faults) / sizeof(k_73_faults[0]); fi++) {
      for (fk = 1; fk <= 1500; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_73_faults[fi]), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_73_faults[fi]), &tree));
        g_gnu_replace_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_73_faults[fi]), &tree));
        g_cdd_te_fail_step = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_te_fail_step;
        g_cdd_te_fail_step = 0;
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
 * @brief Verifies Workstream 5 Section 7.4: `__assume(0);` after terminal
 * constant-false `assert(0)` (`C4715`), `NDEBUG`-safe `assert(<side_effect>)`
 * hoisting (`C4700`), and stack `struct`/`union` read-before-init zeroing
 * (`C4700` / `/RTCu`).
 * @return greatest_test_res
 */
TEST test_msvc_port_ws5_7_4_assert_and_struct_zero_init(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  const char *s74_a = "void assert(int c);\n"
                      "void serverAssert(int c);\n"
                      "void redisAssert(int c);\n"
                      "void valkeyAssert(int c);\n"
                      "int side_init(int *out);\n"
                      "void void_fn(int x) { if (x) { assert(0); } }\n"
                      "void *ptr_fn(int x) {\n"
                      "  if (x == 1) return 0;\n"
                      "  else assert(0 && \"unreach\");\n"
                      "}\n";
  const char *s74_b =
      "int sw_fn(int k) {\n"
      "  switch (k) {\n"
      "  case 0: assert(false); case 1: serverAssert(!1); break;\n"
      "  case 2: redisAssert(!\"msg\"); default: valkeyAssert(\"m\" && 0);\n"
      "  }\n"
      "}\n"
      "int more_cf(int k) {\n"
      "  if (k == 0) assert(!(true));\n"
      "  else if (k == 1) { assert(!TRUE); }\n"
      "  if (k == 2) { assert(!k); assert((k && 1) && k); assert(0); k = 3; }\n"
      "  return k;\n"
      "}\n";
  const char *s74_c = "int test_hoist(int a) {\n"
                      "  int tid;\n"
                      "  int cnt = 1;\n"
                      "  const char *quotes = \"x\";\n"
                      "  int expr_ctx = (1, assert(side_init(&cnt) == 0), 2);\n"
                      "  assert(side_init(&tid) == 0);\n"
                      "  quotes = \"\";\n"
                      "  if (a > 0) assert((a = side_init(&tid)) == 0);\n"
                      "  else assert(++cnt > 0);\n"
                      "  assert(cnt-- > 0);\n"
                      "  assert(a + +cnt > -5);\n"
                      "  assert(sizeof(int) == 4 && alignof(int) > 0);\n"
                      "  return tid + expr_ctx + (int)quotes[0];\n"
                      "}\n";
  const char *s74_d = "typedef struct quicklistEntry {\n"
                      "  int sz;\n"
                      "  int arr[2][2];\n"
                      "  struct { int sub_k; } sub;\n"
                      "} quicklistEntry;\n"
                      "struct ExplicitS { int f; quicklistEntry e_ok5; };\n"
                      "union ExplicitU { int u; };\n"
                      "void qlInit(quicklistEntry *e);\n"
                      "struct ExplicitS test_structs(struct ExplicitS *ptr) {\n"
                      "  struct LocalDef { int lm; };\n"
                      "  quicklistEntry entry;\n"
                      "  const struct ExplicitS s_chain, *p_skip;\n";
  const char *s74_e1 =
      "  union ExplicitU u_rmw;\n"
      "  struct ExplicitS s_ret;\n"
      "  quicklistEntry e_ok1, e_ok2, e_ok3, e_ok4, e_ok5;\n"
      "#define TMP_M74 1\n"
      "  int sz = entry.sz;\n"
      "  int ck = s_chain.e_ok5.arr[0][1] + s_chain.e_ok5.sub.sub_k;\n"
      "  qlInit(&entry);\n"
      "  u_rmw.u += 1;\n";
  const char *s74_e2 =
      "  qlInit(&e_ok1); sz += e_ok1.sz;\n"
      "  qlInit(&(e_ok2)); sz += e_ok2.sz;\n"
      "  sz += (int)sizeof(e_ok3) + (int)sizeof e_ok3; e_ok3 = entry;\n"
      "  e_ok4.sz = 1; e_ok4.arr[0][0] = 2; sz += e_ok4.sz;\n"
      "  sz += ptr->e_ok5.sz; qlInit(&e_ok5);\n"
      "  if (sz && ck && p_skip) {}\n"
      "  return s_ret;\n"
      "}\n";
  char full_74[3600];

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;

  ASSERT(CDD_SNPRINTF(full_74, sizeof(full_74), "%s%s%s%s%s%s", s74_a, s74_b,
                      s74_c, s74_d, s74_e1, s74_e2) > 0);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(full_74), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* 7.4.1 assertions */
  ASSERT(strstr(out, "void void_fn(int x) { if (x) { assert(0); } }") != NULL);
  ASSERT(strstr(out, "else { assert(0 && \"unreach\");\n#if defined(_MSC_VER)\n"
                     "__assume(0);") != NULL);
  ASSERT(
      strstr(out, "serverAssert(!1);\n#if defined(_MSC_VER)\n__assume(0);") !=
      NULL);
  ASSERT(
      strstr(
          out,
          "valkeyAssert(\"m\" && 0);\n#if defined(_MSC_VER)\n__assume(0);") !=
      NULL);
  ASSERT(
      strstr(out, "{ assert(!(true));\n#if defined(_MSC_VER)\n__assume(0);") !=
      NULL);
  ASSERT(strstr(out, "assert(!TRUE);\n#if defined(_MSC_VER)\n__assume(0);") !=
         NULL);
  /* Non-terminal `assert(0); k = 3;` untouched */
  ASSERT(strstr(out, "assert(0); k = 3;") != NULL);

  /* 7.4.2 assertions */
  ASSERT(strstr(out, "{ int __awm_assert_ok = (side_init(&tid) == 0) ? 1 : 0; "
                     "if (!__awm_assert_ok) { assert(__awm_assert_ok); } }") !=
         NULL);
  ASSERT(strstr(out, "quotes = \"\";") != NULL);
  ASSERT(strstr(out, "quotes__cdd_shadow") == NULL);
  ASSERT(strstr(out, "{ int __awm_assert_ok = (++cnt > 0) ? 1 : 0;") != NULL);
  ASSERT(strstr(out, "{ int __awm_assert_ok = (cnt-- > 0) ? 1 : 0;") != NULL);
  /* Pure expressions and comma-expression context NOT hoisted */
  ASSERT(strstr(out, "assert(a + +cnt > -5);") != NULL);
  ASSERT(strstr(out, "assert(sizeof(int) == 4 && alignof(int) > 0);") != NULL);
  ASSERT(strstr(out, "(1, assert(side_init(&cnt) == 0), 2)") != NULL);

  /* 7.4.3 assertions */
  ASSERT(strstr(out, "quicklistEntry entry = {0};") != NULL);
  ASSERT(strstr(out, "const struct ExplicitS s_chain = {0}, *p_skip;") != NULL);
  ASSERT(strstr(out, "union ExplicitU u_rmw = {0};") != NULL);
  ASSERT(strstr(out, "struct ExplicitS s_ret = {0};") != NULL);
  ASSERT(strstr(out, "quicklistEntry e_ok1, e_ok2, e_ok3, e_ok4, e_ok5;") !=
         NULL);
  free(out);
  out = NULL;

  /* Trim, edge shapes, mutation & fault-injection sweeps */
  {
    static const char *const k_74_edges[] = {
        ("int assert(int c);\n"
         "int more_cf2(int k) {\n"
         "  int assert_v = 0; assert = 1;\n"
         "  if (k == 0) { assert(!((1 + 2))); assert(!2); assert(!fals); }\n"
         "  if (k == 1) { assert(1 & &k); assert(); }\n"
         "  if (k == 2) { assert(0); while (0) {} }\n"
         "  { assert_v = assert(0) + 1; }\n"
         "  switch (k) { case 0: assert(side_init(&k) == 0); break; }\n"
         "  { assert(side_init(&k) == 0); }\n"
         "  { { k = 1; } assert(side_init(&k) == 0); }\n"
         "  assert(1 + (2) > 0);\n"
         "  return k + assert_v;\n"
         "}\n"),
        ("union U74 { int u; }; typedef union U74 MyUTd; typedef int MyITd;\n"
         "int six_fn(struct ExplicitS s);\n"
         "int se74(int idx[2]) {\n"
         "  struct FwdTag; const int;\n"
         "  int "
         "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa=1;"
         "\n"
         "  MyUTd utd; MyITd itd;\n"
         "  struct ExplicitS ak[2], (*fp)(int), si, sf;\n"
         "  "
         "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa=2;"
         "\n"
         "  if (ak[0].f && fp && itd) {}\n"
         "  return utd.u + si.e_ok5.arr[idx[0]][1] + six_fn(sf);\n"
         "}\n"
         "int g_after_74 = 0;\n"),
        "int f_trim_as(int x) { assert(0) + 1; assert(side_init(&x) == 0); "
        "return x; }\n",
        ("typedef struct S74Td { int f; } S74Td;\n"
         "int ns::f_cxx74(char *p, S74Td *sp) {\n"
         "  S74Td td; CxxCls obj; struct S74Td es;\n"
         "  es.fn(1); obj.f = 1;\n"
         "  while (char c = *p) { if (*p = c) {} if (td.f = 1) {} }\n"
         "  if (sp->f = 1) {} if (p[0] = 1) {}\n"
         "  return td.f;\n"
         "}\n"),
        ("struct PtrS74 { void *ret; };\n"
         "void *f_p74a(int c, struct PtrS74 *sp) {\n"
         "  ; static void *stp; extern void *exp; typedef void *tdp;\n"
         "  int mul_a = 2;\n"
         "  void *uncond_p;\n"
         "  void *"
         "llllllllllllllllllllllllllllllllllllllllllllllllllllllllllllllll;\n"
         "  llllllllllllllllllllllllllllllllllllllllllllllllllllllllllllllll *"
         " c;\n"
         "  mul_a * c; uncond_p = sp;\n"
         "  return uncond_p ? uncond_p : stp;\n"
         "}\n"),
        ("void init_p74(void **pp); void use_p74(void *p);\n"
         "void *f_p74a2(int c, int m, void *sp) {\n"
         "  void *addr_p; void *in_if_p;\n"
         "  if (c > 2) { init_p74(&addr_p); }\n"
         "  if (m > 2) { use_p74(addr_p); }\n"
         "  if (c > 1) { in_if_p = sp; use_p74(in_if_p); }\n"
         "  return in_if_p;\n"
         "}\n"),
        ("struct PtrS74 { void *ret; };\n"
         "void use_p74(void *p);\n"
         "void *f_p74b(int c, int m, struct PtrS74 *sp) {\n"
         "  void *ret, *obj;\n"
         "  if (c > 0) { ret = sp->ret; obj = ret; }\n"
         "  else if (m > 0) { obj = ret = (*sp).ret; }\n"
         "  else { obj = 0; }\n"
         "  if (obj != 0) { use_p74(ret); }\n"
         "  return obj;\n"
         "}\n")};
    size_t ei;
    for (ei = 0; ei < sizeof(k_74_edges) / sizeof(k_74_edges[0]); ei++) {
      size_t saved_sz;
      size_t tr;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_74_edges[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      saved_sz = tree->base_tokens->size;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      for (tr = 1; tr < saved_sz; tr++) {
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_74_edges[ei]), &tree));
        tree->base_tokens->size = saved_sz - tr;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        tree->base_tokens->size = saved_sz;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
    /* Unclosed `assert((0` inside function body via 1-to-1 post-parse mutation
     */
    {
      size_t mi;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "int f_uncl(void) { assert(0); }\n"),
                              &tree));
      for (mi = 0; mi < tree->base_tokens->size; mi++) {
        if (tree->base_tokens->tokens[mi].kind == CDD_TOKEN_RPAREN &&
            tree->base_tokens->tokens[mi - 1].length == 1 &&
            tree->base_tokens->tokens[mi - 1].start[0] == '0') {
          tree->base_tokens->tokens[mi].kind = CDD_TOKEN_NUMBER;
          tree->base_tokens->tokens[mi].start = (const uint8_t *)"0";
          tree->base_tokens->tokens[mi].length = 1;
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    /* Verify C4703 conditional-assigned local pointer zero-init output */
    {
      char *pout = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str(
                  "void init_p74(void **pp);\n"
                  "void *do_alloc(int f, int lim) {\n"
                  "  void *ret;\n"
                  "  void *object;\n"
                  "  void *addr_p;\n"
                  "  void *uncond_p;\n"
                  "  uncond_p = 0;\n"
                  "  if (f > 0) { ret = &f; object = ret; init_p74(&addr_p); "
                  "}\n"
                  "  else if (lim > 0) { object = ret = &lim; }\n"
                  "  else { object = 0; }\n"
                  "  if (object != 0 && addr_p != uncond_p) { return ret; }\n"
                  "  return object;\n"
                  "}\n"),
              &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &pout));
      ASSERT(strstr(pout, "void *ret = 0;") != NULL);
      ASSERT(strstr(pout, "void *object = 0;") != NULL);
      ASSERT(strstr(pout, "void *addr_p = 0;") != NULL);
      ASSERT(strstr(pout, "void *uncond_p;") != NULL);
      free(pout);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    /* Strict multi-branch scalar typedefs vs external/aggregate/array/cyclic
       typedefs and `do { ... } while (...)` straight-line vs conditional flow
     */
    {
      static const char *const k_td_do_parts[] = {
          "int g_non_td_sym = 1;\n",
          "typedef int td_arr74_t[4];\n",
          "typedef void *td_ptr74_t;\n",
          "typedef struct _DwExpr74 { int eelist; } *Dwarf_P_Expr74;\n",
          "typedef struct _DwArr74 { int v; } td_sarr74_t[2];\n",
          "typedef const volatile unsigned long td_cvul74_t;\n",
          "typedef td_cvul74_t td_chain74_t;\n",
          "enum E74Td { E74_TD0 = 0 };\n",
          "typedef enum E74Td td_enum74_t;\n",
          "typedef td_cyc_b74_t td_cyc_a74_t;\n",
          "typedef td_cyc_a74_t td_cyc_b74_t;\n",
          "#if defined(_WIN32)\n",
          "typedef LARGE_INTEGER UTIL_time74_t;\n",
          "#elif defined(__STDC__)\n",
          "typedef struct timespec UTIL_time74_t;\n",
          "#else\n",
          "typedef clock_t UTIL_time74_t;\n",
          "#endif\n",
          "typedef LARGE_INTEGER td_ext_only74_t;\n",
          "UTIL_time74_t get_t74(void);\n",
          "int span_t74(UTIL_time74_t a, UTIL_time74_t b);\n",
          "void iter_dw74(Dwarf_P_Expr74 pe, Dwarf_P_Expr74 tpe);\n",
          "void use_sarr74(td_sarr74_t sa);\n",
          "void init_comma_p74(td_ptr74_t *pp, int tag);\n",
          "int f_td_do74(int c) {\n",
          "  UTIL_time74_t t_start = get_t74();\n",
          "  UTIL_time74_t t_end;\n",
          "  Dwarf_P_Expr74 pe, tpe;\n",
          "  td_sarr74_t sarr_v;\n",
          "  td_ptr74_t p_already_z;\n",
          "  td_ptr74_t p_comma_init;\n",
          "  td_ext_only74_t ext_v;\n",
          "  td_arr74_t arr_v;\n",
          "  td_cyc_a74_t cyc_v;\n",
          "  td_ptr74_t ptr_c;\n",
          "  td_chain74_t ch_c;\n",
          "  td_enum74_t en_c;\n",
          "  int do_uncond;\n",
          "  int do_if_cond;\n",
          "  int do_pp_cond;\n",
          "  volatile unsigned vol_c;\n",
          "  int __attribute__((unused)) attr_after_rp;\n",
          "  struct S2 { int m; } s2 = {0};\n",
          "#ifdef PP74_TOP\n",
          "  s2.m = 1;\n",
          "#endif\n",
          "  do { t_end = get_t74(); } while (span_t74(t_start, t_end) == "
          "0);\n",
          "  do { s2.m++; do_uncond = s2.m; } while (do_uncond < 0);\n",
          "  do { if (c) do_if_cond = 1; } while (do_if_cond < 0);\n",
          "  do {\n",
          "#ifdef PP74_IN_DO\n",
          "    do_pp_cond = 2;\n",
          "#endif\n",
          "  } while (do_pp_cond < 0);\n",
          "  iter_dw74(pe, tpe);\n",
          "  use_sarr74(sarr_v);\n",
          "  if ((&pe->eelist) != 0 && pe != 0) { s2.m += p_already_z.f; }\n",
          "  if (c) { ext_v = ext_v; arr_v[0] = 1; cyc_v = cyc_v; ptr_c = &s2; "
          "p_already_z = &s2; init_comma_p74(&p_comma_init, 1); ch_c = 3UL; "
          "en_c = E74_TD0; vol_c = 1U; attr_after_rp = 1; }\n",
          "  return (ptr_c != 0) + (p_already_z != 0) + (p_comma_init != 0) + "
          "(int)ch_c + (int)en_c + do_uncond + do_if_cond + do_pp_cond + "
          "(int)vol_c + (attr_after_rp != 0) + arr_v[0] + (int)sizeof(ext_v) + "
          "(int)sizeof(cyc_v);\n",
          "}\n"};
      char td_src[3072];
      size_t pi;
      size_t tpos = 0;
      char *tout = NULL;
      for (pi = 0; pi < sizeof(k_td_do_parts) / sizeof(k_td_do_parts[0]);
           pi++) {
        size_t pl = strlen(k_td_do_parts[pi]);
        memcpy(td_src + tpos, k_td_do_parts[pi], pl);
        tpos += pl;
      }
      td_src[tpos] = '\0';
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(td_src), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &tout));
      ASSERT(strstr(tout, "UTIL_time74_t t_end;") != NULL);
      ASSERT(strstr(tout, "Dwarf_P_Expr74 pe, tpe;") != NULL);
      ASSERT(strstr(tout, "td_sarr74_t sarr_v;") != NULL);
      ASSERT(strstr(tout, "td_ptr74_t p_already_z = {0};") != NULL);
      ASSERT(strstr(tout, "= 0 = {0}") == NULL);
      ASSERT(strstr(tout, "td_ptr74_t p_comma_init = 0;") != NULL);
      ASSERT(strstr(tout, "td_ext_only74_t ext_v;") != NULL);
      ASSERT(strstr(tout, "td_arr74_t arr_v;") != NULL);
      ASSERT(strstr(tout, "td_cyc_a74_t cyc_v;") != NULL);
      ASSERT(strstr(tout, "td_ptr74_t ptr_c = 0;") != NULL);
      ASSERT(strstr(tout, "td_chain74_t ch_c = 0;") != NULL);
      ASSERT(strstr(tout, "td_enum74_t en_c = 0;") != NULL);
      ASSERT(strstr(tout, "int do_uncond;") != NULL);
      ASSERT(strstr(tout, "int do_if_cond = 0;") != NULL);
      ASSERT(strstr(tout, "int do_pp_cond = 0;") != NULL);
      ASSERT(strstr(tout, "volatile unsigned vol_c = 0;") != NULL);
      free(tout);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    /* Self-init disambiguation in `for(...)`, post-`}`, call args, and 0-len
       intermediate tokens */
    {
      char *sout = NULL;
      size_t zi;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str(
                  "typedef int Td74s;\n"
                  "void fn3(int x, int y, int z); void foo4(int x, int y);\n"
                  "int f_self74(int a, int b) {\n"
                  "  { { int z = 0; } int af_rb = af_rb; a += af_rb; }\n"
                  "  for (int fi = fi; fi < 0; fi++) {}\n"
                  "  fn3(a * b, a = a, 1);\n"
                  "  foo4(a = a, 1);\n"
                  "  Td74s *pt = pt;\n"
                  "  return a + (pt != 0);\n"
                  "}\n"),
              &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &sout));
      ASSERT(strstr(sout, "int af_rb = 0;") != NULL);
      ASSERT(strstr(sout, "for (int fi = 0;") != NULL);
      ASSERT(strstr(sout, "fn3(a * b, a = a, 1);") != NULL);
      ASSERT(strstr(sout, "foo4(a = a, 1);") != NULL);
      ASSERT(strstr(sout, "Td74s *pt = 0;") != NULL);
      free(sout);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "typedef int Td74z;\n"
                                  "int f_z74(void) { Td74z d74 x = x; return "
                                  "x; }\n"),
                              &tree));
      for (zi = 0; zi < tree->base_tokens->size; zi++) {
        if (tree->base_tokens->tokens[zi].length == 3 &&
            memcmp(tree->base_tokens->tokens[zi].start, "d74", 3) == 0) {
          tree->base_tokens->tokens[zi].length = 0;
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &sout));
      ASSERT(strstr(sout, "x = 0;") != NULL);
      free(sout);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

#ifdef CDD_BUILD_TESTS
  {
    static const char *const k_74_faults[] = {
        ("int side(int *p); void assert(int c);\n"
         "int f(int k) { int t; assert(side(&t) == 0);\n"
         "  if (k == 1) return t;\n"
         "  else if (k == 2) assert(!(true));\n"
         "  else if (k == 3) assert(\"u\" && (0));\n"
         "  else assert(0 && \"u\"); }\n"),
        "struct S { int x; }; int f(void) { struct S s; return s.x; }\n",
        "void *fp(int c, void *q) { int a = 1; a * c; void *r; if (c) { r = q; "
        "} return r; }\n",
        "typedef const unsigned long ul74f_t;\n"
        "typedef ul74f_t ch74f_t;\n"
        "int f_do74f(int c) { ch74f_t v; do { if (c) v = 1; } while (v < 0); "
        "return (int)v; }\n"};
    int fk;
    size_t fi;
    for (fi = 0; fi < sizeof(k_74_faults) / sizeof(k_74_faults[0]); fi++) {
      for (fk = 1; fk <= 1500; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_74_faults[fi]), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_74_faults[fi]), &tree));
        g_gnu_malloc_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_74_faults[fi]), &tree));
        g_gnu_replace_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 40; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_74_faults[fi]), &tree));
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
 * @brief Verifies Workstream 5 Section 7.5: Win32 SDK macro-collision
 * identifier hygiene, TU-local Safe-CRT `*_s` renaming, `#define` redefinition
 * & `C4273`/`C4067`/`C5106` hygiene, `stat`/`lstat`/`fstat` function-pointer
 * rewriting, and GNU string auto-declarations (`mempcpy`..`strsignal`).
 * @return greatest_test_res
 */
TEST test_msvc_port_ws5_7_5_sdk_safecrt_preproc_posix_ptrs(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  char *out2 = NULL;

  /* 1. 7.5.1 SDK collisions + 7.5.2a TU-local `*_s` renaming + 7.5.4a `stat`
        function pointers + 7.5.4b `posix-strings.h` under `with_awm` */
  {
    static const char *const k_75_awm[] = {
        ("struct interface;\n"
         "enum ESdk { VOID = 0, IGNORE = 1, STRICT = 2, DIFFERENCE = 3,\n"
         "            TRANSPARENT = 4, OBJ_BITMAP = 5, SSIZE_MAX = 6,\n"
         "            INPUT = 7, UCHAR = 8, USHORT = 9, ULONG = 10,\n"
         "            FLOAT = 11, UINT = 12 };\n"
         "int min(int a, int b);\n"
         "int max(int a, int b);\n"
         "int use_sdk(struct interface *p, int small, int near, int far,\n"
         "            int min, int max) {\n"
         "  return p ? (small + near + far + min + max) : 0;\n"
         "}\n"),
        ("#define strcpy_s custom_strcpy_s_mac\n"
         "#define CALL_PS(x) printf_s(\"printf_s\", 'a', x, strcpy_s, "
         "other_id)\n"
         "#define PLAIN_M 42\n"
         "struct printf_s { struct InnerPs { int y; } in; int printf_s; };\n"
         "union printf_s { int x; };\n"
         "enum printf_s { E_PS_TAG = 1 };\n"
         "static typedef int strcat_s;\n"
         "static int strcpy_s = 0;\n"
         "static short strtok_s;\n"
         "static long fopen_s = 1, bsearch_s[2], (*qsort_s)(int) = 0;\n"),
        ("static void printf_s(const char *restrict fmt, int c, int v, int "
         "s2,\n"
         "                     int o) {\n"
         "  if (fmt && c && v && s2 && o) {}\n"
         "}\n"
         "int call_crt_s(struct printf_s *p, struct printf_s v) {\n"
         "  int a_s = 1, custom_fn_s = 2, other_id = 3;\n"
         "  CALL_PS(a_s);\n"
         "  printf_s(\"fmt\", 'b', custom_fn_s, 0, other_id);\n"
         "  return (int)fopen_s + (int)strtok_s + (int)bsearch_s[0] +\n"
         "         p->printf_s + v.printf_s;\n"
         "}\n"),
        ("#define WRAP5 (int)\n"
         "#define WRP4 (int)\n"
         "struct stat { int st_size; };\n"
         "union stat { int u; };\n"
         "enum stat { E_ST_TAG = 1 };\n"
         "struct StatOps { int stat; };\n"
         "int stat(const char *p, struct stat *sb);\n"
         "int lstat(const char *p, struct stat *sb);\n"
         "int fstat(int fd, struct stat *sb);\n"),
        ("int test_stat_ptrs(int cond, const char *path, struct StatOps *op,\n"
         "                   struct StatOps ov) {\n"
         "  struct stat sb;\n"
         "  int (*statf)(const char *, struct stat *) = stat;\n"
         "  int (*sf2)(const char *, struct stat *) = cond ? stat : lstat;\n"
         "  int (*ff)(int, struct stat *) = &fstat;\n"
         "  int w54 = WRAP5 stat + WRP4 lstat;\n"
         "  if (cond == 9) { int stat = 5; return stat + w54; }\n"),
        ("  if (cond == 7) { typedef int lstat; lstat tx = 1; return tx; }\n"
         "  if (cond == 6) { enum { fstat = 2 }; return fstat; }\n"
         "  { fstat: ; }\n"
         "  lstat:\n"
         "  if (cond == 8) goto stat;\n"
         "stat:\n"
         "  return stat(path, &sb) + lstat(path, &sb) + fstat(0, &sb) +\n"
         "         (statf != 0) + (sf2 != 0) + (ff != 0) + op->stat + "
         "ov.stat;\n"
         "}\n"),
        ("char *test_gnu_strs_awm(char *d, const char *s) {\n"
         "  void *p1 = mempcpy(d, s, 2);\n"
         "  void *p2 = memrchr(s, 'a', 2);\n"
         "  char *p3 = strchrnul(s, 'a');\n"
         "  char *p4 = stpcpy(d, s);\n"
         "  char *p5 = stpncpy(d, s, 2);\n"
         "  char *p6 = strsignal(1);\n"
         "  return (p1 && p2 && p3 && p4 && p5) ? p6 : d;\n"
         "}\n")};
    char buf_awm[3800];
    size_t ci;
    size_t pos = 0;

    for (ci = 0; ci < sizeof(k_75_awm) / sizeof(k_75_awm[0]); ci++) {
      size_t cl = strlen(k_75_awm[ci]);
      memcpy(buf_awm + pos, k_75_awm[ci], cl);
      pos += cl;
    }
    buf_awm[pos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(buf_awm), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* 7.5.1 SDK collisions */
    ASSERT(strstr(out, "#undef VOID\n") != NULL);
    ASSERT(strstr(out, "#define VOID __awm_tu_VOID") == NULL);
    ASSERT(strstr(out, "#undef IGNORE\n") != NULL);
    ASSERT(strstr(out, "#undef STRICT\n") != NULL);
    ASSERT(strstr(out, "#undef DIFFERENCE\n") != NULL);
    ASSERT(strstr(out, "#undef TRANSPARENT\n") != NULL);
    ASSERT(strstr(out, "#undef OBJ_BITMAP\n") != NULL);
    ASSERT(strstr(out, "#undef SSIZE_MAX\n") != NULL);
    ASSERT(strstr(out, "#undef interface\n") != NULL);
    ASSERT(strstr(out, "#undef small\n") != NULL);
    ASSERT(strstr(out, "#undef near\n") != NULL);
    ASSERT(strstr(out, "#undef far\n") != NULL);
    ASSERT(strstr(out, "#undef min\n") != NULL);
    ASSERT(strstr(out, "#undef max\n") != NULL);
    ASSERT(strstr(out, "#define INPUT __awm_tu_INPUT\n") != NULL);
    ASSERT(strstr(out, "#define UCHAR __awm_tu_UCHAR\n") != NULL);
    ASSERT(strstr(out, "#define USHORT __awm_tu_USHORT\n") != NULL);
    ASSERT(strstr(out, "#define ULONG __awm_tu_ULONG\n") != NULL);
    ASSERT(strstr(out, "#define FLOAT __awm_tu_FLOAT\n") != NULL);
    ASSERT(strstr(out, "#define UINT __awm_tu_UINT\n") != NULL);

    /* 7.5.2a TU-local `*_s` renaming */
    ASSERT(strstr(out, "static void __awm_tu_printf_s(") != NULL);
    ASSERT(strstr(out, "__awm_tu_printf_s(\"printf_s\", 'a', x, strcpy_s, "
                       "other_id)") != NULL);
    ASSERT(strstr(out, "__awm_tu_fopen_s") != NULL);
    ASSERT(strstr(out, "__awm_tu_strtok_s") != NULL);
    ASSERT(strstr(out, "__awm_tu_bsearch_s") != NULL);
    ASSERT(strstr(out, "__awm_tu_qsort_s") != NULL);
    ASSERT(strstr(out, "__awm_tu_strcat_s") == NULL);
    ASSERT(strstr(out, "__awm_tu_strcpy_s") == NULL);
    ASSERT(strstr(out, "int printf_s; };") != NULL);
    ASSERT(strstr(out, "p->printf_s + v.printf_s") != NULL);

    /* 7.5.4a `stat`/`lstat`/`fstat` value/function-pointer rewriting */
    ASSERT(strstr(out, "= posix_stat_func;") != NULL);
    ASSERT(strstr(out, "cond ? posix_stat_func : posix_lstat;") != NULL);
    ASSERT(strstr(out, "= &posix_fstat;") != NULL);
    ASSERT(strstr(out, "int stat = 5; return stat + w54;") != NULL);
    ASSERT(strstr(out, "goto stat;\nstat:") != NULL);
    ASSERT(strstr(out, "op->stat + ov.stat") != NULL);

    /* 7.5.4b `posix-strings.h` injection & idempotency when re-parsed */
    ASSERT(strstr(out, "#include \"posix-strings.h\"\n") != NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Verify `has_pstr_inc == 1` skip when `"posix-strings.h"` is present */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#include \"posix-strings.h\"\n"
                                "char *f(char *d, const char *s) { return "
                                "stpcpy(d, s); }\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    {
      const char *first_inc = strstr(out, "posix-strings.h");
      ASSERT(first_inc != NULL);
      ASSERT(strstr(first_inc + 15, "posix-strings.h") == NULL);
    }
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 2. 7.5.3b-e `#define` redefinition hygiene (`C4005`), `C4273` dllimport
        linkage, vtable `(*close)` & `(s->close)` protection, and 7.5.4b
        portable ISO C GNU string shims under `CDD_TARGET_PROFILE_MSVC_MODERN`
        (without `--with-auto-win-msvc`) */
  {
    char sup_buf[512];
    static const char *const k_75_mod[] = {
        ("#define _USE_MATH_DEFINES\n"
         "#ifdef OTHER_GUARD\n#define WIN32_LEAN_AND_MEAN 1\n#endif\n"
         "#ifdef NOMINMAX\n#define NOMINMAX\n#endif\n"
         "#if 1\n#endif\n"
         "#define static_assert(e, m) typedef char __sa[(e)?1:-1]\n"
         "#define close closesocket   \n"
         "#define ioctl ioctlsocket\n"
         "#define poll xoll\n"
         "#define socket socket\n"
         "#define send (my_send_fn)\n"
         "#define recv my_recv + 1\n"
         "#define freeaddrinfo\n"
         "#define closesocket "
         "very_long_target_identifier_exceeding_sixty_four_chars_"
         "0123456789012\n"
         "#define connect(a, b, c) my_connect(a, b, c)\n"),
        ("#undef bind\n#define bind my_bind\n"
         "#ifdef listen\n#undef listen\n#endif\n#define listen my_listen\n"
         "#ifdef X_END\nint g_x_end;\n#endif\n#define recvfrom my_rf\n"
         "#undef \n#define sendto my_st\n"
         "#undef OTHER_UNDEF\n#define putc my_putc\n"
         "#undef FOOX /* cmt */\n#define FILE struct my_out\n"
         "#warning not_an_undef_directive\n#define printf my_out1fmt\n"),
        ("#define GLOB_ALTDIRFUNC 0x20\n"
         "#define DUP_SAME 1   \n#define DUP_SAME 1\n"
         "#define DUP_DIFF 1\n#define DUP_DIFF 2\n"
         "#ifdef IN_PP_C\n#define IN_PP_M 1\n#endif\n"
         "#undef "
         "VERY_LONG_UNDEF_NAME_EXCEEDING_SIXTY_FOUR_CHARACTERS_0123456789012\n"
         "#undef DUP_UNDEF\n#define DUP_UNDEF 1\n"
         "#undef DUP_UNDEF\n#define DUP_UNDEF 2\n"),
        ("struct VkFuncs {\n"
         "  void (*close)(void *);\n"
         "  int (*read)(void *, void *, unsigned int);\n"
         "  int (*write)(void *);\n"
         "};\n"
         "int mkdir(const char *p, int m);\n"
         "void call_vk(struct VkFuncs *s, struct VkFuncs v, int fd) {\n"
         "  mkdir(\"d\", 0755);\n"
         "  s->close(s);\n"
         "  v.close(&v);\n"
         "  close(fd);\n"
         "}\n"),
        ("extern int errno;\n"
         "extern int errnx;\n"
         "extern int errno = 0;\n"
         "extern char *tzname[];\n"
         "extern long timezone;\n"
         "extern int daylight;\n"
         "extern int daylighx;\n"
         "extern int timezone(int tz);\n"
         "extern int ext_inline_fn(void) { return 0; }\n"
         "int g_arr_init[2] = {1, 2};\n"
         "int g_par_init = (1);\n"
         "int "
         "very_long_initialized_global_variable_name_over_sixty_four_012345678"
         " = 1;\n"),
        ("int __declspec;\n"
         "__declspec(align(8)) int g_aligned_v = 0;\n"
         "__declspec(dllimport, noinline) int f_dn_imp(void);\n"
         "__declspec(dllimport) int (*fp_ret_imp(int a))(int b);\n"
         "__declspec(dllimport) int (paren_only_imp)(int a);\n"
         "__declspec(dllimport) int g_eq_par_imp = __declspec + (1 + 2);\n"
         "__declspec(dllimport) void (*g_fp_imp)(int) = 0;\n"
         "__declspec(dllimport) int;\n"
         "__declspec(dllimport) int "
         "very_long_dllimport_symbol_name_exceeding_sixty_four_chars_01234567("
         "void);\n"),
        ("__declspec(dllimport) int my_exp_fn(int x) { return x; }\n"
         "__declspec(dllimport) int my_proto_fn(int x);\n"
         "int my_proto_fn(int x) { return x + 1; }\n"
         "__declspec(dllimport) int my_exp_var = 42;\n"
         "__declspec(dllimport) extern int my_split_var;\n"
         "int my_split_var = 7;\n"),
        ("__declspec(dllimport) int ext_only_fn(int x);\n"
         "__declspec(dllimport) extern int ext_only_var;\n"
         "#include <stddef.h>\n"
         "#define WRP5X (int)(long)\n"
         "int (paren_fn_def)(int a) { return a; }\n"
         "int pre_cb_proto(\n#define IN_PROTO_M 1\nint (*cb)(int));\n"
         "int _strdux(const char *s);\n"
         "char *strdup(const char *s);\n"
         "char *strdup(const char *s) { return (char *)s; }\n"),
        ("int _putenv(const char *s) { return s ? 0 : -1; }\n"
         "static char *getcwd(char *b, int n) { return n > 0 ? b : 0; }\n"
         "char *use_portable_gnu_strs(char *d, const char *s, int c) {\n"
         "  void *p1 = mempcpy(d, s, 1);\n"
         "  void *p2 = memrchr(s, 'x', 1);\n"
         "  char *p3 = strchrnul(s, 'x');\n"),
        ("  char *p5 = stpncpy(d, s, 1);\n"
         "  char *p6 = strsignal(1);\n"
         "  int prod_s = c * (int)(long)stpcpy + WRP5X stpcpy + 1;\n"
         "  if (c) *stpcpy(d, s) = '\\0';\n"
         "  else stpcpy(d, s);\n"
         "  return (p1 && p2 && p3 && p5 && prod_s && getcwd(d, 1)) ? p6 : d;\n"
         "}\n")};
    char buf_mod[6800];
    size_t ci;
    size_t pos = 0;

    CDD_SNPRINTF(sup_buf, sizeof(sup_buf),
                 "#define %s%s 1\n#define %s%s 1\n"
                 "#define %s%s 1\n#define %s%s 1\n"
                 "#define _CRT_CUSTOM_KEEP 1\n#define _CRT_TINY 1\n",
                 "_CRT_SECURE", "_NO_WARNINGS", "_CRT_NONSTDC", "_NO_DEPRECATE",
                 "_WINSOCK_DEPRECATED", "_NO_WARNINGS", "_WINSOCK_OTHER",
                 "_NO_DEPRECATE");
    pos = strlen(sup_buf);
    memcpy(buf_mod, sup_buf, pos);
    for (ci = 0; ci < sizeof(k_75_mod) / sizeof(k_75_mod[0]); ci++) {
      size_t cl = strlen(k_75_mod[ci]);
      memcpy(buf_mod + pos, k_75_mod[ci], cl);
      pos += cl;
    }
    buf_mod[pos] = '\0';

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(buf_mod), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

    /* CRT/Winsock warning-suppression `#define`s stripped; custom kept */
    ASSERT(strstr(out, "_NO_WARNINGS") == NULL);
    ASSERT(strstr(out, "_NO_DEPRECATE") == NULL);
    ASSERT(strstr(out, "#define _CRT_CUSTOM_KEEP 1") != NULL);

    /* `_USE_MATH_DEFINES`, `WIN32_LEAN_AND_MEAN`, `NOMINMAX`, `static_assert`
     */
    ASSERT(strstr(out, "#ifndef _USE_MATH_DEFINES\n#define _USE_MATH_DEFINES\n"
                       "#endif") != NULL);
    ASSERT(strstr(out, "#ifndef WIN32_LEAN_AND_MEAN\n#define "
                       "WIN32_LEAN_AND_MEAN 1\n#endif") != NULL);
    ASSERT(strstr(out, "#ifndef NOMINMAX\n#ifndef NOMINMAX") == NULL);
    ASSERT(strstr(out, "__STDC_VERSION__ >= 201112L") != NULL);
    ASSERT(strstr(out, "#elif !defined(static_assert)\n#define "
                       "static_assert(e, m)") != NULL);

    /* Winsock, stdio, `GLOB_ALTDIRFUNC`, duplicate `#define`, & vtable safety
     */
    ASSERT(strstr(out, "#ifdef close\n#undef close\n#endif\n"
                       "#define close(_a1) closesocket(_a1)") != NULL);
    ASSERT(strstr(out, "#ifdef ioctl\n#undef ioctl\n#endif\n"
                       "#define ioctl(_a1, _a2, _a3) "
                       "ioctlsocket(_a1, _a2, _a3)") != NULL);
    ASSERT(strstr(out, "#ifdef socket\n#undef socket\n#endif\n"
                       "#define socket socket") != NULL);
    ASSERT(strstr(out, "#ifdef send\n#undef send\n#endif\n"
                       "#define send (my_send_fn)") != NULL);
    ASSERT(strstr(out, "#ifdef connect\n#undef connect\n#endif\n"
                       "#define connect(a, b, c) my_connect(a, b, c)") != NULL);
    ASSERT(strstr(out, "#ifdef bind\n#undef bind") == NULL);
    ASSERT(strstr(out, "#ifdef listen\n#undef listen\n#endif\n#ifdef listen") ==
           NULL);
    ASSERT(strstr(out, "#ifdef FILE\n#undef FILE\n#endif") != NULL);
    ASSERT(strstr(out, "#ifdef printf\n#undef printf\n#endif") != NULL);
    ASSERT(strstr(out, "#ifdef GLOB_ALTDIRFUNC\n#undef GLOB_ALTDIRFUNC\n"
                       "#endif") != NULL);
    ASSERT(strstr(out, "#ifdef DUP_SAME") == NULL);
    ASSERT(strstr(out, "#ifdef DUP_DIFF\n#undef DUP_DIFF\n#endif") != NULL);
    ASSERT(strstr(out, "#ifdef DUP_UNDEF") == NULL);
    ASSERT(strstr(out, "void (*close)(void *);") != NULL);
    ASSERT(strstr(out, "(s->close)(s);") != NULL);
    ASSERT(strstr(out, "(v.close)(&v);") != NULL);
    ASSERT(strstr(out, " close(fd);") != NULL);
    ASSERT(strstr(out, "_close(") == NULL);

    /* `C4273` linkage fixes (note `raw_msvc` lowers `strdup` -> `_strdup`) */
    ASSERT(strstr(out, "#if !defined(_MSC_VER) && !defined(errno)\nextern int "
                       "errno;\n#endif") != NULL);
    ASSERT(strstr(out, "#include <time.h>") != NULL);
    ASSERT(strstr(out, "extern int timezone(int tz);") != NULL);
    ASSERT(strstr(out, "__declspec(dllexport) int my_exp_fn(int x)") != NULL);
    ASSERT(strstr(out, "__declspec(dllexport) int my_proto_fn(int x);") !=
           NULL);
    ASSERT(strstr(out, "__declspec(dllexport) int my_exp_var = 42;") != NULL);
    ASSERT(strstr(out, "__declspec(dllexport) extern int my_split_var;") !=
           NULL);
    ASSERT(strstr(out, "__declspec(dllimport) int ext_only_fn(int x);") !=
           NULL);
    ASSERT(strstr(out, "__declspec(dllimport) extern int ext_only_var;") !=
           NULL);
    ASSERT(strstr(out, "__awm_tu_") != NULL);
    ASSERT(strstr(out, "#undef _putenv\n#define _putenv __awm_tu__putenv\n") !=
           NULL);
    ASSERT(strstr(out, "__awm_tu_getcwd") == NULL);

    /* 7.5.4b portable ISO C GNU string shims */
    ASSERT(strstr(out, "#define mempcpy __cdd_mempcpy") != NULL);
    ASSERT(strstr(out, "#define memrchr __cdd_memrchr") != NULL);
    ASSERT(strstr(out, "#define strchrnul __cdd_strchrnul") != NULL);
    ASSERT(strstr(out, "#define stpcpy __cdd_stpcpy") != NULL);
    ASSERT(strstr(out, "#define stpncpy __cdd_stpncpy") != NULL);
    ASSERT(strstr(out, "#define strsignal __cdd_strsignal") != NULL);

    /* Idempotency re-run on already-transformed output */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(out), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out2));
    ASSERT(strstr(out2, "__awm_tu___awm_tu_") == NULL);
    ASSERT(strstr(out2, "#elif !defined(static_assert)\n#if ") == NULL);
    free(out2);
    out2 = NULL;
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 3. User-declared / member-only GNU string identifiers skip shim injection +
        token-0 / EOF / >32 `#define`s / >32 `init_vars` edge branches */
  {
    static const char *const k_decl_gnu =
        "#define mempcpy custom_mempcpy\n"
        "typedef char *my_str_td;\n"
        "struct mempcpy { int memrchr; };\n"
        "union mempcpy { int x; };\n"
        "enum mempcpy { E_MP_TAG = 1 };\n"
        "static my_str_td stpcpy;\n"
        "const char * const restrict strsignal(int sig);\n"
        "static int strchrnul[2];\n"
        "static int memrchr = 1;\n"
        "static int stpncpy, g_ag = 2;\n"
        "int chk_dg(struct mempcpy *m, struct mempcpy v, int stpcpy) {\n"
        "  int xm = g_ag * stpcpy + 1;\n"
        "  return xm ? (m->memrchr + v.memrchr + strchrnul[0] + stpncpy + "
        "memrchr) : 0;\n"
        "}\n";
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_decl_gnu), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "__CDD_STR_INL") == NULL);
    free(out);
    out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* Token-0 & EOF boundary micro-TUs */
  {
    static const char *const k_tok0_tus[] = {
        "printf_s(int x); static int printf_s(int x) { return x; }\n",
        "#define _USE_MATH_DEFINES\nint g_m0;\n",
        "#define static_assert(e, m) typedef char __sa0[(e)?1:-1]\n",
        "#define close closesocket\n",
        "stat; int (*g_sf0)(void) = (int (*)(void))stat",
        "stpcpy",
        "int stpcpy",
        "__declspec(dllimport) int g_eof_imp",
        ("__declspec(dllimport) int g_rp_unb = 1; int _putenv(const char *s) "
         "{ return s ? 0 : 1; }\n"),
        ("int _putenv(const char *s) { return s ? 0 : 1; }\n"),
        ("(_putenv)(const char *s);\n"
         "int _putenv(const char *s) { return s ? 0 : 1; }\n"),
        ("typedef int __awm_tu_ret_t;\n"
         "__awm_tu_ret_t _putenv(const char *s) { return s ? 0 : 1; }\n"),
        ("static void printf_s(char *restrict p) { if (p) {} }\n"
         "char *restrict *stpcpy(char *d, const char *s);\n"),
        ("int chk_gnu_rp(int stpcpy) { return stpcpy; }\n")};
    size_t bi;
    for (bi = 0; bi < sizeof(k_tok0_tus) / sizeof(k_tok0_tus[0]); bi++) {
      size_t ti;
      memset(&cfg, 0, sizeof(cfg));
      if (bi == 4)
        cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
      else if (bi == 12) {
        cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
        cfg.target_c89 = 1;
      } else
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_tok0_tus[bi]), &tree));
      if (bi == 8) {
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
    /* Truncated `extern long timezone` at EOF (`sk == n`) */
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("extern long timezone;\n"),
                            &tree));
    tree->base_tokens->size--;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    tree->base_tokens->size++;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  {
    char many_defs[2400];
    size_t mpos = 0;
    int k;
    size_t ti;
    for (k = 0; k < 35; k++) {
      mpos += (size_t)CDD_SNPRINTF(many_defs + mpos, sizeof(many_defs) - mpos,
                                   "#define TOP_M_%d %d\nint g_iv_%d = %d;\n",
                                   k, k, k, k);
    }
    mpos += (size_t)CDD_SNPRINTF(
        many_defs + mpos, sizeof(many_defs) - mpos,
        "#define VERY_LONG_DEFINE_IDENTIFIER_OVER_SIXTY_FOUR_CHARS_"
        "012345678901234 1\n"
        "#define BAD_D1 1\n#define BAD_D2 1\n#define BAD_D3 1\n"
        "#define BAD_D4(x 1\n"
        "#undef \n#line 1\n"
        "int mkdir(const char *p, int m);\n"
        "static void printf_s(int x) { if (x) mkdir(\"a\", 0755); }\n"
        "char *strdup(const char *s) { return (char *)s; }\n");
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(many_defs), &tree));
    for (ti = 0; ti < tree->base_tokens->size; ti++) {
      cdd_token_t *tk = &tree->base_tokens->tokens[ti];
      if (tk->kind == CDD_TOKEN_PREPROC_DEFINE && tk->length >= 14 &&
          memcmp(tk->start, "#define BAD_D1", 14) == 0) {
        tk->start = (const uint8_t *)"not_hash";
        tk->length = 8;
      } else if (tk->kind == CDD_TOKEN_PREPROC_DEFINE && tk->length >= 14 &&
                 memcmp(tk->start, "#define BAD_D2", 14) == 0) {
        tk->start = (const uint8_t *)"#notdef";
        tk->length = 7;
      } else if (tk->kind == CDD_TOKEN_PREPROC_DEFINE && tk->length >= 14 &&
                 memcmp(tk->start, "#define BAD_D3", 14) == 0) {
        tk->start = (const uint8_t *)"#shrt";
        tk->length = 5;
      } else if (tk->kind == CDD_TOKEN_OTHER && tk->length >= 5 &&
                 memcmp(tk->start, "#line", 5) == 0) {
        tk->start = (const uint8_t *)"not_undef_tok";
        tk->length = 13;
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

#ifdef CDD_BUILD_TESTS
  {
    char sup_f[128];
    char fault_b[1024];
    static const char *const k_75_faults[] = {
        ("enum E { VOID = 0, UCHAR = 1 };\n"
         "#define CALL_PS(x) printf_s(\"q\", 'a', x, y)\n"
         "#define UNCH_M 1\n"
         "static void printf_s(const char *s, int c, int x, int y) {\n"
         "  if (s && c && x && y) {}\n}\n"
         "struct stat { int x; };\n"
         "int stat(const char *p, struct stat *s);\n"
         "int (*g_sf)(const char *, struct stat *) = stat;\n"
         "char *f_gs(char *d, const char *s) { return stpcpy(d, s); }\n"
         "#define EMP_A()\n"
         "int min(int a);\n"
         "struct SMin { int max; };\n"
         "int f_ap(char (*prefixes)[4], EMP_A() int z) {\n"
         "  return prefixes ? z : 0;\n}\n"
         "int max"),
        ("#undef U_F\n#pragma once\n"
         "extern int errno;\nextern long timezone;\n"
         "__declspec(dllimport) int exp_f(void) { return 1; }\n"
         "char *putenv(char *s);\n"
         "char *putenv(char *s) { return s; }\n"
         "int _putenv(const char *s) { return s ? 0 : 1; }\n"
         "char *f_p(char *d, const char *s) {\n"
         "  return stpcpy((char *)mempcpy(d, s, 1), strsignal(1));\n}\n")};
    size_t fi;
    int fk;

    CDD_SNPRINTF(sup_f, sizeof(sup_f), "#define %s%s 1\n", "_CRT_SECURE",
                 "_NO_WARNINGS");
    CDD_SNPRINTF(fault_b, sizeof(fault_b),
                 "%s#ifndef NOMINMAX\n#define NOMINMAX\n#endif\n"
                 "#define _USE_MATH_DEFINES\n"
                 "#ifdef CUSTOM_SA_G\n"
                 "#define static_assert(e, m) typedef char __sa[(e)?1:-1]\n"
                 "#endif\n"
                 "#undef bind\n#define bind my_bind\n"
                 "#define close closesocket\n"
                 "#define send (my_send)\n"
                 "#define DUP_X 1\n#define DUP_X 2\n%s",
                 sup_f, k_75_faults[1]);

    for (fi = 0; fi < 2; fi++) {
      const char *fsrc = (fi == 0) ? k_75_faults[0] : fault_b;
      memset(&cfg, 0, sizeof(cfg));
      if (fi == 0)
        cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
      else
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;

      for (fk = 1; fk <= 6000; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(fsrc), &tree));
        CDD_STEP_FAIL_BEGIN(fk);
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 300; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(fsrc), &tree));
        g_gnu_malloc_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 300; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(fsrc), &tree));
        g_gnu_replace_fail = fk;
        mrc = cdd_transform_msvc(tree, &cfg);
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (mrc == CDD_C_SUCCESS && rem > 0)
          break;
      }
      for (fk = 1; fk <= 500; fk++) {
        int rem = 0;
        cdd_c_error_t mrc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(fsrc), &tree));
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

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_MSVC_PORT_SDK_SAFECRT_H */
