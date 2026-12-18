/**
 * @file test_vfork_lowering.h
 * @brief Exhaustive unit, multi-TU integration, and OOM/step fault-injection
 * tests for Win32 and DOS caller-frame `vfork()` and `fork()` wrapper CST
 * lowering (`src/transformers/msvc_port/vfork_lowering.c`).
 */
#ifndef TEST_VFORK_LOWERING_H
#define TEST_VFORK_LOWERING_H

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
static NO_DISCARD cdd_c_error_t vf_test_join_lines(const char *const *lines,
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
static NO_DISCARD cdd_c_error_t vf_test_invoke_cli(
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
 * @brief Tests guard paths, node-only trees, empty TUs, and standalone
 * `vfork()` + `_exit()` lowering (both `_exit` after `vfork` and `_exit` in an
 * earlier function before `vfork`, skipping `.`/`->` member calls).
 *
 * @return Greatest test status.
 */
TEST test_vfork_lowering_guards_and_standalone(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
  cdd_c_error_t rc;

  /* 1. Invalid / NULL / disabled / header-TU guards */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_vfork_lowering_apply(NULL, NULL));
  {
    cdd_cst_tree_t empty_t;
    memset(&empty_t, 0, sizeof(empty_t));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_vfork_lowering_apply(&empty_t, NULL));
  }

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("int x;\n"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, NULL));
  memset(&cfg, 0, sizeof(cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
  cfg.is_header_tu = 1;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* 2. Node-only tree (`base_tokens == NULL`) & empty TU */
  {
    int step;
    for (step = 0; step <= 10; step++) {
      tree = (cdd_cst_tree_t *)C_CDD_CALLOC(1u, sizeof(cdd_cst_tree_t));
      ASSERT(tree != NULL);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &tree->root));
      memset(&cfg, 0, sizeof(cfg));
      cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
#ifdef CDD_BUILD_TESTS
      if (step > 0) {
        g_cdd_alloc_fail = step;
      }
#endif
      rc = cdd_vfork_lowering_apply(tree, &cfg);
#ifdef CDD_BUILD_TESTS
      g_cdd_alloc_fail = 0;
#endif
      if (step == 0) {
        ASSERT_EQ(CDD_C_SUCCESS, rc);
      }
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }
  }

  /* Minimal single-TU wrapper with no globals/cleanup hooks & trailing `#endif`
   */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str("int mini_w(void) { return fork(); }\n"
                                        "#ifdef END_ONLY_PP\n#endif\n"),
                &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* BusyBox `libbb.h` / `FAST_FUNC` skip & `#ifdef` before `first_fn_tok` */
  {
    static const char *const k_bb_skips[] = {
        "#include \"libbb.h\"\nint bb_vf(void) { return vfork(); }\n",
        "#include \"busybox.h\"\nint bb_vf2(void) { return vfork(); }\n",
        "int FAST_FUNC bb_vf3(void) { return vfork(); }\n",
        "int bb_vf4(void) MAIN_EXTERNALLY_VISIBLE { return vfork(); }\n"};
    size_t bi;
    char *pp_out = NULL;
    for (bi = 0u; bi < 4u; bi++) {
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_bb_skips[bi]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &pp_out));
      ASSERT(strstr(pp_out, "__CDD_AWM_VFORK_CALL") == NULL);
      C_CDD_FREE(pp_out);
      pp_out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#ifdef __linux__\n"
                                "int lin_only_fn(void) { return 0; }\n"
                                "#endif\n"
                                "int win_vf_fn(void) { return vfork(); }\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &pp_out));
    ASSERT(strstr(pp_out, "#define __CDD_AWM_VFORK_CALL()") != NULL);
    ASSERT(strstr(pp_out, "#define __CDD_AWM_VFORK_CALL()") <
           strstr(pp_out, "#ifdef __linux__"));
    C_CDD_FREE(pp_out);
    pp_out = NULL;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* `exitshell` + `trapcnt` without `exitstatus` or `vforked`, plus `exitshell`
   * without `trapcnt`, unfinished decl, parenthesized top decl, and wrapper +
   * `vfork()` without `_exit()` */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "extern int trapcnt;\n"
                              "extern void exitshell(void);\n"
                              "int trap_only_w(void) { return fork(); }\n"),
                          &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "extern \"C\" { int ext_c_v; }\n"
                              "(paren_proto)(int x);\n"
                              "static int eq_paren = (1 + 2);\n"
                              "extern void exitshell(void);\n"
                              "int ex_no_trap_w(void) { return fork(); }\n"
                              "int vf_with_wrap(void) { return vfork(); }\n"
                              "int unfinished_eof_decl"),
                          &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* 3. Standalone `vfork()` followed by `_exit()`, plus `.`/`->` skips */
  {
    static const char *const k_vf1[] = {
        "struct ops { int (*vfork)(void); void (*_exit)(int); };\n",
        "int spawn_child(struct ops *op, struct ops val) {\n",
        "  int pid;\n",
        "  op->vfork();\n",
        "  val._exit(0);\n",
        "  pid = vfork();\n",
        "  if (pid == 0) {\n",
        "    _exit(127);\n",
        "  }\n",
        "  return pid;\n",
        "}\n"};
    char src_buf[1024];
    ASSERT_EQ(CDD_C_SUCCESS,
              vf_test_join_lines(k_vf1, sizeof(k_vf1) / sizeof(k_vf1[0]),
                                 src_buf, sizeof(src_buf)));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#define __CDD_AWM_SETJMP(env)") != NULL);
    ASSERT(strstr(out, "_guard_icall_checks_enforced") != NULL);
    ASSERT(strstr(out, "#define __CDD_AWM_VFORK_CALL()") != NULL);
    ASSERT(strstr(out, "pid = __CDD_AWM_VFORK_CALL();") != NULL);
    ASSERT(strstr(out, "__CDD_AWM_EXIT_CALL(127);") != NULL);
    ASSERT(strstr(out, "op->vfork();") != NULL);
    ASSERT(strstr(out, "val._exit(0);") != NULL);
    ASSERT(strstr(out, "(void)__") == NULL);
    ASSERT(strstr(out, "; (void)") == NULL);
    free(out);
    out = NULL;
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
  }

  /* 4. `_exit()` in an earlier function than `vfork()` (2nd-pass scan) */
  {
    static const char *const k_vf2[] = {
        "struct ops { void (*_exit)(int); };\n",
        "void child_die(struct ops *op, int code) {\n",
        "  int _exit;\n",
        "#ifdef VF2_BODY_PP\n",
        "#endif\n",
        "  _exit = code;\n",
        "  op->_exit(_exit);\n",
        "  _exit(code);\n",
        "}\n",
        "int do_vfork(void) {\n",
        "  return vfork();\n",
        "}\n",
        "#ifdef VF2_EOF_PP\n",
        "#endif\n"};
    char src_buf[1024];
    ASSERT_EQ(CDD_C_SUCCESS,
              vf_test_join_lines(k_vf2, sizeof(k_vf2) / sizeof(k_vf2[0]),
                                 src_buf, sizeof(src_buf)));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "__CDD_AWM_EXIT_CALL(code);") != NULL);
    ASSERT(strstr(out, "op->_exit(_exit);") != NULL);
    ASSERT(strstr(out, "return __CDD_AWM_VFORK_CALL();") != NULL);
    free(out);
    out = NULL;
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
  }

  PASS();
}

/**
 * @brief Tests multi-TU `fork()` wrapper discovery and lowering across defining
 * TU (`jobs.c`), caller TU with fixed array snapshot (`eval.c`), `_exit`-only
 * sibling TU (`trap.c`), bump-arena subshell state snapshot/restore
 * (`expand.c`), and full CLI `--with-auto-win-msvc` execution.
 *
 * @return Greatest test status.
 */
TEST test_vfork_lowering_wrappers_and_arena(void) {
  static const char *const k_jobs_h[] = {
      "typedef int sh_td_t;\n",
      "struct;\n",
      "sh_td_t;\n",
      "int\n",
      "#ifdef DUMMY_SPEC_PP\n",
      "#endif\n",
      ";\n",
      "__attribute__((aligned(8))) extern int exitstatus, trapcnt;\n",
      "extern unsigned int two_word_ext;\n",
      "extern int post_attr_v __attribute__((unused));\n",
      "__attribute extern unsigned int attr_bare_ext;\n",
      "extern struct redirtab { int fd; } *redirlist;\n",
      "struct { int anon_f; } anon_hdr_s;\n",
      "enum sh_mode { SH_NORM = 0 };\n",
      "extern enum sh_mode cur_sh_mode;\n",
      "extern sh_td_t td_ext_val;\n",
      "extern sh_td_t *td_ext_ptr;\n",
      "extern char **double_ext_p;\n",
      "extern const int k_ro_ext;\n",
      "extern char *const k_cp_ext;\n",
      "extern const char *ro_ptee_ext;\n",
      "extern int backgndpid, optind, errno;\n",
      "extern char *optarg;\n",
      "extern char **environ;\n",
      "extern int vforked;\n",
      "extern void exitshell(void);\n",
      "extern void unwindredir(struct redirtab *);\n",
      "extern void awm_user_flushall(void);\n",
      "int forkshell(void *jp, void *n, int mode);\n",
      "int direct_fork(void);\n"};
  static const char *const k_jobs_c[] = {
      "#include <stdio.h>\n",
      "#include \"\"\n",
      "#include \"unclosed_inc\n",
      "#include \"missing_vf_hdr.h\"\n",
      "#include \"nofork.h\"\n",
      "#include \"UPPER.H\"\n",
      "#include \"frag.inc\"\n",
      "#include \"dot_x.x\"\n",
      "#include \"jobs.h\"\n",
      "int\n",
      "#ifdef SPLIT_VF_PP\n",
      "#endif\n",
      "vforked\n",
      "#ifdef SPLIT_VF_PP2\n",
      "#endif\n",
      ";\n",
      "int init_arr[] = { 1, 2 };\n",
      "struct job_tag { int x; };\n",
      "int (*g_job_cb)(int) = 0;\n",
      "static int priv_sib_fork(void) { return fork(); }\n",
      "STATIC int bsd_priv_fork(void) { return fork(); }\n",
      "void void_fork(void) { fork(); }\n",
      "void *ptr_fork(void *p) { int pid; pid = fork(); return p; }\n",
      "int non_wrap_fork(void) { int long_err = 0; int pid; pid = fork(); ",
      "return long_err; }\n",
      "int short_ret_fork(void) { int pid; pid = fork(); return 0; }\n",
      "int expr_ret_fork(void) { int pid; pid = fork(); return pid + 1; }\n",
      "int bad_fork_sig(void) { int fork; fork = 2; return 0; }\n",
      "int bad_fork_arg(void) { return fork(1); }\n",
      "int ignore_fork_ret(void) { if (fork() < 0) return -1; return 0; }\n",
      "#if DUP_WRAP_COND\n",
      "int dup_wrap_fn(void) { return fork(); }\n",
      "#else\n",
      "int dup_wrap_fn(void) { return fork(); }\n",
      "#endif\n",
      "int\n",
      "#ifdef WRAP_RET_PP\n",
      "#endif\n",
      "direct_fork() { return fork(); }\n",
      "int forkshell(void *jp, void *n, int mode) {\n",
      "  int pid;\n",
      "#ifdef FORK_BODY_PP\n",
      "#endif\n",
      "  pid = fork();\n",
      "  if (pid == 0) { vforked = 1; }\n",
      "  return pid;\n",
      "}\n",
      "int run_bg_job(void *jp) {\n",
      "  return forkshell(jp, 0, 1);\n",
      "}\n"};
  static const char *const k_eval_c[] = {
      "#include \"jobs.h\"\n",
      "int tpip[2] = { -1, -1 };\n",
      "int unsized_arr[] = { 4, 5 };\n",
      "int eval_simple(void) {\n",
      "  return priv_sib_fork() + direct_fork();\n",
      "}\n",
      "int eval_pipe(void *n) {\n",
      "#ifdef EVAL_BODY_PP\n",
      "#endif\n",
      "  tpip[0] = 3;\n",
      "  return forkshell(0, n, 0);\n",
      "}\n"};
  static const char *const k_trap_c[] = {"#include \"jobs.h\"\n",
                                         "void on_fatal_sig(int st) {\n",
                                         "  _exit(st);\n", "}\n"};
  static const char *const k_expand_c[] = {
      "typedef int exp_td_t;\n",
      "extern char *stacknxt;\n",
      "static char *expdest;\n",
      "static struct ifsregion { int beg; int end; } ifsfirst;\n",
      "static struct ifsregion *ifslastp;\n",
      "static struct nodelist *argbackq;\n",
      "static exp_td_t st_td_val;\n",
      "static const int k_exp_ro = 5;\n",
      "static char *const k_exp_cp = 0;\n",
      "static void (*st_exp_cb)(int) = 0;\n",
      "void tail_push_only(void) { int s; pushstackmark(&s); }\n",
      "void expbackq(void *cmd, int quoted) {\n",
      "  int smark;\n",
      "  int pushstackmark;\n",
      "  int off;\n",
      "#ifdef EXP_BODY_PP\n",
      "#endif\n",
      "  pushstackmark = quoted;\n",
      "  off = pushstackmark(&smark) + 1;\n",
      "  pushstackmark(&smark);\n",
      "  evalother(cmd);\n",
      "  pushstackmark(&smark);\n",
      "  evalbackcmd(cmd, &smark);\n",
      "  popstackmark(&smark);\n",
      "  pushstackmark(&smark, off);\n",
      "  evalbackcmd(cmd, &smark);\n",
      "  popstackmark(&smark);\n",
      "}\n"};
  static const char *const k_inc_dirs[] = {"", "test_vf_tmp"};
  char buf_h[2048];
  char buf_c[4096];
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  size_t sz = 0u;
  cdd_transform_config_t cfg;
  cdd_c_error_t rc;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_vf_tmp"));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_vf_out"));

  ASSERT_EQ(CDD_C_SUCCESS,
            vf_test_join_lines(k_jobs_h, sizeof(k_jobs_h) / sizeof(k_jobs_h[0]),
                               buf_h, sizeof(buf_h)));
  ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("test_vf_tmp/jobs.h", buf_h));
  ASSERT_EQ(CDD_C_SUCCESS,
            vf_test_join_lines(k_jobs_c, sizeof(k_jobs_c) / sizeof(k_jobs_c[0]),
                               buf_c, sizeof(buf_c)));
  ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("test_vf_tmp/jobs.c", buf_c));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_vf_tmp/nofork.h", "int nf(void);\n"));
  ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("test_vf_tmp/nofork.c",
                                            "int nf(void) { return 7; }\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_vf_tmp/UPPER.H", "int up_fn(void);\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_vf_tmp/frag.inc", "int frag_v;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_vf_tmp/dot_x.x", "int dot_x_v;\n"));

  memset(&cfg, 0, sizeof(cfg));
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
  cfg.include_dirs = k_inc_dirs;
  cfg.num_include_dirs = 2u;

  /* 1. Defining TU (`jobs.c`) */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(buf_c), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "int __cdd_awm_forkwrap_push_forkshell(void)") != NULL);
  ASSERT(strstr(out, "void __cdd_awm_forkwrap_child_forkshell(void)") != NULL);
  ASSERT(strstr(out, "void __cdd_awm_forkwrap_parent_forkshell(void)") != NULL);
  ASSERT(strstr(out, "int __cdd_awm_forkwrap_push_direct_fork(void)") != NULL);
  ASSERT(strstr(out, "int __cdd_awm_forkwrap_push_priv_sib_fork(void)") !=
         NULL);
  ASSERT(strstr(out, "__cdd_awm_forkwrap_push_void_fork") == NULL);
  ASSERT(strstr(out, "__cdd_awm_forkwrap_push_ptr_fork") == NULL);
  ASSERT(strstr(out, "__cdd_awm_forkwrap_push_non_wrap_fork") == NULL);
  ASSERT(strstr(out, "__cdd_awm_forkwrap_push_expr_ret_fork") == NULL);
  ASSERT(strstr(out, "vforked = 1;") != NULL);
  ASSERT(strstr(out, "redirlist = 0;") != NULL);
  ASSERT(strstr(out, "trapcnt > s->sv_trapcnt") != NULL);
  ASSERT(strstr(out, "exitstatus = __cdd_st;") != NULL);
  ASSERT(strstr(out, "exitshell();") != NULL);
  ASSERT(strstr(out, "unwindredir(0);") != NULL);
  ASSERT(strstr(out, "awm_user_flushall();") != NULL);
  ASSERT(strstr(out, "return __CDD_AWM_CALL_WRAP_forkshell(jp, 0, 1);") !=
         NULL);
  ASSERT(strstr(out, "sv_backgndpid") == NULL);
  ASSERT(strstr(out, "sv_k_ro_ext") == NULL);
  ASSERT(strstr(out, "sv_k_cp_ext") == NULL);
  ASSERT(strstr(out, "sv_ro_ptee_ext") != NULL);
  ASSERT(strstr(out, "(void)__") == NULL);
  ASSERT(strstr(out, "; (void)") == NULL);
  free(out);
  out = NULL;
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* 2. Caller TU (`eval.c`) with `tpip[2]` fixed-array save/restore */
  ASSERT_EQ(CDD_C_SUCCESS,
            vf_test_join_lines(k_eval_c, sizeof(k_eval_c) / sizeof(k_eval_c[0]),
                               buf_c, sizeof(buf_c)));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(buf_c), &tree));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_pool_string_safe(tree, "test_vf_tmp",
                                 (const char **)&tree->source_dir));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  /* `priv_sib_fork` is `static` in `jobs.c` so MUST NOT be wrapped in `eval.c`
   */
  ASSERT(strstr(out, "priv_sib_fork() + __CDD_AWM_CALL_WRAP_direct_fork()") !=
         NULL);
  ASSERT(strstr(out, "__CDD_AWM_CALL_WRAP_forkshell(0, n, 0)") != NULL);
  ASSERT(strstr(out, "struct __cdd_awm_tu_arr_slot") != NULL);
  ASSERT(strstr(out, "int sv_tpip[2];") != NULL);
  ASSERT(strstr(out, "sv_unsized_arr") == NULL);
  ASSERT(strstr(out, "__cdd_awm_tu_save()") != NULL);
  ASSERT(strstr(out, "__cdd_awm_tu_restore()") != NULL);
  free(out);
  out = NULL;
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* 3. `_exit`-only sibling TU (`trap.c`) */
  ASSERT_EQ(CDD_C_SUCCESS,
            vf_test_join_lines(k_trap_c, sizeof(k_trap_c) / sizeof(k_trap_c[0]),
                               buf_c, sizeof(buf_c)));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(buf_c), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "extern void __cdd_awm_subshell_exit(int);") != NULL);
  ASSERT(strstr(out, "__CDD_AWM_EXIT_CALL(st);") != NULL);
  ASSERT(strstr(out, "__CDD_AWM_SETJMP") == NULL);
  free(out);
  out = NULL;
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* 4. Bump-arena TU (`expand.c`): fast-paths, partial-var paths, then full */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "void f(void) { int s; pushstackmark(&s, 0); "
                              "evalbackcmd(); popstackmark(&s); }\n"),
                          &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* Arena with static var, no `expdest`, empty 2nd macro arg, no change */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "static int st_no_chg;\n"
                              "void f(void) { int s; pushstackmark(&s, ); "
                              "evalother(); }\n"
                              "#ifdef ARENA_EOF_PP\n#endif\n"),
                          &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* Arena without `expdest` (changed == 1, has_expdest == 0) */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "static int st_only;\n"
                              "void f(void) { int s; pushstackmark(&s, 0); "
                              "evalbackcmd(); popstackmark(&s); }\n"),
                          &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* Arena with `expdest` and `st_only`, without `stacknxt` */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "static char *expdest;\n"
                              "static int st_only;\n"
                              "void f(void) { int s; pushstackmark(&s, 0); "
                              "evalbackcmd(); popstackmark(&s); }\n"),
                          &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            vf_test_join_lines(k_expand_c,
                               sizeof(k_expand_c) / sizeof(k_expand_c[0]),
                               buf_c, sizeof(buf_c)));
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(buf_c), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_vfork_lowering_apply(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "struct ifsregion __cdd_sv_ifsfirst = ifsfirst;") != NULL);
  ASSERT(strstr(out, "memset(&ifsfirst, 0, sizeof(ifsfirst));") != NULL);
  ASSERT(strstr(out, "ifslastp = 0;") != NULL);
  ASSERT(strstr(out, "expdest = (char *)((void *)stacknxt) + off;") != NULL);
  ASSERT(strstr(out, "ifsfirst = __cdd_sv_ifsfirst;") != NULL);
  ASSERT(strstr(out, "__cdd_sv_k_exp_ro") == NULL);
  ASSERT(strstr(out, "__cdd_sv_k_exp_cp") == NULL);
  free(out);
  out = NULL;
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* 5. End-to-end CLI pipeline run with `--with-auto-win-msvc` */
  {
    static const char *const av[] = {"--passes=gnu,c_lowering,msvc_port",
                                     "--with-auto-win-msvc",
                                     "-I",
                                     "test_vf_tmp",
                                     "-o",
                                     "test_vf_out/jobs.c",
                                     "test_vf_tmp/jobs.c"};
    ASSERT_EQ(CDD_C_SUCCESS,
              vf_test_invoke_cli(cli_cst_transform_pipeline_main,
                                 sizeof(av) / sizeof(av[0]), av));
    ASSERT_EQ(CDD_C_SUCCESS,
              read_to_file("test_vf_out/jobs.c", "rb", &out, &sz));
    ASSERT(strstr(out, "__cdd_awm_subshell_exit") != NULL);
    C_CDD_FREE(out);
    out = NULL;
  }

  remove("test_vf_out/jobs.c");
  remove("test_vf_tmp/jobs.h");
  remove("test_vf_tmp/jobs.c");
  remove("test_vf_tmp/nofork.h");
  remove("test_vf_tmp/nofork.c");
  remove("test_vf_tmp/UPPER.H");
  remove("test_vf_tmp/frag.inc");
  remove("test_vf_tmp/dot_x.x");
  rmdir("test_vf_out");
  rmdir("test_vf_tmp");
  PASS();
}

/**
 * @brief Runs deterministic `g_cdd_step_fail` and `g_cdd_alloc_fail` OOM
 * fault-injection sweeps across `cdd_vfork_lowering_apply`.
 *
 * @return Greatest test status.
 */
TEST test_vfork_lowering_oom_sweep(void) {
#ifdef CDD_BUILD_TESTS
  static const char *const k_inc_dirs[] = {"test_vf_oom_tmp"};
  static const char *const k_oom_src =
      "#include \"jobs.h\"\n"
      "extern char *stacknxt;\n"
      "static char *expdest;\n"
      "static struct ifs_s { int a; } ifsfirst;\n"
      "static int st_x;\n"
      "int tpip[2] = { -1, -1 };\n"
      "int vforked;\n"
      "int local_wrap(int a) { int pid; pid = fork(); return pid; }\n"
      "int caller_fn(int x) {\n"
      "  int sm;\n"
      "  tpip[0] = x;\n"
      "  pushstackmark(&sm, x);\n"
      "  evalbackcmd(x);\n"
      "  popstackmark(&sm);\n"
      "  if (vfork() == 0) { _exit(1); }\n"
      "  return forkshell(0, x) + local_wrap(x);\n"
      "}\n";
  static const char *const k_oom_vf2 =
      "void early_die(int c) { _exit(c); }\n"
      "int late_vf(void) { return vfork(); }\n";
  static const char *const k_oom_trap = "#include \"jobs.h\"\n"
                                        "void trap_die(int c) { _exit(c); }\n";
  cdd_transform_config_t cfg;
  int step;
  size_t si;
  const char *oom_cases[3];
  cdd_c_error_t rc;

  oom_cases[0] = k_oom_src;
  oom_cases[1] = k_oom_vf2;
  oom_cases[2] = k_oom_trap;

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_vf_oom_tmp"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file(
                "test_vf_oom_tmp/jobs.h",
                "typedef int oom_td_t;\n"
                "__attribute__((aligned(8))) extern int exitstatus, trapcnt;\n"
                "extern struct redirtab { int fd; } *redirlist;\n"
                "extern oom_td_t *td_ptr;\n"
                "extern int vforked;\n"
                "extern void exitshell(void);\n"
                "extern void unwindredir(struct redirtab *);\n"
                "extern void flushall(void);\n"
                "int forkshell(void *jp, int mode);\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      fs_write_to_file("test_vf_oom_tmp/jobs.c",
                       "int forkshell(void *jp, int mode) { int p; p = fork(); "
                       "return p; }\n"));

  memset(&cfg, 0, sizeof(cfg));
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
  cfg.include_dirs = k_inc_dirs;
  cfg.num_include_dirs = 1u;

  for (si = 0u; si < 3u; si++) {
    for (step = 1; step <= 10000; step++) {
      cdd_cst_tree_t *t = NULL;
      cdd_c_error_t s_rc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(oom_cases[si]), &t));
      g_cdd_step_fail = step;
      s_rc = cdd_vfork_lowering_apply(t, &cfg);
      if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
        g_cdd_step_fail = 0;
        rc = cdd_cst_tree_free(t);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        break;
      }
      g_cdd_step_fail = 0;
      rc = cdd_cst_tree_free(t);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
    }

    for (step = 1; step <= 10000; step++) {
      cdd_cst_tree_t *t = NULL;
      cdd_c_error_t s_rc;
      int rem;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(oom_cases[si]), &t));
      g_cdd_alloc_fail = step;
      s_rc = cdd_vfork_lowering_apply(t, &cfg);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      rc = cdd_cst_tree_free(t);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      if (s_rc == CDD_C_SUCCESS && rem > 0) {
        break;
      }
    }
  }

  remove("test_vf_oom_tmp/jobs.h");
  remove("test_vf_oom_tmp/jobs.c");
  rmdir("test_vf_oom_tmp");
#endif
  PASS();
}

/**
 * @brief Suite runner for Win32/DOS `vfork()` and `fork()` wrapper lowering.
 */
SUITE(transformer_vfork_lowering_suite) {
  RUN_TEST(test_vfork_lowering_guards_and_standalone);
  RUN_TEST(test_vfork_lowering_wrappers_and_arena);
  RUN_TEST(test_vfork_lowering_oom_sweep);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_VFORK_LOWERING_H */
