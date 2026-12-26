/**
 * @file test_msvc_port_llp64_casts.h
 * @brief Unit tests for MSVC port scoped/address taint and LLP64 casts, masks,
 * format strings, and shifts.
 */

#ifndef TEST_CDD_TRANSFORM_MSVC_PORT_LLP64_CASTS_H
#define TEST_CDD_TRANSFORM_MSVC_PORT_LLP64_CASTS_H

/* clang-format off */
#include "transformers/msvc_port/test_msvc_port_reproducers.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Verifies Workstream 5 (`7.1`) block-scoped `(fn_id, blk_start,
 * blk_end)` LLP64 `long` taint analysis, `brace_depth == 0` global guard,
 * `#ifdef`/`#else`/`#endif` brace balancing, multi-line/comment `long long`
 * protection, ISO C `long` specifier orders, `&<var>` `C4133` widening
 * prohibition, and TU-local `static` `[unsigned] long *` simultaneous widening.
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_ws5_7_1_scoped_and_addr_taint(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  static const char k_p1a[] =
      "typedef long *MyLongPtrTd;\n"
      "typedef int CustomIntTd;\n"
      "int printf(const char *, ...);\n"
      "int getRangeLongFromObjectOrReply(void *, void *, long, long, long *,"
      " const char *);\n"
      "void ext_ulong_out(unsigned long *);\n";
  static const char k_p1b[] =
      "static int grab_ptr_slot(void *o, long *out_slot);\n"
      "static int grab_uptr_slot(void *o, unsigned long *u_slot);\n"
      "static int rej_fwd_static(void *o, long *out_slot);\n"
      "static int rej_mixed_static(void *o, long *out_slot);\n"
      "static int grab_ptr_slot(void *o, long *out_slot) {\n"
      "  if (out_slot) *out_slot = (long)o;\n"
      "  return 1;\n"
      "}\n";
  static const char k_p2[] =
      "static int grab_uptr_slot(void *o, unsigned long *u_slot) {\n"
      "  if (u_slot) *u_slot = 0;\n"
      "  return (o != 0);\n"
      "}\n"
      "static int rej_fwd_static(void *o, long *out_slot) {\n"
      "  getRangeLongFromObjectOrReply(o, o, 0, 1, out_slot, 0);\n"
      "  return 0;\n"
      "}\n"
      "static int rej_mixed_static(void *o, long *out_slot) {\n"
      "  if (out_slot) *out_slot = (long)o;\n"
      "  return 0;\n"
      "}\n";
  static const char k_p3[] =
      "int pp_balanced_taint(void *p, int c)\n"
      "#ifdef HAVE_ATTR\n"
      "#endif\n"
      "{\n"
      "#ifdef ARM_A\n"
      "  if (c) {\n"
      "#elif defined(ARM_B)\n"
      "  if (c > 1) {\n"
      "#else\n"
      "  if (!c) {\n"
      "#endif\n"
      "    long value = (long)p;\n"
      "    printf(\"%ld\", value);\n"
      "  }\n"
      "  return 0;\n"
      "}\n"
      "namespace UnindexedNs { void ns_unidx(void) { long value = 77; } }\n";
  static const char k_p4[] =
      "int redis_object_fn(void *c, void *o, void *p) {\n"
      "  if (c) {\n"
      "    long value = (long)p;\n"
      "    printf(\"%ld\", value);\n"
      "  } else {\n"
      "    long value = 55;\n"
      "    printf(\"%ld\", value);\n"
      "  }\n"
      "  {\n"
      "    long value = 0;\n"
      "    if (getRangeLongFromObjectOrReply(c, o, 0, 9, &value, 0)) {\n"
      "      void *enc = (void *)value;\n"
      "      if (enc) return 1;\n"
      "    }\n"
      "  }\n";
  static const char k_p5[] = "  {\n"
                             "    unsigned long uval = 0;\n"
                             "    uval = (unsigned long)p;\n"
                             "    ext_ulong_out(&(uval));\n"
                             "    if ((void *)uval) return 2;\n"
                             "  }\n"
                             "  {\n"
                             "    long shadow_v = 7;\n"
                             "    {\n"
                             "      long shadow_v = (long)p;\n"
                             "      if (shadow_v) {}\n"
                             "    }\n"
                             "    if (shadow_v) {}\n"
                             "  }\n";
  static const char k_p6[] =
      "  {\n"
      "    long pod_v = (long)p;\n"
      "    {\n"
      "      void *qp = (void *)pod_v;\n"
      "      long pod_v = 9;\n"
      "      if (qp && pod_v) {}\n"
      "    }\n"
      "  }\n"
      "  for (long f_idx = (long)p; f_idx != 0; f_idx = 0) {\n"
      "    if (f_idx) break;\n"
      "  }\n"
      "  for (long f_unb = (long)p; f_unb != 0; f_unb = 0)\n"
      "    f_unb = 0;\n"
      "  {\n"
      "    long f_idx = 5;\n"
      "    if (f_idx) {}\n"
      "  }\n";
  static const char k_p7a[] = "  {\n"
                              "    static long keep_a = 1, wide_b = 0;\n"
                              "    long both_a = (long)p, both_b = (long)p;\n"
                              "    long /* comment */\n"
                              "    long ll_a = (long)p;\n"
                              "    unsigned /* c1 */\n"
                              "    long /* c2 */\n"
                              "    long ull_b = (unsigned long)p;\n"
                              "    long const long lcl_c = 0;\n";
  static const char k_p7b[] =
      "    long unsigned lu_v = (long unsigned)p;\n"
      "    unsigned long int uli_v = (unsigned long int)p;\n"
      "    signed long int sli_v = (signed long int)p;\n"
      "    const unsigned long cul_v = (unsigned long)p;\n"
      "    wide_b = (long)p;\n"
      "    if (keep_a + wide_b + both_a + both_b + (long)ll_a + (long)ull_b +\n"
      "        (long)lcl_c + (long)lu_v + (long)uli_v + sli_v + (long)cul_v) {}"
      "\n"
      "  }\n";
  static const char k_p8[] =
      "  {\n"
      "    int arr_b[2];\n"
      "    int inc_i = 0;\n"
      "    CustomIntTd td_i = 1;\n"
      "    long bit_v = (long)p;\n"
      "    long iptr_ok = (long)p;\n"
      "    long td_cast_v = (long)p;\n"
      "    MyLongPtrTd mptr = (MyLongPtrTd)&td_cast_v;\n"
      "    intptr_t *ip_p = (intptr_t *)&iptr_ok;\n"
      "    arr_b[0] = 1;\n"
      "    if ((bit_v & 1) && (1 & bit_v) && (arr_b[0] & bit_v) &&\n"
      "        (inc_i++ & bit_v) && ((td_i + 1) & bit_v) && mptr && ip_p) {}\n"
      "  }\n";
  static const char k_p9a[] = "  {\n"
                              "    long sv1 = 0;\n"
                              "    long sv2 = 0;\n"
                              "    unsigned long suv = (unsigned long)p;\n"
                              "    long r1 = (long)p;\n"
                              "    long r2 = 0;\n"
                              "    long r3 = (long)p;\n"
                              "    grab_ptr_slot(p, &sv1);\n"
                              "    grab_ptr_slot(p, 0);\n"
                              "    grab_ptr_slot(p, &(sv2));\n"
                              "    grab_uptr_slot(p, &suv);\n";
  static const char k_p9b[] =
      "    rej_fwd_static(p, &r1);\n"
      "    getRangeLongFromObjectOrReply(c, o, 0, 1, &r2, 0);\n"
      "    rej_mixed_static(p, &r2);\n"
      "    rej_mixed_static(p, &r3);\n"
      "    if ((void *)sv2 && (void *)suv && r1 && r3) return 3;\n"
      "  }\n"
      "  return 0;\n"
      "}\n"
      "int pub_long_ptr_api(void *o, long *target) {\n"
      "  *target = (long)o;\n"
      "  return 0;\n"
      "}\n";
  char src[5600];

  ASSERT(CDD_SNPRINTF(src, sizeof(src), "%s%s%s%s%s%s%s%s%s%s%s%s", k_p1a,
                      k_p1b, k_p2, k_p3, k_p4, k_p5, k_p6, k_p7a, k_p7b, k_p8,
                      k_p9a, k_p9b) > 0);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(out != NULL);

  /* 7.1.1: Unindexed brace block & sibling branch `long value` untouched */
  ASSERT(strstr(out, "long value = 77;") != NULL);
  ASSERT(strstr(out, "long value = 55;") != NULL);
  ASSERT(strstr(out, "printf(\"%ld\", value);") != NULL);
  ASSERT(strstr(out, "intptr_t value = (intptr_t)p;") != NULL);

  /* 7.1.2: Shadowing, point-of-declaration, `for`-init, multi-decl, `long long`
   */
  ASSERT(strstr(out, "long shadow_v = 7;") != NULL);
  ASSERT(strstr(out, "intptr_t shadow_v__cdd_shadow_1 = (intptr_t)p;") != NULL);
  ASSERT(strstr(out, "intptr_t pod_v = (intptr_t)p;") != NULL);
  ASSERT(strstr(out, "void *qp = (void *)pod_v;") != NULL);
  ASSERT(strstr(out, "long pod_v__cdd_shadow_2 = 9;") != NULL);
  ASSERT(strstr(out, "for (intptr_t f_idx = (intptr_t)p;") != NULL);
  ASSERT(strstr(out, "for (intptr_t f_unb = (intptr_t)p;") != NULL);
  ASSERT(strstr(out, "long f_idx = 5;") != NULL);
  ASSERT(strstr(out, "static long keep_a = 1; static intptr_t wide_b = 0;") !=
         NULL);
  ASSERT(strstr(out, "intptr_t both_a = (intptr_t)p, both_b = (intptr_t)p;") !=
         NULL);
  ASSERT(strstr(out, "long intptr_t") == NULL);
  ASSERT(strstr(out, "long const long lcl_c = 0;") != NULL);
  ASSERT(strstr(out, "uintptr_t lu_v = (uintptr_t)p;") != NULL);
  ASSERT(strstr(out, "uintptr_t uli_v = (uintptr_t)p;") != NULL);
  ASSERT(strstr(out, "intptr_t sli_v = (intptr_t)p;") != NULL);
  ASSERT(strstr(out, "const uintptr_t cul_v = (uintptr_t)p;") != NULL);

  /* 7.1.3: `&<var>` C4133 protection + binary `&` + TU-local `static` widening
   */
  ASSERT(strstr(out, "long value = 0;") != NULL);
  ASSERT(strstr(out, "(void *)(intptr_t)value") != NULL);
  ASSERT(strstr(out, "unsigned long uval = 0;") != NULL);
  ASSERT(strstr(out, "uval = (unsigned long)(uintptr_t)p;") != NULL);
  ASSERT(strstr(out, "(void *)(uintptr_t)uval") != NULL);
  ASSERT(strstr(out, "intptr_t bit_v = (intptr_t)p;") != NULL);
  ASSERT(strstr(out, "intptr_t iptr_ok = (intptr_t)p;") != NULL);
  ASSERT(strstr(out, "long td_cast_v = (long)(intptr_t)p;") != NULL);
  ASSERT(
      strstr(out, "static int grab_ptr_slot(void *o, intptr_t *out_slot);") !=
      NULL);
  ASSERT(
      strstr(out, "static int grab_ptr_slot(void *o, intptr_t *out_slot) {") !=
      NULL);
  ASSERT(
      strstr(out, "static int grab_uptr_slot(void *o, uintptr_t *u_slot);") !=
      NULL);
  ASSERT(strstr(out, "intptr_t sv1 = 0;") != NULL);
  ASSERT(strstr(out, "intptr_t sv2 = 0;") != NULL);
  ASSERT(strstr(out, "uintptr_t suv = (uintptr_t)p;") != NULL);
  ASSERT(strstr(out, "static int rej_fwd_static(void *o, long *out_slot);") !=
         NULL);
  ASSERT(strstr(out, "static int rej_mixed_static(void *o, long *out_slot);") !=
         NULL);
  ASSERT(strstr(out, "int pub_long_ptr_api(void *o, long *target)") != NULL);
  ASSERT(strstr(out, "*target = (long)(intptr_t)o;") != NULL);

  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Micro-branch & token-boundary coverage across 7.1 helpers */
  {
    static const char k_e1[] =
        "#ifndef IFN_G\n#endif\n"
        "typedef int MyTdE;\n"
        "struct STag { int grab_s; };\n"
        "union UTag { int u; };\n"
        "enum ETag { EV0 };\n"
        "static void st_two1(long *p) { if (p) *p = 0; }\n"
        "static void st_two2(long *p) { if (p) *p = 0; }\n"
        "static void st_bad_p(long **p) { if (p) *p = 0; }\n"
        "static void st_asgn(long *p) { long *q; q = p; p = q; }\n"
        "static void st_ok_d(int z, long *p);\n";
    static const char k_e2[] =
        "static void st_ok_d(int z, long *p) { if (z && p) *p = 0; }\n"
        "static void param_kinds(void (*cb)(int), struct STag *sp,\n"
        "  union UTag *up, enum ETag ep, long arr_p[], long * const cp,\n"
        "  long * volatile vp, long **pp, long long llp, long const *badp,\n"
        "  long plain_p) {\n"
        "  ;;\n"
        "  if (cb) return; else ;;\n"
        "  lbl_a:\n"
        "#pragma x\n"
        "  struct { long f; } anon_loc = {0};\n";
    static const char k_e3[] =
        "  typedef long LocTd;\n"
        "  MyTdE * const volatile td_ptr = 0, td_arr[2];\n"
        "  long arr_l[2], **pp_l = 0;\n"
        "  long plain_keep = 1, plain_wide = (long)sp;\n"
        "  unsigned\n"
        "  long int ml_uli = (unsigned long int)sp;\n"
        "  long volatile *lvp = 0;\n"
        "  long * const lcp_slot = (long *)&anon_loc;\n"
        "  long d1 = (long)sp, d2 = (long)sp;\n"
        "  long two_c = (long)sp, bad_c = (long)sp, asgn_c = (long)sp;\n";
    static const char k_e4a[] =
        "  int dec_i = 2;\n"
        "  st_ok_d(1, &d1); st_ok_d(2, &d2); st_ok_d(0, NULL);\n"
        "  st_two1(&two_c); st_two2(&two_c);\n"
        "  st_bad_p(&bad_c); st_asgn(&asgn_c);\n"
        "  for (; dec_i < 1; dec_i++) {}\n"
        "  for ((dec_i = 0); dec_i < 1; dec_i++) (dec_i) = 1;\n";
    static const char k_e4b[] =
        "  plain_p = (long)sp; cp = 0; vp = 0; pp = 0; llp = 0; badp = 0;\n"
        "  if (('a' & d1) && (\"s\"[0] & d1) && (dec_i-- & d1) &&\n"
        "      ((uintptr_t *)&d2 != 0) && td_ptr && td_arr[0] && arr_l[0] &&\n"
        "      pp_l && plain_keep && plain_wide && ml_uli && lvp && lcp_slot "
        "&&\n"
        "      arr_p && up && ep) {}\n"
        "}\n";
    static const char k_e5[] =
        "static long *amp_contexts(void *p, int c) {\n"
        "  long r_v = (long)p, e_v = (long)p, c_v = (long)p;\n"
        "  long i_v = (long)p, w_v = (long)p, s_v = (long)p;\n"
        "  long a_v = (long)p, m_v = (long)p, d_v = (long)p;\n"
        "  struct { void (*fn)(long *); } mobj = {0};\n"
        "  long *arr_p[2];\n"
        "  if (c == 1) return &r_v;\n"
        "  if (c == 2) {} else &e_v;\n"
        "  switch (c) { case 3: &c_v; break; default: break; }\n";
    static const char k_e6[] = "  if (c == 4) &i_v;\n"
                               "  while (0) &w_v;\n"
                               "  do &d_v; while (0);\n"
                               "  (void)(struct STag *)&s_v;\n"
                               "  arr_p[0] = &a_v; (void)arr_p[0];\n"
                               "  if (mobj.fn) mobj.fn(&m_v);\n"
                               "  return 0;\n"
                               "}\n";
    static const char *const k_tiny_edges[] = {
        "&tok0_v;\n",
        "void f(void) { for (int x = 0) {} }\n",
        "void f(void *p) { int a[2]; (void)a[(long)&p]; }\n",
        "void f(void *p) { long v = (long)p; { long v = 0; (void)&v; } }\n",
        ("static void sf(long *p) { if (p) *p = 0; }\n"
         "void f(void *q) { int i = 0; long v = (long)q; sf(&v); sf(&i); }\n"),
        ("static void sf(long *p) { if (p) *p = 0; }\n"
         "void f(void *q) { long a = 0, b = 0, v = (long)q; sf(&v); "
         "sf(&(a + b)); }\n"),
        ("static void sf(long *p) { if (p) *p = 0; }\n"
         "struct H { void (*sf)(long *); };\n"
         "void f(struct H *h, void *q) { long v = (long)q; h->sf(0); "
         "sf(&v); }\n"),
        "void f(void *p) { long x = (long)p, y = 1",
        "void f(void *p) { long x = (long)p }"};
    char edge_tu[3200];
    size_t ti;

    ASSERT(CDD_SNPRINTF(edge_tu, sizeof(edge_tu), "%s%s%s%s%s%s%s", k_e1, k_e2,
                        k_e3, k_e4a, k_e4b, k_e5, k_e6) > 0);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(edge_tu), &tree));
    /* Zero out a single qualifier token adjacent to `long` to exercise wiped-
       token skipping on the right side of `long` */
    {
      size_t zi;
      for (zi = 0; zi + 1 < tree->base_tokens->size; zi++) {
        if (tree->base_tokens->tokens[zi].length == 8 &&
            memcmp(tree->base_tokens->tokens[zi].start, "volatile", 8) == 0 &&
            zi > 0 && tree->base_tokens->tokens[zi - 1].length == 4 &&
            memcmp(tree->base_tokens->tokens[zi - 1].start, "long", 4) == 0) {
          tree->base_tokens->tokens[zi].length = 0;
          break;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    for (ti = 0; ti < sizeof(k_tiny_edges) / sizeof(k_tiny_edges[0]); ti++) {
      if (cdd_cst_parse(az_span_create_from_str(k_tiny_edges[ti]), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        g_cdd_last_alloc_err = cdd_transform_msvc(tree, &cfg);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }

#ifdef CDD_BUILD_TESTS
    {
      static const char *const k_71_faults[] = {
          ("static int grab_s(void *o, long *out_s);"
           "static int grab_s(void *o, long "
           "*out_s){if(out_s)*out_s=(long)o;return 0;}"
           "static int grab_u(void *o, unsigned long *u){if(u)*u=(unsigned "
           "long)o;return 0;}"
           "void f(void *p){long s=0; unsigned long u=(unsigned long)p;"
           "grab_s(p,&s); grab_u(p,&(u));}"),
          ("void f(void *p, int c){long shadow_v=7;"
           "if(c){long shadow_v=(long)p; void *q=(void *)shadow_v; if(q){}}"
           "{void *qp=0; long pod=(long)p; qp=(void *)pod; if(qp){}}"
           "{long pod=9; if(pod){}}}"),
          ("void f(void *p){for(long fi=(long)p; fi; fi=0){}"
           "static long ka=1, wb=0; wb=(long)p;"
           "long ba=(long)p, bb=(long)p;"
           "unsigned long lu=(unsigned long)p; if(ka+wb+ba+bb+(long)lu){}}"),
          ("typedef long *MyLP;"
           "int pub_lp(void *o, long *t){"
           "long volatile *lvp=0; long bv=(long)o, tc=(long)o; MyLP "
           "mp=(MyLP)&tc;"
           "*t=(long)o; return ((bv & 1) && mp && !lvp) ? 1 : 0;}")};
      size_t fti;
      int fk;
      for (fti = 0; fti < sizeof(k_71_faults) / sizeof(k_71_faults[0]); fti++) {
        for (fk = 1; fk <= 1800; fk++) {
          int rem = 0;
          cdd_c_error_t mrc;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_71_faults[fti]), &tree));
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
              cdd_cst_parse(az_span_create_from_str(k_71_faults[fti]), &tree));
          g_gnu_replace_fail = fk;
          mrc = cdd_transform_msvc(tree, &cfg);
          rem = g_gnu_replace_fail;
          g_gnu_replace_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (mrc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 60; fk++) {
          int rem = 0;
          cdd_c_error_t mrc;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_71_faults[fti]), &tree));
          g_gnu_malloc_fail = fk;
          mrc = cdd_transform_msvc(tree, &cfg);
          rem = g_gnu_malloc_fail;
          g_gnu_malloc_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (mrc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 80; fk++) {
          int rem = 0;
          cdd_c_error_t mrc;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_71_faults[fti]), &tree));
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
  }
  PASS();
}

/**
 * @brief Workstream 5 Section 7.2: Complete LLP64 `#define` macro casts, all
 * ISO C `long` specifier orders, opaque typedef / cross-header pointer `C4311`
 * casts, `C4312` 32-bit int/literal-to-pointer casts, `C4319` `& ~<mask>`
 * widening + 1-hop taint propagation, `C4477` guarded `__AWM_PRI*64` loggers,
 * and `C4334` 64-bit shifts.
 * @return greatest_test_res
 */
TEST test_msvc_port_ws5_7_2_llp64_casts_masks_fmt_shifts(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
  static const char k_m1[] = "#define REGISTER_API(nm) \\\n"
                             "  do { \\\n"
                             "    reg_fn((void *)(unsigned long)RM_a, \\\n"
                             "           (void *) (long unsigned) RM_b); \\\n"
                             "  } while (0)\n"
                             "#define RM_ERR ((RedisModuleString*)(long)1)\n";
  static const char k_m2[] =
      "#define ALIGN(ptr, type) \\\n"
      "  ((((long)ptr) % sizeof(type)) ? \\\n"
      "   (sizeof(type) - (((long)ptr) % sizeof(type))) : 0)\n"
      "#define PTR_H(x) (((unsigned long int)(x)) >> 3)\n"
      "#define ADDR_M(k) ((signed long)&g_sym + (long)\"hi\" + "
      "(unsigned long)NULL)\n";
  static const char k_m3[] =
      "#define KEEP_LL ((long long)1)\n"
      "#define KEEP_PLAIN ((long)1)\n"
      "#define KEEP_STR \"a\\\"(void *)(unsigned long)x\" 'a'\n"
      "#define KEEP_CMT /* (void *)(long)x */ ((Foo)1)\n"
      "#define ESC_SP ((void * )(\\\n long)1)\n"
      "#define BAD_P(a, ...) ((long *)1)\n"
      "#define EMPTY_BODY(p)\n";
  static const char k_d1[] =
      "void serverLog(int lv, const char *fmt, ...);\n"
      "void RedisModule_Log(void *ctx, const char *lv, const char *fmt, ...);\n"
      "static void custom_vlog(int tag, const char *fmt, ...) {\n"
      "  if (tag && fmt) {}\n"
      "}\n"
      "static void mismatch_vlog(int a, ...) { if (a) {} }\n"
      "void *zmalloc(size_t n);\n";
  static const char k_d2[] =
      "static FILE *open_my_fp(void) { return 0; }\n"
      "static pthread_t get_my_tid(void) { pthread_t t = 0; return t; }\n"
      "struct UOpt {\n"
      "  long unsigned *p_slot;\n"
      "  union { long unsigned lu_val; double d; } u;\n"
      "};\n"
      "unsigned long g_dict_used = 3;\n";
  static const char k_f1[] =
      "static uint64_t ret_shift64(int b) { return 1 << b; }\n"
      "static size_t ret_shift_sz(int b) { return 1UL << b; }\n"
      "int ws5_7_2_driver(FILE *fp, pthread_t tid, sds s, HANDLE h,\n"
      "                   robj *o, listNode *ln, Dl_info *di, void *uc,\n"
      "                   struct UOpt *uo, int bits) {\n";
  static const char k_f2[] =
      "  int ok_sz = (sizeof(long unsigned) == 8) +\n"
      "              (sizeof(unsigned long int) == 8);\n"
      "  long unsigned *cur_p = (long unsigned *)&di;\n"
      "  uintptr_t c1 = (unsigned long)(fp);\n"
      "  uintptr_t c2 = (long unsigned)tid + (unsigned long)s +\n"
      "                 (unsigned long)h;\n";
  static const char k_f3[] =
      "  uintptr_t c3 = (unsigned long)getMcontextEip(uc) +\n"
      "                 (unsigned long)open_my_fp() +\n"
      "                 (unsigned long)get_my_tid();\n"
      "  uintptr_t c4 = (unsigned long)o->ptr + (unsigned long)ln->value +\n"
      "                 (unsigned long)di->dli_saddr;\n";
  static const char k_f4[] = "  void *p_hex = (void *)0xdeadbeef;\n"
                             "  void *p_neg = (void *)-1;\n"
                             "  char *p_pos = (char *)(+7);\n"
                             "  size_t sz_vp = sizeof(void *)+1;\n"
                             "  void *p_nul = (void *)0;\n"
                             "  void *p_big = (void *)0x100000000;\n"
                             "  void *p_ull = (void *)1ULL;\n";
  static const char k_f5[] = "  int signed_idx = 4;\n"
                             "  void *p_du = (void *)(g_dict_used);\n"
                             "  char *p_si = (char *)(signed_idx);\n"
                             "  void *eip = getMcontextEip(uc);\n"
                             "  unsigned long sz = 4096;\n"
                             "  size_t sz64 = 64;\n";
  static const char k_f6[] =
      "  unsigned long next = ((unsigned long)eip + sz) & ~(sz - 1);\n"
      "  unsigned long end = next + 64;\n"
      "  unsigned long end2 = end + 16;\n"
      "  int cmp_b = (next == 0) || (next < end) || (end > next);\n"
      "  long nar_l = (long)(intptr_t)eip;\n";
  static const char k_f7[] =
      "  next &= ~15UL;\n"
      "  next = (next & ~((uintptr_t)3)) & ~7ULL & ~sz64;\n"
      "  *(uo->p_slot) = (long unsigned)eip;\n"
      "  {\n"
      "    time_t now = 123;\n"
      "    ssize_t ssz = -5;\n";
  static const char k_f8[] =
      "    serverLog(1, \"t=%ld u=%lu x=%08lx X=%lX i=%li\", now, next, end,\n"
      "              end2, ssz);\n"
      "    RedisModule_Log(uc, \"notice\", \"now=%ld\", now);\n"
      "    custom_vlog(2, \"end=%lx\", end);\n"
      "  }\n";
  static const char k_f9[] = "  {\n"
                             "    size_t s_sh = 1 << bits;\n"
                             "    uint64_t u_sh = 1UL << bits;\n"
                             "    intptr_t ip_sh = 1L << bits;\n"
                             "    uintptr_t up_sh = 1U << bits;\n"
                             "    int64_t i64_sh = 2 << bits;\n";
  static const char k_f10[] =
      "    size_t mul_sh = (1UL << bits) * sizeof(int);\n"
      "    void *al_sh = zmalloc(1UL << bits);\n"
      "    int keep32_sh = 1 << bits;\n"
      "    u_sh |= 1 << bits;\n"
      "    if (s_sh && u_sh && ip_sh && up_sh && i64_sh && mul_sh && al_sh &&\n"
      "        keep32_sh && ok_sz && cur_p && c1 && c2 && c3 && c4 && p_hex "
      "&&\n"
      "        p_neg && p_pos && p_nul && p_big && p_ull && p_du && p_si &&\n"
      "        cmp_b && nar_l && ret_shift64(1) && ret_shift_sz(1)) return 1;\n"
      "  }\n"
      "  return 0;\n"
      "}\n";
  char src[5200];

  ASSERT(CDD_SNPRINTF(src, sizeof(src), "%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s", k_m1,
                      k_m2, k_m3, k_d1, k_d2, k_f1, k_f2, k_f3, k_f4, k_f5,
                      k_f6, k_f7, k_f8, k_f9, k_f10) > 0);

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(out != NULL);

  /* 7.2.1 & 7.2.2: `#define` casts & all ISO C `long` specifier orders */
  ASSERT(strstr(out, "(void *)(uintptr_t)RM_a") != NULL);
  ASSERT(strstr(out, "(void *) (uintptr_t) RM_b") != NULL);
  ASSERT(strstr(out, "((RedisModuleString*)(intptr_t)1)") != NULL);
  ASSERT(strstr(out, "((((intptr_t)ptr) % sizeof(type))") != NULL);
  ASSERT(strstr(out, "(sizeof(type) - (((intptr_t)ptr) % sizeof(type)))") !=
         NULL);
  ASSERT(strstr(out, "(((uintptr_t)(x)) >> 3)") != NULL);
  ASSERT(
      strstr(out, "((intptr_t)&g_sym + (intptr_t)\"hi\" + (uintptr_t)NULL)") !=
      NULL);
  ASSERT(strstr(out, "#define KEEP_LL ((long long)1)") != NULL);
  ASSERT(strstr(out, "#define KEEP_PLAIN ((long)1)") != NULL);
  ASSERT(strstr(out, "(sizeof(void *) == 8)") != NULL);
  ASSERT(strstr(out, "uintptr_t *cur_p = (uintptr_t *)&di;") != NULL);
  ASSERT(strstr(out, "uintptr_t *p_slot;") != NULL);
  ASSERT(strstr(out, "uintptr_t lu_val;") != NULL);

  /* 7.2.3: Opaque typedefs (`FILE *`, `pthread_t`, `sds`, `HANDLE`) & xhdr */
  ASSERT(strstr(out, "uintptr_t c1 = (uintptr_t)(fp);") != NULL);
  ASSERT(strstr(out, "(uintptr_t)tid + (uintptr_t)s") != NULL);
  ASSERT(strstr(out, "(uintptr_t)h;") != NULL);
  ASSERT(strstr(out, "(uintptr_t)getMcontextEip(uc)") != NULL);
  ASSERT(strstr(out, "(uintptr_t)open_my_fp()") != NULL);
  ASSERT(strstr(out, "(uintptr_t)get_my_tid()") != NULL);
  ASSERT(strstr(out, "(uintptr_t)o->ptr + (uintptr_t)ln->value") != NULL);
  ASSERT(strstr(out, "(uintptr_t)di->dli_saddr;") != NULL);

  /* 7.2.4: `C4312` 32-bit literal & variable to pointer casts */
  ASSERT(strstr(out, "(void *)(uintptr_t)0xdeadbeef;") != NULL);
  ASSERT(strstr(out, "(void *)(intptr_t)-1;") != NULL);
  ASSERT(strstr(out, "(char *)(uintptr_t)(+7);") != NULL);
  ASSERT(strstr(out, "size_t sz_vp = sizeof(void *)+1;") != NULL);
  ASSERT(strstr(out, "void *p_nul = (void *)0;") != NULL);
  ASSERT(strstr(out, "void *p_big = (void *)0x100000000;") != NULL);
  ASSERT(strstr(out, "void *p_ull = (void *)1ULL;") != NULL);
  ASSERT(strstr(out, "(void *)(uintptr_t)(g_dict_used);") != NULL);
  ASSERT(strstr(out, "(char *)(intptr_t)(signed_idx);") != NULL);

  /* 7.2.5: `C4319` `& ~((uintptr_t)(sz - 1))` + `next`/`end`/`end2` taint */
  ASSERT(
      strstr(
          out,
          "uintptr_t next = ((uintptr_t)eip + sz) & ~((uintptr_t)(sz - 1));") !=
      NULL);
  ASSERT(strstr(out, "uintptr_t end = next + 64;") != NULL);
  ASSERT(strstr(out, "uintptr_t end2 = end + 16;") != NULL);
  ASSERT(strstr(out, "next &= ~((uintptr_t)(15UL));") != NULL);
  ASSERT(strstr(out, "long nar_l = (long)(intptr_t)eip;") != NULL);

  /* 7.2.6: `C4477` guarded `__AWM_PRI*64` macros on loggers & `time_t` */
  ASSERT(strstr(out, "#define __AWM_FMT64_DEFINED") != NULL);
  ASSERT(strstr(out, "#define __AWM_PRId64 \"I64d\"") != NULL);
  ASSERT(strstr(out, "(__awm_i64_t)(now)") != NULL);
  ASSERT(strstr(out, "(__awm_u64_t)(next)") != NULL);
  ASSERT(strstr(out, "\"end=%\" __AWM_PRIx64, (__awm_u64_t)(end)") != NULL);
  ASSERT(strstr(out, "__AWM_PRIx64") != NULL);
  ASSERT(strstr(out, "__AWM_PRIX64") != NULL);
  ASSERT(strstr(out, "__AWM_PRIi64") != NULL);

  /* 7.2.7: `C4334` 64-bit shift literals */
  ASSERT(strstr(out, "return (uint64_t)1 << b;") != NULL);
  ASSERT(strstr(out, "return (size_t)1 << b;") != NULL);
  ASSERT(strstr(out, "size_t s_sh = (size_t)1 << bits;") != NULL);
  ASSERT(strstr(out, "uint64_t u_sh = (uint64_t)1 << bits;") != NULL);
  ASSERT(strstr(out, "intptr_t ip_sh = (intptr_t)1 << bits;") != NULL);
  ASSERT(strstr(out, "uintptr_t up_sh = (uintptr_t)1 << bits;") != NULL);
  ASSERT(strstr(out, "int64_t i64_sh = (int64_t)2 << bits;") != NULL);
  ASSERT(strstr(out, "size_t mul_sh = ((size_t)1 << bits) * sizeof(int);") !=
         NULL);
  ASSERT(strstr(out, "zmalloc((size_t)1 << bits);") != NULL);
  ASSERT(strstr(out, "int keep32_sh = 1 << bits;") != NULL);
  ASSERT(strstr(out, "u_sh |= (uint64_t)1 << bits;") != NULL);

  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  /* Verify TU-local struct scalar `.value` & micro-branch edge cases */
  {
    static const char k_c1[] =
        "struct { int x; } g_anon0;\n"
        "long g_cov_l = (long)\"gs\";\n"
        "int printf(const char *, ...);\n"
        "struct LocalBox { int value : 4; pthread_t pt_v; };\n"
        "static void mismatch_vlog(int a, ...) { if (a) {} }\n"
        "static void sp0(long *p0);\n"
        "static void sp0(long *p0) { if (p0) *p0 = 0; }\n";
    static const char k_c1b[] =
        "static void sp_cb(void (*cb)(int), long *p);\n"
        "static void sp_cb(void (*cb)(int), long *p) { if (cb && p) *p = 0; }\n"
        "static void sp_bad(long *p) { if (p) *p = 0; }\n"
        "static void sp_ps(void (*cb)(int), long *ps) { ps = (long *)&cb; }\n"
        "static uint64_t __inline ret_u64_sh(int b) { return 1 << b; }\n"
        "static int ret_i32_sh(int b) { return 1 << b; }\n";
    static const char k_c2[] =
        "unsigned long f_lbox(struct LocalBox *b, long int * __restrict "
        "bad_ip,\n"
        "                     FILE * const cfp, int bits) {\n"
        "  unsigned long ua_s = {1}, ub_s = (unsigned\n  long int)cfp;\n"
        "  long s0 = (long)cfp, scb = (long)cfp, sbad = (long)cfp;\n"
        "  long nx_sz = (intptr_t)cfp + sizeof(int);\n"
        "  struct { int s0; } s_obj = {0}, *s_ptr = &s_obj;\n";
    static const char k_c3[] =
        "  uint32_t u32_v = 5; int32_t i32_v = -3; signed int si_v = -1;\n"
        "  signed short ss_v = 1; unsigned long long ull_v = 2;\n"
        "  long long ll_v = 3; unsigned __int64 ui64_v = 4;\n"
        "  int * const icp = 0; int arr_c[2];\n"
        "  void (*fp_c)(int) = (void (*)(int))0;\n"
        "  void *p_ty = (typeof(cfp) *)1;\n";
    static const char k_c4[] =
        "  void *p_q = (void * const)0X00Ab, *p_w = (void *)((1) + (0));\n"
        "  void *p_u32 = (void *)u32_v, *p_i32 = (void *)i32_v;\n"
        "  void *p_si = (void *)si_v, *p_icp = (void *)icp;\n"
        "  void *p_ll = (void *)ll_v, *p_ull = (void *)ull_v;\n"
        "  void *p_ui64 = (void *)ui64_v;\n"
        "  uint64_t sh_var = (1 + (2)) + (1UL << bits) * ull_v;\n";
    static const char k_c4b[] =
        "  uint64_t sh_b = (1 + (2)) + (1UL << bits);\n"
        "  uint64_t sh_par = ((1UL << bits));\n"
        "  int sh_asgn = 1; sh_asgn <<= 1;\n"
        "  sh_var += (1 << bits); sh_var &= (1 << bits);\n"
        "  ull_v = (ull_v & ~((1) + (2))) & ~3I64;\n"
        "  printf(\"%ld\", (size_t)bits + (((uintptr_t)cfp) & ~3U));\n";
    static const char k_c5a[] =
        "  sp0(&s0); sp0(&s0); sp_cb(fp_c + arr_c[0], &scb);\n"
        "  { long sb2 = (long)cfp; sp_bad(&sb2); sp_bad(0); sp_bad((long "
        "*)cfp); }\n"
        "  { long sbr = (long)cfp; { long *ia[3] = { 0, &sbr, 0 }; if (ia[0]) "
        "{} } }\n"
        "  arr_c[0, &sbad, 1] = 1; mismatch_vlog(1, 2, \"%ld\", 3L);\n"
        "  mismatch_vlog(1 & ~3U); sp_cb((fp_c), &scb);\n";
    static const char k_c5b[] =
        "  if (s_obj.s0 && s_ptr->s0 && ua_s && ub_s && ss_v && nx_sz &&\n"
        "      p_ty && p_q && p_w && p_u32 && p_i32 && p_si && p_icp &&\n"
        "      p_ll && p_ull && p_ui64 && sh_var && sh_b && sh_par &&\n"
        "      sh_asgn && (void *)bad_ip && ret_u64_sh(1) && ret_i32_sh(1)) "
        "{}\n"
        "  return (unsigned long)b->value + (unsigned long)b->pt_v;\n"
        "}\n";
    static const char *const k_72_tiny[] = {
        ("void f(void *p){{{{{{{{{{{{{{{{{{{{{{{{{{{{{{{{{{{{for(long "
         "v=(long)\"s\";"
         "v;v=0){if(p){}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}}"),
        ("void f(void *p){long a0,a1,a2,a3,a4,a5,a6,a7,a8,a9,b0,b1,b2,b3,b4,b5,"
         "b6=(long)p;if(a0+b6){}}"),
        ("static void sf(long *p){if(p)*p=0;} void f(void *q){long v=(long)q;"
         "sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);"
         "sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);sf(&v);}"),
        ("typedef int TdX; void ext_l(long *); long gv=(long)\"s\";"
         "void f(int i, int *arr){int gv=0; TdX tx1, tx2; TdX txa[2]={0};"
         "long v0=(long)\"s\",v1=(long)\"s\",v2=(long)\"s\",v3=(long)\"s\","
         "v4=(long)\"s\",v5=(long)\"s\",v6=(long)\"s\";"
         "ext_l(&gv);"
         "if((1 & &v0)&&(1 &\n&v1)&&('a' & v2)&&(arr[0] & v3)&&(i-- & v4)&&"
         "(\"str\" & v5)&&(1 - &v6)&&tx1&&tx2&&txa[0]){} }"),
        ("typedef long my8type_; typedef long my9type_t;"
         "void f(void *p){long v1=(long)p,v2=(long)p,v3=(long)p,v4=(long)p,"
         "v5=(long)p,v6=(long)p;"
         "if(((123) & v1) && ((UnkTdX) & v2) &&"
         " ((id_"
         "012345678901234567890123456789012345678901234567890123456789012345) "
         "& v3) &&"
         " (intptr_t *)&v4 && (my8type_ *)&v4 && (my9type_t *)&v5 && (int "
         "*)&v6){}}"),
        ("static void sf(long *p){struct{int "
         "p;}o={0},*op=&o;if(o.p&&op->p&&p)*p=0;}"
         "static void st2(long *p){if(p)*p=0;}"
         "static void sf2(long *p, long *q){if(p&&q)*p=*q;}"
         "void sg(long *); void other_fn(long *);"
         "void f1(void *q){long v1=(long)q; sf(&v1);}"
         "void f2(void){long v2=0; sf(&v2); sg(&v2);}"),
        ("static void sf(long *p){if(p)*p=0;}"
         "static void st2(long *p){if(p)*p=0;}"
         "static void sf2(long *p, long *q){if(p&&q)*p=*q;}"
         "void other_fn(long *);"
         "void f1(void *q){long v1=(long)q; sf(&v1);}"
         "void f3(void){long v3=0; sf(&v3); other_fn(&v3);}"
         "void f4(void *q){long v4=(long)q,v5=(long)q;"
         "sf(&v4); st2(&v4); sf2(&v5, 0); sf2(0, &v5);}"),
        ("struct S{void(*sfa)(long*);};"
         "static void sfa(long *p){if(p)*p=0;}"
         "void g0(struct S s, struct S *sp, void (*fp)(long *), void *q){"
         "long va=(long)q,vb=(long)q,v=(long)q;"
         "sp->sfa(&va); ((fp))(&vb); s.sfa(0); sp->sfa(0);"
         "sfa(0); sfa(NULL); sfa(&((v)));}"),
        ("static void sfb(long *p){if(p)*p=0;} static void sfc(long "
         "*p){if(p)*p=0;}"
         "static void sfd(long *p){if(p)*p=0;} static void sfe(long "
         "*p){if(p)*p=0;}"
         "void g2(int NULX, void *q){long v=(long)q; sfb(&v); sfb(NULX);}"
         "void g3(void *q){long v=(long)q; sfc(&v); sfc(12);}"
         "void g4(void *q){long v=(long)q; sfd(&v); sfd();}"
         "void g5(void *q){long v=(long)q; sfe(&v); sfe(1);}"),
        ("static void sh1(long *p){if(p)*p=0;} static void sh2(long "
         "*p){if(p)*p=0;}"
         "static void sh3(long *p){if(p)*p=0;} static void sh4(long "
         "*p){if(p)*p=0;}"
         "static void sh5(long *p){if(p)*p=0;}"
         "void h1(int x, int y, void *q){long v=(long)q; sh1(&v); sh1(x + y);}"
         "void h2(int xy, void *q){long v=(long)q; sh2(&v); sh2(xy + 1);}"
         "void h3(void *q){long v=(long)q; sh3(&v); sh3(&((v) + 1));}"
         "void h4(int iv, void *q){long v=(long)q; sh4(&v); sh4(&iv);}"
         "void h5(void *q){long v=(long)q,*lp=0; sh5(&v); sh5(&lp);}"),
        ("static void s1(char *p){if(p){}} static void s2(const long "
         "p){if(p){}}"
         "static void s3(void){} static void s4(long *p[]){if(p){}}"
         "static void s5(long * const p){if(p){}} static void s6(long *p,long "
         "*q){if(p&&q){}}"
         "static void s_ll(long long *p){if(p){}} static void s_1a(int "
         "a){if(a){}}"
         "void f(void *x){long "
         "a=(long)x,b=(long)x,c=(long)x,d=(long)x,e=(long)x,"
         "f1=(long)x,f2=(long)x; unsigned long u=(unsigned long)x;"
         "s1(&a); s2(&b); s3(&c); s4(&d); s5(&e); s6(&u, 0);"
         "s_ll(&f1); s_1a(0, &f2);}"),
        ("static void s_2a(int a, long *p){if(a&&p)*p=0;}"
         "static void s_longid(long *p){if(p)*p=0;}"
         "void f(void *x){long v=(long)x, w=(long)x;"
         "long "
         "id_"
         "012345678901234567890123456789012345678901234567890123456789012345 = "
         "0;"
         "s_2a(0, &v); s_2a(0);"
         "s_longid(&w); "
         "s_longid(&id_"
         "012345678901234567890123456789012345678901234567890123456789012345);"
         "}"),
        ("struct tg1{int x;}; union tg2{int x;};"
         "void ext_fn(long *p){int x=0; p=(long *)&x; if(*p){}}"
         "void f(struct tg1, union tg2, long ar[2], long long llp, long **ppp, "
         "void *q){"
         "int tg1=0,tg2=0,*ip=0; long lv=0,la[2],**lpp=0;"
         "ip = (long *)&tg1; lv = (long *)&tg2;"
         "if((const long *)&tg1 && (long long *)&tg2 && (void *)ar &&"
         " (void *)llp && (void *)ppp && (void *)tg1 && (void *)tg2 &&"
         " (void *)la && (void *)lpp && (void *)q && ip && lv){}}"),
        ("int mylog; void mylog(const char *f, ...);"
         "void f(size_t s){if(mylog){} mylog(\"%ld\", s);}"),
        "#define",
        "#define M_U1_LONG_NAME(a",
        "#define M_U2 ((long",
        "#define M_BS1 (\\x)",
        "#define M_BS2 (\\",
        "#define M_Q1 \"unterminated",
        "#define M_Q2 \"abc\\",
        "#define M_C1 (1 / 2) /* unterm",
        "#define M_C2 a /",
        "#define PAR_O )(long)1",
        "#define M_SP_STAR (void * )(long)1",
        "#define M_SAME_LEN(_x, _y) (long)_y",
        ("#define M_W8 (uint64_t)1\n"
         "#define M_S1 ((signed unsigned long)1)\n"
         "#define M_S2 ((int long int)1)\n"
         "#define M_END (void *)(long)\n"
         "#define M_WS(ptr) ((long) ptr )\n"
         "#define M_LA(ptr) ((long)&&lbl)\n"
         "#define ALIGN_N(cnt, ptr) ((long)cnt + (long)123)\n"
         "#define NONP_M(cnt) ((long)cnt)\n"
         "#define NONC_P (foo)(long)1\n"
         "#define ST_B(ptr)(long)ptr\n"
         "#define M_NL1 (void *)\\\n(long)\\\n1\n"
         "#define M_NL2(ptr) (long)\\\nptr\n"),
        ("#define M_EOF(ptr) (long)\n"
         "#define M_AMP_EOF (long)&\n"
         "#define M_UND(_a, _ptr) (long)_ptr\n"
         "#define M_UND2(_ptr) (long)_ptr\n"
         "#define M_W4(abcd) (long)abcd\n"
         "#define M_W4B(x) (long)abcd\n"
         "#define M_ADDR(my_addr) (long)my_addr\n"
         "int g_def_anchor;\n"),
        ("typedef int MyIntTd; int getMcontextXxx(void); MyIntTd my_fn(void);"
         "struct ExtS; struct ArrVal{int value[2];};"
         "union UVal{unsigned int value : 4;};"
         "long f(int a, int b, int c, int *ip, struct ExtS *e){"
         "pthread_t tid; MyIntTd (*fp)(void)=my_fn; if(fp){}"
         "return (long)tid + (long)getMcontextXxx() + (long)my_fn() +"
         " (long)(a + b + c) + (long)(*ip + 1) + (long)((e)->value);}"),
        ("struct ExtS; struct PVal{int *value;}; struct OVal{pthread_t value;};"
         "long f(struct ExtS *e){return (long)((e)->value);}"),
        ("int fn_a(int); void ext_l(long *);"
         "void f(void *p, int *arr){"
         "long c3=0,c2=0,c1=0,u1=0,u2=0,u3=0,b1=0;"
         "c3 = c2 + 1; c2 = c1 + 1; c1 = (intptr_t)p;"
         "u1 = (unsigned long)(intptr_t)p; u2 = (unsigned char)(intptr_t)p;"
         "u3 = (unsigned int)(intptr_t)p;"
         "b1 = fn_a(arr[0]) + (arr)[(intptr_t)p];"
         "if(c3&&u1&&u2&&u3&&b1){}}"),
        ("void ext_l(long *); void f(void *p){"
         "long b2=0,b3=0,b4=0,b5=0,s1=0,s2=0,cw=0,*lp=0;"
         "b2 = (intptr_t)p != 0; b3 = (intptr_t)p == 0;"
         "b4 = (intptr_t)p > 4; b5 = (intptr_t)p < 4;"
         "s1 = (intptr_t)p << 1; s2 = (intptr_t)p >> 1;"
         "ext_l(&cw); cw = (intptr_t)p + 1; lp = (void *)(intptr_t)p;"
         "if(b2&&b3&&b4&&b5&&s1&&s2&&cw&&lp){}}"),
        ("void f1(void){} int ga=1;"
         "void f(void){int a=0,b=1; int x0,x1=1; int *qp=0,x2=1;"
         "short sh=2; signed sg=3; unsigned uo=3; double dv=1.0;"
         "if((void*)ga&&(void*)b&&(void*)x1&&(void*)x2&&(void*)sh&&(void*)sg&&"
         "(void*)uo&&(void*)dv&&(void*)(-a)&&(void*)(+a)&&(void*)1.5&&"
         "(void*)1I64&&(void*)07&&(void*)0Xdead&&(void*)123U&&(void*)0xdeadU&&"
         "x0&&qp){}}"),
        ("void f(size_t s, int *arr){int m32=3;"
         "(0,m32&~1U);{m32&~1U;}{{ }m32&~1U;} m32 = 1; m32 & ~1U;"
         "m32 = m32 & ~1U; s &\n= ~1U;"
         "if((s + arr[0] & ~1U)&&arr[m32&~1U]&&(s&~'a')&&(s&~(1+2))&&"
         "(s&~((1)+2))&&(s&~((int*)0))&&(s&~m32)&&(s&~1.0)){}}"),
        "void f(int x){int y=+&~x;if(y){}}",
        "#if defined(_WIN32) || defined(__linux__)\n#endif\nint g_pp_ok;\n",
        ("void ofn(int); void ofn2(int, int);"
         "void f(uint64_t u, size_t s, int b, uint64_t *p){"
         "uint64_t u2 = 1UL << b; uint64_t u3 = 16 << b;"
         "if (1 << b) { u2 += 1U << b; }"
         "if((1 <\n< 2)&&(b << 1)&&((size_t)1 << 1)&&(1.5 << 1)&&(1LL << 1)"
         "&&(1I64 << 1)&&u2&&u3){} b <<\n= 1; u +\n= 1 << b;"
         "{1 << b;}{{ }1 << b;}(0, 1 << b); ofn(1 << b);"
         "ofn2((int)(s + (1 << b)), 0);"
         "u -= 1u << b; u *= 1l << b; u ^= 1 << b; p[0] = 1 << b;}"),
        ("int (*ret_fp(int a))(int){if(a){} return 0;}"
         "void "
         "fn_"
         "012345678901234567890123456789012345678901234567890123456789012345("
         "void){}"
         "static void sfa(auto long *p); static void sfa(long *p){if(p)*p=0;}"
         "static void sf0_2(); static void sf0_2(int a, long *p){if(a&&p)*p=0;}"
         "void f(void *p){long c=(long)p, d=(long)p; sfa(&c); sf0_2(0, &d);}"),
        ("static void sf0(); static void sf0(long *p){if(p)*p=0;}"
         "static void sfc(const long *p); static void sfc(long *p){if(p)*p=0;}"
         "static void sfll(long long *p); static void sfll(long *p){if(p)*p=0;}"
         "void f(void *p){long c0=(long)p, c1=(long)p, c2=(long)p;"
         "sf0(&c0); sfc(&c1); sfll(&c2);}"),
        ("void proto_l(long a); void take_i(int);"
         "union NamedU { int ux; };"
         "struct MixFld { long long llf; long f; };"
         "void f(void (*fp)(long x), struct MixFld *mf, int *arr){"
         "union { int ux; } u = {0};"
         "int sz1 = (int)sizeof(arr[0] + 1 + 2 + 3 + 4);"
         "int sz2 = (sizeof(long long) == 8);"
         "mf->f = (long)\"s\"; take_i(\n#pragma x\n0);"
         "if(fp && u.ux && sz1 && sz2){}}"),
        ("void take_i(int); void f(void (*fp)(long x), int *arr, void *p){"
         "union { int ux; } u = {0};"
         "long a1 = arr[0], **pp = 0, ar[2] = {0}, v1 = (long)\"s\";"
         "long "
         "id_012345678901234567890123456789012345678901234567890123456789012345"
         " = (long)p;"
         "take_i(\n#pragma x\n0);"
         "if(fp && u.ux && a1 && v1 && pp && ar[0]){}}"),
        ("long f(int k, void *p){long *lp = 0;"
         "if (((long)\"s\")) {} switch (((long)\"s\")) { default: break; }"
         "if (1 + ((long)\"s\")) {} lp = (long)\"s\";"
         "if ((void *)lp && k && p) {} return (((long)\"s\")); }"),
        "(void *)1;\n"};
    static const char *const k_72_trim[] = {
        ("static void sf(long *p){if(p)*p=0;}"
         "struct S { long fld; };"
         "void f(struct S *sp, size_t s, int b, void *q){"
         "for (long a = (long)\"s\"; a; a++) { sf(&a); }"
         "sp->fld = (long)\"s\";"
         "if (sizeof(const volatile signed int) &&"
         " sizeof(unsigned long) == 8 &&"
         " (const volatile signed int)0 && (unsigned int long *)&s) {}"
         "s &= ~1U; q = (void *)0xdead; s = 1 << b;"
         "long tail_u = 1; if (tail_u) {} }"
         "static void sf(long *p);"
         "long g_t1 = (long)\"s\", g_t2 = 1;"
         "long const *g_lc; long unsigned g_lu;"),
        ("struct Ext { int y; };"
         "long g_eof = (long)\"s\"; int g_sz_e = (int)sizeof(&g_eof);"
         "long f(struct Ext *e, int x){ void *q = (void *)x;"
         "if (q) {} return (long)((e)->value); }"
         "struct Local { int value; };")};
    static const char *const k_72_mut[] = {
        /* 1-to-1 token mutations at token 0 (all valid ISO C89 pre-mutation) */
        "int __AMP0; long g_t0 = (long)\"s\";",
        "int __RP_AMP0(int); long g_u1 = (long)\"s\";",
        "int __CAST_AMP0(int, int); long g_u0 = (long)\"s\";",
        "int __LP0_CAST(long *s);", "int __VP0(int, int);",
        "int __CALL0(int a); long g_c0 = (long)\"s\";",
        "int __PAR_AMP0(int); long g_p0 = (long)\"s\";",
        "int __COM0(int, int); long g_z0 = (long)\"s\";",
        "int __GFIRST; long g_first = (long)\"s\";",
        ("int __SF0(int); static void sf(long *p){if(p)*p=0;}"
         "void f(void *q){long v=(long)q; sf(&v);}"),
        "int __AND0(int, int);", "int __SH0(int);", "int __PSH0(int, int);",
        "int __EQSH0(int);", "int __AEQSH0(int, int);", "int __TOPRET0(int);",
        "int (__ANONFN)(void) { return 2 << 2; }",
        "int __TOP_BR; void f(void){long v=(long)\"s\";if(v){}(void *)unk_g;}",
        "int __TOP_LB0; void f(void){long v=(long)\"s\";if(v){}}",
        /* Unindexed top-level `{ ... }` & printf/widen inside unindexed `{ }`
         */
        ("void __d(void); static void sf(long *p){if(p)*p=0;}"
         "int printf(const char *, ...);"
         "void f(void *q){long t=(long)q; sf(&t);}"
         "int __LB; long uv = (long)\"s\"; long *up = (long *)&uv;"
         "int r = (sf(&uv), printf(\"%ld\", uv)); int __RB;"),
        /* `0: ;`, `(typedef)`, `()&v`, `for` edge shapes */
        ("void f(void){ int a = 0; long v = (long)\"s\";"
         "int z = (0 + __COLON); int x = (int + __TD);"
         "int ec = (__EMPTY_CAST + v + 0);"
         "for (a = 0; a < 1; a += __NOSEMI_FOR) { if (v) {} }"
         "if (z && x && ec) {} }"),
        ("void f(void){ int a = 0; int __FOR_SEMI; long v = (long)\"s\";"
         "if (v) {} for (a = 0; a < 1; a++) a = __RP;"
         "for (a = 0; a < 1; a++) a = __NOSEMI_END; }"),
        ("void f(void){ int a = 0; long v = (long)\"s\";"
         "for (a = 0; a < 1; a += __NO_RP) { if (v) {} } }"),
        ("static void sf_eof(long *p){if(p)*p=0;}"
         "void f1(void *q){long v=(long)q; sf_eof(&v);}"
         "void f2(void){ sf_eof(0 + __NO_RP); }"),
        /* Separate variables for `;`, `{`, `}`, `[` in `find_direct_call_arg`
         */
        ("int fn_d(int, long *, int);"
         "void f(void){long "
         "v1=(long)\"s\",v2=(long)\"s\",v3=(long)\"s\",v4=(long)\"s\";"
         "int a = fn_d(1 + __SEMI, &v1, 0); int b = fn_d(1 + __LB_RAW, &v2, 0);"
         "int c = fn_d(1 + __RB_RAW, &v3, 0); int d = __LBRK_FN(0, &v4, 0);"
         "if(a&&b&&c&&d){}}"),
        /* `static void sm(...)`, `sf_num(&1)`, `struct S2 { long unsigned int
           }`, `const NamedX {`, `case ((long)"s")` */
        ("typedef long __L_ATTR;"
         "static void sm(const __L_ATTR *p){if(p)*p=0;}"
         "static void sf_num(long *p){if(p)*p=0;}"
         "void badv(const char *f, int __DOT2);"
         "void f(void *p){long vm=(long)p, vn=(long)p;"
         "long sh = (intptr_t)p <\n__SP_LT 4;"
         "int cs = (__CASE_KW + ((long)\"s\"));"
         "int cn = (__NUM_KW + ((long)\"s\"));"
         "int tp = (__TID_PRE + tid + 1); pthread_t tid = 0;"
         "long r_tid = (long)tid;"
         "sm(&vm); sf_num(&vn); sf_num(&__NUM1); badv(\"%ld\", 1L);"
         "if(sh && cs && cn && tp && r_tid){}}"),
        ("struct S2 { long unsigned int __RB_S2; };"
         "struct __CONST_KW { int cx; };"
         "void f(struct S2 *s2){"
         "long ok=1, __STAR_ONLY, v2=(long)\"s\";"
         "long ok2=1, __NUM123; long badp = 1 + __RP;"
         "s2->x = (long)\"s\"; if(ok&&v2&&ok2&&badp){}"
         "long v_ns = (long)\"s\"; if(v_ns){}"
         "long v_ns = 1, u_tail = 1 + __NOSEMI_END; }"),
        ("int f(int u_unk, size_t s){"
         "long r = (long)(u_unk->__NUM1);"
         "int c1 = (int)(void *)__COMMA_ONE;"
         "void *c2 = (void *)__ASSIGN_ONE;"
         "void *vp = (void *)__LB_RAW;"
         "if (r && c1 && c2 && vp && s) { return 1 << 2; }"
         "{ s = 1 << 2 + __NOSEMI_END; } return 0; }")};
    static const char *const k_fault_tus[] = {
        "void f(void *p) { long a = 1, b = (long)p; if (a + b) {} }\n",
        ("static void sf(long *p); static void sf(long *p) { if (p) *p = 0; }\n"
         "void f(void *q) { for (long v = (long)q; v; v = 0) sf(&v); }\n"),
        ("int printf(const char *, ...);\n"
         "void f(int b) { printf(\"%ld\", (size_t)b + 1); }\n"),
        ("typedef int MyTdF; int foo(int);\n"
         "void f(void *p) { long w = (long)p, v = (long)p; if (foo(0) & w) {}"
         " if (0) &v; do &v; while ((MyTdF)&v && (int)&v && 0); }\n"),
        ("size_t g_sz = 7;\n"
         "void f(size_t s) { s = (s & ~(1U)) & ~((uintptr_t)3) & ~5ULL & "
         "~g_sz; }\n"),
        ("int g_i = 1;\n"
         "void f(void) { void *a = (void *)0xdead, *b = (void *)(g_i); if (a "
         "&& b) {} }\n"),
        ("void *zmalloc(size_t n);\n"
         "uint64_t f(uint64_t u, int b) { size_t s = (1 << b) * sizeof(int) + "
         "((1 << b) * u);\n"
         "  void *p = zmalloc(1 << b); if (p && s) u += 1 << b; return 1 << b; "
         "}\n"),
        "struct B { int value; };\nlong f(struct B *b) { return "
        "(long)b->value; }\n",
        "sds fn_op(int);\nvoid f(void) { long x = (long)fn_op(1); if (x) {} "
        "}\n",
        "#define ALIGN_F(_a, p) ((long)p)\nint x;\n"};
    char cov_tu[3600];
    size_t ti;

    ASSERT(CDD_SNPRINTF(cov_tu, sizeof(cov_tu), "%s%s%s%s%s%s%s%s", k_c1, k_c1b,
                        k_c2, k_c3, k_c4, k_c4b, k_c5a, k_c5b) > 0);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(cov_tu), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out, "(unsigned long)b->value") != NULL);
    ASSERT(strstr(out, "(uintptr_t)b->pt_v") != NULL);
    ASSERT(strstr(out, "unsigned long ua_s = { 1 }; uintptr_t ub_s =") != NULL);
    ASSERT(strstr(out, "(void *)(uintptr_t)u32_v") != NULL);
    ASSERT(strstr(out, "(void *)(intptr_t)i32_v") != NULL);
    free(out);
    out = NULL;

    for (ti = 0; ti < sizeof(k_72_tiny) / sizeof(k_72_tiny[0]); ti++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_72_tiny[ti]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    for (ti = 0; ti < sizeof(k_72_trim) / sizeof(k_72_trim[0]); ti++) {
      size_t saved_sz;
      size_t tr;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_72_trim[ti]), &tree));
      saved_sz = tree->base_tokens->size;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      for (tr = 1; tr < saved_sz; tr++) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_72_trim[ti]), &tree));
        tree->base_tokens->size = saved_sz - tr;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        tree->base_tokens->size = saved_sz;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }

    for (ti = 0; ti < sizeof(k_72_mut) / sizeof(k_72_mut[0]); ti++) {
      size_t mi;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_72_mut[ti]), &tree));
      for (mi = 0; mi < tree->base_tokens->size; mi++) {
        cdd_token_t *bt = tree->base_tokens->tokens;
        cdd_token_t *mt = &bt[mi];
        if (mt->length == 6 && memcmp(mt->start, "__AMP0", 6) == 0 && mi == 1) {
          bt[0].kind = CDD_TOKEN_OTHER;
          bt[0].start = (const uint8_t *)"&";
          bt[0].length = 1;
          bt[1].start = (const uint8_t *)"g_t0";
          bt[1].length = 4;
        } else if (mt->length == 9 && memcmp(mt->start, "__RP_AMP0", 9) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_RPAREN;
          bt[0].start = (const uint8_t *)")";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_OTHER;
          bt[1].start = (const uint8_t *)"&";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_IDENTIFIER;
          bt[2].start = (const uint8_t *)"g_u1";
          bt[2].length = 4;
          bt[3].kind = CDD_TOKEN_SEMICOLON;
          bt[3].start = (const uint8_t *)";";
          bt[3].length = 1;
          bt[4].kind = CDD_TOKEN_SEMICOLON;
          bt[4].start = (const uint8_t *)";";
          bt[4].length = 1;
        } else if (mt->length == 11 &&
                   memcmp(mt->start, "__CAST_AMP0", 11) == 0 && mi == 1) {
          bt[0].kind = CDD_TOKEN_LPAREN;
          bt[0].start = (const uint8_t *)"(";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_KEYWORD_INT;
          bt[1].start = (const uint8_t *)"int";
          bt[1].length = 3;
          bt[2].kind = CDD_TOKEN_RPAREN;
          bt[2].start = (const uint8_t *)")";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_OTHER;
          bt[3].start = (const uint8_t *)"&";
          bt[3].length = 1;
          bt[4].kind = CDD_TOKEN_IDENTIFIER;
          bt[4].start = (const uint8_t *)"g_u0";
          bt[4].length = 4;
        } else if (mt->length == 10 &&
                   memcmp(mt->start, "__LP0_CAST", 10) == 0 && mi == 1) {
          bt[0].kind = CDD_TOKEN_LPAREN;
          bt[0].start = (const uint8_t *)"(";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_LPAREN;
          bt[1].start = (const uint8_t *)"(";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_IDENTIFIER;
          bt[2].start = (const uint8_t *)"long";
          bt[2].length = 4;
          bt[3].kind = CDD_TOKEN_RPAREN;
          bt[3].start = (const uint8_t *)")";
          bt[3].length = 1;
          bt[4].kind = CDD_TOKEN_STRING;
          bt[4].start = (const uint8_t *)"\"s\"";
          bt[4].length = 3;
          bt[5].kind = CDD_TOKEN_RPAREN;
          bt[5].start = (const uint8_t *)")";
          bt[5].length = 1;
        } else if (mt->length == 5 && memcmp(mt->start, "__VP0", 5) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_KEYWORD_INT;
          bt[0].start = (const uint8_t *)"int";
          bt[0].length = 3;
          bt[1].kind = CDD_TOKEN_IDENTIFIER;
          bt[1].start = (const uint8_t *)"void";
          bt[1].length = 4;
          bt[2].kind = CDD_TOKEN_STAR;
          bt[2].start = (const uint8_t *)"*";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_RPAREN;
          bt[3].start = (const uint8_t *)")";
          bt[3].length = 1;
          bt[4].kind = CDD_TOKEN_NUMBER;
          bt[4].start = (const uint8_t *)"0xdead";
          bt[4].length = 6;
          bt[5].kind = CDD_TOKEN_SEMICOLON;
          bt[5].start = (const uint8_t *)";";
          bt[5].length = 1;
          bt[6].kind = CDD_TOKEN_SEMICOLON;
          bt[6].start = (const uint8_t *)";";
          bt[6].length = 1;
        } else if (mt->length == 7 && memcmp(mt->start, "__CALL0", 7) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_IDENTIFIER;
          bt[0].start = (const uint8_t *)"fn";
          bt[0].length = 2;
          bt[1].kind = CDD_TOKEN_LPAREN;
          bt[1].start = (const uint8_t *)"(";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_OTHER;
          bt[2].start = (const uint8_t *)"&";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_IDENTIFIER;
          bt[3].start = (const uint8_t *)"g_c0";
          bt[3].length = 4;
          bt[4].kind = CDD_TOKEN_RPAREN;
          bt[4].start = (const uint8_t *)")";
          bt[4].length = 1;
        } else if (mt->length == 10 &&
                   memcmp(mt->start, "__PAR_AMP0", 10) == 0 && mi == 1) {
          bt[0].kind = CDD_TOKEN_LPAREN;
          bt[0].start = (const uint8_t *)"(";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_OTHER;
          bt[1].start = (const uint8_t *)"&";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_IDENTIFIER;
          bt[2].start = (const uint8_t *)"g_p0";
          bt[2].length = 4;
          bt[3].kind = CDD_TOKEN_RPAREN;
          bt[3].start = (const uint8_t *)")";
          bt[3].length = 1;
        } else if (mt->length == 6 && memcmp(mt->start, "__COM0", 6) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_NUMBER;
          bt[0].start = (const uint8_t *)"0";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_COMMA;
          bt[1].start = (const uint8_t *)",";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_OTHER;
          bt[2].start = (const uint8_t *)"&";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_IDENTIFIER;
          bt[3].start = (const uint8_t *)"g_z0";
          bt[3].length = 4;
          bt[4].kind = CDD_TOKEN_COMMA;
          bt[4].start = (const uint8_t *)",";
          bt[4].length = 1;
          bt[5].kind = CDD_TOKEN_NUMBER;
          bt[5].start = (const uint8_t *)"0";
          bt[5].length = 1;
        } else if (mt->length == 8 && memcmp(mt->start, "__GFIRST", 8) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_IDENTIFIER;
          bt[0].start = (const uint8_t *)"g_first";
          bt[0].length = 7;
          bt[1].kind = CDD_TOKEN_SEMICOLON;
          bt[1].start = (const uint8_t *)";";
          bt[1].length = 1;
        } else if (mt->length == 5 && memcmp(mt->start, "__SF0", 5) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_IDENTIFIER;
          bt[0].start = (const uint8_t *)"sf";
          bt[0].length = 2;
          bt[1].kind = CDD_TOKEN_LPAREN;
          bt[1].start = (const uint8_t *)"(";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_NUMBER;
          bt[2].start = (const uint8_t *)"0";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_RPAREN;
          bt[3].start = (const uint8_t *)")";
          bt[3].length = 1;
        } else if (mt->length == 6 && memcmp(mt->start, "__AND0", 6) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_IDENTIFIER;
          bt[0].start = (const uint8_t *)"a";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_OTHER;
          bt[1].start = (const uint8_t *)"&";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_TILDE;
          bt[2].start = (const uint8_t *)"~";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_NUMBER;
          bt[3].start = (const uint8_t *)"1U";
          bt[3].length = 2;
          bt[4].kind = CDD_TOKEN_SEMICOLON;
          bt[4].start = (const uint8_t *)";";
          bt[4].length = 1;
          bt[5].kind = CDD_TOKEN_SEMICOLON;
          bt[5].start = (const uint8_t *)";";
          bt[5].length = 1;
        } else if (mt->length == 5 && memcmp(mt->start, "__SH0", 5) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_NUMBER;
          bt[0].start = (const uint8_t *)"1";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_LT;
          bt[1].start = (const uint8_t *)"<";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_LT;
          bt[2].start = (const uint8_t *)"<";
          bt[2].length = 1;
          bt[2].leading_trivia = NULL;
          bt[3].kind = CDD_TOKEN_NUMBER;
          bt[3].start = (const uint8_t *)"2";
          bt[3].length = 1;
        } else if (mt->length == 6 && memcmp(mt->start, "__PSH0", 6) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_LPAREN;
          bt[0].start = (const uint8_t *)"(";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_NUMBER;
          bt[1].start = (const uint8_t *)"1";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_LT;
          bt[2].start = (const uint8_t *)"<";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_LT;
          bt[3].start = (const uint8_t *)"<";
          bt[3].length = 1;
          bt[3].leading_trivia = NULL;
          bt[4].kind = CDD_TOKEN_NUMBER;
          bt[4].start = (const uint8_t *)"2";
          bt[4].length = 1;
          bt[5].kind = CDD_TOKEN_RPAREN;
          bt[5].start = (const uint8_t *)")";
          bt[5].length = 1;
        } else if (mt->length == 7 && memcmp(mt->start, "__EQSH0", 7) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_ASSIGN;
          bt[0].start = (const uint8_t *)"=";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_NUMBER;
          bt[1].start = (const uint8_t *)"1";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_LT;
          bt[2].start = (const uint8_t *)"<";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_LT;
          bt[3].start = (const uint8_t *)"<";
          bt[3].length = 1;
          bt[3].leading_trivia = NULL;
          bt[4].kind = CDD_TOKEN_NUMBER;
          bt[4].start = (const uint8_t *)"2";
          bt[4].length = 1;
        } else if (mt->length == 8 && memcmp(mt->start, "__AEQSH0", 8) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_IDENTIFIER;
          bt[0].start = (const uint8_t *)"a";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_ASSIGN;
          bt[1].start = (const uint8_t *)"=";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_NUMBER;
          bt[2].start = (const uint8_t *)"1";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_LT;
          bt[3].start = (const uint8_t *)"<";
          bt[3].length = 1;
          bt[4].kind = CDD_TOKEN_LT;
          bt[4].start = (const uint8_t *)"<";
          bt[4].length = 1;
          bt[4].leading_trivia = NULL;
          bt[5].kind = CDD_TOKEN_NUMBER;
          bt[5].start = (const uint8_t *)"2";
          bt[5].length = 1;
        } else if (mt->length == 9 && memcmp(mt->start, "__TOPRET0", 9) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_KEYWORD_RETURN;
          bt[0].start = (const uint8_t *)"return";
          bt[0].length = 6;
          bt[1].kind = CDD_TOKEN_NUMBER;
          bt[1].start = (const uint8_t *)"1";
          bt[1].length = 1;
          bt[2].kind = CDD_TOKEN_LT;
          bt[2].start = (const uint8_t *)"<";
          bt[2].length = 1;
          bt[3].kind = CDD_TOKEN_LT;
          bt[3].start = (const uint8_t *)"<";
          bt[3].length = 1;
          bt[3].leading_trivia = NULL;
          bt[4].kind = CDD_TOKEN_NUMBER;
          bt[4].start = (const uint8_t *)"2";
          bt[4].length = 1;
        } else if (mt->length == 8 && memcmp(mt->start, "__ANONFN", 8) == 0) {
          mt->kind = CDD_TOKEN_NUMBER;
          mt->start = (const uint8_t *)"123";
          mt->length = 3;
        } else if (mt->length == 8 && memcmp(mt->start, "__TOP_BR", 8) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_SEMICOLON;
          bt[0].start = (const uint8_t *)";";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_RBRACE;
          bt[1].start = (const uint8_t *)"}";
          bt[1].length = 1;
        } else if (mt->length == 9 && memcmp(mt->start, "__TOP_LB0", 9) == 0 &&
                   mi == 1) {
          bt[0].kind = CDD_TOKEN_LBRACE;
          bt[0].start = (const uint8_t *)"{";
          bt[0].length = 1;
          bt[1].kind = CDD_TOKEN_RBRACE;
          bt[1].start = (const uint8_t *)"}";
          bt[1].length = 1;
        } else if (mt->length == 9 && memcmp(mt->start, "__TID_PRE", 9) == 0 &&
                   mi + 1 < tree->base_tokens->size) {
          bt[mi + 1].kind = CDD_TOKEN_IDENTIFIER;
          bt[mi + 1].start = (const uint8_t *)"pre_id";
          bt[mi + 1].length = 6;
        } else if (mt->length == 10 &&
                   memcmp(mt->start, "__CONST_KW", 10) == 0 && mi > 0) {
          bt[mi - 1].kind = CDD_TOKEN_IDENTIFIER;
          bt[mi - 1].start = (const uint8_t *)"const";
          bt[mi - 1].length = 5;
        } else if (mt->length == 8 && memcmp(mt->start, "__NUM_KW", 8) == 0 &&
                   mi + 1 < tree->base_tokens->size) {
          mt->kind = CDD_TOKEN_SEMICOLON;
          mt->start = (const uint8_t *)";";
          mt->length = 1;
          bt[mi + 1].kind = CDD_TOKEN_KEYWORD_INT;
          bt[mi + 1].start = (const uint8_t *)"int";
          bt[mi + 1].length = 3;
        } else if (mt->length == 9 && memcmp(mt->start, "__CASE_KW", 9) == 0 &&
                   mi + 1 < tree->base_tokens->size) {
          mt->kind = CDD_TOKEN_SEMICOLON;
          mt->start = (const uint8_t *)";";
          mt->length = 1;
          bt[mi + 1].kind = CDD_TOKEN_KEYWORD_CASE;
          bt[mi + 1].start = (const uint8_t *)"case";
          bt[mi + 1].length = 4;
        } else if (mt->length == 4 && memcmp(mt->start, "__LB", 4) == 0) {
          if (mi > 0 && bt[mi - 1].length == 3 &&
              memcmp(bt[mi - 1].start, "int", 3) == 0) {
            bt[mi - 1].kind = CDD_TOKEN_SEMICOLON;
            bt[mi - 1].start = (const uint8_t *)";";
            bt[mi - 1].length = 1;
          }
          mt->kind = CDD_TOKEN_LBRACE;
          mt->start = (const uint8_t *)"{";
          mt->length = 1;
        } else if (mt->length == 4 && memcmp(mt->start, "__RB", 4) == 0) {
          if (mi > 0 && bt[mi - 1].length == 3 &&
              memcmp(bt[mi - 1].start, "int", 3) == 0) {
            bt[mi - 1].kind = CDD_TOKEN_SEMICOLON;
            bt[mi - 1].start = (const uint8_t *)";";
            bt[mi - 1].length = 1;
          }
          mt->kind = CDD_TOKEN_RBRACE;
          mt->start = (const uint8_t *)"}";
          mt->length = 1;
        } else if (mt->length == 8 && memcmp(mt->start, "__LB_RAW", 8) == 0) {
          mt->kind = CDD_TOKEN_LBRACE;
          mt->start = (const uint8_t *)"{";
          mt->length = 1;
        } else if (mt->length == 8 && memcmp(mt->start, "__RB_RAW", 8) == 0) {
          mt->kind = CDD_TOKEN_RBRACE;
          mt->start = (const uint8_t *)"}";
          mt->length = 1;
        } else if (mt->length == 7 && memcmp(mt->start, "__RB_S2", 7) == 0 &&
                   mi + 2 < tree->base_tokens->size) {
          mt->kind = CDD_TOKEN_RBRACE;
          mt->start = (const uint8_t *)"}";
          mt->length = 1;
          bt[mi + 2].kind = CDD_TOKEN_SEMICOLON;
          bt[mi + 2].start = (const uint8_t *)";";
          bt[mi + 2].length = 1;
        } else if (mt->length == 9 && memcmp(mt->start, "__LBRK_FN", 9) == 0 &&
                   mi + 1 < tree->base_tokens->size) {
          bt[mi + 1].kind = CDD_TOKEN_LBRACKET;
          bt[mi + 1].start = (const uint8_t *)"[";
          bt[mi + 1].length = 1;
        } else if (mt->length == 8 && memcmp(mt->start, "__L_ATTR", 8) == 0 &&
                   mi > 0 && bt[mi - 1].length == 5 &&
                   memcmp(bt[mi - 1].start, "const", 5) == 0) {
          bt[mi - 1].start = (const uint8_t *)"long";
          bt[mi - 1].length = 4;
          mt->start = (const uint8_t *)"__attr";
          mt->length = 6;
        } else if (mt->length == 4 && memcmp(mt->start, "__RP", 4) == 0) {
          if (mi > 0 && bt[mi - 1].kind == CDD_TOKEN_ASSIGN) {
            bt[mi - 1].kind = CDD_TOKEN_RPAREN;
            bt[mi - 1].start = (const uint8_t *)")";
            bt[mi - 1].length = 1;
          }
          mt->kind = CDD_TOKEN_RPAREN;
          mt->start = (const uint8_t *)")";
          mt->length = 1;
        } else if (mt->length == 6 && memcmp(mt->start, "__SEMI", 6) == 0) {
          mt->kind = CDD_TOKEN_SEMICOLON;
          mt->start = (const uint8_t *)";";
          mt->length = 1;
        } else if (mt->length == 7 && memcmp(mt->start, "__COLON", 7) == 0 &&
                   mi >= 3) {
          /* `(0 + __COLON)` -> `; 0 : ;` */
          bt[mi - 3].kind = CDD_TOKEN_SEMICOLON;
          bt[mi - 3].start = (const uint8_t *)";";
          bt[mi - 3].length = 1;
          bt[mi - 1].kind = CDD_TOKEN_COLON;
          bt[mi - 1].start = (const uint8_t *)":";
          bt[mi - 1].length = 1;
          mt->kind = CDD_TOKEN_SEMICOLON;
          mt->start = (const uint8_t *)";";
          mt->length = 1;
          bt[mi + 1].kind = CDD_TOKEN_NUMBER;
          bt[mi + 1].start = (const uint8_t *)"0";
          bt[mi + 1].length = 1;
        } else if (mt->length == 4 && memcmp(mt->start, "__TD", 4) == 0 &&
                   mi >= 2) {
          bt[mi - 1].kind = CDD_TOKEN_IDENTIFIER;
          bt[mi - 1].start = (const uint8_t *)"typedef";
          bt[mi - 1].length = 7;
        } else if (mt->length == 12 &&
                   memcmp(mt->start, "__EMPTY_CAST", 12) == 0 &&
                   mi + 1 < tree->base_tokens->size) {
          mt->kind = CDD_TOKEN_RPAREN;
          mt->start = (const uint8_t *)")";
          mt->length = 1;
          bt[mi + 1].kind = CDD_TOKEN_OTHER;
          bt[mi + 1].start = (const uint8_t *)"&";
          bt[mi + 1].length = 1;
          bt[mi + 3].kind = CDD_TOKEN_LPAREN;
          bt[mi + 3].start = (const uint8_t *)"(";
          bt[mi + 3].length = 1;
        } else if (mt->length == 12 &&
                   memcmp(mt->start, "__NOSEMI_FOR", 12) == 0) {
          size_t fk_s = mi;
          while (fk_s > 0 && bt[fk_s].kind != CDD_TOKEN_LPAREN) {
            if (bt[fk_s].kind == CDD_TOKEN_SEMICOLON) {
              bt[fk_s].kind = CDD_TOKEN_PLUS;
              bt[fk_s].start = (const uint8_t *)"+";
              bt[fk_s].length = 1;
            }
            fk_s--;
          }
        } else if (mt->length == 10 &&
                   memcmp(mt->start, "__FOR_SEMI", 10) == 0 && mi > 0) {
          bt[mi - 1].kind = CDD_TOKEN_SEMICOLON;
          bt[mi - 1].start = (const uint8_t *)";";
          bt[mi - 1].length = 1;
          mt->start = (const uint8_t *)"for";
          mt->length = 3;
        } else if (mt->length == 12 &&
                   memcmp(mt->start, "__NOSEMI_END", 12) == 0 &&
                   mi + 1 < tree->base_tokens->size) {
          bt[mi + 1].kind = CDD_TOKEN_NUMBER;
          bt[mi + 1].start = (const uint8_t *)"0";
          bt[mi + 1].length = 1;
        } else if (mt->length == 7 && memcmp(mt->start, "__NO_RP", 7) == 0 &&
                   mi + 1 < tree->base_tokens->size) {
          bt[mi + 1].kind = CDD_TOKEN_NUMBER;
          bt[mi + 1].start = (const uint8_t *)"0";
          bt[mi + 1].length = 1;
        } else if (mt->length == 6 && memcmp(mt->start, "__DOT2", 6) == 0 &&
                   mi > 0) {
          bt[mi - 1].kind = CDD_TOKEN_DOT;
          bt[mi - 1].start = (const uint8_t *)".";
          bt[mi - 1].length = 1;
          mt->kind = CDD_TOKEN_DOT;
          mt->start = (const uint8_t *)".";
          mt->length = 1;
        } else if (mt->length == 11 &&
                   memcmp(mt->start, "__STAR_ONLY", 11) == 0) {
          mt->kind = CDD_TOKEN_STAR;
          mt->start = (const uint8_t *)"*";
          mt->length = 1;
        } else if (mt->length == 8 && memcmp(mt->start, "__NUM123", 8) == 0) {
          mt->kind = CDD_TOKEN_NUMBER;
          mt->start = (const uint8_t *)"123";
          mt->length = 3;
        } else if (mt->length == 6 && memcmp(mt->start, "__NUM1", 6) == 0) {
          mt->kind = CDD_TOKEN_NUMBER;
          mt->start = (const uint8_t *)"1";
          mt->length = 1;
        } else if (mt->length == 7 && memcmp(mt->start, "__SP_LT", 7) == 0) {
          mt->kind = CDD_TOKEN_LT;
          mt->start = (const uint8_t *)"<";
          mt->length = 1;
        } else if (mt->length == 11 &&
                   memcmp(mt->start, "__COMMA_ONE", 11) == 0) {
          mt->kind = CDD_TOKEN_COMMA;
          mt->start = (const uint8_t *)",";
          mt->length = 1;
        } else if (mt->length == 12 &&
                   memcmp(mt->start, "__ASSIGN_ONE", 12) == 0) {
          mt->kind = CDD_TOKEN_ASSIGN;
          mt->start = (const uint8_t *)"=";
          mt->length = 1;
        } else if (mt->length == 6 && memcmp(mt->start, "return", 6) == 0 &&
                   mi + 1 < tree->base_tokens->size && bt[mi + 1].length == 1 &&
                   bt[mi + 1].start[0] == '1') {
          mt->kind = CDD_TOKEN_IDENTIFIER;
          mt->start = (const uint8_t *)"retxxx";
          mt->length = 6;
        }
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

#ifdef CDD_BUILD_TESTS
    {
      int fk;
      size_t fti;
      for (fti = 0; fti < sizeof(k_fault_tus) / sizeof(k_fault_tus[0]); fti++) {
        for (fk = 1; fk <= 1800; fk++) {
          int rem = 0;
          cdd_c_error_t mrc;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_fault_tus[fti]), &tree));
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
              cdd_cst_parse(az_span_create_from_str(k_fault_tus[fti]), &tree));
          g_gnu_replace_fail = fk;
          mrc = cdd_transform_msvc(tree, &cfg);
          rem = g_gnu_replace_fail;
          g_gnu_replace_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (mrc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 60; fk++) {
          int rem = 0;
          cdd_c_error_t mrc;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_fault_tus[fti]), &tree));
          g_cdd_alloc_fail = fk;
          mrc = cdd_transform_msvc(tree, &cfg);
          rem = g_cdd_alloc_fail;
          g_cdd_alloc_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (mrc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (fk = 1; fk <= 60; fk++) {
          int rem = 0;
          cdd_c_error_t mrc;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_fault_tus[fti]), &tree));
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
              cdd_cst_parse(az_span_create_from_str(k_fault_tus[fti]), &tree));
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
  }

  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_MSVC_PORT_LLP64_CASTS_H */
