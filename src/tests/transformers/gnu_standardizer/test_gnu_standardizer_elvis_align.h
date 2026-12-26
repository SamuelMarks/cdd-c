/**
 * @file test_gnu_standardizer_elvis_align.h
 * @brief Unit tests for GNU standardizer statement-expression hoist, WS3 fault
 * sweeps, and suite registration.
 */

#ifndef TEST_CDD_TRANSFORM_GNU_STANDARDIZER_ELVIS_ALIGN_H
#define TEST_CDD_TRANSFORM_GNU_STANDARDIZER_ELVIS_ALIGN_H

/* clang-format off */
#include "transformers/gnu_standardizer/test_gnu_standardizer_watcom_magic.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Unit test for `IDENT({ ... })` disambiguation and GNU statement
 * expression `({ ... })` lowering across `#ifdef`, `else if`, `?:`, `&&`/`||`,
 * `while`, `switch`/`case`, `__typeof__`, and 64-bit types.
 *
 * @return Greatest test result.
 */
TEST test_gnu_stmt_expr_disambig_and_lowering(void) {
  cdd_transform_config_t cfg;
  char *out = NULL;
  cdd_c_error_t rc;
  const char *s1;
  const char *s2;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.msvc_ver = 1930;

  /* 3: IDENT({ ... }) macro/call brace argument disambiguation */
  s1 = "#define MAP(...) __VA_ARGS__\n"
       "#define DECODER(name, values) static char *name(int type) { "
       "struct {int v; char *s;} a[] = values; return a[0].s; }\n"
       "DECODER(et_type, MAP({{0,\"NONE\"},\n{1,\"REL\"}}))\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "MAP({{0,\"NONE\"},") != NULL);
  ASSERT(strstr(out, "__cdd_stmt_expr") == NULL);
  free(out);

  /* 4a: __typeof, __typeof__, and __extension__ ({ ... }) */
  s1 = "long f_ty(long a) {\n"
       "  __typeof(a) b = a;\n"
       "  __typeof__(a) c = __extension__ ({ __typeof__(b) t = b; t + 1; });\n"
       "  return c;\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, NULL, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "__typeof") == NULL);
  ASSERT(strstr(out, "__extension__") == NULL);
  ASSERT(strstr(out, "long b = a;") != NULL);
  free(out);

  /* 4b: #endif newline boundary, split #ifdef/#endif, and short-circuit && */
  s1 = "int add_ovf(long *p, int a, int b);\n"
       "int f_pp(int a, int x, int suppressint) {\n"
       "#if 1\n"
       "  a++;\n"
       "#endif\n"
       "  if (({ int y = a; y; })) a = 0;\n"
       "  if (x) {\n"
       "#ifdef NOTYET\n"
       "    goto alloc;\n"
       "  } else {\n"
       "  alloc:\n"
       "#endif\n"
       "    ({ suppressint++; 0; });\n"
       "  }\n";
  s2 = "#ifdef FOO\n"
       "  ({ suppressint++; 0; });\n"
       "#endif\n"
       "  {\n"
       "    long nplus = 0;\n"
       "    if (!add_ovf(&nplus, a, x) &&\n"
       "        !({ long c = nplus + 1; if (c > 9) c = 0; c; }))\n"
       "      return 1;\n"
       "  }\n"
       "  return suppressint;\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "#endifint") == NULL);
  ASSERT(strstr(out, "#endif{") == NULL);
  ASSERT(strstr(out, "long nplus") != NULL);
  ASSERT(strstr(out, "long nplus") < strstr(out, "nplus + 1"));
  free(out);

  /* 4c & 4d: Multiple stmt-exprs in one statement + else if (...) */
  s1 = "int fn(int v);\n"
       "int f_multi(int k) {\n"
       "  if (k == 0) k = 1;\n"
       "  else if (fn(({ int x = 1; x; }))) k = 2;\n"
       "  else if (fn(({ int z = 0; if (k) z = 3; z; }))) k = 4;\n";
  s2 = "  if ((!({ int a = 1; a; })) || ({ int b = 2; if (k) b = 0; b; }))\n"
       "    return ({ int c = 1; if (k) c = 2; c; }) +\n"
       "           ({ int d = 3; if (k) d = 4; d; });\n"
       "  return k;\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "_0int") == NULL);
  ASSERT(strstr(out, "| |") == NULL);
  ASSERT(strstr(out, "& &") == NULL);
  ASSERT(strstr(out, "k = 1;\n  else") != NULL ||
         strstr(out, "k = 1; else") != NULL);
  free(out);

  /* 4e & 4f: ?: ternary, while pure ({} & {continue;}) & impure, switch/case,
   * and 64-bit size_t / pointer return types */
  s1 = "typedef unsigned long size_t;\n"
       "int xfork(void); int vfork(void);\n"
       "size_t f_loops(int mmu, int c1, int c3, unsigned char *buf,\n"
       "               int pos, int sw) {\n"
       "  int pid = mmu ? xfork() : ({ int p = vfork(); p; });\n"
       "  while (c1 && ({ unsigned char x = buf[pos]; x == 32; }) &&\n"
       "         c3) { continue; }\n"
       "  while (c1 &&\n"
       "         ({ unsigned char y = buf[pos]; y == 9; })) {}\n";
  s2 = "  int inl = c1 ? xfork() : ({ int a = 0; if (c1) a = 7; a; });\n"
       "  while (c1 && ({ int r = 0; if (buf[pos]) r = 1; r; })) {\n"
       "    pos += inl;\n"
       "  }\n"
       "  switch (sw) {\n"
       "  case 1:\n"
       "    pid += ({ int q = pos + 1; if (q > 5) q = 5; q; });\n"
       "    break;\n"
       "  default:\n"
       "    break;\n"
       "  }\n"
       "  return ({ size_t sz = sizeof(size_t) + (size_t)pid;\n"
       "            if (sz == 0) sz = 1; sz; });\n"
       "}\n";
  rc = run_gnu_test_snippet(s1, s2, &cfg, &out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(out, "{ 0 }") == NULL);
  ASSERT(strstr(out, "__cdd_stmt_fn_") == NULL);
  ASSERT(strstr(out, "static case") == NULL);
  ASSERT(strstr(out, "for (;;)") != NULL);
  ASSERT(strstr(out, "size_t __cdd_stmt_expr_") != NULL);
  free(out);

  PASS();
}

/**
 * @brief Verifies Workstream 3 (`5.1`): GNU statement-expression `({ ... })`
 * preprocessor trivia preservation, `alloc:\n#endif\n\tINTOFF;` label null-
 * statement insertion (`alloc: ;` before `#endif`), block-top declaration
 * hoisting separated from in-place side-effect execution (including local
 * `struct`/`union`/`enum`/`typedef` types and aggregate initializer braces),
 * void-context `({ ... });` direct `{ ... }` lowering with zero
 * `__cdd_stmt_expr_N` variables and zero `(void)` discards, and unbraced
 * `if`/`else`/`while`/`do`/`for`/`case`/`default` wrapping.
 *
 * @return Greatest test result.
 */
TEST test_gnu_stmt_expr_preproc_label_hoist_and_void_ctx(void) {
  static const char *const k_parts[] = {
      "#define FN(b) b\n"
      "#define CALL6X(b) b\n"
      "int bump_int(int *p);\n"
      "void onint(void);\n"
      "static void noop_cb(void) {}\n"
      "static void (*raw_fp(int x))(void) {\n"
      "  int r = ({ int t = x; if (t) t++; t; });\n"
      "  if (r) {}\n"
      "  return noop_cb;\n"
      "}\n",
      "static int kandr_se(a)\n"
      "  int a;\n"
      "{\n"
      "  if (a)\n"
      "    return ({ int kv = a; while (0) {} kv; });\n"
      "  return 0;\n"
      "}\n"
      "static int f3c(int x) { return ({ int t = x; if (t) t++; t; }); }\n"
      "static int fn5ch(int x) { return ({ int t = x; if (t) t++; t; }); }\n"
      "static int fn6chr(int x) { return ({ int t = x; if (t) t++; t; }); }\n",
      "int dash_se_fn(int flag, int suppressint, int intpending) {\n"
      "  struct LocS { int v; };\n"
      "  union LocU { int u; };\n"
      "  enum LocE { LOC_E0 = 0 };\n"
      "  int acc = (raw_fp(flag) != 0) + kandr_se(flag) + f3c(flag) + "
      "fn5ch(flag) + fn6chr(flag);\n"
      "  FN({ suppressint = suppressint; });\n"
      "  CALL6X({ suppressint = suppressint; });\n"
      "  FN(({ int mc = 1; if (flag) mc = 2; mc; }));\n",
      "  /* 1. Void-context statement expressions: side-effect, call, pure "
      "const, pure ident, grouped (({...})); */\n"
      "  ({ int inc_v = suppressint; inc_v++; });\n"
      "  ({ int dec_v = suppressint; dec_v--; });\n"
      "  ({ int shl_v = suppressint; shl_v <<= 1; });\n"
      "  ({ int rel_le = suppressint; rel_le <= 1; });\n"
      "  ({ int rel_ge = suppressint; rel_ge >= 1; });\n"
      "  ({ int plus_v = suppressint; plus_v + 1; });\n"
      "  ({ int up_v = suppressint; up_v + +1; });\n",
      "  ({ 1 + (acc); });\n"
      "  ({ suppressint = suppressint; });\n"
      "  ({ bump_int(&suppressint); });\n"
      "  ({ (bump_int(&suppressint)); });\n"
      "  ({ bump_int(&suppressint) + acc; });\n"
      "  ({ int a2[2] = { 1, 2 }; (a2[0] + 1); });\n"
      "  (({ bump_int(&suppressint); }));\n",
      "  ({ if (--suppressint == 0 && intpending) onint(); });\n"
      "  ({ suppressint++; 0; });\n"
      "  ({ int vtmp = suppressint + 1; vtmp; });\n"
      "  acc += (int)sizeof({ int szv = 1; if (flag) szv = 2; szv; });\n"
      "  /*t1*/ /*t2*/ acc += ( /*in*/ { int spv = 1; while (0) {} spv; } );\n",
      "  if ((__extension__ flag)) ({ suppressint++; });\n"
      "  while (0) ({ suppressint++; });\n"
      "  for (; 0;) ({ suppressint++; });\n"
      "  acc += flag ? ({ int ident11char = 1; ident11char; }) : 0;\n",
      "  if ((flag > 0)) { acc += ({ int b1 = 1; if (flag) b1 = 2; b1; }); }\n"
      "  while (0) { acc += ({ int b2 = 1; if (flag) b2 = 2; b2; }); }\n"
      "  for (; 0;) { acc += ({ int b3 = 1; if (flag) b3 = 2; b3; }); }\n",
      "  /* 2. `alloc:\\n#endif\\n\\tINTOFF;` & value-context after `#endif` "
      "*/\n"
      "#ifdef HAVE_GLOB\n"
      "  if (flag > 10) {\n"
      "    goto alloc;\n"
      "  }\n"
      "alloc: __extension__\n"
      "#endif\n"
      "  (__extension__ ({ suppressint++; }));\n"
      "alloc3:\n"
      "#pragma pack()\n"
      "  ({ int z0 = flag; if (z0 < 0) z0 = 0; z0; }) + "
      "({ int z1 = 1; if (flag) z1 = 2; z1; });\n",
      "#if ({ if (1) {} 0; })\n"
      "  acc++;\n"
      "#endif\n"
      "#ifdef SPLIT_GLOB\n"
      "  if (flag > 20) {\n"
      "    acc += ({ while (0) {} 1; });\n"
      "#else\n"
      "  if (flag > 30) {\n"
      "alloc2:\n"
      "#endif\n"
      "    acc += ({ int z = flag; if (z < 0) z = 0; z; });\n"
      "  }\n",
      "  /* 3. Unbraced `do`, `if`, `else`, `while`, `for`, `switch` & "
      "aggregate/compound-literal init `{ ({ ... }) }` + local types */\n"
      "  do acc += ({ int dv = 1; if (flag) dv = 2; dv; }); while (0);\n"
      "  do ({ suppressint++; }); while (0);\n"
      "  { struct LocS cl = (struct LocS){ ({ int cv = 5; if (flag) cv = 6; "
      "cv; }) };\n"
      "    acc += cl.v + (int)sizeof(struct LocS){ ({ int sv = 1; if (flag) "
      "sv = 2; sv; }) }; }\n"
      "  { int m2[2][2] = { { 1, 2 }, { ({ int iv = 3; if (flag) iv = 4; iv; "
      "}), 5 } };\n"
      "    acc += m2[1][0]; }\n",
      "  switch (flag) {\n"
      "  case 1:\n"
      "    { struct LocS ls = ({ struct LocS t; t.v = 7; if (flag) t.v = 8; t; "
      "});\n"
      "      struct LocS *lsp = ({ struct LocS *tp = &ls; if (flag) tp = &ls; "
      "tp; });\n"
      "      union LocU lu = ({ union LocU u; u.u = 2; if (flag) u.u = 3; u; "
      "});\n"
      "      enum LocE le = ({ enum LocE e = LOC_E0; if (flag) e = LOC_E0; e; "
      "});\n"
      "      acc += ls.v + lsp->v + lu.u + (int)le; }\n"
      "    break;\n",
      "  default:\n"
      "    if (flag < 0)\n"
      "      acc += ({ int sub = 1; if (intpending) sub = 2; sub; })\n"
      "#ifdef TRAIL_PP\n"
      "      + 1;\n"
      "#else\n"
      "      + 2;\n"
      "#endif\n"
      "    break;\n"
      "  }\n"
      "  return acc + suppressint;\n"
      "}\n"};
  char src[8192];
  size_t i;
  size_t w = 0;
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  for (i = 0; i < sizeof(k_parts) / sizeof(k_parts[0]); i++) {
    size_t l = strlen(k_parts[i]);
    memcpy(src + w, k_parts[i], l);
    w += l;
  }
  src[w] = '\0';

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  cfg.target_c89 = 1;

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

  /* Label before `#endif` received `;` and `#endif` was not wrapped inside `{}`
   */
  ASSERT(strstr(out, "alloc: ;") != NULL);
  ASSERT(strstr(out, "alloc2: ;\n#endif") != NULL);
  /* Void-context lowered directly to `{ ... }` with zero `(void)` discards */
  ASSERT(strstr(out, "(void)0") == NULL);
  ASSERT(strstr(out, "(void)__cdd") == NULL);
  ASSERT(strstr(out, "(void)(") == NULL);
  ASSERT(strstr(out, "if (vtmp) {}") != NULL);
  /* Unbraced `do` body wrapped in `do { ... } while (0);` */
  ASSERT(strstr(out, "do { ") != NULL);
  /* `struct LocS __cdd_stmt_expr_` hoisted after `struct LocS { int v; };` */
  ASSERT(strstr(out, "struct LocS { int v; };") <
         strstr(out, "struct LocS __cdd_stmt_expr_"));
  /* Verify `inc_v++` and `shl_v <<= 1` stay standalone while `rel_le <= 1`
     wraps in `if (rel_le <= 1) {}` */
  ASSERT(strstr(out, "inc_v++;") != NULL);
  ASSERT(strstr(out, "shl_v <<= 1;") != NULL);
  ASSERT(strstr(out, "if (rel_le <= 1) {}") != NULL);
  free(out);

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    const char *pp_mini = "int f_pp_oom(int a) {\n"
                          "alloc_oom:\n"
                          "#pragma pack()\n"
                          "  a = ({ int b = a; while (0) {} b; }) + 1;\n"
                          "  return a;\n"
                          "}\n";
    for (fk = 1; fk <= 25; fk++) {
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(pp_mini), &tree));
      g_gnu_alloc_fail = fk;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_gnu_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));

      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(pp_mini), &tree));
      g_gnu_bld_fail = fk;
      g_cdd_last_alloc_err = cdd_transform_gnu(tree, &cfg);
      g_gnu_bld_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    }
    for (fk = 1; fk <= 450; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      g_gnu_malloc_fail = fk;
      frc = cdd_transform_gnu(tree, &cfg);
      rem = g_gnu_malloc_fail;
      g_gnu_malloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 700; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      frc = cdd_transform_gnu(tree, &cfg);
      rem = g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 450; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      g_gnu_replace_fail = fk;
      frc = cdd_transform_gnu(tree, &cfg);
      rem = g_gnu_replace_fail;
      g_gnu_replace_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 250; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      g_gnu_find_fail = fk;
      frc = cdd_transform_gnu(tree, &cfg);
      rem = g_gnu_find_fail;
      g_gnu_find_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
    for (fk = 1; fk <= 350; fk++) {
      cdd_c_error_t frc;
      int rem = 0;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(src), &tree));
      g_gnu_bld_fail = fk;
      frc = cdd_transform_gnu(tree, &cfg);
      rem = g_gnu_bld_fail;
      g_gnu_bld_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
#endif
  PASS();
}

#ifdef CDD_BUILD_TESTS
/**
 * @brief Sweeps all five fault-injection counters (`g_cdd_step_fail`,
 * `g_cdd_alloc_fail`, `g_gnu_malloc_fail`, `g_gnu_replace_fail`,
 * `g_gnu_find_fail`) directly against a GNU standardizer sub-pass function.
 *
 * @param[in] pass_fn Target sub-pass (`gnu_standardize_*_ctx`).
 * @param[in] src Micro-TU C source snippet.
 * @param[in] cfg Transform configuration.
 * @param[in] with_sem Non-zero to populate `gctx.sem_env` before `pass_fn`.
 * @return CDD_C_SUCCESS or error code if setup/teardown fails.
 */
static NO_DISCARD cdd_c_error_t ws3_sweep_gnu_pass_faults(
    cdd_c_error_t (*pass_fn)(cdd_cst_tree_t *, struct gnu_standardizer_ctx_t *),
    const char *src, const cdd_transform_config_t *cfg, int with_sem) {
  int mode;
  for (mode = 0; mode < 5; mode++) {
    int max_k = (mode == 0) ? 1400 : 120;
    int fk;
    for (fk = 1; fk <= max_k; fk++) {
      cdd_cst_tree_t *tree = NULL;
      struct gnu_standardizer_ctx_t gctx;
      cdd_c_error_t rc;
      cdd_c_error_t frc;
      int rem = 0;

      rc = cdd_cst_parse(az_span_create_from_str(src), &tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = cfg;
      gctx.tree = tree;
      if (with_sem == 2) {
        gctx.used_int128 = 1;
      } else if (with_sem) {
        rc = cdd_cst_build_semantic_info_ex(
            tree, cfg->include_dirs, cfg->num_include_dirs, &gctx.sem_env);
        if (rc != CDD_C_SUCCESS) {
          cdd_c_error_t fr = cdd_cst_tree_free(tree);
          return (fr != CDD_C_SUCCESS) ? fr : rc;
        }
      }

      if (mode == 0)
        CDD_STEP_FAIL_BEGIN(fk);
      else if (mode == 1)
        g_cdd_alloc_fail = fk;
      else if (mode == 2)
        g_gnu_malloc_fail = fk;
      else if (mode == 3)
        g_gnu_replace_fail = fk;
      else
        g_gnu_find_fail = fk;

      frc = pass_fn(tree, &gctx);

      if (mode == 0) {
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
      } else if (mode == 1) {
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
      } else if (mode == 2) {
        rem = g_gnu_malloc_fail;
        g_gnu_malloc_fail = 0;
      } else if (mode == 3) {
        rem = g_gnu_replace_fail;
        g_gnu_replace_fail = 0;
      } else {
        rem = g_gnu_find_fail;
        g_gnu_find_fail = 0;
      }

      if (gctx.sem_env) {
        rc = cdd_cst_scope_env_free(gctx.sem_env);
        if (rc != CDD_C_SUCCESS) {
          cdd_c_error_t fr = cdd_cst_tree_free(tree);
          return (fr != CDD_C_SUCCESS) ? fr : rc;
        }
      }
      rc = cdd_cst_tree_free(tree);
      if (rc != CDD_C_SUCCESS)
        return rc;
      if (frc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
  return CDD_C_SUCCESS;
}
#endif

/**
 * @brief Exhaustive Workstream 3 branch and fault-injection completion test for
 * `gnu_standardizer_builtins.c`, `gnu_standardizer_expr.c`, and
 * `gnu_standardizer_types.c`.
 *
 * @return Greatest test result.
 */
TEST test_gnu_ws3_builtins_expr_and_types_branch_completion(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  const char *inc_dirs[3];
  char *out = NULL;
  FILE *fh = NULL;
  size_t pi;

  /* 1. `gnu_standardizer_expr.c` operator boundaries, array decay, `void const
   * *` token scan, and `expr_fallback_ptr_operand_type` */
  {
    static const char k_ex1[] = "struct SEx { void *vp; };\n"
                                "int f_ex_ops(void *vp, int mask) {\n"
                                "  char buf[8];\n"
                                "  int arr[2];\n"
                                "  char ch = 0;\n"
                                "  struct SEx sx;\n"
                                "  long d1 = (vp - buf) + (buf - vp);\n"
                                "  void *p1 = (void *)(UNK_EX + 1) + 2;\n"
                                "  void *p2 = 2 + (void *)(UNK_EX + 1);\n"
                                "  void *p3 = malloc(1) + 2;\n"
                                "  void *p4 = 2 + malloc(1);\n"
                                "  int u1 = unk_ex_fn(1) + 2;\n";
    static const char k_ex2[] =
        "  void *p5 = UNK_EX + vp;\n"
        "  long b1 = (mask ? vp - vp : vp - vp) + (vp - vp ? 1 : 0);\n"
        "  long b2 = (mask | vp - vp) + (vp - vp | mask);\n"
        "  long b3 = (mask ^ vp - vp) + (vp - vp ^ mask);\n"
        "  int b4 = (mask && vp - vp) + (vp - vp && mask);\n"
        "  int b5 = (mask || vp - vp) + (vp - vp || mask);\n"
        "  long b6 = (mask & vp - vp) + (1 & vp - vp) + (p5 != 0);\n";
    static const char k_ex3[] =
        "  long b7 = ((1) & vp - vp) + (arr[0] & vp - vp);\n"
        "  long b8 = (vp - vp & mask) + ((long)(vp + 1 & 3));\n"
        "  long b9 = ((long)(vp + (1) & 3)) + ((long)(vp + arr[0] & 3));\n"
        "  void *u_amp = (void *)(&sx.vp + 1) - &ch;\n"
        "  void *u_rhs_amp = vp + *&mask;\n"
        "  return (int)(d1 + b1 + b2 + b3 + b4 + b5 + b6 + b7 + b8 + b9 + u1 +"
        " (p1 != p2) + (p3 != p4) + (u_amp != u_rhs_amp));\n}\n";
    static const char k_ex_vcp[] =
        "int f_vcp_only(int x) { return ((void const *)0 + x) != 0; }\n";
    char ex_tu[2048];
    CDD_SNPRINTF(ex_tu, sizeof(ex_tu), "%s%s%s", k_ex1, k_ex2, k_ex3);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ex_tu), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_ex_vcp), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("void x"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    {
      struct gnu_standardizer_ctx_t gctx;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str(
                  "int f(int x) { void *p = (void *)(x + 1) + 2; void *q = "
                  "2 + malloc(1); int u = unk_fn(1) + 2; return (p != q) + u; "
                  "}\n"),
              &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      gctx.tree = tree;
      gctx.used_int128 = 1;
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_expr_ctx(tree, &gctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

#ifdef CDD_BUILD_TESTS
    ASSERT_EQ(CDD_C_SUCCESS,
              ws3_sweep_gnu_pass_faults(
                  gnu_standardize_expr_ctx,
                  "int f(void *vp) { void *a = (UnkPtrT *)1 + 2; void *b = "
                  "2 + (UnkPtrT *)1; void *c = malloc(+) + 1; void *d = 1 + "
                  "malloc(+); return (a != b) + (c != d) + (vp != 0); }\n",
                  &cfg, 1));
#endif
  }

  /* 2. `gnu_standardizer_builtins.c` `#define unreachable` & AWM `#if` guards
   */
  {
    static const char k_bi1[] =
        "#define /* padding comment to exceed twenty eight bytes */\n"
        "#define has_arg_unr(x) __builtin_unreachable()\n"
        "#define u_par( ) ( __builtin_unreachable() ) \t\r\n"
        "#define not_unr_body() (1 + 2 + 3 + 4 + 5 + 6 + 7)\n"
        "#define st_unr_plain __builtin_unreachable\n"
        "#if defined(__clang__)\n"
        "#define cl_unr __builtin_unreachable\n"
        "#else\n"
        "#define cl_unr abort\n"
        "#endif\n";
    static const char k_bi2[] = "#if defined(__GNUC__) && !defined(_MSC_VER)\n"
                                "#define msc_unr __builtin_unreachable\n"
                                "#else\n"
                                "#define msc_unr abort\n"
                                "#endif\n"
                                "#ifdef OTHER_UNR_G\n"
                                "#define oth_unr __builtin_unreachable\n"
                                "#else\n"
                                "#define oth_unr abort\n"
                                "#endif\n"
                                "#ifdef G\n#endif\n"
                                "#if defined(_MSC_VER)\n#endif\n"
                                "#if defined(__ELF__)\n#endif\n"
                                "#if defined(__SIZEOF_INT128__)\n#endif\n"
                                "#if !defined(__GNUC__)\n#endif\n"
                                "#if defined(PLAIN_G)\n#endif\n";
    static const char k_bi3[] =
        "#ifdef __GNUC__\nint f_id(unsigned x){return __builtin_ffs(x);}\n"
        "#endif\n"
        "#if /* __GNUC__ */\n#endif\n"
        "#if defined(__GNUC__) \\\n && 1\n#endif\n"
        "#  if\tdefined(__GNUC__) // line cmt\n"
        "#ifdef IN_A\n#endif\n#ifndef IN_B\n#endif\n"
        "int b_w1(unsigned x) { return __builtin_ffs(x); }\n"
        "#elif\tdefined(__clang__) /* blk */\n"
        "int b_w2(unsigned x) { return __builtin_ctz(x); }\n"
        "#else\nint b_w3(unsigned x) { return (int)x; }\n#endif\n";
    static const char k_bi4[] =
        "#if defined(__GNUC__)\nint bm(unsigned x){return __builtin_ffs(x);}\n"
        "#elif defined(_MSC_VER)\nint bm(unsigned x){return 0;}\n#endif\n"
        "#if defined(__GNUC__)\n#define IN_D 1\n#endif\n"
        "#if defined(__GNUC__)\n#include <stdio.h>\n#endif\n"
        "#if defined(__GNUC__)\nvoid fa1(void){asm(\"\");}\n#endif\n"
        "#if defined(__GNUC__)\nvoid fa2(void){__asm(\"\");}\n#endif\n"
        "#if defined(__GNUC__)\nvoid fa3(void){__asm__(\"\");}\n#endif\n"
        "#if defined(__GNUC__)\nvoid fu1(void){__builtin_ia32_pause();}\n"
        "#endif\n";
    static const char k_bi4b[] =
        "#define empty_long_unr_body_padding     \n"
        "#define empty_parens_unr_padding ()\n"
        "#define unclosed_body_unr_pad (__builtin_unreachable\n"
        "#define len21_not_unreachable 123456789012345678901\n"
        "#define len23_not_unreachable 12345678901234567890123\n";
    static const char k_bi4c[] =
        "#if defined(__GNUC__)\n#define no_el_unr __builtin_unreachable\n"
        "#endif\n"
        "#if defined(__GNUC__) /"
        "/ /"
        "* both\n"
        "#ifdef IN_G2\n#else\n#endif\n"
        "short f5(int x){int bar12=1,bar1234=2,not_builtin_id=3;"
        "return (short)(__builtin_ffs(x)+bar12+bar1234+not_builtin_id);}\n"
        "#elif defined(OTHER_C_WS3)\nint f6(void){return 0;}\n#endif\n";
    char long_if[430];
    char bi_tu[3200];
    size_t li;
    CDD_SNPRINTF(long_if, sizeof(long_if), "#if defined(__GNUC__) /* ");
    for (li = strlen(long_if); li < 395; li++)
      long_if[li] = 'x';
    CDD_SNPRINTF(long_if + 395, sizeof(long_if) - 395, " */\n#endif\n");
    CDD_SNPRINTF(bi_tu, sizeof(bi_tu), "%s%s%s%s%s%s%s", k_bi1, k_bi2, k_bi3,
                 k_bi4, k_bi4b, k_bi4c, long_if);

    for (pi = 0; pi < 4; pi++) {
      memset(&cfg, 0, sizeof(cfg));
      if (pi == 0) {
        cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
        cfg.with_auto_win_msvc = 1;
      } else if (pi == 1) {
        cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
        cfg.with_auto_win_msvc = 0;
      } else if (pi == 2) {
        cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
        cfg.with_auto_win_msvc = 1;
      } else {
        cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
        cfg.with_auto_win_msvc = 0;
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(bi_tu), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins_ctx(tree, NULL));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(bi_tu), &tree));
      {
        struct gnu_standardizer_ctx_t gctx;
        memset(&gctx, 0, sizeof(gctx));
        gctx.config = &cfg;
        gctx.tree = tree;
        ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins_ctx(tree, &gctx));
      }
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    {
      static const char *const k_bi_edges[] = {
          "#define tok0_unr __builtin_unreachable",
          "int pre_unr;\n#define eof_unr __builtin_unreachable",
          "#define eof_long_unreachable_macro_nm",
          "#define unclosed_long_unreachable_mac(",
          "#\tif defined(__GNUC__)\nint ft(unsigned x){return "
          "__builtin_ffs(x);}\n#endif\n",
          "#if defined(__GNUC__)\nint funcl(unsigned x){return "
          "__builtin_ffs(x);}\n"};
      size_t bi_e;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.with_auto_win_msvc = 1;
      for (bi_e = 0; bi_e < sizeof(k_bi_edges) / sizeof(k_bi_edges[0]);
           bi_e++) {
        struct gnu_standardizer_ctx_t gctx;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_bi_edges[bi_e]), &tree));
        memset(&gctx, 0, sizeof(gctx));
        gctx.config = &cfg;
        gctx.tree = tree;
        ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_builtins_ctx(tree, &gctx));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }

#ifdef CDD_BUILD_TESTS
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.with_auto_win_msvc = 1;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        ws3_sweep_gnu_pass_faults(
            gnu_standardize_builtins_ctx,
            "#if defined(__GNUC__)\n#define r_unr __builtin_unreachable\n"
            "#else\n#define r_unr abort\n#endif\n"
            "#if defined(__GNUC__)\nint fb(unsigned x){return "
            "__builtin_ffs(x);}\n#endif\n"
            "#if defined(__GNUC__)\nvoid fu(void){__builtin_ia32_pause();}\n"
            "#endif\n",
            &cfg, 0));
#endif
  }

  /* 3. `gnu_standardizer_types.c` exhaustive header noreturns, callers, weak,
   * alias, ifunc, vector_size, sizeof anon, define keywords, restrict & faults
   */
  {
    static const char k_nh1a[] = "void\nh_first_l0(void) __dead2;\n"
                                 "#define HDR_LINE0_M 1\n"
                                 "\t#define HDR_TAB_M 1\n"
                                 "void h0_dead(void) __dead2;\n"
                                 "int h_int_nr(int c) __dead2;\n"
                                 "char h_ch_nr(int c) __dead2;\n"
                                 "int h_kr_nr(p) void *p __dead2 {}\n";
    static const char k_nh1b[] =
        "int h_var_no_fn _Noreturn;\n"
        "void h_def_nr(void) _Noreturn { }\n"
        "void h_blk(void) { } void h_af_rb(void) _Noreturn;\n"
        "extern \"C\" { void h_af_lb(void) _Noreturn; }\n"
        "  #define HDR_PP_M 1\n"
        "void h_af_pp(void) _Noreturn;\n"
        "void *h_ptr_nr(int *p) /* * void */ __attribute__((noreturn));\n"
        "typedef void (*h_td_nr)(void) __attribute__((noreturn));\n";
    static const char k_nh2[] =
        "void __declspec(noreturn) h_ds_nr(int);\n"
        "void h_att1(int) __attribute((noreturn));\n"
        "void _Noreturn h_vp_semi(void);\n"
        "void _Noreturn h_vp_sp(void) ;\n"
        "void hdr_len13_fn_(int) _Noreturn;\n"
        "void hdr_len11_f(int) _Noreturn;\n"
        "void hdr_len10_(int) _Noreturn;\n"
        "LZMA_API(void *) *h_lz_vp(int) __attribute__((noreturn));\n"
        "LZMA_API(_void, void_, avoid, void2, const void) h_lz_cv(int) "
        "_Noreturn;\n"
        "/"
        "* trailing noreturn without semi";
    static const char k_ty1[] =
        "#include <missing_angle_ws3.h>\n"
        "#include \"unterm_hdr_ws3\n"
        "#include \"ws3_gnu_nr2.h\"\n"
        "struct PairWS3 { int a; int b; };\n"
        "union U_ws3 { int u; long l; };\n"
        "enum E_ws3 { E_WS3_A = 0 };\n"
        "typedef struct PairWS3 PairTD;\n"
        "typedef union U_ws3 UnionTD;\n"
        "typedef int ArrTD[4];\n"
        "typedef void (*tu_nr_td)(void) _Noreturn;\n"
        "typedef void (*tu_at_td)(void) __attribute__((noreturn));\n"
        "_Noreturn void tu_lead_nr(void);\n"
        "void tu_post_nr(void) _Noreturn;\n"
        "int nr_nv_die(int c) __attribute__((noreturn));\n";
    static const char k_ty2a[] =
        "void f_ds_w(int) __declspec(noreturn) _Noreturn;\n"
        "void f_al_w(int) __aligned(8) _Noreturn;\n"
        "LZMA_API(void) eleven_name(int) __attribute__((noreturn));\n"
        "LZMA_API(void) ten_fn_nam(int) __attribute__((noreturn));\n"
        "LZMA_API(void) nine_name(int) __attribute__((noreturn));\n"
        "LZMA_API(void *) f_wptr(int) __attribute__((noreturn));\n"
        "LZMA_API(int) *f_wstar(int) __attribute__((noreturn));\n";
    static const char k_ty2b[] =
        "int nr_nv_die(int c) _Noreturn;\n"
        "static __inline __declspec(noinline) struct PairWS3 agg_caller(int c)"
        " {\n"
        "  if (c == 1) nr_nv_die((c + 1)); else h0_dead();\n"
        "  { h0_dead(); }\n}\n"
        "int\n#ifdef CALLER_RET_PP\n#endif\ncaller_pp_ret(int c) {\n"
        "  if (c == 1) __attribute__((alloc_size(1))) nr_nv_die(c);\n"
        "  { nr_nv_die(0) + 1; }\n"
        "#ifdef B_PP1\n#endif\n  nr_nv_die(0);\n#ifdef B_PP2\n#endif\n}\n";
    static const char k_ty3[] =
        "extern inline __inline__ __forceinline STATIC union U_ws3 *u_caller("
        "int c) {\n"
        "  switch (c) {\n"
        "  case 1: h0_dead();\n"
        "  case 2: { h0_dead(); return 0; }\n"
        "  case 3: { h0_dead(); __assume(0); }\n"
        "  case 4: { h0_dead(); c++; break; }\n"
        "  default: h0_dead();\n"
        "  }\n"
        "  c = (h0_dead(), 0);\n"
        "  { { h0_dead(); } h0_dead(); }\n"
        "}\n"
        "imp_int_caller(int c) { if (c) h0_dead(); return 0; }\n";
    static const char k_ty4a[] =
        "void wk_in_tu(void) __attribute__((weak));\n"
        "void wk_in_tu(void) {}\n"
        "void wk_twice(void) __attribute__((weak));\n"
        "void wk_twice(void);\n"
        "void opt_w1(void) __attribute__((weak));\n"
        "void opt_w2(void) __attribute__((weak));\n"
        "static void tgt_impl(int x) { if (x) return; }\n"
        "void plain_al(int x) __attribute__((noinline, "
        "alias(\"tgt_impl\")));\n";
    static const char k_ty4a2[] =
        "extern int g_ext_wk __attribute__((weak));\n"
        "unsigned long *g_ptr_wk __attribute__((weak)) = 0;\n"
        "int __attribute__((weak)) *g_mid_wk = 0;\n"
        "int __attribute__((alloc_size(1))) g_al_wk __attribute__((weak)) = 1;"
        "\nint g_arr_wk[2] __attribute__((weak));\n";
    static const char k_ty4b[] =
        "void wk_at2(void) __attribute__((noinline)) {}\n"
        "void wk_at2(void) __attribute__((weak));\n"
        "void wk_fp(int (*cb)(int)) __attribute__((weak));\n"
        "void wk_fp(int (*cb)(int)) { if (cb) return; }\n"
        "int __attribute__((alloc_size(1))) __attribute__((weak)) wk_wiped("
        "int x) { return x; }\n"
        "int __attribute__((weak)) wk_pp_fn(int x\n#ifdef WK_PP_G\n#endif\n)"
        " { return x; }\n"
        "static int __attribute__((weak)) wk_st_fn(int x) { return x; }\n";
    static const char k_ty5[] =
        "struct HookHolder { int opt_w1; };\n"
        "int use_weak_hooks(struct HookHolder *p) {\n"
        "  struct HookHolder s = {0};\n"
        "  void (*fp)(void) = &opt_w1;\n"
        "  int r = s.opt_w1 + p->opt_w1 + (fp != 0);\n"
        "  if (opt_w1 == 0 || opt_w1 == NULL) return r;\n"
        "  if (opt_w1 != 0 && opt_w1 != NULL && opt_w2) opt_w1();\n"
        "  return r;\n}\n"
        "int __attribute__((weak)) main(int argc, char **argv) {\n"
        "  if (argc > 1) { return (argv != 0); }\n"
        "  return 0;\n}\n";
    static const char k_ty6[] =
        "static void (*res_v0(void))(void) { return 0; }\n"
        "void if_v0(void) __attribute__((ifunc(\"res_v0\")));\n"
        "static int (*res_e0(void))() { return 0; }\n"
        "extern int if_e0() __attribute__((ifunc(\"res_e0\")));\n"
        "static int (*res_un(void))(int, struct PairWS3, union U_ws3, enum "
        "E_ws3, size_t, int (*)(int), int[4]) { return 0; }\n"
        "int if_un(int, struct PairWS3, union U_ws3, enum E_ws3, size_t, int "
        "(*cb)(int), int ar[4]) __attribute__((ifunc(\"res_un\")));\n";
    static const char k_ty6b[] =
        "unsigned int __attribute__((ifunc(\"res_e0\"))) *if_mid(void);\n"
        "__attribute__((noinline)) int if_wp(void) "
        "__attribute__((ifunc(\"res_e0\")));\n"
        "if_imp_r(int a) __attribute__((ifunc(\"res_e0\")));\n"
        "int if_ext_p(int __attribute__((alloc_size(1))) x) "
        "__attribute__((ifunc(\"res_e0\")));\n"
        "typedef __attribute__((vector_size(16))) int v4_ld;\n"
        "typedef __attribute__((alloc_size(1))) int v4_ex "
        "__attribute__((vector_size(16)));\n"
        "v_bad __attribute__((vector_size(16)));\n"
        "typedef v_btd __attribute__((vector_size(16)));\n";
    static const char k_ty7a[] =
        "typedef float v4f __attribute__((vector_size(16)));\n"
        "v4f make_v4f(void);\n"
        "unsigned int v_var __attribute__((vector_size(16)));\n"
        "__declspec(__attribute__((noreturn))) void ds_nr_fn(void);\n"
        "__declspec(__attribute__((noinline))) void ds_ni_fn(void);\n"
        "__declspec(__attribute__((always_inline))) void ds_ai_fn(void);\n"
        "__declspec(__attribute__((deprecated(\"d\")))) void ds_dm_fn(void);\n"
        "__declspec(__attribute__((deprecated))) void ds_dp_fn(void);\n";
    static const char k_ty7b[] =
        "__declspec(__attribute__((malloc))) void *ds_ml_fn(void);\n"
        "__declspec(__attribute__((no_sanitize_address))) void ds_ns(void);\n"
        "int bad_ml_fn(int n) __attribute__((malloc));\n"
        "__attribute__((aligned(16), visibility(\"default\")))\n"
        "#ifdef PP_VIS_AT\n#endif\nint pp_vis_v;\n"
        "__attribute__((aligned(16), noreturn, noinline, always_inline, "
        "deprecated(\"m\"), malloc, no_sanitize_address))\n"
        "#ifdef PP_AFTER_AT\n#endif\nvoid *pp_after_fn(void);\n";
    static const char k_ty7c[] =
        "void at_strip_fn(void) __attribute__((alloc_align(1), "
        "assume_aligned(16), target(\"avx\"), target_clones(\"default,avx\"), "
        "no_sanitize_undefined, no_sanitize_thread, no_sanitize_memory, "
        "no_sanitize, no_sanitize(1), no_sanitize(\"thread\"), "
        "no_sanitize(\"address\"), deprecated(), alias, alias(1), alias(\"\"),"
        " ifunc, ifunc(1), ifunc(\"\"), vector_size, vector_size()));\n";
    static const char k_ty8[] =
        "#define M_AL_ALL (_Alignof(struct { int a; struct { int b; } n; }) + "
        "__alignof__(union { long x; }) + __alignof(struct { int a; struct { "
        "int b; } n; }))\n"
        "#define M_NOT_SZ my_sizeof(struct { int a; })\n"
        "#define __attribute__(x)\n"
        "#define CDD_BI_DUMMY 1\n"
        "#define inline __inline\n"
        "#define uninitialized_var(v) (v) = (v)\r\n"
        "#define M_VAR_D(...) 0\n"
        "#define M_TWO_D(a, b) ((a) + (b))\n";
    static const char k_ty9a[] =
        "#define M_AT_ALL __attribute__((noinline, noreturn, always_inline, "
        "malloc, warn_unused_result, deprecated(\"m\\\"1\"), deprecated, "
        "aligned(16), no_sanitize_address, no_sanitize(\"address\"), "
        "no_sanitize(\"thread\"), ; )) inline __inline__ restrict __restrict "
        "__restrict__ _Noreturn __extension__\n";
    static const char k_ty9b[] =
        "#define M_SP_AT __attribute__(( aligned ((16)) ) )\n"
        "#define M_WS_SZ sizeof ( struct{int a;} ) + sizeof ( union{int b;} )\n"
        "#define M_PASTE_D(a, r) __attribute__((always_inline)) a ## r + # r +"
        " __inline_id + id__inline + \"s\\\"1\" + 'c' /* b */ // l\n";
    static const char k_ty10a[] =
        "#define MAC_R_KEEP(x, y) int x; int y;\n"
        "MAC_R_KEEP(restrict, __restrict__)\n"
        "MAC_R_KEEP((1), restrict)\n"
        "int sz_and_si_fn(void) {\n"
        "  size_t sr = sizeof(restrict);\n"
        "  size_t s1 = sizeof(const struct { int a; struct { int b; } n; } "
        "*);\n"
        "  size_t s2 = _Alignof(volatile union { int u; });\n"
        "  size_t s3 = __alignof__(union { int u; }) + __alignof(struct { int "
        "z; }) + alignof(struct { char c; }) + sr;\n";
    static const char k_ty10b[] =
        "  struct PairWS3 uninitialized_var(ag1), ag_extra = {0, 0};\n"
        "  union U_ws3 uninitialized_var(un1);\n"
        "  struct PairWS3 *uninitialized_var(pt1);\n"
        "  PairTD td_s = (td_s);\n"
        "  UnionTD utd_s = utd_s;\n"
        "  ArrTD atd_s = atd_s;\n"
        "  int *p_s = p_s;\n"
        "  int __attribute__((alloc_size(1))) sc_s = sc_s;\n";
    static const char k_ty10c[] =
        "  int a = 7; ag1.a = a; pt1 = &ag1; pt1->a = a; sc_s = a = a;\n"
        "  int cm1 = ag1.a, cm2 = cm2, *cm_ptr = cm_ptr;\n"
        "  for (sc_s = sc_s; 0; ) {}\n"
        "  sz_and_si_fn(sc_s = sc_s, 1);\n"
        "  sc_s = sc_s;\n"
        "  return (int)(s1 + s2 + s3 + ag1.a + ag_extra.a + un1.u + (pt1 != 0)"
        " + td_s.a + utd_s.u + atd_s[0] + (p_s != 0) + (cm_ptr != 0)"
        " + sc_s + cm1 + cm2);\n}\n";
    char nh_full[1024];
    char ty_full[8192];
    static const cdd_target_msvc_profile_t k_tprofs[] = {
        CDD_TARGET_PROFILE_MSVC_MODERN, CDD_TARGET_PROFILE_MSVC_LEGACY,
        CDD_TARGET_PROFILE_WATCOM,      CDD_TARGET_PROFILE_ISO_C89,
        CDD_TARGET_PROFILE_ISO_C99,     CDD_TARGET_PROFILE_ISO_C11};

    CDD_SNPRINTF(nh_full, sizeof(nh_full), "%s%s%s", k_nh1a, k_nh1b, k_nh2);
#if defined(_MSC_VER)
    if (fopen_s(&fh, "ws3_gnu_nr2.h", "wb") != 0)
      fh = NULL;
#else
    fh = fopen("ws3_gnu_nr2.h", "wb");
#endif
    ASSERT(fh != NULL);
    fwrite(nh_full, 1, strlen(nh_full), fh);
    fclose(fh);

    CDD_SNPRINTF(ty_full, sizeof(ty_full),
                 "%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s", k_ty1, k_ty2a,
                 k_ty2b, k_ty3, k_ty4a, k_ty4a2, k_ty4b, k_ty5, k_ty6, k_ty6b,
                 k_ty7a, k_ty7b, k_ty7c, k_ty8, k_ty9a, k_ty9b, k_ty10a,
                 k_ty10b, k_ty10c);
    inc_dirs[0] = "";
    inc_dirs[1] = "no_such_ws3_dir";
    inc_dirs[2] = ".";

    for (pi = 0; pi < sizeof(k_tprofs) / sizeof(k_tprofs[0]); pi++) {
      struct gnu_standardizer_ctx_t gctx;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = k_tprofs[pi];
      cfg.include_dirs = inc_dirs;
      cfg.num_include_dirs = 3;
      if (k_tprofs[pi] == CDD_TARGET_PROFILE_MSVC_LEGACY)
        cfg.msvc_ver = 1310;
      if (k_tprofs[pi] == CDD_TARGET_PROFILE_ISO_C99)
        cfg.with_auto_win_msvc = 0;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(ty_full), &tree));
      memset(&gctx, 0, sizeof(gctx));
      gctx.config = &cfg;
      gctx.tree = tree;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info_ex(tree, inc_dirs, 3,
                                                              &gctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "ag1.a = a;") != NULL);
      ASSERT(strstr(out, "pt1->a = a;") != NULL);
      ASSERT(strstr(out, "sc_s = a = a;") != NULL);
      ASSERT(strstr(out, "cm1 = ag1.a, cm2 = 0, *cm_ptr = 0;") != NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Also test `tree->source_dir = "."` with `cfg.include_dirs = NULL`,
     * `#define inline` idempotency on second pass, and unterminated `ifunc` */
    {
      static const char k_sdir_a[] =
          "#include \""
          "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc"
          "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc.h\"\n"
          "#include \"ws3_gnu_nr2.h\"\n"
          "#define M_OVF_AT __attribute__((noinline, noreturn, always_inline, "
          "malloc, warn_unused_result, no_sanitize_address, "
          "deprecated(\"12345678901234567890123456789012345678901234567890123"
          "456789012345678901234567890123456789012345678901234567890123456789"
          "0123456789012345678901234567890\"), aligned(64), noinline))\n";
      static const char k_sdir_a2[] =
          "#ifdef inline\n#undef inline\n#endif\n"
          "#define inline __inline\n"
          "int call_sdir(int c) { if (c) h0_dead(); return 1; }\n"
          "void al_long(void) __attribute__((alias(\""
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "\")));\n";
      static const char k_sdir_b[] =
          "void if_long(void) __attribute__((ifunc(\""
          "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
          "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
          "\")));\n"
          "void if_eof_fn(void) __attribute__((ifunc(\"res_eof\")))";
      char k_sdir_tu[1536];
      CDD_SNPRINTF(k_sdir_tu, sizeof(k_sdir_tu), "%s%s%s", k_sdir_a, k_sdir_a2,
                   k_sdir_b);
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_sdir_tu), &tree));
      tree->source_dir = ".";
      {
        struct gnu_standardizer_ctx_t gctx;
        memset(&gctx, 0, sizeof(gctx));
        gctx.config = &cfg;
        gctx.tree = tree;
        ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
      }
      tree->source_dir = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str("a, restrict)"), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, NULL));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      {
        const char *inc_null[2];
        struct gnu_standardizer_ctx_t gctx;
        inc_null[0] = NULL;
        inc_null[1] = ".";
        cfg.include_dirs = inc_null;
        cfg.num_include_dirs = 2;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(
                                    "#include \"ws3_gnu_nr2.h\"\nint c_n(int "
                                    "x) { if (x) h0_dead(); return 0; }\n"),
                                &tree));
        memset(&gctx, 0, sizeof(gctx));
        gctx.config = &cfg;
        gctx.tree = tree;
        ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        /* `cfg == NULL` while `tree->source_dir != NULL`, plus
         * `num_include_dirs == 0` */
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str("#include \"ws3_gnu_nr2.h\"\n"),
                      &tree));
        tree->source_dir = ".";
        memset(&gctx, 0, sizeof(gctx));
        gctx.config = NULL;
        gctx.tree = tree;
        ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
        tree->source_dir = NULL;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        cfg.include_dirs = inc_null;
        cfg.num_include_dirs = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str("int z0;\n"), &tree));
        memset(&gctx, 0, sizeof(gctx));
        gctx.config = &cfg;
        gctx.tree = tree;
        ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        /* `source_dir = NULL` with `cfg.include_dirs = NULL` + both
         * `source_dir` & `include_dirs` */
        cfg.include_dirs = NULL;
        cfg.num_include_dirs = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str("int z1;\n"), &tree));
        memset(&gctx, 0, sizeof(gctx));
        gctx.config = &cfg;
        gctx.tree = tree;
        ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        cfg.include_dirs = inc_dirs;
        cfg.num_include_dirs = 3;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str("#include <no_angle_hdr.h>\n"
                                              "#include \"no_quote_hdr.h\"\n"),
                      &tree));
        tree->source_dir = "no_such_src_dir";
        memset(&gctx, 0, sizeof(gctx));
        gctx.config = &cfg;
        gctx.tree = tree;
        ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
        tree->source_dir = NULL;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }

      /* Exhaustive micro-TUs for remaining edge branches in `types.c` */
      {
        static const char *const k_ty_edges[] = {
            "#include \"ws3_gnu_nr2.h\"\n"
            "__declspec_m __declspec(align((16))) int __declspec dspec_c(int "
            "c) {\n"
            "  if (c == 0) { h0_dead(); __assump(); }\n"
            "  if (c == 9) { c++; h0_dead(); }\n"
            "  switch (c) {\n"
            "  case 1: h0_dead(); cast: break;\n"
            "  case 2: h0_dead(); defaulx: break;\n"
            "  case 3: h0_dead(); default: break;\n"
            "  }\n"
            "  h0_dead(); __attribute__((alloc_size(1))) int af_w;\n"
            "  return af_w;\n}\n",
            "#include \"ws3_gnu_nr2.h\"\n"
            "int uncl_call_p(int c) {\n"
            "#ifdef UNCL_G\n  h0_dead((1\n#endif\n  return c;\n}\n"
            "#ifdef UNCL_G\nint uncl_nr_fn(void) { h0_dead((1);\n#endif\n",
            "static void t0_al(void) {}\n"
            "void *p_t0 = &t0_al;\n"
            "namespace ns_al { static void t_ec(void) {} }\n"
            "STATIC void t_st6(void) {}\n"
            "void a0_fn(void) __attribute__((weak, alias(\"t0_al\")));\n"
            "void a1_fn(void) __attribute__((noinline, weak, "
            "alias(\"t_ec\")));\n"
            "void a2_fn(void) __attribute__((alias(\"t_st6\")));\n"
            "void ab_fn(void) __attribute__((alias(\"t0_al\"))) {}\n"
            "void ae_fn(void) __attribute__((alias(\"t0_al\")))",
            "#ifdef UNCL_G\n}\n#endif\n"
            "void opt_u(void) __attribute__((weak));\n"
            "void *gp_u = &opt_u;\n"
            "void opt_u(int (a));\n"
            "void opt_u(void) __attribute__((alloc_size(1)));\n"
            "int use_u(void) { return (1 + opt_u) + (opt_u != 1) + "
            "(opt_u != NULX); }\n"
            "void opt_u(",
            "void opt_e1(void) __attribute__((weak));\nint g_e1 = opt_e1",
            "void opt_e2(void) __attribute__((weak));\nint g_e2 = opt_e2 +",
            "void opt_e3(void) __attribute__((weak))",
            "int __attribute__((weak)) wmain(int c, short **v) { return c + "
            "(v != 0); }\n"
            "extern int __attribute__((weak)) wk_ed(void) { return 0; }\n"
            "#ifdef UNCL_G\nvoid wk_uncl_b(void) __attribute__((weak)) {\n"
            "#endif\n",
            "typedef void (*wk_td_t)(void) __attribute__((weak));\n"
            "typedef int wk_int_td __attribute__((weak));\n"
            "STATIC int g_st6_wk __attribute__((weak)) = 1;\n"
            "int __attribute__((weak));\n"
            "g_imp_wk __attribute__((weak)) = 1;\n"
            "int "
            "gggggggggggggggggggggggggggggggggggggggggggggggggggggggggggggggggg"
            "gggggggggggggggggggggggggggggggggg __attribute__((weak)) = 1;\n"
            "int wk_veof __attribute__((weak))",
            "int not_fn_if __attribute__((ifunc(\"r\")));\n"
            "void body_if(void) __attribute__((ifunc(\"r\"))) {}\n"
            "STATIC int if_st6(void) __attribute__((ifunc(\"r\")));\n"
            "int if_1t(int) __attribute__((ifunc(\"r\")));\n"
            "int if_4t(char) __attribute__((ifunc(\"r\")));\n"
            "int if_u2(unsigned long, short x, char y) "
            "__attribute__((ifunc(\"r\")));\n",
            "typedef float v4f_e __attribute__((vector_size(16)));\n"
            "v4f_e other_v;\n"
            "v4f_e *ptr_v_fn(void);\n"
            "int v_in __attribute__((vector_size(16))) = {0};\n"
            "int v_ar[2] __attribute__((vector_size(16)));\n"
            "int16_t v_7a __attribute__((vector_size(16)));\n"
            "typedef int16_t v_7t __attribute__((vector_size(16)));\n"
            "int __attribute__((vector_size(16)));\n"
            "123 __attribute__((vector_size(16)));\n",
            "typedef __attribute__((alloc_size(1))) v_emp "
            "__attribute__((vector_size(16)));\n"
            "typedef int v_veof __attribute__((vector_size(16)))",
            "#define M_BSZ sizeof_x(1) + sizeof2(1) + sizeof\t(struct\t{\tint "
            "a; }) + sizeof(\tunion\t{\tint b; }) + sizeof(struct{int c;}) + "
            "sizeof(union{int d;}) + sizeof + sizeof(int) + sizeof(struct_x) + "
            "sizeof(union_x) + sizeof(struct Foo) + sizeof(union Bar) + "
            "sizeof(struct { int a; }) + sizeof(struct { char c['\\\\']; }) + "
            "sizeof(struct { int u;\n",
            "size_t g_top_sz = sizeof(struct { int ta; }) + sizeof(const int) "
            "+ sizeof(enum { E_SZ0 }) + sizeof(struct {}) + "
            "sizeof(struct { int a; }[2]) + sizeof(struct { int a; }){1};\n"
            "#ifdef UNCL_G\nsize_t g_sh = sizeof(short { int a; });\n#endif\n"
            "size_t g_end_sz = sizeof(struct { int ez; })",
            "#define M_SZ_EOF1 sizeof",
            "#define M_SZ_EOF2 sizeof(",
            "#define M_SZ_EOF3 sizeof(struct ",
            "size_t g_cs_eof = sizeof(const struct x",
            "#ifdef UNCL_G\nsize_t g_uncl_sz0 = sizeof(struct { int a;\n#endif",
            "size_t g_uncl_sz1 = sizeof(struct { int a; }",
            "size_t g_uncl_sz2 = sizeof(struct { int a; } *",
            "#define inline __inline\n"
            "#define __attribute(x)\n"
            "#define 123 456\n"
            "#define "
            "MMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMM"
            "MMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMM 1\n",
            "#endif\n#define inline __inline\n",
            "#ifdef X_INL_G\n#define Y_INL_G 1\n#endif\n#define inline "
            "__inline\n",
            "#define M_UP1(a, \n"
            "#define M_UP2(a + b) 1\n"
            "#define M_UP3(+) 1\n"
            "#define M_SI1(x) x\n"
            "#define M_SI2(x) (x\n"
            "#define M_SI3(x) x == x\n"
            "#define M_SI4(x) x = \n"
            "#define M_SI5(x) x = x\n"
            "#define M_SI6(x) x = x_2\n"
            "#define M_SI7(x) (x) = (x\n"
            "#define M_SI8(x) x = x + 1\n"
            "#define M_SI9(x) x = x_\n"
            "#define M_SIA(x) x_ = x\n"
            "#define M_SIB(x) x2 = x\n"
            "#define M_SIC2(x) x = x2\n"
            "#define M_SID(x) x = y\n"
            "#define M_SIP(x) (x) = (x + 1)\n",
            "#define M_SIC(x) x =",
            "#define M_SIE(x) x = x",
            "#define M_SIH(x) (x) = (x",
            "#define M_AT_LP1 __attribute__(   ",
            "#define M_AT_LP2 __attribute__(x)",
            "#define M_AT_BS __attribute__((deprecated(\"\\",
            "#define M_HEOF(a) a #\n"
            "#define M_HTAB(a) #\ta\n"
            "#define M_AT11 __attribute(( \t aligned\t(16), deprecated(\"\"), "
            "deprecated(), aligned(), aligned, no_sanitize(), no_sanitize, "
            "deprecated('a'), deprecated('\\''), noinline))\n"
            "#define M_AT_ID2 __attribute__ + __attribute__(\n"
            "#define M_FI_I __inline __attribute__((always_inline)) "
            "__inline2 + ___inline + __inline\n",
            "#define M_AT_UQ __attribute__((deprecated(\"abc",
            "restrict\n",
            "(0, restrict);\n",
            "((0, restrict));\n"
            "void fn_r_e(char *restrict a, char *__restrict b, "
            "char *__restrict__ c) {\n"
            "  len6_m(0, restrict);\n"
            "  sizeof(0, restrict);\n"
            "  fn_r_e((1), (restrict), 0);\n"
            "}\n"
            "#ifdef UNCL_G\nvoid r_uncl(void) {\n"
            "  { a; b, restrict)\n"
            "  { b, restrict)\n"
            "  { {} b, restrict)\n"
            "}\n#endif\n"
            "char *restrict",
            "#define uninitialized_var(x) x = x\n"
            "int uninitialized_var = 1;\n"
            "struct S_uv { int a; };\n"
            "union U_uv { int u; };\n"
            "typedef int ScTD;\n"
            "typedef int *PtTD;\n"
            "void uv_edges(void) {\n"
            "  int uv_x = uninitialized_var + 1;\n"
            "  uninitialized_vax(1);\n"
            "  uninitialized_var(1);\n"
            "  uninitialized_var(a, b);\n"
            "  uninitialized_var(a) + 1;\n"
            "  int uninitialized_var(iv);\n"
            "  { struct S_uv uninitialized_var(sv); }\n"
            "  if (1) {} union U_uv uninitialized_var(uv);\n"
            "}\n"
            "#ifdef UNCL_G\n{\n#endif\nuninitialized_var",
            "struct S_si2 { int a; };\n"
            "union U_si2 { int u; };\n"
            "void si_edges(void) {\n"
            "  { { int z = 0; } int af_rb = af_rb; }\n"
            "  lbl_s: int af_col = af_col;\n"
            "  int ar_c[2], b_c = b_c;\n"
            "  foo(af_col = af_col, 1);\n"
            "  foo(1 * af_col = af_col, 1);\n"
            "  while (af_col = af_col) { break; }\n"
            "  for (int fi = fi; fi < 0; fi++) {}\n"
            "  __attribute__((unused)) int au = au;\n"
            "  char *p0 = 0, *nm = nm;\n"
            "  if (1) *p0 = p0; else *p0 = p0;\n"
            "  while (0) *p0 = p0; }\n",
            "struct S_si2 { int a; };\n"
            "union U_si2 { int u; };\n"
            "typedef int ScTD2;\n"
            "typedef int *PtTD2;\n"
            "void si_edges2(char *p0, int af_col) {\n"
            "  for (;0;) *p0 = p0;\n"
            "  switch (0) *p0 = p0;\n"
            "  do *p0 = p0; while (0);\n"
            "  foo(0, 1), *p0 = p0;\n"
            "  af_col = 1, *p0 = p0;\n"
            "  if (0) return af_col = af_col;\n"
            "  const struct S_si2 cs2 = cs2;\n"
            "  struct S_si2 *ps0 = 0, cs2b = cs2b;\n"
            "  union U_si2 u2 = u2;\n"
            "  struct S_si2 *ps2 = ps2;\n"
            "  ScTD2 sc2 = sc2;\n"
            "  PtTD2 pt2 = pt2;\n"
            "  UnknTD2 uk2 = uk2;\n"
            "  int b_par = (1 + 2); }\n",
            "union U_si3 { int u; };\n"
            "void si_edges3(char *p0, int a, int b) {\n"
            "  if ((1)) *p0 = p0;\n"
            "  fn5ab(0), *p0 = p0;\n"
            "  fn6abc(0), *p0 = p0;\n"
            "  foo(a * b, a = a);\n"
            "  const union U_si3 cu3 = cu3;\n}\n",
            "void si_long_td(void) {\n"
            "  TTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTT"
            "TTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTT lg2 = lg2;\n}\n",
            "#ifdef UNCL_G\n{\n#endif\nint a =",
            "#ifdef UNCL_G\n{\n#endif\nint a = (a",
            "#ifdef UNCL_G\n{\n#endif\nint a = (a)",
            "int ml_var __attribute__((malloc));\n"
            "typedef void *ml_fn_td(int) __attribute__((malloc));\n"
            "__declspec(__attribute__((deprecated(\"d\")))) void ds19(void);\n"
            "__attribute__((deprecated(\"d\"))) void at19(void);\n"
            "int nr_var_c __attribute__((noreturn));\n"
            "_Noreturn void v99_kw(void);\n"
            "_Noreturn int nv99_kw(void);\n"
            "void dep_odd(void) __attribute__((deprecated + 1, "
            "deprecated(1) + 1, vector_size + 1, vector_size(16) + 1, "
            "no_sanitize(\"1234567\")));\n",
            "__attribute__((always_inline, format(printf, 1, 2))) void "
            "fmt_p_ai(const char *f, ...);\n"
            "__attribute__((always_inline, format(scanf, 1, 2))) void "
            "fmt_s_ai(const char *f, ...);\n"
            "__attribute__((always_inline, unused)) static void un_ai(void) "
            "{}\n"
            "__attribute__((always_inline, noinline)) void ai_ni_fn(void);\n",
            "#define ALIGN_P16 __attribute__((aligned(16)))\n"
            "#define ALIGN_PSZ __attribute__((aligned(sizeof(void*))))\n"
            "typedef union { char r[4]; struct { short a; short b; } fmt "
            "PACKED; } zh_t;\n"
            "static void bb_nr(void) NORETURN;\n"
            "static int bb_nrv(void) NORETURN;\n",
            "static const char a1[] ALIGN1 = \"a\";\n"
            "static const short a2[] ALIGN2 = { 1 };\n"
            "static const int a4[] ALIGN4 = { 1 };\n"
            "static const double a8[] ALIGN8 = { 1.0 };\n"
            "static const int asuf ALIGN_SUFFIX = 1;\n"
            "static const int aint ALIGN_INT = 1;\n"
            "static const void *aptr ALIGN_PTR = 0;\n"
            "static const int anot ALIGN9 = 1;\n"};
        static const cdd_target_msvc_profile_t k_eprofs[] = {
            CDD_TARGET_PROFILE_MSVC_MODERN, CDD_TARGET_PROFILE_MSVC_LEGACY,
            CDD_TARGET_PROFILE_ISO_C89, CDD_TARGET_PROFILE_ISO_C99,
            CDD_TARGET_PROFILE_ISO_C11};
        size_t ei;
        size_t ep;
        for (ep = 0; ep < sizeof(k_eprofs) / sizeof(k_eprofs[0]); ep++) {
          for (ei = 0; ei < sizeof(k_ty_edges) / sizeof(k_ty_edges[0]); ei++) {
            struct gnu_standardizer_ctx_t gctx;
            memset(&cfg, 0, sizeof(cfg));
            cfg.target_profile = k_eprofs[ep];
            cfg.include_dirs = inc_dirs;
            cfg.num_include_dirs = 3;
            if (k_eprofs[ep] == CDD_TARGET_PROFILE_MSVC_MODERN) {
              cfg.msvc_ver = 1929;
              cfg.with_auto_win_msvc = 1;
            } else if (k_eprofs[ep] == CDD_TARGET_PROFILE_MSVC_LEGACY) {
              cfg.msvc_ver = 1310;
            } else if (k_eprofs[ep] == CDD_TARGET_PROFILE_ISO_C99) {
              cfg.with_auto_win_msvc = 1;
            }
            ASSERT_EQ(
                CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_ty_edges[ei]), &tree));
            memset(&gctx, 0, sizeof(gctx));
            gctx.config = &cfg;
            gctx.tree = tree;
            if (ep == 0) {
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_build_semantic_info_ex(
                                           tree, inc_dirs, 3, &gctx.sem_env));
            }
            ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
            if (gctx.sem_env) {
              ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
            }
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
            tree = NULL;
          }
        }
        /* Also cover scalar & braced aggregate noreturn fallbacks on C89 */
        {
          struct gnu_standardizer_ctx_t gctx;
          static const char k_c89_nr_fb[] =
              "struct S89b { int a; };\n"
              "void d89b(void) __attribute__((noreturn));\n"
              "int sc_c89_fn(int c) { if (c) { d89b(); } else d89b(); }\n"
              "struct S89b ag_c89_br(void) { d89b(); }\n";
          memset(&cfg, 0, sizeof(cfg));
          cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_c89_nr_fb), &tree));
          memset(&gctx, 0, sizeof(gctx));
          gctx.config = &cfg;
          gctx.tree = tree;
          ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;

          memset(&cfg, 0, sizeof(cfg));
          cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
          cfg.target_c99 = 1;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(
                                      "int al_c99 __attribute__((aligned("
                                      "sizeof(int))));\n"),
                                  &tree));
          memset(&gctx, 0, sizeof(gctx));
          gctx.config = &cfg;
          gctx.tree = tree;
          ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;

          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("{ tx = tx; }"), &tree));
          tree->base_tokens->tokens[0].length = 0;
          memset(&gctx, 0, sizeof(gctx));
          gctx.config = &cfg;
          gctx.tree = tree;
          ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_types_ctx(tree, &gctx));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
        }
      }
    }

#ifdef CDD_BUILD_TESTS
    /* Fault-inject `expr_fallback_ptr_operand_type` */
    {
      static const char k_te_vptr[] =
          "typedef void *VoidPtrTD;\n"
          "void *dlsym(void *, const char *);\n"
          "void +rv_sym(void) { return rv_sym(); }\n"
          "int f_te(void) {\n"
          "  void *a = (VoidPtrTD)1 + 2;\n"
          "  void *b = 2 + (VoidPtrTD)1;\n"
          "  void *c = dlsym(0, \"s\") + 2;\n"
          "  void *d = 2 + dlsym(0, \"s\");\n"
          "  return (a != b) + (c != d);\n}\n";
      int tf;
      int fk;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      ASSERT_EQ(CDD_C_SUCCESS,
                ws3_sweep_gnu_pass_faults(gnu_standardize_expr_ctx, k_te_vptr,
                                          &cfg, 0));
      for (tf = 1; tf <= 8; tf++) {
        for (fk = 1; fk <= 40; fk++) {
          struct gnu_standardizer_ctx_t gctx;
          cdd_c_error_t erc;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_te_vptr), &tree));
          memset(&gctx, 0, sizeof(gctx));
          gctx.config = &cfg;
          gctx.tree = tree;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_build_semantic_info(tree, &gctx.sem_env));
          g_cdd_te_fail_step = tf;
          CDD_STEP_FAIL_BEGIN(fk);
          erc = gnu_standardize_expr_ctx(tree, &gctx);
          g_cdd_te_fail_step = 0;
          CDD_STEP_FAIL_BEGIN(0);
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_scope_env_free(gctx.sem_env));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (erc == CDD_C_SUCCESS && fk > 10)
            break;
        }
      }
    }

    {
      static const char *const k_ty_flts[] = {
          "#include \"ws3_gnu_nr2.h\"\n"
          "_Noreturn void ex_l(int c);\n"
          "void ex_p(int c) _Noreturn;\n"
          "int nv_die(int c) __attribute__((noreturn));\n"
          "int caller_f(int c) {\n"
          "  if (c == 1) nv_die((c)); else { nv_die(0); }\n"
          "#ifdef B_P1\n#endif\n  nv_die(0);\n#ifdef B_P2\n#endif\n}\n",
          "__attribute__((aligned(16), noreturn, noinline, always_inline, "
          "deprecated(\"x\"), malloc, no_sanitize_address))\n"
          "#ifdef PP_FLT_G\n#endif\nvoid *pp_flt_fn(void);\n",
          "static void t_fn(int x) { if (x) return; }\n"
          "void al_fn(int x) __attribute__((weak, alias(\"t_fn\")));\n"
          "int wk_fn(int x) __attribute__((weak)) { return x; }\n"
          "void wk_ext(void) __attribute__((weak));\n"
          "int g_wk __attribute__((weak)) = 1;\n"
          "int chk_wk(void) { return (wk_ext == 0) + (wk_ext != 0) + "
          "(wk_ext != 0 ? 1 : 0) + (wk_ext ? 1 : 0); }\n",
          "static int (*r_if(void))(int, size_t) { return 0; }\n"
          "int f_if(int a, size_t) __attribute__((ifunc(\"r_if\")));\n"
          "typedef float v4f __attribute__((vector_size(16)));\n"
          "v4f ret_v4f(void);\n"
          "int v4i __attribute__((vector_size(16)));\n"
          "__attribute__((deprecated(\"x\"))) void dep_f(void);\n",
          "#define M_SZ sizeof(union { int a; long b; })\n"
          "#define uninitialized_var(x) (x) = (x)\n"
          "#define M_KW __attribute__((always_inline, deprecated(\"x\"))) "
          "inline restrict a ## b\n"
          "struct S { int a; };\n"
          "static const char a2_flt[] ALIGN2 = \"a\";\n"
          "typedef int Td_si;\n"
          "int f_si(char *restrict p) {\n"
          "  size_t n = sizeof(struct { int a; });\n"
          "  struct S uninitialized_var(s);\n"
          "  int v = (v);\n"
          "  Td_si tv = (tv);\n"
          "  return (int)n + s.a + v + tv + (p != 0);\n}\n"};
      size_t fi;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.with_auto_win_msvc = 1;
      cfg.include_dirs = inc_dirs;
      cfg.num_include_dirs = 3;
      for (fi = 0; fi < sizeof(k_ty_flts) / sizeof(k_ty_flts[0]); fi++) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  ws3_sweep_gnu_pass_faults(gnu_standardize_types_ctx,
                                            k_ty_flts[fi], &cfg, 1));
      }
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
      ASSERT_EQ(CDD_C_SUCCESS,
                ws3_sweep_gnu_pass_faults(
                    gnu_standardize_types_ctx,
                    "void nr_c11(int) __attribute__((noreturn));\n"
                    "typedef int v4c __attribute__((vector_size(16)));\n",
                    &cfg, 0));
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
      cfg.with_auto_win_msvc = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                ws3_sweep_gnu_pass_faults(
                    gnu_standardize_types_ctx,
                    "__attribute__((noreturn)) void nr_l99(int);\n"
                    "void nr_c99(int) __attribute__((noreturn));\n",
                    &cfg, 0));
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      cfg.with_auto_win_msvc = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                ws3_sweep_gnu_pass_faults(
                    gnu_standardize_types_ctx,
                    "struct S89 { int a; };\n"
                    "void d89(void) __attribute__((noreturn));\n"
                    "struct S89 c89_agg(int c) { if (c) d89(); { struct S89 z "
                    "= {0}; return z; } }\n",
                    &cfg, 0));
      /* Cover `gnu_standardizer_unroll.c:728,2351,2477,3469` &
         `cdd_cst_type_eval.c:1015` (`assign_idx == 0`) */
      {
        struct gnu_standardizer_ctx_t uctx;
        char te_buf[64];
        int te_ty = 0;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str("= 1"), &tree));
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_eval_tokens_type(
                      NULL, NULL, tree->base_tokens->tokens,
                      tree->base_tokens->size, CDD_CST_TYPE_MODE_RVALUE, te_buf,
                      sizeof(te_buf), &te_ty));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "int u_cov(int x) {\n"
                              "  { int z = 0; z++; }\n"
                              "  int a = ({ unk_u_fn(); });\n"
                              "  a += ((1) + 2) + ({ if (x) x = 2; x; });\n"
                              "  return a;\n}\n"),
                          &tree));
        memset(&uctx, 0, sizeof(uctx));
        uctx.config = &cfg;
        uctx.tree = tree;
        ASSERT_EQ(CDD_C_SUCCESS, gnu_standardize_unroll_ctx(tree, &uctx));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        ASSERT_EQ(CDD_C_SUCCESS,
                  ws3_sweep_gnu_pass_faults(
                      gnu_standardize_unroll_ctx,
                      "void u_flt(int n) {\n"
                      "  __label__ l1;\n"
                      "  while (({ int k = n--; k; }) > 0) { goto l1; }\n"
                      "  int a = (0\n#ifdef FOO\n  + 1);\n"
                      "  while (({ if (n) n--; n; }) > 0) { (void)a; break; }\n"
                      "#endif\n"
                      "  l1: return;\n}\n",
                      &cfg, 0));
      }
    }
#endif
    remove("ws3_gnu_nr2.h");
  }

  PASS();
}

/**
 * @brief Executes the transformer_gnu_standardizer_suite test suite.
 */
SUITE(transformer_gnu_standardizer_suite) {
  RUN_TEST(test_cdd_transform_gnu);
  RUN_TEST(test_gnu_standardizer_stmt_expr);
  RUN_TEST(test_gnu_standardizer_computed_goto);
  RUN_TEST(test_gnu_standardizer_case_ranges);
  RUN_TEST(test_gnu_standardizer_range_init);
  RUN_TEST(test_gnu_standardizer_local_labels);
  RUN_TEST(test_gnu_standardizer_vla_malloc);
  RUN_TEST(test_gnu_standardizer_vla_multidim);
  RUN_TEST(test_gnu_standardizer_trailing_comma);
  RUN_TEST(test_gnu_standardizer_zero_length_array);
  RUN_TEST(test_gnu_standardizer_empty_initializer);
  RUN_TEST(test_gnu_standardizer_128_bit_literals);
  RUN_TEST(test_gnu_standardizer_vla_params);
  RUN_TEST(test_gnu_standardizer_return_void_expr);
  RUN_TEST(test_gnu_standardizer_overlapping_case_ranges);
  RUN_TEST(test_gnu_standardizer_empty_fallthrough_block);
  RUN_TEST(test_gnu_standardizer_attributes);
  RUN_TEST(test_gnu_standardizer_magic_identifiers);
  RUN_TEST(test_gnu_standardizer_trampoline);
  RUN_TEST(test_gnu_standardizer_cleanup);
  RUN_TEST(test_gnu_standardizer_shuffle);
  RUN_TEST(test_gnu_standardizer_typeof);
  RUN_TEST(test_gnu_standardizer_variadic_macros);
  RUN_TEST(test_cdd_transform_complex_numbers);
  RUN_TEST(test_gnu_standardizer_comment_preservation);
  RUN_TEST(test_gnu_standardizer_float_extensions);
  RUN_TEST(test_gnu_standardizer_lvalue_cast);
  RUN_TEST(test_gnu_standardizer_omitted_conditional);
  RUN_TEST(test_gnu_standardizer_semantic_include_and_typeof);
  RUN_TEST(test_gnu_standardizer_cleanup_return_break_continue);
  RUN_TEST(test_gnu_standardizer_elvis_typed_hoist);
  RUN_TEST(test_gnu_standardizer_msvc_anon_struct_union);
  RUN_TEST(test_gnu_standardizer_msvc_attributes_unified);
  RUN_TEST(test_gnu_standardizer_extended_ranges);
  RUN_TEST(test_gnu_standardizer_builtins_and_asm);
  RUN_TEST(test_gnu_standardizer_nested_functions_lift);
  RUN_TEST(test_gnu_standardizer_lexical_vptr_and_int128_ops);
  RUN_TEST(test_gnu_standardizer_golden_legacy_modern_and_oom);
  RUN_TEST(test_gnu_builtins_expr_types_complete_coverage);
  RUN_TEST(test_gnu_unroll_elvis_and_braceless_branches);
  RUN_TEST(test_gnu_zero_patch_branch_completion);
  RUN_TEST(test_gnu_watcom_macros_and_magic_func);
  RUN_TEST(test_gnu_builtin_shims_and_define_barrier);
  RUN_TEST(test_gnu_stmt_expr_disambig_and_lowering);
  RUN_TEST(test_gnu_elvis_void_return_attrs_and_vptr);
  RUN_TEST(test_gnu_wave02_cxx_quals_builtins_vptr_s64_and_unroll);
  RUN_TEST(test_gnu_extern_c_inline_align_expr_and_elvis_ctrl);
  RUN_TEST(test_gnu_align_elvis_and_multihop_branch_completion);
  RUN_TEST(test_gnu_stmt_expr_preproc_label_hoist_and_void_ctx);
  RUN_TEST(test_gnu_ws3_noreturn_weak_ext_attrs_vptr_and_sizeof_anon);
  RUN_TEST(test_gnu_ws3_builtins_expr_and_types_branch_completion);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_GNU_STANDARDIZER_ELVIS_ALIGN_H */
