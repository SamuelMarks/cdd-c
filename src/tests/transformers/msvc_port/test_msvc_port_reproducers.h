/**
 * @file test_msvc_port_reproducers.h
 * @brief Unit tests for MSVC port reproducers, indirect calls, SDK collisions,
 * and dynamic table scaling.
 */

#ifndef TEST_CDD_TRANSFORM_MSVC_PORT_REPRODUCERS_H
#define TEST_CDD_TRANSFORM_MSVC_PORT_REPRODUCERS_H

/* clang-format off */
#include "transformers/msvc_port/test_msvc_port.h"
/* clang-format on */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Verifies indirect function-pointer calls (`if (...)
 * c->funcs->close(c)` and `(void)o->close(o)`) and `safe_crt` `strerror`
 * block-wrapping inside unbraced `if` / `else if` / `else` branches.
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_indirect_calls_and_strerror_bracing(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  /* Reproducer 1a & 1b under both modern MSVC and --with-auto-win-msvc */
  {
    static const char k_rep1[] = "struct F { void (*close)(void *); };\n"
                                 "struct C { const struct F *funcs; };\n"
                                 "struct Ops { int (*close)(void *); };\n"
                                 "void f1(struct C *c, struct Ops *o) {\n"
                                 "  if (c->funcs && c->funcs->close)\n"
                                 "    c->funcs->close(c);\n"
                                 "  (void)o->close(o);\n"
                                 "}\n";
    int mode;
    for (mode = 0; mode < 2; mode++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      if (mode == 1) {
        cfg.with_auto_win_msvc =
            (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE |
             CDD_AWM_FLAG_BSD_COMPAT);
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_rep1), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      ASSERT(strstr(out, "if (c->funcs && c->funcs->close)") != NULL);
      ASSERT(strstr(out, "& &") == NULL);
      ASSERT(strstr(out, "((void)") == NULL);
      if (mode == 0) {
        ASSERT(strstr(out, "c->funcs->close(c);") != NULL);
        ASSERT(strstr(out, "(void)o->close(o);") != NULL);
      } else {
        ASSERT(strstr(out, "(c -> funcs->close)(c);") != NULL);
        ASSERT(strstr(out, "(void)(o->close)(o);") != NULL);
      }
      free(out);
      out = NULL;
    }
  }

  /* Reproducer 2: unbraced `if` / `else if` / `else` with `strerror` + Safe CRT
   */
  {
    static const char k_rep2[] = "char *strerror(int);\n"
                                 "void log_msg(const char *);\n"
                                 "void f(int a, int b, int err) {\n"
                                 "  if (a)\n"
                                 "    log_msg(strerror(err));\n"
                                 "  else if (b)\n"
                                 "    log_msg(strerror(err));\n"
                                 "  else\n"
                                 "    log_msg(strerror(err));\n"
                                 "}\n";
    int sc_mode;
    for (sc_mode = 0; sc_mode < 2; sc_mode++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.safe_crt_mode =
          (sc_mode == 0) ? CDD_SAFE_CRT_GUARDED : CDD_SAFE_CRT_MSVC_ONLY;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_rep2), &tree));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_transform_pipeline(
                    tree, CDD_PASS_MSVC_PORT | CDD_PASS_SAFE_CRT, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      ASSERT(strstr(out, "if (a) {") != NULL);
      ASSERT(strstr(out, "else if (b) {") != NULL);
      ASSERT(strstr(out, "else {") != NULL);
      ASSERT(strstr(out, "strerror_s") != NULL);
      ASSERT(strstr(out, "};") == NULL);
      free(out);
      out = NULL;
    }
  }
  PASS();
}

/**
 * @brief Verifies Windows SDK `#undef` ordering around user `#define`s,
 * `<winnt.h>` `CHAR`/`SHORT`/`INT`/`LONG` typedef collisions, `<io.h>` `eof`
 * collision, and `restrict` protection inside token-pasting macro arguments.
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_sdk_collisions_and_restrict(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc =
      (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE | CDD_AWM_FLAG_BSD_COMPAT);

  /* Bug 3a-1: `#define ERROR(...)` followed by `ERROR("bad");` */
  {
    static const char k_3a1[] =
        "#define ERROR(...) do { printf(__VA_ARGS__); return 0; } while (0)\n"
        "int f(char *b) { if (*b) { ERROR(\"bad\"); } return 1; }\n";
    const char *def_p;
    const char *undef_p;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_3a1), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    def_p = strstr(out, "#define ERROR(");
    undef_p = strstr(out, "#undef ERROR");
    ASSERT(def_p != NULL);
    ASSERT(undef_p != NULL && undef_p < def_p);
    ASSERT(strstr(def_p, "#undef ERROR") == NULL);
    free(out);
    out = NULL;
  }

  /* Bug 3a-2 & 3a-3: `#define ERROR 4` + `#define FALSE/TRUE` + SDK type uses
   */
  {
    static const char k_3a2[] =
        "#define ERROR 4\n"
        "#define FALSE 0\n"
        "#define TRUE 1\n"
        "enum { YANKONLY = FALSE, YANKDEL = TRUE };\n"
        "BOOL sdk_fn(DWORD x, IN CHAR *p, OUT LONG *q) { (void)x; (void)p; "
        "(void)q; return ERROR; }\n";
    const char *def_err;
    const char *def_true;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_3a2), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    def_err = strstr(out, "#define ERROR 4");
    def_true = strstr(out, "#define TRUE 1");
    ASSERT(def_err != NULL && def_true != NULL);
    ASSERT(strstr(def_err, "#undef ERROR") == NULL);
    ASSERT(strstr(def_true, "#undef FALSE") == NULL);
    ASSERT(strstr(def_true, "#undef TRUE") == NULL);
    ASSERT(strstr(out, "#define DWORD") == NULL);
    ASSERT(strstr(out, "#define BOOL") == NULL);
    ASSERT(strstr(out, "#define CHAR") == NULL);
    ASSERT(strstr(out, "#define LONG") == NULL);
    ASSERT(strstr(out, "#undef IN") == NULL);
    ASSERT(strstr(out, "#undef OUT") == NULL);
    free(out);
    out = NULL;
  }

  /* External header `#define ERROR`: TU only references `ERROR` -> no `#undef`
   */
  {
    static const char k_ext_err[] = "int f(void) { return ERROR; }\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_ext_err), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out, "#undef ERROR") == NULL);
    free(out);
    out = NULL;
  }

  /* Bug 3b-1 & 3b-2: `<windows.h>` `CHAR`/`SHORT`/`INT`/`LONG` & `<io.h>` `eof`
   */
  {
    static const char k_3b[] =
        "#include <windows.h>\n"
        "#include <io.h>\n"
        "enum size_spec { NO_SIZE, CHAR, SHORT, INT, LONG };\n"
        "enum { eof = 1 << 11 };\n";
    cdd_transform_config_t def_cfg;
    const char *inc_io;
    const char *enum_ss;
    memset(&def_cfg, 0, sizeof(def_cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_3b), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &def_cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    inc_io = strstr(out, "#include <io.h>");
    enum_ss = strstr(out, "enum size_spec");
    ASSERT(inc_io != NULL && enum_ss != NULL && inc_io < enum_ss);
    ASSERT(strstr(inc_io, "#define CHAR __awm_tu_CHAR") != NULL);
    ASSERT(strstr(inc_io, "#define SHORT __awm_tu_SHORT") != NULL);
    ASSERT(strstr(inc_io, "#define INT __awm_tu_INT") != NULL);
    ASSERT(strstr(inc_io, "#define LONG __awm_tu_LONG") != NULL);
    ASSERT(strstr(inc_io, "#define eof __awm_tu_eof") != NULL);
    free(out);
    out = NULL;
  }

  /* Bug 4: `FLAG(restrict)` preserved while pointer `restrict` lowers */
  {
    static const char k_rep4[] = "#define FLAG_restrict 1\n"
                                 "#define FLAG(x) (flags & FLAG_##x)\n"
                                 "int f(int flags, char * restrict p) {\n"
                                 "  (void)p;\n"
                                 "  return FLAG(restrict);\n"
                                 "}\n";
    cdd_target_msvc_profile_t profs[3];
    size_t pi;
    profs[0] = CDD_TARGET_PROFILE_MSVC_MODERN;
    profs[1] = CDD_TARGET_PROFILE_WATCOM;
    profs[2] = CDD_TARGET_PROFILE_ISO_C89;
    for (pi = 0; pi < 3; pi++) {
      cdd_transform_config_t rcfg;
      memset(&rcfg, 0, sizeof(rcfg));
      rcfg.target_profile = profs[pi];
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_rep4), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &rcfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      ASSERT(strstr(out, "FLAG(restrict)") != NULL);
      ASSERT(strstr(out, "FLAG(__restrict)") == NULL);
      if (pi == 0) {
        ASSERT(strstr(out, "char * __restrict p") != NULL);
      } else {
        ASSERT(strstr(out, "char *  p") != NULL);
      }
      free(out);
      out = NULL;
    }
  }
  PASS();
}

/**
 * @brief Verifies LLP64 `long long` & function-scoped taint, struct array
 * member `(long)d->name` / `(long)new->name` decay, `long *` pointer-slot
 * fields & locals (`toybox` `lib/args.c`), `%...l{d,u,x,X}` 64-bit format
 * upgrading (`C4477`), and OpenWatcom macro-prototype safety.
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_llp64_and_watcom_reproducers(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc = CDD_AWM_FLAG_LLP64_SAFE;

  /* Bug 5a: `long long` never corrupted to `long intptr_t` + scoped taint */
  {
    static const char k_5a[] =
        "void *objectGetVal(void *o);\n"
        "int getLongLongFromObject(void *o, long long *target) {\n"
        "  long long value;\n"
        "  value = (long)objectGetVal(o);\n"
        "  if (target) *target = value;\n"
        "  return 0;\n"
        "}\n"
        "int taintLocalOnly(void *o) {\n"
        "  long delay;\n"
        "  delay = (long)objectGetVal(o);\n"
        "  return (int)delay;\n"
        "}\n"
        "int cleanOtherFn(void) {\n"
        "  long delay = 100;\n"
        "  long value = 200;\n"
        "  return (int)(delay + value);\n"
        "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_5a), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out, "long intptr_t") == NULL);
    ASSERT(strstr(out, "long long value;") != NULL);
    ASSERT(strstr(out, "value = (intptr_t)objectGetVal(o);") != NULL);
    ASSERT(strstr(out, "intptr_t delay;") != NULL);
    ASSERT(strstr(out, "long delay = 100;") != NULL);
    ASSERT(strstr(out, "long value = 200;") != NULL);
    free(out);
    out = NULL;
  }

  /* Bug 5b: struct array member `(long)d->name` and `(long)new->name` */
  {
    static const char k_5b[] =
        "struct dirtree { char again, name[]; };\n"
        "void f(struct dirtree *d, struct dirtree *new) {\n"
        "  intptr_t a = (long)d->name;\n"
        "  intptr_t b = (long)new->name;\n"
        "  uintptr_t c = (unsigned long)d->name;\n"
        "  long sc = (long)d->again;\n"
        "  (void)a; (void)b; (void)c; (void)sc;\n"
        "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_5b), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out, "(intptr_t)d->name") != NULL);
    ASSERT(strstr(out, "(intptr_t)new->name") != NULL);
    ASSERT(strstr(out, "(uintptr_t)d->name") != NULL);
    ASSERT(strstr(out, "(long)d->again") != NULL);
    free(out);
    out = NULL;
  }

  /* Bug 5c: `toybox` `lib/args.c` `long *arg`, `union { long l; }`, `nextarg`
   */
  {
    static const char k_5c[] =
        "void free(void *);\n"
        "void llist_traverse(void *, void (*)(void *));\n"
        "struct opts { struct opts *next; long *arg; union { long l; double f; "
        "} val[3]; };\n"
        "extern union global_union this;\n"
        "void forget_arg(struct opts *opt) { if (opt->arg) "
        "llist_traverse((void *)*opt->arg, free); }\n"
        "void got(struct opts *opt, char *arg) { *(opt->arg) = (long)arg; }\n"
        "void parse(void) { long *nextarg = (long *)&this; nextarg++; }\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_5c), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out, "intptr_t *arg;") != NULL);
    ASSERT(strstr(out, "union { intptr_t l; double f; } val[3];") != NULL);
    ASSERT(strstr(out, "*(opt->arg) = (intptr_t)arg;") != NULL);
    ASSERT(strstr(out, "intptr_t *nextarg = (intptr_t *)&this;") != NULL);
    free(out);
    out = NULL;
  }

  /* Bug 5d: `C4477` `%08lx` / `%ld` / `%lu` with `intptr_t` & `size_t` */
  {
    static const char k_5d[] = "GLOBALS(\n"
                               "  intptr_t len;\n"
                               "  intptr_t linenum;\n"
                               ")\n"
                               "int printf(const char *, ...);\n"
                               "void f(char *p) {\n"
                               "  size_t filesize = 0;\n"
                               "  long loc = (long)p;\n"
                               "  printf(\"%08lx\", TT.len);\n"
                               "  printf(\"%ld\", TT.linenum);\n"
                               "  printf(\"%ld\\n\", filesize);\n"
                               "  printf(\"%lu\", loc);\n"
                               "}\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_5d), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out, "#define __AWM_FMT64_DEFINED") != NULL);
    ASSERT(strstr(out, "\"%08\" __AWM_PRIx64, (__awm_u64_t)(TT . len)") !=
           NULL);
    ASSERT(strstr(out, "\"%\" __AWM_PRId64, (__awm_i64_t)(TT . linenum)") !=
           NULL);
    ASSERT(strstr(out, "\"%\" __AWM_PRId64 \"\\n\", (__awm_i64_t)(filesize)") !=
           NULL);
    ASSERT(strstr(out, "\"%\" __AWM_PRIu64, (__awm_u64_t)(loc)") != NULL);
    free(out);
    out = NULL;
  }

  /* Bug 5e: OpenWatcom prototype & multi-arg / `##` macro safety */
  {
    static const char k_5e[] =
        "#define pw_encrypt(a,b,c) pw_encrypt(a,b)\n"
        "#define JOIN3(a, b, c) a##_##b##_##c\n"
        "extern char *pw_encrypt(const char *a, const char *b, int c);\n"
        "int JOIN3(foo, bar, baz)(void) { return 0; }\n";
    cdd_transform_config_t wcfg;
    memset(&wcfg, 0, sizeof(wcfg));
    wcfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_5e), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &wcfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out,
                  "extern char *pw_encrypt(const char *a, const char *b, int "
                  "c);") != NULL);
    ASSERT(strstr(out, "JOIN3(foo, bar, baz)") != NULL);
    free(out);
    out = NULL;
  }

  /* Fault-injection sweep across all new passes */
#ifdef CDD_BUILD_TESTS
  {
    static const char k_fi1[] =
        "#include <windows.h>\n"
        "#define FLAG_restrict 1\n"
        "#define FLAG(x) (flags & FLAG_##x)\n"
        "#define ERROR 4\n"
        "char *strerror(int);\n"
        "void log_msg(const char *);\n"
        "enum size_spec { NO_SIZE, CHAR, SHORT };\n"
        "struct opts { long *arg; union { long l; double f; } val[2]; char "
        "name[]; };\n"
        "extern union gu this;\n";
    static const char k_fi2[] =
        "int fi_fn(struct opts *o, char * restrict p, int flags, int a) {\n"
        "  size_t sz = 0;\n"
        "  long *na = (long *)&this;\n"
        "  *(o->arg) = (long)p;\n"
        "  if (o->arg) log_msg((const char *)(void *)*o->arg);\n"
        "  if (a)\n"
        "    log_msg(strerror(flags));\n"
        "  else\n"
        "    log_msg(strerror(a));\n"
        "  printf(\"%% %*.*s %08lx %lld %hhd %zu\", 1, 1, p, sz, 1LL, 0, sz);\n"
        "  (void)na; (void)(long)o->name;\n"
        "  return FLAG(restrict) + FLAG(__restrict) + FLAG() + ERROR;\n"
        "}\n";
    char k_fi[1024];
    int fk;
    cdd_c_error_t rc;
    cdd_transform_config_t ficfg;
    CDD_SNPRINTF(k_fi, sizeof(k_fi), "%s%s", k_fi1, k_fi2);
    memset(&ficfg, 0, sizeof(ficfg));
    ficfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    ficfg.with_auto_win_msvc = (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE |
                                CDD_AWM_FLAG_BSD_COMPAT);
    for (fk = 1; fk <= 3500; ++fk) {
      int rem = 0;
      tree = NULL;
      if (cdd_cst_parse(az_span_create_from_str(k_fi), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        CDD_STEP_FAIL_BEGIN(fk);
        rc = cdd_transform_msvc(tree, &ficfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
    for (fk = 1; fk <= 600; ++fk) {
      tree = NULL;
      if (cdd_cst_parse(az_span_create_from_str(k_fi), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        g_cdd_alloc_fail = fk;
        rc = cdd_transform_msvc(tree, &ficfg);
        g_cdd_alloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
    for (fk = 1; fk <= 30; ++fk) {
      tree = NULL;
      if (cdd_cst_parse(az_span_create_from_str(k_fi), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        g_gnu_replace_fail = fk;
        rc = cdd_transform_msvc(tree, &ficfg);
        g_gnu_replace_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc == CDD_C_SUCCESS)
          break;
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Exercises remaining edge branches and fault-injection paths across
 * indirect calls, `safe_crt` unbraced control flow, SDK collision guards,
 * `restrict` macro-arg protection, and LLP64 widening.
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_edge_branches_and_faults(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc =
      (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE | CDD_AWM_FLAG_BSD_COMPAT);

  /* 1. `open` with CST child node, `while` / unmatched `)` before `->` */
  {
    static const char k_s1[] = "struct Ops { int (*close)(void *); };\n"
                               "struct Ops *get_ops(void *);\n"
                               "void f1(struct Ops *p, int a) {\n"
                               "  open(\"f\", O_CREAT);\n"
                               "  while (a) p->close(p);\n"
                               "  get_ops(p)->close(p);\n"
                               "}\n";
    static const char k_unbal[] =
        "void f_ub(struct Ops *p) { ) p->close(p); }\n";
    cdd_cst_node_t *call_n = NULL;
    cdd_cst_node_t *sub_n = NULL;
    cdd_token_t *tk = NULL;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_s1), &tree));
    /* Build synthetic `open("f", <node> O_CREAT)` node to hit non-token child
     */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &call_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_alloc_node(CDD_CST_UNKNOWN, &sub_n));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "open", &tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(call_n, tk));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_LPAREN, "(", &tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(call_n, tk));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_STRING, "\"g\"", &tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(call_n, tk));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_COMMA, ",", &tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(call_n, tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(call_n, sub_n));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_IDENTIFIER, "O_CREAT", &tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(call_n, tk));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_create_token(tree, CDD_TOKEN_RPAREN, ")", &tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_token(call_n, tk));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_append_child_node(tree->root, call_n));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT(strstr(out, "0666") != NULL);
    free(out);
    out = NULL;

    if (cdd_cst_parse(az_span_create_from_str(k_unbal), &tree) ==
            CDD_C_SUCCESS &&
        tree) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 2. `restrict` macro-arg variants, config profiles, and C89 alloc fail */
  {
    static const char *const k_rsnips[] = {
        "restrict",
        "int *restrict",
        "void f(void) { int x = MAC(a, restrict) + MAC(restrict, b); }",
        "void f(void) { int x = MAC(restrict *p) + MAC((1 + 2), restrict); }",
        "void f(void) { int x = sizeof(restrict) + (0, restrict); }",
        "void f(void) { ; , restrict ); }",
        "a, restrict)",
        ("#  define FLAG_restrict 1\n#  define BAD ## x\n"
         "#  define P(x) FLAG_##x\nint f(int flags) { return P() + P(1); "
         "}\nP")};
    size_t ri;
    cdd_transform_config_t rcfg;
    for (ri = 0; ri < sizeof(k_rsnips) / sizeof(k_rsnips[0]); ri++) {
      if (cdd_cst_parse(az_span_create_from_str(k_rsnips[ri]), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
    /* NULL config, `msvc_ver > 0`, `ISO_C89`, `target_c89`, plain `DEFAULT` */
    for (ri = 0; ri < 5; ri++) {
      memset(&rcfg, 0, sizeof(rcfg));
      if (ri == 1)
        rcfg.msvc_ver = 1900;
      else if (ri == 2)
        rcfg.target_profile = CDD_TARGET_PROFILE_ISO_C89;
      else if (ri == 3)
        rcfg.target_c89 = 1;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str("void f(char *restrict p) {}\n"), &tree));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_transform_msvc(tree, (ri == 0) ? NULL : &rcfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
#ifdef CDD_BUILD_TESTS
    {
      int fk;
      memset(&rcfg, 0, sizeof(rcfg));
      rcfg.target_c89 = 1;
      for (fk = 1; fk <= 40; fk++) {
        cdd_c_error_t rc_c;
        tree = NULL;
        if (cdd_cst_parse(
                az_span_create_from_str("void f(char *restrict p) {}\n"),
                &tree) == CDD_C_SUCCESS &&
            tree) {
          g_cdd_alloc_fail = fk;
          rc_c = cdd_transform_msvc(tree, &rcfg);
          g_cdd_alloc_fail = 0;
          g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
          if (rc_c == CDD_C_SUCCESS)
            break;
        }
      }
    }
#endif
  }

  /* 3. Unbraced `safe_crt` control-flow edge cases (`do`, `while`, `for`, etc.)
   */
  {
    static const char *const k_sc_snips[] = {
        ("char *strerror(int); void g(const char *);\n"
         "void f(int a) {\n"
         "  do g(strerror(a)); while (0);\n"
         "  while (a) g(strerror(a));\n"
         "  for (; a; ) g(strerror(a));\n"
         "}\n"),
        "void f(int a) { if (a",
        "void f(int a) { if (a) {} else",
        "void f(int a, int b) { if (a) for (;b;) b = 0; if (a) ; }",
        "void f(int a) { if (a) } }",
        "void f(int a) { if (a) else ; }",
        "void f(int a) {\nif (a)\n#pragma x\n;\n}",
        "void f(int a, int *p) { if (a) p[0] = 1; }",
        "void f(int a) { if (a) g()); }",
        "struct S { int x; }; void f(int a) { if (a) a = ((struct S){0}).x; }",
        "void f(int a) {\nif (a) a =\n#pragma y\n1;\n}",
        ("struct M { char *(*strerror)(int); };\n"
         "void f(int a, struct M m, struct M *mp) {\n"
         "  if (a) m.strerror(a);\n"
         "  if (a) mp->strerror(a);\n"
         "}\n")};
    size_t si;
    for (si = 0; si < sizeof(k_sc_snips) / sizeof(k_sc_snips[0]); si++) {
      if (cdd_cst_parse(az_span_create_from_str(k_sc_snips[si]), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

  /* 4. SDK declaration classifier & anchor/overflow/profile edge branches */
  {
    static const char *const k_sdk_snips[] = {
        "CHAR;",
        "int CHAR",
        ("struct Box { int ERROR; int CHAR; };\n"
         "int f(struct Box b, struct Box *bp) { return b.ERROR + bp->CHAR; "
         "}\n"),
        "enum { E0 = (1, TRUE), E1 = FALSE };\n",
        "struct ERROR { int x; }; enum CHAR { EC0 };\n",
        "void f(void) { int x = ERROR { 0 }; }\n",
        "int (*LoadString)(void); int (SHORT); int *const OUT;\n",
        "*ERROR;",
        "struct { int a; } DELETE; int sz = sizeof ERROR;\n",
        "MyType *IN;\n",
        ("typedef int MyType; struct Tag { int a; };\n"
         "void f(MyType *OPTIONAL, int a, int BOOL) {\n"
         "  struct Tag *WORD = 0;\n"
         "  const MyType *DWORD = 0;\n"
         "  int y = a * BOOL;\n"
         "  (void)OPTIONAL; (void)WORD; (void)DWORD; (void)y;\n"
         "}\n"),
        ("#define X\n#  define CHAR 1\n#define ERROR 1\n"
         "int use_e = ERROR; int use_c = CHAR; typedef int CHAR;\n"),
        "({ int x; });\n",
        ("typedef int (*my_fp_t)(int);\n"
         "void f(void) { typedef void *my_fp_t; }\n")};
    size_t di;
    cdd_transform_config_t dcfg;
    for (di = 0; di < sizeof(k_sdk_snips) / sizeof(k_sdk_snips[0]); di++) {
      if (cdd_cst_parse(az_span_create_from_str(k_sdk_snips[di]), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
    /* `MSVC_LEGACY` profile and `DEFAULT` profile auto-enabled by `<windows.h>`
     */
    memset(&dcfg, 0, sizeof(dcfg));
    dcfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("enum { CHAR };\n"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &dcfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    memset(&dcfg, 0, sizeof(dcfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#include <windows.h>\nenum { CHAR };\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &dcfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Zero-length token at `top_stmt_tok` (`restrict` stripped in C89 + AWM) */
    memset(&dcfg, 0, sizeof(dcfg));
    dcfg.target_c89 = 1;
    dcfg.with_auto_win_msvc = CDD_AWM_FLAG_ACTIVE;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("restrict int CHAR;\n"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &dcfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("restrict int ERROR;\n"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &dcfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* `tdbuf` 512-byte anchor guard & >16 function typedefs */
    {
      char big_td[1400];
      size_t p = 0;
      int ti;
      memset(big_td, 'A', 470);
      memcpy(big_td + 470, " CHAR;\n", 8);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(big_td), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;

      for (ti = 0; ti < 18; ti++) {
        p += (size_t)CDD_SNPRINTF(big_td + p, sizeof(big_td) - p,
                                  "typedef int (*fp_%d)(int);\n", ti);
      }
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(big_td), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }

  /* 5. LLP64 widening, printf format matrix, capacities, and shadowing */
  {
    static const char k_ll1[] =
        "long valu;\n"
        "long g_sh;\n"
        "long g_unsh;\n"
        "GLOBALS(\n"
        "  int gi;\n"
        "  intptr_t gl;\n"
        ")\n"
        "union TopU { unsigned long u; double d; };\n"
        "struct { long anon_f; } anon_s;\n"
        "struct ArrS {\n"
        "  char fixed[16];\n"
        "  int other;\n"
        "  long long ll; /* pointer */\n"
        "  long very_long_field_name_exceeding_forty_eight_chars_12345; /* "
        "pointer */\n"
        "};\n";
    static const char k_ll2[] =
        "struct MixS { long *p; long long ll; long : 4; unsigned long *up; };\n"
        "struct MixS *get_ms(struct MixS *m) { return m; }\n"
        "void f_sh(void) { long g_sh; auto long v2; g_sh = (long)\"a\"; v2 = "
        "(long)\"a\"; valu = (long)\"a\"; }\n"
        "void f_un(void) { int z = 0; (void)z; g_unsh = (long)\"b\"; }\n";
    static const char k_ll3[] =
        "void f_ll(char *p, struct ArrS *new, struct MixS *ms, union TopU *u) "
        "{\n"
        "  char loc_arr[8];\n"
        "  unsigned long *ulp = (unsigned long *)&anon_s;\n"
        "  long *lp = 0;\n"
        "  long lval = (long)\"c\";\n"
        "  long arr_l[2];\n"
        "  size_t sz = 0;\n"
        "  size_t *szp = &sz;\n"
        "  (void)(long *)p; (void)((long *)&anon_s); (void)ulp; (void)lval;\n"
        "  (void)(long)loc_arr; (void)(long)new->other; "
        "(void)(long)new->fixed;\n";
    static const char k_ll4[] =
        "  u->u = (unsigned long)\"c\"; anon_s.anon_f = (long)\"d\";\n"
        "  *(get_ms(ms)->p) = (long)\"e\"; *(ms->up) = (unsigned long)\"f\";\n"
        "  (anon_s.anon_f) = (long)\"g\"; arr_l[0] = (long)\"h\";\n"
        "  (void)(void *)anon_s.anon_f; (void)(void *)*lp;\n"
        "  printf(\"%ld %ld\", TT.gi, TT.missing);\n"
        "  printf(\"%ld %ld %ld %lx\", g_unsh, anon_s.anon_f, new->other, "
        "szp);\n"
        "  snprintf(loc_arr, sizeof(loc_arr), \"%ld\", sz);\n"
        "  printf(\"%% %-+ #0*.*lld %2.3hhd %zd %lx %li %s\", 1, 2, 0LL, 0, "
        "sz, sz, sz, \"k\");\n"
        "}\n";
    char k_ll_all[2600];
    ASSERT(CDD_SNPRINTF(k_ll_all, sizeof(k_ll_all), "%s%s%s%s", k_ll1, k_ll2,
                        k_ll3, k_ll4) > 0);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(k_ll_all), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
    /* File-scope `g_sh` was shadowed in `f_sh` so stays `long g_sh;`, while
       unshadowed `g_unsh` widens to `intptr_t g_unsh;`! */
    ASSERT(strstr(out, "long g_sh;") != NULL);
    ASSERT(strstr(out, "intptr_t g_unsh;") != NULL);
    ASSERT(strstr(out, "uintptr_t u;") != NULL);
    free(out);
    out = NULL;
  }

  /* 6. Capacity limits (65 functions, 26 tainted fields, 34 array/ptr fields)
        and malformed printf / EOF `(void *)*` tokens */
  {
    char cap_buf[3600];
    size_t cp = 0;
    int ci;
    static const char *const k_pf_edges[] = {
        "\"%ld\", x", "\"a\", \"%ld\", x",
        "void f(size_t x) { ; \"%ld\", x; not_pr(\"%ld\", x); }",
        ("void f(size_t *a) { printf(\"%ld\", a[0]); printf(\"%ld\", ); "
         "printf(\"%\", a[0]); }"),
        ") void f(void) { (void *)*"};
    for (ci = 0; ci < 5; ci++) {
      if (cdd_cst_parse(az_span_create_from_str(k_pf_edges[ci]), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
    /* >200-char format string */
    cp = (size_t)CDD_SNPRINTF(cap_buf, sizeof(cap_buf),
                              "void f(size_t s) { printf(\"");
    memset(cap_buf + cp, 'x', 205);
    cp += 205;
    cp += (size_t)CDD_SNPRINTF(cap_buf + cp, sizeof(cap_buf) - cp,
                               "%%ld\", s); }\n");
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(cap_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* 65 functions + 26 tainted struct fields + 34 pointer struct fields */
    cp = (size_t)CDD_SNPRINTF(cap_buf, sizeof(cap_buf), "struct BigF {");
    for (ci = 0; ci < 26; ci++) {
      cp += (size_t)CDD_SNPRINTF(cap_buf + cp, sizeof(cap_buf) - cp,
                                 " long f%d;", ci);
    }
    for (ci = 0; ci < 34; ci++) {
      cp += (size_t)CDD_SNPRINTF(cap_buf + cp, sizeof(cap_buf) - cp,
                                 " char *p%d;", ci);
    }
    cp += (size_t)CDD_SNPRINTF(
        cap_buf + cp, sizeof(cap_buf) - cp,
        " char *very_long_ptr_field_name_exceeding_forty_eight_chars_12345; "
        "};\n");
    for (ci = 0; ci < 65; ci++) {
      cp += (size_t)CDD_SNPRINTF(cap_buf + cp, sizeof(cap_buf) - cp,
                                 "void fn_%d(void) {}\n", ci);
    }
    cp += (size_t)CDD_SNPRINTF(
        cap_buf + cp, sizeof(cap_buf) - cp,
        "void use_bf(struct BigF *b, void *p) { b->f0 = (long)p;");
    for (ci = 0; ci < 26; ci++) {
      cp += (size_t)CDD_SNPRINTF(cap_buf + cp, sizeof(cap_buf) - cp,
                                 " b->f%d = (long)p;", ci);
    }
    cp += (size_t)CDD_SNPRINTF(cap_buf + cp, sizeof(cap_buf) - cp, " }\n");
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(cap_buf), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;
  }

  /* 7. Step-failure sweep across newly added helper call sites */
#ifdef CDD_BUILD_TESTS
  {
    static const char k_sfi1[] = "typedef int MyType; struct Tag { int x; };\n"
                                 "struct Ops { int (*close)(void *); };\n"
                                 "struct Ops *get_ops(void *);\n"
                                 "union U { unsigned long u; double d; };\n"
                                 "struct ERROR { int a; }; enum CHAR { EC0 };\n"
                                 "int *const OUT;\n";
    static const char k_sfi2[] =
        "void f_sfi(MyType *IN, struct Ops *p, union U *u, int c) {\n"
        "  struct Tag *DELETE = 0;\n"
        "  const MyType *OPTIONAL = 0;\n"
        "  long v1 = 0, v2 = 0;\n"
        "  get_ops(p)->close(p);\n"
        "  u->u = (unsigned long)\"x\";\n"
        "  (void)(void *)v1;\n"
        "  (void)(c ? (uintptr_t)\"x\" : v2);\n"
        "  (void)DELETE; (void)OPTIONAL;\n"
        "}\n";
    char k_sfi[1024];
    int fk;
    CDD_SNPRINTF(k_sfi, sizeof(k_sfi), "%s%s", k_sfi1, k_sfi2);
    for (fk = 1; fk <= 5000; ++fk) {
      int rem = 0;
      cdd_c_error_t rc_s;
      tree = NULL;
      if (cdd_cst_parse(az_span_create_from_str(k_sfi), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        CDD_STEP_FAIL_BEGIN(fk);
        rc_s = cdd_transform_msvc(tree, &cfg);
        rem = g_cdd_step_fail;
        CDD_STEP_FAIL_BEGIN(0);
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc_s == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
    for (fk = 1; fk <= 400; ++fk) {
      cdd_c_error_t rc_a;
      tree = NULL;
      if (cdd_cst_parse(az_span_create_from_str(k_sfi), &tree) ==
              CDD_C_SUCCESS &&
          tree) {
        g_cdd_alloc_fail = fk;
        rc_a = cdd_transform_msvc(tree, &cfg);
        g_cdd_alloc_fail = 0;
        g_cdd_last_alloc_err = cdd_cst_tree_free(tree);
        if (rc_a == CDD_C_SUCCESS)
          break;
      }
    }
  }
#endif

  /* 8. Final micro-branch completion across parser-valid token patterns */
  {
    static const char *const k_final_snips[] = {
        "while (p)->close(p);",
        ")->close(0);",
        "(restrict)",
        "(a, restrict)",
        "{ , restrict }",
        "{ , restrict ) }",
        "{ } , restrict )",
        ("#define FLAG_restrict 1\n"
         "#define AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA(x) "
         "FLAG_##x\n"
         "#define PM(x) FLAG_##x\n"
         "void f(char *__restrict p) { int x = PM + 1; (void)p; (void)x; }\n"),
        "else",
        "if (a) x",
        "void f(int a) { if (a) }",
        "if (a) @;",
        "void f(int a) { if (a) x }",
        "if (a) x @;",
        "int f(struct Box b, struct Box *bp) { return b.DELETE + bp->SHORT; }",
        "int OUT[2]; struct BF { int IN : 1; };",
        "CHAR)",
        "(CHAR)",
        "int + *CHAR)",
        "void f(int a) { g(a, OUT); }",
        "int A = 1, LoadString(void);",
        "struct { int a; } LoadString(void);",
        "struct { int a; } SHORT;",
        ("typedef int MyType;\n"
         "#pragma x\n"
         "MyType *eof;\n"
         "@ MyType *WORD;\n"
         "void f(int a, MyType *INT) {\n"
         "  MyType *HFILE;\n"
         "  int z = 0;\n"
         "  MyType *BYTE;\n"
         "  { int w = 0; (void)w; } MyType *LONG;\n"
         "  (void)a; (void)INT; (void)HFILE; (void)z; (void)BYTE; (void)LONG;\n"
         "}\n"),
        ("GLOBALS(int gi; intptr_t gl;)\n"
         "long g_unsh;\n"
         "int g_same;\n"
         "struct S1 { long anon_f; } s1;\n"
         "struct S2 { int anon_x; } s2;\n"
         "void f(size_t sz) {\n"
         "  g_unsh = (long)\"a\"; s1.anon_f = (long)\"b\";\n"
         "  printf(\"%ld\", TT + 1);\n"
         "  printf(\"%ld\", TT.0);\n"
         "  printf(\"%ld\", TT.gx);\n"
         "  printf(\"%ld\", g_same);\n"
         "  printf(\"%ld\", s2.anon_x);\n"
         "  printf(\"%ld\", int);\n"
         "  printf(\"%hd %lf\", 1, 1.0);\n"
         "  printf(\"%ld %ld\", sz);\n"
         "  printf(\"a%\", 1);\n"
         "  printf(\"%d\", 1);\n"
         "  printf(\"%ld\", 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18);\n"
         "}\n"),
        "(\"%ld\", x)",
        "(fn)(\"%ld\", x); pr(\"%ld\", x);",
        "{ \"%ld\", x }",
        "{ {} \"%ld\", x }",
        "1 + \"%ld\", x",
        "printf(\"%ld\", x]);",
        "printf(\"%ld\", , x);",
        "struct StarAnon { int *; }; struct Unbr { char a[ ; int : 4; };",
        "#\tdefine TAB_M 1\nint tab_v;\n",
        "(long *)&x;",
        "(long + 1); (unsigned long + 1); (unsigned long **)&x;",
        ("void f(long **q, long *foo, int x) { void *y = (long *)foo; q[0] = "
         "(long *)&x; (void)y; }"),
        ") = (long)\"x\";",
        "(a) = (long)\"x\";",
        "(void *)*",
        ("struct BadS { long * };\n"
         "struct BadS2 { long *0; volatile long vf; };\n"
         "struct Opt2 { long *p1; long *p2; long top_l; union { long sub_l; } "
         "u; };\n"
         "void f(struct BadS2 *b2, struct Opt2 *o) {\n"
         "  b2->vf = (long)\"a\";\n"
         "  *(o->p1) = (long)\"b\";\n"
         "  *(o->p2) = (long)\"c\";\n"
         "}\n"),
        ("typedef int g_ret;\n"
         "long g_ret;\n"
         "long g_shs;\n"
         "long g_shi;\n"
         "g_ret fn_r(void) { g_ret = (long)\"a\"; return 0; }\n"
         "void fn_s(char *g_shs) { g_shs = (char *)(long)\"b\"; (void)g_shs; "
         "}\n"
         "void fn_i(int g_shi) { g_shi = (int)(long)\"c\"; (void)g_shi; }\n")};
    size_t fi;
    cdd_transform_config_t lcfg;
    for (fi = 0; fi < sizeof(k_final_snips) / sizeof(k_final_snips[0]); fi++) {
      tree = NULL;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(k_final_snips[fi]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* `MSVC_LEGACY` without `with_awm` on `typedef` + >128-char `#include` */
    memset(&lcfg, 0, sizeof(lcfg));
    lcfg.target_profile = CDD_TARGET_PROFILE_MSVC_LEGACY;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("typedef int foo_t;\n"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &lcfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    {
      char long_inc[200];
      memset(&lcfg, 0, sizeof(lcfg));
      memcpy(long_inc, "#include \"", 10);
      memset(long_inc + 10, 'h', 135);
      memcpy(long_inc + 145, ".h\"\nint x;\n", 12);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(long_inc), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &lcfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }

    /* Defensive `rb_idx == size` guard when a second struct's `}` is mutated */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "struct A { long f; }; void g(struct A *a) { "
                                "a->f = (long)\"x\"; } struct B { int y; }"),
                            &tree));
    ASSERT(tree->base_tokens != NULL && tree->base_tokens->size > 0);
    tree->base_tokens->tokens[tree->base_tokens->size - 1].kind =
        CDD_TOKEN_SEMICOLON;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    /* Cover tab-#define with '_' paste macro, file-scope tainted var in printf,
       EOF (long *) cast, non-identifier after ->, and EOF struct after taint */
    {
      static const char *const k_rem_msvc[] = {
          "#define HAS_R _restrict\n#\tdefine\tP_MAC(x) a##x\nint P_MAC(1);\n"
          "long g_tv; void *g_vp = (void *)g_tv;\n"
          "void f1(long lv1) { (void)sizeof((void *)lv1); }\n"
          "void f2(long lv2) { printf(\"%ld %ld\", lv2, g_tv); }\n",
          "struct S { long f; };\n"
          "void f_taint_eof(struct S *s, void *p) {\n"
          "  s->f = (long)p;\n"
          "  (void)sizeof((void *)s->class);\n"
          "}\nstruct"};
      size_t ri;
      for (ri = 0; ri < sizeof(k_rem_msvc) / sizeof(k_rem_msvc[0]); ri++) {
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_rem_msvc[ri]), &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
        tree = NULL;
      }
    }
  }

  PASS();
}

/**
 * @brief Covers Wave 02 `#ifdef __linux__ ... #else #error` Windows/DOS
 * widening, `new->name` pointer heuristic, address-taken `(void *)k` cast,
 * `%%` printf skip before `TT.fld`, and GCC self-initialization `x = x`
 * lowering.
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_wave02_linux_error_guards_and_taint(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  static const char k_ms_w02_a[] = "# \tifdef __linux__  \r\n"
                                   "int g_lin1;\n"
                                   "#else\n"
                                   "#error linux only\n"
                                   "#endif\n"
                                   "#if 0\n"
                                   "int g_z0;\n"
                                   "#elif defined(__GNUC__)\n"
                                   "int g_gnuc1;\n"
                                   "#else\n"
                                   "#  \terror\n"
                                   "#endif\n"
                                   "#ifdef __linux__\n"
                                   "int g_lin2;\n"
                                   "#elif defined(_WIN32)\n"
                                   "int g_win2;\n"
                                   "#else\n"
                                   "#error unsupported\n"
                                   "#endif\n";
  static const char k_ms_w02_b[] =
      "#if !defined(__linux__) && !defined(__GNUC__)\n"
      "int g_not_lg;\n"
      "#elif !defined(__linux__)\n"
      "int g_not_l;\n"
      "#else\n"
      "#error_not_directive\n"
      "#endif\n"
      "GLOBALS(long gi;)\n"
      "struct NewS { int name; };\n"
      "struct SelfS { int a; };\n"
      "union SelfU { int b; };\n";
  static const char k_ms_w02_c1[] =
      "void f_w02(struct NewS *new, void **slot, int name) {\n"
      "  int a = a, b = b;\n"
      "  char *p0 = 0, *nm = nm;\n"
      "  struct SelfS ss = ss;\n"
      "  struct SelfS *ps0 = 0, ss2 = ss2;\n"
      "  union SelfU su = su;\n"
      "  __attribute__((unused)) int au = au;\n"
      "  for (int fi = fi; fi < 0; fi++) {}\n"
      "  new->name = name;\n"
      "  ss.a = a;\n"
      "  a = b = b;\n"
      "  if (slot) *slot = slot;\n"
      "  else *slot = slot;\n";
  static const char k_ms_w02_c2[] = "  if ((1)) *slot = slot;\n"
                                    "  while (0) *slot = slot;\n"
                                    "  for (;0;) *slot = slot;\n"
                                    "  switch (0) *slot = slot;\n"
                                    "  do *slot = slot; while (0);\n"
                                    "  (void)0, *slot = slot;\n"
                                    "  fn5ab(), *slot = slot;\n"
                                    "  fn6abc(), *slot = slot;\n"
                                    "  fn5ab(a * b, a = a);\n"
                                    "  a = 1, *slot = slot;\n"
                                    "  if (0) return a = a;\n";
  static const char k_ms_w02_c3[] =
      "  char *restrict rps = rps;\n"
      "  long othr_k = 0;\n"
      "  long *po = &othr_k;\n"
      "  long addr_k = 0;\n"
      "  long *pk = &addr_k;\n"
      "  void *vk = (void *)addr_k;\n"
      "  long np = (long)new->name;\n"
      "  printf(\"%%%% %ld\", TT.gi);\n"
      "  (void)a; (void)b; (void)p0; (void)nm; (void)ss; (void)ps0; (void)ss2; "
      "(void)su; (void)au; (void)rps; (void)po; (void)pk; (void)vk; (void)np;\n"
      "}\n";
  char k_ms_w02[2000];

  CDD_SNPRINTF(k_ms_w02, sizeof(k_ms_w02), "%s%s%s%s%s", k_ms_w02_a, k_ms_w02_b,
               k_ms_w02_c1, k_ms_w02_c2, k_ms_w02_c3);
  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc =
      (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE | CDD_AWM_FLAG_BSD_COMPAT);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_ms_w02), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(out != NULL);
  ASSERT(strstr(out, "#if defined(__linux__) || defined(_WIN32)") != NULL);
  ASSERT(strstr(out, "#elif defined(__GNUC__) || defined(_WIN32)") != NULL);
  ASSERT(strstr(out, "(void *)(intptr_t)") != NULL);
  ASSERT(strstr(out, "int a = 0, b = 0;") != NULL);
  ASSERT(strstr(out, "*nm = 0;") != NULL);
  ASSERT(strstr(out, "struct SelfS ss = {0};") != NULL);
  ASSERT(strstr(out, "ss2 = {0};") != NULL);
  ASSERT(strstr(out, "union SelfU su = {0};") != NULL);
  ASSERT(strstr(out, "new->name = name;") != NULL);
  ASSERT(strstr(out, "ss.a = a;") != NULL);
  ASSERT(strstr(out, "if (slot) *slot = slot;") != NULL);
  ASSERT(strstr(out, "else *slot = slot;") != NULL);
  ASSERT(strstr(out, "do *slot = slot; while (0);") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 160; fk++) {
      cdd_c_error_t mrc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_ms_w02), &tree));
      g_cdd_alloc_fail = fk;
      mrc = cdd_transform_msvc(tree, &cfg);
      g_cdd_alloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (mrc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 260; fk++) {
      cdd_c_error_t mrc;
      tree = NULL;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_ms_w02), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      mrc = cdd_transform_msvc(tree, &cfg);
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      if (mrc == CDD_C_SUCCESS)
        break;
    }
  }
#endif
  {
    static const char k_ms_a[] =
        "#elif 1\n#else\n#endif\n"
        "#if defined(OTHER)\nint g0;\n#elif defined(_MSC_VER)\nint "
        "g1;\n#endif\n"
        "#if defined(OTHER)\nint g2;\n#elif defined(__WATCOMC__)\nint "
        "g3;\n#endif\n"
        "#if defined(OTHER)\nint g4;\n#elif defined(__GNUC__)\nint g5;\n"
        "#elif defined(__linux__)\nint g5b;\n#else\n#\terror nope\n#endif\n"
        "#if defined(OTHER)\nint g6;\n#elif !defined(__GNUC__)\nint "
        "g7;\n#endif\n";
    static const char k_ms_b[] =
        "#\tifdef\t__linux__ \t\r\nint g8;\n#else\n#error\n#endif\n"
        "#ifdef __linux__\nint g9;\n#else\n#error2\n#endif\n"
        "#ifdef __linux__\nint g10;\n#else\n#error_x\n#endif\n"
        "#ifdef __linux__\nint g11;\n#else\n#pragma ok\n#endif\n"
        "#ifdef __linux__\nint g11b;\n#else\nint g11c;\n#endif\n"
        "#ifdef __linux__\nint g11d;\n#else\n#warning hi\n#endif\n"
        "#ifdef __linux__\nint g11e;\n#else\n@\n#endif\n"
        "#ifdef __linux__\nint g11f;\n#else\n#err_sp\n#endif\n"
        "#ifdef(__linux__)\nint g11g;\n#else\n#error p\n#endif\n"
        "#if defined(__linux__)\nint g12;\n#else\n#error nope\n#endif\n";
    static const char k_ms_b2[] =
        "#ifdef __linux__\nint g11s;\n#else\n#er\n#endif\n"
        "int g_pre_rb;\n"
        "typedef int my_td_p;\n"
        "struct UnkRec;\n"
        "struct RecN { char name[8]; int ab; int namx; };\n"
        "union UInit { int v; };\n"
        "struct TT_t { long x; } TT;\n";
    static const char k_ms_c1[] =
        "long f_ms_ext(struct RecN *new, struct UnkRec *old, struct RecN vrec)"
        " {\n"
        "  int a = a, b = b;\n"
        "  int *px = px;\n"
        "  int ax = ax + 1;\n"
        "  char carr[4];\n"
        "  my_td_p tv1 = tv1;\n"
        "  const my_td_p tv2 = tv2;\n"
        "  int iv = 1, i2 = 2;\n"
        "  long lv = 1, l2 = 2;\n"
        "  void *vp = (void *)lv;\n"
        "  union UInit u = u;\n";
    static const char k_ms_c2[] =
        "  a = a;\n"
        "  (void)&i2; (void)&iv; (void)&l2; (void)&lv;\n"
        "  vp = (void *)iv;\n"
        "  printf(\"100%%%%\");\n"
        "  printf(\"%%%% %08lx\", TT.x, a + b + ax + (px != 0) + tv1 + tv2);\n"
        "  printf(\"%lx\", TT.x);\n"
        "  printf(\"%ld\", TT.x);\n"
        "  printf(\"%lx\", TT.x + 1);\n"
        "  return (long)my_td_p + (long)carr + (long)vrec.name + u.v + "
        "(vp != 0) + (long)new->name + (long)new->ab + (long)new->namx + "
        "(long)old->name;\n"
        "}\n"
        "#ifdef __linux__\n#else";
    char ms_all[4096];
    size_t mp = 0;
    int ni;
    for (ni = 0; ni < 66; ni++) {
      mp += (size_t)CDD_SNPRINTF(ms_all + mp, sizeof(ms_all) - mp,
                                 "#ifdef N%d\n", ni);
    }
    mp += (size_t)CDD_SNPRINTF(ms_all + mp, sizeof(ms_all) - mp,
                               "#elif 1\n#else\n");
    for (ni = 0; ni < 66; ni++) {
      mp += (size_t)CDD_SNPRINTF(ms_all + mp, sizeof(ms_all) - mp, "#endif\n");
    }
    mp += (size_t)CDD_SNPRINTF(ms_all + mp, sizeof(ms_all) - mp,
                               "#if defined(__linux__)");
    for (ni = 0; ni < 45; ni++) {
      mp += (size_t)CDD_SNPRINTF(ms_all + mp, sizeof(ms_all) - mp,
                                 " || defined(PAD_%d)", ni);
    }
    mp += (size_t)CDD_SNPRINTF(ms_all + mp, sizeof(ms_all) - mp,
                               "\nint gl;\n#else\n#error big\n#endif\n"
                               "%s%s%s%s%s",
                               k_ms_a, k_ms_b, k_ms_b2, k_ms_c1, k_ms_c2);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(ms_all), &tree));
    {
      size_t rbi;
      for (rbi = 0; rbi < tree->base_tokens->size; rbi++) {
        if (tree->base_tokens->tokens[rbi].length == 8 &&
            memcmp(tree->base_tokens->tokens[rbi].start, "g_pre_rb", 8) == 0) {
          tree->base_tokens->tokens[rbi].kind = CDD_TOKEN_RBRACE;
        } else if (tree->base_tokens->tokens[rbi].length == 7 &&
                   memcmp(tree->base_tokens->tokens[rbi].start, "#err_sp", 7) ==
                       0) {
          tree->base_tokens->tokens[rbi].start = (const uint8_t *)"#     ";
          tree->base_tokens->tokens[rbi].length = 6;
        }
      }
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(
            az_span_create_from_str("void g_t(void) { int tx = tx; }"), &tree));
    tree->base_tokens->size -= 2;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    tree->base_tokens->size += 2;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("{ tx = tx; }"), &tree));
    tree->base_tokens->tokens[0].length = 0;
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
    tree = NULL;

    {
      static const char k_hoist_pp[] = "int fn_hoist_linux(void) {\n"
                                       "#if 0\n"
                                       "#elif 0\n"
                                       "#elif defined(__OTHER__)\n"
                                       "#elif defined(__NOTLNX__)\n"
                                       "#elif defined(__linux__) \t\r\n"
                                       "#ifdef NEST_A\n"
                                       "#else\n"
                                       "#endif\n"
                                       "#ifndef NEST_B\n"
                                       "#endif\n"
                                       "  int s;\n"
                                       "#endif\n"
                                       "#if 0\n"
                                       "#elif defined(__linux__)\n"
                                       "  int fb = 1;\n"
                                       "#else\n"
                                       "  int fb = 2;\n"
                                       "#endif\n"
                                       "#ifdef __linux__\n"
                                       "#ifdef __linux__\n"
                                       "#if 0\n"
                                       "#elif defined(__linux__)\n"
                                       "  s = fb;\n"
                                       "  return s;\n"
                                       "#else\n"
                                       "#error\n"
                                       "#endif\n"
                                       "#else\n"
                                       "#error\n"
                                       "#endif\n"
                                       "#endif\n"
                                       "}\n";
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_hoist_pp), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(out != NULL);
      ASSERT(strstr(out, "#elif defined(__linux__) || defined(_WIN32)") !=
             NULL);
      free(out);
      out = NULL;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
    }
  }
  PASS();
}

/**
 * @brief Verifies Workstream 1 (`3.5`) dynamic heap scaling of per-TU analysis
 * tables in `msvc_port.c` (`fn_ranges` > 64, `tt_fields` > 32,
 * `arr_or_ptr_fields` > 32, `fn_td_names` > 16, `tainted_vars` > 24,
 * `tainted_flds` > 24) and OOM / `g_cdd_step_fail` error percolation.
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_dynamic_table_scaling_and_oom(void) {
  char *big_tu = NULL;
  size_t cap = 32768;
  size_t pos = 0;
  int idx;
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;

  big_tu = (char *)malloc(cap);
  ASSERT(big_tu != NULL);

  /* 1. 20 function-pointer typedefs + void* fallback shims (> 16) */
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "#ifdef HAVE_FP\n");
  for (idx = 0; idx < 20; idx++) {
    pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos,
                                "typedef int (*dyn_fp_%d)(int);\n", idx);
  }
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "#else\n");
  for (idx = 0; idx < 20; idx++) {
    pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos,
                                "typedef void *dyn_fp_%d;\n", idx);
  }
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "#endif\n");

  /* 2. 36 `GLOBALS(...)` fields (> 32) */
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "GLOBALS(\n");
  for (idx = 0; idx < 36; idx++) {
    pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "  char *tt_p_%d;\n",
                                idx);
  }
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, ")\n");

  /* 3. 36 struct array/pointer fields (> 32) + 30 tainted `long` fields (> 24)
   */
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "struct DynRec {\n");
  for (idx = 0; idx < 36; idx++) {
    pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "  char ap_%d[4];\n",
                                idx);
  }
  for (idx = 0; idx < 30; idx++) {
    pos +=
        (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "  long tf_%d;\n", idx);
  }
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "};\n");

  /* File-scope `long local_p;` that MUST NOT be widened when `fn_70` taints its
     own local `long local_p` (proving `fn_ranges` did not overflow to `fn_id ==
     0` past 64 functions!). */
  pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos, "long g_untainted_p;\n");

  /* 4. 72 top-level functions (> 64) + 30 tainted variables (> 24) */
  for (idx = 0; idx < 70; idx++) {
    pos +=
        (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos,
                             "int fn_pad_%d(void) { return %d; }\n", idx, idx);
  }
  pos += (size_t)CDD_SNPRINTF(
      big_tu + pos, cap - pos,
      "long fn_70(struct DynRec *r, struct UnresolvedDyn *u) {\n");
  for (idx = 0; idx < 30; idx++) {
    pos += (size_t)CDD_SNPRINTF(big_tu + pos, cap - pos,
                                "  long tv_%d = (long)\"s\";\n"
                                "  r->tf_%d = (long)\"p\";\n",
                                idx, idx);
  }
  pos += (size_t)CDD_SNPRINTF(
      big_tu + pos, cap - pos,
      "  long g_untainted_p = (long)TT.tt_p_35 + (long)u->ap_35;\n"
      "  return tv_29 + r->tf_29 + g_untainted_p;\n"
      "}\n"
      "int fn_71(void) { return 71; }\n");

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  cfg.with_auto_win_msvc =
      (CDD_AWM_FLAG_ACTIVE | CDD_AWM_FLAG_LLP64_SAFE | CDD_AWM_FLAG_BSD_COMPAT);

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(big_tu), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(out != NULL);
  ASSERT(strstr(out, "typedef void (*dyn_fp_19)(void);") != NULL);
  ASSERT(strstr(out, "intptr_t tf_29;") != NULL);
  ASSERT(strstr(out, "intptr_t tv_29 = (intptr_t)\"s\";") != NULL);
  ASSERT(strstr(out, "(intptr_t)TT.tt_p_35") != NULL);
  ASSERT(strstr(out, "(intptr_t)u->ap_35") != NULL);
  /* File-scope `long g_untainted_p;` stays `long` while `fn_70`'s local widens
     and alpha-renames to avoid C4459 global shadowing! */
  ASSERT(strstr(out, "long g_untainted_p;") != NULL);
  ASSERT(strstr(out, "intptr_t g_untainted_p__cdd_shadow_1 =") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;
  free(big_tu);
  big_tu = NULL;

#ifdef CDD_BUILD_TESTS
  /* Compact 10-element scaling TU (`0 -> 8 -> 16` realloc) for fast OOM and
     `g_cdd_step_fail` sweeps across every `msvc_vec_ensure_cap` call site. */
  {
    char med_tu[4096];
    size_t mp = 0;
    int fk;
    mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp, "#ifdef H\n");
    for (idx = 0; idx < 9; idx++) {
      mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp,
                                 "typedef int (*mfp_%d)(int);\n", idx);
    }
    mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp,
                               "#else\ntypedef void *mfp_8;\n#endif\nGLOBALS(");
    for (idx = 0; idx < 9; idx++) {
      mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp,
                                 "char *mp_%d;", idx);
    }
    mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp,
                               ")\nstruct MS {");
    for (idx = 0; idx < 9; idx++) {
      mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp,
                                 "char a_%d[2]; long f_%d;", idx, idx);
    }
    mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp, "};\n");
    for (idx = 0; idx < 9; idx++) {
      mp += (size_t)CDD_SNPRINTF(med_tu + mp, sizeof(med_tu) - mp,
                                 "int mf_%d(struct MS *s) { long v_%d = "
                                 "(long)\"x\"; s->f_%d = (long)\"y\"; "
                                 "return (int)(v_%d + s->f_%d); }\n",
                                 idx, idx, idx, idx, idx);
    }
    for (fk = 1; fk <= 40; fk++) {
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(med_tu), &tree));
      g_gnu_malloc_fail = fk;
      mrc = cdd_transform_msvc(tree, &cfg);
      g_gnu_malloc_fail = 0;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 500; fk++) {
      cdd_c_error_t mrc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(med_tu), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      mrc = cdd_transform_msvc(tree, &cfg);
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS)
        break;
    }
  }
#endif
  PASS();
}

/**
 * @brief Verifies `restrict`, `__restrict`, and `__restrict__` lowering and
 * macro-argument preservation across MSVC and C89/Watcom profiles (`5.7`).
 *
 * @return Greatest test result.
 */
TEST test_msvc_port_ws3_restrict_spellings(void) {
  cdd_cst_tree_t *tree = NULL;
  cdd_transform_config_t cfg;
  char *out = NULL;
  static const char k_src[] =
      "#define KEEP_R(x) int x##_ok;\n"
      "KEEP_R(__restrict__)\n"
      "void f_r(char *restrict a, char *__restrict b, char *__restrict__ c);\n";

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "char *__restrict a") != NULL);
  ASSERT(strstr(out, "char *__restrict b") != NULL);
  ASSERT(strstr(out, "char *__restrict c") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
  ASSERT(strstr(out, "char * a") != NULL);
  ASSERT(strstr(out, "char * b") != NULL);
  ASSERT(strstr(out, "char * c") != NULL);
  free(out);
  out = NULL;
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

  memset(&cfg, 0, sizeof(cfg));
  cfg.target_profile = CDD_TARGET_PROFILE_ISO_C99;
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(k_src), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_msvc(tree, &cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
  tree = NULL;

#ifdef CDD_BUILD_TESTS
  {
    int fk;
    for (fk = 1; fk <= 60; fk++) {
      cdd_c_error_t mrc;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_src), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      mrc = cdd_transform_msvc(tree, &cfg);
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS)
        break;
    }
    for (fk = 1; fk <= 60; fk++) {
      cdd_c_error_t mrc;
      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_WATCOM;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(k_src), &tree));
      CDD_STEP_FAIL_BEGIN(fk);
      mrc = cdd_transform_msvc(tree, &cfg);
      CDD_STEP_FAIL_BEGIN(0);
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_tree_free(tree));
      tree = NULL;
      if (mrc == CDD_C_SUCCESS)
        break;
    }
  }
#endif
  PASS();
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_CDD_TRANSFORM_MSVC_PORT_REPRODUCERS_H */
