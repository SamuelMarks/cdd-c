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
      "static union ifs_u { int v; } ifsu;\n",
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
  ASSERT(strstr(out, "st_td_val = 0;") == NULL);
  ASSERT(strstr(out, "exp_td_t __cdd_sv_st_td_val = st_td_val;") != NULL);
  ASSERT(strstr(out, "size_t __cdd_sv_expdest_off = (size_t)(expdest - "
                     "(char *)((void *)stacknxt));") != NULL);
  ASSERT(strstr(out, "expdest = (char *)((void *)stacknxt) + "
                     "__cdd_sv_expdest_off;") != NULL);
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
  static const char *const k_oom_jobs_h[] = {
      "typedef int oom_td_t;\n",
      "__attribute__((aligned(8))) extern int exitstatus, trapcnt;\n",
      "extern struct redirtab { int fd; } *redirlist;\n",
      "struct stackmark { char *stacknxt; };\n",
      "extern size_t stacknleft;\n",
      "extern oom_td_t *td_ptr;\n",
      "extern int vforked;\n",
      "extern void exitshell(void);\n",
      "extern void unwindredir(struct redirtab *);\n",
      "extern struct redirtab *pushredir(void *);\n",
      "extern void setstackmark(struct stackmark *);\n",
      "extern void popstackmark(struct stackmark *);\n",
      "extern void flushall(void);\n",
      "int forkshell(void *jp, int mode);\n"};
  char oom_jobs_h_buf[1024];
  cdd_transform_config_t cfg;
  int step;
  size_t si;
  const char *oom_cases[3];
  cdd_c_error_t rc;

  oom_cases[0] = k_oom_src;
  oom_cases[1] = k_oom_vf2;
  oom_cases[2] = k_oom_trap;

  ASSERT_EQ(CDD_C_SUCCESS,
            vf_test_join_lines(k_oom_jobs_h,
                               sizeof(k_oom_jobs_h) / sizeof(k_oom_jobs_h[0]),
                               oom_jobs_h_buf, sizeof(oom_jobs_h_buf)));
  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_vf_oom_tmp"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_vf_oom_tmp/jobs.h", oom_jobs_h_buf));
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
      CDD_STEP_FAIL_BEGIN(step);
      s_rc = cdd_vfork_lowering_apply(t, &cfg);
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
 * @brief Verifies DASH Windows/Watcom CST lowering passes: 1-hop `#define`
 * macro collection (`#define M 0`, `#define M() var`, `#define USTPUTC`),
 * ternary/pointer-diff/sig_atomic_t narrowing casts, labeled statements,
 * conditional/restrict unused parameters, `va_end` noreturn elision, Watcom
 * `mkinit` block boundary isolation, and `g_cdd_step_fail` OOM sweeps.
 *
 * @return Greatest test status.
 */
TEST test_dash_windows_cst_lowering_and_oom(void) {
  static const char *const k_inc_dirs[] = {"", "test_dash_ci_tmp"};
  static const char *const k_mem_hdr_lines[] = {
      "#defineX 1\n",
      "#define EMPTY_OBJ_P (   )\n",
      "#define EMPTY_FN_P() (   )\n",
      "#define SUBPUTC(c, p) (*p++ = (c))\n",
      "#define mflag optlist[4]\n",
      "#define mflag optlist[4]\n",
      "#define plain_alias plain_ch\n",
      "#define dangling_obj undeclared_obj_sym\n",
      "#define ptr_sub_alias g_char_ptr[1]\n",
      "#define ptr_arr_alias ptr_arr\n",
      "#define non_arr_sub_alias plain_int[0]\n",
      "#define ok_nested_sub optlist[idx_arr[0]]\n",
      "#define bad_sub optlist[1][2]\n",
      "#define bad_sub2 optlist[1 +\n",
      "#define bad_sub3 optlist[[0]\n",
      "extern char optlist[18];\n",
      "extern char *ptr_arr[4];\n",
      "extern int idx_arr[2];\n",
      "extern char *g_char_ptr;\n",
      "extern int plain_int;\n",
      "extern char plain_ch;\n",
      "   "};
  static const char *const k_hdr_lines[] = {
      "  /* header comment */\n",
      "#pragma once\n",
      "#include <stddef.h>\n",
      "#include \"../dash_ci_mem.h\"\n",
      "#include \"\"\n",
      "#include \"unclosed_inc_hdr\n",
      "#define FNMATCH_IS_ENABLED ( 0 ) /* zero */\n",
      "#define FNMATCH_IS_ENABLED 0\n",
      "#define OTHER_ZERO_MAC 0\n",
      "#define stackblocksize() ( stacknleft ) \x2f\x2f alias\n",
      "#define stackblocksize() stacknleft\n",
      "#define sig_alias0() pending_sig\n",
      "#define dangling_alias0() undeclared_alias0_sym\n",
      "#define num_alias0() 123\n",
      "#define bad_alias() (stacknleft + 1)\n",
      "#define BAD_NEST(a(b)) 0\n",
      "#define BAD_COMMA(a b) 0\n",
      "#define DIV_MAC(a, b) (a / b)\n",
      "#define TINY2(a, b) a\n",
      "#define LEAD_EQ(a, b) = abcd\n",
      "#define CMP_EQ(a, b) (a == b)\n",
      "#define TRAIL_EQ(a, b) a =\n",
      "#define BOTH_LHS(a, b) (*a + *b = a)\n",
      "#define BOTH_RHS(a, b) (*a = a + b)\n",
      "#define NO_STAR(a, b) (a = b)\n",
      "#define NO_STAR_P1(a, b) (b = a)\n",
      "#define P1_NO_RHS0(a, b) (*b = 1)\n",
      "#define P1_BOTH_RHS(a, b) (*b = a + b)\n",
      "#define P0_NO_RHS1(a, b) (*a = 1)\n",
      "#define USTPUTC(c, p) (*p++ = (c)) /* store */\n",
      "#define USTPUTC(c, p) (*p++ = (c))\n",
      "#define REVPUTC(p, c) (*p = c)\n",
      "#define REVPUTC(p, c) (*p = c)\n",
      "#define NOT_STORE1(a, b) (*a = b;)\n",
      "#define NOT_STORE2(a, b) (*a += b)\n",
      "#define NOT_STORE3(a, b) (*a = b = 1)\n",
      "#define NOT_STORE4(a, b, c) (*a = b)\n",
      "#define NOT_STORE5(1) 0\n",
      "extern size_t stacknleft;\n",
      "extern void *stacknxt;\n",
      "typedef long long sig_atomic_t;\n",
      "typedef unsigned short my_wchar_t;\n",
      "_Noreturn void exverror(int cond, const char *msg, int ap);\n",
      "  "};
  static const char *const k_src_lines[] = {
      "#include \"sub/dash_ci_hdr.h\"\n",
      "#include \"nonexistent_dash_ci_hdr.h\"\n",
      "#define GLOB_ALTDIRFUNC 0\n",
      "#define exit sh_exit\n",
      "#define KWDOFFSET 8\n",
      "typedef struct { int x; } my_st_t;\n",
      "typedef union { int u; } my_un_t;\n",
      "typedef void *my_vp_t;\n",
      "typedef int my_arr4_t[4];\n",
      "typedef unsigned short my_wchar_t;\n",
      "extern const char *const parsekwd[];\n",
      "extern sig_atomic_t pending_sig;\n",
      "int sh_exit(int);\n",
      "long read(int, void *, unsigned long);\n",
      "int isatty(int);\n",
      "void va_end(int);\n",
      "int sh_error(const char *msg, int bad) {\n",
      "  int ap = 0;\n",
      "  if (bad) {\n",
      "  err:\n",
      "    exverror(1, msg, ap);\n",
      "    return 1;\n",
      "  }\n",
      "  exverror(1, msg, ap);\n",
      "  va_end(ap);\n",
      "}\n",
      "static int input_get(int *pf, char *__restrict rptr, int u_cond) {\n",
      "#ifdef SMALL\n",
      "#ifdef SMALL_INNER\n",
      "  if (u_cond) return 0;\n",
      "#endif\n",
      "#endif\n",
      "  return (0 ? (1 ? *pf : 2) : 1) + (FNMATCH_IS_ENABLED ? u_cond : 0);\n",
      "}\n",
      "int fmt_tern(size_t length, int ret) {\n",
      "  short sa = 1, sb = 2;\n",
      "  double dv = 2.0;\n",
      "  char *pa = 0, *pb = 0;\n",
      "  int x = (ret ? sa : sb) + (ret ? sa : ret);\n",
      "  double d2 = (ret ? dv : 1) + (ret ? 1 : dv);\n",
      "  size_t u2 = (ret ? 1u : length) + (ret ? (size_t)1 : (size_t)2);\n",
      "  char *pc = (ret ? pa : pb);\n",
      "  int pdiff = (ret ? pa : 0) - (ret ? 0 : pb);\n",
      "  int ntern = (ret ? (sa ? length : 1) : 2) + (ret ? sa ? length : 1 : "
      "2);\n",
      "  int uk1 = (ret ? 1 : UNK_T1) + (ret ? UNK_T1 : UNK_T2);\n",
      "  if (pc != 0 && d2 > 0.0 && u2 > 0) ret += x + pdiff + ntern + uk1;\n",
      "  return ret > (int)length ? length : ret;\n",
      "}\n",
      "int dash_cov_fn(char *os, size_t length, long long wide_fd, "
      "IF_MASK(long mask_p)) {\n",
      "  char *s = os;\n",
      "  char arr[16];\n",
      "  char (*row_ptr)[4] = 0;\n",
      "  const char *const *pp = parsekwd;\n",
      "  int t = 0;\n",
      "  int len = 1;\n",
      "  unsigned bits = ~0U;\n",
      "  wchar_t ifs0_std;\n",
      "  my_wchar_t ifs0;\n",
      "  my_un_t un_v;\n",
      "  my_vp_t vp_v = 0;\n",
      "  my_arr4_t ar_v;\n",
      "  char *p;\n",
      "  my_st_t uninit_s;\n",
      "  arr[0] = 0;\n",
      "  un_v.u = 0;\n",
      "  ar_v[0] = (int)(vp_v != 0) + un_v.u;\n",
      "  if (len) { ifs0_std = 32; ifs0 = 32; }\n",
      "  if (ifs0_std == 32 && ifs0 == 32) t = ar_v[0];\n",
      "  switch (t) { default: p = s; uninit_s.x = 1; break; }\n",
      "  if (p != 0 && uninit_s.x > 0) {\n",
      "    char *p = (char *)stacknxt;\n",
      "    p[0] = 1;\n",
      "  }\n",
      "  mflag = t = 0;\n",
      "  t = ((mflag)= 0);\n",
      "  plain_alias = t;\n",
      "  ptr_sub_alias = t;\n",
      "  t = dangling_obj + non_arr_sub_alias + dangling_alias0() + "
      "unk_fn0();\n",
      "  t = (int)sig_alias0();\n",
      "  t = (len <<= 1) + (len >>= 1) + (len <= 1) + (len >= 1) + (len += "
      "1);\n",
      "  ret_lbl:\n",
      "  len ? plain_ch = length : (plain_ch = 0);\n",
      "  len ? (plain_ch = 0) : (plain_ch = length);\n",
      "  if (len) t = 1; else plain_ch = length;\n",
      "  bits = ~(KWDOFFSET | 1);\n",
      "  bits = ~UNK_RAW_MASK;\n",
      "  bits = ~sh_exit(0);\n",
      "  bits = ~mask_p;\n",
      "  USTPUTC(t, s);\n",
      "  SUBPUTC(t, s);\n",
      "  USTPUTC('$', s);\n",
      "  USTPUTC(length, t);\n",
      "  USTPUTC(length, arr);\n",
      "  USTPUTC(length, pp);\n",
      "  USTPUTC(length, row_ptr);\n",
      "  USTPUTC(length, vp_v);\n",
      "  USTPUTC(length, ptr_arr_alias);\n",
      "  REVPUTC(s, length);\n",
      "  t = read(0, arr, 4);\n",
      "  t = pp - parsekwd + KWDOFFSET;\n",
      "  t = KWDOFFSET + (pp - parsekwd);\n",
      "  t = s - arr;\n",
      "  t = 128 + pending_sig;\n",
      "  t = isatty(wide_fd);\n",
      "  if (len >= stackblocksize()) t = 1;\n",
      "  if ((!t) == bits || (t == len) == bits || (len ? 0 : 1) < bits || "
      "bits == 0) t = 2;\n",
      "  plain_ch = !t;\n",
      "out:\n",
      "  return s - os;\n",
      "}\n"};
  static const char *const k_watcom_lines[] = {
      "#ifdef mkinit\n",    "RESET {\n",
      "  int r = 0;\n",     "}\n",
      "#endif\n",           "void outmem(const char *p, size_t n) {\n",
      "  if (p && n) {}\n", "}\n"};
  char mem_buf[2048];
  char hdr_buf[3072];
  char src_buf[8192];
  char wat_buf[512];
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
  cdd_c_error_t rc;
  int fk;

  ASSERT_EQ(CDD_C_SUCCESS, vf_test_join_lines(k_mem_hdr_lines,
                                              sizeof(k_mem_hdr_lines) /
                                                  sizeof(k_mem_hdr_lines[0]),
                                              mem_buf, sizeof(mem_buf)));
  ASSERT_EQ(CDD_C_SUCCESS,
            vf_test_join_lines(k_hdr_lines,
                               sizeof(k_hdr_lines) / sizeof(k_hdr_lines[0]),
                               hdr_buf, sizeof(hdr_buf)));
  ASSERT_EQ(CDD_C_SUCCESS,
            vf_test_join_lines(k_src_lines,
                               sizeof(k_src_lines) / sizeof(k_src_lines[0]),
                               src_buf, sizeof(src_buf)));
  ASSERT_EQ(CDD_C_SUCCESS, vf_test_join_lines(k_watcom_lines,
                                              sizeof(k_watcom_lines) /
                                                  sizeof(k_watcom_lines[0]),
                                              wat_buf, sizeof(wat_buf)));

  ASSERT_EQ(CDD_C_SUCCESS, makedirs("test_dash_ci_tmp/sub"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_dash_ci_tmp/dash_ci_mem.h", mem_buf));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_dash_ci_tmp/sub/dash_ci_hdr.h", hdr_buf));

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE;
  cfg.include_dirs = k_inc_dirs;
  cfg.num_include_dirs = 2u;

  /* Direct `cdd_transform_msvc` pass without pre-folding by `c_lowering` */
  {
    static const char *const k_direct_msvc =
        "#include \"sub/dash_ci_hdr.h\"\n"
        "void lbl_unused_fn(int u_lbl, int u_z) {\n"
        "  entry_l: if ((OTHER_ZERO_MAC ? 1 : 0) + (SAME_LEN_NOT_ZERO_ ? 1 : 0)"
        " + (0 ? (1 ? u_z : 2) : 0) + (FNMATCH_IS_ENABLED ? u_z : 0)) return;\n"
        "}\n"
        "void attr_decl_fn(int c, size_t sz) {\n"
        "  char tch = 0;\n"
        "  int ATTR_WRAP(1) av;\n"
        "  if (c) { av = 1; }\n"
        "  c ? 0 : tch = sz;\n"
        "  if (av && tch) return;\n"
        "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_direct_msvc), &tree));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_pool_string_safe(tree, "test_dash_ci_tmp",
                                   (const char **)&tree->source_dir));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "__cdd_unused_param(&u_lbl);") != NULL);
    ASSERT(strstr(out, "__cdd_unused_param(&u_z);") != NULL);
    free(out);
    out = NULL;
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
  }

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));

  /* Round-2 reparse + `cdd_transform_msvc` exercises `#undef` idempotency */
  {
    char *round1_out = out;
    out = NULL;
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(round1_out), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    free(round1_out);
  }

  ASSERT(strstr(out, "va_end(ap);") == NULL);
  ASSERT(strstr(out, "return 1;") == NULL);
  ASSERT(strstr(out, "#ifdef exit\n#undef exit\n#endif") != NULL);
  ASSERT(
      strstr(out, "#ifdef GLOB_ALTDIRFUNC\n#undef GLOB_ALTDIRFUNC\n#endif") !=
      NULL);
  ASSERT(strstr(out, "__cdd_unused_param((const volatile void *)&rptr);") !=
         NULL);
  ASSERT(strstr(out, "__cdd_unused_param(&pf);") != NULL);
  ASSERT(strstr(out, "__cdd_unused_param(&u_cond);") != NULL);
  ASSERT(strstr(out, "p__cdd_shadow_") != NULL);
  ASSERT(strstr(out, "wchar_t ifs0_std = 0;") != NULL);
  ASSERT(strstr(out, "my_wchar_t ifs0 = 0;") != NULL);
  ASSERT(strstr(out, "mflag = (char)(t = 0);") != NULL);
  ASSERT(strstr(out, "plain_alias = (char)(t);") != NULL);
  ASSERT(strstr(out, "bits = (unsigned)(~(KWDOFFSET | 1));") != NULL ||
         strstr(out, "bits = (unsigned int)(~(KWDOFFSET | 1));") != NULL);
  ASSERT(strstr(out, "USTPUTC((char)(t), s);") != NULL);
  ASSERT(strstr(out, "SUBPUTC((char)(t), s);") != NULL);
  ASSERT(strstr(out, "USTPUTC('$', s);") != NULL);
  ASSERT(strstr(out, "REVPUTC(s, (char)(length));") != NULL);
  ASSERT(strstr(out, "(size_t)(len) >= stackblocksize()") != NULL);
  ASSERT(strstr(out, "(unsigned)((!t)) == bits") != NULL ||
         strstr(out, "(unsigned int)((!t)) == bits") != NULL);
  ASSERT(strstr(out, "(unsigned)((t == len)) == bits") != NULL ||
         strstr(out, "(unsigned int)((t == len)) == bits") != NULL);
  ASSERT(strstr(out, "(unsigned)((len ? 0 : 1)) < bits") != NULL ||
         strstr(out, "(unsigned int)((len ? 0 : 1)) < bits") != NULL);
  ASSERT(strstr(out, "|| bits == 0)") != NULL);
  ASSERT(strstr(out, "plain_ch = !t;") != NULL);
  ASSERT(strstr(out, "return (int)(ret > (int)length ? length : ret);") !=
         NULL);
  ASSERT(strstr(out, "return (int)(s - os);") != NULL);
  ASSERT(strstr(out, "isatty((int)(wide_fd))") != NULL);

  free(out);
  out = NULL;
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* OpenWatcom DOS C89 `#ifdef mkinit RESET { ... } #endif` isolation */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_c89 = 1;
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(wat_buf), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "void outmem(") != NULL);
  free(out);
  out = NULL;
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE;
  cfg.include_dirs = k_inc_dirs;
  cfg.num_include_dirs = 2u;
  {
    static const char *const k_msvc_micro =
        "#include \"nonexistent_dash_ci_hdr.h\"\n"
        "#include \"sub/dash_ci_hdr.h\"\n"
        "#define KWDOFFSET 8\n"
        "static int mini_pp_u(int *pf, int u_c) {\n"
        "#ifdef SMALL\n"
        "  if (u_c) return 0;\n"
        "#endif\n"
        "  return 0;\n"
        "}\n"
        "int mini_sc_fn(char *s, size_t sz) {\n"
        "  unsigned b = ~(KWDOFFSET | 1);\n"
        "  char c = plain_alias;\n"
        "  USTPUTC(sz, s);\n"
        "  return (int)b + c + ((int)sz >= stackblocksize()) + "
        "mini_pp_u(0, 0);\n"
        "}\n";
    for (fk = 1; fk <= 5000; fk++) {
      int rem = 0;
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_msvc_micro), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      mrc = cdd_transform_msvc(tree, &cfg);
      rem = g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
      if (mrc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
  for (fk = 1; fk <= 2500; fk++) {
    int rem = 0;
    cdd_c_error_t mrc;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
    CDD_STEP_FAIL_BEGIN(fk);
    mrc = cdd_transform_msvc(tree, &cfg);
    rem = g_cdd_step_fail;
    CDD_STEP_FAIL_BEGIN(0);
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
    if (mrc == CDD_C_SUCCESS && rem > 0)
      break;
  }
  for (fk = 1; fk <= 400; fk++) {
    int rem = 0;
    cdd_c_error_t grc;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
    CDD_STEP_FAIL_BEGIN(fk);
    grc = cdd_transform_gnu(tree, &cfg);
    rem = g_cdd_step_fail;
    CDD_STEP_FAIL_BEGIN(0);
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
    if (grc == CDD_C_SUCCESS && rem > 0)
      break;
  }
  for (fk = 1; fk <= 400; fk++) {
    int rem = 0;
    cdd_c_error_t clrc;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_buf), &tree));
    CDD_STEP_FAIL_BEGIN(fk);
    clrc = cdd_transform_c_lowering(tree, &cfg);
    rem = g_cdd_step_fail;
    CDD_STEP_FAIL_BEGIN(0);
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
    if (clrc == CDD_C_SUCCESS && rem > 0)
      break;
  }
#endif

  remove("test_dash_ci_tmp/sub/dash_ci_hdr.h");
  remove("test_dash_ci_tmp/dash_ci_mem.h");
  rmdir("test_dash_ci_tmp/sub");
  rmdir("test_dash_ci_tmp");
  PASS();
}

/**
 * @brief Covers multidimensional compound-literal macro leaf rows, `##`/`#`
 * function-like macro expansion, `GLOB_ALTDIRFUNC` token-0/idempotency, VLA
 * `sizeof(vla)` bounds, GNU `noreturn`/`typeof` block edges, and BSD `funopen`
 * seek callback `fpos_t` -> `off_t` lowering plus step/OOM fault sweeps.
 *
 * @return Greatest test status.
 */
TEST test_c_lowering_and_bsd_funopen_full_branch_edges(void) {
  static const char *const k_c89_lines[] = {
      "#define GLOB_ALTDIRFUNC 0\n",
      "struct PasteBox { int xy; const char *s; };\n",
      "#define PASTE_A(a, b) a \t## \tb, # \tb\n",
      "#define PASTE_LEAD(a) ## \ta, #a\n",
      "#define PASTE_END(a) a##, #a\n",
      "#define PASTE_TAIL(a) 1, a##\n",
      "#define STR_M(ab, z, xy) 1, #xy + 0\n",
      "#define STR_END(xy) 1, #xy\n",
      "#define BAD_H1(x) x, #\n",
      "#define BAD_H2(x) x, #1\n",
      "#define BAD_H3(ab, z) 1, #zz\n",
      "#define NO_PARAM_H() 1, #zz\n",
      "int mat_and_vla(int n, int abcdef, int other_id, int vla99) {\n",
      "  int xy = 9;\n",
      "  char m2d[2][4] = { [0] = { (char)n, 0 }, \"lo\" };\n",
      "  struct PasteBox p1 = (struct PasteBox){ PASTE_A(x, y) };\n",
      "  struct PasteBox p2 = (struct PasteBox){ PASTE_LEAD(xy) };\n",
      "  struct PasteBox p3 = (struct PasteBox){ PASTE_END(xy) };\n",
      "  struct PasteBox p4 = (struct PasteBox){ PASTE_TAIL(\"s\") };\n",
      "  struct PasteBox p5 = (struct PasteBox){ STR_M(1, 2, \"q\\\\p\") };\n",
      "  struct PasteBox p6 = (struct PasteBox){ STR_END(ok) };\n",
      "  struct PasteBox p7 = (struct PasteBox){ BAD_H1(1) };\n",
      "  struct PasteBox p8 = (struct PasteBox){ BAD_H2(1) };\n",
      "  struct PasteBox p9 = (struct PasteBox){ BAD_H3(1, 2) };\n",
      "  struct PasteBox p10 = (struct PasteBox){ NO_PARAM_H() };\n",
      "  int vla01[n];\n",
      "  int vla02[n + 1];\n",
      "  char b1[sizeof(vla01)];\n",
      "  char b2[sizeof vla02];\n",
      "  int c1[abcdef];\n",
      "  int c2[sizeof()];\n",
      "  int c3[sizeof(int *)];\n",
      "  int c4[sizeof 4];\n",
      "  int c5[sizeof(other_id)];\n",
      "  int c6[sizeof(vla99)];\n",
      "  vla01[0] = m2d[1][0] + p1.xy + p2.xy + p3.xy + p4.xy + p5.xy + ",
      "p6.xy + p7.xy + p8.xy + p9.xy + p10.xy;\n",
      "  vla02[0] = c1[0] + c2[0] + c3[0] + c4[0] + c5[0] + c6[0];\n",
      "  b1[0] = (char)vla01[0];\n",
      "  b2[0] = (char)vla02[0];\n",
      "  return b1[0] + b2[0];\n",
      "}\n"};
  static const char *const k_gnu_lines[] = {
      "RESET { int r = 0; }\n",
      "struct { int a; } __attribute__((aligned(8))) g_agg_al;\n",
      "typedef struct { int a; }\n",
      "#ifdef PP_AGG_GUARD\n",
      "#endif\n",
      "__attribute__((aligned(8))) pp_agg_td_t;\n",
      "_Noreturn void die_nr(int c);\n",
      "void va_end(int);\n",
      "void foobar(int);\n",
      "int nr_no_semi_end(void) { die_nr(1); return 1 }\n",
      "int nr_edges(int m) {\n",
      "  int ap = 0;\n",
      "  if (m == 1) { die_nr(1); __attribute__((unused)) va_end(ap); }\n",
      "  if (m == 2) { die_nr(1); foobar(ap); }\n",
      "  if (m == 3) { die_nr(1); va_end + 1; }\n",
      "  if (m == 4) { die_nr(1); va_end(1); }\n",
      "  if (m == 5) { die_nr(1); va_end(ap, 1); }\n",
      "  if (m == 6) { die_nr(1); va_end(ap) + 1; }\n",
      "  if (m == 7) { die_nr(1); va_end(ap); ap = 1; }\n",
      "  if (m == 8) { die_nr(1); return __attribute__((unused)) 1; }\n",
      "  if (m == 9) { die_nr(1); return 1; ap = 2; }\n",
      "  if (m == 10) { die_nr(1); return ({ 1; }); }\n",
      "  if (m == 11) { die_nr(1); return\n#ifdef NR_PP_RET\n1\n#endif\n; }\n",
      "  if (m == 12) { die_nr(1); return 1 }\n",
      "  return ap;\n",
      "}\n"};
  static const char *const k_bsd_no_fun =
      "int plain_bsd_fn(int x) { return x; }\n";
  static const char *const k_bsd_eof1 =
      "void f(void) { funopen(0, 0, 0, sk0, 0); }\nint eof_id";
  static const char *const k_bsd_eof2 =
      "void f(void) { funopen(0, 0, 0, sk0, 0); }\nint sk0(int a)";
  static const char *const k_bsd_lines[] = {
      "funopen(0, 0, 0, sk0, 0);\n",
      "#include <stdio.h>\n",
      "typedef long long fpos_t;\n",
      "typedef long long off_t;\n",
      "struct FHolder { int (*funopen)(int); };\n",
      "int g_bsd_arr[2];\n",
      "static int gcc_fwd_p(int n; int a);\n",
      "static fpos_t sk0(void *c, fpos_t p, int w);\n",
      "static fpos_t sk1(void *c, fpos_t p, int w);\n",
      "static fpos_t seek(void *c, fpos_t p, int w);\n",
      "static int not_sk(int x) { return x; }\n",
      "static fpos_t sk0(void *c, fpos_t p, int w) {\n",
      "  fpos_t loc = p;\n",
      "  if (c) { loc = 0; }\n",
      "  return (c != 0 || w != 0) ? loc : -1;\n",
      "}\n",
      "static fpos_t sk1(void *c, fpos_t p, int w) {\n",
      "  return (c != 0 && w == 0) ? p : 0;\n",
      "}\n",
      "static fpos_t seek(void *c, fpos_t p, int w) {\n",
      "  return (c != 0 || w != 0) ? p : 0;\n",
      "}\n",
      "fpos_t g_sk_expr = sk1(0, 0, 0) + 1;\n",
      "void use_funopen(struct FHolder h, struct FHolder *hp) {\n",
      "  int funopen_v = 0;\n",
      "  int q = (int)sk1(0, 0, 0) + 1;\n",
      "  h.funopen(1);\n",
      "  hp->funopen(1);\n",
      "  funopen_v = q;\n",
      "  funopen(0, (1, 2));\n",
      "  funopen(0, 0, 0, sk0, 0, 9);\n",
      "  funopen(0, 0, 0, , 0);\n",
      "  funopen(0, 0, 0, NULL, 0);\n",
      "  funopen(0, 0, 0, 0, 0);\n",
      "  funopen(0, 0, 0, (funopen_v + 1), 0);\n",
      "  funopen(0, 0, 0, (&sk1), 0);\n",
      "  funopen(0, 0, 0, sk1, 0);\n",
      "  funopen(0, 0, 0, seek, 0);\n",
      "}\n",
      "int sk0_expr = sizeof(int);\n"};
  char k_c89_src[3072];
  char k_gnu_src[3072];
  char k_bsd_src[3072];
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  char *out2 = NULL;
  cdd_transform_config_t cfg;
  cdd_c_error_t rc;
  int fk;

  ASSERT_EQ(CDD_C_SUCCESS,
            vf_test_join_lines(k_c89_lines,
                               sizeof(k_c89_lines) / sizeof(k_c89_lines[0]),
                               k_c89_src, sizeof(k_c89_src)));
  ASSERT_EQ(CDD_C_SUCCESS,
            vf_test_join_lines(k_gnu_lines,
                               sizeof(k_gnu_lines) / sizeof(k_gnu_lines[0]),
                               k_gnu_src, sizeof(k_gnu_src)));
  ASSERT_EQ(CDD_C_SUCCESS,
            vf_test_join_lines(k_bsd_lines,
                               sizeof(k_bsd_lines) / sizeof(k_bsd_lines[0]),
                               k_bsd_src, sizeof(k_bsd_src)));

  /* 1. C89 lowering + idempotent GLOB_ALTDIRFUNC re-run */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_c89 = 1;
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_c89_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "__cdd_row") != NULL);
  ASSERT(
      strstr(out, "#ifdef GLOB_ALTDIRFUNC\n#undef GLOB_ALTDIRFUNC\n#endif") !=
      NULL);
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(out), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_c_lowering(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out2));
  free(out);
  out = NULL;
  free(out2);
  out2 = NULL;
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* 2. GNU noreturn & typeof aggregate/non-aggregate block edges */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_c89 = 1;
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_gnu_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnu(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "foobar(ap);") != NULL);
  free(out);
  out = NULL;
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* 3. BSD `funopen` 4th-argument seek callback `fpos_t` -> `off_t` */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_BSD_COMPAT;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_bsd_no_fun), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_bsd_eof1), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_bsd_eof2), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_bsd_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "static off_t sk0(void *c, off_t p, int w);") != NULL);
  ASSERT(strstr(out, "static off_t sk1(void *c, off_t p, int w);") != NULL);
  ASSERT(strstr(out, "off_t loc =") != NULL);
  free(out);
  out = NULL;
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  /* Step-fail and allocation OOM sweeps across micro-fixtures and edge TUs */
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_c89 = 1;
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
  {
    static const char *const k_m2d_micro =
        "struct PasteBox { int xy; const char *s; };\n"
        "#define PASTE_A(a, b) a \t## \tb, # \tb\n"
        "#define STR_M(ab, z, xy) 1, #xy + 0\n"
        "int m2_fn(int n) {\n"
        "  int xy = 1;\n"
        "  char m[2][4] = { [0] = { (char)n, 0 }, \"lo\" };\n"
        "  struct PasteBox p1 = (struct PasteBox){ PASTE_A(x, y) };\n"
        "  struct PasteBox p2 = (struct PasteBox){ STR_M(1, 2, \"q\\\\p\") };\n"
        "  return m[1][0] + p1.xy + p2.xy;\n"
        "}\n";
    for (fk = 1; fk <= 5000; fk++) {
      int rem = 0;
      cdd_c_error_t clrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_m2d_micro), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      clrc = cdd_transform_c_lowering(tree, &cfg);
      rem = g_cdd_step_fail;
      CDD_STEP_FAIL_BEGIN(0);
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
      if (clrc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
  for (fk = 1; fk <= 600; fk++) {
    int rem = 0;
    cdd_c_error_t clrc;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_c89_src), &tree));
    CDD_STEP_FAIL_BEGIN(fk);
    clrc = cdd_transform_c_lowering(tree, &cfg);
    rem = g_cdd_step_fail;
    CDD_STEP_FAIL_BEGIN(0);
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
    if (clrc == CDD_C_SUCCESS && rem > 0)
      break;
  }
  for (fk = 1; fk <= 300; fk++) {
    int rem = 0;
    cdd_c_error_t clrc;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_c89_src), &tree));
    g_cdd_alloc_fail = fk;
    clrc = cdd_transform_c_lowering(tree, &cfg);
    rem = g_cdd_alloc_fail;
    g_cdd_alloc_fail = 0;
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
    if (clrc == CDD_C_SUCCESS && rem > 0)
      break;
  }

  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
  {
    static const char *const k_gnu_nr_micro =
        "_Noreturn void die_nr(int c);\n"
        "void va_end(int);\n"
        "int nr_va_m(int ap) { die_nr(1); va_end(ap); }\n";
    for (fk = 1; fk <= 500; fk++) {
      int rem = 0;
      cdd_c_error_t grc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_gnu_nr_micro), &tree));
      g_cdd_alloc_fail = fk;
      grc = cdd_transform_gnu(tree, &cfg);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
      if (grc == CDD_C_SUCCESS && rem > 0)
        break;
    }
  }
  for (fk = 1; fk <= 400; fk++) {
    int rem = 0;
    cdd_c_error_t grc;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_gnu_src), &tree));
    CDD_STEP_FAIL_BEGIN(fk);
    grc = cdd_transform_gnu(tree, &cfg);
    rem = g_cdd_step_fail;
    CDD_STEP_FAIL_BEGIN(0);
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
    if (grc == CDD_C_SUCCESS && rem > 0)
      break;
  }

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_BSD_COMPAT;
  for (fk = 1; fk <= 600; fk++) {
    int rem = 0;
    cdd_c_error_t mrc;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_bsd_src), &tree));
    CDD_STEP_FAIL_BEGIN(fk);
    mrc = cdd_transform_msvc(tree, &cfg);
    rem = g_cdd_step_fail;
    CDD_STEP_FAIL_BEGIN(0);
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
    if (mrc == CDD_C_SUCCESS && rem > 0)
      break;
  }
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
  RUN_TEST(test_dash_windows_cst_lowering_and_oom);
  RUN_TEST(test_c_lowering_and_bsd_funopen_full_branch_edges);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_VFORK_LOWERING_H */
