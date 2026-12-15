/**
 * @file test_multicall.h
 * @brief Exhaustive unit, multi-TU CLI batch, and OOM branch-coverage tests
 * for `multicall.c` (`--rename-main`, `--normalize-main-signature`,
 * `--multicall-prefix`, `--multicall-rename-statics`) and `CDD_PASS_GNULIB` CLI
 * flags in `cli_cst.c`.
 */
#ifndef TEST_MULTICALL_H
#define TEST_MULTICALL_H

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
 * @brief Concatenates short C89 line literals (< 509 chars each) into `buf`.
 *
 * @param[in] lines Array of NUL-terminated line strings.
 * @param[in] nlines Number of entries in `lines`.
 * @param[out] buf Destination character buffer.
 * @param[in] cap Capacity of `buf` in bytes.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_INVALID_ARGUMENT on overflow.
 */
static cdd_c_error_t mc_test_join_lines(const char *const *lines, size_t nlines,
                                        char *buf, size_t cap) {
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
 * @brief Invokes a `cli_cst_*_main(int, char **)` entry point using mutable
 * stack copies of `const char *const` arguments so strict C89 builds require
 * neither non-constant aggregate initializers nor `-Wcast-qual` casts.
 *
 * @param[in] fn CLI entry point to invoke.
 * @param[in] n Number of arguments in `args` (max 24).
 * @param[in] args Compile-time constant string array.
 * @return Error enum returned by `fn`.
 */
static cdd_c_error_t mc_test_invoke_cli(cdd_c_error_t (*fn)(int, char **),
                                        size_t n, const char *const *args) {
  char storage[24][96];
  char *av[24];
  size_t i;
  if (n > 24u) {
    return CDD_C_ERROR_INVALID_ARGUMENT;
  }
  for (i = 0u; i < n; i++) {
    CDD_STRCPY(storage[i], sizeof(storage[i]), args[i]);
    av[i] = storage[i];
  }
  return fn((int)n, av);
}

/**
 * @brief Tests `main` entry-point renaming and signature normalization across
 * `main(void)`, `main()`, `void main`, 1-arg, 2-arg `__unused` / implicit-int /
 * pointee-`const` / unnamed, 3-arg `envp`, K&R `main`, prototypes, recursive
 * `main(...)` calls, and lexical `main` parameter shadowing, asserting zero
 * `(void)` discards.
 *
 * @return Greatest test status.
 */
TEST test_multicall_main_normalization(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
  cdd_c_error_t rc;

  /* 1. Invalid / NULL / no-op guard paths */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_multicall_apply(NULL, NULL));
  {
    cdd_cst_tree_t empty_t;
    memset(&empty_t, 0, sizeof(empty_t));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_multicall_apply(&empty_t, NULL));
  }
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("int x;\n"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_multicall_apply(tree, NULL));
  memset(&cfg, 0, sizeof(cfg));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_multicall_apply(tree, &cfg));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* Clean node-only tree (`tree->base_tokens == NULL`) reparse-in-place branch
   */
  tree = (cdd_cst_tree_t *)C_CDD_CALLOC(1u, sizeof(cdd_cst_tree_t));
  ASSERT(tree != NULL);
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &tree->root));
  cfg.rename_main = "app_main";
  ASSERT_EQ(CDD_C_SUCCESS, cdd_multicall_apply(tree, &cfg));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* 2. `main(void)`, `static void main(void)` with bare `return;`, `extern
     "C"`, prototypes, structs, parameter shadow, and recursive `main(...)`
     calls */
  {
    static const char *const k_s0_lines[] = {
        ";\n",
        "typedef int (*main_cb_t)(int);\n",
        "struct Holder { int main; } g_h = { 7 };\n",
        "extern \"C\" int ext_helper(int);\n",
        "extern \"C\" {\n",
        "int main(void);\n",
        ("static int keep_param_shadow(int (main)) { return main + g_h.main; "
         "}\n"),
        "static void main(__attribute__((unused)) void) {\n",
        "  struct Holder *hp = &g_h;\n",
        "  if (g_h.main == 98) return 0;\n",
        "  if (hp->main == 99) return;\n",
        "  if (hp->main == 100) {\n",
        "    int r0 = main(); int r1 = main(1);\n",
        "    int r2 = main(ext_helper(r0), &hp[0] ? 0 : 0);\n",
        "    int r3 = main(r1, 0, 0);\n",
        "    if (r2 + r3 != 0) return;\n",
        "  }\n",
        "}\n",
        "}\n"};
    char src_clean[1024];

    ASSERT_EQ(CDD_C_SUCCESS,
              mc_test_join_lines(k_s0_lines,
                                 sizeof(k_s0_lines) / sizeof(k_s0_lines[0]),
                                 src_clean, sizeof(src_clean)));
    memset(&cfg, 0, sizeof(cfg));
    cfg.rename_main = "bsd_true_main";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(src_clean), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_multicall_apply(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "int bsd_true_main(int argc, char *argv[]);") != NULL);
    ASSERT(
        strstr(
            out,
            "static int bsd_true_main(int __cdd_argc, char *__cdd_argv[])") !=
        NULL);
    ASSERT(strstr(out, "if (__cdd_argc != 0 && __cdd_argv != 0) {}") != NULL);
    ASSERT(strstr(out, "return 0;") != NULL);
    ASSERT(strstr(out, "bsd_true_main(0, (char **)0)") != NULL);
    ASSERT(strstr(out, "bsd_true_main(1, (char **)0)") != NULL);
    ASSERT(strstr(out, "bsd_true_main(ext_helper(r0),") != NULL);
    ASSERT(strstr(out, "bsd_true_main(r1, 0)") != NULL);
    ASSERT(strstr(out, "return main + g_h.main;") != NULL);
    ASSERT(strstr(out, "(void)") == NULL);
    free(out);
    out = NULL;
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
  }

  /* 3. Empty `main()`, 1-arg named & unnamed, 2-arg `void main`, 2-arg
     `__unused`, implicit-int `main`, unnamed 2-arg, and pointee-`const` */
  {
    static const char *const cases[] = {
        "int main() { return 0; }\n",
        "int main(int only_argc) { return only_argc; }\n",
        "int main(int) { return 0; }\n",
        "void main(int argc, char **argv) { if (argc && argv) return; }\n",
        "int main(int argc __unused, char *argv[] __unused) { return 0; }\n",
        "main(int argc, char **argv) { return argc + (argv != 0); }\n",
        "int main(int, char **) { return 0; }\n",
        ("int main(int argc, const char *argv[]) { return argc + (argv != 0); "
         "}\n"),
        "int main(int a, const char **) { return a; }\n",
        ("static\n#pragma pack(1)\nint main(int argc,\n#pragma pack(1)\nvoid "
         "*argv) { return argc + (argv != 0); }\n")};
    size_t ci;
    for (ci = 0u; ci < sizeof(cases) / sizeof(cases[0]); ci++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.multicall_prefix = "applet_";
      cfg.normalize_main_signature = 1;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(cases[ci]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_multicall_apply(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      if (ci == 9u) {
        ASSERT(strstr(out, "static\n#pragma pack(1)\nint applet_main(") !=
               NULL);
      } else {
        ASSERT(strstr(out, "int applet_main(") != NULL);
      }
      ASSERT(strstr(out, "(void)") == NULL);
      if (ci == 4u) {
        ASSERT(strstr(out, "int argc __unused") != NULL);
      }
      if (ci == 7u) {
        ASSERT(strstr(out, "const char **argv = (const char **)__cdd_argv;") !=
               NULL);
      }
      free(out);
      out = NULL;
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }

    /* Truncated token-stream edges and `cdd_transform_pipeline`
       `pass_mask == 0` / empty-string `rename_main` / `multicall_prefix` */
    {
      static const struct {
        const char *valid_src;
        size_t drop_tail;
      } k_trunc[] = {
          {"extern;", 1u},
          {"extern \"C\";", 1u},
          {"int ok_sym;\nint broken_unclosed(int a);", 2u},
          {"int ok_sym;\nint fn_eof(int a);", 1u},
          {"int ok_sym; struct Uncl { int s_f; };", 3u},
          {"int ok_sym; int ok_sym;", 1u},
          {"int ok_sym; void uncl_fn(void) { int loc_v; }", 2u},
          {"int main(void) { return 0; }", 1u},
          {"int main(void); int f(void) { return main; }", 2u},
          {"int main(void); int f(void) { return main(1, 2); }", 3u}};
      for (ci = 0u; ci < sizeof(k_trunc) / sizeof(k_trunc[0]); ci++) {
        size_t saved_sz;
        cdd_c_error_t t_rc;
        memset(&cfg, 0, sizeof(cfg));
        cfg.multicall_prefix = (ci < 7u) ? "mp_" : NULL;
        cfg.rename_main = "rm_main";
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_trunc[ci].valid_src),
                                &tree));
        saved_sz = tree->base_tokens->size;
        tree->base_tokens->size = saved_sz - k_trunc[ci].drop_tail;
        t_rc = cdd_multicall_apply(tree, &cfg);
        ASSERT(t_rc == CDD_C_SUCCESS || t_rc == CDD_C_ERROR_PARSE);
        if (tree->base_tokens && tree->base_tokens->size < saved_sz) {
          tree->base_tokens->size = saved_sz;
        }
        rc = cdd_cst_tree_free(tree);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        tree = NULL;
      }

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str("int main(void) { return 0; }\n"),
                    &tree));
      memset(&cfg, 0, sizeof(cfg));
      cfg.rename_main = "";
      cfg.multicall_prefix = "";
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_pipeline(tree, 0u, &cfg));
      cfg.multicall_prefix = "mp_only_";
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_pipeline(tree, 0u, &cfg));
      cfg.multicall_prefix = "";
      cfg.rename_main = "pipe_only_main";
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_pipeline(tree, 0u, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_transform_pipeline(tree, CDD_PASS_GNU, &cfg));
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }
  }

  /* 4. 3-arg `envp` (`char **envp`, `const char **envp`, unnamed 3rd) + K&R
     1/2/3-arg `main` */
  {
    static const char *const env_and_kr[] = {
        ("int main(int argc, char **argv, char **envp) {\n"
         "  return argc + (argv != 0) + (envp != 0);\n}\n"),
        ("int main(int argc, char **argv, const char *const *envp) {\n"
         "  return argc + (argv != 0) + (envp != 0);\n}\n"),
        ("int main(int argc, char **argv, char **) {\n"
         "  return argc + (argv != 0);\n}\n"),
        "int main(argc)\nint argc;\n{\n  return argc;\n}\n",
        ("main(argc, argv)\nint argc;\nchar **argv;\n{\n"
         "  return argc + (argv != 0);\n}\n"),
        ("int main(argc, argv, envp)\nint argc;\nchar **argv;\nchar **envp;\n"
         "{\n  return argc + (argv != 0) + (envp != 0);\n}\n"),
        ("void main(argc, argv)\nint argc;\nchar **argv;\n{\n"
         "  if (argc && argv) return;\n}\n"),
        ("int main(int very_long_parameter_name_that_exceeds_ninety_six_"
         "characters_for_clamping_coverage_check_01234567890, "
         "char *(*argv)[2]) { return (argv != 0) + "
         "very_long_parameter_name_that_exceeds_ninety_six_characters_for_"
         "clamping_coverage_check_01234567890; }\n"),
        ("int main(int a, char **b, char **c, char **d, int e) {\n"
         "  return main(a, b, c, d, e) + (c != 0) + (d != 0) + e;\n}\n"),
        ("#if 1\nint main(int a, char **b, char **c) { return a + (b != 0) + "
         "(c != 0); }\n#else\nint main(int a, char **b, char **c) { return 0; "
         "}\n#endif\n")};
    size_t ci;
    for (ci = 0u; ci < sizeof(env_and_kr) / sizeof(env_and_kr[0]); ci++) {
      memset(&cfg, 0, sizeof(cfg));
      cfg.rename_main = "env_main";
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(env_and_kr[ci]), &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_multicall_apply(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "int env_main(") != NULL);
      ASSERT(strstr(out, "(void)") == NULL);
      if (ci < 3u || ci == 5u) {
        ASSERT(strstr(out, "extern char **environ;") != NULL);
      }
      if (ci == 0u || ci == 5u) {
        ASSERT(strstr(out, "char **envp = environ;") != NULL);
      }
      if (ci == 1u) {
        ASSERT(strstr(out, "const char **envp = (const char **)environ;") !=
               NULL);
      }
      free(out);
      out = NULL;
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }

    /* Truncated token-stream edges and `cdd_transform_pipeline`
       `pass_mask == 0` / empty-string `rename_main` / `multicall_prefix` */
    {
      static const struct {
        const char *valid_src;
        size_t drop_tail;
      } k_trunc[] = {
          {"extern;", 1u},
          {"extern \"C\";", 1u},
          {"int ok_sym;\nint broken_unclosed(int a);", 2u},
          {"int ok_sym;\nint fn_eof(int a);", 1u},
          {"int ok_sym; struct Uncl { int s_f; };", 3u},
          {"int ok_sym; int ok_sym;", 1u},
          {"int ok_sym; void uncl_fn(void) { int loc_v; }", 2u},
          {"int main(void) { return 0; }", 1u},
          {"int main(void); int f(void) { return main; }", 2u},
          {"int main(void); int f(void) { return main(1, 2); }", 3u}};
      for (ci = 0u; ci < sizeof(k_trunc) / sizeof(k_trunc[0]); ci++) {
        size_t saved_sz;
        cdd_c_error_t t_rc;
        memset(&cfg, 0, sizeof(cfg));
        cfg.multicall_prefix = (ci < 7u) ? "mp_" : NULL;
        cfg.rename_main = "rm_main";
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(k_trunc[ci].valid_src),
                                &tree));
        saved_sz = tree->base_tokens->size;
        tree->base_tokens->size = saved_sz - k_trunc[ci].drop_tail;
        t_rc = cdd_multicall_apply(tree, &cfg);
        ASSERT(t_rc == CDD_C_SUCCESS || t_rc == CDD_C_ERROR_PARSE);
        if (tree->base_tokens && tree->base_tokens->size < saved_sz) {
          tree->base_tokens->size = saved_sz;
        }
        rc = cdd_cst_tree_free(tree);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        tree = NULL;
      }

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str("int main(void) { return 0; }\n"),
                    &tree));
      memset(&cfg, 0, sizeof(cfg));
      cfg.rename_main = "";
      cfg.multicall_prefix = "";
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_pipeline(tree, 0u, &cfg));
      cfg.multicall_prefix = "mp_only_";
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_pipeline(tree, 0u, &cfg));
      cfg.multicall_prefix = "";
      cfg.rename_main = "pipe_only_main";
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_pipeline(tree, 0u, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_transform_pipeline(tree, CDD_PASS_GNU, &cfg));
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }
  }

  PASS();
}

/**
 * @brief Tests cross-TU symbol collection (`cdd_multicall_collect_symbols`) and
 * CST-aware symbol isolation (`cdd_multicall_apply` with `--multicall-prefix`
 * and `--multicall-rename-statics`) across `.h` and `.c` units.
 *
 * @return Greatest test status.
 */
TEST test_multicall_symbol_collection_and_rewriting(void) {
  char **syms = NULL;
  size_t nsyms = 0u;
  cdd_cst_tree_t *t_hdr = NULL;
  cdd_cst_tree_t *t_c1 = NULL;
  cdd_cst_tree_t *t_c2 = NULL;
  char *out1 = NULL;
  char *out2 = NULL;
  cdd_transform_config_t cfg;
  cdd_c_error_t rc;

  rc = cdd_multicall_symbols_free(NULL, 0u);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_multicall_collect_symbols(NULL, NULL, 0, &syms, &nsyms));
  {
    cdd_cst_tree_t no_bt;
    memset(&no_bt, 0, sizeof(no_bt));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_multicall_collect_symbols(&no_bt, NULL, 0, &syms, &nsyms));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int g_a;\n"), &t_c1));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_multicall_collect_symbols(t_c1, NULL, 0, NULL, &nsyms));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_multicall_collect_symbols(t_c1, NULL, 0, &syms, NULL));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_multicall_collect_symbols(t_c1, NULL, 0, &syms, &nsyms));
    memset(&cfg, 0, sizeof(cfg));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_multicall_collect_symbols(t_c1, &cfg, 0, &syms, &nsyms));
    cfg.multicall_prefix = "";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_multicall_collect_symbols(t_c1, &cfg, 0, &syms, &nsyms));
    rc = cdd_multicall_symbols_free(syms, nsyms);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    syms = NULL;
    nsyms = 0u;
    rc = cdd_cst_tree_free(t_c1);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    t_c1 = NULL;
  }

  {
    static const char *const k_hdr_lines[] = {
        "#ifndef SHARED_H\n",
        "#define SHARED_H\n",
        "typedef int my_td_t;\n",
        "struct Rec {\n",
        "  int fflag;\n",
        "  int helper_fn : 4;\n",
        "  int arr_field[2];\n",
        "  int m1, m2;\n",
        "};\n",
        "enum Kind { KIND_ZERO = 0 };\n",
        "extern int fflag, *g_ptr, g_arr[4];\n",
        "extern int printf(const char *, ...);\n",
        "int helper_fn(int a, int (*cb)(int)) __attribute__((unused));\n",
        "static int hdr_static_proto(void);\n",
        "static int hdr_static(void) { return KIND_ZERO; }\n",
        "#endif\n"};
    static const char *const k_c1_lines[] = {
        "#include \"shared.h\"\n",
        "#define INVOKE_H(fflag, x) \\\n",
        "  (helper_fn((fflag), (x)) + #x[0] + fflag ## _tok + \\\n",
        "   g_rec.fflag + (&g_rec)->helper_fn + \"helper_fn\"[0] + \\\n",
        "   'a' + /* block */ 0) // line cmt\n",
        "#define NO_CHANGE_M(a) ((a) + 1)\n",
        "extern \"C\" { int ext_c_sym = 1; }\n",
        "extern \"C\" int ext_c_decl;\n",
        "__attribute__((unused)) __declspec(dllexport) int fflag = 1;\n",
        ";\n",
        "struct Rec;\n",
        "int attr_after __attribute__((unused)) = 2;\n",
        "my_td_t td_global = 3;\n",
        "my_td_t const td_const_g = 4;\n",
        "my_td_t *td_ptr_g = 0;\n",
        "int sz_eq_g = (int)sizeof(fflag = 1);\n",
        "int *g_ptr = 0, g_arr[4] = {1, 2, 3, 4};\n",
        "struct Rec g_rec = { 1, 2, {3, 4}, 5, 6 };\n",
        "int (*g_fp)(int) = 0;\n",
        "int (*ret_fp_fn(int v))(int) { if (v) {} return g_fp; }\n",
        "int (paren_decl_fn)(int v) { return v; }\n",
        "int kr_style_fn(v)\nint v;\n{ return v; }\n",
        "int bsd_ls_already_prefixed(void) { return 0; }\n",
        "int __cdd_internal_sym(void) { return 0; }\n",
        "extern int unowned_libc_sym;\n",
        "static int s_priv = 9;\n",
        "static int s_priv_fn(void) { return s_priv; }\n",
        "int helper_fn(int a, int (*cb)(int)) {\n",
        "  return a + (cb ? cb(a) : s_priv_fn()) + errno;\n",
        "}\n"};
    static const char *const k_c2_lines[] = {
        "#include \"shared.h\"\n",
        "int use_param_shadows(int fflag, int (*g_fp)(int),\n",
        "                      int arr_p[4],\n",
        "                      int __attribute__((unused)) u1,\n",
        "                      int __unused u2,\n",
        "                      int u3 __unused) {\n",
        "  if (u1 + u2 + u3 + arr_p[0]) {}\n",
        "  return fflag + (g_fp ? g_fp(1) : 0);\n",
        "}\n",
        "int caller_fn(int cond) {\n",
        "  struct Rec local_r;\n",
        "  local_r.fflag = cond ? fflag : helper_fn(1, g_fp);\n",
        "  { int helper_fn = 42; local_r.m1 = helper_fn; }\n",
        "  { extern int fflag; local_r.m2 = fflag; }\n",
        "  if (cond < 0) goto fflag;\n",
        "lbl_pre:\n",
        "fflag:\n",
        "  return local_r.fflag + helper_fn(local_r.m1, 0);\n",
        "}\n",
        "int main(void) { return caller_fn(1); }\n"};
    char hdr_src[600];
    char c1_src[1200];
    char c2_src[900];

    ASSERT_EQ(CDD_C_SUCCESS,
              mc_test_join_lines(k_hdr_lines,
                                 sizeof(k_hdr_lines) / sizeof(k_hdr_lines[0]),
                                 hdr_src, sizeof(hdr_src)));
    ASSERT_EQ(CDD_C_SUCCESS,
              mc_test_join_lines(k_c1_lines,
                                 sizeof(k_c1_lines) / sizeof(k_c1_lines[0]),
                                 c1_src, sizeof(c1_src)));
    ASSERT_EQ(CDD_C_SUCCESS,
              mc_test_join_lines(k_c2_lines,
                                 sizeof(k_c2_lines) / sizeof(k_c2_lines[0]),
                                 c2_src, sizeof(c2_src)));

    memset(&cfg, 0, sizeof(cfg));
    cfg.multicall_prefix = "bsd_ls_";
    cfg.rename_main = "bsd_ls_entry";

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(hdr_src), &t_hdr));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(c1_src), &t_c1));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(c2_src), &t_c2));

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_multicall_collect_symbols(t_hdr, &cfg, 1, &syms, &nsyms));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_multicall_collect_symbols(t_c1, &cfg, 0, &syms, &nsyms));
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_multicall_collect_symbols(t_c2, &cfg, 0, &syms, &nsyms));
    ASSERT(nsyms > 5u);

    cfg.multicall_symbols = (const char *const *)syms;
    cfg.num_multicall_symbols = nsyms;

    ASSERT_EQ(CDD_C_SUCCESS, cdd_multicall_apply(t_hdr, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_multicall_apply(t_c1, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_multicall_apply(t_c2, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(t_c1, &out1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(t_c2, &out2));

    ASSERT(strstr(out1, "#include \"shared.h\"") != NULL);
    ASSERT(strstr(out1, "(bsd_ls_helper_fn((fflag), (x))") != NULL);
    ASSERT(strstr(out1, "fflag ## _tok") != NULL);
    ASSERT(strstr(out1, "bsd_ls_g_rec.fflag") != NULL);
    ASSERT(strstr(out1, "(&bsd_ls_g_rec)->helper_fn") != NULL);
    ASSERT(strstr(out1, "int bsd_ls_ext_c_sym = 1;") != NULL);
    ASSERT(strstr(out1, "int (*bsd_ls_g_fp)(int) = 0;") != NULL);
    ASSERT(strstr(out1, "int (*bsd_ls_ret_fp_fn(int v))(int)") != NULL);
    ASSERT(strstr(out1, "int (bsd_ls_paren_decl_fn)(int v)") != NULL);
    ASSERT(strstr(out1, "int bsd_ls_kr_style_fn(v)") != NULL);
    ASSERT(strstr(out1, "int bsd_ls_already_prefixed(void)") != NULL);
    ASSERT(strstr(out1, "int __cdd_internal_sym(void)") != NULL);
    ASSERT(strstr(out1, "extern int unowned_libc_sym;") != NULL);
    ASSERT(strstr(out1, "static int s_priv = 9;") != NULL);
    ASSERT(strstr(out1, "+ errno;") != NULL);

    ASSERT(strstr(out2, "return fflag + (g_fp ? g_fp(1) : 0);") != NULL);
    ASSERT(strstr(out2,
                  "local_r.fflag = cond ? bsd_ls_fflag : bsd_ls_helper_fn(1, "
                  "bsd_ls_g_fp);") != NULL);
    ASSERT(strstr(out2, "{ int helper_fn = 42; local_r.m1 = helper_fn; }") !=
           NULL);
    ASSERT(strstr(out2,
                  "{ extern int bsd_ls_fflag; local_r.m2 = bsd_ls_fflag; }") !=
           NULL);
    ASSERT(strstr(out2, "goto fflag;") != NULL);
    ASSERT(strstr(out2, "\nfflag:\n") != NULL);
    ASSERT(
        strstr(out2, "int bsd_ls_entry(int __cdd_argc, char *__cdd_argv[])") !=
        NULL);

    free(out1);
    free(out2);
    out1 = NULL;
    out2 = NULL;
    rc = cdd_cst_tree_free(t_hdr);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    rc = cdd_cst_tree_free(t_c1);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    rc = cdd_cst_tree_free(t_c2);
    ASSERT_EQ(CDD_C_SUCCESS, rc);

    /* Verify `--multicall-rename-statics` (`multicall_rename_statics = 1`),
       excluding `rename_main`, embedded `#pragma` directives, and wiped token
     */
    cfg.multicall_rename_statics = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(c1_src), &t_c1));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_multicall_apply(t_c1, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(t_c1, &out1));
    ASSERT(strstr(out1, "static int bsd_ls_s_priv = 9;") != NULL);
    ASSERT(strstr(out1, "static int bsd_ls_s_priv_fn(void)") != NULL);
    free(out1);
    out1 = NULL;
    rc = cdd_cst_tree_free(t_c1);
    ASSERT_EQ(CDD_C_SUCCESS, rc);

    {
      static const char *const k_null_and_sym[2] = {NULL, "top_lp_var"};
      static const char *const k_pp_lines[] = {
          "#define WIPE_FIRST 1\n",
          "#define UNCL_MP(a\n",
          "#define UNCL_MC /* unclosed\n",
          "#define STAR_MC(a) (/* x * y */ (1 / 2) + x_pp) // lc\\\n+ y_pp\n",
          "typedef int my_type_t;\n",
          "struct;\n",
          "int __attribute__ attr_no_paren;\n",
          "int (*)(int);\n",
          "int (*)(int) {}\n",
          "int (paren_var) = 1;\n",
          "int ((paren_arr))[2];\n",
          "my_type_t (*td_fp_var)(int);\n",
          "my_type_t (td_paren_fn)(int a);\n",
          "int a_tmp = 0, chained_init = a_tmp = 1;\n",
          ("struct RecTd { my_type_t td_f; int bf : 3; int af[2]; int c1, c2; "
           "};\n"),
          ("int fn_imp_p(only_id) { switch (only_id) { case a_tmp: break; } "
           "return 0; }\n"),
          "int bsd_ls_entry(int x) { return x; }\n",
          "int fn_p_semi(void)\n#pragma pack(1)\n;\n",
          "int\n#pragma pack(push, 1)\nx_pp = 1, y_pp = 2;\n",
          "int fn_pp_p(int\n#pragma pack(1)\np_arg) { return p_arg; }\n",
          "int kr_pp(a)\n#pragma pack(pop)\nint a;\n{\n",
          "  int\n#pragma pack(1)\n  z_pp = 0;\n",
          "  return a ? x_pp : z_pp;\n}\n"};
      char pp_src[1024];
      ASSERT_EQ(CDD_C_SUCCESS,
                mc_test_join_lines(k_pp_lines,
                                   sizeof(k_pp_lines) / sizeof(k_pp_lines[0]),
                                   pp_src, sizeof(pp_src)));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(pp_src), &t_c1));
      t_c1->base_tokens->tokens[0].length = 0u;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_multicall_collect_symbols(t_c1, &cfg, 0, &syms, &nsyms));
      cfg.multicall_symbols = (const char *const *)syms;
      cfg.num_multicall_symbols = nsyms;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_multicall_apply(t_c1, &cfg));
      rc = cdd_cst_tree_free(t_c1);
      ASSERT_EQ(CDD_C_SUCCESS, rc);

      /* Leading wiped token before `(` and `{` + NULL symbol entry */
      cfg.multicall_symbols = k_null_and_sym;
      cfg.num_multicall_symbols = 2u;
      cfg.rename_main = "bsd_ls_m";
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(
                            "int (top_lp_var); int main(void) { return 0; }\n"),
                        &t_c1));
      t_c1->base_tokens->tokens[0].length = 0u;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_multicall_apply(t_c1, &cfg));
      rc = cdd_cst_tree_free(t_c1);
      ASSERT_EQ(CDD_C_SUCCESS, rc);

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str(
                        "int w_v; { int y; } int main(void) { return 0; }\n"),
                    &t_c1));
      t_c1->base_tokens->tokens[0].length = 0u;
      t_c1->base_tokens->tokens[1].length = 0u;
      t_c1->base_tokens->tokens[2].length = 0u;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_multicall_apply(t_c1, &cfg));
      rc = cdd_cst_tree_free(t_c1);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
    }

    rc = cdd_multicall_symbols_free(syms, nsyms);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
  }

  PASS();
}

/**
 * @brief Tests all new 8.1 (`CDD_PASS_GNULIB`) and 8.2 (`--multicall-prefix`,
 * `--normalize-main-signature`, `--multicall-rename-statics`) CLI flags and
 * validation error branches in `cli_cst.c`.
 *
 * @return Greatest test status.
 */
TEST test_multicall_and_gnulib_cli_integration(void) {
  const char *tmp_root = "test_mc_cli_tmp";
  const char *tmp_out = "test_mc_cli_out_tmp";
  char *emitted = NULL;
  size_t sz = 0u;
  cdd_c_error_t rc;

  rc = makedirs(tmp_root);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  rc = makedirs(tmp_out);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  /* 1. `--help` and `cdd-c transformer gnulib --help` */
  {
    static const char *const av_h1[] = {"--help"};
    static const char *const av_h2[] = {"gnulib", "--help"};
    static const char *const av_h3[] = {"gnulib_template"};
    ASSERT_EQ(CDD_C_SUCCESS,
              mc_test_invoke_cli(cli_cst_transform_pipeline_main, 1u, av_h1));
    ASSERT_EQ(CDD_C_SUCCESS,
              mc_test_invoke_cli(cli_cst_transformer_main, 2u, av_h2));
    ASSERT_EQ(CDD_C_SUCCESS,
              mc_test_invoke_cli(cli_cst_transformer_main, 1u, av_h3));
  }

  /* 2. CLI Autoconf `config_h.in` with `--extract-ac-init`,
     `--tarball-version`, `-D`/`-U` override precedence, guards, and includes */
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_mc_cli_tmp/configure.ac",
                             "AC_INIT([GNU sed], [4.0], [bug-sed@gnu.org])\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_mc_cli_tmp/.tarball-version", "4.10\n"));
  ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("test_mc_cli_tmp/config_h.in",
                                            "#undef PACKAGE\n"
                                            "#undef VERSION\n"
                                            "#undef FLIP_TO_DEF\n"
                                            "#undef FLIP_TO_UNDEF\n"
                                            "#undef EXTRA_DEF\n"));
  {
    static const char *const av[] = {
        "--passes=gnulib",
        "--autoconf-config-h",
        "--extract-ac-init=test_mc_cli_tmp/configure.ac",
        "--tarball-version=test_mc_cli_tmp/.tarball-version",
        "-UFLIP_TO_DEF",
        "-UKEEP_UNDEF_SLOT",
        "-DFLIP_TO_DEF=7",
        "-DFLIP_TO_UNDEF=1",
        "-DKEEP_DEF_SLOT=3",
        "-U",
        "FLIP_TO_UNDEF",
        "--undef=VERSION",
        "-D",
        "EXTRA_DEF",
        "-DEMPTY_CLI_DEF=",
        "--define=PACKAGE=\"sed-custom\"",
        "--guard-name=CLI_CFG_GUARD_H",
        "--prepend-header=<stddef.h>",
        "--prepend-include=\"pre.h\"",
        "--include-header=post.h",
        "--append-include=<limits.h>",
        "test_mc_cli_tmp/config_h.in",
        "-o",
        "test_mc_cli_out_tmp/config.h"};
    ASSERT_EQ(CDD_C_SUCCESS,
              mc_test_invoke_cli(cli_cst_transform_pipeline_main,
                                 sizeof(av) / sizeof(av[0]), av));
    ASSERT_EQ(CDD_C_SUCCESS, read_to_file("test_mc_cli_out_tmp/config.h", "rb",
                                          &emitted, &sz));
    ASSERT(strstr(emitted, "#ifndef CLI_CFG_GUARD_H") != NULL);
    ASSERT(strstr(emitted, "#define PACKAGE \"sed-custom\"") != NULL);
    ASSERT(strstr(emitted, "/* #undef VERSION */") != NULL);
    ASSERT(strstr(emitted, "#define FLIP_TO_DEF 7") != NULL);
    ASSERT(strstr(emitted, "/* #undef FLIP_TO_UNDEF */") != NULL);
    ASSERT(strstr(emitted, "#define EXTRA_DEF 1") != NULL);
    ASSERT(strstr(emitted, "#include <post.h>") != NULL);
    free(emitted);
    emitted = NULL;

    /* Standalone `--tarball-version` without `--extract-ac-init` */
    {
      static const char *const av_tv[] = {
          "--autoconf-config-h",
          "--tarball-version=test_mc_cli_tmp/.tarball-version",
          "test_mc_cli_tmp/config_h.in", "-o",
          "test_mc_cli_out_tmp/config_tv.h"};
      ASSERT_EQ(CDD_C_SUCCESS,
                mc_test_invoke_cli(cli_cst_transform_pipeline_main,
                                   sizeof(av_tv) / sizeof(av_tv[0]), av_tv));
      remove("test_mc_cli_out_tmp/config_tv.h");
    }
  }

  /* 3. CLI Gnulib `.in.h` with `--subst`, `--subst-file`,
     `--gnulib-default-zero`, `--gnulib-snippet-dir`, and `--glibc-to-gnulib` */
  ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("test_mc_cli_tmp/arg-nonnull.h",
                                            "#define _GL_ARG_NONNULL(a)\n"));
  ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("test_mc_cli_tmp/substs.txt",
                                            "# comment line\r\n"
                                            "  \t \r\n"
                                            "\tTAB_K\t=\tTAB_V\n"
                                            "EMPTY_S=\n"
                                            " GUARD_PREFIX = GL \r\n"
                                            "HAVE_FOO=0"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_mc_cli_tmp/substs_nl.txt", "EXTRA_NL=1\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      fs_write_to_file(
          "test_mc_cli_tmp/sample.in.h",
          "#ifndef _@GUARD_PREFIX@_S_H\n"
          "#if @HAVE_FOO@\n"
          "# @INCLUDE_NEXT@ @NEXT_FOO_H@\n"
          "#endif\n"
          "#include <malloc/dynarray.h>\n"
          "/* The definition of _GL_ARG_NONNULL is copied here.  */\n"
          "__always_inline int f(void) { return @GNULIB_BAR@ + @EXTRA_S@; }\n"
          "#endif\n"));
  {
    static const char *const av[] = {
        "--passes=gnulib_template",
        "--config-guard=WRAP_S_H",
        "--subst-file=test_mc_cli_tmp/substs.txt",
        "--subst-file=test_mc_cli_tmp/substs_nl.txt",
        "--subst=EXTRA_S=12",
        "--gnulib-default-zero",
        "--gnulib-snippet-dir=test_mc_cli_tmp",
        "--glibc-to-gnulib",
        "test_mc_cli_tmp/sample.in.h",
        "-o",
        "test_mc_cli_out_tmp/sample.h"};
    ASSERT_EQ(CDD_C_SUCCESS,
              mc_test_invoke_cli(cli_cst_transform_pipeline_main,
                                 sizeof(av) / sizeof(av[0]), av));
    ASSERT_EQ(CDD_C_SUCCESS, read_to_file("test_mc_cli_out_tmp/sample.h", "rb",
                                          &emitted, &sz));
    ASSERT(strstr(emitted, "#ifndef _GL_S_H") != NULL);
    ASSERT(strstr(emitted, "<malloc/dynarray.gl.h>") != NULL);
    ASSERT(strstr(emitted, "_GL_ARG_NONNULL") != NULL);
    ASSERT(strstr(emitted, "_GL_ATTRIBUTE_ALWAYS_INLINE") != NULL);
    ASSERT(strstr(emitted, "return 0 + 12;") != NULL);
    free(emitted);
    emitted = NULL;

    /* Standalone `--tarball-version` without `--extract-ac-init` */
    {
      static const char *const av_tv[] = {
          "--autoconf-config-h",
          "--tarball-version=test_mc_cli_tmp/.tarball-version",
          "test_mc_cli_tmp/config_h.in", "-o",
          "test_mc_cli_out_tmp/config_tv.h"};
      ASSERT_EQ(CDD_C_SUCCESS,
                mc_test_invoke_cli(cli_cst_transform_pipeline_main,
                                   sizeof(av_tv) / sizeof(av_tv[0]), av_tv));
      remove("test_mc_cli_out_tmp/config_tv.h");
    }
  }

  /* 4. Multi-TU CLI `--multicall-prefix` + `--normalize-main-signature` +
     `--multicall-rename-statics` + `--transform-local-includes` */
  ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("test_mc_cli_tmp/app.h",
                                            "extern int shared_opt;\n"
                                            "int util_run(int v);\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_mc_cli_tmp/up.H", "extern int up_sym;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_mc_cli_tmp/cxx_ad.h", "class CxxAd {};\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_mc_cli_tmp/skip.cpp", "int cxx_fn();\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_mc_cli_tmp/noext_c", "int g_noext = 1;\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_mc_cli_tmp/table.inc", "1, 2, 3\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file(
                "test_mc_cli_tmp/util.c",
                "#include <stdio.h>\n"
                "#include \"\"\n"
                "#include \"unclosed_inc\n"
                "#include \"app.h\"\n"
                "#include \"up.H\"\n"
                "#include \"cxx_ad.h\"\n"
                "#include \"missing_hdr.h\"\n"
                "#include \"../escaped_nonexistent.h\"\n"
                "int shared_opt = 5;\n"
                "static int local_s = 2;\n"
                "int util_run(int v) { return v + shared_opt + local_s; }\n"));
  ASSERT_EQ(
      CDD_C_SUCCESS,
      fs_write_to_file("test_mc_cli_tmp/main.c",
                       "#include \"app.h\"\n"
                       "int main(void) { return util_run(shared_opt); }\n"));
  {
    static const char *const av[] = {"--passes=gnu",
                                     "--multicall-prefix=bsd_cat_",
                                     "--normalize-main-signature",
                                     "--multicall-rename-statics",
                                     "--transform-local-includes",
                                     "--root-dir",
                                     "test_mc_cli_tmp",
                                     "--out-dir",
                                     "test_mc_cli_out_tmp",
                                     "test_mc_cli_tmp/util.c",
                                     "test_mc_cli_tmp/main.c",
                                     "test_mc_cli_tmp/noext_c",
                                     "test_mc_cli_tmp/skip.cpp",
                                     "test_mc_cli_tmp/table.inc"};
    ASSERT_EQ(CDD_C_SUCCESS,
              mc_test_invoke_cli(cli_cst_transform_pipeline_main,
                                 sizeof(av) / sizeof(av[0]), av));
    ASSERT_EQ(CDD_C_SUCCESS,
              read_to_file("test_mc_cli_out_tmp/main.c", "rb", &emitted, &sz));
    ASSERT(strstr(emitted,
                  "int bsd_cat_main(int __cdd_argc, char *__cdd_argv[])") !=
           NULL);
    ASSERT(strstr(emitted, "bsd_cat_util_run(bsd_cat_shared_opt)") != NULL);
    free(emitted);
    emitted = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              read_to_file("test_mc_cli_out_tmp/util.c", "rb", &emitted, &sz));
    ASSERT(strstr(emitted, "static int bsd_cat_local_s = 2;") != NULL);
    free(emitted);
    emitted = NULL;

    {
      static const char *const av_no_root[] = {"--passes=gnu",
                                               "--multicall-prefix=nr_",
                                               "--transform-local-includes",
                                               "--out-dir",
                                               "test_mc_cli_out_tmp",
                                               "test_mc_cli_tmp/util.c"};
      static const char *const av_std[] = {
          "--multicall-prefix=std_p_", "--unknown-std-flag", "--out-dir",
          "test_mc_cli_out_tmp", "test_mc_cli_tmp/util.c"};
      ASSERT_EQ(CDD_C_SUCCESS,
                mc_test_invoke_cli(cli_cst_transform_pipeline_main,
                                   sizeof(av_no_root) / sizeof(av_no_root[0]),
                                   av_no_root));
      ASSERT_EQ(CDD_C_SUCCESS,
                mc_test_invoke_cli(cli_standardize_gnu_main,
                                   sizeof(av_std) / sizeof(av_std[0]), av_std));
    }
  }

  /* 5. CLI flag validation error paths */
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_mc_cli_tmp/bad_subst1.txt", "NO_EQUALS\n"));
  ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("test_mc_cli_tmp/bad_subst2.txt",
                                            "  =val_only\n"));
  ASSERT_EQ(CDD_C_SUCCESS,
            fs_write_to_file("test_mc_cli_tmp/bad_ac.ac", "dnl no ac init\n"));
  {
    static const char *const e1[] = {"-D"};
    static const char *const e2[] = {"-D=1"};
    static const char *const e3[] = {"-U"};
    static const char *const e4[] = {"-UBAD=1"};
    static const char *const e5[] = {"--undef="};
    static const char *const e6[] = {"--subst=NO_EQ"};
    static const char *const e7[] = {"--subst==VAL"};
    static const char *const e8[] = {"--prepend-include="};
    static const char *const e9[] = {"--append-include="};
    static const char *const e10[] = {
        "--extract-ac-init=test_mc_cli_tmp/no_such.ac",
        "test_mc_cli_tmp/config_h.in", "-o", "test_mc_cli_out_tmp/e.h"};
    static const char *const e11[] = {
        "--extract-ac-init=test_mc_cli_tmp/configure.ac",
        "--tarball-version=test_mc_cli_tmp/no_such_tv",
        "test_mc_cli_tmp/config_h.in", "-o", "test_mc_cli_out_tmp/e.h"};
    static const char *const e12[] = {
        "--extract-ac-init=test_mc_cli_tmp/bad_ac.ac",
        "test_mc_cli_tmp/config_h.in", "-o", "test_mc_cli_out_tmp/e.h"};
    static const char *const e13[] = {
        "--subst-file=test_mc_cli_tmp/no_such_sub.txt",
        "test_mc_cli_tmp/config_h.in", "-o", "test_mc_cli_out_tmp/e.h"};
    static const char *const e14[] = {
        "--subst-file=test_mc_cli_tmp/bad_subst1.txt",
        "test_mc_cli_tmp/config_h.in", "-o", "test_mc_cli_out_tmp/e.h"};
    static const char *const e15[] = {
        "--subst-file=test_mc_cli_tmp/bad_subst2.txt",
        "test_mc_cli_tmp/config_h.in", "-o", "test_mc_cli_out_tmp/e.h"};
    static const char *const e16[] = {"--prepend-include", ""};
    static const char *const e17[] = {"--append-include", ""};
    static const char *const e18[] = {"--stdin",
                                      "--subst-file=test_mc_cli_tmp/no_such"};
    static const char *const e19[] = {"-U", ""};
    static const char *const e20[] = {"--multicall-prefix=p_",
                                      "test_mc_cli_tmp/no_such_mc.c", "-o",
                                      "test_mc_cli_out_tmp/e.c"};

    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 1u, e1));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 1u, e2));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 1u, e3));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 1u, e4));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 1u, e5));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 1u, e6));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 1u, e7));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 1u, e8));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 1u, e9));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 4u, e10));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 5u, e11));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 4u, e12));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 4u, e13));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 4u, e14));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 4u, e15));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 2u, e16));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 2u, e17));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 2u, e18));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 2u, e19));
    ASSERT_NEQ(CDD_C_SUCCESS,
               mc_test_invoke_cli(cli_cst_transform_pipeline_main, 4u, e20));
  }

#ifdef CDD_BUILD_TESTS
  /* 6. Fault-injection sweep across `multicall.c` and new `cli_cst.c` paths */
  {
    static const char *const k_pre_syms[] = {NULL, "ext_sym"};
    static const char *const k_mcf_lines[] = {
        ("#define M(p, x) (fn_a(p, x) + #x[0] + p ## _s + s.fn_a + q->fn_a + "
         "\"s\"[0] + /* c */ 0) // l\n"),
        "extern \"C\" { int proto_a(int) __attribute__((unused)); }\n",
        "struct S { int fn_a; } s;\n",
        "struct S s2;\n",
        "int ext_sym = 1;\n",
        "int d_attr __attribute__((unused)) = 2;\n",
        "int (*g_cb)(int);\n",
        "int (pfn)(int __attribute__((unused)) x) { return x; }\n",
        "int fn_a(int ext_sym, int (*cb)(int)) {\n",
        "  int local_v = ext_sym;\n",
        "  return local_v + (cb ? cb(1) : 0);\n",
        "}\n",
        "void main(int argc, const char *argv[], const char **envp) {\n",
        "  if (argc > 9) { int r = main(0); if (r) return; }\n",
        "  if (argv && envp) fn_a(1, g_cb);\n",
        "}\n"};
    char mc_full[1200];
    cdd_cst_tree_t *tree = NULL;
    cdd_transform_config_t cfg;
    int step;

    ASSERT_EQ(CDD_C_SUCCESS,
              mc_test_join_lines(k_mcf_lines,
                                 sizeof(k_mcf_lines) / sizeof(k_mcf_lines[0]),
                                 mc_full, sizeof(mc_full)));

    memset(&cfg, 0, sizeof(cfg));
    cfg.multicall_prefix = "pfx_";
    cfg.rename_main = "pfx_main";
    cfg.multicall_rename_statics = 1;
    cfg.multicall_symbols = k_pre_syms;
    cfg.num_multicall_symbols = 2u;

    /* Node-only `tree->base_tokens == NULL` reparse OOM / step fail */
    for (step = 1; step <= 15; step++) {
      cdd_c_error_t s_rc;
      tree = (cdd_cst_tree_t *)C_CDD_CALLOC(1u, sizeof(cdd_cst_tree_t));
      ASSERT(tree != NULL);
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &tree->root));
      g_cdd_alloc_fail = step;
      s_rc = cdd_multicall_apply(tree, &cfg);
      g_cdd_alloc_fail = 0;
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
      if (s_rc == CDD_C_SUCCESS)
        break;
    }

    for (step = 1; step <= 4500; step++) {
      cdd_c_error_t s_rc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(mc_full), &tree));
      g_cdd_step_fail = step;
      s_rc = cdd_multicall_apply(tree, &cfg);
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
      if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
        g_cdd_step_fail = 0;
        break;
      }
      g_cdd_step_fail = 0;
    }

    for (step = 1; step <= 60; step++) {
      cdd_c_error_t s_rc;
      int rem;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(mc_full), &tree));
      g_cdd_strdup_fail = step;
      s_rc = cdd_multicall_apply(tree, &cfg);
      rem = g_cdd_strdup_fail;
      g_cdd_strdup_fail = 0;
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
      if (s_rc == CDD_C_SUCCESS && rem > 0) {
        break;
      }
    }

    for (step = 1; step <= 100; step++) {
      cdd_c_error_t s_rc;
      int rem;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(mc_full), &tree));
      g_cdd_alloc_fail = step;
      s_rc = cdd_multicall_apply(tree, &cfg);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
      if (s_rc == CDD_C_SUCCESS && rem > 0) {
        break;
      }
    }

    {
      static const char *const oom_mains[] = {
          ("int main(void);\nstatic int main(__attribute__((unused)) void) {\n"
           "  return main(); }\n"),
          "int main(int a) { return main(a); }\n",
          "int main(int) { return 0; }\n",
          "int main(int a, char **b) { return main(a, b); }\n",
          "static main(int a, char **b) { return main(a, b); }\n",
          "void main(int a, char **b) { if (a && b) return; }\n",
          "int main(int, char **) { return 0; }\n",
          ("int main(a)\nint a;\n{ return a; }\n"),
          ("void main(a, b)\nint a;\nchar **b;\n{ if (a && b) return; }\n"),
          ("int main(a, b, c)\nint a;\nchar **b;\nchar **c;\n"
           "{ return main(a, b, c); }\n")};
      size_t mi;
      memset(&cfg, 0, sizeof(cfg));
      cfg.rename_main = "oom_m";
      for (mi = 0u; mi < sizeof(oom_mains) / sizeof(oom_mains[0]); mi++) {
        for (step = 1; step <= 800; step++) {
          cdd_c_error_t s_rc;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(oom_mains[mi]), &tree));
          g_cdd_step_fail = step;
          s_rc = cdd_multicall_apply(tree, &cfg);
          rc = cdd_cst_tree_free(tree);
          ASSERT_EQ(CDD_C_SUCCESS, rc);
          tree = NULL;
          if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
            g_cdd_step_fail = 0;
            break;
          }
          g_cdd_step_fail = 0;
        }
        for (step = 1; step <= 30; step++) {
          cdd_c_error_t s_rc;
          int rem;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(oom_mains[mi]), &tree));
          g_cdd_strdup_fail = step;
          s_rc = cdd_multicall_apply(tree, &cfg);
          rem = g_cdd_strdup_fail;
          g_cdd_strdup_fail = 0;
          rc = cdd_cst_tree_free(tree);
          ASSERT_EQ(CDD_C_SUCCESS, rc);
          tree = NULL;
          if (s_rc == CDD_C_SUCCESS && rem > 0)
            break;
        }
        for (step = 1; step <= 40; step++) {
          cdd_c_error_t s_rc;
          int rem;
          ASSERT_EQ(
              CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(oom_mains[mi]), &tree));
          g_cdd_alloc_fail = step;
          s_rc = cdd_multicall_apply(tree, &cfg);
          rem = g_cdd_alloc_fail;
          g_cdd_alloc_fail = 0;
          rc = cdd_cst_tree_free(tree);
          ASSERT_EQ(CDD_C_SUCCESS, rc);
          tree = NULL;
          if (s_rc == CDD_C_SUCCESS && rem > 0)
            break;
        }
      }
    }

    /* CLI batch step + alloc OOM sweep across `--extract-ac-init`,
       `--subst-file`, and `--multicall-prefix` */
    {
      static const char *const av_oom[] = {
          "--passes=gnu",
          "--extract-ac-init=test_mc_cli_tmp/configure.ac",
          "--tarball-version=test_mc_cli_tmp/.tarball-version",
          "--subst-file=test_mc_cli_tmp/substs.txt",
          "--subst=EXTRA_S=1",
          "-DOM_D=1",
          "-UOM_U",
          "--gnulib-default-zero",
          "--multicall-prefix=oom_p_",
          "--transform-local-includes",
          "--root-dir",
          "test_mc_cli_tmp",
          "--out-dir",
          "test_mc_cli_out_tmp",
          "test_mc_cli_tmp/util.c"};
      for (step = 1; step <= 1200; step++) {
        cdd_c_error_t s_rc;
        g_cdd_step_fail = step;
        s_rc = mc_test_invoke_cli(cli_cst_transform_pipeline_main,
                                  sizeof(av_oom) / sizeof(av_oom[0]), av_oom);
        if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
          g_cdd_step_fail = 0;
          break;
        }
        g_cdd_step_fail = 0;
      }
      for (step = 1; step <= 400; step++) {
        cdd_c_error_t s_rc;
        int rem;
        g_cdd_alloc_fail = step;
        s_rc = mc_test_invoke_cli(cli_cst_transform_pipeline_main,
                                  sizeof(av_oom) / sizeof(av_oom[0]), av_oom);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        if (s_rc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }
  }
#endif

  /* Cleanup temporary files */
  remove("test_mc_cli_tmp/configure.ac");
  remove("test_mc_cli_tmp/.tarball-version");
  remove("test_mc_cli_tmp/config_h.in");
  remove("test_mc_cli_tmp/arg-nonnull.h");
  remove("test_mc_cli_tmp/substs.txt");
  remove("test_mc_cli_tmp/substs_nl.txt");
  remove("test_mc_cli_tmp/sample.in.h");
  remove("test_mc_cli_tmp/app.h");
  remove("test_mc_cli_tmp/up.H");
  remove("test_mc_cli_tmp/cxx_ad.h");
  remove("test_mc_cli_tmp/skip.cpp");
  remove("test_mc_cli_tmp/noext_c");
  remove("test_mc_cli_tmp/table.inc");
  remove("test_mc_cli_tmp/util.c");
  remove("test_mc_cli_tmp/main.c");
  remove("test_mc_cli_tmp/bad_subst1.txt");
  remove("test_mc_cli_tmp/bad_subst2.txt");
  remove("test_mc_cli_tmp/bad_ac.ac");
  rmdir(tmp_root);

  remove("test_mc_cli_out_tmp/config.h");
  remove("test_mc_cli_out_tmp/sample.h");
  remove("test_mc_cli_out_tmp/app.h");
  remove("test_mc_cli_out_tmp/up.H");
  remove("test_mc_cli_out_tmp/cxx_ad.h");
  remove("test_mc_cli_out_tmp/skip.cpp");
  remove("test_mc_cli_out_tmp/noext_c");
  remove("test_mc_cli_out_tmp/util.c");
  remove("test_mc_cli_out_tmp/main.c");
  remove("test_mc_cli_out_tmp/table.inc");
  remove("test_mc_cli_out_tmp/e.h");
  remove("test_mc_cli_out_tmp/e.c");
  remove("test_mc_cli_out_tmp/test_mc_cli_tmp/app.h");
  remove("test_mc_cli_out_tmp/test_mc_cli_tmp/up.H");
  remove("test_mc_cli_out_tmp/test_mc_cli_tmp/cxx_ad.h");
  remove("test_mc_cli_out_tmp/test_mc_cli_tmp/util.c");
  rmdir("test_mc_cli_out_tmp/test_mc_cli_tmp");
  rmdir(tmp_out);

  PASS();
}

/**
 * @brief Suite runner for multicall isolation, `main` normalization, and CLI
 * Gnulib/multicall integration tests.
 */
SUITE(transformer_multicall_suite) {
  RUN_TEST(test_multicall_main_normalization);
  RUN_TEST(test_multicall_symbol_collection_and_rewriting);
  RUN_TEST(test_multicall_and_gnulib_cli_integration);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_MULTICALL_H */
