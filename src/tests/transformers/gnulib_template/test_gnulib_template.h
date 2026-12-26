/**
 * @file test_gnulib_template.h
 * @brief Exhaustive unit, integration, and OOM branch-coverage tests for
 * `CDD_PASS_GNULIB` (`autoconf_config.c`, `gnulib_inh.c`, and `glibc_glh.c`).
 */
#ifndef TEST_GNULIB_TEMPLATE_H
#define TEST_GNULIB_TEMPLATE_H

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
 * @brief Concatenates an array of short C89 line literals into `buf`.
 *
 * @param[in] lines Array of NUL-terminated line strings.
 * @param[in] nlines Number of entries in `lines`.
 * @param[out] buf Destination character buffer.
 * @param[in] cap Capacity of `buf` in bytes.
 * @return CDD_C_SUCCESS or CDD_C_ERROR_INVALID_ARGUMENT on overflow.
 */
static cdd_c_error_t gnulib_test_join_lines(const char *const *lines,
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
 * @brief Tests `cdd_gnulib_extract_ac_init_text` and `cdd_gnulib_key_vals_free`
 * across all M4 `AC_INIT` arities, comments, `.tarball-version` overrides, and
 * OOM / fault-injection branches.
 *
 * @return Greatest test status.
 */
TEST test_gnulib_ac_init_extraction(void) {
  cdd_key_val_t *defs = NULL;
  size_t ndefs = 0u;
  cdd_c_error_t rc;

  /* NULL / invalid argument checks */
  rc = cdd_gnulib_key_vals_free(NULL, 0u);
  ASSERT_EQ(CDD_C_SUCCESS, rc);

  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_gnulib_extract_ac_init_text(NULL, NULL, &defs, &ndefs));
  ASSERT_EQ(
      CDD_C_ERROR_INVALID_ARGUMENT,
      cdd_gnulib_extract_ac_init_text("AC_INIT([x],[1])", NULL, NULL, &ndefs));
  ASSERT_EQ(
      CDD_C_ERROR_INVALID_ARGUMENT,
      cdd_gnulib_extract_ac_init_text("AC_INIT([x],[1])", NULL, &defs, NULL));
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
            cdd_gnulib_extract_ac_init_text("dnl AC_INIT([ignored],[1.0])\n"
                                            "# AC_INIT([also_ignored],[2.0])\n"
                                            "AC_INIT_OTHER([nope])\n"
                                            "MY_AC_INIT([nope])\n"
                                            "AC_INIT [no_paren]\n"
                                            "AC_INIT([unclosed\n",
                                            NULL, &defs, &ndefs));

  /* Standalone `.tarball-version` extraction (`ac_text == NULL`) */
  ASSERT_EQ(CDD_C_SUCCESS, cdd_gnulib_extract_ac_init_text(
                               NULL, "  \t 4.10 \t\r\nextra\n", &defs, &ndefs));
  ASSERT_EQ(2u, ndefs);
  ASSERT_STR_EQ("PACKAGE_VERSION", defs[0].key);
  ASSERT_STR_EQ("\"4.10\"", defs[0].value);
  ASSERT_STR_EQ("VERSION", defs[1].key);
  ASSERT_STR_EQ("\"4.10\"", defs[1].value);
  rc = cdd_gnulib_key_vals_free(defs, ndefs);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  defs = NULL;
  ndefs = 0u;

  /* GNU sed 3-arg `AC_INIT` with `m4_esyscmd` + `.tarball-version` override */
  {
    const char *sed_ac =
        "# Copyright Free Software Foundation\n"
        "dnl Process this file with autoconf\n"
        "AC_PREREQ([2.64])\n"
        "AC_INIT([GNU sed],\n"
        "  m4_esyscmd([build-aux/git-version-gen .tarball-version]),\n"
        "  [bug-sed@gnu.org])\n";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_gnulib_extract_ac_init_text(sed_ac, "4.10\n", &defs, &ndefs));
    ASSERT_EQ(8u, ndefs);
    ASSERT_STR_EQ("\"sed\"", defs[0].value);
    ASSERT_STR_EQ("\"GNU sed\"", defs[1].value);
    ASSERT_STR_EQ("\"sed\"", defs[2].value);
    ASSERT_STR_EQ("\"4.10\"", defs[3].value);
    ASSERT_STR_EQ("\"GNU sed 4.10\"", defs[4].value);
    ASSERT_STR_EQ("\"bug-sed@gnu.org\"", defs[5].value);
    ASSERT_STR_EQ("\"https://www.gnu.org/software/sed/\"", defs[6].value);
    ASSERT_STR_EQ("\"4.10\"", defs[7].value);
    rc = cdd_gnulib_key_vals_free(defs, ndefs);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    defs = NULL;
    ndefs = 0u;

    /* Same `m4_esyscmd` without `.tarball-version` -> empty version fallback */
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_gnulib_extract_ac_init_text(sed_ac, NULL, &defs, &ndefs));
    ASSERT_EQ(8u, ndefs);
    ASSERT_STR_EQ("\"\"", defs[3].value);
    ASSERT_STR_EQ("\"GNU sed\"", defs[4].value);
    rc = cdd_gnulib_key_vals_free(defs, ndefs);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    defs = NULL;
    ndefs = 0u;
  }

  /* 1-arg, non-GNU 3-arg, empty name, and 5-arg + extra 6th arg + escaping */
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_gnulib_extract_ac_init_text("AC_INIT( [Tool_One] \r\n )", NULL,
                                            &defs, &ndefs));
  ASSERT_STR_EQ("\"tool_one\"", defs[0].value);
  ASSERT_STR_EQ("\"\"", defs[6].value);
  rc = cdd_gnulib_key_vals_free(defs, ndefs);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  defs = NULL;

  ASSERT_EQ(CDD_C_SUCCESS, cdd_gnulib_extract_ac_init_text(
                               "AC_INIT([My Cool App!], [1.2.3], [b@x.org])",
                               NULL, &defs, &ndefs));
  ASSERT_STR_EQ("\"my-cool-app-\"", defs[2].value);
  ASSERT_STR_EQ("\"\"", defs[6].value);
  rc = cdd_gnulib_key_vals_free(defs, ndefs);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  defs = NULL;

  ASSERT_EQ(CDD_C_SUCCESS, cdd_gnulib_extract_ac_init_text(
                               "AC_INIT([], [9.9])", NULL, &defs, &ndefs));
  ASSERT_STR_EQ("\"9.9\"", defs[4].value);
  rc = cdd_gnulib_key_vals_free(defs, ndefs);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  defs = NULL;

  ASSERT_EQ(CDD_C_SUCCESS, cdd_gnulib_extract_ac_init_text(
                               "AC_INIT([gnu ], [])", NULL, &defs, &ndefs));
  ASSERT_STR_EQ("\"\"", defs[6].value);
  rc = cdd_gnulib_key_vals_free(defs, ndefs);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  defs = NULL;

  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_gnulib_extract_ac_init_text(
                "AC_INIT([A] [B], ([2.\"0\\1\"]), [bug], [ctar], "
                "[https://u.test/], [extra6], [extra7])",
                NULL, &defs, &ndefs));
  ASSERT_STR_EQ("\"[A] [B]\"", defs[1].value);
  ASSERT_STR_EQ("\"ctar\"", defs[2].value);
  ASSERT_STR_EQ("\"https://u.test/\"", defs[6].value);
  /* Test freeing entry with NULL key/value slots */
  C_CDD_FREE((void *)(uintptr_t)defs[0].key);
  defs[0].key = NULL;
  C_CDD_FREE((void *)(uintptr_t)defs[0].value);
  defs[0].value = NULL;
  rc = cdd_gnulib_key_vals_free(defs, ndefs);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  defs = NULL;

  /* Edge-case M4 whitespace, stray brackets, nested comma, GNU prefixes, empty
     4th/5th args, digits in tarname, and EOF comments */
  ASSERT_NEQ(CDD_C_SUCCESS,
             cdd_gnulib_extract_ac_init_text("# eof_cmt", NULL, &defs, &ndefs));
  ASSERT_NEQ(CDD_C_SUCCESS, cdd_gnulib_extract_ac_init_text(
                                " x_dnl dnl_id\n dnl", NULL, &defs, &ndefs));
  ASSERT_NEQ(CDD_C_SUCCESS,
             cdd_gnulib_extract_ac_init_text(" dnl eof", NULL, &defs, &ndefs));
  ASSERT_NEQ(CDD_C_SUCCESS,
             cdd_gnulib_extract_ac_init_text("AC_INIT", NULL, &defs, &ndefs));

  ASSERT_EQ(CDD_C_SUCCESS, cdd_gnulib_extract_ac_init_text(
                               "AC_INIT\t(  , [\t\r1.0\t], [], [], [])", "\r\n",
                               &defs, &ndefs));
  rc = cdd_gnulib_key_vals_free(defs, ndefs);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  defs = NULL;

  {
    static const char *const k_ac_edges[] = {
        "AC_INIT([a]b, (c, d]), [e], [])", "AC_INIT([Gnu App9], [1])",
        "AC_INIT([GNX], [1])", "AC_INIT([GXX], [1])", "AC_INIT([GNUx], [1])"};
    size_t ei;
    for (ei = 0u; ei < sizeof(k_ac_edges) / sizeof(k_ac_edges[0]); ei++) {
      ASSERT_EQ(CDD_C_SUCCESS, cdd_gnulib_extract_ac_init_text(
                                   k_ac_edges[ei], NULL, &defs, &ndefs));
      rc = cdd_gnulib_key_vals_free(defs, ndefs);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      defs = NULL;
    }
  }

  /* Long >128-char buffer clamping safety (both 5-arg and 1-arg tarname) */
  {
    char big_ac[2048];
    char big_1arg[256];
    char big_ver[200];
    memset(big_ver, '7', 160u);
    big_ver[160] = '\0';
    CDD_STRCPY(big_1arg, sizeof(big_1arg), "AC_INIT([");
    CDD_STRCAT(big_1arg, sizeof(big_1arg), big_ver);
    CDD_STRCAT(big_1arg, sizeof(big_1arg), "])");
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_gnulib_extract_ac_init_text(big_1arg, NULL, &defs, &ndefs));
    rc = cdd_gnulib_key_vals_free(defs, ndefs);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    defs = NULL;
    CDD_STRCPY(big_ac, sizeof(big_ac), "AC_INIT([");
    CDD_STRCAT(big_ac, sizeof(big_ac), big_ver);
    CDD_STRCAT(big_ac, sizeof(big_ac), "], [");
    CDD_STRCAT(big_ac, sizeof(big_ac), big_ver);
    CDD_STRCAT(big_ac, sizeof(big_ac), "], [");
    CDD_STRCAT(big_ac, sizeof(big_ac), big_ver);
    CDD_STRCAT(big_ac, sizeof(big_ac), big_ver);
    CDD_STRCAT(big_ac, sizeof(big_ac), "], [");
    CDD_STRCAT(big_ac, sizeof(big_ac), big_ver);
    CDD_STRCAT(big_ac, sizeof(big_ac), "], [");
    CDD_STRCAT(big_ac, sizeof(big_ac), big_ver);
    CDD_STRCAT(big_ac, sizeof(big_ac), big_ver);
    CDD_STRCAT(big_ac, sizeof(big_ac), "])");
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_gnulib_extract_ac_init_text(big_ac, big_ver, &defs, &ndefs));
    rc = cdd_gnulib_key_vals_free(defs, ndefs);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    defs = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_gnulib_extract_ac_init_text(big_ac, NULL, &defs, &ndefs));
    rc = cdd_gnulib_key_vals_free(defs, ndefs);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    defs = NULL;
  }

#ifdef CDD_BUILD_TESTS
  {
    int step;
    for (step = 1; step <= 80; step++) {
      cdd_c_error_t s_rc;
      CDD_STEP_FAIL_BEGIN(step);
      s_rc = cdd_gnulib_extract_ac_init_text(
          "dnl c\n# c\nAC_INIT([GNU \"s\\d\"], [4.10], [b], [t], [u])", NULL,
          &defs, &ndefs);
      if (s_rc == CDD_C_SUCCESS) {
        rc = cdd_gnulib_key_vals_free(defs, ndefs);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        defs = NULL;
        if (g_cdd_step_fail > 0) {
          CDD_STEP_FAIL_BEGIN(0);
          break;
        }
      }
      CDD_STEP_FAIL_BEGIN(0);
    }
    for (step = 1; step <= 40; step++) {
      cdd_c_error_t s_rc;
      int rem;
      g_cdd_alloc_fail = step;
      s_rc = cdd_gnulib_extract_ac_init_text("AC_INIT([GNU \"s\\d\"], [4.10])",
                                             "4.10", &defs, &ndefs);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      if (s_rc == CDD_C_SUCCESS) {
        rc = cdd_gnulib_key_vals_free(defs, ndefs);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        defs = NULL;
        if (rem > 0)
          break;
      }
    }
    for (step = 1; step <= 15; step++) {
      cdd_c_error_t s_rc;
      int rem;
      g_cdd_alloc_fail = step;
      s_rc = cdd_gnulib_extract_ac_init_text(NULL, "4.10", &defs, &ndefs);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      if (s_rc == CDD_C_SUCCESS) {
        rc = cdd_gnulib_key_vals_free(defs, ndefs);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        defs = NULL;
        if (rem > 0)
          break;
      }
    }
  }
#endif
  PASS();
}

/**
 * @brief Tests Autoconf `config_h.in`, Gnulib `.in.h` (all 14 GNU `sed 4.10`
 * template patterns + snippet splicing + `#if` feature folding +
 * `#include_next` elision/lowering), and Glibc `.gl.h` (`dynarray`,
 * `scratch_buffer`) lowering including OOM and step-fail branch sweeps.
 *
 * @return Greatest test status.
 */
TEST test_gnulib_templates_and_glibc_passes(void) {
  cdd_cst_tree_t *tree = NULL;
  char *out = NULL;
  cdd_transform_config_t cfg;
  cdd_c_error_t rc;

  /* 1. Invalid / NULL tree & NULL config */
  ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_gnulib(NULL, NULL));
  {
    cdd_cst_tree_t dummy_tree;
    memset(&dummy_tree, 0, sizeof(dummy_tree));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT,
              cdd_transform_gnulib(&dummy_tree, NULL));
  }
  ASSERT_EQ(CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("int x;\n"), &tree));
  ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, NULL));
  rc = cdd_cst_tree_free(tree);
  ASSERT_EQ(CDD_C_SUCCESS, rc);
  tree = NULL;

  /* 2. Autoconf `config_h.in` lowering + guard + prepend/append + idempotence
   */
  {
    static const cdd_key_val_t k_ac_defs[] = {
        {NULL, "1"},       {"HAVE_STDIO_H", "0"}, {"HAVE_STDIO_H", "1"},
        {"EMPTY_DEF", ""}, {"DEFAULT_ONE", NULL}, {"PACKAGE", "\"sed\""}};
    static const char *const k_ac_undefs[] = {NULL, "EXPLICIT_UNDEF"};
    static const char *const k_prep[] = {NULL, "", "<stddef.h>",
                                         "\"custom_pre.h\""};
    static const char *const k_app[] = {NULL, "", "auto-win-msvc-configure.h"};
    const char *cfg_in = "/* config_h.in header */\n"
                         "#undef HAVE_STDIO_H\n"
                         "#undef\tEMPTY_DEF /* trailing comment */\n"
                         "#undef DEFAULT_ONE\n"
                         "#undef PACKAGE\n"
                         "#undef EXPLICIT_UNDEF\n"
                         "#undef UNRESOLVED_SLOT\n"
                         "#undefine NOT_UNDEF\n"
                         "#undef   \n"
                         "#undef 123\n"
                         "#  def\n"
                         "#defined_not_dir\n"
                         "#define PACKAGE(x) (x)\n"
                         "#define\tDEFAULT_ONE\n"
                         "#define EMPTY_DEF 1\t/* trailing comment */\n"
                         "#define HAVE_STDIO_H 0/*compact*/\n"
                         "#define EXPLICIT_UNDEF 1 /* sp */\n"
                         "#define KEPT_MACRO 42\n";

    memset(&cfg, 0, sizeof(cfg));
    cfg.is_autoconf_config_h = 1;
    cfg.autoconf_defines = k_ac_defs;
    cfg.num_autoconf_defines = sizeof(k_ac_defs) / sizeof(k_ac_defs[0]);
    cfg.autoconf_undefs = k_ac_undefs;
    cfg.num_autoconf_undefs = sizeof(k_ac_undefs) / sizeof(k_ac_undefs[0]);
    cfg.config_guard = "SED_CONFIG_H_GUARD";
    cfg.prepend_includes = k_prep;
    cfg.num_prepend_includes = sizeof(k_prep) / sizeof(k_prep[0]);
    cfg.append_includes = k_app;
    cfg.num_append_includes = sizeof(k_app) / sizeof(k_app[0]);

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(cfg_in), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &cfg));
    /* Re-run to verify 100% idempotence of config_guard & includes */
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "#ifndef SED_CONFIG_H_GUARD") != NULL);
    ASSERT(strstr(out, "#define SED_CONFIG_H_GUARD 1") != NULL);
    ASSERT(strstr(out, "#include <stddef.h>") != NULL);
    ASSERT(strstr(out, "#include \"custom_pre.h\"") != NULL);
    ASSERT(strstr(out, "#define HAVE_STDIO_H 1") != NULL);
    ASSERT(strstr(out, "#define EMPTY_DEF /* trailing comment */") != NULL);
    ASSERT(strstr(out, "#define DEFAULT_ONE 1") != NULL);
    ASSERT(strstr(out, "#define PACKAGE \"sed\"") != NULL);
    ASSERT(strstr(out, "/* #undef EXPLICIT_UNDEF */") != NULL);
    ASSERT(strstr(out, "/* #undef UNRESOLVED_SLOT */") != NULL);
    ASSERT(strstr(out, "#include <auto-win-msvc-configure.h>") != NULL);
    ASSERT(strstr(out, "#endif /* SED_CONFIG_H_GUARD */") != NULL);
    free(out);
    out = NULL;
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;

    /* Guard without append_includes + empty `config_guard` + undefs-only */
    cfg.num_append_includes = 0u;
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(az_span_create_from_str("#undef PACKAGE\n"), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &cfg));
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;

    memset(&cfg, 0, sizeof(cfg));
    cfg.config_guard = "";
    cfg.autoconf_undefs = k_ac_undefs;
    cfg.num_autoconf_undefs = sizeof(k_ac_undefs) / sizeof(k_ac_undefs[0]);
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "#undef EXPLICIT_UNDEF\n#undef OTH\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &cfg));
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;
  }

  /* 3. Gnulib `.in.h` snippet splicing, `@VAR@` substitution, `#include_next`
     elision & active MSVC/Watcom/POSIX lowering, and `obstack.in.h` folding */
  {
    const char *snip_dir = "test_gnulib_snips_tmp";
    const char *inc1_dir = "test_gnulib_inc1_tmp";
    const char *inc2_dir = "test_gnulib_inc2_tmp";
    const char *inc_dirs[2];
    static const cdd_key_val_t k_substs[] = {
        {NULL, "0"},
        {"@GUARD_PREFIX@", "GL"},
        {"REPLACE_MBRTOC32", "1"},
        {"NULL_VAL_SUBST", NULL},
        {"INCLUDE_NEXT", "include_next"},
        {"INCLUDE_NEXT_AS_FIRST_DIRECTIVE", "include_next"},
        {"NEXT_STDIO_H", "<stdio.h>"},
        {"NEXT_LIMITS_H", "<limits.h>"},
        {"NEXT_STDLIB_H", "<stdlib.h>"},
        {"NEXT_UNISTD_H", "<unistd.h>"},
        {"NEXT_BARE", "MACRO_HDR"},
        {"NEXT_EMPTY_BRK", "<>"}};
    static const cdd_key_val_t k_feat_defs[] = {
        {NULL, "1"},
        {"__GL_GNULIB_HEADER", "1"},
        {"__GL_REPLACE_OBSTACK__", "1"}};
    static const char *const k_feat_undefs[] = {NULL, "__GL_SMALL_PTRDIFF_T__"};

    rc = makedirs(snip_dir);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    rc = makedirs(inc1_dir);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    rc = makedirs(inc2_dir);
    ASSERT_EQ(CDD_C_SUCCESS, rc);

    ASSERT_EQ(CDD_C_SUCCESS,
              fs_write_to_file("test_gnulib_snips_tmp/c++defs.h",
                               "#define _GL_FUNCDECL_RPL(f) f\n"));
    ASSERT_EQ(CDD_C_SUCCESS,
              fs_write_to_file("test_gnulib_snips_tmp/arg-nonnull.h",
                               "#define _GL_ARG_NONNULL(p)\n"));
    ASSERT_EQ(CDD_C_SUCCESS,
              fs_write_to_file("test_gnulib_snips_tmp/warn-on-use.h",
                               "#define _GL_WARN_ON_USE(f, m)\n"));
    ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("test_gnulib_inc1_tmp/stdlib.h",
                                              "/* stdlib 1 */\n"));
    ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("test_gnulib_inc2_tmp/stdlib.h",
                                              "/* stdlib 2 */\n"));
    ASSERT_EQ(CDD_C_SUCCESS, fs_write_to_file("test_gnulib_inc1_tmp/unistd.h",
                                              "/* unistd 1 */\n"));

    inc_dirs[0] = inc1_dir;
    inc_dirs[1] = inc2_dir;

    {
      static const char *const k_inh_lines[] = {
          "/* bug-sed@gnu.org */\n",
          "// line comment @NOT_A_VAR@\n",
          "#ifndef _@GUARD_PREFIX@_UCHAR_H /* @NOT_IN_CMT@ */\n",
          "#define _@GUARD_PREFIX@_UCHAR_H // @NOT_IN_LCMT@\n",
          "@PRAGMA_SYSTEM_HEADER@\n",
          "@PRAGMA_COLUMNS@\n",
          "@ASM_SYMBOL_PREFIX@\n",
          "@NULL_VAL_SUBST@\n",
          "#if @HAVE_UCHAR_H@\n",
          "# @INCLUDE_NEXT@ @NEXT_UCHAR_H@\n",
          "#elif ( 0 )\n",
          "# @INCLUDE_NEXT@ @NEXT_STDIO_H@\n",
          "#elif (0) || (0)\n",
          "# @INCLUDE_NEXT@ @NEXT_STDIO_H@\n",
          "#elif !1\n",
          "# @INCLUDE_NEXT@ @NEXT_STDIO_H@\n",
          "#elif 0 && defined(FOO)\n",
          "# @INCLUDE_NEXT@ @NEXT_STDIO_H@\n",
          "#elif 0 || 0\n",
          "# @INCLUDE_NEXT@ @NEXT_STDIO_H@\n",
          "#elif 0 && 1 || 1\n",
          "# @INCLUDE_NEXT@ @NEXT_STDIO_H@   \n",
          "#else\n",
          "# @INCLUDE_NEXT@ @NEXT_STDIO_H@\n",
          "#endif\n",
          "#if 1\n",
          "# @INCLUDE_NEXT_AS_FIRST_DIRECTIVE@ @NEXT_LIMITS_H@\n",
          "# @INCLUDE_NEXT@ @NEXT_STDLIB_H@\n",
          "# @INCLUDE_NEXT@ @NEXT_UNISTD_H@\n",
          "# @INCLUDE_NEXT@ @NEXT_BARE@\n",
          "# @INCLUDE_NEXT@ @NEXT_EMPTY_BRK@\n",
          "#else\n",
          "# @INCLUDE_NEXT@ @NEXT_STDIO_H@\n",
          "#endif\n",
          "/* The definitions of _GL_FUNCDECL_RPL etc. are copied here.  */\n",
          "/* The definitions of _GL_FUNCDECL_RPL etc. are copied here.  */\n",
          "/* The definition of _GL_ARG_NONNULL is copied here.  */\n",
          "#if defined _LIBC || defined __GL_GNULIB_HEADER /* cmt */\n",
          "#ifdef __GL_REPLACE_OBSTACK__\n",
          "#endif\n",
          "#ifndef __GL_SMALL_PTRDIFF_T__\n",
          "#endif\n",
          "#if defined(__GL_SMALL_PTRDIFF_T__) // lcmt\n",
          "#elif defined (__GL_REPLACE_OBSTACK__)\n",
          "#elif defined (__GL_UNCLOSED\n",
          "#endif\n",
          "#endif\n",
          "#undef __INT_TO_PTR\n",
          "const char *email = \"a@FOO@b\";\n",
          "extern @GNULIB_UNICASE_DLL_VARIABLE@ int uni_fn(void);\n",
          "int flag_val = @REPLACE_MBRTOC32@ + @GNULIB_MBRTOC32@;\n",
          "/* The definition of _GL_WARN_ON_USE is copied here.  */"};
      char inh_src[2400];

      ASSERT_EQ(CDD_C_SUCCESS,
                gnulib_test_join_lines(
                    k_inh_lines, sizeof(k_inh_lines) / sizeof(k_inh_lines[0]),
                    inh_src, sizeof(inh_src)));

      memset(&cfg, 0, sizeof(cfg));
      cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      cfg.include_dirs = inc_dirs;
      cfg.num_include_dirs = 2u;
      cfg.at_substs = k_substs;
      cfg.num_at_substs = sizeof(k_substs) / sizeof(k_substs[0]);
      cfg.gnulib_default_zero = 1;
      cfg.gnulib_snippet_dir = snip_dir;
      cfg.autoconf_defines = k_feat_defs;
      cfg.num_autoconf_defines = sizeof(k_feat_defs) / sizeof(k_feat_defs[0]);
      cfg.autoconf_undefs = k_feat_undefs;
      cfg.num_autoconf_undefs =
          sizeof(k_feat_undefs) / sizeof(k_feat_undefs[0]);

      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(inh_src), &tree));
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_transform_pipeline(
                    tree, (unsigned int)(CDD_PASS_GNULIB | CDD_PASS_C_LOWERING),
                    &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "#ifndef _GL_UCHAR_H") != NULL);
      ASSERT(strstr(out, "#include <../ucrt/stdio.h>") != NULL);
      ASSERT(strstr(out, "#include <../include/limits.h>") != NULL);
      ASSERT(strstr(out, "test_gnulib_inc2_tmp/stdlib.h") != NULL);
      ASSERT(strstr(out, "test_gnulib_inc1_tmp/unistd.h") != NULL);
      ASSERT(strstr(out, "#define _GL_FUNCDECL_RPL(f) f") != NULL);
      ASSERT(strstr(out, "#define _GL_ARG_NONNULL(p)") != NULL);
      ASSERT(strstr(out, "#define _GL_WARN_ON_USE(f, m)") != NULL);
      ASSERT(strstr(out, "#if defined _LIBC || 1") != NULL);
      ASSERT(strstr(out, "#undef __INT_TO_PTR") != NULL);
      ASSERT(strstr(out, "extern  int uni_fn(void);") != NULL);
      ASSERT(strstr(out, "int flag_val = 1 + 0;") != NULL);
      free(out);
      out = NULL;
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;

      /* Active `#include` fallback (`INCLUDE_NEXT=include`) on MSVC + no
         `subst_mode` `@NO_CLOSE` pass-through + `base_tokens == NULL` */
      {
        static const cdd_key_val_t k_inc_plain[] = {
            {"INCLUDE_NEXT", "include"}};
        cdd_transform_config_t sub_cfg;
        memset(&sub_cfg, 0, sizeof(sub_cfg));
        sub_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
        sub_cfg.at_substs = k_inc_plain;
        sub_cfg.num_at_substs = 1u;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str("# @INCLUDE_NEXT@ <stdio.h>\n"),
                      &tree));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &sub_cfg));
        ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
        ASSERT(strstr(out, "#include <stdio.h>") != NULL);
        free(out);
        out = NULL;
        rc = cdd_cst_tree_free(tree);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        tree = NULL;

        memset(&sub_cfg, 0, sizeof(sub_cfg));
        sub_cfg.autoconf_defines = k_feat_defs;
        sub_cfg.num_autoconf_defines = 3u;
        sub_cfg.autoconf_undefs = k_feat_undefs;
        sub_cfg.num_autoconf_undefs = 2u;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(
                az_span_create_from_str(
                    "/* Non-marker block comment over forty chars long! */\n"
                    "# @INCLUDE_NEXT@ <stdio.h>\n"
                    "#ifdef\n#endif\n"
                    "#ifdef __GL_SMALL_PTRDIFF_T__\n#endif\n"
                    "#ifndef __GL_REPLACE_OBSTACK__\n#endif\n"
                    "#ifdef UNCONFIGURED_FEAT_M\n#endif\n"
                    "#if 1 / 2 + 'a' /* a * b */ && defined(UNCFG_M) && "
                    "defined\n"
                    "#elif ( 1\t)\t/* c */\n"
                    "#elif ((1) + (0))\n"
                    "#elif 0 && (1 || 0)\n"
                    "#elif 0 || 1\n"
                    "#endif\n"
                    "#define UNCL_CMT /* unclosed\n"),
                &tree));
        sub_cfg.gnulib_snippet_dir = snip_dir;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &sub_cfg));
        rc = cdd_cst_tree_free(tree);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        tree = NULL;

        /* Additional `@VAR@` key spellings, quoted/unclosed/long
           `#include_next`, single-hit non-`unistd.h`, and non-adjacent `@`
           token trivia */
        {
          static const cdd_key_val_t k_edge_sub[] = {
              {"X", "1"},
              {"@UNCL_KEY", "2"},
              {"INCLUDE_NEXT", "include_next"},
              {"NEXT_Q", "\"stdio.h\""},
              {"NEXT_UNCL", "<unclosed_hdr"},
              {"NEXT_EMPTY_W", "   \t\r"}};
          char long_inc[260];
          size_t li;
          CDD_STRCPY(long_inc, sizeof(long_inc), "# @INCLUDE_NEXT@ <");
          for (li = strlen(long_inc); li < 230u; li++) {
            long_inc[li] = 'h';
          }
          long_inc[230] = '.';
          long_inc[231] = 'h';
          long_inc[232] = '>';
          long_inc[233] = '\n';
          long_inc[234] = '\0';

          ASSERT_EQ(CDD_C_SUCCESS,
                    fs_write_to_file("test_gnulib_inc1_tmp/stdio.h",
                                     "/* single hit non-unistd */\n"));
          memset(&sub_cfg, 0, sizeof(sub_cfg));
          sub_cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
          sub_cfg.include_dirs = inc_dirs;
          sub_cfg.num_include_dirs = 2u;
          sub_cfg.at_substs = k_edge_sub;
          sub_cfg.num_at_substs = sizeof(k_edge_sub) / sizeof(k_edge_sub[0]);
          sub_cfg.gnulib_default_zero = 1;
          sub_cfg.unmatched_at_gnulib_default = "0";

          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(az_span_create_from_str(long_inc), &tree));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &sub_cfg));
          rc = cdd_cst_tree_free(tree);
          ASSERT_EQ(CDD_C_SUCCESS, rc);
          tree = NULL;

          ASSERT_EQ(CDD_C_SUCCESS,
                    cdd_cst_parse(
                        az_span_create_from_str(
                            "# @INCLUDE_NEXT@ @NEXT_Q@\n"
                            "# @INCLUDE_NEXT@ @NEXT_UNCL@\n"
                            "# @INCLUDE_NEXT@ @NEXT_EMPTY_W@\n"
                            "#define SLICE_EDGES 'c' /* a * b */ 1 / 2 @1 @\n"
                            "#define SLICE_UNCL /* uncl\n"
                            "int t0 = @HAVE_Z@;\n"
                            "int t1 = @ X @ + @/*c*/X@ + @X/*c*/@ + @X @ + @1@ "
                            "+ @\n"),
                        &tree));
          ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &sub_cfg));
          rc = cdd_cst_tree_free(tree);
          ASSERT_EQ(CDD_C_SUCCESS, rc);
          tree = NULL;
          remove("test_gnulib_inc1_tmp/stdio.h");
        }

        /* Clean node-only tree (`tree->base_tokens == NULL`) with & without
           `config_guard` */
        tree = (cdd_cst_tree_t *)C_CDD_CALLOC(1u, sizeof(cdd_cst_tree_t));
        ASSERT(tree != NULL);
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_alloc_node(CDD_CST_TRANSLATION_UNIT, &tree->root));
        sub_cfg.config_guard = NULL;
        sub_cfg.gnulib_default_zero = 1;
        sub_cfg.glibc_to_gnulib = 1;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &sub_cfg));
        sub_cfg.config_guard = "NO_BASE_TOKS_G";
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &sub_cfg));
        rc = cdd_cst_tree_free(tree);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        tree = NULL;

        /* Wiped 0-length token skip in `gnulib_inh.c` and `glibc_glh.c` */
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("int a;\nint b;\n"), &tree));
        tree->base_tokens->tokens[0].length = 0u;
        sub_cfg.config_guard = NULL;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &sub_cfg));
        rc = cdd_cst_tree_free(tree);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        tree = NULL;

        memset(&sub_cfg, 0, sizeof(sub_cfg));
        sub_cfg.glibc_to_gnulib = 1;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str("int a;\nint b;\n"), &tree));
        tree->base_tokens->tokens[0].length = 0u;
        ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &sub_cfg));
        rc = cdd_cst_tree_free(tree);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        tree = NULL;
      }

      /* Active `#include_next` on `ISO_C11` preserves `#include_next` */
      cfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(
                                  "# @INCLUDE_NEXT@ @NEXT_STDIO_H@\n"),
                              &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &cfg));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
      ASSERT(strstr(out, "#include_next <stdio.h>") != NULL);
      free(out);
      out = NULL;
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }

    /* `unmatched_at_gnulib_default` with & without `gnulib_default_zero` */
    memset(&cfg, 0, sizeof(cfg));
    cfg.unmatched_at_gnulib_default = "0";
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(
                                "extern @CUSTOM_DLL_VARIABLE@ int v = "
                                "@MY_VERY_LONG_CUSTOM_AT_VAR@ + @SHORT_AT@;\n"),
                            &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "int v = 0 + 0;") != NULL);
    free(out);
    out = NULL;
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;

    {
      const char *inh_edges =
          "#define SL_CONT @GNULIB_X@ // cmt\\\n+ 1\n"
          "#define UNCL_SP @NO_CL + 1\n"
          "# @INCLUDE_NEXT@ <stdio.h>\n"
          "#if\n#endif\n"
          "#if ( )\n#endif\n"
          "#if X\n#endif\n"
          "#if XY\n#endif\n"
          "#if 0x10\n#endif\n"
          "#if 0   x\n#endif\n"
          "#if 0 + 10\n#endif\n"
          "#if 0 && 1\n#endif\n"
          "#if 0 || 10\n#endif\n"
          "#elif 0\n#else\n#endif\n"
          "#if 1\n#else\n#endif\n"
          "#if 0\n#if 1\n#else\n#endif\n#endif\n"
          "int v = @T_NEW@; int at_e = @foo; at_e += @bar != 0;\n";
      cfg.gnulib_default_zero = 1;
      cfg.gnulib_snippet_dir = "";
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(inh_edges), &tree));
    }
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &cfg));
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;

    /* Feature-macro folding without `@VAR@` subst mode (`subst_mode == 0`) */
    {
      static const cdd_key_val_t k_fold_only[] = {{"HAVE_FO", "1"}};
      memset(&cfg, 0, sizeof(cfg));
      cfg.autoconf_defines = k_fold_only;
      cfg.num_autoconf_defines = 1u;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(
                    az_span_create_from_str("#if 1 /* unclosed\n#endif\n"
                                            "#if 1 // cmt\\\n&& 1\n#endif\n"
                                            "#if defined(HAVE_FO +)\n#endif\n"
                                            "int c_tok_no_subst = 1;\n"),
                    &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &cfg));
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }

    /* Unresolved `@UNKNOWN@` errors in `#` directive, `# @INCLUDE_NEXT@`, and C
       tokens, plus non-identifier `@123@` pass-through */
    memset(&cfg, 0, sizeof(cfg));
    cfg.gnulib_default_zero = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(
                  az_span_create_from_str("#if @BOGUS_PLACEHOLDER@\n#endif\n"),
                  &tree));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_gnulib(tree, &cfg));
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;

    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str("int x = @BOGUS_C_TOK@;\n"),
                            &tree));
    ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_gnulib(tree, &cfg));
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;

    {
      static const cdd_key_val_t k_only_one[] = {{"FOO", "1"}};
      memset(&cfg, 0, sizeof(cfg));
      cfg.at_substs = k_only_one;
      cfg.num_at_substs = 1u;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str("# @INCLUDE_NEXT@ <stdio.h>\n"),
                        &tree));
      ASSERT_EQ(CDD_C_ERROR_INVALID_ARGUMENT, cdd_transform_gnulib(tree, &cfg));
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }

    /* Missing snippet directory file -> IO/read error */
    memset(&cfg, 0, sizeof(cfg));
    cfg.gnulib_snippet_dir = "nonexistent_gnulib_snip_dir_xyz";
    ASSERT_EQ(
        CDD_C_SUCCESS,
        cdd_cst_parse(
            az_span_create_from_str(
                "/* The definition of _GL_ARG_NONNULL is copied here.  */\n"),
            &tree));
    ASSERT_NEQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &cfg));
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;

    remove("test_gnulib_snips_tmp/c++defs.h");
    remove("test_gnulib_snips_tmp/arg-nonnull.h");
    remove("test_gnulib_snips_tmp/warn-on-use.h");
    rmdir(snip_dir);
    remove("test_gnulib_inc1_tmp/stdlib.h");
    remove("test_gnulib_inc1_tmp/unistd.h");
    remove("test_gnulib_inc2_tmp/stdlib.h");
    rmdir(inc1_dir);
    rmdir(inc2_dir);
  }

  /* 4. Glibc `.gl.h` lowering (`dynarray.h`, `dynarray-skeleton.c`,
     `scratch_buffer.h`) */
  {
    static const char *const k_glibc_lines[] = {
        "#include <malloc/dynarray.h>\n",
        "#include \"malloc/scratch_buffer.h\"\n",
        "#include <malloc/dynarray-skeleton.c>\n",
        "#include <sys/seventeen_chr>\n",
        "#include <stdio.h>\n",
        ("#define SCRATCH_M(x) /* a * b */ (1 / 2) + __glibc_likely(x) // "
         "l\\\n+ 0\n"),
        "#define UNCL_PM(x\n",
        "#define UNCL_BM /* unclosed\n",
        "#define STR_KEEP \"__always_inline\" 'a'\n",
        "#define OBJ_M __attribute_pure__\n",
        "bool __libc_dynarray_resize(void *, size_t);\n",
        "libc_hidden_proto (__libc_dynarray_resize)\n",
        "libc_hidden_def (__libc_dynarray_resize);\n",
        ("__always_inline __attribute_maybe_unused__ "
         "__attribute_nonnull__((1))\n"),
        ("__attribute_warn_unused_result__ __attribute_const__ "
         "__attribute_malloc__\n"),
        "__attribute_deprecated__ __attribute_format_arg__((1))\n",
        "__attribute_alloc_size__((1))\n",
        "static int gl_helper(const char *p) {\n",
        "  if (__glibc_unlikely(p == 0)) return 0;\n",
        "  return __glibc_likely(1);\n",
        "}\n",
        "libc_hidden_weak(gl_helper)"};
    char glibc_src[1500];

    ASSERT_EQ(
        CDD_C_SUCCESS,
        gnulib_test_join_lines(k_glibc_lines,
                               sizeof(k_glibc_lines) / sizeof(k_glibc_lines[0]),
                               glibc_src, sizeof(glibc_src)));

    memset(&cfg, 0, sizeof(cfg));
    cfg.glibc_to_gnulib = 1;
    ASSERT_EQ(CDD_C_SUCCESS,
              cdd_cst_parse(az_span_create_from_str(glibc_src), &tree));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &cfg));
    ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_emit(tree, &out));
    ASSERT(strstr(out, "<malloc/dynarray.gl.h>") != NULL);
    ASSERT(strstr(out, "\"malloc/scratch_buffer.gl.h\"") != NULL);
    ASSERT(strstr(out, "<malloc/dynarray-skeleton.gl.h>") != NULL);
    ASSERT(strstr(out, "libc_hidden_proto") == NULL);
    ASSERT(strstr(out, "libc_hidden_def") == NULL);
    ASSERT(strstr(out, "inline _GL_ATTRIBUTE_ALWAYS_INLINE") != NULL);
    ASSERT(strstr(out, "_GL_ATTRIBUTE_MAYBE_UNUSED") != NULL);
    ASSERT(strstr(out, "_GL_ATTRIBUTE_NONNULL") != NULL);
    ASSERT(strstr(out, "_GL_ATTRIBUTE_NODISCARD") != NULL);
    ASSERT(strstr(out, "_GL_LIKELY") != NULL);
    ASSERT(strstr(out, "_GL_UNLIKELY") != NULL);
    free(out);
    out = NULL;
    rc = cdd_cst_tree_free(tree);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    tree = NULL;

    /* EOF / unclosed `libc_hidden_proto` & unmatched `}` token-stream edges */
    {
      size_t saved_sz;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                                 "libc_hidden_proto(uncl);\n"),
                                             &tree));
      saved_sz = tree->base_tokens->size;
      tree->base_tokens->size = 1u;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &cfg));
      tree->base_tokens->size = 3u;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &cfg));
      tree->base_tokens->tokens[0].kind = CDD_TOKEN_RBRACE;
      tree->base_tokens->size = 1u;
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &cfg));
      tree->base_tokens->size = saved_sz;
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;

      ASSERT_EQ(CDD_C_SUCCESS, cdd_cst_parse(az_span_create_from_str(
                                                 "int libc_hidden_proto;\n"),
                                             &tree));
      ASSERT_EQ(CDD_C_SUCCESS, cdd_transform_gnulib(tree, &cfg));
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
    }
  }

#ifdef CDD_BUILD_TESTS
  /* 5. Exhaustive `g_cdd_step_fail`, `g_cdd_strdup_fail`, and
     `g_cdd_alloc_fail` fault-injection sweeps across each of the 3 engines of
     `cdd_transform_gnulib` */
  {
    static const cdd_key_val_t k_defs_f[] = {{"HAVE_X", "1"}, {"EMPTY_V", ""}};
    static const char *const k_undefs_f[] = {"NO_X"};
    static const char *const k_inc_f[] = {"<stdio.h>", "bare_hdr.h"};
    static const cdd_key_val_t k_sub_f[] = {{"INCLUDE_NEXT", "include_next"},
                                            {"NEXT_H", "<limits.h>"}};
    const char *full_gnulib_src =
        "#ifndef _@GUARD_PREFIX@_T_H\n"
        "#undef HAVE_X /* c */\n"
        "#undef EMPTY_V\n"
        "#undef NO_X\n"
        "# @INCLUDE_NEXT@ @NEXT_H@\n"
        "#if @HAVE_FOO@\n"
        "# @INCLUDE_NEXT@ @NEXT_FOO@\n"
        "#endif\n"
        "#include <malloc/dynarray.h>\n"
        "#define M(a) /* c */ __glibc_likely(a) + \"s\"[0] // l\n"
        "libc_hidden_proto(fn)\n"
        "libc_hidden_def(fn);\n"
        "__always_inline int fn(void) { return @GNULIB_X@; }\n"
        "#endif\n";
    const char *snip_oom_dir = "test_gnulib_oom_snips";
    int step;

    rc = makedirs(snip_oom_dir);
    ASSERT_EQ(CDD_C_SUCCESS, rc);
    ASSERT_EQ(CDD_C_SUCCESS,
              fs_write_to_file("test_gnulib_oom_snips/arg-nonnull.h",
                               "#define _GL_ARG_NONNULL(p)\n"));

    memset(&cfg, 0, sizeof(cfg));
    cfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
    cfg.autoconf_defines = k_defs_f;
    cfg.num_autoconf_defines = 2u;
    cfg.autoconf_undefs = k_undefs_f;
    cfg.num_autoconf_undefs = 1u;
    cfg.config_guard = "OUTER_G_H";
    cfg.prepend_includes = k_inc_f;
    cfg.num_prepend_includes = 2u;
    cfg.append_includes = k_inc_f;
    cfg.num_append_includes = 2u;
    cfg.at_substs = k_sub_f;
    cfg.num_at_substs = 2u;
    cfg.gnulib_default_zero = 1;
    cfg.gnulib_snippet_dir = snip_oom_dir;
    cfg.glibc_to_gnulib = 1;

    for (step = 1; step <= 2500; step++) {
      cdd_c_error_t s_rc;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str(
                  "/* The definition of _GL_ARG_NONNULL is copied here.  */\n"
                  "#undef HAVE_X\n"),
              &tree));
      CDD_STEP_FAIL_BEGIN(step);
      s_rc = cdd_transform_gnulib(tree, &cfg);
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
      if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
        CDD_STEP_FAIL_BEGIN(0);
        break;
      }
      CDD_STEP_FAIL_BEGIN(0);
    }

    for (step = 1; step <= 30; step++) {
      cdd_c_error_t s_rc;
      int rem;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(
              az_span_create_from_str(
                  "/* The definition of _GL_ARG_NONNULL is copied here.  */\n"),
              &tree));
      g_cdd_strdup_fail = step;
      s_rc = cdd_transform_gnulib(tree, &cfg);
      rem = g_cdd_strdup_fail;
      g_cdd_strdup_fail = 0;
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
      if (s_rc == CDD_C_SUCCESS && rem > 0)
        break;
    }

    {
      cdd_transform_config_t snip_cfg;
      memset(&snip_cfg, 0, sizeof(snip_cfg));
      snip_cfg.gnulib_snippet_dir = snip_oom_dir;
      for (step = 1; step <= 20; step++) {
        cdd_c_error_t s_rc;
        int rem;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(az_span_create_from_str(
                                    "/* The definition of _GL_ARG_NONNULL is "
                                    "copied here.  */\n"),
                                &tree));
        g_cdd_alloc_fail = step;
        s_rc = cdd_transform_gnulib(tree, &snip_cfg);
        rem = g_cdd_alloc_fail;
        g_cdd_alloc_fail = 0;
        rc = cdd_cst_tree_free(tree);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        tree = NULL;
        if (s_rc == CDD_C_SUCCESS && rem > 0)
          break;
      }
    }

    cfg.gnulib_snippet_dir = NULL;
    for (step = 1; step <= 2500; step++) {
      cdd_c_error_t s_rc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(full_gnulib_src), &tree));
      CDD_STEP_FAIL_BEGIN(step);
      s_rc = cdd_transform_gnulib(tree, &cfg);
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
      if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
        CDD_STEP_FAIL_BEGIN(0);
        break;
      }
      CDD_STEP_FAIL_BEGIN(0);
    }

    for (step = 1; step <= 60; step++) {
      cdd_c_error_t s_rc;
      int rem;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(full_gnulib_src), &tree));
      g_cdd_strdup_fail = step;
      s_rc = cdd_transform_gnulib(tree, &cfg);
      rem = g_cdd_strdup_fail;
      g_cdd_strdup_fail = 0;
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
      if (s_rc == CDD_C_SUCCESS && rem > 0) {
        break;
      }
    }

    for (step = 1; step <= 80; step++) {
      cdd_c_error_t s_rc;
      int rem;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str(full_gnulib_src), &tree));
      g_cdd_alloc_fail = step;
      s_rc = cdd_transform_gnulib(tree, &cfg);
      rem = g_cdd_alloc_fail;
      g_cdd_alloc_fail = 0;
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
      if (s_rc == CDD_C_SUCCESS && rem > 0) {
        break;
      }
    }

    /* Standalone `glibc_glh.c` step & strdup sweep */
    {
      cdd_transform_config_t gl_cfg;
      memset(&gl_cfg, 0, sizeof(gl_cfg));
      gl_cfg.glibc_to_gnulib = 1;
      for (step = 1; step <= 600; step++) {
        cdd_c_error_t s_rc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "#include <malloc/dynarray.h>\n"
                              "#define M(a) /* c */ __glibc_likely(a) + "
                              "\"s\"[0] + b // l\n"
                              "libc_hidden_proto(fn)\n"
                              "__always_inline int fn(void) { return 0; }\n"),
                          &tree));
        CDD_STEP_FAIL_BEGIN(step);
        s_rc = cdd_transform_gnulib(tree, &gl_cfg);
        rc = cdd_cst_tree_free(tree);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        tree = NULL;
        if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
          CDD_STEP_FAIL_BEGIN(0);
          break;
        }
        CDD_STEP_FAIL_BEGIN(0);
      }
      for (step = 1; step <= 30; step++) {
        cdd_c_error_t s_rc;
        ASSERT_EQ(
            CDD_C_SUCCESS,
            cdd_cst_parse(az_span_create_from_str(
                              "#include <malloc/dynarray.h>\n"
                              "#define M(a) __glibc_likely(a)\n"
                              "__always_inline int fn(void) { return 0; }\n"),
                          &tree));
        g_cdd_strdup_fail = step;
        s_rc = cdd_transform_gnulib(tree, &gl_cfg);
        g_cdd_strdup_fail = 0;
        rc = cdd_cst_tree_free(tree);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        tree = NULL;
        if (s_rc == CDD_C_SUCCESS)
          break;
      }
    }

    /* Guard-only `bot_sb.len == 0` step sweep + `#if` feature-macro folding */
    cfg.num_prepend_includes = 0u;
    cfg.num_append_includes = 0u;
    for (step = 1; step <= 300; step++) {
      cdd_c_error_t s_rc;
      ASSERT_EQ(CDD_C_SUCCESS,
                cdd_cst_parse(az_span_create_from_str("int g_only;\n"), &tree));
      CDD_STEP_FAIL_BEGIN(step);
      s_rc = cdd_transform_gnulib(tree, &cfg);
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
      if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
        CDD_STEP_FAIL_BEGIN(0);
        break;
      }
      CDD_STEP_FAIL_BEGIN(0);
    }

    cfg.config_guard = NULL;
    for (step = 1; step <= 500; step++) {
      cdd_c_error_t s_rc;
      ASSERT_EQ(
          CDD_C_SUCCESS,
          cdd_cst_parse(az_span_create_from_str(
                            "#define UNCL @NO_CLOSING\n"
                            "# if 0\n#if 1\n#elif 1\n#else\n#endif\n#endif\n"
                            "#if 0 && 1\n#elif 0 || 0\n#endif\n"
                            "#ifdef HAVE_X\n#ifndef NO_X\n"
                            "#if OTHER_ID && defined(HAVE_X) /* c */ && "
                            "!defined NO_X // l\n"
                            "#elif 0\n"
                            "#endif\n#endif\n#endif\n"),
                        &tree));
      CDD_STEP_FAIL_BEGIN(step);
      s_rc = cdd_transform_gnulib(tree, &cfg);
      rc = cdd_cst_tree_free(tree);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      tree = NULL;
      if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
        CDD_STEP_FAIL_BEGIN(0);
        break;
      }
      CDD_STEP_FAIL_BEGIN(0);
    }

    /* Active `#include_next` OOM (`include_dirs` path join) + ISO_C11 step
       sweep */
    {
      const char *oom_inc1 = "test_gnulib_oom_i1";
      const char *oom_inc2 = "test_gnulib_oom_i2";
      const char *oom_dirs[2];
      static const cdd_key_val_t k_sub_inc[] = {
          {"INCLUDE_NEXT", "include_next"}, {"NEXT_STD", "<stdlib.h>"}};
      cdd_transform_config_t icfg;

      rc = makedirs(oom_inc1);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      rc = makedirs(oom_inc2);
      ASSERT_EQ(CDD_C_SUCCESS, rc);
      ASSERT_EQ(CDD_C_SUCCESS,
                fs_write_to_file("test_gnulib_oom_i1/stdlib.h", "/* 1 */\n"));
      ASSERT_EQ(CDD_C_SUCCESS,
                fs_write_to_file("test_gnulib_oom_i2/stdlib.h", "/* 2 */\n"));
      oom_dirs[0] = oom_inc1;
      oom_dirs[1] = oom_inc2;

      memset(&icfg, 0, sizeof(icfg));
      icfg.target_profile = CDD_TARGET_PROFILE_MSVC_MODERN;
      icfg.include_dirs = oom_dirs;
      icfg.num_include_dirs = 2u;
      icfg.at_substs = k_sub_inc;
      icfg.num_at_substs = 2u;
      for (step = 1; step <= 35; step++) {
        cdd_c_error_t s_rc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str("# @INCLUDE_NEXT@ @NEXT_STD@\n"),
                      &tree));
        g_cdd_alloc_fail = step;
        s_rc = cdd_transform_gnulib(tree, &icfg);
        g_cdd_alloc_fail = 0;
        rc = cdd_cst_tree_free(tree);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        tree = NULL;
        if (s_rc == CDD_C_SUCCESS) {
          break;
        }
      }

      icfg.target_profile = CDD_TARGET_PROFILE_ISO_C11;
      icfg.num_include_dirs = 0u;
      for (step = 1; step <= 100; step++) {
        cdd_c_error_t s_rc;
        ASSERT_EQ(CDD_C_SUCCESS,
                  cdd_cst_parse(
                      az_span_create_from_str("# @INCLUDE_NEXT@ @NEXT_STD@\n"),
                      &tree));
        CDD_STEP_FAIL_BEGIN(step);
        s_rc = cdd_transform_gnulib(tree, &icfg);
        rc = cdd_cst_tree_free(tree);
        ASSERT_EQ(CDD_C_SUCCESS, rc);
        tree = NULL;
        if (s_rc == CDD_C_SUCCESS && g_cdd_step_fail > 0) {
          CDD_STEP_FAIL_BEGIN(0);
          break;
        }
        CDD_STEP_FAIL_BEGIN(0);
      }

      remove("test_gnulib_oom_i1/stdlib.h");
      remove("test_gnulib_oom_i2/stdlib.h");
      rmdir(oom_inc1);
      rmdir(oom_inc2);
    }

    remove("test_gnulib_oom_snips/arg-nonnull.h");
    rmdir(snip_oom_dir);
  }
#endif
  PASS();
}

/**
 * @brief Suite runner for `CDD_PASS_GNULIB` template tests.
 */
SUITE(transformer_gnulib_template_suite) {
  RUN_TEST(test_gnulib_ac_init_extraction);
  RUN_TEST(test_gnulib_templates_and_glibc_passes);
}

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* TEST_GNULIB_TEMPLATE_H */
