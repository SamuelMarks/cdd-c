/**
 * @file test_testable.h
 * @brief Exhaustive unit, CLI batch, and OOM/step fault-injection tests for
 * `CDD_PASS_TESTABLE` (`src/transformers/testable/testable.c`).
 */
#ifndef TEST_TESTABLE_H
#define TEST_TESTABLE_H

/* clang-format off */
#include <greatest.h>
#include "c_cdd/memory.h"
#include "c_cdd/safe_crt.h"
#include "c_str_span.h"
#include "cdd_cst_transform.h"
#include "classes/emit/cdd_cst_emit.h"
#include "classes/parse/cdd_cst_parser.h"
#include "functions/parse/fs.h"
#include "routes/parse/cli_cst.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Joins short C89 line literals (< 509 chars each) into `buf`.
 *
 * @param[in] lines Array of NUL-terminated line strings.
 * @param[in] nlines Number of entries in `lines`.
 * @param[out] buf Destination character buffer.
 * @param[in] cap Capacity of `buf` in bytes.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_INVALID_ARGUMENT on overflow.
 */
static NO_DISCARD cdd_c_error_t tst_test_join_lines(const char *const *lines,
                                                    size_t nlines, char *buf,
                                                    size_t cap) {
  size_t i;
  size_t pos = 0u;
  for (i = 0u; i < nlines; i++) {
    size_t len = strlen(lines[i]);
    if (pos + len + 1u > cap) {
      return CDD_C_ERROR_INVALID_ARGUMENT;
    }
    memcpy(buf + pos, lines[i], len);
    pos += len;
  }
  buf[pos] = '\0';
  return CDD_C_SUCCESS;
}

/**
 * @brief Invokes a CLI `main(int, char **)` handler using mutable stack copies
 * of `args` without `-Wcast-qual` casts.
 *
 * @param[in] fn CLI entry point to call.
 * @param[in] n Argument count (max 24).
 * @param[in] args Constant string argument array.
 * @return Error code returned by `fn`.
 */
static NO_DISCARD cdd_c_error_t tst_test_invoke_cli(
    cdd_c_error_t (*fn)(int, char **), size_t n, const char *const *args) {
  char storage[24][128];
  char *av[24];
  size_t i;
  cdd_c_error_t rc;
  if (n > 24u) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  for (i = 0u; i < n; i++) {
    CDD_STRCPY(storage[i], sizeof(storage[i]), args[i]);
    av[i] = storage[i];
  }
  rc = fn((int)n, av);
  if (rc != CDD_C_SUCCESS) {
    return rc;
  }
  return CDD_C_SUCCESS;
}

/**
 * @brief Tests file-scope and hoisted function-local `static` mutable state
 * discovery, `#if`/`#elif`/`#else` guard preservation, include-guard skipping,
 * `static const` companion snapshot generation, and `--reset-helper-call`.
 *
 * @return Greatest test status.
 */
TEST test_testable_reset_and_local_statics(void) {
  static const char *const k_src_lines[] = {
      "#ifndef SAMPLE_UNIT_H\n",
      "#define SAMPLE_UNIT_H\n",
      "#define SECOND_IN_GUARD 1\n",
      "#else\n",
      "#endif\n",
      "#else\n",
      "#define TOP_NO_FRAME 1\n",
      "#pragma once\n",
      "#ifndef NOT_A_GUARD\n",
      "#define DIFFERENT_SYM 1\n",
      "#endif\n",
      "#ifndef LONG_GUARD_NAME_XYZ\n",
      "#define SHRT\n",
      "#endif\n",
      "#ifndef PFX_GUARD\n",
      "#define PFX_GUARD_EXTRA 1\n",
      "#endif\n",
      "#ifndef VAL_GUARD_H\n",
      "#define VAL_GUARD_H 1\n",
      "#endif\n",
      "typedef int my_idx_t;\n",
      "extern \"C\" { int ext_c_blk_v; }\n",
      "(paren_top_proto)(int *);\n",
      "void abs_proto(int *);\n",
      "void proto_post_macro(int) PROTO_POST_MAC;\n",
      "int (*)(int);\n",
      "static int post_macro_id UNUSED_TAG = 1;\n",
      "static void (*fp_with_arg)(int cb_a) = 0;\n",
      "static void (*fp_nested)(void (*inner_cb)(int)) = 0;\n",
      "struct forward_only;\n",
      "int\n",
      "#ifdef EMPTY_DECL_SPEC_PP\n",
      "#endif\n",
      ";\n",
      "enum { K_ENUM_ONLY = 4 };\n",
      "extern int uninit_ext;\n",
      "extern int init_ext = 11;\n",
      "static int __cdd_init_already = 1;\n",
      "static __attribute int bare_attr_arr[2] = { 1, 2 };\n",
      "static implicit_c89_arr[2] = { 7, 8 };\n",
      "static int\n",
      "#ifdef SNAP_SPEC_PP\n",
      "#endif\n",
      "snap_pp_arr[2] = { 10, 20 };\n",
      "static int eq_paren_top = (1 + 2);\n",
      "static const int k_ro_int = 7;\n",
      "static const char *const k_ro_names[] = { \"a\", \"b\" };\n",
      "static void (*const k_ro_fp)(int) = 0;\n",
      "static char const *read_mode = \"r\";\n",
      "static void (*mut_fp)(int) = 0;\n",
      "static int\n",
      "#ifdef SPLIT_DECL_PP\n",
      "#endif\n",
      "plain_bss, init_scalar\n",
      "#ifdef SPLIT_INIT_PP\n",
      "#endif\n",
      "= 42\n",
      "#ifdef TRAIL_INIT_PP\n",
      "#endif\n",
      ", *ptr_bss;\n",
      "static const char *ptr_arr_bss[2];\n",
      "static my_idx_t td_bss;\n",
      "struct out_s { int fd; int local_cache; const char *name; };\n",
      "static struct out_s zero_br1 = { 0 };\n",
      "static struct out_s zero_br2 = { 0, };\n",
      "static struct out_s zero_br3 = {};\n",
      "__attribute__((aligned(8))) static struct special_s {\n",
      "  const char *path;\n",
      "  int mode;\n",
      "} specials[] = { { \"/dev/stdin\", 1 }, { 0, 0 } };\n",
      "static struct { int x; int y; } anon_agg = { 3, 4 }, anon_agg2 = { 5, 6 "
      "};\n",
      "static char mode_str[8] = \"rb\";\n",
      "#  ifdef OUTER_PP\n",
      "#    ifdef MID_PP\n",
      "#      ifdef INNER_PP\n",
      "static int nested_pp_v = 6;\n",
      "#      endif\n",
      "#    endif\n",
      "#  endif\n",
      "#if ('\\n' == 10) && (8 / 2 == 4)\n",
      "static int div_esc_pp_v = 1;\n",
      "#endif\n",
      "#if CR_ONLY_A \\\r",
      "    && CR_ONLY_B\r",
      "static int cr_only_mode = 7;\n",
      "#endif\n",
      "#if CRLF_A \\\r\n",
      "    && CRLF_B\r\n",
      "static int crlf_mode = 8;\n",
      "#endif\n",
      "#if O_BINARY /* comment */ \\\n",
      "    && ENABLE_BIN\n",
      "static int binary_mode = 1;\n",
      "static int binary_extra = 2;\n",
      "#elif defined(ALT_A) // line comment\n",
      "static int alt_a_mode = 3;\n",
      "#elif ALT_B\n",
      "static int alt_b_mode = 4;\n",
      "#else\n",
      "static int text_mode = 5;\n",
      "#endif\n",
      "#ifdef FEATURE_X\n",
      "static int feat_x;\n",
      "#endif\n",
      "#ifndef NO_FEAT_Y\n",
      "static int feat_y = 9;\n",
      "#endif\n",
      "static void release_append_queue(void) { plain_bss = 0; }\n",
      "int knr_add(a) int a; { return a + 1; }\n",
      "int run_step(struct out_s *o) {\n",
      "  static struct out_s local_cache;\n",
      "  static const int local_ro = 99;\n",
      "  static void local_fn_proto(void);\n",
      "  static int multi_loc1 = 1, multi_loc2 = 2;\n",
      "  static int (*)(int);\n",
      "  static int;\n",
      "  static struct { int u; } untagged_loc = { 1 };\n",
      "  static int loc_paren_eq\n",
      "#ifdef LOC_DECL_PP\n",
      "#endif\n",
      "  = (1 == 1);\n",
      "  { static int blk_scoped_s = 3; blk_scoped_s += untagged_loc.u + "
      "multi_loc1 + multi_loc2 + loc_paren_eq; }\n",
      "#ifdef LOCAL_PP\n",
      "  static int local_hits = 5;\n",
      "  local_hits++;\n",
      "#endif\n",
      "  local_cache.fd = o->fd + o->local_cache + local_ro;\n",
      "  return local_cache.fd;\n",
      "}\n",
      "#endif\n"};
  static const cdd_key_val_t k_helpers[] = {{"execute", "release_append_queue"},
                                            {"*", "ext_global_reset"},
                                            {NULL, "null_stem_helper"},
                                            {"", "empty_stem_helper"},
                                            {"execute", NULL},
                                            {"other_tu", "never_called_helper"},
                                            {"", ""}};
  char src_buf[8192];
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
  cdd_c_error_t rc;

  /* 1. Invalid / NULL / header-TU / no-op guard paths */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_testable(NULL, NULL));
  {
    cdd_cst_tree_t empty_t;
    memset(&empty_t, 0, sizeof(empty_t));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_transform_testable(&empty_t, NULL));
  }
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("int x;\n"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_testable(tree, NULL));
  memset(&cfg, 0, sizeof(cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_testable(tree, &cfg));
  cfg.emit_reset_fn = "";
  cfg.emit_tu_reset_prefix = "";
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_testable(tree, &cfg));
  cfg.emit_tu_reset = 1;
  cfg.is_header_tu = 1;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_testable(tree, &cfg));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* 2. Node-only tree (`base_tokens == NULL`) & empty token-list TU */
  {
    int step;
    for (step = 0; step <= 25; step++) {
      cdd_c_error_t n_rc;
      tree = (cdd_cst_tree_t *)C_CDD_CALLOC(1u, sizeof(cdd_cst_tree_t));
      ASSERT(tree != NULL);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &tree->root));
      memset(&cfg, 0, sizeof(cfg));
      cfg.emit_tu_reset = 1;
      cfg.tu_stem = "my-sed.unit";
#ifdef CDD_BUILD_TESTS
      if (step > 0) {
        CDD_STEP_FAIL_BEGIN(step);
      }
#endif
      n_rc = cdd_transform_testable(tree, &cfg);
#ifdef CDD_BUILD_TESTS
      CDD_STEP_FAIL_BEGIN(0);
#endif
      if (step == 0) {
        ASSERT_EQ(CDD_C_SUCCESS, n_rc);
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
        ASSERT(strstr(out, "void cdd_testable_reset_my_sed_unit(void);") !=
               NULL);
        free(out);
        out = NULL;
      }
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }
#ifdef CDD_BUILD_TESTS
    for (step = 1; step <= 15; step++) {
      tree = (cdd_cst_tree_t *)C_CDD_CALLOC(1u, sizeof(cdd_cst_tree_t));
      ASSERT(tree != NULL);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &tree->root));
      memset(&cfg, 0, sizeof(cfg));
      cfg.emit_tu_reset = 1;
      g_cdd_alloc_fail = step;
      rc = cdd_transform_testable(tree, &cfg);
      g_cdd_alloc_fail = 0;
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }
#endif
  }

  /* Default `"tu"` stem, empty string options, and EOF preprocessor edge cases
   */
  {
    static const char *const k_pp_eof_cases[] = {
        "#if   ",
        "#if A \\",
        "#if A \\\r",
        "#if 1 /",
        "#if 1 /* unclosed",
        "#   ",
        "#ifndef EOF_G\n#define   ",
        "#ifndef EOF_G2\n#define EOF_G2",
        "static MACRO_NO_SEMI { int a; }\n",
        "void f(void) { static BLK_M { int b; } }\n",
        "int unfinished_eof"};
    static const cdd_key_val_t k_null_stem_h[] = {{"specific", "fn_h"}};
    size_t ci;
    for (ci = 0u; ci < sizeof(k_pp_eof_cases) / sizeof(k_pp_eof_cases[0]);
         ci++) {
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_pp_eof_cases[ci]), &tree));
      memset(&cfg, 0, sizeof(cfg));
      cfg.emit_reset_fn = "";
      cfg.emit_tu_reset_prefix = "";
      cfg.tu_stem = (ci == 0u) ? NULL : "";
      cfg.emit_tu_reset = 1;
      cfg.reset_helper_calls = k_null_stem_h;
      cfg.num_reset_helper_calls = 1u;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_testable(tree, &cfg));
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }
  }

  /* Default `"tu"` stem when `tu_stem == NULL` */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("static int g;\n"), &tree));
  memset(&cfg, 0, sizeof(cfg));
  cfg.emit_tu_reset_prefix = "sed_rst";
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_testable(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "void sed_rst_tu(void)") != NULL);
  free(out);
  out = NULL;
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* 3. Full stateful TU transformation */
  ASSERT_EQ(CDD_C_SUCCESS,
            tst_test_join_lines(k_src_lines,
                                sizeof(k_src_lines) / sizeof(k_src_lines[0]),
                                src_buf, sizeof(src_buf)));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));

  memset(&cfg, 0, sizeof(cfg));
  cfg.tu_stem = "execute";
  cfg.emit_tu_reset_prefix = "sed_testable_reset";
  cfg.reset_helper_calls = k_helpers;
  cfg.num_reset_helper_calls = sizeof(k_helpers) / sizeof(k_helpers[0]);

  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_testable(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

  /* Verify hoisted local statics, companions, guards, and helpers */
  {
    const char *rst_body = strstr(out, "void sed_testable_reset_execute(void)");
    ASSERT(rst_body != NULL);
    ASSERT(strstr(out, "__cdd_static_run_step_local_cache") != NULL);
    ASSERT(strstr(out, "__cdd_static_run_step_local_hits_") != NULL);
    ASSERT(strstr(out, "static const int local_ro = 99;") != NULL);
    ASSERT(strstr(rst_body, "release_append_queue();") != NULL);
    ASSERT(strstr(out, "extern void release_append_queue(void);") == NULL);
    ASSERT(strstr(out, "extern void ext_global_reset(void);") != NULL);
    ASSERT(strstr(rst_body, "ext_global_reset();") != NULL);
    ASSERT(strstr(out, "never_called_helper") == NULL);
    ASSERT(strstr(rst_body, "init_ext = 11;") != NULL);
    ASSERT(strstr(rst_body, "uninit_ext =") == NULL);
    ASSERT(strstr(rst_body, "k_ro_int =") == NULL);
    ASSERT(strstr(out, "k_ro_names") != NULL);
    ASSERT(strstr(out, "__cdd_init_k_ro_names") == NULL);
    ASSERT(strstr(rst_body, "read_mode = \"r\";") != NULL);
    ASSERT(strstr(rst_body, "mut_fp = 0;") != NULL);
    ASSERT(strstr(rst_body, "plain_bss = 0;") != NULL);
    ASSERT(strstr(rst_body, "init_scalar = 42;") != NULL);
    ASSERT(strstr(rst_body, "ptr_bss = 0;") != NULL);
    ASSERT(strstr(rst_body, "memset(&ptr_arr_bss, 0, sizeof(ptr_arr_bss));") !=
           NULL);
    ASSERT(strstr(rst_body, "memset(&td_bss, 0, sizeof(td_bss));") != NULL);
    ASSERT(strstr(rst_body, "memset(&zero_br1, 0, sizeof(zero_br1));") != NULL);
    ASSERT(strstr(rst_body, "memset(&zero_br2, 0, sizeof(zero_br2));") != NULL);
    ASSERT(strstr(rst_body, "memset(&zero_br3, 0, sizeof(zero_br3));") != NULL);
    ASSERT(strstr(out, "__cdd_init_specials") != NULL);
    ASSERT(strstr(rst_body, "memcpy(&specials, &__cdd_init_specials") != NULL);
    ASSERT(strstr(out, "__cdd_rst_tag_1") != NULL);
    ASSERT(strstr(rst_body, "memcpy(&anon_agg, &__cdd_init_anon_agg") != NULL);
    ASSERT(strstr(rst_body, "memcpy(&mode_str, &__cdd_init_mode_str") != NULL);
    ASSERT(strstr(rst_body, "#if (O_BINARY") != NULL);
    ASSERT(strstr(rst_body, "&& ENABLE_BIN)") != NULL);
    ASSERT(strstr(rst_body, "binary_mode = 1;") != NULL);
    ASSERT(strstr(rst_body, "text_mode = 5;") != NULL);
    ASSERT(strstr(rst_body, "SAMPLE_UNIT_H)") == NULL);
    ASSERT(strstr(out, "(void)__") == NULL);
    ASSERT(strstr(out, "; (void)") == NULL);
  }

  free(out);
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  PASS();
}

/**
 * @brief Tests `--null-guard-fn`, `--track-lifecycle`, and `--hook-calls`
 * (including CRT prototypes, noreturn attributes, in-TU prototype cloning, and
 * unknown function inference).
 *
 * @return Greatest test status.
 */
TEST test_testable_null_guards_lifecycle_and_hooks(void) {
  static const char *const k_src_lines[] = {
      "typedef unsigned long size_t;\n",
      "typedef struct _iobuf FILE;\n",
      "struct obstack { int chunk; };\n",
      "struct vector { int *v; size_t v_length; };\n",
      "struct holder { int program; int (*fwrite)(int); void "
      "(*obstack_init)(void *); };\n",
      "static struct obstack obs;\n",
      "static struct obstack init_only_obs;\n",
      "static struct obstack other_obs;\n",
      "extern int already_decl_hook(int);\n",
      "implicit_hook_target(x) int x; { return x + 1; }\n",
      "__attribute static int bare_attr_fn(int x) { return x; }\n",
      "__attribute__((pure)) static char *custom_dup(const char *s) {\n",
      "  return (char *)s;\n",
      "}\n",
      "int early_fw_caller(FILE *fp) {\n",
      "  same_fn_a(1);\n",
      "  same_fn_b(2);\n",
      "  return (int)fwrite_unlocked(\"e\", 1, 1, fp);\n",
      "}\n",
      "int hook_self(int x) { return orig_self(x); }\n",
      "void\n",
      "#ifdef NG_RET_PP\n",
      "#endif\n",
      "finish_program(struct vector *program) {\n",
      "  size_t i;\n",
      "  size_t *local_sp;\n",
      "  size_t **local_spp;\n",
      "  struct holder *h;\n",
      "  struct holder hv;\n",
      "  local_sp = &i;\n",
      "  local_spp = &local_sp;\n",
      "  hv.program = (int)(*(*local_spp));\n",
      "  h = &hv;\n",
      "  if (!program) { hv.program = 2; }\n",
      "  if (program != 0) { hv.program = 3; }\n",
      "  if (program->v_length > 0) { program->v[0] = 1; }\n",
      "  for (i = 0; i < program->v_length; i++) {\n",
      "#ifdef STMT_BODY_PP\n",
      "#endif\n",
      "    program->v[i] = 0;\n",
      "  }\n",
      "  free(program->v);\n",
      "  obstack_free(&obs, 0);\n",
      "  h->obstack_init(&obs);\n",
      "  h->fwrite(h->program);\n",
      "#ifdef FN_END_PP\n",
      "#endif\n",
      "}\n",
      "void *guard_ptr_ret(int *p) { return p; }\n",
      "int guard_abs_and_no_wrap(int *, int *p) { *p = 1; return 0; }\n",
      "void guard_void_param(void) { return; }\n",
      "void guard_expr_non_decl1(int *p) { int a; a * 2; *p = 1; }\n",
      "void guard_expr_non_decl2(int *p) { int a; int b; a * b + 1; *p = 1; "
      "}\n",
      "void guard_expr_non_decl3(int *p) { int a; a; *p = 1; }\n",
      "void "
      "guard_many_ptrs(int*a,int*b,int*c,int*d,int*e,int*f,int*g,int*h,int*i,"
      "int*j,int*k,int*l,int*m,int*n,int*o,int*p,int*q) { *a = 1; }\n",
      "int guard_no_ptr(int x) { int obstack_init; obstack_init = x; return "
      "obstack_init; }\n",
      "int multi_guard(int k, struct vector *a, char b[]) {\n",
      "  a->v_length = (size_t)b[k];\n",
      "  return (int)a->v_length;\n",
      "}\n",
      "int compile_prog(FILE *fp) {\n",
      "  int r;\n",
      "  extern int local_ext_fn(int);\n",
      "  obstack_init(&obs);\n",
      "  r = only_init_fn(\n",
      "#ifdef ARG_INSIDE_PP\n",
      "#endif\n",
      "    &init_only_obs);\n",
      "  obstack_init(&other_obs);\n",
      "  r = (obstack_init(&obs), obstack_free(&obs, 0));\n",
      "  fwrite(\"x\", 1, 1, fp);\n",
      "  fwrite_unlocked(\"y\", 1, 1, fp);\n",
      "  custom_dup(\"abc\");\n",
      "  bare_attr_fn(5);\n",
      "  local_ext_fn(3);\n",
      "  already_decl_hook(1);\n",
      "  unk_void_fn();\n",
      "  r = implicit_hook_target(4);\n",
      "  r = unk_val_fn(\"lit\", &r, NULL, 7);\n",
      "  if (r < 0) { exit(2); }\n",
      "  return r;\n",
      "}\n"};
  static const char *const k_guards[] = {
      "finish_program",       "multi_guard",           "guard_ptr_ret",
      "guard_no_ptr",         "guard_abs_and_no_wrap", "guard_void_param",
      "guard_expr_non_decl1", "guard_expr_non_decl2",  "guard_expr_non_decl3",
      "guard_many_ptrs"};
  static const cdd_lifecycle_spec_t k_life[] = {
      {"obstack_init", "obstack_free", "obs"},
      {"only_init_fn", "only_free_fn", "init_only_obs"},
      {NULL, NULL, NULL}};
  static const cdd_key_val_t k_hooks[] = {
      {"exit", "sed_hook_exit"},
      {"fwrite", "sed_hook_fwrite"},
      {"fwrite_unlocked", "sed_hook_fwrite"},
      {"same_fn_a", "sed_hook_same"},
      {"same_fn_b", "sed_hook_same"},
      {"custom_dup", "sed_hook_dup"},
      {"bare_attr_fn", "sed_hook_bare"},
      {"implicit_hook_target", "sed_hook_imp"},
      {"orig_self", "hook_self"},
      {"local_ext_fn", "already_decl_hook"},
      {"unk_void_fn", "sed_hook_unk_v"},
      {"unk_val_fn", "sed_hook_unk_val"},
      {NULL, NULL}};
  char src_buf[8192];
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
  cdd_c_error_t rc;

  ASSERT_EQ(CDD_C_SUCCESS,
            tst_test_join_lines(k_src_lines,
                                sizeof(k_src_lines) / sizeof(k_src_lines[0]),
                                src_buf, sizeof(src_buf)));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));

  memset(&cfg, 0, sizeof(cfg));
  cfg.emit_reset_fn = "custom_compile_reset";
  cfg.null_guard_fns = k_guards;
  cfg.num_null_guard_fns = sizeof(k_guards) / sizeof(k_guards[0]);
  cfg.lifecycle_specs = k_life;
  cfg.num_lifecycle_specs = sizeof(k_life) / sizeof(k_life[0]);
  cfg.hook_calls = k_hooks;
  cfg.num_hook_calls = sizeof(k_hooks) / sizeof(k_hooks[0]);

  /* Also test single-subpass invocations without `want_reset` */
  {
    cdd_cst_tree_t *t2 = NULL;
    cdd_transform_config_t c2;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("void g(int *p){*p=1;}\n"), &t2));
    memset(&c2, 0, sizeof(c2));
    c2.lifecycle_specs = k_life;
    c2.num_lifecycle_specs = 1u;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_testable(t2, &c2));
    memset(&c2, 0, sizeof(c2));
    c2.hook_calls = k_hooks;
    c2.num_hook_calls = 1u;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_testable(t2, &c2));
    rc = cdd_cst_tree_free(t2);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
  }

  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_testable(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

  /* Null guards */
  ASSERT(strstr(out, "if (program != 0) { for") != NULL);
  ASSERT(strstr(out, "if (program != 0) { free(program->v); }") != NULL);
  ASSERT(strstr(out, "if (a != 0 && b != 0)") != NULL);
  ASSERT(strstr(out, "return 0;") != NULL);

  /* Lifecycle tracking + drain before memset in reset function */
  ASSERT(strstr(out, "static int __cdd_live_obs = 0;") != NULL);
  ASSERT(strstr(out, "{ __cdd_live_obs = 1; obstack_init(&obs); }") != NULL);
  ASSERT(strstr(out, "((__cdd_live_obs = 1), obstack_init(&obs))") != NULL);
  ASSERT(strstr(out, "if (__cdd_live_obs) { __cdd_live_obs = 0; "
                     "obstack_free(&obs, 0); }") != NULL);
  ASSERT(strstr(out, "void custom_compile_reset(void)") != NULL);

  /* Hook calls + synthesized prototypes */
  ASSERT(strstr(out, "__attribute__((__noreturn__))") != NULL);
  ASSERT(strstr(out, "__declspec(noreturn) void sed_hook_exit(int)") != NULL);
  ASSERT(strstr(out, "extern size_t sed_hook_fwrite(const void *, size_t, "
                     "size_t, FILE *);") != NULL);
  /* Verify sed_hook_fwrite prototype emitted only ONCE despite 2 aliases */
  {
    const char *p1 = strstr(out, "extern size_t sed_hook_fwrite");
    ASSERT(p1 != NULL);
    ASSERT(strstr(p1 + 1, "extern size_t sed_hook_fwrite") == NULL);
  }
  ASSERT(strstr(out, "extern char * sed_hook_dup(const char *s);") != NULL);
  ASSERT(strstr(out, "extern void sed_hook_unk_v(void);") != NULL);
  ASSERT(strstr(out,
                "extern int sed_hook_unk_val(const char *, void *, void *, "
                "int);") != NULL);
  /* Self-hook inside `hook_self` body must NOT rewrite `orig_self` */
  ASSERT(strstr(out, "return orig_self(x);") != NULL);
  /* Member call `h->fwrite(...)` must NOT rewrite */
  ASSERT(strstr(out, "h->fwrite(h->program);") != NULL);

  free(out);
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  PASS();
}

/**
 * @brief Tests `CDD_PASS_TESTABLE` CLI flag parsing, multi-file `.c`/`.h`
 * `--transform-local-includes` execution, invalid flag rejection, and
 * exhaustive `g_cdd_step_fail` + `g_cdd_alloc_fail` OOM sweeps.
 *
 * @return Greatest test status.
 */
TEST test_testable_cli_and_oom_sweep(void) {
  const char *in_dir = "test_tst_cli_in";
  const char *out_dir = "test_tst_cli_out";
  char *emitted_c = NULL;
  char *emitted_h = NULL;
  size_t sz = 0u;
  cdd_c_error_t rc;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs(in_dir));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs(out_dir));

  ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("test_tst_cli_in/sed.h",
                                            "struct vec { int n; };\n"
                                            "static int hdr_static = 1;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file(
                "test_tst_cli_in/execute.c",
                "#include \"sed.h\"\n"
                "static int replaced = 0;\n"
                "static void release_append_queue(void) { replaced = 0; }\n"
                "void finish_program(struct vec *v) { v->n = 0; "
                "obs_free(&obs); }\n"
                "int main(void) { obs_init(&obs); exit(replaced); "
                "return 0; }\n"));

  /* 1. `--help` coverage for `transform` and `transformer testable` */
  {
    static const char *const av_h1[] = {"--help"};
    static const char *const av_h2[] = {"testable", "--help"};
    ASSERT_EQ(CDD_C_SUCCESS,
              tst_test_invoke_cli(cli_cst_transform_pipeline_main, 1u, av_h1));
    ASSERT_EQ(CDD_C_SUCCESS,
              tst_test_invoke_cli(cli_cst_transformer_main, 2u, av_h2));
  }

  /* 2. Invalid CLI flag error branches */
  {
    static const char *const bad_flags[] = {"--reset-helper-call=no_colon",
                                            "--reset-helper-call=:fn",
                                            "--reset-helper-call=stem:",
                                            "--reset-helper-call=a:b:c",
                                            "--track-lifecycle=no_colons",
                                            "--track-lifecycle=only:two",
                                            "--track-lifecycle=:b:c",
                                            "--track-lifecycle=a::c",
                                            "--track-lifecycle=a:b:",
                                            "--track-lifecycle=a:b:c:d",
                                            "--hook-calls=missing_eq",
                                            "--hook-calls==b",
                                            "--hook-calls=a=",
                                            "--hook-calls=a=b=c",
                                            "--hook-calls=a=b,"};
    size_t bi;
    for (bi = 0u; bi < sizeof(bad_flags) / sizeof(bad_flags[0]); bi++) {
      const char *av_b[3];
      av_b[0] = bad_flags[bi];
      av_b[1] = "test_tst_cli_in/execute.c";
      av_b[2] = "--stdout";
      ASSERT_NEQ(CDD_C_SUCCESS, tst_test_invoke_cli(
                                    cli_cst_transform_pipeline_main, 3u, av_b));
    }
  }

  /* 3. Valid end-to-end CLI pipeline run (`--passes=gnu,c_lowering,testable`)
   */
  {
    static const char *const av_ok[] = {
        "--passes=gnu,c_lowering,msvc_port,testable",
        "--target-msvc=iso-c89",
        "--rename-main=sed_testable_main",
        "--normalize-main-signature",
        "--emit-tu-reset",
        "--emit-tu-reset-prefix=sed_testable_reset",
        "--reset-helper-call=execute:release_append_queue",
        "--null-guard-fn=finish_program",
        "--track-lifecycle=obs_init:obs_free:obs",
        "--hook-calls=exit=sed_hook_exit,fwrite=sed_hook_fw",
        "--transform-local-includes",
        "--root-dir=test_tst_cli_in",
        "--out-dir=test_tst_cli_out",
        "test_tst_cli_in/execute.c"};
    ASSERT_EQ(CDD_C_SUCCESS,
              tst_test_invoke_cli(cli_cst_transform_pipeline_main,
                                  sizeof(av_ok) / sizeof(av_ok[0]), av_ok));
  }

  rc = read_to_file("test_tst_cli_out/execute.c", "rb", &emitted_c, &sz);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(emitted_c, "void sed_testable_reset_execute(void)") != NULL);
  ASSERT(strstr(emitted_c, "release_append_queue();") != NULL);
  ASSERT(strstr(emitted_c, "sed_hook_exit(replaced)") != NULL);
  ASSERT(strstr(emitted_c, "if (v != 0)") != NULL);
  ASSERT(strstr(emitted_c, "__cdd_live_obs") != NULL);
  C_CDD_FREE(emitted_c);

  /* Included `.h` header MUST NOT emit a TU reset function */
  rc = read_to_file("test_tst_cli_out/sed.h", "rb", &emitted_h, &sz);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  ASSERT(strstr(emitted_h, "sed_testable_reset_sed") == NULL);
  C_CDD_FREE(emitted_h);

  /* Also test single-pass `transformer testable --emit-reset-fn=...` + dotfile
   * + no-extension input paths */
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_tst_cli_in/.dotfile", "static int dv;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_tst_cli_in/noext", "static int nv;\n"));
  {
    static const char *const av_single[] = {
        "testable", "--emit-reset-fn=my_single_rst", "-o",
        "test_tst_cli_out/single.c", "test_tst_cli_in/execute.c"};
    static const char *const av_dot[] = {"testable", "--emit-tu-reset", "-o",
                                         "test_tst_cli_out/dot.c",
                                         "test_tst_cli_in/.dotfile"};
    static const char *const av_noext[] = {"testable", "--emit-tu-reset", "-o",
                                           "test_tst_cli_out/noext.c",
                                           "test_tst_cli_in/noext"};
    ASSERT_EQ(CDD_C_SUCCESS,
              tst_test_invoke_cli(cli_cst_transformer_main, 5u, av_single));
    ASSERT_EQ(CDD_C_SUCCESS,
              tst_test_invoke_cli(cli_cst_transformer_main, 5u, av_dot));
    ASSERT_EQ(CDD_C_SUCCESS,
              tst_test_invoke_cli(cli_cst_transformer_main, 5u, av_noext));
  }

#ifdef CDD_BUILD_TESTS
  /* 4. Deterministic `g_cdd_step_fail` and `g_cdd_alloc_fail` OOM sweeps */
  {
    static const char *const k_oom_lines_0[] = {
        "#ifndef OOM_GUARD_H\n",
        "#define OOM_GUARD_H\n",
        "#if COND_A /* c */ \\\n",
        "  && COND_A2\n",
        "#if INNER_OOM_COND\n",
        "static struct { int a; } u_agg = { 1 };\n",
        "#endif\n",
        ("__attribute__((aligned(8))) static struct tag_s { int b; } t_agg = { "
         "2 };\n"),
        "static struct tag_s z_agg = { 0, };\n",
        "static int * volatile\n",
        "#ifdef PTR_QUAL_PP\n",
        "#endif\n",
        "vol_oom_ptr = 0;\n",
        "static int arr_nz[2] = { 3, 4 };\n",
        "static int arr_z[2];\n",
        "#elif COND_B // line\n",
        "static int b_val = 2;\n",
        "#else\n",
        "static int c_val;\n",
        "#endif\n",
        "#ifdef TAIL_OOM_PP\n",
        "static int tail_oom_g = 5;\n",
        "#endif\n",
        "#endif\n"};
    static const char *const k_oom_lines_1[] = {
        "typedef int oom_td_t;\n",
        "static struct { int a; } u_agg = { 1 };\n",
        "extern int proto_fn(const char *s);\n",
        "implicit_oom_fn(x) int x; { return x; }\n",
        "__attribute__((pure)) static\n",
        "#ifdef FN_SPEC_OOM_PP\n",
        "#endif\n",
        "unsigned long custom_fn(int x) { return (unsigned long)x; }\n",
        "int guard_me(int *p, int *q) {\n",
        "  static struct { int k; } loc_agg = { 9 };\n",
        "  static int very_long_local_static_var_for_oom_grow1a = 1;\n",
        "  static int very_long_local_static_var_for_oom_grow2 = 2;\n",
        "#ifdef LOC_OOM_PP\n",
        "  static int loc_s = 3;\n",
        "#endif\n",
        "  oom_td_t td_v;\n",
        "  oom_td_t * /* c */ td_p = 0;\n",
        "  int v;\n",
        "  unk_void();\n",
        "  if (!p) { v = 0; }\n",
        "  if (q == 0) { v = 1; }\n",
        "  my_init(&u_agg);\n",
        "  v = (my_init(&u_agg), my_free(&u_agg));\n",
        "  proto_fn(\"hi\");\n",
        "  implicit_oom_fn(1);\n",
        ("  custom_fn(*p + *q + loc_s + loc_agg.k + (int)td_v + (td_p != 0) + "
         "very_long_local_static_var_for_oom_grow1a + "
         "very_long_local_static_var_for_oom_grow2);\n"),
        "  unk_oom(\"a\", &loc_s, NULL, 1);\n",
        "  fwrite(\"x\", 1, 1, 0);\n",
        "  exit(0);\n",
        "  my_free(&u_agg);\n",
        "  return *p + v;\n",
        "}\n",
        "#ifdef TAIL_H_PP\n",
        "#endif\n"};
    static const char *const oom_guards[] = {"guard_me"};
    static const cdd_lifecycle_spec_t oom_life[] = {
        {"my_init", "my_free", "u_agg"}};
    static const cdd_key_val_t oom_helpers[] = {{"oom-unit", "ext_oom_helper"}};
    static const cdd_key_val_t oom_hooks[] = {
        {"exit", "h_exit"},     {"fwrite", "h_fw"},
        {"proto_fn", "h_pfn"},  {"implicit_oom_fn", "h_imp"},
        {"custom_fn", "h_cfn"}, {"unk_oom", "h_unk"},
        {"unk_void", "h_unkv"}};
    char k_oom_srcs[2][2048];
    cdd_transform_config_t cfg;
    size_t oi;
    int step;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        tst_test_join_lines(k_oom_lines_0,
                            sizeof(k_oom_lines_0) / sizeof(k_oom_lines_0[0]),
                            k_oom_srcs[0], sizeof(k_oom_srcs[0])));
    ASSERT_EQ(
        CDD_C_SUCCESS,
        tst_test_join_lines(k_oom_lines_1,
                            sizeof(k_oom_lines_1) / sizeof(k_oom_lines_1[0]),
                            k_oom_srcs[1], sizeof(k_oom_srcs[1])));

    memset(&cfg, 0, sizeof(cfg));
    cfg.tu_stem = "oom-unit";
    cfg.emit_tu_reset_prefix = "rst";
    cfg.reset_helper_calls = oom_helpers;
    cfg.num_reset_helper_calls = 1u;
    cfg.null_guard_fns = oom_guards;
    cfg.num_null_guard_fns = 1u;
    cfg.lifecycle_specs = oom_life;
    cfg.num_lifecycle_specs = 1u;
    cfg.hook_calls = oom_hooks;
    cfg.num_hook_calls = sizeof(oom_hooks) / sizeof(oom_hooks[0]);

    for (oi = 0; oi < 2u; oi++) {
      for (step = 1; step <= 10000; step++) {
        cdd_cst_tree_t *t = NULL;
        cdd_c_error_t s_rc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_oom_srcs[oi]), &t));
        CDD_STEP_FAIL_BEGIN(step);
        s_rc = cdd_transform_testable(t, &cfg);
        if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
          CDD_STEP_FAIL_BEGIN(0);
          rc = cdd_cst_tree_free(t);
          ASSERT_EQ(CDD_C_SUCCESS, rc);
          break;
        }
        CDD_STEP_FAIL_BEGIN(0);
        rc = cdd_cst_tree_free(t);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
      }

      for (step = 1; step <= 10000; step++) {
        cdd_cst_tree_t *t = NULL;
        cdd_c_error_t s_rc;
        int rem;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_oom_srcs[oi]), &t));
        g_cdd_alloc_fail = step;
        s_rc = cdd_transform_testable(t, &cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        rc = cdd_cst_tree_free(t);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        if (s_rc == CDD_C_SUCCESS && rem > 0) {
          break;
        }
      }
    }

    /* CLI OOM + step-fail sweep across new CLI testable option parsers */
    {
      static const char *const av_cli_oom[] = {
          "--passes=testable",
          "--emit-tu-reset",
          "--reset-helper-call=execute:release_append_queue",
          "--null-guard-fn=finish_program",
          "--track-lifecycle=obs_init:obs_free:obs",
          "--hook-calls=exit=sed_hook_exit,fwrite=sed_hook_fw",
          "-o",
          "test_tst_cli_out/oom_cli.c",
          "test_tst_cli_in/execute.c"};
      for (step = 1; step <= 250; step++) {
        cdd_c_error_t c_rc;
        CDD_STEP_FAIL_BEGIN(step);
        c_rc = tst_test_invoke_cli(cli_cst_transform_pipeline_main,
                                   sizeof(av_cli_oom) / sizeof(av_cli_oom[0]),
                                   av_cli_oom);
        if (c_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
          CDD_STEP_FAIL_BEGIN(0);
          break;
        }
        CDD_STEP_FAIL_BEGIN(0);
      }
      for (step = 1; step <= 250; step++) {
        cdd_c_error_t c_rc;
        int rem;
        g_cdd_alloc_fail = step;
        c_rc = tst_test_invoke_cli(cli_cst_transform_pipeline_main,
                                   sizeof(av_cli_oom) / sizeof(av_cli_oom[0]),
                                   av_cli_oom);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        if (c_rc == CDD_C_SUCCESS && rem > 0) {
          break;
        }
      }
    }
  }
#endif

  remove("test_tst_cli_in/sed.h");
  remove("test_tst_cli_in/execute.c");
  remove("test_tst_cli_in/.dotfile");
  remove("test_tst_cli_in/noext");
  remove("test_tst_cli_out/sed.h");
  remove("test_tst_cli_out/execute.c");
  remove("test_tst_cli_out/single.c");
  remove("test_tst_cli_out/dot.c");
  remove("test_tst_cli_out/noext.c");
  remove("test_tst_cli_out/oom_cli.c");
  rmdir(in_dir);
  rmdir(out_dir);
  PASS();
}

/**
 * @brief Suite runner for `CDD_PASS_TESTABLE` tests.
 */
SUITE(transformer_testable_suite) {
  RUN_TEST(test_testable_reset_and_local_statics);
  RUN_TEST(test_testable_null_guards_lifecycle_and_hooks);
  RUN_TEST(test_testable_cli_and_oom_sweep);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_TESTABLE_H */
