/**
 * @file test_c_lowering_repro_faults.h
 * @brief Exhaustive branch-completion and step/allocator fault-injection sweeps
 * for c_lowering.
 */
#ifndef TEST_CDD_TRANSFORM_C_LOWERING_REPRO_FAULTS_H
#define TEST_CDD_TRANSFORM_C_LOWERING_REPRO_FAULTS_H

/* clang-format off */
#include "transformers/c_lowering/test_c_lowering_zero_patch.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Exhaustive syntactic branch-completion and fault-injection
 * (`step_fail`
 * + `gnu_malloc_fail` + `gnu_replace_fail` + `alloc_fail` + `cst_alloc_*`)
 * suite for all C3 lowering passes in `c_lowering_modern.c` and
 * `c_lowering_legacy.c`.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_repro_branch_and_fault_completion(void) {
  static const char *const k_mc[] = {
      /* 0: `c_low_find_stmt_end` (`case:`, `default:`, `lbl:`, `if` no `else`,
         `for`, `while`, `do...while`, nested `for` redeclaring outer `i`) */
      "void g(int v);\n"
      "void f_st_end(int x, int c) {\n"
      "  int i = 9;\n"
      "  (void)i;\n"
      "  for (int i = 0; i < 2; i++) lbl: g(i);\n"
      "  for (int i = 0; i < 2; i++) if ((c)) g(i);\n"
      "  for (int i = 0; i < 2; i++) while ((c)) g(i);\n"
      "  for (int i = 0; i < 2; i++) do g(i); while (0);\n"
      "  for (int i = 0; i < 2; i++) switch (x) { case 1: default: g(i); }\n"
      "  for (int i = 0; i < 2; i++) { for (int i = 0; i < 1; i++) g(i); "
      "g(i); }\n"
      "}\n",
      /* 1: `#define` string/escape + valid UTF-8 comment + line `\xf6` comment,
         `__has_include_next`, `defined ( __has_include )`, `<windows.h>` */
      "#define PP_STR \"a\\\"b\\xf6\" /* ok \xc3\xb6 */ // bad \xf6\n"
      "#  ifdef __has_include\n"
      "#  if defined ( __has_include_next ) && "
      "__has_include_next ( <stdio.h> ) && __has_include(<windows.h>)\n"
      "int g_win_hi = 1;\n"
      "#  endif\n"
      "#  endif\n",
      /* 2: `= {}`, `_cdd_anon_0` restoration on `modern`, `(S){ char _pad; }`,
         macro call `#if 0` nested `#ifdef`, `#if 1` no `#else`, `#ifdef` +
         `#elif` without `#else` */
      "#define CALL3(a, b) ((a) + (b))\n"
      "struct S { int x; };\n"
      "struct HasPreAnon { union _cdd_anon_0 { int a; }; };\n"
      "int f_hyg2(struct S *r, int a, int b, int c) {\n"
      "  struct S s0 = {};\n"
      "  *r = (struct S){ char _pad; };\n"
      "  int x1 = CALL3(a,\n#if 0\n#ifdef N_IN\nb +\n#endif\n#endif\n  b);\n"
      "  int x2 = CALL3(a,\n#if 1\n  b\n#endif\n  );\n"
      "  int x3 = CALL3(a\n#ifdef S_A\n  , b\n#elif S_B\n  , c\n#endif\n  );\n"
      "  return s0.x + x1 + x2 + x3;\n"
      "}\n",
      /* 3: `c_low_is_const_tu_macro` with lowercase macro + string/enum/typedef
         /nested/cycle vs runtime var, 2D pointer-to-const-row VLA in `#if` */
      "enum { e_four = 4 };\n"
      "typedef int td_sz_t;\n"
      "#  define  sub_cm(q, 1)  (sizeof(\"x\\\"y\") + (q) + e_four + "
      "td_sz_t + UPPER_K)\n"
      "#define top_cm(p) (sub_cm(p, 0) + 2)\n"
      "#define cyc_a cyc_b\n"
      "#define cyc_b cyc_a\n"
      "#define dyn_cm(p, v) ((p) + (v))\n"
      "int f_vla2d(int n) {\n"
      "  typedef int lta[4];\n"
      "  int fa[top_cm(1) + (int)e_four + (td_sz_t)1];\n"
      "  int vc[cyc_a], vd[dyn_cm(1, n)];\n"
      "  int rt[n][4];\n"
      "#if USE_ROW_VLA\n"
      "  int rp[n][4]; rp[0][0] = 1;\n"
      "#endif\n"
      "  return fa[0] + vd[0] + vc[0] + rt[0][0] + (int)sizeof(lta);\n"
      "}\n",
      /* 4: `c_low_is_c23_kw_ident_pos` typedef/enum/EOF +
         `c_lower_array_params` unnamed `struct`/`typedef`/`[const
         4]`/`[__restrict 4]` */
      "typedef int my_np_td;\n"
      "struct PairA { int a; };\n"
      "enum EC23 { nullptr = 1, constexpr = 2 };\n"
      "static my_np_td nullptr;\n"
      "void f_ap_u(struct PairA [static 2], my_np_td [__restrict 4], int "
      "[const 4]);\n",
      /* 5: `c_lower_atomics` `_Atomic(int *)`, prototype skip, local pointer
         shadow, `atomic_load`/`atomic_store`, `(&q->head)`, `MY_EXT extern` */
      "#include <stdatomic.h>\n"
      "#  define  MY_EXT  extern\n"
      "struct AQ { _Atomic(unsigned long) head; };\n"
      "_Atomic int g_sh_p = 0;\n"
      "_Atomic(int *) g_at_ptr;\n"
      "void proto_at(int (*fp)(int), _Atomic int p);\n"
      "MY_EXT inline unsigned long bump_aq(struct AQ *q) {\n"
      "  int *g_sh_p = 0;\n"
      "  (void)g_sh_p;\n"
      "  atomic_store(&q->head, 1UL);\n"
      "  atomic_fetch_add_explicit(&q->head, 1UL, memory_order_relaxed);\n"
      "  return atomic_load((&q->head)) + "
      "atomic_fetch_add_explicit(&q->head, 2UL, memory_order_relaxed);\n"
      "}\n",
      /* 6: String-literal boolean folding (`!`, `==`, `!=`, `NULL`, `"a" "b"`,
         malformed unfoldable, local `static const`, non-const `static`, chained
         `const int C2 = C1 + E`, duplicate struct-body `typedef`) */
      "enum { E_C = 3 };\n"
      "typedef struct DupB { int a; } DupB;\n"
      "typedef struct DupB { int a; } DupB;\n"
      "static const int B_COMPLEX = !(\"a\" \"b\" == NULL) && (\"x\" != 0 || "
      "(1 && 0));\n"
      "static const int B_UNFOLD = \"a\" + 1 || 0;\n"
      "static int G_NONCONST_B = \"ab\" || 0;\n"
      "const int K_BASE = 2;\n"
      "const int K_SUM = K_BASE + E_C;\n"
      "int f_bfold(void) {\n"
      "  static const int L_STAT_B = \"ab\" || 0;\n"
      "  int arr[K_SUM];\n"
      "  arr[0] = B_COMPLEX + G_NONCONST_B + L_STAT_B + (int)B_UNFOLD;\n"
      "  return arr[0];\n"
      "}\n",
      /* 7: local `BC_LEX_KW_ENTRY`, `REDEF_X`, `#undef`, `g_bkw`, `g_unk` */
      "#define BC_LEX_KW_ENTRY(a, b, c) { .data = (b) | (c), .name = a }\n"
      "#define REDEF_X(a) /* c */ ((a) + \\\n 1) // end\n"
      "#define REDEF_X(a) ((a) + 2)\n"
      "#undef NO_SUCH_MACRO\n"
      "struct Kw { const char *name; int data; };\n"
      "struct Arg { int a; int b; void *subargs; };\n"
      "static const struct Kw g_bkw[] = { { .data = 3, .name = \"w\" } };\n"
      "static struct Arg g_unk = { UNK_TWO(1, 2), .subargs = 0 };\n"
      "void f_l7(int dyn) { struct Kw lkw[] = { BC_LEX_KW_ENTRY(\"if\", 1, "
      "dyn) }; (void)lkw; (void)g_bkw; (void)g_unk; }\n",
      /* 8: local `MAKE_ARG`, `DES_M`, `.arr[1] = dyn`, top-level `const int` */
      "#define MAKE_ARG(a, b) (a), (b)\n"
      "#define DES_M(v) .a = (v), .b = 2\n"
      "struct Arg { int a; int b; void *subargs; };\n"
      "struct TopC { const int cval; const void *const p; int arr[2]; };\n"
      "void f_l8(int dyn, const void *dfa) {\n"
      "  struct Arg lag1 = { MAKE_ARG(dyn, 2), .subargs = 0 };\n"
      "  struct Arg lag2 = { DES_M(dyn) };\n"
      "  struct TopC tc = { .cval = dyn + 1, .p = (const void *)((const char "
      "*)dfa + 1), .arr[1] = dyn };\n"
      "  (void)lag1; (void)lag2; (void)tc;\n"
      "}\n",
      /* 9: `#if 0` & `&g_obj` / `g_arr_d` / `g_fn_ref` in `const_init_expr` */
      "struct Arg { int a; int b; void *subargs; };\n"
      "int g_obj = 1, g_arr_d[2] = { 1, 2 };\n"
      "void g_fn_ref(void);\n"
      "void f_l9(int dyn) {\n"
      "  const void *c_addrs[3] = { &g_obj, g_arr_d, (const void *)g_fn_ref "
      "};\n"
      "  struct Arg c_pp = {\n#if 0\n#if 1\n    dyn,\n#endif\n#else\n    1,\n"
      "#endif\n    2, 0\n  };\n"
      "  (void)c_addrs; (void)c_pp;\n"
      "}\n",
      /* 10: `c_lower_anon_aggregates` + VLA alloca shim under `ISO_C89` */
      "struct AF { union { struct { int q; } fns; }; ;; };\n"
      "struct A8 {\n"
      "  enum { E_A10 = 1 };\n"
      "  union _cdd_anon_0 {\n"
      "    const int ci; int *const cp; int fa, fb : 3;\n"
      "    struct { int q; } *nsp;\n"
      "    struct NamedIn { int nz; } nin;\n"
      "  };\n"
      "};\n"
      "struct A8 *get_a8(void);\n"
      "int f_a10(int n, ...) {\n"
      "  int av[n]; (void)av;\n"
      "  return get_a8()->fa + get_a8()->nin.nz;\n"
      "}\n",
      /* 11: mid-block 2D unsized array & `else if` / `while` compound lits */
      "struct CL8 { int a; int b; };\n"
      "int f_cl11(int c1, int c2, int dyn) {\n"
      "  int x = 1;\n"
      "  x++;\n"
      "  int mat[][2] = { { 1, 2 }, { 3, 4 } };\n"
      "  struct CL8 cc = (struct CL8){ 1, 2 };\n"
      "  struct CL8 cd = (struct CL8){ .b = 2, .a = 1 };\n"
      "  if (c1) x += 1;\n"
      "  else if (c2) return ((struct CL8){ dyn, 2 }).a;\n"
      "  while (c1 > 5) return ((struct CL8){ dyn, 3 }).b;\n"
      "  return x + mat[0][0] + cc.a + cd.b;\n"
      "}\n",
      /* 12: invalid UTF-8 sequences (truncated 2/3/4-byte, overlong C0/E0/F0,
         surrogate ED A0 80, >U+10FFFF F4 90 80 80, valid 3-byte & 4-byte UTF-8)
         plus `#if 0 ... #else ... #endif` inside macro call args */
      "#define CALL_IF0_E(a, b) ((a) + (b))\n"
      "/* \xc2 \xe2\x82 \xf0\x9f\x98 \xc0\x80 \xe0\x80\x80 \xed\xa0\x80 "
      "\xf0\x80\x80\x80 \xf4\x90\x80\x80 \xe2\x82\xac \xf0\x9f\x98\x80 */\n"
      "int f_u8_if0(int a, int b) {\n"
      "  return CALL_IF0_E(a,\n#if 0\n  99\n#else\n  b\n#endif\n  );\n"
      "}\n",
      /* 13: `#define` inside block with function-like macro + recursive object
         macro + `#undef`, multi-declarator mid-block hoisting, local struct
         hoisting, and `for` loop header containing `#ifdef` */
      "int f_mid_pp(int n) {\n"
      "  int z = 0;\n"
      "  z++;\n"
      "#define BASE_LIM 10\n"
      "#define ADD_LIM(x) ((x) + BASE_LIM)\n"
      "  char b1[ADD_LIM(2)], *p1 = b1;\n"
      "#undef BASE_LIM\n"
      "  struct LocS { int v; } ls = { 3 };\n"
      "  for (\n#ifdef F_PP\n  int z = 0;\n#else\n  int z = 1;\n#endif\n"
      "       z < n; z++) p1[0] = (char)(z + ls.v);\n"
      "  return (int)p1[0];\n"
      "}\n",
      /* 14: nested designated `.u.r.lo` & `.arr[1]` on global & local structs,
         typedef'd struct array with dynamic field, and empty `{0}` / `{}` */
      "typedef struct { int lo; int hi; } RngT;\n"
      "typedef struct { int tag; union { RngT r; int raw; } u; int arr[2]; } "
      "WrapT;\n"
      "static WrapT g_wt = { .tag = 1, .u.r.hi = 9, .u.r.lo = 2, .arr[1] = 7 "
      "};\n"
      "int f_wt(int d) {\n"
      "  WrapT lw = { .u.r.hi = d, .u.r.lo = 1, .tag = 2 };\n"
      "  RngT rarr[] = { { .hi = d, .lo = 1 }, { 2, 3 } };\n"
      "  return g_wt.tag + lw.u.r.hi + rarr[0].hi;\n"
      "}\n",
      /* 15: `_Atomic` CAS strong/weak explicit, fetch_sub/or/and/xor/exchange
         in value expression vs statement position on Watcom & MSVC */
      "#include <stdatomic.h>\n"
      "_Atomic int g_cv = 0;\n"
      "int f_cas_ops(int ev, int dv) {\n"
      "  int r = atomic_exchange_explicit(&g_cv, 3, 5) + "
      "atomic_fetch_sub_explicit(&g_cv, 1, 0) + "
      "atomic_fetch_or_explicit(&g_cv, 2, 0) + "
      "atomic_fetch_and_explicit(&g_cv, 7, 0) + "
      "atomic_fetch_xor_explicit(&g_cv, 1, 0);\n"
      "  return r + atomic_compare_exchange_strong_explicit(&g_cv, &ev, dv, "
      "5, 0) + atomic_compare_exchange_weak(&g_cv, &ev, dv);\n"
      "}\n",
      /* 16: `do` unbraced compound literal, `#ifdef` around compound literal,
         nested compound literal inside compound literal, array compound lit */
      "struct PairC { int a; int b; };\n"
      "int take_ia(const int *p) { return p[0]; }\n"
      "int f_cl16(int d) {\n"
      "  int acc = 0;\n"
      "  do acc += ((struct PairC){ d, 1 }).a; while (0);\n"
      "#ifdef CL_BR\n"
      "  acc += ((struct PairC){ d, 2 }).b;\n"
      "#else\n"
      "  acc += take_ia((const int[]){ d, 4 });\n"
      "#endif\n"
      "  return acc;\n"
      "}\n",
      /* 17: UTF-8 continuation edge cases, clean `#define` UTF-8 comment,
         `#ifndef`/`#  if 0` comment/`+ b` hoisted macro call args */
      "#define U8_OK 'a' /* \xc3\xb6 */\n"
      "#define U8_UNC /* \xf6\n"
      "/* \xc2x \xe2x \xe2\x82x \xe0\xa0\x80 \xf0x \xf0\x9fx \xf0\x9f\x98x "
      "\xf0\x90\x80\x80 \xf4\x8f\x80\x80 */\n"
      "#define C17(a, b) ((a) + (b))\n"
      "int f_17(int a, int b) {\n"
      "  int r = C17(a,\n#  if 0 /* c */\n  9,\n#endif\n  b);\n"
      "  r += C17(a\n#ifndef N17\n#ifdef IN17\n  + 1\n#endif\n#endif\n  + b);\n"
      "  return r;\n"
      "}\n",
      /* 18: `__has_include` edge cases (`#ifndef`, non-hi `#ifdef`, bare
         `defined __has_include`, `ws2tcpip.h`, malformed `<unclosed`) */
      "#ifndef __has_include\n#endif\n"
      "#ifdef OTHER__has_include\n#endif\n"
      "#if defined __has_include && defined(__has_include && defined(NO_HI) "
      "&& x_defined(1) && __has_include(<ws2tcpip.h>)\n"
      "int g_hi18 = 1;\n#endif\n"
      "#if __has_include(\"no_q18.h\") || __has_include(bad)\n#endif\n"
      "#if __has_include(<uncl\n#endif\n"
      "#if __has_include(<a.h>\n#endif\n",
      /* 19: `_Atomic` parameter def, fn returning `_Atomic`, multi-decl,
         shadowing `_Atomic` + `volatile *`, enum `(1+2)` shadow, stmt exch */
      "_Atomic int f_ret_at(void);\n"
      "_Atomic int g_m1 = 1, g_m2 = 2;\n"
      "volatile int *g_vp19;\n"
      "enum { E_S1 = (1 + 2), g_m2_en = 4 };\n"
      "int f_at19(_Atomic int p) {\n"
      "  _Atomic int g_m1 = 3;\n"
      "  _Atomic(int) *g_m2 = 0;\n"
      "  (void)g_m2;\n"
      "  atomic_store(&p);\n"
      "  atomic_exchange_explicit(&p, 5, 0);\n"
      "  return atomic_fetch_add_explicit(&(g_m1), 1, 0) + "
      "atomic_fetch_add_explicit(g_vp19, 1, 0);\n"
      "}\n",
      /* 20: Boolean fold parser edge cases, duplicate scalar `typedef`,
         `[[nodiscard]] STATIC inline` proto, `case K:`, `= (S){1}`, `1.5/0` */
      "typedef int dup_s20_t;\n"
      "typedef int dup_s20_t;\n"
      "#define MY_NST foo_nst\n"
      "struct S20 { int x; };\n"
      "struct S20 g_s20 = (struct S20){ 1 };\n"
      "static const int B_P1 = (\"a\" + 1) || 0;\n"
      "static const int B_P2 = \"a\" || g_s20.x;\n"
      "static const int B_P3 = \"a\" || ;\n"
      "[[nodiscard]] STATIC inline int inl_p20(void);\n"
      "MY_NST inline int inl_n20(void);\n"
      "inline int (*g_ifp20)(void);\n"
      "const int K20 = 7;\n"
      "double f_20(int v) {\n"
      "  switch (v) { case K20: return 1.5 / 0; default: return 0.0; }\n"
      "}\n",
      /* 21: Mid-block 5-param `#define` with string/char + `#  undef`, `#x`,
         arity mismatch, `M0()`, `MV(a,...)`, nested parens, 1D `(1+2)` array */
      "int f_21(int d) {\n"
      "  int z = 1; z++;\n"
      "#define LP *\n"
      "  int LP hlp = 0;\n"
      "#define M0() 1\n"
      "#define MV(a, ...) (a)\n"
      "#define M5(a,b,c,d,e) (\"s\\\"1\"[0] + 'a' + (a)+(b)+(c)+(d)+(e))\n"
      "#define MHASH(x) #x\n"
      "#define M2A(a, b) ((a) + (b))\n"
      "#define MN(x) ((x) + 1)\n"
      "  char b21[M5(1,2,3,4,5) + MHASH(1) + M2A(1) + MN((1+2)) + M0()];\n"
      "#  undef M5\n"
      "#  undef NO_M21\n"
      "  int a21[] = { (1 + 2), d };\n"
      "  return (int)b21[0] + a21[0] + MV(1, 2) + (hlp != 0);\n"
      "}\n",
      /* 22: Union non-first designator, nested `.u = { .r = { ... } }`,
         `[1].b = d`, `[40]` multi-grow, `struct C22 const`, 2D field array */
      "typedef struct { int a, b; } P2;\n"
      "union U2 { int a; double b; };\n"
      "struct C2 { const int *p; const int c1, c2; int bf:2; int m[2][2]; "
      "P2 s; union U2 u; };\n"
      "static struct C2 gu = { .u.b = 1.5 };\n"
      "static struct C2 gp = { 0, 1, 2, 1, {{1,2},{3,4}}, {.b=2,.a=1} };\n"
      "static P2 gi[42] = { [0] = {1,2}, [40] = { .b = 9, .a = 2 } };\n"
      "int f2(int d) {\n"
      "  struct C2 const vc = { .p = 0, .c1 = d, .bf = 1, "
      ".m = {{d,1},{2,3}}, .m[0][1] = d };\n"
      "  P2 la[2] = { [1].b = d };\n"
      "  return gu.c1 + gp.c1 + gi[0].a + vc.c1 + la[1].b;\n"
      "}\n",
      /* 23: File-scope `&(S){...}` compound literal, `case (1):` + ternary `:`
         + `if ((S){...}.a)` + dual unbraced `if` + inner `for` redecl/other */
      "struct C23P { int a; int b; };\n"
      "struct C23P *g_pcl23 = &(struct C23P){ .b = 2, .a = 1 };\n"
      "int *g_acl23 = (int[2]){ 5, 6 };\n"
      "int f_23(int c, int d) {\n"
      "  int i = 1, r = 0; (void)i;\n"
      "  for (int i = 0; i < 2; i++) { for (int i; i < 1; i++) r++; "
      "for (int j = 0; j < 1; j++) r += j; r += i; }\n"
      "  if (((struct C23P){ d, 0 }).a) r++;\n"
      "  if (c) return ((struct C23P){ d, 1 }).a + ((struct C23P){ d, 2 }).b;\n"
      "  switch (c) { case (1): r = 1; r += c ? 0 : ((struct C23P){ d, 3 }).a; "
      "}\n"
      "  return r + g_pcl23->a + g_acl23[0];\n"
      "}\n",
      /* 24: `c_low_is_const_init_expr` (`#if  0`/`#elif`, enum, fn def, upper),
         unknown sub-struct `{ .x = { d, 2 } }` & `{ { d, 2 } }`, `lc_fn` */
      "#define MA(a, b) (a), (b)\n"
      "enum { EC = 2 };\n"
      "void gf(void) {}\n"
      "struct U4;\n"
      "struct W4 { int a; int b; void *p; };\n"
      "static struct W4 gw = { MA((1+2), 3), .p = 0 };\n"
      "static struct W4 gl = { lf(1, 2), .p = 0 };\n"
      "int f4(int d) {\n"
      "  struct W4 c1 = { EC, EU, (void *)gf };\n"
      "  struct W4 c2 = {\n#if  0\n    d,\n#elif 1\n    1,\n#endif\n    2, "
      "0};\n"
      "  struct ND u1 = { .x = { d, 2 } };\n"
      "  struct ND u2 = { { d, 2 } };\n"
      "  (void)c1; (void)c2; (void)u1; (void)u2; (void)gw; (void)gl;\n"
      "  return 0;\n"
      "}\n",
      /* 25: Sub-struct `.s = { .b=2, .a=1 }`, `*volatile` & non-const `,`
         fields, typedef-shadowed var `P25 P25 = {...}`, local `#if` array */
      "typedef struct P25 { int a, b; } P25;\n"
      "struct C25 { int *volatile vp; int n1, n2; P25 s; };\n"
      "static struct C25 gs25 = { .s = { .b = 2, .a = 1 } };\n"
      "int f25(int d) {\n"
      "  struct C25 vc = { .vp = 0, .n2 = d };\n"
      "  P25 P25 = { .b = d, .a = 1 };\n"
      "  int lpp[] = {\n#ifdef F\n    d,\n#elif 1\n    d + 1,\n#else\n    0,\n"
      "#endif\n    2 };\n"
      "  return gs25.n1 + vc.n2 + P25.a + lpp[0];\n"
      "}\n",
      /* 26: Mid-block 2D array, `(1+2)` 1D array, `#ifdef` pointer array */
      "int f26(void) {\n"
      "  int x = 1;\n"
      "  x++;\n"
      "  int m2d[2][2] = {{1, 2}, {3, 4}};\n"
      "  int ep[1] = {(1 + 2)};\n"
      "  char *pa[2] = {\n#ifdef F\n    \"a\",\n#endif\n    \"b\"};\n"
      "  return x + m2d[0][0] + ep[0] + (int)pa[0][0];\n"
      "}\n",
      /* 27: `#define M( )`, CRLF continuation, `BAD_EM`, trailing `MA27` */
      "#define MSP( ) 1\n"
      "#define MCR(a,\\\r\nb) (a)+\\\r\n(b) // c\n"
      "#define BAD_EM(a) { .x = a } + 0\n"
      "#define MA27(a, b) (a), (b)\n"
      "struct S27 { int x; };\n"
      "struct W27 { int *u; int a, b; };\n"
      "static struct S27 ga27[] = { BAD_EM(1) };\n"
      "static struct W27 gw27 = { .u = 0, MA27(1, 2) };\n"
      "int f27a(void) { return MSP() + MCR(1, 2) + ga27[0].x + gw27.a; }\n",
      /* 28: Unknown field struct `{ { d, 2 } }`, `#undef` first, local td */
      "struct U27;\n"
      "struct S27b { int x; };\n"
      "struct HW27 { struct U27 sub; };\n"
      "int f27b(int d) {\n"
      "  typedef int ltd27;\n"
      "  struct S27b lt = { (ltd27)1 };\n"
      "  struct HW27 hu = { { d, 2 } };\n"
      "  int x = 1; x++;\n"
      "#define LA27 1\n#define LB27 2\n#undef LA27\n"
      "  int y = LB27;\n"
      "  (void)lt; (void)hu;\n"
      "  return x + y;\n"
      "}\n",
      /* 28: Hygiene `#define` `/`+`*x`, boolean fold `&& 1` / `0 || 0`,
         `const` fold `sizeof` + `s.K`/`p->K` + `-1.0/0.0` contexts */
      "#pragma p\n"
      "typedef int td_pp28;\n"
      "#define U_DIV28 1 / 2 /* \xf6 *x */\n"
      "#define CM_CH28 'x' + sizeof(int)\n"
      "static const int B_AND28 = \"a\" && 1;\n"
      "static const int B_OR28 = 0 || 0 || \"a\";\n"
      "static const int B_B28 = \"a\" | 12;\n"
      "const int SZ28 = sizeof(int);\n"
      "struct S28 { int SZ28; };\n"
      "double h28(double a, double b);\n"
      "double f28(int n, struct S28 *sp) {\n"
      "  int arr[CM_CH28]; (void)arr;\n"
      "  switch (n) { case sp->SZ28: case (*sp).SZ28: case 1: break; }\n"
      "  h28(-1.0 / 0.0, n - 1.0 / 0.0);\n"
      "  return -1.0 / 0.0;\n"
      "}\n",
      /* 30: `_Atomic` struct/typeof-ptr/ptr-ptr/multi-decl/shadows */
      "struct SA29 { int v; };\n"
      "union UA29 { int u; };\n"
      "_Atomic struct SA29 g_sa29;\n"
      "_Atomic(__typeof__(int) *) g_tp29;\n"
      "_Atomic int a29 = (1+2), *ap29, af29(void), (ag29), ah29;\n"
      "void fp29(register int a[static 2], _Atomic int b[static 2], "
      "union UA29 c[static 2], enum { EP29 } d[static 2]);\n"
      "int f29a(int n) {\n"
      "  typedef int vtd29[n];\n"
      "  volatile int a29 = 0; volatile int *ap29 = 0; int *ah29 = 0;\n"
      "  (void)a29; (void)ap29; (void)ah29;\n"
      "  return 0;\n"
      "}\n",
      /* 31: `_Atomic` CAS partial args, `{}`/`lbl:` stmt fetch, `int **` exch
       */
      "_Atomic(int *) g_pp29;\n"
      "_Atomic int ag31;\n"
      "int f29b(void) {\n"
      "  atomic_custom_fn(1);\n"
      "  atomic_compare_exchange_weak(&g_pp29);\n"
      "  atomic_compare_exchange_weak(&g_pp29, 0);\n"
      "  { atomic_fetch_add_explicit(&ag31, 1, 0); }\n"
      "  lbl: atomic_fetch_add_explicit(&ag31, 1, 0);\n"
      "  return (int)(atomic_exchange_explicit(&g_pp29, 0, 0) != 0);\n"
      "}\n"};
  size_t mi;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;

  for (mi = 0; mi < sizeof(k_mc) / sizeof(k_mc[0]); mi++) {
    int mode_k;
    for (mode_k = 0; mode_k < 2; mode_k++) {
      memset(&cfg, 0, sizeof(cfg));
      if (mi == 1 || mi == 15 || mi == 18 || mi == 19) {
        cfg.target_profile = (mode_k == 0) ? CDD_TARGET_PROFILE_WATCOM
                                           : CDD_TARGET_PROFILE_MSVC_LEGACY;
        cfg.msvc_ver = 1300;
        cfg.target_c89 = 1;
      } else if (mi == 2 || mi == 4 || mi == 12 || mi == 17) {
        cfg.target_profile = (mode_k == 0) ? CDD_TARGET_PROFILE_MSVC_MODERN
                                           : CDD_TARGET_PROFILE_ISO_C99;
      } else if (mi == 3) {
        cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
        cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
        cfg.vla_mode =
            (mode_k == 0) ? CDD_VLA_MODE_HYBRID : CDD_VLA_MODE_ALLOCA;
      } else if (mi == 10) {
        cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
        cfg.target_c89 = 1;
      } else {
        cfg.target_profile = (mode_k == 0) ? CDD_TARGET_PROFILE_WATCOM
                                           : CDD_TARGET_PROFILE_ISO_C89;
      }

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_mc[mi]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

#ifdef CDD_BUILD_TESTS
      if (mode_k == 0 || (mi == 3 && mode_k == 1)) {
        int fi;
        int tot_mc_steps;
        for (fi = 1; fi <= 500; fi++) {
          int rem;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_mc[mi]), &tree));
          g_gnu_malloc_fail = fi;
          g_cdd_last_alloc_err = cdd_transform_c_lowering(tree, &cfg);
          rem = g_gnu_malloc_fail;
          g_gnu_malloc_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (rem > 0)
            break;
        }
        for (fi = 1; fi <= 500; fi++) {
          int rem;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_mc[mi]), &tree));
          g_gnu_replace_fail = fi;
          g_cdd_last_alloc_err = cdd_transform_c_lowering(tree, &cfg);
          rem = g_gnu_replace_fail;
          g_gnu_replace_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (rem > 0)
            break;
        }
        for (fi = 1; fi <= 500; fi++) {
          int rem;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_mc[mi]), &tree));
          g_cdd_alloc_fail = fi;
          g_cdd_last_alloc_err = cdd_transform_c_lowering(tree, &cfg);
          rem = g_cdd_alloc_fail;
          g_cdd_alloc_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (rem > 0)
            break;
        }
        if (mi == 0 || mi == 2) {
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(k_mc[mi]), &tree));
          g_cdd_step_fail = 100000;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
          tot_mc_steps = 100000 - g_cdd_step_fail;
          g_cdd_step_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          for (fi = 1; fi <= tot_mc_steps; fi++) {
            ASSERT_EQ(CDD_C_SUCCESS,
                      cdd_cst_parse(az_span_create_from_str(k_mc[mi]), &tree));
            g_cdd_step_fail = fi;
            g_cdd_last_alloc_err = cdd_transform_c_lowering(tree, &cfg);
            g_cdd_step_fail = 0;
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
            tree = NULL;
          }
        } else {
          ASSERT_EQ(CDD_C_SUCCESS, test_c_low_sweep_phases(k_mc[mi], &cfg, 1));
        }
      }
#endif
    }
  }

  PASS();
}

/**
 * @brief Part 2 of exhaustive syntactic branch-completion and fault-injection
 * coverage for C3 lowering helpers and edge constructs.
 *
 * @return Greatest test result.
 */
TEST test_c_lowering_repro_branch_and_fault_completion_p2(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;

  /* Direct helper coverage for >512-byte `c_low_sb_append_len` growth and
     `c_low_find_stmt_end` edge cases */
  {
    struct c_low_strbuf_t sb;
    char big_chunk[600];
    size_t se_out = 0;
    memset(&sb, 0, sizeof(sb));
    memset(big_chunk, 'a', sizeof(big_chunk));
    ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_append_len(&sb, "x", 0));
    ASSERT_EQ(CDD_C_SUCCESS,
              c_low_sb_append_len(&sb, big_chunk, sizeof(big_chunk)));
    ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_free(&sb));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("if (c) a = 1; else b = 2;"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS,
              c_low_find_stmt_end(tree->base_tokens->tokens,
                                  tree->base_tokens->size,
                                  tree->base_tokens->size, &se_out));
    ASSERT_EQ(CDD_C_SUCCESS,
              c_low_find_stmt_end(tree->base_tokens->tokens, 0,
                                  tree->base_tokens->size, &se_out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Exhaustive `c_low_find_stmt_end`, `c_low_slice_text`, and shared helper
       edge cases */
    {
      static const char *const k_se_cases[] = {
          "#pragma x\ncase 1 + 2: default: lbl: x = 1;",
          "if (a) x = 1;\n#pragma p\nelse y = 2;",
          "if;",
          "if",
          "if (1",
          "if (a) x = 1;",
          "while;",
          "for",
          "for (1",
          "case;",
          "case",
          "do x = 1;\n#pragma p\nwhile (0);",
          "do x = 1; while (0);",
          "do x = 1;",
          "do x = 1; y = 2;",
          "void f(void) { a = 1 ) }"};
      size_t si;
      size_t out_sz = 0;
      int out_b = 0;
      char tiny[3];
      for (si = 0; si < sizeof(k_se_cases) / sizeof(k_se_cases[0]); si++) {
        size_t start_i =
            (si + 1 == sizeof(k_se_cases) / sizeof(k_se_cases[0])) ? 6 : 0;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_se_cases[si]), &tree));
        ASSERT_EQ(CDD_C_SUCCESS,
                  c_low_find_stmt_end(tree->base_tokens->tokens, start_i,
                                      tree->base_tokens->size, &se_out));
        ASSERT_EQ(CDD_C_SUCCESS, c_low_slice_text(tree->base_tokens->tokens, 0,
                                                  tree->base_tokens->size, tiny,
                                                  sizeof(tiny)));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                c_low_slice_text(NULL, 0, 0, tiny, sizeof(tiny)));

      ASSERT_EQ(1, C_LOW_IS_ID_START('a'));
      ASSERT_EQ(1, C_LOW_IS_ID_START('_'));
      ASSERT_EQ(0, C_LOW_IS_ID_START('1'));
      ASSERT_EQ(1, C_LOW_IS_ID_CHAR('9'));
      ASSERT_EQ(1, C_LOW_IS_ID_CHAR('_'));
      ASSERT_EQ(0, C_LOW_IS_ID_CHAR(' '));
      ASSERT_EQ(CDD_C_SUCCESS, c_low_skip_hspace(" \t", 0, 2, &out_sz));
      ASSERT_EQ(2U, out_sz);
      ASSERT_EQ(CDD_C_SUCCESS, c_low_skip_hspace(" \tx", 0, 3, &out_sz));
      ASSERT_EQ(2U, out_sz);
      ASSERT_EQ(CDD_C_SUCCESS, c_low_has_word_at("foo", 3, 0, "foo", &out_b));
      ASSERT_EQ(1, out_b);
      ASSERT_EQ(CDD_C_SUCCESS, c_low_has_word_at("fo", 2, 0, "foo", &out_b));
      ASSERT_EQ(0, out_b);
      ASSERT_EQ(CDD_C_SUCCESS, c_low_has_word_at("bar", 3, 0, "foo", &out_b));
      ASSERT_EQ(0, out_b);
      ASSERT_EQ(CDD_C_SUCCESS, c_low_has_word_at("xfoo", 4, 1, "foo", &out_b));
      ASSERT_EQ(0, out_b);
      ASSERT_EQ(CDD_C_SUCCESS, c_low_has_word_at("foox", 4, 0, "foo", &out_b));
      ASSERT_EQ(0, out_b);
      ASSERT_EQ(CDD_C_SUCCESS, c_low_has_word_at(" foo ", 5, 1, "foo", &out_b));
      ASSERT_EQ(1, out_b);
      ASSERT_EQ(CDD_C_SUCCESS, c_low_scan_quoted("\"a\\\"b\"", 0, 6, &out_sz));
      ASSERT_EQ(6U, out_sz);
      ASSERT_EQ(CDD_C_SUCCESS, c_low_scan_quoted("\"abc", 0, 4, &out_sz));
      ASSERT_EQ(4U, out_sz);
      ASSERT_EQ(CDD_C_SUCCESS, c_low_scan_quoted("\"ab\\", 0, 4, &out_sz));
      ASSERT_EQ(4U, out_sz);

      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str("((x)) [a[0]] (u"), &tree));
      ASSERT_EQ(CDD_C_SUCCESS,
                c_low_find_matching_delim(tree->base_tokens->tokens, 0,
                                          tree->base_tokens->size, &out_sz));
      ASSERT_EQ(4U, out_sz);
      ASSERT_EQ(CDD_C_SUCCESS,
                c_low_find_matching_delim(tree->base_tokens->tokens, 5,
                                          tree->base_tokens->size, &out_sz));
      ASSERT_EQ(10U, out_sz);
      ASSERT_EQ(CDD_C_SUCCESS,
                c_low_find_matching_delim(tree->base_tokens->tokens, 11,
                                          tree->base_tokens->size, &out_sz));
      ASSERT_EQ(tree->base_tokens->size, out_sz);
      ASSERT_EQ(CDD_C_SUCCESS,
                c_low_tok_eq(&tree->base_tokens->tokens[2], "x", &out_b));
      ASSERT_EQ(1, out_b);
      ASSERT_EQ(CDD_C_SUCCESS,
                c_low_tok_eq(&tree->base_tokens->tokens[2], "y", &out_b));
      ASSERT_EQ(0, out_b);
      ASSERT_EQ(CDD_C_SUCCESS,
                c_low_tok_eq(&tree->base_tokens->tokens[2], "xy", &out_b));
      ASSERT_EQ(0, out_b);
      ASSERT_EQ(CDD_C_SUCCESS, c_low_tok_starts_with(
                                   &tree->base_tokens->tokens[2], "x", &out_b));
      ASSERT_EQ(1, out_b);
      ASSERT_EQ(CDD_C_SUCCESS, c_low_tok_starts_with(
                                   &tree->base_tokens->tokens[2], "y", &out_b));
      ASSERT_EQ(0, out_b);
      ASSERT_EQ(
          CDD_C_SUCCESS,
          c_low_tok_starts_with(&tree->base_tokens->tokens[2], "xy", &out_b));
      ASSERT_EQ(0, out_b);
      tree->base_tokens->tokens[0].length = 0;
      ASSERT_EQ(CDD_C_SUCCESS,
                c_low_next_code_tok(tree->base_tokens->tokens, 0,
                                    tree->base_tokens->size, &out_sz));
      ASSERT_EQ(1U, out_sz);
      tree->base_tokens->tokens[0].length = 1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Sticky `sb.err` propagation test */
    memset(&sb, 0, sizeof(sb));
    sb.err = CDD_C_ERROR_MEMORY;
    ASSERT_EQ(CDD_C_ERROR_MEMORY, c_low_sb_append(&sb, "abc"));
    ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_free(&sb));

#ifdef CDD_BUILD_TESTS
    /* Trailing EOF comment UTF-8 sanitization fault percolation */
    {
      cdd_transform_config_t tr_cfg;
      memset(&tr_cfg, 0, sizeof(tr_cfg));
      tr_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      ASSERT_EQ(CDD_C_SUCCESS,
                test_c_low_sweep_phases("int g_tr_u; /* \xf6 */", &tr_cfg, 0));
    }
#endif
  }

  /* Pipeline `(struct S){}` through GNU + C_LOWERING (hits `" char _pad; }"`)
   */
  {
    char *out = NULL;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "struct S { int x; }; void f(struct S *r) { *r "
                                "= (struct S){}; }\n"),
                            &tree));
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_transform_pipeline(tree, CDD_PASS_GNU | CDD_PASS_C_LOWERING, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "_pad") == NULL);
    free(out);
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* Quoted `__has_include` in CWD without `include_dirs` + `modern` array of
     mixed positional+designated struct elements */
  {
    FILE *fh = fopen("c3_cwd_hi_tmp.h", "wb");
    ASSERT(fh != NULL);
    fputs("int ok_cwd;\n", fh);
    fclose(fh);
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#if __has_include(\"c3_cwd_hi_tmp.h\")\nint "
                                "x;\n#endif\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    remove("c3_cwd_hi_tmp.h");

    {
      static const char *const k_mod_mix =
          "struct R { int lo; int hi; };\n"
          "struct W { int t; struct R r; int a[2]; };\n"
          "struct A { int a; int b; };\n"
          "void f(void) {\n"
          "  struct A arr[] = { { 1, .b = 2 }, { [0] = 9 },\n"
          "#ifdef M\n{ 3, 4 }\n#endif\n};\n"
          "  struct W w = {\n#ifdef M\n1,\n#endif\n .r.lo = 2, .a[0] = 3 };\n"
          "  int ia[3] = { [1] = 5 };\n"
          "  (void)arr; (void)w; (void)ia;\n}\n";
      int fk;
      int tot_mm = 60;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
#ifdef CDD_BUILD_TESTS
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_mod_mix), &tree));
      g_cdd_step_fail = 100000;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      tot_mm = 100000 - g_cdd_step_fail;
      g_cdd_step_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
#endif
      for (fk = 0; fk <= tot_mm; fk++) {
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_mod_mix), &tree));
#ifdef CDD_BUILD_TESTS
        g_cdd_step_fail = fk;
#endif
        g_cdd_last_alloc_err = cdd_transform_c_lowering(tree, &cfg);
#ifdef CDD_BUILD_TESTS
        g_cdd_step_fail = 0;
#endif
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }

    /* Watcom `__has_include` with `include_dirs` (empty + valid) & DEFAULT+c89
       `c_lower_anon_aggregates` (>16 fields + typedef + `arr[0][1].f`) */
    {
      const char *inc_dirs[2];
      struct c_low_strbuf_t an_sb;
      int fk;
      inc_dirs[0] = "";
      inc_dirs[1] = ".";
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
      cfg.include_dirs = inc_dirs;
      cfg.num_include_dirs = 2;
      for (fk = 0; fk <= 500; fk++) {
        cdd_c_error_t frc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str(
                          "#if __has_include(<no_such_c3_hdr.h>)\n#endif\n"),
                      &tree));
#ifdef CDD_BUILD_TESTS
        g_cdd_step_fail = fk;
#endif
        frc = cdd_transform_c_lowering(tree, &cfg);
#ifdef CDD_BUILD_TESTS
        g_cdd_step_fail = 0;
#endif
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        if (fk > 0 && frc == CDD_C_SUCCESS)
          break;
      }

      {
        struct c_low_strbuf_t an_sbs[3];
        size_t ai;
        int di;
        memset(an_sbs, 0, sizeof(an_sbs));
        for (di = 0; di < 18; di++) {
          ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_append(&an_sbs[0], "#define D_"));
          ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_append_int(&an_sbs[0], di));
          ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_append(&an_sbs[0], " 1\n"));
        }
        ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_append(&an_sbs[0], "#define m_ovl "));
        for (di = 0; di < 105; di++)
          ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_append(&an_sbs[0], "a"));
        ASSERT_EQ(CDD_C_SUCCESS,
                  c_low_sb_append(&an_sbs[0],
                                  "\nvoid f_ov(void) { int ov[m_ovl]; }\n"));

        ASSERT_EQ(CDD_C_SUCCESS,
                  c_low_sb_append(
                      &an_sbs[1],
                      "struct SubT { int z; };\n"
                      "typedef struct BigAn {\n#pragma p\n"
                      "  enum { E_BA = 1 };\n"
                      "  union { int f0,f1,f2,f3,f4,f5,f6,f7,f8,f9,f10,f11,f12,"
                      "f13,f14,f15,f16; struct SubT *sp; int : 0; int ar[2]; "
                      "struct { int q; } (*fp_ns)(int), ns1[2], ns2; "
                      "};\n#pragma end\n} BigAn;\n"
                      "int use_ba(BigAn *m, int *idx, void *vp) {\n"
                      "  return m[idx[0]].f16 + ((BigAn *)vp)->ns2.q;\n}\n"));

        ASSERT_EQ(CDD_C_SUCCESS,
                  c_low_sb_append(&an_sbs[2],
                                  "struct BigNm { union { struct { int q; } "));
        for (di = 0; di < 98; di++)
          ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_append(&an_sbs[2], "x"));
        ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_append(&an_sbs[2], "; int "));
        for (di = 0; di < 98; di++)
          ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_append(&an_sbs[2], "y"));
        ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_append(&an_sbs[2], "; }; };\n"));
        ASSERT_EQ(
            CDD_C_SUCCESS,
            c_low_sb_append(&an_sbs[2], "int g_lng[2]; void flng(void){ int "));
        for (di = 0; di < 130; di++)
          ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_append(&an_sbs[2], "z"));
        ASSERT_EQ(CDD_C_SUCCESS,
                  c_low_sb_append(&an_sbs[2], "[2] = { [0] = 1 }; }\n"));

        memset(&cfg, 0, sizeof(cfg));
        cfg.target_profile = CDD_TARGET_PROFILE_DEFAULT;
        cfg.target_c89 = 1;
        for (ai = 0; ai < 3u; ai++) {
          for (fk = 1; fk <= 60; fk++) {
            int rem = 0;
            ASSERT_EQ(
                CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(an_sbs[ai].data), &tree));
#ifdef CDD_BUILD_TESTS
            g_gnu_malloc_fail = fk;
#endif
            g_cdd_last_alloc_err = cdd_transform_c_lowering(tree, &cfg);
#ifdef CDD_BUILD_TESTS
            rem = g_gnu_malloc_fail;
            g_gnu_malloc_fail = 0;
#endif
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
            tree = NULL;
            if (rem > 0)
              break;
          }
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(an_sbs[ai].data), &tree));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
#ifdef CDD_BUILD_TESTS
          ASSERT_EQ(CDD_C_SUCCESS,
                    test_c_low_sweep_phases(an_sbs[ai].data, &cfg, 0));
#endif
          ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_free(&an_sbs[ai]));
        }
        memset(&an_sb, 0, sizeof(an_sb));
      }
      ASSERT_EQ(CDD_C_SUCCESS, c_low_sb_free(&an_sb));

      /* Truncated EOF UTF-8 comments + C23 `nullptr`/`constexpr` edge cases +
         `ISO_C99 + target_c89` + `DEFAULT + target_c89 + msvc_ver` +
         `CDD_VLA_MODE_MALLOC` 2D `#ifdef` + `AWM` CAS without `<stdatomic.h>`
       */
      {
        static const char *const k_extra_cov[] = {
            "//\xc2",
            "//\xe0",
            "//\xf0",
            "{}",
            "struct S { union { int a; }; };",
            "struct S { union _cdd_anon_9 { int a; } u; };",
            "#define U_UNTERM /* \xf6",
            "constexpr int g_cx0 = 1;",
            "int g_np_eof = nullptr",
            "typedef int my_np_td; typedef my_np_td nullptr;\n"
            "void f(void) { char *nullptr = 0; (void)nullptr; }",
            "typedef int my_np_td2;\n"
            "void f(void) { my_np_td2 nullptr = 0; (void)nullptr; }",
            "enum",
            "void f(const * [static 2]);",
            "_Atomic int g_cas_awm; void f(int e) { "
            "(void)atomic_compare_exchange_weak(&g_cas_awm, &e, 1); }",
            "void f(int n) {\n#ifdef X\n  int m[n][4]; (void)m;\n#endif\n}",
            "struct S { int x; } a = { .x = 1 } + 0;",
            "struct S { int x; } a = { .x = 1 }, b"};
        size_t ei;
        for (ei = 0; ei < sizeof(k_extra_cov) / sizeof(k_extra_cov[0]); ei++) {
          memset(&cfg, 0, sizeof(cfg));
          if (ei == 13) {
            cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
            cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
          } else if (ei == 14) {
            cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
            cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
            cfg.vla_mode = CDD_VLA_MODE_MALLOC;
          } else if (ei == 4) {
            cfg.target_profile = CDD_TARGET_PROFILE_DEFAULT;
            cfg.target_c89 = 1;
            cfg.msvc_ver = 1200;
          } else if (ei == 5) {
            cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
            cfg.target_c89 = 1;
          } else {
            cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
          }
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_extra_cov[ei]), &tree));
          g_cdd_last_alloc_err = cdd_transform_c_lowering(tree, &cfg);
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
        }
      }

      /* Exhaustive micro-branch sweep for remaining modern & legacy edges */
      {
        static const char *const k_mod_br[] = {
            "#define U_TR /* \xf6 */ 1\n#define U_SL /* \xf6 */\n",
            "#ifdef __has_include_next\n#endif\n"
            "#if __has_include(<stdio.h>) && defined\n#endif\n",
            "#if defined(__has_include\n#endif\n"
            "#if defined(__has_include x\n#endif\n",
            "#if __has_include\n#endif\n"
            "#if __has_include(\n#endif\n",
            "#if __has_include(<uncl\\\nosed)\n#endif\n"
            "#if __has_include(<stdio.h>\n#endif\n"
            "#if __has_include(<stdio.h> x)\n#endif\n",
            "#define C17(a, b) ((a) + (b))\n"
            "int f(int a, int b) { return C17(\n#if\n1,\n#endif\n"
            "#if 2\n1,\n#endif\n#if 0 /\n1,\n#endif\n#if 0 // c\n1,\n#endif\n"
            "#if 0 /* c */\n1,\n#endif\n#if 10\n1,\n#endif\na, b); }\n",
            "#define C17(a, b) ((a) + (b))\n"
            "int f(int a, int b) { return C17(a\n#ifdef X\n#if 0\n, b\n"
            "#endif\n#endif\n) + C17(a\n#ifdef X\n, b\n#endif\n); }\n",
            "#define C17(a, b) ((a) + (b))\n"
            "int f(int a, int b) { return C17(a\n#ifdef X\n+ 1\n#endif\n, b)"
            " + C17(\n#ifdef X\na\n#else\nb\n#endif\n+ 1); }\n",
            "fn_kr(\n#ifdef X\na\n#endif\n) { return 0; }\n",
            "#define C17(a) (a)\nvoid f(void) { int x = C17(\n#ifdef X\n1); }",
            "#define C17(a) (a)\nvoid f(void) { int x = C17(\n#ifdef X\n"
            "#ifndef Y\n1\n#elif 1\n2\n#else\n3\n#endif\n#endif\n); }\n",
            "#define C17(a) (a)\nvoid f(void) { int x = C17(\n#endif\n"
            "#ifdef X\n1\n#endif\n); }\n",
            "struct S { union _cdd_anon_9 *p; };\n",
            "#define empty_cm\n#define bad_cm(a\n#define str_cm "
            "sizeof(\"ab\")\n"
            "#define ch_cm ('x' + 1)\n"
            "int f(void) { int a[empty_cm]; int b[bad_cm]; int c[str_cm]; "
            "int d[ch_cm]; return a[0] + b[0] + c[0] + d[0]; }\n",
            "_Atomic int ag;\nint **g_raw_pp;\nvoid f(void) {\n"
            "  { _Atomic int eb = 0; (void)eb; }\n"
            "  (void)atomic_fetch_add_explicit(&eb, 1, 0);\n"
            "  (void)atomic_fetch_add_explicit(&lb, 1, 0);\n"
            "  { _Atomic int lb = 0; (void)lb; }\n"
            "  if (1) {} atomic_fetch_add_explicit(&ag, 1, 0);\n}\n",
            "_Atomic int ag, ((ag_p2));\nint **g_raw_pp;\nvoid f(void) {\n"
            "  enum {\n#pragma p\n E1, E2 };\n"
            "  int volatile *ag = 0; (void)ag;\n"
            "  (void)atomic_fetch_add_explicit(, 1, 0);\n"
            "  (void)atomic_fetch_add_explicit(*g_raw_pp, 1, 0);\n"
            "  (void)atomic_fetch_add_explicit(g_raw_pp, 1, 0);\n}\n",
            "_Atomic int ag;\nvoid f(void) {\n"
            "  (void)atomic_fetch_add_explicit(&, 1, 0);\n"
            "  (void)atomic_fetch_add_explicit(&123, 1, 0);\n"
            "  (void)atomic_fetch_add_explicit(123, 1, 0);\n"
            "  (void)atomic_fetch_add_explicit(+, 1, 0);\n"
            "  atomic_exchange(&ag, 2); atomic_load();\n}\n",
            "#define S\n#define MY_PREF_EX static\n#define MY_ST_KW static\n"
            "MY_PREF inline int f1(void) { return 0; }\n"
            "MY_ST_KW inline int f2(void) { return 0; }\n",
            "static const int BU2 = (\"a\" + 1) || 0;\n"
            "static const int BU3 = (\"a\" || 1)->x;\n"
            "static const int BU4 = \"a\" | 0;\n"
            "static const int BU5 = \"a\" | \"bc\";\n",
            "const imp0 = 1; int const ic2 = 2; int bad_td(typedef int x);\n",
            "double h28(double a, double b);\n"
            "void f(void) { h28(0.0, -1.0 / 0.0); }\n"};
        static const char *const k_trunc_br[] = {
            "#define C17(a) (a)\nint g = C17(\n#ifdef X\n1\n#endif\n);",
            "int f(void) { int d[sizeof + 1]; return d[0]; }",
            "_Atomic int ag; void f(void) { int ag; }",
            "_Atomic int ag; void f(void) { atomic_load(&ag); }",
            "static const int BU1 = (\"a\" || 0);",
            "void g_ns(void) { static const int nsemi = 1; }",
            "const int KC = 1; void h(int v) { switch (v) { case KC: ; } }",
            "struct A1 { union { int fa; }; }; struct Tag;",
            "struct A1 { union { int fa; }; }; void f(struct A1 s){ s.fa; }",
            "struct P { int a; int b; }; static struct P ge = { .a = 999, "
            ".b = 2 }; static int ga[] = { [0] = 999, [1] = 2 }; "
            "int f(int d) { int x = 1; x++; int tr[2] = { 999, 1 }; "
            "struct P lp = { .a = 999, .b = d }; "
            "return ((int[]){ d, 999, 2 })[0] + tr[0] + lp.b; }",
            "struct P { int a; int b; }; static struct P gd = { .a + 1, "
            ".b = 2 }; void f(int d) { struct P ld = { .a = d, .b = d }; "
            "(void)ld; }",
            "typedef struct { union { int x; }; } TdA;"};
        static const char *const k_leg_br[] = {
            "struct A_rt { union RealU { int fa; }; };\n"
            "struct A8 { union { int fa; }; };\n"
            "typedef struct { union { int x; }; } *PtrAnonTd;\n"
            "struct Wrap { struct A8 in; };\n"
            "union OU { int y; };\nunion OU g_ou;\n"
            "int f(struct Wrap *wp, struct Wrap w) {\n"
            "  struct A8 a0 = { .fa = 1 };\n"
            "  struct OtherS { int y; } os = { 0 };\n"
            "  int iv = 0;\n"
            "  return w.in.fa + wp->in.fa + a0.fa + os.fa + g_ou.fa + iv.fa + "
            "undecl_v.fa;\n}\n",
            "int BZ_API(fn)(void) { return 0; }\n"
            "struct C23P { int a; int b; };\n"
            "void fn_before(void) {}\n"
            "struct C23P *gp_af = &(struct C23P){ .b = 2, .a = 1 };\n",
            "struct C23P { int a; int b; };\nstruct W { struct C23P r; };\n"
            "int f(int c, int d) {\n"
            "  int r = 0;\n  lbl_cl: r += ((struct C23P){ d, 4 }).a;\n"
            "  for (; c < 1; c++) r += ((struct C23P){ d, 1 }).a;\n"
            "  switch (c) r += ((struct C23P){ d, 2 }).a;\n"
            "  return r + ((struct W){ { 0 } }).r.a;\n}\n",
            "struct C23P { int a; int b; };\n"
            "int f(int d) {\n"
            "  int r = ((struct C23P){ [0] = { d } }).a;\n"
            "  (void)(struct NeverDecl){ .a = d };\n"
            "  (void)(union NeverDecl){ d };\n  return r;\n}\n",
            "union UA29 { int u; };\n"
            "void f(void) {\n"
            "  int i = 1; (void)i;\n"
            "  for (union UA29 u = {0}; 0; ) { (void)u; }\n"
            "  for (int *const p = 0; p; ) {}\n"
            "  for (int i = 0; i < 1; i++) { if (0) for; for (i = 0; 0; ) {} "
            "}\n"
            "  for (int i = 0; i < 1; i++) { for (int i, j = 0; i < 1; "
            "i++){}}\n"
            "  for (int i = 0; i < 1; i++) { for (int k = (i); k < 1; k++){}}\n"
            "}\n",
            "#define M_UNCL2(a, \n#define M_CRO(a)\\\r\nb\n"
            "#define M_STR(a,b) { #a, b }\n"
            "void f(void) {\n  int x = 1; x++;\n"
            "#define ONLY_LM 1\n#undef ONLY_LM\n"
            "#define L_EMP\n  int L_EMP hx = 1;\n"
            "#define LF(x) (x)\n  int a_lf[LF]; int a_lf2[LF + 1];\n"
            "#define LC1 LC2\n#define LC2 LC3\n#define LC3 LC4\n"
            "#define LC4 LC5\n#define LC5 2\n  int a_lc[LC1];\n"
            "  (void)hx; (void)a_lf; (void)a_lf2; (void)a_lc;\n}\n",
            "int g_cr_ok;\n#define M_CR_EOF 1\\\r",
            "struct P { int a; int b; };\n"
            "void f(void) {\n  int x = 1; x++;\n"
            "  static int hs1 = 1, hs2 = 2;\n  int *const *pp_c = 0;\n"
            "  int ma1[] = { 1, 2 }, ma2 = 3;\n  int u_noeq[];\n"
            "  int u_emp[] = {\n#ifdef F\n#endif\n  };\n"
            "  struct P lp1[1] = { { 1, 2 } };\n"
            "  (void)hs1; (void)hs2; (void)pp_c; (void)ma1; (void)ma2;\n"
            "  (void)u_noeq; (void)u_emp; (void)lp1;\n}\n",
            "typedef int T1; typedef T1 T2; typedef T2 T3; typedef T3 T4;\n"
            "typedef T4 T5; typedef T5 T6; typedef T6 T7; typedef T7 T8;\n"
            "typedef T8 T9; typedef int ArrTd[2]; typedef int TArr;\n"
            "void f(int d) {\n"
            "  T9 v9 = { d }; ArrTd at = { d, 2 }; TArr TArr[2] = { [0] = 1 "
            "};\n"
            "  (void)v9; (void)at; (void)TArr;\n}\n",
            "struct P { int a; }; typedef struct P *PtrP;\n"
            "struct TagAttr __declspec(align(8)) { const int c; };\n"
            "struct BF { const int cbf : 2; int const icv; };\n"
            "struct c { struct c *p; const int c; };\n"
            "void f(int d) {\n"
            "  PtrP pp = { (struct P *)d }; struct TagAttr ta = { d };\n"
            "  struct BF bf = { .cbf = d, .icv = d }; struct c sc = { 0, d };\n"
            "  (void)pp; (void)ta; (void)bf; (void)sc;\n}\n",
            "#define MAKE_ARG(a, b) a, b\n"
            "#define OBJ_M fn\n#define ONE_M(x) ((x) + 1)\n"
            "struct OneF { int a; };\nstruct P { int a; int b; };\n"
            "static struct OneF go1 = { MAKE_ARG(1, 2), .a = 1 };\n"
            "static struct P gp1 = { OBJ_M(1), ONE_M(1), .b = 2 };\n"
            "static struct P gp2 = { MAKE_ARG(1), UNK_M(, 1), .b = 2 };\n",
            "#define KW_B(x) { (x), 2 }\n#define U_SEC(x) { .second = (x) }\n"
            "#define KW_CALL(x) { CALL(x), .b = 1 }\n"
            "struct P { int a; int b; };\n"
            "union U { int first; int second; };\n"
            "static struct P gp3 = { KW_B(1), .b = 3 };\n"
            "static struct P gp4 = { .a = 0, KW_B(1) };\n"
            "static struct P gkw[] = { KW_CALL(1), KW_CALL(2) };\n"
            "static union U gua2[] = { { .second = 2 }, U_SEC(2) };\n",
            "#define OBJ_E 1\n#define FN_NB(x) (x)\n#define FN_ND(x) { (x), 1 "
            "}\n"
            "#define FN_NE(x) { .5, (x) }\n"
            "typedef int Arr2[2];\nstruct UnkU;\n"
            "struct HasTdA { Arr2 a; int b; };\n"
            "struct HasUnk { struct UnkU u; int b; };\n"
            "static struct HasTdA g_hta = { .a = { 1, 2 }, .b = 3 };\n"
            "static struct HasUnk g_hu = { .u.x = 1, .b = 2 };\n",
            "#define OBJ_E 1\n#define FN_NB(x) (x)\n#define FN_ND(x) { (x), 1 "
            "}\n"
            "#define FN_NE(x) { .5, (x) }\n"
            "struct FixArrS { int a[2]; int b; };\n"
            "struct P { int a; int b; };\n"
            "static struct FixArrS g_fa = { .b = 2 };\n"
            "static struct P g_ar[] = { [[maybe_unused]] { .b = 2, .a = 1 }, "
            "UNDEF_M(1), OBJ_E(1), FN_NB(1), FN_ND(1), FN_NE(1), 1 + 2 };\n",
            "struct Arg { int a; int b; int c; };\n"
            "struct P { int a; int b; };\n"
            "static struct P p0 = { 1, 2 };\n"
            "static struct Arg g_u3 = { UNK_TWO(1, 2), .b = 2 };\n"
            "static struct P g_ne = { .a, .b = 2 };\n"
            "static int g_bdot[] = { .x = 1 };\n"
            "static int g_big[] = { [0] = 1, [70000] = 2 };\n"
            "static struct P g_ng[] = { [0] = p0 };\n",
            "#define MAKE_ARG(a, b) (a), (b)\n#define OBJ_M fn\n"
            "#define ONE_M(x) ((x) + 1)\n#define KW_B(x) { (x), 2 }\n"
            "struct P { int a; int b; };\nint fn(int x);\n"
            "void f(int d) {\n"
            "  int m2[2][2] = { [0] = { 0 }, { d, 1 }, { 0 } };\n"
            "  int am[] = { MAKE_ARG(d, 2) };\n"
            "  int afn[] = { fn(1) + 2, fn(1) + fn(2) };\n"
            "  struct P p1 = { KW_B(d) };\n"
            "  struct P p2 = { OBJ_M(d), ONE_M(d) };\n"
            "  struct P p3 = { MAKE_ARG(d), .b = d };\n"
            "  (void)m2; (void)am; (void)afn; (void)p1; (void)p2; (void)p3;\n"
            "}\n",
            "#define MAKE_ARG(a, b) (a), (b)\n"
            "struct OneF { int a; };\nstruct P { int a; int b; };\n"
            "struct UnkS;\nstruct HasU { struct UnkS u; struct P s; };\n"
            "union U { int f; int s; };\n"
            "void f(int d) {\n"
            "  struct OneF o1 = { MAKE_ARG(d, 2) };\n"
            "  union U u1 = { MAKE_ARG(d, 2) };\n"
            "  struct HasU hu = { .u = { .a = d }, .s = { 0 } };\n"
            "  int asz[sizeof(struct { int x; })] = { [0] = 1 };\n"
            "  (void)o1; (void)u1; (void)hu; (void)asz;\n}\n",
            "struct P { int a; int b; };\n"
            "void f(int d) {\n"
            "  static struct P ls = { 1, 2 };\n"
            "  struct P a = { 1, 2 }, b = { 3, 4 }, c = { .b = 2, .a = 1 };\n"
            "  int *const acp[2] = { [1] = 0 };\n"
            "  struct P c_pp = {\n#if 0\n#pragma p\n#ifndef X\n  d,\n#else\n"
            "  d,\n#endif\n#elif 1\n#if 1\n  1,\n#endif\n#endif\n  2 };\n"
            "  (void)ls; (void)a; (void)b; (void)c; (void)acp; (void)c_pp;\n"
            "}\n",
            "struct P { int a; int b; };\nstruct P g_ps;\n"
            "int g_o = 1;\nint g_a[2] = { 1, 2 };\n"
            "int gf(void) { return 0; }\n"
            "void f(int d) {\n"
            "  const int *c_amp[1] = { &g_o };\n"
            "  struct P c_e0 = { (&g_ps)->a, 0 };\n"
            "  struct P c_e1 = { 1 == g_o, 0 };\n"
            "  struct P c_e2 = { 1 + g_o, 0 };\n"
            "  struct P c_e3 = { g_a[0], gf() };\n"
            "  struct P c_e4 = { MixedId, sizeof d };\n"
            "  (void)c_amp; (void)c_e0; (void)c_e1; (void)c_e2; (void)c_e3; "
            "(void)c_e4;\n}\n",
            "struct C23P { int a; int b; };\nstruct W { struct C23P r; };\n"
            "void f(int d) {\n"
            "  struct W w = { .r = {\n#ifdef F\n    1,\n#endif\n    2 } };\n"
            "  struct C23P sp = {\n#ifdef F\n    .a = 1,\n#endif\n    .b = "
            "2};\n"
            "  struct C23P lc[] = {\n#ifdef F\n    { .a = 1 },\n#endif\n"
            "    { .a = 2 } };\n"
            "  struct C23P la[] = {\n#ifdef F\n    [0] = { .a = 1 }\n#endif\n"
            "  };\n"
            "  int lnc[] = {\n#ifdef F\n    d\n#endif\n  };\n"
            "  int lpp_n[] = {\n#ifndef F\n    d\n#endif\n  };\n"
            "  (void)w; (void)sp; (void)lc; (void)la; (void)lnc; (void)lpp_n;\n"
            "}\n",
            "struct D { double a; int b; };\nunion UM { int a; double b; };\n"
            "void f(struct D d0) {\n"
            "  struct D da[] = { d0, { .5, .b = 2 }, { .a + 1, .b = 2 } };\n"
            "  union UM ua[] = { { 1, .b = 2.0 } };\n"
            "  (void)da; (void)ua;\n}\n"};
        size_t bi;
        memset(&cfg, 0, sizeof(cfg));
        cfg.target_profile = CDD_TARGET_PROFILE_DEFAULT;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("int g_def0;\n"), &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;

        for (bi = 0; bi < sizeof(k_mod_br) / sizeof(k_mod_br[0]); bi++) {
          memset(&cfg, 0, sizeof(cfg));
          cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
          if (cdd_cst_parse(az_span_create_from_str(k_mod_br[bi]), &tree) ==
              CDD_C_SUCCESS) {
            g_cdd_last_alloc_err = cdd_transform_c_lowering(tree, &cfg);
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
            tree = NULL;
          }
        }
        for (bi = 0; bi < sizeof(k_trunc_br) / sizeof(k_trunc_br[0]); bi++) {
          size_t cut;
          memset(&cfg, 0, sizeof(cfg));
          if (bi >= 7) {
            cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
            cfg.target_c89 = 1;
          } else {
            cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
          }
          for (cut = 1; cut <= 5; cut++) {
            size_t orig_sz;
            ASSERT_EQ(
                CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_trunc_br[bi]), &tree));
            orig_sz = tree->base_tokens->size;
            if (orig_sz > cut) {
              size_t tk_i;
              for (tk_i = orig_sz - cut; tk_i < orig_sz; tk_i++) {
                cdd_trivia_t *tr =
                    tree->base_tokens->tokens[tk_i].leading_trivia;
                while (tr) {
                  cdd_trivia_t *nxt = tr->next;
                  C_CDD_FREE(tr);
                  tr = nxt;
                }
                tree->base_tokens->tokens[tk_i].leading_trivia = NULL;
                tr = tree->base_tokens->tokens[tk_i].trailing_trivia;
                while (tr) {
                  cdd_trivia_t *nxt = tr->next;
                  C_CDD_FREE(tr);
                  tr = nxt;
                }
                tree->base_tokens->tokens[tk_i].trailing_trivia = NULL;
              }
              tree->base_tokens->size = orig_sz - cut;
            }
            g_cdd_last_alloc_err = cdd_transform_c_lowering(tree, &cfg);
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
            tree = NULL;
          }
          /* Also test last delimiter mutated/wiped in-place without truncation
           */
          {
            size_t ti;
            ASSERT_EQ(
                CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_trunc_br[bi]), &tree));
            for (ti = tree->base_tokens->size; ti-- > 0;) {
              enum cdd_token_kind_t tk = tree->base_tokens->tokens[ti].kind;
              if (bi == 1 && tk == CDD_TOKEN_PLUS) {
                tree->base_tokens->tokens[ti].kind = CDD_TOKEN_RBRACKET;
                break;
              }
              if (bi == 4 && tk == CDD_TOKEN_RPAREN) {
                tree->base_tokens->tokens[ti].length = 0;
                break;
              }
              if (bi == 8 && tk == CDD_TOKEN_IDENTIFIER) {
                int eq_tk = 0;
                ASSERT_EQ(
                    CDD_C_SUCCESS,
                    c_low_tok_eq(&tree->base_tokens->tokens[ti], "fa", &eq_tk));
                if (eq_tk) {
                  size_t wk;
                  for (wk = ti; wk < tree->base_tokens->size; wk++)
                    tree->base_tokens->tokens[wk].length = 0;
                  break;
                }
              }
              if (bi == 9 && tk == CDD_TOKEN_NUMBER) {
                int eq_tk = 0;
                ASSERT_EQ(CDD_C_SUCCESS,
                          c_low_tok_eq(&tree->base_tokens->tokens[ti], "999",
                                       &eq_tk));
                if (eq_tk) {
                  tree->base_tokens->tokens[ti].length = 0;
                  continue;
                }
              }
              if (bi == 10 && tk == CDD_TOKEN_IDENTIFIER) {
                int eq_tk = 0;
                ASSERT_EQ(
                    CDD_C_SUCCESS,
                    c_low_tok_eq(&tree->base_tokens->tokens[ti], "a", &eq_tk));
                if (eq_tk &&
                    tree->base_tokens->tokens[ti - 1].kind == CDD_TOKEN_DOT) {
                  tree->base_tokens->tokens[ti].kind = CDD_TOKEN_NUMBER;
                  continue;
                }
              }
              if (bi < 8 && (tk == CDD_TOKEN_RPAREN || tk == CDD_TOKEN_COLON ||
                             (bi == 5 && tk == CDD_TOKEN_SEMICOLON))) {
                tree->base_tokens->tokens[ti].kind = CDD_TOKEN_PLUS;
                break;
              }
            }
            g_cdd_last_alloc_err = cdd_transform_c_lowering(tree, &cfg);
            for (ti = 0; ti < tree->base_tokens->size; ti++) {
              if (tree->base_tokens->tokens[ti].length == 0 &&
                  tree->base_tokens->tokens[ti].start != NULL) {
                if (tree->base_tokens->tokens[ti].kind == CDD_TOKEN_RPAREN)
                  tree->base_tokens->tokens[ti].length = 1;
              }
            }
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
            tree = NULL;
          }
        }
        for (bi = 0; bi < sizeof(k_leg_br) / sizeof(k_leg_br[0]); bi++) {
          memset(&cfg, 0, sizeof(cfg));
          if (bi + 1 == sizeof(k_leg_br) / sizeof(k_leg_br[0])) {
            cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
          } else {
            cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
            cfg.target_c89 = 1;
          }
          if (cdd_cst_parse(az_span_create_from_str(k_leg_br[bi]), &tree) ==
              CDD_C_SUCCESS) {
            g_cdd_last_alloc_err = cdd_transform_c_lowering(tree, &cfg);
            ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
            tree = NULL;
          }
        }
        /* Deep >64 nested block compound literal (`brace_d > 64`) */
        {
          char deep_cl[512];
          size_t dp = 0;
          int di;
          dp += (size_t)CDD_SNPRINTF(deep_cl + dp, sizeof(deep_cl) - dp,
                                     "struct DpS { int a; }; void f_dp(void) ");
          for (di = 0; di < 66; di++)
            deep_cl[dp++] = '{';
          dp += (size_t)CDD_SNPRINTF(
              deep_cl + dp, sizeof(deep_cl) - dp,
              " int v = (struct DpS){ 1 }.a; if (v) v = 0; ");
          for (di = 0; di < 66; di++)
            deep_cl[dp++] = '}';
          deep_cl[dp] = '\0';
          memset(&cfg, 0, sizeof(cfg));
          cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
          cfg.target_c89 = 1;
          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(deep_cl), &tree));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
        }
      }
    }
  }

  /* Targeted branch completion for remaining legacy/modern edge conditions */
  {
    static const char *const k_extra_c89[] = {
        "#define M_CR \\\r1\n#define M_TAB 2\t\n"
        "int g_arr[2];\nvoid h0(void) {}\nint *gp_cl = (int[]){ 1, 2 };\n"
        "#pragma p\nint *gp_cl2 = (int[]){ 3, 4 };\n"
        "static int g_sb0 = !\"a\";\nstatic int g_sb1 = !!\"a\";\n"
        "static int g_sb2 = !\"a\" &\n&\"b\";\n"
        "void f_unm(int [static restrict 4]);\n"
        "void f_c89_ex(int a[static restrict 4], int x) {\n"
        "  int w0_cl = [[maybe_unused]] (1);\n"
        "  int *pa[1] = { g_arr };\n"
        "  const int ci_v = 1;\n"
        "  switch (x) { case }\n"
        "  (void)a; (void)pa; (void)ci_v; (void)w0_cl;\n"
        "  (void)g_sb0; (void)g_sb1; (void)g_sb2;\n}\n",
        "/* \xED\xA0\x80 \xED\x9F\xBF */\n"
        "#define M_SURR 1 // \xED\xA0\x80 \\\n2\n"
        "int typedef nullptr;\n"
        "typedef int MyAt;\n"
        "_Atomic int g_at;\n"
        "void f_at_ex(int b) {\n"
        "#pragma p\n"
        "  atomic_fetch_add_explicit(&g_at, 1, 0);\n"
        "  lbl_at: atomic_exchange(&g_at, 2);\n"
        "  atomic_store(&g_at, b=1);\n"
        "  atomic_exchange(&g_at);\n"
        "  { _Atomic int la = 0; { int volatile la = 1; (void)la; } }\n"
        "  { _Atomic MyAt ma = 1; ma++; }\n"
        "}\n"};
    size_t ei;
    for (ei = 0; ei < sizeof(k_extra_c89) / sizeof(k_extra_c89[0]); ei++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      cfg.target_c89 = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_extra_c89[ei]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str(
                          "void f_ms_r(int a[static restrict 4]) { (void)a; }\n"
                          "struct Outer { union }"),
                      &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Unnamed `[static restrict N]` parameter under non-MSVC C99/default */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void f_unm99(int [static restrict 4]);\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, NULL));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Out-of-range low token pointer (`tk < base`) in `c_low_node_tok_bounds`
     */
    {
      cdd_token_t *orig_base;
      cdd_token_t *arena;
      size_t n_toks;
      size_t ti;
      cdd_cst_node_t *fn_n;
      cdd_cst_node_t *blk_n = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "void f_bnds(void) { int a[2] = {1, 2}; }\n"),
                              &tree));
      orig_base = tree->base_tokens->tokens;
      n_toks = tree->base_tokens->size;
      arena = (cdd_token_t *)malloc((n_toks + 1) * sizeof(cdd_token_t));
      ASSERT(arena != NULL);
      memcpy(&arena[1], orig_base, n_toks * sizeof(cdd_token_t));
      fn_n = tree->root->children[0].val.node;
      for (ti = 0; ti < fn_n->num_children; ti++) {
        if (fn_n->children[ti].kind == CDD_CST_CHILD_TOKEN &&
            fn_n->children[ti].val.token >= orig_base &&
            fn_n->children[ti].val.token < orig_base + n_toks) {
          fn_n->children[ti].val.token =
              &arena[1 + (size_t)(fn_n->children[ti].val.token - orig_base)];
        } else if (fn_n->children[ti].kind == CDD_CST_CHILD_NODE) {
          size_t bi;
          blk_n = fn_n->children[ti].val.node;
          for (bi = 0; bi < blk_n->num_children; bi++) {
            if (blk_n->children[bi].kind == CDD_CST_CHILD_TOKEN &&
                blk_n->children[bi].val.token >= orig_base &&
                blk_n->children[bi].val.token < orig_base + n_toks) {
              blk_n->children[bi].val.token =
                  &arena[1 +
                         (size_t)(blk_n->children[bi].val.token - orig_base)];
            } else if (blk_n->children[bi].kind == CDD_CST_CHILD_NODE) {
              cdd_cst_node_t *st_n = blk_n->children[bi].val.node;
              size_t si;
              for (si = 0; si < st_n->num_children; si++) {
                if (st_n->children[si].kind == CDD_CST_CHILD_TOKEN &&
                    st_n->children[si].val.token >= orig_base &&
                    st_n->children[si].val.token < orig_base + n_toks) {
                  st_n->children[si].val.token =
                      &arena[1 + (size_t)(st_n->children[si].val.token -
                                          orig_base)];
                }
              }
            }
          }
        }
      }
      ASSERT(blk_n != NULL && blk_n->num_children > 0 &&
             blk_n->children[0].kind == CDD_CST_CHILD_TOKEN);
      arena[0] = *blk_n->children[0].val.token;
      blk_n->children[0].val.token = &arena[0];
      tree->base_tokens->tokens = &arena[1];
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      cfg.target_c89 = 1;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      tree->base_tokens->tokens = orig_base;
      free(arena);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Final 8 GCC 16 line/branch edges in c_lowering_legacy & modern */
    {
      int sf_step;
      static const char *const k_sf_final[] = {
          "struct P_rg { int a, b; };\n"
          "void f_rg_sf(int v) { struct P_rg a[2] = { [1] = { v, 2 } }; "
          "(void)a; }\n",
          "void f_sz_sf(int n, int a[sizeof(n)], int b[sizeof n]);\n"};
      size_t sfi;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      cfg.target_c89 = 1;
      for (sfi = 0; sfi < sizeof(k_sf_final) / sizeof(k_sf_final[0]); sfi++) {
        for (sf_step = 1; sf_step < 600; sf_step++) {
          cdd_c_error_t s_rc;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_sf_final[sfi]), &tree));
          g_cdd_step_fail = sf_step;
          s_rc = cdd_transform_c_lowering(tree, &cfg);
          g_cdd_step_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (s_rc == CDD_C_SUCCESS)
            break;
        }
      }

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "static int g_sb_f = !\"a\" && \"b\";\n"
                                  "void f_unm89(int [static __restrict 4]);\n"
                                  "_Atomic int g_at_nf;\n"
                                  "void f_mx_sub(int v) {\n"
                                  "  int s = 0;\n"
                                  "  UNK_QUAL bool = 1;\n"
                                  "  atomic_exchange(unk_at_ptr, 1);\n"
                                  "  s++;\n"
                                  "  int x = v, a[1][2] = { { v, 1 } };\n"
                                  "  (void)x; (void)a; (void)g_sb_f;\n"
                                  "}\n"),
                              &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      /* External `-I` header with inline function scope (`ch->ast_node ==
         NULL`) and struct definition (`agg_sym->decl_node == NULL`) with
         `const` value
         + `*const` pointer fields (`jq` `locfile.h` + `sed` `regex_internal.h`
         regressions), plus hoisted `static` decl containing `#if`/`#endif`
         (`jq` Bison `parser.c` regression) with OOM/step-fail sweep */
      {
        char ext_hdr[128];
        char main_tu[640];
        const char *inc_dirs_ext[1];
        FILE *hfp = NULL;
        int pp_fk;
        CDD_SNPRINTF(ext_hdr, sizeof(ext_hdr), "ext_jq_like_%lu.h",
                     (unsigned long)rand());
#if defined(_MSC_VER) && !defined(__INTEL_COMPILER)
        fopen_s(&hfp, ext_hdr, "wb");
#else
        hfp = fopen(ext_hdr, "wb");
#endif
        ASSERT(hfp != NULL);
        fputs("struct ExtLoc { const int start; int end; "
              "const void *const dfa; const int bf : 2; };\n"
              "static __inline int ext_helper(int v) { int k = v + 1; "
              "return k; }\n",
              hfp);
        fclose(hfp);
        inc_dirs_ext[0] = ".";
        CDD_SNPRINTF(
            main_tu, sizeof(main_tu),
            "#include \"%s\"\n"
            "static const struct ExtLoc k_unk = {-1, -1, 0, 0};\n"
            "void f_ext_loc(int a, const void *p) {\n"
            "  struct ExtLoc loc = { .start = a, .end = a + 1, .dfa = p };\n"
            "  static int yyloc_def\n#if 1\n  = 42\n#endif\n  ;\n"
            "  (void)loc; (void)k_unk; (void)yyloc_def;\n"
            "}\n",
            ext_hdr);
        memset(&cfg, 0, sizeof(cfg));
        cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
        cfg.target_c89 = 1;
        cfg.include_dirs = inc_dirs_ext;
        cfg.num_include_dirs = 1;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(main_tu), &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_reparse_in_place(tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
        remove(ext_hdr);

        for (pp_fk = 1; pp_fk <= 60; pp_fk++) {
          cdd_c_error_t p_rc;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void g_pp(void);\n"
                                "void f_pp_h(void) { g_pp(); static int s\n"
                                "#if 1\n= 1\n#endif\n; (void)s; }\n"),
                            &tree));
          g_gnu_malloc_fail = pp_fk;
          p_rc = cdd_transform_c_lowering(tree, &cfg);
          g_gnu_malloc_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (p_rc == CDD_C_SUCCESS)
            break;
        }
        for (pp_fk = 1; pp_fk <= 300; pp_fk++) {
          cdd_c_error_t p_rc;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "void g_pp(void);\n"
                                "void f_pp_h(void) { g_pp(); static int s\n"
                                "#if 1\n= 1\n#endif\n; (void)s; }\n"),
                            &tree));
          g_cdd_step_fail = pp_fk;
          p_rc = cdd_transform_c_lowering(tree, &cfg);
          g_cdd_step_fail = 0;
          ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
          tree = NULL;
          if (p_rc == CDD_C_SUCCESS)
            break;
        }
      }
    }
  }

  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_C_LOWERING_REPRO_FAULTS_H */
